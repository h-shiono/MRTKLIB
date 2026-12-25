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
 *               This version generates GPS L1C and L2W with the receiver
 *               clock, code and phase biases, ionosphere, troposphere,
 *               multipath, noise, cycle slips and outages, each from a builtin
 *               model or from an external file, and integer ambiguities, and
 *               writes RINEX 3.05 with the truth tables and the manifest. What
 *               else the specification defines is rejected until it is
 *               implemented.
 *
 *-----------------------------------------------------------------------------*/
#include "sim.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "mrtklib/mrtk_cli.h"
#include "mrtklib/mrtk_rinex.h"

/* records on each side of an epoch that the orbit interpolation of the
   positioning engines uses (11 points, pephpos()) */
#define SP3_HALF 5

static const char* const usage[] = {
    "Usage: mrtk sim [options] <sim.toml>",
    "",
    "Simulate the GNSS observations of a network of stations, and write them",
    "with the truth they were composed from.",
    "",
    "The configuration file names the period, the signals, the station file,",
    "the orbit and clock inputs, the error components and the output",
    "directory. Relative paths are resolved from the directory of the",
    "configuration file. A key that the specification does not define is an",
    "error.",
    "",
    "This version generates GPS L1C and L2W from a final orbit and clock",
    "product or from the broadcast ephemeris, with the receiver clock, the",
    "satellite and receiver code and phase biases, the ionosphere, the",
    "troposphere, the multipath, the noise, the cycle slips and the outages,",
    "each from a builtin model or from an external file, and an integer",
    "ambiguity per arc. It writes RINEX 3.05, one file per station",
    "(obs/<station>.rnx), the truth tables and manifest.json.",
    "",
    "Options:",
    "  --stations <a>[,<b>...]  Generate only these stations",
    "  --span <start> <end>     Generate only the epochs with start <= epoch < end",
    "                           (GPST, YYYY-MM-DDThh:mm:ss[.sss], inside the period)",
    "  --output <dir>           Write to this directory instead of output.dir",
    "                           (relative to the working directory)",
    "  --overwrite              Replace the dataset in the output directory: remove",
    "                           the files that its manifest.json lists, then write",
    "  -h, --help               Show this help",
    "",
    "A part generated with --stations or --span has the records and the table",
    "rows that a run of the whole configuration has for it. The output",
    "directory must be empty unless --overwrite is given, so the parts of one",
    "configuration go to different directories (--output).",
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
void sim_warning(const char* format, ...) {
    va_list arg;

    fputs("mrtk sim: warning: ", stderr);
    va_start(arg, format);
    vfprintf(stderr, format, arg);
    va_end(arg);
    fputc('\n', stderr);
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
/* coordinate system of an SP3 file: columns 47 to 51 of its first line ----------*/
static int sp3_frame(const char* path, char* frame) {
    FILE* fp = fopen(path, "r");
    char line[128] = "";
    int i, n = 0;

    if (fp) {
        if (!fgets(line, sizeof(line), fp)) {
            line[0] = '\0';
        }
        fclose(fp);
    }
    if (line[0] != '#' || strlen(line) < 51) {
        return sim_error("%s: no coordinate system in the first line", path);
    }
    for (i = 46; i < 51; i++) {
        if (line[i] != ' ') {
            frame[n++] = line[i];
        }
    }
    frame[n] = '\0';
    return n > 0 ? 1 : sim_error("%s: no coordinate system in the first line", path);
}
/* number of orbit records before a time, as pephpos() counts them ----------------*/
static int records_before(const nav_t* nav, gtime_t time) {
    int i;

    for (i = 0; i < nav->ne && timediff(nav->peph[i].time, time) < 0.0; i++) {
    }
    return i;
}
/* warn of a period at the ends of the products -----------------------------------
 * Near the first and the last record of the orbit product the 11 points lie on one
 * side of the epoch. The truth is still what the positioning engines
 * interpolate, but less accurate as an orbit; files of the day before and
 * after avoid it.
 *-----------------------------------------------------------------------------*/
static void check_window(const sim_cfg_t* cfg, const nav_t* nav) {
    /* the transmit time of the first epoch is earlier than the epoch */
    int first = records_before(nav, timeadd(sim_epoch(cfg, 0), -0.1)) - 1;
    int last = records_before(nav, sim_epoch(cfg, cfg->nepoch - 1)) - 1;

    if (first < SP3_HALF) {
        sim_warning(
            "the period starts within %d records of the first one of the orbit product: "
            "the orbit interpolation is one-sided there",
            SP3_HALF);
    }
    /* the light time to a GPS satellite is less than 0.1 s */
    if (timediff(sim_epoch(cfg, 0), nav->peph[0].time) < 0.1 || timediff(sim_epoch(cfg, 0), nav->pclk[0].time) < 0.1) {
        sim_warning(
            "the period starts at the first record of a product: an observation whose transmit time is before that "
            "record has no truth and is not generated");
    }
    if (last + SP3_HALF >= nav->ne) {
        sim_warning(
            "the period ends within %d records of the last one of the orbit product: "
            "the orbit interpolation is one-sided there",
            SP3_HALF);
    }
}
/* 1 = the product misses epochs between two times that follow each other in it ---
 * Asked of peph2pos_ex() halfway between them, for the first satellite that has
 * a value there: the warning and the truth then follow one rule. A clock gap can
 * reach far beyond the orbit product, where no satellite has a value: only its
 * part inside that product is asked for.
 *-----------------------------------------------------------------------------*/
static int is_gap(const sim_cfg_t* cfg, const nav_t* nav, gtime_t t1, gtime_t t2, int flag) {
    double rs[6], dts[2];
    int i, status;

    if (timediff(t1, nav->peph[0].time) < 0.0) {
        t1 = nav->peph[0].time;
    }
    if (timediff(t2, nav->peph[nav->ne - 1].time) > 0.0) {
        t2 = nav->peph[nav->ne - 1].time;
    }
    if (timediff(t2, t1) <= 0.0) {
        return 0;
    }
    for (i = 0; i < cfg->nsat; i++) {
        if (peph2pos_ex(timeadd(t1, timediff(t2, t1) / 2.0), cfg->sat[i], nav, 0, rs, dts, NULL, &status)) {
            return (status & flag) != 0;
        }
    }
    return 0;
}
static void warn_gaps(const char* what, gtime_t t1, gtime_t t2, int n, const char* note) {
    char s1[40], s2[40], more[48] = "";

    time2str(t1, s1, 0);
    time2str(t2, s2, 0);
    if (n > 1) {
        snprintf(more, sizeof(more), " (the first of %d gaps)", n);
    }
    sim_warning("the %s product has no epoch between %s and %s%s: no satellite has a truth there%s", what, s1, s2, more,
                note);
}
/* first of the 11 records that pephpos() takes for a time ------------------------*/
static int window_start(const nav_t* nav, gtime_t time) {
    int i = records_before(nav, time) - 1 - SP3_HALF, imax = nav->ne - 2 * SP3_HALF - 1;

    return i < 0 ? 0 : (i > imax ? imax : i);
}
/* warn of missing epochs in the products ------------------------------------------
 * From the first row that a table can have to the last one. In the orbit
 * product also of those that only the interpolation window reaches: the truth
 * near them is a less accurate orbit.
 *-----------------------------------------------------------------------------*/
static void check_gaps(const sim_cfg_t* cfg, const nav_t* nav) {
    const int64_t* r = cfg->rate_ms;
    int64_t rate =
        r[SIM_RATE_SAT_ORBIT_CLOCK] > r[SIM_RATE_SAT_BIAS] ? r[SIM_RATE_SAT_ORBIT_CLOCK] : r[SIM_RATE_SAT_BIAS];
    gtime_t start, end;
    int i, n, first, last;

    if (cfg->source[SIM_COMP_IONOSPHERE] == SIM_SRC_BUILTIN && rate < r[SIM_RATE_IONO]) {
        rate = r[SIM_RATE_IONO];
    }
    start = timeadd(sim_epoch(cfg, 0), -(double)rate * 1E-3 - 0.1);
    end = timeadd(sim_epoch(cfg, cfg->nepoch - 1), (double)rate * 1E-3);
    last = window_start(nav, end) + 2 * SP3_HALF;

    for (i = window_start(nav, start), n = first = 0; i < last; i++) {
        if (is_gap(cfg, nav, nav->peph[i].time, nav->peph[i + 1].time, PEPH_ORB_GAP) && n++ == 0) {
            first = i;
        }
    }
    if (n > 0) {
        warn_gaps("orbit", nav->peph[first].time, nav->peph[first + 1].time, n,
                  ", and the orbit is less accurate near it");
    }
    for (i = n = first = 0; i + 1 < nav->nc; i++) {
        if (timediff(nav->pclk[i + 1].time, start) > 0.0 && timediff(nav->pclk[i].time, end) < 0.0 &&
            is_gap(cfg, nav, nav->pclk[i].time, nav->pclk[i + 1].time, PEPH_CLK_GAP) && n++ == 0) {
            first = i;
        }
    }
    if (n > 0) {
        warn_gaps("clock", nav->pclk[first].time, nav->pclk[first + 1].time, n, "");
    }
}
/* number of records that a product file holds by itself: -1 = error (reported) ---*/
static int file_records(const char* file, int clk) {
    nav_t* nav = (nav_t*)calloc(1, sizeof(nav_t));
    int n;

    if (!nav) {
        sim_error("out of memory");
        return -1;
    }
    if (clk) {
        n = readrnxc(file, nav);
    } else {
        readsp3(file, nav, 0);
        n = nav->ne;
    }
    freenav(nav, 0xFF);
    free(nav);
    return n;
}
/* read the navigation files and the products -------------------------------------------------
 * readsp3() and readrnxc() merge the records of one epoch, so a file that
 * repeats epochs of an earlier one need not add any: whether it holds records
 * is then asked of the file alone. They give the records of the file they
 * read the number 0 and merge in the order of that number, the later record
 * over the earlier one; the records read before get -1, so that the file
 * later in the list is the one used for a satellite and an epoch that two
 * files hold, whatever the order qsort() leaves equal records in.
 *-----------------------------------------------------------------------------*/
int sim_load_products(sim_cfg_t* cfg, nav_t* nav) {
    char frame[8];
    int i, j, n;

    for (i = 0; i < cfg->nnav; i++) {
        if (readrnx(cfg->nav[i], 0, "", NULL, nav, NULL) <= 0) {
            return sim_error("%s: no navigation data", cfg->nav[i]);
        }
    }
    uniqnav(nav);
    if (nav->n <= 0) {
        return sim_error("%s: the navigation files have no ephemeris", cfg->path);
    }
    for (i = 0; i < cfg->nsp3; i++) {
        if (!sp3_frame(cfg->sp3[i], frame)) {
            return 0;
        }
        /* the simulator transforms no coordinates: one frame for all */
        if (i > 0 && strcmp(frame, cfg->frame)) {
            return sim_error("%s: the coordinate system %s differs from %s of %s", cfg->sp3[i], frame, cfg->frame,
                             cfg->sp3[0]);
        }
        strcpy(cfg->frame, frame);
        for (j = 0; j < nav->ne; j++) {
            nav->peph[j].index = -1;
        }
        n = nav->ne;
        readsp3(cfg->sp3[i], nav, 0);
        if (nav->ne <= n && (n = file_records(cfg->sp3[i], 0)) <= 0) {
            return n < 0 ? 0 : sim_error("%s: no precise ephemeris", cfg->sp3[i]);
        }
    }
    for (i = 0; i < cfg->nclk; i++) {
        for (j = 0; j < nav->nc; j++) {
            nav->pclk[j].index = -1;
        }
        n = nav->nc;
        if (readrnxc(cfg->clk[i], nav) <= 0) {
            return sim_error("%s: no precise clock", cfg->clk[i]);
        }
        if (nav->nc <= n && (n = file_records(cfg->clk[i], 1)) <= 0) {
            return n < 0 ? 0 : sim_error("%s: no precise clock", cfg->clk[i]);
        }
    }
    if (cfg->mode != SIM_ORB_FINAL) {
        strcpy(cfg->frame, "WGS84"); /* the frame of the GPS broadcast ephemeris */
        return 1;
    }
    if (nav->ne < 2 * SP3_HALF + 1 || nav->nc < 2) {
        return sim_error("%s: the orbit product has fewer than %d epochs or the clock product fewer than two",
                         cfg->path, 2 * SP3_HALF + 1);
    }
    if (!covers(cfg, "orbit product", nav->peph[0].time, nav->peph[nav->ne - 1].time) ||
        !covers(cfg, "clock product", nav->pclk[0].time, nav->pclk[nav->nc - 1].time)) {
        return 0;
    }
    check_window(cfg, nav);
    check_gaps(cfg, nav);
    return 1;
}
/* mrtk sim -------------------------------------------------------------------*/
int mrtk_sim(int argc, char** argv) {
    sim_cfg_t* cfg;
    nav_t* nav;
    sim_satbias_t* sb;
    const char *file = NULL, *stations = NULL, *span[2] = {NULL, NULL}, *outdir = NULL;
    int i, overwrite = 0, stat;

    for (i = 1; i < argc; i++) {
        if (mrtk_is_help_flag(argv[i])) {
            for (i = 0; usage[i]; i++) {
                fprintf(stderr, "%s\n", usage[i]);
            }
            return 0;
        }
        if (!strcmp(argv[i], "--stations") && i + 1 < argc) {
            stations = argv[++i];
        } else if (!strcmp(argv[i], "--span") && i + 2 < argc) {
            span[0] = argv[++i];
            span[1] = argv[++i];
        } else if (!strcmp(argv[i], "--output") && i + 1 < argc) {
            outdir = argv[++i];
        } else if (!strcmp(argv[i], "--overwrite")) {
            overwrite = 1;
        } else if (!strcmp(argv[i], "--stations") || !strcmp(argv[i], "--span") || !strcmp(argv[i], "--output")) {
            sim_error("option '%s' needs %s (see mrtk sim --help)", argv[i],
                      !strcmp(argv[i], "--span") ? "two values" : "a value");
            return 1;
        } else if (argv[i][0] == '-') {
            sim_error("unknown option '%s' (see mrtk sim --help)", argv[i]);
            return 1;
        } else if (file) {
            sim_error("more than one configuration file (see mrtk sim --help)");
            return 1;
        } else {
            file = argv[i];
        }
    }
    if (!file) {
        sim_error("no configuration file (see mrtk sim --help)");
        return 1;
    }
    cfg = (sim_cfg_t*)calloc(1, sizeof(sim_cfg_t));
    nav = (nav_t*)calloc(1, sizeof(nav_t));
    sb = (sim_satbias_t*)calloc(1, sizeof(sim_satbias_t));
    if (!cfg || !nav || !sb) {
        free(cfg);
        free(nav);
        free(sb);
        sim_error("out of memory");
        return 1;
    }
    stat = sim_load_config(file, cfg);
    if (stat && outdir) {
        /* room for the name of a file of the dataset, as for output.dir */
        if (!*outdir || strlen(outdir) + SIM_MAXNAME + 16 > SIM_MAXPATH) {
            stat = sim_error("--output: the directory name is empty or too long");
        } else {
            strcpy(cfg->outdir, outdir);
        }
    }
    cfg->overwrite = overwrite;

    /* the inputs are read before the output directory is touched. The manifest
       is written first, with the status incomplete and the files of the run,
       and again when they are all written: a run that stops leaves a directory
       that says so, which --overwrite can replace */
    stat = stat && sim_select(cfg, stations, span[0], span[1]) && sim_load_series(cfg) && sim_load_products(cfg, nav) &&
           sim_load_events(cfg) && sim_prepare_output(cfg) && sim_write_manifest(cfg, 0);
    if (stat) {
        sim_satbias_init(cfg, sb);
        stat = sim_write_tables(cfg, nav, sb) && sim_generate(cfg, nav, sb) && sim_write_manifest(cfg, 1);
        if (!stat) {
            sim_error("%s: the dataset is incomplete, as its manifest says: run again with --overwrite", cfg->outdir);
        }
    }
    freenav(nav, 0xFF);
    free(nav);
    free(sb);
    sim_free_config(cfg);
    free(cfg);
    return stat ? 0 : 1;
}
