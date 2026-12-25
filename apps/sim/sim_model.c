/*------------------------------------------------------------------------------
 * sim_model.c : builtin models of the `mrtk sim` observation simulator
 *
 * Copyright (C) 2026, MRTKLIB Contributors, All rights reserved.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * description : The builtin models of docs/reference/sim-input.md section 1.5:
 *               receiver clock, satellite and receiver biases, ionosphere,
 *               troposphere, multipath, thermal noise and the integer ambiguity
 *               of an arc. Every value is a function of the seed and of the
 *               names it belongs to (station, satellite, signal, arc, epoch), so
 *               that it does not depend on which stations or which part of the
 *               period a run generates.
 *
 *-----------------------------------------------------------------------------*/
#include <math.h>
#include <string.h>

#include "mrtklib/mrtk_atmos.h"
#include "mrtklib/mrtk_const.h"
#include "mrtklib/mrtk_obs.h"
#include "sim.h"

#define TROPO_NODE 30000    /* spacing of the nodes of the zenith wet delay (ms) */
#define TROPO_HUMIDITY 0.7  /* relative humidity of the mean zenith wet delay */
#define IONO_SHELL_KM 350.0 /* height of the ionospheric shell */
#define IONO_PEAK_H 14.0    /* local time of the largest vertical TEC */

/* signals of the clock datum IF(C1W,C2W) */
static const char* const datum_signal[2] = {"L1W", "L2W"};

/* stream of a builtin component ----------------------------------------------*/
static void comp_stream(const sim_cfg_t* cfg, int comp, const char* station, int sat, const char* signal,
                        sim_stream_t* stream) {
    char id[8] = "";

    if (sat > 0) {
        satno2id(sat, id);
    }
    sim_stream(cfg->seed, sim_comp_name(comp), station, id, signal, 0, stream);
}
void sim_satbias_init(const sim_cfg_t* cfg, sim_satbias_t* sb) {
    sim_stream_t stream;
    const double freq[2] = {FREQ1, FREQ2};
    double gamma = (FREQ1 / FREQ2) * (FREQ1 / FREQ2);
    int i, j, k, sat;

    memset(sb, 0, sizeof(*sb));

    for (i = 0; i < cfg->nsat; i++) {
        sat = cfg->sat[i];
        if (cfg->source[SIM_COMP_SAT_CODE_BIAS] == SIM_SRC_BUILTIN) {
            /* the product clock is that of IF(C1W,C2W): the two biases cancel
               in that combination, d_C2W = (f_L1 / f_L2)^2 d_C1W */
            comp_stream(cfg, SIM_COMP_SAT_CODE_BIAS, "", sat, datum_signal[0], &stream);
            sb->datum[sat - 1][0] = cfg->par.sat_code_sigma * sim_normal(&stream, 0, 0);
            sb->datum[sat - 1][1] = gamma * sb->datum[sat - 1][0];

            for (j = 0; j < cfg->nsig; j++) {
                for (k = 0; k < 2 && cfg->sig[j].freq != freq[k]; k++) {
                }
                if (k >= 2) {
                    continue; /* no signal of this version is off the datum frequencies */
                }
                sb->code[sat - 1][j] = sb->datum[sat - 1][k];
                if (strcmp(cfg->sig[j].name, datum_signal[k])) {
                    comp_stream(cfg, SIM_COMP_SAT_CODE_BIAS, "", sat, cfg->sig[j].name, &stream);
                    sb->code[sat - 1][j] += cfg->par.sat_code_intra * sim_normal(&stream, 0, 0);
                }
            }
        }
        if (cfg->source[SIM_COMP_SAT_PHASE_BIAS] == SIM_SRC_BUILTIN) {
            for (j = 0; j < cfg->nsig; j++) {
                comp_stream(cfg, SIM_COMP_SAT_PHASE_BIAS, "", sat, cfg->sig[j].name, &stream);
                sb->phase[sat - 1][j] = sim_uniform(&stream, 0, 0) - 0.5;
            }
        }
    }
}
void sim_rcv_bias(const sim_cfg_t* cfg, const sim_sta_t* sta, double* code, double* phase) {
    sim_stream_t stream;
    int j;

    for (j = 0; j < cfg->nsig; j++) {
        code[j] = phase[j] = 0.0;
        if (cfg->source[SIM_COMP_RCV_CODE_BIAS] == SIM_SRC_BUILTIN) {
            comp_stream(cfg, SIM_COMP_RCV_CODE_BIAS, sta->name, 0, cfg->sig[j].name, &stream);
            code[j] = cfg->par.rcv_code_sigma * sim_normal(&stream, 0, 0);
        }
        if (cfg->source[SIM_COMP_RCV_PHASE_BIAS] == SIM_SRC_BUILTIN) {
            comp_stream(cfg, SIM_COMP_RCV_PHASE_BIAS, sta->name, 0, cfg->sig[j].name, &stream);
            phase[j] = sim_uniform(&stream, 0, 0) - 0.5;
        }
    }
}
void sim_clock_init(const sim_cfg_t* cfg, const sim_sta_t* sta, sim_clock_t* clk) {
    memset(clk, 0, sizeof(*clk));
    if (cfg->source[SIM_COMP_RCV_CLOCK] != SIM_SRC_BUILTIN) {
        return;
    }
    clk->on = 1;
    comp_stream(cfg, SIM_COMP_RCV_CLOCK, sta->name, 0, "", &clk->stream);
    clk->sigma = cfg->par.clk_sigma;
    clk->phi = exp(-(double)cfg->interval_ms * 1E-3 / cfg->par.clk_tau);
    clk->q = clk->sigma * sqrt(1.0 - clk->phi * clk->phi);
}
double sim_clock_step(sim_clock_t* clk) {
    double n;

    if (!clk->on) {
        return 0.0;
    }
    /* the driving noise of step k is a function of k, and the state is the sum
       of the steps from 0: a run that starts later repeats them */
    n = sim_normal(&clk->stream, (uint64_t)clk->k, 0);
    clk->x = clk->k == 0 ? clk->sigma * n : clk->phi * clk->x + clk->q * n;
    clk->k++;
    return clk->x;
}
int64_t sim_ambiguity(const sim_cfg_t* cfg, const sim_sta_t* sta, int sat, int sig, int arc) {
    sim_stream_t stream;
    char id[8];

    satno2id(sat, id);
    sim_stream(cfg->seed, "ambiguity", sta->name, id, cfg->sig[sig].name, arc, &stream);
    return sim_integer(&stream, 0, 0, -SIM_AMB_MAX, SIM_AMB_MAX);
}
void sim_noise_stream(const sim_cfg_t* cfg, const sim_sta_t* sta, int sat, int sig, sim_stream_t* stream) {
    comp_stream(cfg, SIM_COMP_NOISE, sta->name, sat, cfg->sig[sig].name, stream);
}
/* factor of a standard deviation at an elevation -------------------------------*/
static double err_scale(const sim_err_t* err, double el) { return err->cosecant ? 1.0 / sin(el) : 1.0; }

void sim_noise(const sim_cfg_t* cfg, const sim_sta_t* sta, const sim_stream_t* stream, int64_t k, double el,
               double* code, double* phase) {
    double scale;

    *code = *phase = 0.0;
    if (cfg->source[SIM_COMP_NOISE] == SIM_SRC_NONE) {
        return;
    }
    scale = err_scale(&sta->noise, el);
    *code = sta->noise.code * scale * sim_normal(stream, (uint64_t)k, 0);
    *phase = sta->noise.phase * scale * sim_normal(stream, (uint64_t)k, 1);
}
void sim_mp_init(const sim_cfg_t* cfg, const sim_sta_t* sta, int sat, int sig, sim_mp_t* mp) {
    memset(mp, 0, sizeof(*mp));
    comp_stream(cfg, SIM_COMP_MULTIPATH, sta->name, sat, cfg->sig[sig].name, &mp->stream);
    mp->phi = exp(-(double)cfg->interval_ms * 1E-3 / sta->mp.tau);
    mp->q = sqrt(1.0 - mp->phi * mp->phi);
}
void sim_mp_step(int64_t k, sim_mp_t* mp) {
    double phi = k ? mp->phi : 0.0, q = k ? mp->q : 1.0;

    mp->code = phi * mp->code + q * sim_normal(&mp->stream, (uint64_t)k, 0);
    mp->phase = phi * mp->phase + q * sim_normal(&mp->stream, (uint64_t)k, 1);
}
void sim_mp_value(const sim_sta_t* sta, const sim_mp_t* mp, double el, double* code, double* phase) {
    double scale = err_scale(&sta->mp, el);

    *code = sta->mp.code * scale * mp->code;
    *phase = sta->mp.phase * scale * mp->phase;
}
void sim_tropo_init(const sim_cfg_t* cfg, const sim_sta_t* sta, sim_tropo_t* trp) {
    memset(trp, 0, sizeof(*trp));
    comp_stream(cfg, SIM_COMP_TROPOSPHERE, sta->name, 0, "", &trp->stream);
    trp->sigma = cfg->par.zwd_sigma;
    trp->phi = exp(-TROPO_NODE * 1E-3 / cfg->par.zwd_tau);
    trp->q = trp->sigma * sqrt(1.0 - trp->phi * trp->phi);
    trp->x[0] = trp->x[1] = trp->sigma * sim_normal(&trp->stream, 0, 0);
}
/* Saastamoinen in the standard atmosphere, as the positioning engines take it ---*/
static double saastamoinen(const sim_sta_t* sta, double humidity) {
    static const gtime_t time = {0}; /* the model does not depend on it */
    static const double zenith[2] = {0.0, PI / 2.0};

    return tropmodel(time, sta->pos, zenith, humidity);
}
double sim_zhd(const sim_sta_t* sta) { return saastamoinen(sta, 0.0); }

int sim_zenith(const sim_cfg_t* cfg, const sim_sta_t* sta, int64_t ms, sim_tropo_t* trp, sim_zenith_t* zen) {
    double val[SIM_MAXVAL], w;

    memset(zen, 0, sizeof(*zen));
    if (cfg->source[SIM_COMP_TROPOSPHERE] == SIM_SRC_NONE) {
        return 1;
    }
    zen->zhd = sim_zhd(sta);

    if (cfg->source[SIM_COMP_TROPOSPHERE] == SIM_SRC_EXTERNAL) {
        if (!sim_series_eval(cfg, SIM_COMP_TROPOSPHERE, sta, 0, 0, ms, val)) {
            return 0;
        }
        zen->zwd = val[0];
        zen->grad_n = val[1];
        zen->grad_e = val[2];
        return 1;
    }
    while (trp->k * TROPO_NODE < ms) {
        trp->k++;
        trp->x[0] = trp->x[1];
        trp->x[1] = trp->phi * trp->x[0] + trp->q * sim_normal(&trp->stream, (uint64_t)trp->k, 0);
    }
    w = trp->k == 0 ? 1.0 : (double)(ms - (trp->k - 1) * TROPO_NODE) / TROPO_NODE;
    zen->zwd = saastamoinen(sta, TROPO_HUMIDITY) - zen->zhd + trp->x[0] + (trp->x[1] - trp->x[0]) * w;
    zen->grad_n = cfg->par.grad_n;
    zen->grad_e = cfg->par.grad_e;
    return 1;
}
double sim_slant(const sim_cfg_t* cfg, const sim_sta_t* sta, const sim_gmf_t* gmf, gtime_t time, const double* azel,
                 const sim_zenith_t* zen) {
    double maph, mapw, mjd;

    if (cfg->mapf == SIM_MAPF_NMF) {
        maph = tropmapf(time, sta->pos, azel, &mapw);
    } else {
        mjd = 40587.0 + ((double)time.time + time.sec) / 86400.0;
        maph = sim_gmf(gmf, mjd, azel[1], &mapw);
    }
    return maph * zen->zhd + mapw * zen->zwd +
           mapw / tan(azel[1]) * (zen->grad_n * cos(azel[0]) + zen->grad_e * sin(azel[0]));
}
double sim_stec(const sim_cfg_t* cfg, const double* pos, gtime_t time, const double* azel) {
    double posp[3] = {0}, slant, hour, vtec;

    slant = ionppp(pos, azel, RE_WGS84 / 1E3, IONO_SHELL_KM, posp);
    hour = ((double)(time.time % 86400) + time.sec) / 3600.0 + posp[1] * R2D / 15.0;
    vtec = cos(2.0 * PI * (hour - IONO_PEAK_H) / 24.0);
    vtec = cfg->par.vtec_min + cfg->par.vtec_amp * (vtec > 0.0 ? vtec : 0.0);
    return slant * vtec;
}
