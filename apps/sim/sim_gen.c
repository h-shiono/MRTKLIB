/*------------------------------------------------------------------------------
 * sim_gen.c : observation generation of the `mrtk sim` observation simulator
 *
 * Copyright (C) 2026, MRTKLIB Contributors, All rights reserved.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * description : Composes the observations of sim-truth.md section 2 and writes
 *               one RINEX file per station. Satellite positions and clocks,
 *               the geometric range and the RINEX records come from the
 *               functions the positioning engines use, so the geometry of an
 *               observation agrees with what `mrtk post` models to the
 *               rounding of the observation file.
 *
 *               Arcs are a property of the whole period: a run that generates
 *               a part of it still walks the visibility of each station from
 *               the period start, so that an arc keeps its number, its integer
 *               and its bounds whatever part is generated.
 *
 *-----------------------------------------------------------------------------*/
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "mrtklib/mrtk_const.h"
#include "mrtklib/mrtk_coords.h"
#include "mrtklib/mrtk_eph.h"
#include "mrtklib/mrtk_mat.h"
#include "mrtklib/mrtk_obs.h"
#include "mrtklib/mrtk_rinex.h"
#include "mrtklib/mrtk_sys.h"
#include "mrtklib/mrtk_version.h"
#include "sim.h"

/* evaluations of the light-time equation. The error of the transmit time
   shrinks by the range rate over c (< 3E-6) with each one; from a start value
   within 0.02 s the fourth is exact in double precision. A fixed count, and
   not a convergence test, keeps the result independent of the path taken. */
#define LIGHTTIME_ITER 4

/* a satellite this far below the mask after the first evaluation stays below
   it: the remaining ones move the elevation by a few microradians */
#define EL_MARGIN (1.0 * D2R)

/* observation types written per signal, in file order: code and phase. Doppler
   ('D') and signal strength ('S') are added here. */
static const char obs_kinds[] = "CL";

/* length of a RINEX header line with its newline, and where the date of the
   line "PGM / RUN BY / DATE" (the second line) starts */
#define RNX_LINE 81
#define RNX_DATE_POS (RNX_LINE + 40)
#define RNX_DATE_LEN 20

/* what a station sees of a satellite at an epoch */
enum { LINK_NOTRUTH = 0, LINK_BELOW, LINK_OBS };

/* tracking of one satellite by a station */
typedef struct {
    int state;                      /* LINK_??? at the previous epoch */
    int open;                       /* 1: arcs are open */
    int narc[SIM_MAXSIG];           /* arcs so far, per signal */
    int arc[SIM_MAXSIG];            /* index of the open arc, per signal */
    sim_stream_t noise[SIM_MAXSIG]; /* noise stream, per signal */
} track_t;

/* arcs of one station */
typedef struct {
    sim_arc_t* arc;
    int n, nmax;
} arcs_t;

/* The one place that decides which broadcast record is current (sim-truth.md
   section 4): v0 takes the record whose time of ephemeris is closest to the
   epoch, as seleph() does for a post-processing user. */
const eph_t* sim_current_brdc(const nav_t* nav, gtime_t teph, int sat) { return seleph(teph, sat, -1, nav); }

/* satellite position, velocity and clock of a broadcast record, as ephpos() ----*/
static void brdc_state(const eph_t* eph, gtime_t time, double* rs, double* dts) {
    double rst[3], dtst[1], var, tt = 1E-3;
    int i;

    eph2pos(time, eph, rs, dts, &var);
    eph2pos(timeadd(time, tt), eph, rst, dtst, &var);
    for (i = 0; i < 3; i++) {
        rs[i + 3] = (rst[i] - rs[i]) / tt;
    }
    dts[1] = (dtst[0] - dts[0]) / tt;
}
/* satellite position, velocity and clock at a time, and whether they are a truth --
 * A product also has values where it is no truth (truth = 0): across missing
 * epochs, before its first and after its last record, and with the clock of
 * the SP3 file. The light-time equation steps over such times on its way.
 * return : 0 = no value
 *-----------------------------------------------------------------------------*/
static int sat_state(const sim_cfg_t* cfg, const nav_t* nav, gtime_t time, gtime_t teph, int sat, double* rs,
                     double* dts, int* truth) {
    const eph_t* eph;
    int status;

    if (cfg->mode == SIM_ORB_FINAL) {
        /* a zero clock means "no precise clock", for which a user falls back
           to the broadcast clock: the product is no truth for that epoch */
        if (!peph2pos_ex(time, sat, nav, 0, rs, dts, NULL, &status) || dts[0] == 0.0) {
            return 0;
        }
        *truth = !status;
        return 1;
    }
    if (!(eph = sim_current_brdc(nav, teph, sat))) {
        return 0;
    }
    brdc_state(eph, time, rs, dts);
    *truth = 1;
    return 1;
}
int sim_sat_truth(const sim_cfg_t* cfg, const nav_t* nav, gtime_t time, gtime_t teph, int sat, double* rs,
                  double* dts) {
    int truth;

    return sat_state(cfg, nav, time, teph, sat, rs, dts, &truth) && truth;
}
int sim_sat_row(const sim_cfg_t* cfg, const nav_t* nav, gtime_t time, int sat, sim_satrow_t* row) {
    const eph_t* eph;
    double rs[6], dts[2], rb[6], db[2], ea[3], ec[3], er[3], rc[3], d[3], tk;
    int i;

    memset(row, 0, sizeof(*row));
    if (!sim_sat_truth(cfg, nav, time, time, sat, rs, dts)) {
        return 0;
    }
    for (i = 0; i < 3; i++) {
        row->rs[i] = rs[i];
    }
    if ((eph = sim_current_brdc(nav, time, sat))) {
        brdc_state(eph, time, rb, db);
        /* the clock polynomial of eph2pos(), before its relativistic term */
        tk = timediff(time, eph->toc);
        row->bclk = eph->f0 + eph->f1 * tk + eph->f2 * tk * tk;
        row->iode = eph->iode;
        row->svh = eph->svh;
    }
    /* the product clock: peph2pos() added -2 r.v / c^2 with this position and velocity */
    row->clk = cfg->mode == SIM_ORB_FINAL ? dts[0] + 2.0 * dot(rs, rs + 3, 3) / CLIGHT / CLIGHT : row->bclk;

    /* truth minus broadcast in the radial, along-track and cross-track axes that
       satpos_ssr() builds from the broadcast position and velocity */
    if (eph && normv3(rb + 3, ea)) {
        cross3(rb, rb + 3, rc);
        if (normv3(rc, ec)) {
            cross3(ea, ec, er);
            for (i = 0; i < 3; i++) {
                row->rb[i] = rb[i];
                d[i] = rs[i] - rb[i];
            }
            row->drac[0] = dot(er, d, 3);
            row->drac[1] = dot(ea, d, 3);
            row->drac[2] = dot(ec, d, 3);
            row->dclk = CLIGHT * (row->clk - row->bclk);
            row->has_brdc = 1;
        }
    }
    return 1;
}
/* true range and satellite clock of one link -----------------------------------
 * args   : gtime_t time     I   true receive time (GPST)
 *          gtime_t teph     I   observation epoch (selects the broadcast record)
 *          double *rho      O   geometric range with the Sagnac term (m)
 *          double *dts      O   satellite clock at the transmit time (s)
 *          double *el       O   elevation at the station (rad)
 * return : LINK_OBS (outputs set), LINK_BELOW the elevation mask, or
 *          LINK_NOTRUTH when the mode has no truth for the satellite at the
 *          transmit time
 *-----------------------------------------------------------------------------*/
static int link_geometry(const sim_cfg_t* cfg, const nav_t* nav, const sim_sta_t* sta, gtime_t time, gtime_t teph,
                         int sat, double* rho, double* dts, double* el) {
    double rs[6], clk[2], e[3], azel[2], tau = 0.075;
    int i, truth = 0;

    for (i = 0; i < LIGHTTIME_ITER; i++) {
        if (!sat_state(cfg, nav, timeadd(time, -tau), teph, sat, rs, clk, &truth) ||
            (*rho = geodist(rs, sta->rr, e)) <= 0.0) {
            return LINK_NOTRUTH;
        }
        if (i == 0 && satazel(sta->pos, e, azel) < cfg->elmask - EL_MARGIN) {
            return truth ? LINK_BELOW : LINK_NOTRUTH;
        }
        tau = *rho / CLIGHT;
    }
    if (!truth) {
        return LINK_NOTRUTH;
    }
    *dts = clk[0];
    *el = satazel(sta->pos, e, azel);
    return *el < cfg->elmask ? LINK_BELOW : LINK_OBS;
}
/* start the arcs of a satellite at epoch k ----------------------------------------*/
static int open_arcs(const sim_cfg_t* cfg, const sim_sta_t* sta, int sat, track_t* trk, arcs_t* arcs, int64_t k) {
    sim_arc_t* arc;
    int j;

    if (arcs->n + cfg->nsig > arcs->nmax) {
        int nmax = arcs->nmax ? arcs->nmax * 2 : 256;
        if (!(arc = (sim_arc_t*)realloc(arcs->arc, sizeof(sim_arc_t) * (size_t)nmax))) {
            return sim_error("out of memory");
        }
        arcs->arc = arc;
        arcs->nmax = nmax;
    }
    for (j = 0; j < cfg->nsig; j++) {
        arc = arcs->arc + arcs->n;
        arc->sat = sat;
        arc->sig = j;
        arc->id = ++trk->narc[j];
        arc->kstart = arc->kend = k;
        arc->n = sim_ambiguity(cfg, sta, sat, j, arc->id);
        arc->sreason = k == 0 ? SIM_ARC_START : trk->state == LINK_NOTRUTH ? SIM_ARC_NO_ORBIT_CLOCK : SIM_ARC_RISE;
        arc->ereason = SIM_ARC_END;
        trk->arc[j] = arcs->n++;
    }
    trk->open = 1;
    return 1;
}
/* end the arcs of a satellite: kend is their last epoch ---------------------------*/
static void close_arcs(const sim_cfg_t* cfg, track_t* trk, arcs_t* arcs, int64_t kend, int reason) {
    int j;

    for (j = 0; j < cfg->nsig; j++) {
        arcs->arc[trk->arc[j]].kend = kend;
        arcs->arc[trk->arc[j]].ereason = reason;
    }
    trk->open = 0;
}
/* RINEX options of one station ---------------------------------------------------*/
static void rinex_options(const sim_cfg_t* cfg, const sim_sta_t* sta, rnxopt_t* opt) {
    int i, j, k;

    memset(opt, 0, sizeof(*opt));
    opt->rnxver = 305;
    opt->navsys = cfg->navsys;
    opt->tint = (double)cfg->interval_ms * 1E-3;
    memset(opt->mask, '1', sizeof(opt->mask));
    snprintf(opt->prog, sizeof(opt->prog), "%s %s", MRTKLIB_SOFTNAME, MRTKLIB_VERSION_STRING);
    snprintf(opt->runby, sizeof(opt->runby), "mrtk sim");
    snprintf(opt->comment[0], sizeof(opt->comment[0]), "simulated observations");
    snprintf(opt->marker, sizeof(opt->marker), "%s", sta->name);
    snprintf(opt->markertype, sizeof(opt->markertype), "GEODETIC");
    snprintf(opt->rec[1], sizeof(opt->rec[1]), "%.20s", sta->receiver);
    snprintf(opt->ant[1], sizeof(opt->ant[1]), "%.20s", sta->antenna);
    for (i = 0; i < 3; i++) {
        opt->apppos[i] = sta->rr[i];
    }
    /* index 0 is GPS, the only system of this version */
    for (i = k = 0; i < cfg->nsig; i++) {
        for (j = 0; obs_kinds[j]; j++, k++) {
            snprintf(opt->tobs[0][k], sizeof(opt->tobs[0][k]), "%c%s", obs_kinds[j], cfg->sig[i].name + 1);
        }
    }
    opt->nobs[0] = k;
}
/* write the header, with the period start as its date ---------------------------
 * outrnxobsh() writes the time of the run, which would make two runs of the
 * same configuration differ. Every header line has 80 characters, so the date
 * field is at a fixed place.
 *-----------------------------------------------------------------------------*/
static int write_header(FILE* fp, const sim_cfg_t* cfg, const rnxopt_t* opt, const nav_t* nav) {
    gtime_t utc = gpst2utc(cfg->start);
    double ep[6];
    char line[RNX_LINE + 1], date[RNX_DATE_LEN + 1], field[RNX_DATE_LEN + 1];
    long end;

    if (fseek(fp, 0, SEEK_SET) || !outrnxobsh(fp, opt, nav) || (end = ftell(fp)) < 0) {
        return 0;
    }
    if (fseek(fp, RNX_LINE, SEEK_SET) || fread(line, 1, RNX_LINE, fp) != RNX_LINE ||
        strncmp(line + 60, "PGM / RUN BY / DATE", 19) || line[RNX_LINE - 1] != '\n') {
        return 0;
    }
    time2epoch(utc, ep);
    snprintf(date, sizeof(date), "%04.0f%02.0f%02.0f %02.0f%02.0f%02.0f UTC", ep[0], ep[1], ep[2], ep[3], ep[4],
             floor(ep[5]));
    snprintf(field, sizeof(field), "%-*s", RNX_DATE_LEN, date);
    if (fseek(fp, RNX_DATE_POS, SEEK_SET) || fwrite(field, 1, RNX_DATE_LEN, fp) != RNX_DATE_LEN ||
        fseek(fp, end, SEEK_SET)) {
        return 0;
    }
    return 1;
}
/* observations of one station ------------------------------------------------------
 * Walks the epochs of the whole period from its start, and writes the ones of
 * the run. It stops after the run once no arc of the run is open any more.
 *-----------------------------------------------------------------------------*/
static int station_pass(const sim_cfg_t* cfg, const nav_t* nav, const sim_satbias_t* sb, const sim_sta_t* sta, FILE* fp,
                        rnxopt_t* opt, obsd_t* data, track_t* trk, arcs_t* arcs, int64_t* nrec) {
    sim_clock_t clk;
    sim_arc_t* arc;
    obsd_t* obs;
    gtime_t tag;
    double dtr, rho, dts, el, range, ecode, ephase, rcode[SIM_MAXSIG], rphase[SIM_MAXSIG];
    int64_t k;
    int i, j, n, sat, state, nopen, first = 1;

    sim_clock_init(cfg, sta, &clk);
    sim_rcv_bias(cfg, sta, rcode, rphase);
    memset(trk, 0, sizeof(*trk) * (size_t)cfg->nsat);
    for (i = 0; i < cfg->nsat; i++) {
        for (j = 0; j < cfg->nsig; j++) {
            sim_noise_stream(cfg, sta, cfg->sat[i], j, &trk[i].noise[j]);
        }
    }
    for (k = 0; k < cfg->nepoch; k++) {
        tag = sim_epoch(cfg, k);
        dtr = sim_clock_step(&clk);

        for (i = n = nopen = 0; i < cfg->nsat; i++) {
            sat = cfg->sat[i];
            /* the epoch tag is the receiver clock reading: the observation is
               taken at the true time tag - dtr (sim-truth.md section 2) */
            state = link_geometry(cfg, nav, sta, timeadd(tag, -dtr), tag, sat, &rho, &dts, &el);

            if (trk[i].open && state != LINK_OBS) {
                close_arcs(cfg, trk + i, arcs, k - 1, state == LINK_NOTRUTH ? SIM_ARC_NO_ORBIT_CLOCK : SIM_ARC_SET);
            }
            /* an arc that starts after the run is not part of it */
            if (!trk[i].open && state == LINK_OBS && k < cfg->k1 && !open_arcs(cfg, sta, sat, trk + i, arcs, k)) {
                return 0;
            }
            trk[i].state = state;
            nopen += trk[i].open;

            if (state != LINK_OBS || k < cfg->k0 || k >= cfg->k1 || n >= MAXOBS) {
                continue;
            }
            range = rho + CLIGHT * (dtr - dts);

            obs = data + n++;
            memset(obs, 0, sizeof(*obs));
            obs->time = tag;
            obs->sat = (uint8_t)sat;
            obs->rcv = 1;
            for (j = 0; j < cfg->nsig; j++) {
                arc = arcs->arc + trk[i].arc[j];
                sim_noise(cfg, &trk[i].noise[j], k, el, &ecode, &ephase);
                obs->code[j] = cfg->sig[j].code;
                obs->P[j] = range + rcode[j] - sb->code[sat - 1][j] + ecode;
                obs->L[j] = (range + ephase) / cfg->sig[j].lambda + (double)arc->n + rphase[j] - sb->phase[sat - 1][j];
            }
        }
        if (n > 0) {
            if (!outrnxobsb(fp, opt, data, n, 0)) {
                return sim_error("%s: write error", sta->name);
            }
            if (first) {
                opt->tstart = tag;
                first = 0;
            }
            opt->tend = tag;
            *nrec += n;
        }
        if (k >= cfg->k1 - 1 && !nopen) {
            break;
        }
    }
    for (i = 0; i < cfg->nsat; i++) {
        if (trk[i].open) {
            close_arcs(cfg, trk + i, arcs, cfg->nepoch - 1, SIM_ARC_END);
        }
    }
    return 1;
}
/* observation file and arcs of one station -----------------------------------------*/
static int write_station(const sim_cfg_t* cfg, const nav_t* nav, const sim_satbias_t* sb, const sim_sta_t* sta,
                         FILE* farc, int64_t* nrec) {
    FILE* fp = NULL;
    rnxopt_t* opt;
    obsd_t* data;
    track_t* trk;
    arcs_t arcs = {0};
    char path[SIM_MAXPATH + SIM_MAXNAME + 16];
    long body;
    int stat = 0;

    snprintf(path, sizeof(path), "%s%cobs%c%s.rnx", cfg->outdir, FILEPATHSEP, FILEPATHSEP, sta->name);
    createdir(path);

    opt = (rnxopt_t*)calloc(1, sizeof(rnxopt_t));
    data = (obsd_t*)calloc(MAXOBS, sizeof(obsd_t));
    trk = (track_t*)calloc((size_t)cfg->nsat, sizeof(track_t));
    if (!opt || !data || !trk) {
        sim_error("out of memory");
        goto done;
    }
    if (!(fp = fopen(path, "w+x"))) { /* as the tables: a file that is there is not written over */
        sim_error("%s: cannot open the output file", path);
        goto done;
    }
    /* the header names the first and the last epoch with observations, known
       only after the body: write it now to reserve its place, again at the end */
    rinex_options(cfg, sta, opt);
    opt->tstart = sim_epoch(cfg, cfg->k0);
    opt->tend = sim_epoch(cfg, cfg->k1 - 1);
    if (!write_header(fp, cfg, opt, nav) || (body = ftell(fp)) < 0) {
        sim_error("%s: write error", path);
        goto done;
    }
    if (!station_pass(cfg, nav, sb, sta, fp, opt, data, trk, &arcs, nrec)) {
        goto done;
    }
    if (!write_header(fp, cfg, opt, nav) || ftell(fp) != body || fseek(fp, 0, SEEK_END)) {
        sim_error("%s: write error", path);
        goto done;
    }
    sim_write_arcs(farc, cfg, sta, arcs.arc, arcs.n);
    stat = 1;
done:
    if (fp && !sim_close(fp, path)) {
        stat = 0;
    }
    free(arcs.arc);
    free(opt);
    free(data);
    free(trk);
    return stat;
}
int sim_generate(const sim_cfg_t* cfg, const nav_t* nav, const sim_satbias_t* sb) {
    FILE* farc;
    int64_t nrec = 0, nepoch = cfg->k1 - cfg->k0;
    int i, stat = 1;

    if (!(farc = sim_table_open(cfg, SIM_TAB_ARCS))) {
        return 0;
    }
    for (i = 0; i < cfg->nsel && stat; i++) {
        stat = write_station(cfg, nav, sb, cfg->sta + cfg->sel[i], farc, &nrec);
    }
    if (!sim_close(farc, "arcs.csv") || !stat) {
        return 0;
    }
    printf("mrtk sim: %d station%s, %lld epoch%s, %lld satellite records -> %s\n", cfg->nsel, cfg->nsel == 1 ? "" : "s",
           (long long)nepoch, nepoch == 1 ? "" : "s", (long long)nrec, cfg->outdir);
    return 1;
}
