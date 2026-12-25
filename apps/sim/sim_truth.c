/*------------------------------------------------------------------------------
 * sim_truth.c : truth output of the `mrtk sim` observation simulator
 *
 * Copyright (C) 2026, MRTKLIB Contributors, All rights reserved.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * description : The dataset directory, the truth tables and the manifest of
 *               docs/reference/sim-truth.md section 5. A table holds the rows
 *               of the part that the run generates and nothing else: those
 *               that one run of the whole configuration writes for it.
 *
 *-----------------------------------------------------------------------------*/
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "mrtklib/mrtk_const.h"
#include "mrtklib/mrtk_sys.h"
#include "mrtklib/mrtk_version.h"
#include "sim.h"

#define MANIFEST "manifest.json"
#define MANIFEST_TMP MANIFEST ".tmp"   /* a manifest is written under this name and renamed */
#define MAXMANIFEST (64 * 1024 * 1024) /* max size of a manifest that --overwrite reads (bytes) */
#define MAXENTRY (SIM_MAXNAME + 16)    /* max length of a file name of a dataset, terminator included */
#define ROW_LEAD_MS 100                /* rows before the first epoch: light time, 10 ms of receiver clock */

static const char* const table_names[SIM_NTAB] = {
    "stations.csv",  "sat_orbit_clock.csv", "iode_changes.csv", "sat_bias.csv",
    "rcv_clock.csv", "rcv_bias.csv",        "tropo.csv",        "iono.csv",
    "arcs.csv",      "slips.csv",           "outages.csv",
};
static const char* const table_headers[SIM_NTAB] = {
    "station,x_m,y_m,z_m,antenna,receiver,tier",
    "epoch,sat,x_m,y_m,z_m,clk_s,iode,health,bx_m,by_m,bz_m,bclk_s,d_radial_m,d_along_m,d_cross_m,d_clk_m",
    "epoch,sat,iode_old,iode_new",
    "epoch,sat,signal,role,code_bias_m,phase_bias_cyc",
    "epoch,station,clk_s",
    "epoch,station,signal,code_bias_m,phase_bias_cyc",
    "epoch,station,zhd_m,zwd_m,grad_n_m,grad_e_m",
    "epoch,station,sat,stec_tecu",
    "station,sat,signal,arc_id,start,end,n_cyc,start_reason,end_reason",
    "epoch,station,sat,signal,arc_from,arc_to,delta_n_cyc,lli_flagged",
    "station,start,end,kind",
};
static const char* const reason_names[] = {"start",  "rise",           "set", "no_orbit_clock", "slip",
                                           "outage", "receiver_reset", "end"};
static const char* const interp_names[] = {"hold", "linear", "cubic"};
static const char* const source_names[] = {"none", "builtin", "external"};
static const char* const rate_names[SIM_NRATE] = {"sat_orbit_clock", "sat_bias", "rcv_bias", "tropo", "iono"};
static const char status_complete[] = "\"status\": \"complete\"";
static const char status_incomplete[] = "\"status\": \"incomplete\"";

/* names of the files of a dataset, relative to its directory, with '/' */
typedef struct {
    char (*name)[MAXENTRY];
    int n, nmax;
} names_t;

static int builtin(const sim_cfg_t* cfg, int comp) { return cfg->source[comp] == SIM_SRC_BUILTIN; }

/* whether a run of the configuration writes a table --------------------------------*/
static int table_written(const sim_cfg_t* cfg, int tab) {
    switch (tab) {
        case SIM_TAB_SAT_BIAS:
            return builtin(cfg, SIM_COMP_SAT_CODE_BIAS) || builtin(cfg, SIM_COMP_SAT_PHASE_BIAS);
        case SIM_TAB_RCV_CLOCK:
            return builtin(cfg, SIM_COMP_RCV_CLOCK);
        case SIM_TAB_RCV_BIAS:
            return builtin(cfg, SIM_COMP_RCV_CODE_BIAS) || builtin(cfg, SIM_COMP_RCV_PHASE_BIAS);
        case SIM_TAB_TROPO: /* the hydrostatic delay is a builtin model with both sources */
            return cfg->source[SIM_COMP_TROPOSPHERE] != SIM_SRC_NONE;
        case SIM_TAB_IONO:
            return builtin(cfg, SIM_COMP_IONOSPHERE);
        case SIM_TAB_OUTAGES:
            return cfg->source[SIM_COMP_OUTAGES] != SIM_SRC_NONE;
        default:
            return 1;
    }
}
/* path of a file of the dataset ------------------------------------------------------*/
static void dataset_path(const sim_cfg_t* cfg, const char* name, char* path, size_t size) {
    char* p;

    snprintf(path, size, "%s%c%s", cfg->outdir, FILEPATHSEP, name);
    for (p = path + strlen(cfg->outdir) + 1; *p; p++) {
        if (*p == '/') {
            *p = FILEPATHSEP;
        }
    }
}
static int add_name(names_t* names, const char* name) {
    char (*tmp)[MAXENTRY];

    if (names->n >= names->nmax) {
        int nmax = names->nmax ? names->nmax * 2 : 64;
        if (!(tmp = realloc(names->name, sizeof(*tmp) * (size_t)nmax))) {
            return sim_error("out of memory");
        }
        names->name = tmp;
        names->nmax = nmax;
    }
    snprintf(names->name[names->n++], MAXENTRY, "%s", name);
    return 1;
}
static int has_name(const names_t* names, const char* name) {
    int i;

    for (i = 0; i < names->n && strcmp(names->name[i], name); i++) {
    }
    return i < names->n;
}
/* the files this run writes, the manifest excepted -----------------------------------*/
static int run_files(const sim_cfg_t* cfg, names_t* tables, names_t* obs) {
    char name[MAXENTRY];
    int i;

    for (i = 0; i < SIM_NTAB; i++) {
        if (table_written(cfg, i) && !add_name(tables, table_names[i])) {
            return 0;
        }
    }
    for (i = 0; i < cfg->nsel; i++) {
        snprintf(name, sizeof(name), "obs/%s.rnx", cfg->sta[cfg->sel[i]].name);
        if (!add_name(obs, name)) {
            return 0;
        }
    }
    return 1;
}
/* a file name that a manifest of mrtk sim can list -----------------------------------*/
static int dataset_name(const char* name) {
    size_t i, n = strlen(name);

    for (i = 0; i < SIM_NTAB; i++) {
        if (!strcmp(name, table_names[i])) {
            return 1;
        }
    }
    if (n < 9 || n - 8 >= SIM_MAXNAME || strncmp(name, "obs/", 4) || strcmp(name + n - 4, ".rnx")) {
        return 0;
    }
    for (i = 4; i < n - 4; i++) {
        if (!isalnum((unsigned char)name[i]) && name[i] != '_' && name[i] != '-') {
            return 0;
        }
    }
    return 1;
}
/* the strings of every JSON array `"key": [...]` of a manifest ------------------------
 * The manifest is one that this program wrote: strings without escapes, in
 * arrays of strings. Anything else is refused.
 *-----------------------------------------------------------------------------*/
static int manifest_strings(const char* text, const char* key, names_t* names) {
    const char *p = text, *q;
    char pattern[32], name[MAXENTRY];

    snprintf(pattern, sizeof(pattern), "\"%s\": [", key);
    while ((p = strstr(p, pattern))) {
        p += strlen(pattern);
        while (*p != ']') {
            if (*p != '"' || !(q = strchr(p + 1, '"')) || q - p - 1 >= MAXENTRY) {
                return 0;
            }
            snprintf(name, sizeof(name), "%.*s", (int)(q - p - 1), p + 1);
            if (!dataset_name(name) || !add_name(names, name)) {
                return 0;
            }
            p = q + 1;
            if (*p == ',' && p[1] == ' ') {
                p += 2;
            } else if (*p != ']') {
                return 0;
            }
        }
    }
    return 1;
}
/* the manifest of the output directory and the files that it lists ---------------------
 * return : the text of the manifest, to be freed; NULL = no manifest, or not
 *          one of mrtk sim (reported)
 *-----------------------------------------------------------------------------*/
static char* manifest_read(const sim_cfg_t* cfg, names_t* names) {
    FILE* fp;
    char path[SIM_MAXPATH + MAXENTRY], *text;
    long size;
    int stat;

    dataset_path(cfg, MANIFEST, path, sizeof(path));
    if (!(fp = fopen(path, "rb"))) {
        sim_error("%s: the output directory is not empty and has no " MANIFEST
                  ": --overwrite removes only the files that a manifest lists",
                  cfg->outdir);
        return NULL;
    }
    if (fseek(fp, 0, SEEK_END) || (size = ftell(fp)) < 0 || size > MAXMANIFEST || fseek(fp, 0, SEEK_SET) ||
        !(text = (char*)malloc((size_t)size + 1))) {
        fclose(fp);
        sim_error("%s: cannot read the manifest", path);
        return NULL;
    }
    stat = fread(text, 1, (size_t)size, fp) == (size_t)size;
    fclose(fp);
    text[size] = '\0';

    if (!stat || !strstr(text, "\"spec\": \"" SIM_SPEC_TRUTH "\"") || !manifest_strings(text, "tables", names) ||
        !manifest_strings(text, "files", names)) {
        free(text);
        sim_error("%s: not a manifest that mrtk sim wrote: nothing is removed", path);
        return NULL;
    }
    return text;
}
/* open the file that becomes the manifest ---------------------------------------------------
 * An entry of that name, left by a run that stopped or put there by someone
 * else, is removed, of a link the link only, and the file is created: the
 * simulator never writes through an entry that it finds in the directory.
 *-----------------------------------------------------------------------------*/
static FILE* manifest_open(const sim_cfg_t* cfg) {
    FILE* fp;
    char tmp[SIM_MAXPATH + MAXENTRY];

    dataset_path(cfg, MANIFEST_TMP, tmp, sizeof(tmp));
    createdir(tmp);
    remove(tmp);
    if (!(fp = fopen(tmp, "wx"))) {
        sim_error("%s: cannot open the output file", tmp);
    }
    return fp;
}
/* put the manifest in place -----------------------------------------------------------------
 * The file is renamed onto the manifest, which POSIX does in one step: a run
 * that stops, or a disk that is full, leaves the manifest that was there and
 * never a part of one. On failure the file stays where it is, as after a run
 * that stopped: the next run removes it, and when another run that started at
 * the same time took the name, the file is not this run's to remove.
 *-----------------------------------------------------------------------------*/
static int manifest_close(const sim_cfg_t* cfg, FILE* fp, int stat) {
    char path[SIM_MAXPATH + MAXENTRY], tmp[SIM_MAXPATH + MAXENTRY];

    dataset_path(cfg, MANIFEST, path, sizeof(path));
    dataset_path(cfg, MANIFEST_TMP, tmp, sizeof(tmp));
    if (!(sim_close(fp, tmp) && stat)) {
        return 0;
    }
    if (rename(tmp, path)) {
        return sim_error("%s: cannot replace the manifest", path);
    }
    return 1;
}
/* mark the manifest of the output directory incomplete --------------------------------------
 * Done before a file of the dataset in the directory is removed: from then on
 * the directory does not hold what its manifest describes.
 *-----------------------------------------------------------------------------*/
static int manifest_mark(const sim_cfg_t* cfg, const char* text) {
    FILE* fp;
    const char* p = strstr(text, status_complete);

    if (!p) {
        return 1; /* the run that wrote it did not finish */
    }
    if (!(fp = manifest_open(cfg))) {
        return 0;
    }
    fprintf(fp, "%.*s%s%s", (int)(p - text), text, status_incomplete, p + strlen(status_complete));
    return manifest_close(cfg, fp, 1);
}
/* number of entries of a directory: 0 also when it does not exist, -1 = error -----------
 * A file left by a run that stopped while it wrote a manifest does not count.
 *-----------------------------------------------------------------------------*/
static int count_entries(const char* dir) {
    DIR* dp;
    struct dirent* entry;
    int n = 0;

    if (!(dp = opendir(dir))) {
        return errno == ENOENT ? 0 : -1;
    }
    while ((entry = readdir(dp))) {
        if (strcmp(entry->d_name, ".") && strcmp(entry->d_name, "..") && strcmp(entry->d_name, MANIFEST_TMP)) {
            n++;
        }
    }
    closedir(dp);
    return n;
}
/* 1 = the directory has an entry of that name, also one that cannot be opened: a link to nothing */
static int entry_exists(const char* path) {
    struct stat st;

    return !lstat(path, &st);
}
int sim_prepare_output(const sim_cfg_t* cfg) {
    names_t old = {0}, tables = {0}, obs = {0};
    const names_t* list[2] = {&tables, &obs};
    char path[SIM_MAXPATH + MAXENTRY], *text = NULL;
    int i, j, n, stat = 0;

    if ((n = count_entries(cfg->outdir)) < 0) {
        return sim_error("%s: cannot read the output directory", cfg->outdir);
    }
    if (n == 0) {
        return 1;
    }
    if (!cfg->overwrite) {
        return sim_error("%s: the output directory is not empty (--overwrite replaces the dataset in it)", cfg->outdir);
    }
    if (!(text = manifest_read(cfg, &old)) || !run_files(cfg, &tables, &obs)) {
        goto done;
    }
    /* a file that the run would write over and that the manifest does not list
       is not a file of the dataset: refuse before anything is removed */
    for (i = 0; i < 2; i++) {
        for (j = 0; j < list[i]->n; j++) {
            dataset_path(cfg, list[i]->name[j], path, sizeof(path));
            if (!has_name(&old, list[i]->name[j]) && entry_exists(path)) {
                sim_error("%s: exists and is not listed in the manifest of the output directory: nothing is removed",
                          path);
                goto done;
            }
        }
    }
    /* the manifest stays, marked incomplete, until the one of this run
       replaces it: an interrupted run of before listed files that it had not
       written yet */
    if (!manifest_mark(cfg, text)) {
        goto done;
    }
    for (i = 0; i < old.n; i++) {
        dataset_path(cfg, old.name[i], path, sizeof(path));
        if (remove(path) && errno != ENOENT) {
            sim_error("%s: cannot remove the file", path);
            goto done;
        }
    }
    stat = 1;
done:
    free(text);
    free(old.name);
    free(tables.name);
    free(obs.name);
    return stat;
}
FILE* sim_table_open(const sim_cfg_t* cfg, int tab) {
    FILE* fp;
    char path[SIM_MAXPATH + MAXENTRY];

    dataset_path(cfg, table_names[tab], path, sizeof(path));
    createdir(path);
    /* no file of the run is in the directory when the run starts
       (sim_prepare_output()): one that is there now is not written over */
    if (!(fp = fopen(path, "wx"))) {
        sim_error("%s: cannot open the output file", path);
        return NULL;
    }
    fprintf(fp, "%s\n", table_headers[tab]);
    return fp;
}
int sim_close(FILE* fp, const char* name) {
    int err = ferror(fp);

    if (fclose(fp) || err) {
        return sim_error("%s: write error", name);
    }
    return 1;
}
/* arcs.csv ------------------------------------------------------------------------------*/
static const sim_cfg_t* sort_cfg; /* configuration of the arcs being sorted */

static int cmp_arc(const void* p1, const void* p2) {
    const sim_arc_t *a = (const sim_arc_t*)p1, *b = (const sim_arc_t*)p2;
    char id[2][8];
    int c;

    satno2id(a->sat, id[0]);
    satno2id(b->sat, id[1]);
    if ((c = strcmp(id[0], id[1])) || (c = strcmp(sort_cfg->sig[a->sig].name, sort_cfg->sig[b->sig].name))) {
        return c;
    }
    return a->id - b->id;
}
void sim_write_arcs(FILE* fp, const sim_cfg_t* cfg, const sim_sta_t* sta, sim_arc_t* arcs, int n) {
    char id[8], t1[24], t2[24];
    int i;

    sort_cfg = cfg;
    qsort(arcs, (size_t)n, sizeof(sim_arc_t), cmp_arc);

    for (i = 0; i < n; i++) {
        /* the arcs of the run are the ones with an epoch in it; their bounds
           are those of the whole period */
        if (arcs[i].kstart >= cfg->k1 || arcs[i].kend < cfg->k0) {
            continue;
        }
        satno2id(arcs[i].sat, id);
        sim_time_str(cfg, arcs[i].kstart * cfg->interval_ms, t1);
        sim_time_str(cfg, arcs[i].kend * cfg->interval_ms, t2);
        fprintf(fp, "%s,%s,%s,%d,%s,%s,%lld,%s,%s\n", sta->name, id, cfg->sig[arcs[i].sig].name, arcs[i].id, t1, t2,
                (long long)arcs[i].n, reason_names[arcs[i].sreason], reason_names[arcs[i].ereason]);
    }
}
/* slips.csv -----------------------------------------------------------------------------*/
static int cmp_slip(const void* p1, const void* p2) {
    const sim_slip_t *a = (const sim_slip_t*)p1, *b = (const sim_slip_t*)p2;
    char id[2][8];
    int c;

    if (a->k != b->k) {
        return a->k < b->k ? -1 : 1;
    }
    if (a->ista != b->ista) {
        return a->ista - b->ista; /* sel[] has the order of the names */
    }
    satno2id(a->sat, id[0]);
    satno2id(b->sat, id[1]);
    if ((c = strcmp(id[0], id[1]))) {
        return c;
    }
    return strcmp(sort_cfg->sig[a->sig].name, sort_cfg->sig[b->sig].name);
}
int sim_write_slips(const sim_cfg_t* cfg, sim_slip_t* slips, int n) {
    FILE* fp;
    char id[8], epoch[24];
    int i;

    if (!(fp = sim_table_open(cfg, SIM_TAB_SLIPS))) {
        return 0;
    }
    sort_cfg = cfg;
    if (n > 0) {
        qsort(slips, (size_t)n, sizeof(sim_slip_t), cmp_slip);
    }
    for (i = 0; i < n; i++) {
        satno2id(slips[i].sat, id);
        sim_time_str(cfg, slips[i].k * cfg->interval_ms, epoch);
        fprintf(fp, "%s,%s,%s,%s,%d,%d,%lld,%s\n", epoch, cfg->sta[cfg->sel[slips[i].ista]].name, id,
                cfg->sig[slips[i].sig].name, slips[i].arc - 1, slips[i].arc, (long long)slips[i].delta,
                slips[i].lli ? "true" : "false");
    }
    return sim_close(fp, table_names[SIM_TAB_SLIPS]);
}
/* outages.csv: the outages that act on an epoch of the run ---------------------------------*/
static void write_outages(FILE* fp, const sim_cfg_t* cfg) {
    const sim_events_t* ev;
    const sim_outage_t* o;
    char t1[24], t2[24];
    int64_t last;
    int i, j;

    for (i = 0; i < cfg->nsel; i++) {
        ev = cfg->events + cfg->sel[i];
        for (j = 0; j < ev->nout; j++) {
            o = ev->out + j;
            /* a reset without a lost epoch acts on the first epoch after it */
            last = o->k1 > o->k0 ? o->k1 - 1 : o->k0;
            if (o->k0 >= cfg->k1 || last < cfg->k0) {
                continue;
            }
            sim_time_str(cfg, o->start, t1);
            sim_time_str(cfg, o->end, t2);
            fprintf(fp, "%s,%s,%s,%s\n", cfg->sta[cfg->sel[i]].name, t1, t2, sim_outage_name(o->kind));
        }
    }
}
/* the points of a table grid that a run writes ------------------------------------------
 * Grids are counted from the period start. The rows of a run go from the last
 * point at least ROW_LEAD_MS before its first observation epoch to the first
 * point at or after its last one. The lead is there because the truth of an
 * observation is the satellite at the transmit time, a light time before the
 * epoch: with it, every observation of the run lies between two rows. The first
 * row of a run of the whole period is earlier than the period start.
 *-----------------------------------------------------------------------------*/
static void grid_range(const sim_cfg_t* cfg, int64_t rate, int64_t* first, int64_t* last) {
    int64_t lead = cfg->k0 * cfg->interval_ms - ROW_LEAD_MS;

    *first = (lead >= 0 ? lead / rate : -((-lead + rate - 1) / rate)) * rate;
    *last = ((cfg->k1 - 1) * cfg->interval_ms + rate - 1) / rate * rate;
}

/* stations.csv ---------------------------------------------------------------------------*/
static void write_stations(FILE* fp, const sim_cfg_t* cfg) {
    const sim_sta_t* sta;
    int i;

    for (i = 0; i < cfg->nsel; i++) {
        sta = cfg->sta + cfg->sel[i];
        fprintf(fp, "%s,%s,%s,%s,%s,%s,%s\n", sta->name, sta->xyz[0], sta->xyz[1], sta->xyz[2], sta->antenna,
                sta->receiver, sta->tier);
    }
}
/* sat_orbit_clock.csv --------------------------------------------------------------------*/
static void write_sat_orbit_clock(FILE* fp, const sim_cfg_t* cfg, const nav_t* nav) {
    sim_satrow_t row;
    int64_t ms, last, rate = cfg->rate_ms[SIM_RATE_SAT_ORBIT_CLOCK];
    char id[8], epoch[24];
    int i;

    for (grid_range(cfg, rate, &ms, &last); ms <= last; ms += rate) {
        sim_time_str(cfg, ms, epoch);
        for (i = 0; i < cfg->nsat; i++) {
            if (!sim_sat_row(cfg, nav, sim_time(cfg, ms), cfg->sat[i], &row)) {
                continue;
            }
            satno2id(cfg->sat[i], id);
            fprintf(fp, "%s,%s,%.6f,%.6f,%.6f,%.15e", epoch, id, row.rs[0], row.rs[1], row.rs[2], row.clk);
            if (row.has_brdc) {
                fprintf(fp, ",%d,%d,%.6f,%.6f,%.6f,%.15e,%.6f,%.6f,%.6f,%.6f\n", row.iode, row.svh, row.rb[0],
                        row.rb[1], row.rb[2], row.bclk, row.drac[0], row.drac[1], row.drac[2], row.dclk);
            } else {
                fprintf(fp, ",,,,,,,,,,\n");
            }
        }
    }
}
/* iode_changes.csv -------------------------------------------------------------------------*/
static void write_iode_changes(FILE* fp, const sim_cfg_t* cfg, const nav_t* nav, const eph_t** prev) {
    const eph_t* eph;
    int64_t k, kfirst, klast, first, last;
    char id[8], epoch[24], old[16], new[16];
    int i;

    /* the changes within the rows of sat_orbit_clock.csv: the epochs of the
       observation grid after its first row, to the first one at or after its
       last row (the first row can be earlier than the period start) */
    grid_range(cfg, cfg->rate_ms[SIM_RATE_SAT_ORBIT_CLOCK], &first, &last);
    kfirst = first >= 0 ? first / cfg->interval_ms : -((-first + cfg->interval_ms - 1) / cfg->interval_ms);
    klast = (last + cfg->interval_ms - 1) / cfg->interval_ms;

    for (k = kfirst; k <= klast; k++) {
        for (i = 0; i < cfg->nsat; i++) {
            eph = sim_current_brdc(nav, sim_epoch(cfg, k), cfg->sat[i]);

            /* the first epoch of the loop only sets what the next one is compared with */
            if (k > kfirst && eph != prev[i] &&
                (!eph || !prev[i] || eph->iode != prev[i]->iode || timediff(eph->toe, prev[i]->toe) != 0.0)) {
                satno2id(cfg->sat[i], id);
                sim_time_str(cfg, k * cfg->interval_ms, epoch);
                old[0] = new[0] = '\0';
                if (prev[i]) {
                    snprintf(old, sizeof(old), "%d", prev[i]->iode);
                }
                if (eph) {
                    snprintf(new, sizeof(new), "%d", eph->iode);
                }
                fprintf(fp, "%s,%s,%s,%s\n", epoch, id, old, new);
            }
            prev[i] = eph;
        }
    }
}
/* sat_bias.csv -------------------------------------------------------------------------------*/
static void write_sat_bias(FILE* fp, const sim_cfg_t* cfg, const nav_t* nav, const sim_satbias_t* sb) {
    static const char* const datum[2] = {"L1W", "L2W"};
    struct {
        const char* name;
        int sig, datum; /* index of the observed signal or of the datum signal, -1 = not that */
    } list[SIM_MAXSIG + 2], tmp;
    int64_t ms, last, rate = cfg->rate_ms[SIM_RATE_SAT_BIAS];
    double rs[6], dts[2];
    char id[8], epoch[24];
    int i, j, n = 0, sat, code = builtin(cfg, SIM_COMP_SAT_CODE_BIAS), phase = builtin(cfg, SIM_COMP_SAT_PHASE_BIAS);

    /* the observed signals and, for the code biases, the signals of the clock
       datum that are not observed; in the order of their names */
    for (i = 0; i < cfg->nsig; i++, n++) {
        list[n].name = cfg->sig[i].name;
        list[n].sig = i;
        list[n].datum = -1;
    }
    for (i = 0; code && i < 2; i++) {
        for (j = 0; j < cfg->nsig && strcmp(cfg->sig[j].name, datum[i]); j++) {
        }
        if (j >= cfg->nsig) {
            list[n].name = datum[i];
            list[n].sig = -1;
            list[n++].datum = i;
        }
    }
    for (i = 1; i < n; i++) {
        for (j = i; j > 0 && strcmp(list[j - 1].name, list[j].name) > 0; j--) {
            tmp = list[j];
            list[j] = list[j - 1];
            list[j - 1] = tmp;
        }
    }
    for (grid_range(cfg, rate, &ms, &last); ms <= last; ms += rate) {
        sim_time_str(cfg, ms, epoch);
        for (i = 0; i < cfg->nsat; i++) {
            sat = cfg->sat[i];
            /* the satellites of sat_orbit_clock.csv at that epoch */
            if (!sim_sat_truth(cfg, nav, sim_time(cfg, ms), sim_time(cfg, ms), sat, rs, dts)) {
                continue;
            }
            satno2id(sat, id);
            for (j = 0; j < n; j++) {
                fprintf(fp, "%s,%s,%s,%s,", epoch, id, list[j].name, list[j].sig >= 0 ? "obs" : "datum");
                if (code) {
                    fprintf(fp, "%.6f",
                            list[j].sig >= 0 ? sb->code[sat - 1][list[j].sig] : sb->datum[sat - 1][list[j].datum]);
                }
                fputc(',', fp);
                if (phase && list[j].sig >= 0) {
                    fprintf(fp, "%.6f", sb->phase[sat - 1][list[j].sig]);
                }
                fputc('\n', fp);
            }
        }
    }
}
/* rcv_clock.csv ------------------------------------------------------------------------------
 * Ordered by epoch, so the clocks of all stations are stepped together.
 *-----------------------------------------------------------------------------*/
static void write_rcv_clock(FILE* fp, const sim_cfg_t* cfg, sim_clock_t* clk) {
    int64_t k;
    double dtr;
    char epoch[24];
    int i;

    for (i = 0; i < cfg->nsel; i++) {
        sim_clock_init(cfg, cfg->sta + cfg->sel[i], clk + i);
    }
    for (k = 0; k < cfg->k1; k++) {
        if (k >= cfg->k0) {
            sim_time_str(cfg, k * cfg->interval_ms, epoch);
        }
        for (i = 0; i < cfg->nsel; i++) {
            dtr = sim_clock_step(clk + i);
            if (k >= cfg->k0) {
                fprintf(fp, "%s,%s,%.15e\n", epoch, cfg->sta[cfg->sel[i]].name, dtr);
            }
        }
    }
}
/* rcv_bias.csv -------------------------------------------------------------------------------*/
static void write_rcv_bias(FILE* fp, const sim_cfg_t* cfg, double (*bias)[2][SIM_MAXSIG]) {
    int64_t ms, last, rate = cfg->rate_ms[SIM_RATE_RCV_BIAS];
    char epoch[24];
    int i, j, sig, code = builtin(cfg, SIM_COMP_RCV_CODE_BIAS), phase = builtin(cfg, SIM_COMP_RCV_PHASE_BIAS);

    for (i = 0; i < cfg->nsel; i++) {
        sim_rcv_bias(cfg, cfg->sta + cfg->sel[i], bias[i][0], bias[i][1]);
    }
    for (grid_range(cfg, rate, &ms, &last); ms <= last; ms += rate) {
        sim_time_str(cfg, ms, epoch);
        for (i = 0; i < cfg->nsel; i++) {
            for (j = 0; j < cfg->nsig; j++) {
                sig = cfg->sigorder[j];
                fprintf(fp, "%s,%s,%s,", epoch, cfg->sta[cfg->sel[i]].name, cfg->sig[sig].name);
                if (code) {
                    fprintf(fp, "%.6f", bias[i][0][sig]);
                }
                fputc(',', fp);
                if (phase) {
                    fprintf(fp, "%.6f", bias[i][1][sig]);
                }
                fputc('\n', fp);
            }
        }
    }
}
/* tropo.csv ----------------------------------------------------------------------------------
 * With an external source the hydrostatic delay alone: the rest is in the input file.
 *-----------------------------------------------------------------------------*/
static void write_tropo(FILE* fp, const sim_cfg_t* cfg, sim_tropo_t* trp) {
    const sim_sta_t* sta;
    sim_zenith_t zen;
    int64_t ms, last, rate = cfg->rate_ms[SIM_RATE_TROPO];
    char epoch[24];
    int i;

    for (i = 0; i < cfg->nsel; i++) {
        sim_tropo_init(cfg, cfg->sta + cfg->sel[i], trp + i);
    }
    for (grid_range(cfg, rate, &ms, &last); ms <= last; ms += rate) {
        sim_time_str(cfg, ms, epoch);
        for (i = 0; i < cfg->nsel; i++) {
            sta = cfg->sta + cfg->sel[i];
            if (builtin(cfg, SIM_COMP_TROPOSPHERE)) {
                sim_zenith(cfg, sta, ms, trp + i, &zen);
                fprintf(fp, "%s,%s,%.6f,%.6f,%.6f,%.6f\n", epoch, sta->name, zen.zhd, zen.zwd, zen.grad_n, zen.grad_e);
            } else {
                fprintf(fp, "%s,%s,%.6f,,,\n", epoch, sta->name, sim_zhd(sta));
            }
        }
    }
}
/* iono.csv -----------------------------------------------------------------------------------*/
static void write_iono(FILE* fp, const sim_cfg_t* cfg, const nav_t* nav) {
    const sim_sta_t* sta;
    int64_t ms, last, rate = cfg->rate_ms[SIM_RATE_IONO];
    gtime_t time;
    double azel[2];
    char id[8], epoch[24];
    int i, j;

    for (grid_range(cfg, rate, &ms, &last); ms <= last; ms += rate) {
        time = sim_time(cfg, ms);
        sim_time_str(cfg, ms, epoch);
        for (i = 0; i < cfg->nsel; i++) {
            sta = cfg->sta + cfg->sel[i];
            for (j = 0; j < cfg->nsat; j++) {
                if (sim_sat_azel(cfg, nav, sta, time, cfg->sat[j], azel)) {
                    satno2id(cfg->sat[j], id);
                    fprintf(fp, "%s,%s,%s,%.6f\n", epoch, sta->name, id, sim_stec(cfg, sta->pos, time, azel));
                }
            }
        }
    }
}
int sim_write_tables(const sim_cfg_t* cfg, const nav_t* nav, const sim_satbias_t* sb) {
    FILE* fp;
    const eph_t** prev = (const eph_t**)calloc((size_t)cfg->nsat, sizeof(eph_t*));
    sim_clock_t* clk = (sim_clock_t*)calloc((size_t)cfg->nsel, sizeof(sim_clock_t));
    sim_tropo_t* trp = (sim_tropo_t*)calloc((size_t)cfg->nsel, sizeof(sim_tropo_t));
    double (*bias)[2][SIM_MAXSIG] = calloc((size_t)cfg->nsel, sizeof(*bias));
    int tab, stat = 0;

    if (!prev || !clk || !trp || !bias) {
        sim_error("out of memory");
        goto done;
    }
    for (tab = 0; tab < SIM_NTAB; tab++) {
        if (tab == SIM_TAB_ARCS || tab == SIM_TAB_SLIPS || !table_written(cfg, tab)) {
            continue; /* arcs.csv and slips.csv come out of the observation pass */
        }
        if (!(fp = sim_table_open(cfg, tab))) {
            goto done;
        }
        switch (tab) {
            case SIM_TAB_STATIONS:
                write_stations(fp, cfg);
                break;
            case SIM_TAB_SAT_ORBIT_CLOCK:
                write_sat_orbit_clock(fp, cfg, nav);
                break;
            case SIM_TAB_IODE_CHANGES:
                write_iode_changes(fp, cfg, nav, prev);
                break;
            case SIM_TAB_SAT_BIAS:
                write_sat_bias(fp, cfg, nav, sb);
                break;
            case SIM_TAB_RCV_CLOCK:
                write_rcv_clock(fp, cfg, clk);
                break;
            case SIM_TAB_RCV_BIAS:
                write_rcv_bias(fp, cfg, bias);
                break;
            case SIM_TAB_TROPO:
                write_tropo(fp, cfg, trp);
                break;
            case SIM_TAB_IONO:
                write_iono(fp, cfg, nav);
                break;
            case SIM_TAB_OUTAGES:
                write_outages(fp, cfg);
                break;
            default:
                break;
        }
        if (!sim_close(fp, table_names[tab])) {
            goto done;
        }
    }
    stat = 1;
done:
    free(prev);
    free(clk);
    free(trp);
    free(bias);
    return stat;
}
/* manifest.json -------------------------------------------------------------------------------*/
static void json_string(FILE* fp, const char* str) {
    const unsigned char* p;

    fputc('"', fp);
    for (p = (const unsigned char*)str; *p; p++) {
        if (*p == '"' || *p == '\\') {
            fprintf(fp, "\\%c", *p);
        } else if (*p < 0x20) {
            fprintf(fp, "\\u%04x", *p);
        } else {
            fputc(*p, fp);
        }
    }
    fputc('"', fp);
}
static void json_names(FILE* fp, const names_t* names) {
    int i;

    fputc('[', fp);
    for (i = 0; i < names->n; i++) {
        fprintf(fp, "%s", i ? ", " : "");
        json_string(fp, names->name[i]);
    }
    fputc(']', fp);
}
/* the input files: the name without the directory, the path as the configuration
   writes it, and the hash --------------------------------------------------------------*/
static void json_inputs(FILE* fp, const sim_cfg_t* cfg) {
    const sim_input_t* in;
    const char* p;
    int i;

    for (i = 0; i < cfg->ninput; i++) {
        in = cfg->input + i;
        p = strrchr(in->written, FILEPATHSEP);
        fprintf(fp, "%s\n    {\"role\": \"%s\", \"file\": ", i ? "," : "", in->role);
        json_string(fp, p ? p + 1 : in->written);
        fprintf(fp, ", \"path\": ");
        json_string(fp, in->written);
        fprintf(fp, ", \"sha256\": \"%s\"", in->sha256);
        if (in->comp >= 0) {
            fprintf(fp, ", \"component\": \"%s\"", sim_comp_name(in->comp));
        }
        fputc('}', fp);
    }
}
/* the files of the dataset with their hashes, once they are all written ----------------*/
static int json_outputs(FILE* fp, const sim_cfg_t* cfg, const names_t* tables, const names_t* obs) {
    const names_t* list[2] = {tables, obs};
    char path[SIM_MAXPATH + MAXENTRY], hex[65];
    int i, j, n = 0;

    for (i = 0; i < 2; i++) {
        for (j = 0; j < list[i]->n; j++) {
            dataset_path(cfg, list[i]->name[j], path, sizeof(path));
            if (!sim_sha256_file(path, hex)) {
                return 0;
            }
            fprintf(fp, "%s\n    {\"file\": \"%s\", \"sha256\": \"%s\"}", n++ ? "," : "", list[i]->name[j], hex);
        }
    }
    return 1;
}
/* one component: its source and the parameters of its builtin model -------------------
 * params_sha256 is over the lines "key=value\n" of the parameters, a number
 * written as in params.
 *-----------------------------------------------------------------------------*/
static void json_component(FILE* fp, const sim_cfg_t* cfg, int comp) {
    sim_param_t par[SIM_MAXPARAM];
    sim_sha256_t ctx;
    uint8_t digest[32];
    char hex[65] = "", value[32], line[96];
    int i, n = sim_params(cfg, comp, par);

    fprintf(fp, "    \"%s\": {\"source\": \"%s\", \"params\": {", sim_comp_name(comp), source_names[cfg->source[comp]]);
    sim_sha256_init(&ctx);
    for (i = 0; i < n; i++) {
        if (par[i].integer) {
            snprintf(value, sizeof(value), "%lld", (long long)par[i].num);
        } else {
            sim_real_str(par[i].num, value);
        }
        fprintf(fp, "%s\"%s\": ", i ? ", " : "", par[i].key);
        if (par[i].str) {
            json_string(fp, par[i].str);
        } else {
            fprintf(fp, "%s", value);
        }
        snprintf(line, sizeof(line), "%s=%s\n", par[i].key, par[i].str ? par[i].str : value);
        sim_sha256_update(&ctx, line, strlen(line));
    }
    if (n > 0) {
        sim_sha256_final(&ctx, digest);
        sim_sha256_hex(digest, hex);
    }
    fprintf(fp, "}, \"params_sha256\": \"%s\"", hex);
    if (cfg->source[comp] == SIM_SRC_EXTERNAL && cfg->interp[comp] >= 0) {
        fprintf(fp, ", \"interp\": \"%s\"", interp_names[cfg->interp[comp]]);
    }
    fprintf(fp, "}%s\n", comp < SIM_NCOMP - 1 ? "," : "");
}
static int write_manifest(FILE* fp, const sim_cfg_t* cfg, const names_t* tables, const names_t* obs, int complete) {
    static const char* const off[] = {"shapiro", "phase_windup", "solid_tide", "ocean_loading", "pole_tide"};
    char t1[24], t2[24];
    int i, final = cfg->mode == SIM_ORB_FINAL;

    fprintf(fp, "{\n  \"spec\": \"" SIM_SPEC_TRUTH "\",\n  \"spec_version\": \"" SIM_SPEC_VERSION "\",\n  %s,\n",
            complete ? status_complete : status_incomplete);
    fprintf(fp, "  \"generator\": {\"name\": \"mrtk sim\", \"version\": \"%s\", \"git\": ", MRTKLIB_VERSION_STRING);
    json_string(fp, mrtklib_git_hash_str);
    fprintf(fp, "},\n");
    fprintf(fp, "  \"scenario\": ");
    json_string(fp, cfg->scenario);
    fprintf(fp, ",\n  \"config_sha256\": \"%s\",\n", cfg->config_sha256);
    fprintf(fp, "  \"seed\": %lld,\n", (long long)cfg->seed);

    sim_time_str(cfg, 0, t1);
    sim_time_str(cfg, (int64_t)(timediff(cfg->end, cfg->start) * 1E3 + 0.5), t2);
    fprintf(fp, "  \"period\": {\"start\": \"%s\", \"end\": \"%s\", \"interval_s\": %.3f},\n", t1, t2,
            (double)cfg->interval_ms * 1E-3);

    sim_time_str(cfg, cfg->span_ms[0], t1);
    sim_time_str(cfg, cfg->span_ms[1], t2);
    fprintf(fp, "  \"subset\": {\"partial\": %s, \"stations\": [", cfg->partial ? "true" : "false");
    for (i = 0; i < cfg->nsel; i++) {
        fprintf(fp, "%s\"%s\"", i ? ", " : "", cfg->sta[cfg->sel[i]].name);
    }
    fprintf(fp, "], \"start\": \"%s\", \"end\": \"%s\"},\n", t1, t2);

    fprintf(fp, "  \"systems\": [\"GPS\"],\n  \"signals\": [");
    for (i = 0; i < cfg->nsig; i++) {
        fprintf(fp, "%s\"%s\"", i ? ", " : "", cfg->sig[i].name);
    }
    fprintf(fp, "],\n  \"conventions\": {\n    \"time_system\": \"GPST\",\n    \"frame\": ");
    json_string(fp, cfg->frame);
    fprintf(fp, ",\n    \"epoch_tag\": \"receiver-clock\",\n    \"sat_reference_point\": \"APC\",\n");
    fprintf(fp, "    \"rcv_reference_point\": \"ARP\",\n    \"relativity_periodic\": \"%s\",\n",
            final ? "on" : "broadcast");
    for (i = 0; i < (int)(sizeof(off) / sizeof(off[0])); i++) {
        fprintf(fp, "    \"%s\": \"off\",\n", off[i]);
    }
    fprintf(fp, "    \"clock_datum\": \"IF(C1W,C2W)\",\n    \"tropo_mapping\": \"%s\"\n  },\n",
            cfg->mapf == SIM_MAPF_NMF ? "NMF" : "GMF");

    fprintf(fp, "  \"orbit_clock\": {\"mode\": \"%s\", ", final ? "final-product" : "none");
    if (final) {
        fprintf(fp, "\"sp3_interp\": \"lagrange-10\", \"clk_interp\": \"linear\", ");
    }
    fprintf(fp, "\"clock_hf_noise\": \"off\"},\n  \"components\": {\n");

    for (i = 0; i < SIM_NCOMP; i++) {
        json_component(fp, cfg, i);
    }
    fprintf(fp, "  },\n  \"inputs\": [");
    json_inputs(fp, cfg);
    fprintf(fp, "\n  ],\n  \"table_rates_s\": {");
    for (i = 0; i < SIM_NRATE; i++) {
        fprintf(fp, "%s\"%s\": %.3f", i ? ", " : "", rate_names[i], (double)cfg->rate_ms[i] * 1E-3);
    }
    fprintf(fp, "},\n  \"link_diagnostics\": false,\n  \"tables\": ");
    json_names(fp, tables);
    fprintf(fp, ",\n  \"observation_outputs\": [{\"format\": \"rinex-3.05\", \"files\": ");
    json_names(fp, obs);
    fprintf(fp, "}],\n  \"outputs\": [");
    if (complete) {
        if (!json_outputs(fp, cfg, tables, obs)) {
            return 0;
        }
        fprintf(fp, "\n  ");
    }
    fprintf(fp, "]\n}\n");
    return 1;
}
int sim_write_manifest(const sim_cfg_t* cfg, int complete) {
    FILE* fp;
    names_t tables = {0}, obs = {0};
    int stat = 0;

    if (run_files(cfg, &tables, &obs) && (fp = manifest_open(cfg))) {
        stat = manifest_close(cfg, fp, write_manifest(fp, cfg, &tables, &obs, complete));
    }
    free(tables.name);
    free(obs.name);
    return stat;
}
