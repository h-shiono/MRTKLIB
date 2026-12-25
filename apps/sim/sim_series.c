/*------------------------------------------------------------------------------
 * sim_series.c : external time series of the `mrtk sim` observation simulator
 *
 * Copyright (C) 2026, MRTKLIB Contributors, All rights reserved.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * description : Reads the CSV files of the components with an external source
 *               (docs/reference/sim-input.md sections 2 and 3) and evaluates
 *               them at the observation epochs. The file with its interpolation
 *               is the truth of its component, so nothing is guessed: a value
 *               that the file does not give is an error and stops the run.
 *
 *-----------------------------------------------------------------------------*/
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "mrtklib/mrtk_const.h"
#include "mrtklib/mrtk_obs.h"
#include "sim.h"

#define MAXLINE 256    /* max length of a line of a series */
#define MAXFIELD 6     /* max number of columns */
#define GAP_HALF 5     /* records on each side of a time that the gap rule looks at */
#define CUBIC_POINTS 4 /* records of the cubic interpolation */
#define DATUM_TOL 1E-3 /* tolerance of the clock datum of satellite code biases (m) */
#define NDATUM 2       /* signals of the clock datum */

static const char* const datum_signal[NDATUM] = {"L1W", "L2W"};

/* columns of the series of a component, `epoch` first */
typedef struct {
    const char* header;
    int sta, sat, sig; /* column of the station, satellite and signal, 0 = none */
    int val, nval;     /* first column of the values and their number */
} format_t;

static const format_t formats[SIM_NCOMP] = {
    [SIM_COMP_SAT_CODE_BIAS] = {"epoch,sat,signal,code_bias_m", 0, 1, 2, 3, 1},
    [SIM_COMP_SAT_PHASE_BIAS] = {"epoch,sat,signal,phase_bias_cyc", 0, 1, 2, 3, 1},
    [SIM_COMP_RCV_CLOCK] = {"epoch,station,clk_s", 1, 0, 0, 2, 1},
    [SIM_COMP_RCV_CODE_BIAS] = {"epoch,station,signal,code_bias_m", 1, 0, 2, 3, 1},
    [SIM_COMP_RCV_PHASE_BIAS] = {"epoch,station,signal,phase_bias_cyc", 1, 0, 2, 3, 1},
    [SIM_COMP_IONOSPHERE] = {"epoch,station,sat,stec_tecu", 1, 2, 0, 3, 1},
    [SIM_COMP_TROPOSPHERE] = {"epoch,station,zwd_m,grad_n_m,grad_e_m", 1, 0, 0, 2, 3},
};

/* index of the records of a key ------------------------------------------------
 * args   : int    ista      I   station index in cfg->sta, 0 without stations
 *          int    sat       I   satellite number, 0 without satellites
 *          int    sig       I   signal index, 0 without signals
 *-----------------------------------------------------------------------------*/
static int key_index(const sim_series_t* ser, int ista, int sat, int sig) {
    int nsat = formats[ser->comp].sat ? MAXSAT : 1;

    return (ista * nsat + (sat > 0 ? sat - 1 : 0)) * ser->nsig + sig;
}
/* index of a signal: an observed one, or one of the clock datum after them ------
 * return : -1 = the series does not need the signal
 *-----------------------------------------------------------------------------*/
static int signal_index(const sim_cfg_t* cfg, const sim_series_t* ser, const char* name) {
    int i;

    for (i = 0; i < cfg->nsig; i++) {
        if (!strcmp(cfg->sig[i].name, name)) {
            return i;
        }
    }
    for (i = 0; i < NDATUM && ser->comp == SIM_COMP_SAT_CODE_BIAS; i++) {
        if (!strcmp(datum_signal[i], name)) {
            return cfg->nsig + i;
        }
    }
    return -1;
}
/* 1 = a file holds a NUL character, which the line reader below would take for the end of a line --*/
static int has_nul(FILE* fp) {
    char buf[8192];
    size_t n;

    while ((n = fread(buf, 1, sizeof(buf), fp)) > 0) {
        if (memchr(buf, '\0', n)) {
            return 1;
        }
    }
    rewind(fp);
    return 0;
}
/* add a record to those of its key: 0 = out of memory ----------------------------*/
static int add_record(sim_records_t* rec, int64_t ms, const double* val, int nval) {
    int64_t* t;
    double* v;
    int nmax;

    if (rec->n >= rec->nmax) {
        nmax = rec->nmax ? rec->nmax * 2 : 16;
        if (!(t = (int64_t*)realloc(rec->ms, sizeof(int64_t) * (size_t)nmax))) {
            return 0;
        }
        rec->ms = t;
        if (!(v = (double*)realloc(rec->val, sizeof(double) * (size_t)nmax * (size_t)nval))) {
            return 0;
        }
        rec->val = v;
        rec->nmax = nmax;
    }
    rec->ms[rec->n] = ms;
    memcpy(rec->val + (size_t)rec->n * (size_t)nval, val, sizeof(double) * (size_t)nval);
    rec->n++;
    return 1;
}
/* what the rows of a file refer to; the last epoch and the last station are kept,
   since they repeat from row to row */
typedef struct {
    const sim_cfg_t* cfg;
    sim_series_t* ser;
    char epoch[32];
    int64_t ms;
    int ista, used; /* index of the station, -1 = not in the station file, and 1 = of the run */
    char sta[SIM_MAXNAME];
} row_t;

int sim_find_station(const sim_cfg_t* cfg, const char* name, int* used) {
    int i, ista;

    for (i = 0; i < cfg->nsta && strcmp(cfg->sta[i].name, name); i++) {
    }
    ista = i < cfg->nsta ? i : -1;
    for (i = 0; i < cfg->nsel && cfg->sel[i] != ista; i++) {
    }
    *used = i < cfg->nsel;
    return ista;
}
/* satellite of a row: satid2no() also reads a plain number and ignores what follows the
   digits; a satellite is the identifier that the tables of the simulator write ---------*/
int sim_find_satellite(const sim_cfg_t* cfg, const char* name, int* used) {
    char id[8];
    int i, sat = satid2no(name);

    if (!sat) {
        return 0;
    }
    satno2id(sat, id);
    for (i = 0; i < cfg->nsat && cfg->sat[i] != sat; i++) {
    }
    *used = i < cfg->nsat;
    return strcmp(id, name) ? 0 : sat;
}
/* station of a row -----------------------------------------------------------------*/
static int find_station(const sim_cfg_t* cfg, const char* name, row_t* row) {
    if (!sim_valid_name(name)) {
        return 0;
    }
    if (strcmp(name, row->sta)) {
        strcpy(row->sta, name);
        row->ista = sim_find_station(cfg, name, &row->used);
    }
    return 1;
}
/* one row of a series ----------------------------------------------------------------
 * A row of a station, satellite or signal that the run does not have is read
 * and checked, and not kept.
 *-----------------------------------------------------------------------------*/
static int read_row(void* arg, char** field, int line) {
    row_t* row = (row_t*)arg;
    const sim_cfg_t* cfg = row->cfg;
    sim_series_t* ser = row->ser;
    const format_t* fmt = formats + ser->comp;
    sim_records_t* rec;
    gtime_t time;
    double val[SIM_MAXVAL];
    char* end;
    int i, sat = 0, sig = 0, used = 1;

    if (strcmp(field[0], row->epoch) || !*row->epoch) {
        if (strlen(field[0]) >= sizeof(row->epoch) || !sim_parse_time(field[0], &time)) {
            return sim_error("%s:%d: '%s' is not a GPST time YYYY-MM-DDThh:mm:ss[.sss]", ser->file, line, field[0]);
        }
        strcpy(row->epoch, field[0]);
        row->ms = sim_offset(cfg, time);
    }
    if (fmt->sta && !find_station(cfg, field[fmt->sta], row)) {
        return sim_error("%s:%d: '%s' is not a station name", ser->file, line, field[fmt->sta]);
    }
    if (fmt->sat && !(sat = sim_find_satellite(cfg, field[fmt->sat], &used))) {
        return sim_error("%s:%d: '%s' is not a satellite", ser->file, line, field[fmt->sat]);
    }
    if (fmt->sig) {
        if (strlen(field[fmt->sig]) != 3 || field[fmt->sig][0] != 'L' || obs2code(field[fmt->sig] + 1) == CODE_NONE) {
            return sim_error("%s:%d: '%s' is not a signal", ser->file, line, field[fmt->sig]);
        }
        sig = signal_index(cfg, ser, field[fmt->sig]);
    }
    for (i = 0; i < fmt->nval; i++) {
        val[i] = strtod(field[fmt->val + i], &end);
        if (!*field[fmt->val + i] || *end || !isfinite(val[i])) {
            return sim_error("%s:%d: '%s' is not a number", ser->file, line, field[fmt->val + i]);
        }
    }
    if ((fmt->sta && !row->used) || !used || sig < 0) {
        return 1;
    }
    rec = ser->rec + key_index(ser, fmt->sta ? row->ista : 0, sat, sig);
    if (rec->n > 0 && row->ms <= rec->ms[rec->n - 1]) {
        return sim_error("%s:%d: the epochs of a station, satellite and signal must increase down the file", ser->file,
                         line);
    }
    return add_record(rec, row->ms, val, ser->nval) ? 1 : sim_error("out of memory");
}
/* rows of a file -----------------------------------------------------------------------*/
static int read_rows(const char* file, const char* header, FILE* fp, int (*row)(void*, char**, int), void* arg,
                     int* nrow) {
    char buf[MAXLINE], names[MAXLINE], *p, *q, *field[MAXFIELD], *name[MAXFIELD];
    int i, line = 0, nfield, ncol, found = 0;

    if (has_nul(fp)) {
        return sim_error("%s: the file holds a NUL character", file);
    }
    strcpy(names, header);
    for (ncol = 0, q = names; ncol < MAXFIELD && (name[ncol] = sim_csv_field(&q)); ncol++) {
    }
    while (fgets(buf, sizeof(buf), fp)) {
        line++;
        if (!strchr(buf, '\n') && !feof(fp)) {
            return sim_error("%s:%d: line too long", file, line);
        }
        p = buf;
        if (line == 1 && !strncmp(p, "\xEF\xBB\xBF", 3)) {
            p += 3; /* UTF-8 byte order mark */
        }
        for (nfield = 0; nfield < MAXFIELD && (field[nfield] = sim_csv_field(&p)); nfield++) {
        }
        if (nfield == 1 && !*field[0]) {
            continue; /* empty line */
        }
        if (nfield != ncol || p) {
            return sim_error("%s:%d: a row has the %d fields %s", file, line, ncol, header);
        }
        if (!found) {
            for (i = 0; i < ncol && !strcmp(field[i], name[i]); i++) {
            }
            if (i < ncol) {
                return sim_error("%s:%d: the header is %s", file, line, header);
            }
            found = 1;
            continue;
        }
        if (!row(arg, field, line)) {
            return 0;
        }
        (*nrow)++;
    }
    if (ferror(fp)) {
        return sim_error("%s: cannot read the file", file);
    }
    return found ? 1 : sim_error("%s: the file has no header", file);
}
int sim_read_csv(const char* file, const char* header, int (*row)(void* arg, char** field, int line), void* arg,
                 int* nrow) {
    FILE* fp;
    int stat;

    *nrow = 0;
    if (!(fp = fopen(file, "rb"))) {
        return sim_error("%s: cannot open the file", file);
    }
    stat = read_rows(file, header, fp, row, arg, nrow);
    fclose(fp);
    return stat;
}
/* external satellite code biases against the clock datum --------------------------------
 * Both signals at the same epochs with IF(d_C1W, d_C2W) = 0: every
 * interpolation is linear in the values, so the condition then holds between
 * the records as well.
 *-----------------------------------------------------------------------------*/
static int check_datum(const sim_cfg_t* cfg, const sim_series_t* ser) {
    const double f1 = FREQ1 * FREQ1, f2 = FREQ2 * FREQ2;
    const sim_records_t *rec, *a, *b;
    double comb;
    char id[8], epoch[24];
    int i, j, sat, any;

    for (i = 0; i < cfg->nsat; i++) {
        sat = cfg->sat[i];
        rec = ser->rec + key_index(ser, 0, sat, 0);
        for (j = any = 0; j < ser->nsig; j++) {
            any |= rec[j].n > 0;
        }
        if (!any) {
            continue; /* an error when the satellite is observed */
        }
        satno2id(sat, id);
        for (j = 0; j < NDATUM; j++) {
            if (rec[signal_index(cfg, ser, datum_signal[j])].n <= 0) {
                return sim_error("%s: satellite %s has no bias of %s, a signal of the clock datum", ser->file, id,
                                 datum_signal[j]);
            }
        }
        a = rec + signal_index(cfg, ser, datum_signal[0]);
        b = rec + signal_index(cfg, ser, datum_signal[1]);
        if (a->n != b->n || memcmp(a->ms, b->ms, sizeof(int64_t) * (size_t)a->n)) {
            return sim_error("%s: the biases of L1W and L2W of satellite %s have different epochs", ser->file, id);
        }
        for (j = 0; j < a->n; j++) {
            comb = (f1 * a->val[j] - f2 * b->val[j]) / (f1 - f2);
            if (fabs(comb) > DATUM_TOL) {
                sim_time_str(cfg, a->ms[j], epoch);
                return sim_error(
                    "%s: the biases of satellite %s at %s do not satisfy the clock datum: IF(d_C1W, d_C2W) is %.4f m",
                    ser->file, id, epoch, comb);
            }
        }
    }
    return 1;
}
static int load_file(sim_cfg_t* cfg, int comp) {
    const format_t* fmt = formats + comp;
    sim_series_t* ser;
    row_t row = {0};
    int nrow;

    if (!(ser = cfg->series[comp] = (sim_series_t*)calloc(1, sizeof(sim_series_t)))) {
        return sim_error("out of memory");
    }
    ser->file = cfg->ext[comp];
    ser->comp = comp;
    ser->interp = cfg->interp[comp];
    ser->nval = fmt->nval;
    ser->nsig = !fmt->sig ? 1 : cfg->nsig + (comp == SIM_COMP_SAT_CODE_BIAS ? NDATUM : 0);
    ser->nrec = (fmt->sta ? cfg->nsta : 1) * (fmt->sat ? MAXSAT : 1) * ser->nsig;
    if (!(ser->rec = (sim_records_t*)calloc((size_t)ser->nrec, sizeof(sim_records_t)))) {
        ser->nrec = 0;
        return sim_error("out of memory");
    }
    row.cfg = cfg;
    row.ser = ser;
    row.ista = -1;
    if (!sim_read_csv(ser->file, fmt->header, read_row, &row, &nrow)) {
        return 0;
    }
    if (nrow <= 0) {
        return sim_error("%s: the file has no record", ser->file);
    }
    return comp != SIM_COMP_SAT_CODE_BIAS || check_datum(cfg, ser);
}
/* a receiver clock at every epoch of the period, for the stations of the run -------
 * The arcs depend on it, and a part has the arcs of the whole dataset. The
 * generation may stop before the end of the period, so it does not find a
 * record that is missing there.
 *-----------------------------------------------------------------------------*/
static int check_clock(const sim_cfg_t* cfg) {
    double val[SIM_MAXVAL];
    int64_t k;
    int i;

    for (i = 0; i < cfg->nsel; i++) {
        for (k = 0; k < cfg->nepoch; k++) {
            if (!sim_series_eval(cfg, SIM_COMP_RCV_CLOCK, cfg->sta + cfg->sel[i], 0, 0, k * cfg->interval_ms, val)) {
                return 0;
            }
        }
    }
    return 1;
}
int sim_load_series(sim_cfg_t* cfg) {
    int i;

    for (i = 0; i < SIM_NCOMP; i++) {
        if (cfg->source[i] == SIM_SRC_EXTERNAL && cfg->interp[i] >= 0 && !load_file(cfg, i)) {
            return 0;
        }
    }
    return cfg->source[SIM_COMP_RCV_CLOCK] != SIM_SRC_EXTERNAL || check_clock(cfg);
}
void sim_free_series(sim_cfg_t* cfg) {
    int i, j;

    for (i = 0; i < SIM_NCOMP; i++) {
        if (!cfg->series[i]) {
            continue;
        }
        for (j = 0; j < cfg->series[i]->nrec; j++) {
            free(cfg->series[i]->rec[j].ms);
            free(cfg->series[i]->rec[j].val);
        }
        free(cfg->series[i]->rec);
        free(cfg->series[i]);
        cfg->series[i] = NULL;
    }
}
/* 1 = epochs are missing between the records i and i + 1 -------------------------------
 * The rule of the orbit and clock products (sim-input.md section 1.4): the
 * interval is longer than 1.5 times the shortest one among the 11 records
 * around, or among all records of a shorter series.
 *-----------------------------------------------------------------------------*/
static int is_gap(const sim_records_t* rec, int i) {
    int64_t dt, min;
    int j, n = 2 * GAP_HALF + 1, first = i - GAP_HALF;

    if (first > rec->n - n) {
        first = rec->n - n;
    }
    if (first < 0) {
        first = 0;
    }
    min = rec->ms[i + 1] - rec->ms[i];
    for (j = first; j + 1 < rec->n && j + 1 < first + n; j++) {
        dt = rec->ms[j + 1] - rec->ms[j];
        min = dt < min ? dt : min;
    }
    return 2 * (rec->ms[i + 1] - rec->ms[i]) > 3 * min;
}
/* message of a value that a series does not have ------------------------------------------*/
static int no_value(const sim_cfg_t* cfg, const sim_series_t* ser, const sim_sta_t* sta, int sat, int sig, int64_t ms,
                    const char* why) {
    char where[96] = "", id[8], epoch[24];
    size_t n = 0;

    if (sta) {
        n += (size_t)snprintf(where + n, sizeof(where) - n, " for station %s", sta->name);
    }
    if (sat > 0) {
        satno2id(sat, id);
        n += (size_t)snprintf(where + n, sizeof(where) - n, "%s satellite %s", n ? "," : " for", id);
    }
    if (formats[ser->comp].sig) {
        snprintf(where + n, sizeof(where) - n, ", signal %s", cfg->sig[sig].name);
    }
    sim_time_str(cfg, ms, epoch);
    return sim_error("%s: no %s%s at %s: %s", ser->file, sim_comp_name(ser->comp), where, epoch, why);
}
int sim_series_eval(const sim_cfg_t* cfg, int comp, const sim_sta_t* sta, int sat, int sig, int64_t ms, double* val) {
    const sim_series_t* ser = cfg->series[comp];
    const sim_records_t* rec = ser->rec + key_index(ser, sta ? (int)(sta - cfg->sta) : 0, sat, sig);
    double w[CUBIC_POINTS];
    int i, j, k, m, lo, hi, first, n;

    if (rec->n <= 0) {
        return no_value(cfg, ser, sta, sat, sig, ms, "the file has no record of it");
    }
    if (ms < rec->ms[0]) {
        return no_value(cfg, ser, sta, sat, sig, ms, "its first record is later");
    }
    if (ms > rec->ms[rec->n - 1]) {
        return no_value(cfg, ser, sta, sat, sig, ms, "its last record is earlier");
    }
    /* the last record at or before the epoch */
    for (lo = 0, hi = rec->n; hi - lo > 1;) {
        m = (lo + hi) / 2;
        if (rec->ms[m] <= ms) {
            lo = m;
        } else {
            hi = m;
        }
    }
    i = lo;
    if (ser->interp == SIM_INTERP_HOLD || rec->ms[i] == ms) {
        memcpy(val, rec->val + (size_t)i * (size_t)ser->nval, sizeof(double) * (size_t)ser->nval);
        return 1;
    }
    if (is_gap(rec, i)) {
        return no_value(cfg, ser, sta, sat, sig, ms, "it is in a gap between two records");
    }
    first = i;
    n = 2;
    if (ser->interp == SIM_INTERP_CUBIC) {
        /* the records around that no gap separates from the epoch: two on each
           side of it, or the nearest four next to a gap or an end */
        n = CUBIC_POINTS;
        for (lo = i; lo > 0 && lo > i - n + 2 && !is_gap(rec, lo - 1); lo--) {
        }
        for (hi = i + 1; hi < rec->n - 1 && hi < i + n - 1 && !is_gap(rec, hi); hi++) {
        }
        if (hi - lo + 1 < n) {
            return no_value(cfg, ser, sta, sat, sig, ms, "the cubic interpolation needs four records without a gap");
        }
        first = i - 1 < lo ? lo : i - 1;
        first = first + n - 1 > hi ? hi - n + 1 : first;
    }
    for (j = 0; j < n; j++) { /* Lagrange */
        for (k = 0, w[j] = 1.0; k < n; k++) {
            if (k != j) {
                w[j] *= (double)(ms - rec->ms[first + k]) / (double)(rec->ms[first + j] - rec->ms[first + k]);
            }
        }
    }
    for (k = 0; k < ser->nval; k++) {
        for (j = 0, val[k] = 0.0; j < n; j++) {
            val[k] += w[j] * rec->val[(size_t)(first + j) * (size_t)ser->nval + (size_t)k];
        }
    }
    return 1;
}
