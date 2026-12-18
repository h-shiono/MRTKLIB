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
 *               functions the positioning engines use, so an observation
 *               agrees with what `mrtk post` models to the rounding of the
 *               observation file.
 *
 *-----------------------------------------------------------------------------*/
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "mrtklib/mrtk_const.h"
#include "mrtklib/mrtk_coords.h"
#include "mrtklib/mrtk_eph.h"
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

/* observation types written per signal, in file order: code and phase. Doppler
   ('D') and signal strength ('S') are added here. */
static const char obs_kinds[] = "CL";

/* length of a RINEX header line with its newline, and where the date of the
   line "PGM / RUN BY / DATE" (the second line) starts */
#define RNX_LINE 81
#define RNX_DATE_POS (RNX_LINE + 40)
#define RNX_DATE_LEN 20

/* the broadcast record that is current at an observation epoch -----------------
 * The one place that decides it (sim-truth.md section 4): v0 takes the record
 * whose time of ephemeris is closest to the epoch, as seleph() does for a
 * post-processing user. */
static const eph_t* current_brdc(const nav_t* nav, gtime_t teph, int sat) { return seleph(teph, sat, -1, nav); }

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
int sim_sat_truth(const sim_cfg_t* cfg, const nav_t* nav, gtime_t time, gtime_t teph, int sat, double* rs,
                  double* dts) {
    const eph_t* eph;

    if (cfg->mode == SIM_ORB_FINAL) {
        /* a zero clock means "no precise clock", for which a user falls back
           to the broadcast clock: the product is no truth for that epoch */
        return peph2pos(time, sat, nav, 0, rs, dts, NULL) && dts[0] != 0.0;
    }
    if (!(eph = current_brdc(nav, teph, sat))) {
        return 0;
    }
    brdc_state(eph, time, rs, dts);
    return 1;
}
/* true range and satellite clock of one link -----------------------------------
 * args   : gtime_t time     I   true receive time (GPST)
 *          gtime_t teph     I   observation epoch (selects the broadcast record)
 *          double *rho      O   geometric range with the Sagnac term (m)
 *          double *dts      O   satellite clock at the transmit time (s)
 *          double *azel     O   azimuth and elevation at the station (rad)
 * return : 1 = ok, 0 = no truth for the satellite at that time
 *-----------------------------------------------------------------------------*/
static int link_geometry(const sim_cfg_t* cfg, const nav_t* nav, const sim_sta_t* sta, gtime_t time, gtime_t teph,
                         int sat, double* rho, double* dts, double* azel) {
    double rs[6], clk[2], e[3], tau = 0.075;
    int i;

    for (i = 0; i < LIGHTTIME_ITER; i++) {
        if (!sim_sat_truth(cfg, nav, timeadd(time, -tau), teph, sat, rs, clk)) {
            return 0;
        }
        if ((*rho = geodist(rs, sta->rr, e)) <= 0.0) {
            return 0;
        }
        tau = *rho / CLIGHT;
    }
    *dts = clk[0];
    satazel(sta->pos, e, azel);
    return 1;
}
/* observations of one station at one epoch --------------------------------------
 * return : number of records in data[]
 *-----------------------------------------------------------------------------*/
static int station_epoch(const sim_cfg_t* cfg, const nav_t* nav, const sim_sta_t* sta, gtime_t tag, obsd_t* data) {
    obsd_t* obs;
    double rho, dts, azel[2], range;
    int i, sat, n = 0;

    for (sat = 1; sat <= MAXSAT && n < MAXOBS; sat++) {
        if (!(satsys(sat, NULL) & cfg->navsys)) {
            continue;
        }
        /* the receiver clock is exact until the receiver clock component is
           generated: the true receive time is the epoch tag */
        if (!link_geometry(cfg, nav, sta, tag, tag, sat, &rho, &dts, azel) || azel[1] < cfg->elmask) {
            continue;
        }
        range = rho - CLIGHT * dts;

        obs = data + n++;
        memset(obs, 0, sizeof(*obs));
        obs->time = tag;
        obs->sat = (uint8_t)sat;
        obs->rcv = 1;
        for (i = 0; i < cfg->nsig; i++) {
            obs->code[i] = cfg->sig[i].code;
            obs->P[i] = range;
            obs->L[i] = range / cfg->sig[i].lambda;
        }
    }
    return n;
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
/* observation file of one station -------------------------------------------------*/
static int write_station(const sim_cfg_t* cfg, const nav_t* nav, const sim_sta_t* sta, int64_t* nrec) {
    FILE* fp;
    rnxopt_t* opt;
    obsd_t* data;
    gtime_t tag;
    char path[SIM_MAXPATH + SIM_MAXNAME + 16];
    long body;
    int64_t k;
    int n, first = 1, stat = 0;

    snprintf(path, sizeof(path), "%s%cobs%c%s.rnx", cfg->outdir, FILEPATHSEP, FILEPATHSEP, sta->name);
    createdir(path);

    opt = (rnxopt_t*)calloc(1, sizeof(rnxopt_t));
    data = (obsd_t*)calloc(MAXOBS, sizeof(obsd_t));
    if (!opt || !data) {
        free(opt);
        free(data);
        return sim_error("out of memory");
    }
    if (!(fp = fopen(path, "w+"))) {
        free(opt);
        free(data);
        return sim_error("%s: cannot open the output file", path);
    }
    /* the header names the first and the last epoch with observations, known
       only after the body: write it now to reserve its place, again at the end */
    rinex_options(cfg, sta, opt);
    opt->tstart = sim_epoch(cfg, 0);
    opt->tend = sim_epoch(cfg, cfg->nepoch - 1);
    if (!write_header(fp, cfg, opt, nav) || (body = ftell(fp)) < 0) {
        goto done;
    }
    for (k = 0; k < cfg->nepoch; k++) {
        tag = sim_epoch(cfg, k);
        if ((n = station_epoch(cfg, nav, sta, tag, data)) <= 0) {
            continue;
        }
        if (!outrnxobsb(fp, opt, data, n, 0)) {
            goto done;
        }
        if (first) {
            opt->tstart = tag;
            first = 0;
        }
        opt->tend = tag;
        *nrec += n;
    }
    if (!write_header(fp, cfg, opt, nav) || ftell(fp) != body || fseek(fp, 0, SEEK_END)) {
        goto done;
    }
    stat = 1;
done:
    if (fclose(fp)) {
        stat = 0;
    }
    free(opt);
    free(data);
    return stat ? 1 : sim_error("%s: write error", path);
}
int sim_generate(const sim_cfg_t* cfg, const nav_t* nav) {
    int64_t nrec = 0;
    int i;

    for (i = 0; i < cfg->nsta; i++) {
        if (!write_station(cfg, nav, cfg->sta + i, &nrec)) {
            return 0;
        }
    }
    printf("mrtk sim: %d station%s, %lld epoch%s, %lld satellite records -> %s\n", cfg->nsta, cfg->nsta == 1 ? "" : "s",
           (long long)cfg->nepoch, cfg->nepoch == 1 ? "" : "s", (long long)nrec, cfg->outdir);
    return 1;
}
