/*------------------------------------------------------------------------------
 * sim_events.c : slips and outages of the `mrtk sim` observation simulator
 *
 * Copyright (C) 2026, MRTKLIB Contributors, All rights reserved.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * description : The schedules of cycle slips and of outages, read from a file
 *               (docs/reference/sim-input.md section 3.2) or drawn from the
 *               builtin models (section 1.5). Whatever is random is a function
 *               of the seed, of the station, satellite and signal and of the
 *               number of the epoch in the period: it depends neither on the
 *               order of the rows of a file nor on the part that a run
 *               generates.
 *
 *-----------------------------------------------------------------------------*/
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "mrtklib/mrtk_obs.h"
#include "sim.h"

#define AMB_LIMIT 100000000 /* largest ambiguity (cycles): a phase stays inside its field of RINEX */

/* draws of the streams, at the counter of the observation epoch */
enum { DRAW_EVENT = 0, DRAW_SIZE, DRAW_LLI };      /* slips of a signal; of a satellite and a station the first one */
enum { DRAW_OUTAGE = 0, DRAW_LENGTH, DRAW_RESET }; /* outages of a station */

static const char* const kind_names[SIM_NOUT] = {"maintenance", "receiver_reset", "data_gap"};

const char* sim_outage_name(int kind) { return kind_names[kind]; }

/* first observation epoch at or after a time, as an index in the period -------------*/
static int64_t epoch_at(const sim_cfg_t* cfg, int64_t ms) {
    int64_t k = ms / cfg->interval_ms;

    return k * cfg->interval_ms < ms ? k + 1 : k;
}
/* probability of at least one event of a rate (1/s) in an observation interval --------*/
static double event_probability(const sim_cfg_t* cfg, double rate) {
    return -expm1(-rate * (double)cfg->interval_ms * 1E-3);
}
/* room for one more element of an array ------------------------------------------------*/
static void* grow(void* array, int n, int* nmax, size_t size) {
    int m = *nmax ? *nmax * 2 : 16;
    void* p;

    if (n < *nmax) {
        return array;
    }
    if (!(p = realloc(array, size * (size_t)m))) {
        sim_error("out of memory");
        return NULL;
    }
    *nmax = m;
    return p;
}
static int add_outage(sim_events_t* ev, const sim_outage_t* out) {
    sim_outage_t* p = (sim_outage_t*)grow(ev->out, ev->nout, &ev->noutmax, sizeof(sim_outage_t));

    if (!p) {
        return 0;
    }
    ev->out = p;
    ev->out[ev->nout++] = *out;
    return 1;
}
/* what the readers of the two schedules share */
typedef struct {
    sim_cfg_t* cfg;
    const char* file;
} reader_t;

/* station of a row ---------------------------------------------------------------------
 * The rows of every station of the station file are kept, also of those that the
 * run does not generate, so that a part fails when the whole dataset does.
 * return : 0 = not a station name (reported)
 *-----------------------------------------------------------------------------*/
static int row_station(const reader_t* rd, const char* name, int line, sim_events_t** ev) {
    int ista, used;

    if (!sim_valid_name(name)) {
        return sim_error("%s:%d: '%s' is not a station name", rd->file, line, name);
    }
    ista = sim_find_station(rd->cfg, name, &used);
    *ev = ista >= 0 ? rd->cfg->events + ista : NULL;
    return 1;
}
static int row_time(const reader_t* rd, const char* str, int line, int64_t* ms) {
    gtime_t time;

    if (!sim_parse_time(str, &time)) {
        return sim_error("%s:%d: '%s' is not a GPST time YYYY-MM-DDThh:mm:ss[.sss]", rd->file, line, str);
    }
    *ms = sim_offset(rd->cfg, time);
    return 1;
}
/* one row of a schedule of slips: epoch, station, sat, signal, delta_n_cyc, lli ---------*/
static int slip_row(void* arg, char** field, int line) {
    const reader_t* rd = (const reader_t*)arg;
    const sim_cfg_t* cfg = rd->cfg;
    sim_sliprow_t row = {0}, *p;
    sim_events_t* ev;
    int64_t ms;
    char* end;
    int used = 1;

    row.line = line;
    if (!row_time(rd, field[0], line, &ms) || !row_station(rd, field[1], line, &ev)) {
        return 0;
    }
    if (strcmp(field[2], "*") && !(row.sat = sim_find_satellite(cfg, field[2], &used))) {
        return sim_error("%s:%d: '%s' is not a satellite or *", rd->file, line, field[2]);
    }
    row.sig = -1;
    if (strcmp(field[3], "*")) {
        if (strlen(field[3]) != 3 || field[3][0] != 'L' || obs2code(field[3] + 1) == CODE_NONE) {
            return sim_error("%s:%d: '%s' is not a signal or *", rd->file, line, field[3]);
        }
        for (row.sig = 0; row.sig < cfg->nsig && strcmp(cfg->sig[row.sig].name, field[3]); row.sig++) {
        }
        used = used && row.sig < cfg->nsig;
    }
    if (strcmp(field[4], "random")) {
        row.delta = strtoll(field[4], &end, 10);
        if (!*field[4] || *end || row.delta == 0 || row.delta < -SIM_SLIP_MAX || row.delta > SIM_SLIP_MAX) {
            return sim_error("%s:%d: '%s' is not random or an integer other than 0 within +-%d", rd->file, line,
                             field[4], SIM_SLIP_MAX);
        }
    }
    if (strcmp(field[5], "true") && strcmp(field[5], "false")) {
        return sim_error("%s:%d: '%s' is not true or false", rd->file, line, field[5]);
    }
    row.lli = !strcmp(field[5], "true");
    row.k = epoch_at(cfg, ms);
    if (!ev || !used || ms < 0 || row.k >= cfg->nepoch) {
        return 1;
    }
    if (!(p = (sim_sliprow_t*)grow(ev->slip, ev->nslip, &ev->nslipmax, sizeof(sim_sliprow_t)))) {
        return 0;
    }
    ev->slip = p;
    ev->slip[ev->nslip++] = row;
    return 1;
}
static int cmp_sliprow(const void* p1, const void* p2) {
    const sim_sliprow_t *a = (const sim_sliprow_t*)p1, *b = (const sim_sliprow_t*)p2;

    return a->k != b->k ? (a->k < b->k ? -1 : 1) : a->line - b->line;
}
/* slips of a station: no two at the same epoch on one signal, and no ambiguity that
   grows out of the field of the observation file ----------------------------------------*/
static int check_slips(const sim_cfg_t* cfg, const sim_sta_t* sta, const char* file, sim_events_t* ev) {
    const sim_sliprow_t *a, *b;
    int64_t size, sum[SIM_MAXSIG];
    int i, j, s;

    if (ev->nslip > 0) {
        qsort(ev->slip, (size_t)ev->nslip, sizeof(sim_sliprow_t), cmp_sliprow);
    }
    for (i = 0; i < ev->nslip; i++) {
        a = ev->slip + i;
        for (j = i - 1; j >= 0 && ev->slip[j].k == a->k; j--) {
            b = ev->slip + j;
            if ((!a->sat || !b->sat || a->sat == b->sat) && (a->sig < 0 || b->sig < 0 || a->sig == b->sig)) {
                return sim_error(
                    "%s:%d: the row has a station, satellite and signal and an observation epoch in common with line "
                    "%d",
                    file, a->line, b->line);
            }
        }
    }
    /* before the generation, so that a part fails when the whole dataset does; the
       sizes are added whatever their sign and whether or not the satellite is tracked */
    for (i = 0; i < cfg->nsat && ev->nslip > 0; i++) {
        memset(sum, 0, sizeof(sum));
        for (j = 0; j < ev->nslip; j++) {
            a = ev->slip + j;
            size = a->delta ? llabs(a->delta) : SIM_SLIP_RANDOM;
            for (s = 0; s < cfg->nsig && (!a->sat || a->sat == cfg->sat[i]); s++) {
                sum[s] += a->sig < 0 || a->sig == s ? size : 0;
                if (sum[s] > AMB_LIMIT) {
                    return sim_error("%s:%d: the slips of a signal of station %s add up to more than %d cycles", file,
                                     a->line, sta->name, AMB_LIMIT);
                }
            }
        }
    }
    return 1;
}
/* one row of a schedule of outages: station, start, end, kind ----------------------------*/
static int outage_row(void* arg, char** field, int line) {
    const reader_t* rd = (const reader_t*)arg;
    sim_outage_t out = {0};
    sim_events_t* ev;

    out.line = line;
    if (!row_station(rd, field[0], line, &ev) || !row_time(rd, field[1], line, &out.start) ||
        !row_time(rd, field[2], line, &out.end)) {
        return 0;
    }
    for (out.kind = 0; out.kind < SIM_NOUT && strcmp(field[3], kind_names[out.kind]); out.kind++) {
    }
    if (out.kind >= SIM_NOUT) {
        return sim_error("%s:%d: '%s' is not maintenance, receiver_reset or data_gap", rd->file, line, field[3]);
    }
    if (out.end < out.start || (out.end == out.start && out.kind != SIM_OUT_RECEIVER_RESET)) {
        return sim_error("%s:%d: the end is not later than the start", rd->file, line);
    }
    out.k0 = epoch_at(rd->cfg, out.start);
    out.k1 = epoch_at(rd->cfg, out.end);
    return ev ? add_outage(ev, &out) : 1;
}
static int cmp_outage(const void* p1, const void* p2) {
    const sim_outage_t *a = (const sim_outage_t*)p1, *b = (const sim_outage_t*)p2;

    if (a->start != b->start) {
        return a->start < b->start ? -1 : 1;
    }
    return a->end != b->end ? (a->end < b->end ? -1 : 1) : a->line - b->line;
}
/* outages of a station: they do not overlap, and only those that act on an epoch of
   the period are kept; warn for the others that lie in the period ---------------------------*/
static int check_outages(const sim_cfg_t* cfg, const sim_sta_t* sta, const char* file, int warn, sim_events_t* ev) {
    sim_outage_t* o = ev->out;
    int i, n, nidle = 0;

    if (ev->nout > 0) {
        qsort(o, (size_t)ev->nout, sizeof(sim_outage_t), cmp_outage);
    }
    for (i = 1; i < ev->nout; i++) {
        if (o[i].start < o[i - 1].end || (o[i].start == o[i - 1].start && o[i].end == o[i - 1].end)) {
            return sim_error("%s:%d: the outage overlaps the one of line %d", file, o[i].line, o[i - 1].line);
        }
    }
    for (i = n = 0; i < ev->nout; i++) {
        /* an outage that is over at the first epoch does not show: every arc starts there */
        if (o[i].k1 <= 0 || o[i].start >= cfg->period_ms) {
            continue;
        }
        if (o[i].k0 >= cfg->nepoch || (o[i].k0 == o[i].k1 && o[i].kind != SIM_OUT_RECEIVER_RESET)) {
            nidle++;
            continue;
        }
        o[n++] = o[i];
    }
    ev->nout = n;
    if (warn && nidle > 0) {
        sim_warning("station %s: %d outage%s of %s hold%s no observation epoch and %s not used", sta->name, nidle,
                    nidle == 1 ? "" : "s", file, nidle == 1 ? "s" : "", nidle == 1 ? "is" : "are");
    }
    return 1;
}
/* outages of the builtin model ---------------------------------------------------------------
 * One draw per observation epoch at which the station observes. An outage starts
 * at an epoch, lasts a whole number of intervals and ends at the end of the
 * period at the latest.
 *-----------------------------------------------------------------------------*/
static int draw_outages(const sim_cfg_t* cfg, const sim_sta_t* sta, sim_events_t* ev) {
    const sim_par_t* par = &cfg->par;
    const double p_out = event_probability(cfg, par->out_rate / 86400.0);
    const double p_reset = event_probability(cfg, par->out_reset / 86400.0);
    sim_stream_t stream;
    sim_outage_t out = {0};
    double n;
    int64_t k;

    sim_stream(cfg->seed, sim_comp_name(SIM_COMP_OUTAGES), sta->name, "", "", 0, &stream);

    for (k = 0; k < cfg->nepoch; k++) {
        out.k0 = out.k1 = k;
        if (sim_uniform(&stream, (uint64_t)k, DRAW_OUTAGE) < p_out) {
            out.kind = SIM_OUT_DATA_GAP;
            n = ceil(-par->out_len * log1p(-sim_uniform(&stream, (uint64_t)k, DRAW_LENGTH)) /
                     ((double)cfg->interval_ms * 1E-3));
            n = n < 1.0 ? 1.0 : n;
            out.k1 = n < (double)(cfg->nepoch - k) ? k + (int64_t)n : cfg->nepoch;
        } else if (k > 0 && sim_uniform(&stream, (uint64_t)k, DRAW_RESET) < p_reset) {
            out.kind = SIM_OUT_RECEIVER_RESET;
        } else {
            continue;
        }
        out.start = out.k0 * cfg->interval_ms;
        out.end = out.k1 < cfg->nepoch ? out.k1 * cfg->interval_ms : cfg->period_ms;
        if (!add_outage(ev, &out)) {
            return 0;
        }
        k = out.k1 > k ? out.k1 - 1 : k; /* the next draw is that of the first epoch after it */
    }
    return 1;
}
int sim_load_events(sim_cfg_t* cfg) {
    reader_t rd = {cfg, NULL};
    int i, nrow, ista, used;

    if (!(cfg->events = (sim_events_t*)calloc((size_t)cfg->nsta, sizeof(sim_events_t)))) {
        return sim_error("out of memory");
    }
    if (cfg->source[SIM_COMP_SLIPS] == SIM_SRC_EXTERNAL) {
        rd.file = cfg->ext[SIM_COMP_SLIPS];
        if (!sim_read_csv(rd.file, "epoch,station,sat,signal,delta_n_cyc,lli", slip_row, &rd, &nrow)) {
            return 0;
        }
    }
    if (cfg->source[SIM_COMP_OUTAGES] == SIM_SRC_EXTERNAL) {
        rd.file = cfg->ext[SIM_COMP_OUTAGES];
        if (!sim_read_csv(rd.file, "station,start,end,kind", outage_row, &rd, &nrow)) {
            return 0;
        }
    }
    for (i = 0; i < cfg->nsta; i++) {
        sim_find_station(cfg, cfg->sta[i].name, &used);
        if (!check_slips(cfg, cfg->sta + i, cfg->ext[SIM_COMP_SLIPS], cfg->events + i) ||
            !check_outages(cfg, cfg->sta + i, cfg->ext[SIM_COMP_OUTAGES], used, cfg->events + i)) {
            return 0;
        }
    }
    for (i = 0; i < cfg->nsel; i++) {
        ista = cfg->sel[i];
        if (cfg->source[SIM_COMP_OUTAGES] == SIM_SRC_BUILTIN &&
            !draw_outages(cfg, cfg->sta + ista, cfg->events + ista)) {
            return 0;
        }
    }
    return 1;
}
void sim_free_events(sim_cfg_t* cfg) {
    int i;

    for (i = 0; cfg->events && i < cfg->nsta; i++) {
        free(cfg->events[i].slip);
        free(cfg->events[i].out);
    }
    free(cfg->events);
    cfg->events = NULL;
}
void sim_slip_streams(const sim_cfg_t* cfg, const sim_sta_t* sta, int sat, sim_slipstream_t* stream) {
    const char* comp = sim_comp_name(SIM_COMP_SLIPS);
    char id[8] = "";
    int j;

    if (sat > 0) {
        satno2id(sat, id);
    }
    sim_stream(cfg->seed, comp, sta->name, id, "", 0, &stream->sat);
    for (j = 0; j < cfg->nsig && sat > 0; j++) {
        sim_stream(cfg->seed, comp, sta->name, id, cfg->sig[j].name, 0, &stream->sig[j]);
    }
}
int sim_slip_event(const sim_cfg_t* cfg, const sim_slipstream_t* stream, double rate, int64_t k) {
    return sim_uniform(&stream->sat, (uint64_t)k, DRAW_EVENT) < event_probability(cfg, rate / 3600.0);
}
/* size of a slip: an integer other than 0 within +-max, each with the same probability --*/
static int64_t slip_size(const sim_stream_t* stream, int64_t k, int64_t max) {
    int64_t v = sim_integer(stream, (uint64_t)k, DRAW_SIZE, 1, 2 * max);

    return v <= max ? v : max - v;
}
int sim_slip_builtin(const sim_cfg_t* cfg, const sim_slipstream_t* stream, int sig, int64_t k, int event,
                     int64_t* delta, int* lli) {
    const sim_stream_t* s = &stream->sig[sig];

    if (!event && sim_uniform(s, (uint64_t)k, DRAW_EVENT) >= event_probability(cfg, cfg->par.slip_sig / 3600.0)) {
        return 0;
    }
    *delta = slip_size(s, k, cfg->par.slip_max);
    *lli = sim_uniform(s, (uint64_t)k, DRAW_LLI) < cfg->par.slip_lli;
    return 1;
}
int sim_slip_schedule(const sim_sliprow_t* row, int n, const sim_slipstream_t* stream, int sat, int sig, int64_t* delta,
                      int* lli) {
    int i;

    for (i = 0; i < n; i++) {
        if ((!row[i].sat || row[i].sat == sat) && (row[i].sig < 0 || row[i].sig == sig)) {
            *delta = row[i].delta ? row[i].delta : slip_size(&stream->sig[sig], row[i].k, SIM_SLIP_RANDOM);
            *lli = row[i].lli;
            return 1;
        }
    }
    return 0;
}
