/*------------------------------------------------------------------------------
 * sim.c : `mrtk sim`, a network-scale GNSS observation simulator
 *
 * Copyright (C) 2026, MRTKLIB Contributors, All rights reserved.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * description : Generates the observations of a network of stations from a
 *               configuration file, together with the truth they were composed
 *               from. Configuration and inputs: docs/reference/sim-input.md.
 *               Conventions and outputs: docs/reference/sim-truth.md.
 *
 *               This version writes error-free observations (geometric range
 *               and satellite clock) as RINEX 3.05. Every other component of
 *               the specification is rejected until it is implemented.
 *
 *-----------------------------------------------------------------------------*/
#include "sim.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "mrtklib/mrtk_cli.h"
#include "mrtklib/mrtk_rinex.h"

static const char* const usage[] = {
    "Usage: mrtk sim [options] <sim.toml>",
    "",
    "Simulate the GNSS observations of a network of stations.",
    "",
    "The configuration file names the period, the signals, the station file,",
    "the orbit and clock inputs and the output directory. Relative paths are",
    "resolved from the directory of the configuration file. A key that the",
    "specification does not define is an error.",
    "",
    "This version writes error-free observations (geometric range and",
    "satellite clock) of GPS L1C and L2W as RINEX 3.05, one file per station:",
    "<output.dir>/obs/<station>.rnx.",
    "",
    "Options:",
    "  -h, --help   Show this help",
    "",
    "Specification: docs/reference/sim-input.md, docs/reference/sim-truth.md",
    NULL,
};

int sim_error(const char* format, ...) {
    va_list arg;

    fputs("mrtk sim: ", stderr);
    va_start(arg, format);
    vfprintf(stderr, format, arg);
    va_end(arg);
    fputc('\n', stderr);
    return 0;
}
/* a file that cannot be opened is reported by name; the readers only count -----*/
static int readable(const char* path) {
    FILE* fp = fopen(path, "r");

    if (!fp) {
        return sim_error("%s: cannot open the input file", path);
    }
    fclose(fp);
    return 1;
}
/* the period must lie inside a product: outside it the interpolation of the
   positioning engines holds the last value or extrapolates ---------------------*/
static int covers(const sim_cfg_t* cfg, const char* what, gtime_t first, gtime_t last) {
    char t1[40], t2[40];

    if (timediff(sim_epoch(cfg, 0), first) >= 0.0 && timediff(sim_epoch(cfg, cfg->nepoch - 1), last) <= 0.0) {
        return 1;
    }
    time2str(first, t1, 0);
    time2str(last, t2, 0);
    return sim_error("%s: the period is not inside the %s (%s to %s)", cfg->path, what, t1, t2);
}
int sim_load_products(const sim_cfg_t* cfg, nav_t* nav) {
    int i;

    for (i = 0; i < cfg->nnav; i++) {
        if (!readable(cfg->nav[i])) {
            return 0;
        }
        if (readrnx(cfg->nav[i], 0, "", NULL, nav, NULL) <= 0) {
            return sim_error("%s: no navigation data", cfg->nav[i]);
        }
    }
    uniqnav(nav);
    if (nav->n <= 0) {
        return sim_error("%s: the navigation files have no ephemeris", cfg->path);
    }
    for (i = 0; i < cfg->nsp3; i++) {
        int ne = nav->ne;
        if (!readable(cfg->sp3[i])) {
            return 0;
        }
        readsp3(cfg->sp3[i], nav, 0);
        if (nav->ne <= ne) {
            return sim_error("%s: no precise ephemeris", cfg->sp3[i]);
        }
    }
    for (i = 0; i < cfg->nclk; i++) {
        if (!readable(cfg->clk[i])) {
            return 0;
        }
        if (readrnxc(cfg->clk[i], nav) <= 0) {
            return sim_error("%s: no precise clock", cfg->clk[i]);
        }
    }
    if (cfg->mode == SIM_ORB_FINAL) {
        if (nav->ne < 2 || nav->nc < 2) {
            return sim_error("%s: the orbit and clock products have fewer than two epochs", cfg->path);
        }
        return covers(cfg, "orbit product", nav->peph[0].time, nav->peph[nav->ne - 1].time) &&
               covers(cfg, "clock product", nav->pclk[0].time, nav->pclk[nav->nc - 1].time);
    }
    return 1;
}
/* mrtk sim -------------------------------------------------------------------*/
int mrtk_sim(int argc, char** argv) {
    sim_cfg_t* cfg;
    nav_t* nav;
    const char* file = NULL;
    int i, stat;

    for (i = 1; i < argc; i++) {
        if (mrtk_is_help_flag(argv[i])) {
            for (i = 0; usage[i]; i++) {
                fprintf(stderr, "%s\n", usage[i]);
            }
            return 0;
        }
        if (argv[i][0] == '-') {
            sim_error("unknown option '%s' (see mrtk sim --help)", argv[i]);
            return 1;
        }
        if (file) {
            sim_error("more than one configuration file (see mrtk sim --help)");
            return 1;
        }
        file = argv[i];
    }
    if (!file) {
        sim_error("no configuration file (see mrtk sim --help)");
        return 1;
    }
    cfg = (sim_cfg_t*)calloc(1, sizeof(sim_cfg_t));
    nav = (nav_t*)calloc(1, sizeof(nav_t));
    if (!cfg || !nav) {
        free(cfg);
        free(nav);
        sim_error("out of memory");
        return 1;
    }
    stat = sim_load_config(file, cfg) && sim_load_products(cfg, nav) && sim_generate(cfg, nav);

    freenav(nav, 0xFF);
    free(nav);
    sim_free_config(cfg);
    free(cfg);
    return stat ? 0 : 1;
}
