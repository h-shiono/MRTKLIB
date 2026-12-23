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
    sim_mp_t mp[SIM_MAXSIG];        /* multipath, per signal */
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
 *          double elmin     I   smallest elevation of an observation (rad)
 *          double *rho      O   geometric range with the Sagnac term (m)
 *          double *dts      O   satellite clock at the transmit time (s)
 *          double *azel     O   azimuth and elevation at the station (rad)
 * return : LINK_OBS (outputs set), LINK_BELOW that elevation, or
 *          LINK_NOTRUTH when the mode has no truth for the satellite at the
 *          transmit time
 *-----------------------------------------------------------------------------*/
static int link_geometry(const sim_cfg_t* cfg, const nav_t* nav, const sim_sta_t* sta, gtime_t time, gtime_t teph,
                         int sat, double elmin, double* rho, double* dts, double* azel) {
    double rs[6], clk[2], e[3], tau = 0.075;
    int i, truth = 0;

    for (i = 0; i < LIGHTTIME_ITER; i++) {
        if (!sat_state(cfg, nav, timeadd(time, -tau), teph, sat, rs, clk, &truth) ||
            (*rho = geodist(rs, sta->rr, e)) <= 0.0) {
            return LINK_NOTRUTH;
        }
        if (i == 0 && satazel(sta->pos, e, azel) < elmin - EL_MARGIN) {
            return truth ? LINK_BELOW : LINK_NOTRUTH;
        }
        tau = *rho / CLIGHT;
    }
    if (!truth) {
        return LINK_NOTRUTH;
    }
    *dts = clk[0];
    return satazel(sta->pos, e, azel) < elmin ? LINK_BELOW : LINK_OBS;
}
int sim_sat_azel(const sim_cfg_t* cfg, const nav_t* nav, const sim_sta_t* sta, gtime_t time, int sat, double* azel) {
    double rho, dts;

    return link_geometry(cfg, nav, sta, time, time, sat, 0.0, &rho, &dts, azel) == LINK_OBS && azel[1] > 0.0;
}
/* a value of a component at an epoch: of its external series, or a constant ------*/
static int comp_value(const sim_cfg_t* cfg, int comp, const sim_sta_t* sta, int sat, int sig, int64_t ms,
                      double constant, double* val) {
    if (cfg->source[comp] == SIM_SRC_EXTERNAL) {
        return sim_series_eval(cfg, comp, sta, sat, sig, ms, val);
    }
    *val = constant;
    return 1;
}
/* ionospheric delay of a signal at the frequency of L1: 40.3E16 / f^2 per TECU --*/
static double iono_delay(double stec, double freq) { return 40.3E16 * stec / freq / freq; }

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
/* atmosphere of a station at an epoch */
typedef struct {
    sim_gmf_t gmf;
    sim_tropo_t tropo;
    sim_zenith_t zen;
} atmos_t;

/* delays that the atmosphere and the multipath add to the observations of a link --
 * args   : double *azel     I   azimuth and elevation (rad)
 *          double *dcode    O   delay of the code per signal (m)
 *          double *dphase   O   delay of the phase per signal (m)
 * return : 0 = an external series has no value (reported)
 *-----------------------------------------------------------------------------*/
static int link_delay(const sim_cfg_t* cfg, const sim_sta_t* sta, const atmos_t* atm, const track_t* trk, int64_t k,
                      int sat, const double* azel, double* dcode, double* dphase) {
    gtime_t tag = sim_epoch(cfg, k);
    double trop = 0.0, stec = 0.0, ion, mcode, mphase;
    int j;

    if (cfg->source[SIM_COMP_TROPOSPHERE] != SIM_SRC_NONE) {
        trop = sim_slant(cfg, sta, &atm->gmf, tag, azel, &atm->zen);
    }
    if (cfg->source[SIM_COMP_IONOSPHERE] == SIM_SRC_BUILTIN) {
        stec = sim_stec(cfg, sta->pos, tag, azel);
    } else if (cfg->source[SIM_COMP_IONOSPHERE] == SIM_SRC_EXTERNAL &&
               !sim_series_eval(cfg, SIM_COMP_IONOSPHERE, sta, sat, 0, k * cfg->interval_ms, &stec)) {
        return 0;
    }
    for (j = 0; j < cfg->nsig; j++) {
        mcode = mphase = 0.0;
        if (cfg->source[SIM_COMP_MULTIPATH] != SIM_SRC_NONE) {
            sim_mp_value(sta, &trk->mp[j], azel[1], &mcode, &mphase);
        }
        ion = iono_delay(stec, cfg->sig[j].freq);
        dcode[j] = trop + ion + mcode;
        dphase[j] = trop - ion + mphase;
    }
    return 1;
}
/* biases of a station at an epoch, per signal ------------------------------------*/
static int station_bias(const sim_cfg_t* cfg, const sim_sta_t* sta, int64_t ms, const double (*builtin)[SIM_MAXSIG],
                        double* code, double* phase) {
    int j;

    for (j = 0; j < cfg->nsig; j++) {
        if (!comp_value(cfg, SIM_COMP_RCV_CODE_BIAS, sta, 0, j, ms, builtin[0][j], code + j) ||
            !comp_value(cfg, SIM_COMP_RCV_PHASE_BIAS, sta, 0, j, ms, builtin[1][j], phase + j)) {
            return 0;
        }
    }
    return 1;
}
/* smallest zenith wet delay of a station in the observations of a run */
typedef struct {
    double zwd;
    int64_t ms;           /* its epoch, the first of equal ones */
    int64_t nneg, nepoch; /* epochs with a negative one, and all */
} wet_t;

static void add_wet(wet_t* wet, double zwd, int64_t ms) {
    if (!wet->nepoch || zwd < wet->zwd) {
        wet->zwd = zwd;
        wet->ms = ms;
    }
    wet->nneg += zwd < 0.0;
    wet->nepoch++;
}
/* a negative wet delay is what the configuration asks for, so the dataset is
   generated, but no real atmosphere has one -------------------------------------*/
static void warn_wet(const sim_cfg_t* cfg, const sim_sta_t* sta, const wet_t* wet) {
    char epoch[24];

    if (wet->nneg <= 0) {
        return;
    }
    sim_time_str(cfg, wet->ms, epoch);
    sim_warning("station %s: the zenith wet delay is negative at %lld of %lld epochs, smallest value %.4f m at %s%s",
                sta->name, (long long)wet->nneg, (long long)wet->nepoch, wet->zwd, epoch,
                cfg->source[SIM_COMP_TROPOSPHERE] == SIM_SRC_BUILTIN ? " (a smaller sigma_m avoids it)" : "");
}
/* observations of one station ------------------------------------------------------
 * Walks the epochs of the whole period from its start, and writes the ones of
 * the run. It stops after the run once no arc of the run is open any more.
 *-----------------------------------------------------------------------------*/
static int station_pass(const sim_cfg_t* cfg, const nav_t* nav, const sim_satbias_t* sb, const sim_sta_t* sta, FILE* fp,
                        rnxopt_t* opt, obsd_t* data, track_t* trk, arcs_t* arcs, int64_t* nrec) {
    sim_clock_t clk;
    atmos_t atm;
    wet_t wet = {0};
    sim_arc_t* arc;
    obsd_t* obs;
    gtime_t tag;
    double dtr, rho, dts, azel[2], range, ecode, ephase, scode, sphase;
    double rbias[2][SIM_MAXSIG], rcode[SIM_MAXSIG], rphase[SIM_MAXSIG], dcode[SIM_MAXSIG], dphase[SIM_MAXSIG];
    int64_t k, ms;
    int i, j, n, sat, state, nopen, first = 1, multipath = cfg->source[SIM_COMP_MULTIPATH] != SIM_SRC_NONE;

    sim_clock_init(cfg, sta, &clk);
    sim_rcv_bias(cfg, sta, rbias[0], rbias[1]);
    sim_gmf_init(sta->pos, &atm.gmf);
    sim_tropo_init(cfg, sta, &atm.tropo);
    memset(trk, 0, sizeof(*trk) * (size_t)cfg->nsat);
    for (i = 0; i < cfg->nsat; i++) {
        for (j = 0; j < cfg->nsig; j++) {
            sim_noise_stream(cfg, sta, cfg->sat[i], j, &trk[i].noise[j]);
            if (multipath) {
                sim_mp_init(cfg, sta, cfg->sat[i], j, &trk[i].mp[j]);
            }
        }
    }
    for (k = 0; k < cfg->nepoch; k++) {
        tag = sim_epoch(cfg, k);
        ms = k * cfg->interval_ms;
        if (!comp_value(cfg, SIM_COMP_RCV_CLOCK, sta, 0, 0, ms, sim_clock_step(&clk), &dtr)) {
            return 0;
        }
        for (i = n = nopen = 0; i < cfg->nsat; i++) {
            sat = cfg->sat[i];
            /* the multipath of every satellite runs through the period, in view
               or not, so that it depends on nothing but the epoch */
            for (j = 0; multipath && j < cfg->nsig; j++) {
                sim_mp_step(k, &trk[i].mp[j]);
            }
            /* the epoch tag is the receiver clock reading: the observation is
               taken at the true time tag - dtr (sim-truth.md section 2) */
            state = link_geometry(cfg, nav, sta, timeadd(tag, -dtr), tag, sat, cfg->elmask, &rho, &dts, azel);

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

            /* what the station has at the epoch, for its first satellite */
            if (n == 0) {
                if (!station_bias(cfg, sta, ms, (const double (*)[SIM_MAXSIG])rbias, rcode, rphase) ||
                    !sim_zenith(cfg, sta, ms, &atm.tropo, &atm.zen)) {
                    return 0;
                }
                add_wet(&wet, atm.zen.zwd, ms);
            }
            if (!link_delay(cfg, sta, &atm, trk + i, k, sat, azel, dcode, dphase)) {
                return 0;
            }
            obs = data + n++;
            memset(obs, 0, sizeof(*obs));
            obs->time = tag;
            obs->sat = (uint8_t)sat;
            obs->rcv = 1;
            for (j = 0; j < cfg->nsig; j++) {
                if (!comp_value(cfg, SIM_COMP_SAT_CODE_BIAS, NULL, sat, j, ms, sb->code[sat - 1][j], &scode) ||
                    !comp_value(cfg, SIM_COMP_SAT_PHASE_BIAS, NULL, sat, j, ms, sb->phase[sat - 1][j], &sphase)) {
                    return 0;
                }
                arc = arcs->arc + trk[i].arc[j];
                sim_noise(cfg, sta, &trk[i].noise[j], k, azel[1], &ecode, &ephase);
                ecode += dcode[j];
                ephase += dphase[j];
                obs->code[j] = cfg->sig[j].code;
                obs->P[j] = range + rcode[j] - scode + ecode;
                obs->L[j] = (range + ephase) / cfg->sig[j].lambda + (double)arc->n + rphase[j] - sphase;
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
    warn_wet(cfg, sta, &wet);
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
