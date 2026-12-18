/*------------------------------------------------------------------------------
 * sim_model.c : builtin models of the `mrtk sim` observation simulator
 *
 * Copyright (C) 2026, MRTKLIB Contributors, All rights reserved.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * description : The builtin models of docs/reference/sim-input.md section 1.5:
 *               receiver clock, satellite and receiver biases, thermal noise
 *               and the integer ambiguity of an arc. Every value is a function
 *               of the seed and of the names it belongs to (station, satellite,
 *               signal, arc, epoch), so that it does not depend on which
 *               stations or which part of the period a run generates.
 *
 *-----------------------------------------------------------------------------*/
#include <math.h>
#include <string.h>

#include "mrtklib/mrtk_const.h"
#include "mrtklib/mrtk_obs.h"
#include "sim.h"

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
void sim_noise(const sim_cfg_t* cfg, const sim_stream_t* stream, int64_t k, double el, double* code, double* phase) {
    double scale = 1.0;

    *code = *phase = 0.0;
    if (cfg->source[SIM_COMP_NOISE] != SIM_SRC_BUILTIN) {
        return;
    }
    if (cfg->par.noise_cosecant) {
        scale = 1.0 / sin(el);
    }
    *code = cfg->par.noise_code * scale * sim_normal(stream, (uint64_t)k, 0);
    *phase = cfg->par.noise_phase * scale * sim_normal(stream, (uint64_t)k, 1);
}
