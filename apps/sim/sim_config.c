/*------------------------------------------------------------------------------
 * sim_config.c : configuration of the `mrtk sim` observation simulator
 *
 * Copyright (C) 2026, MRTKLIB Contributors, All rights reserved.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * description : Reads `sim.toml` and the station file it names, as specified
 *               in docs/reference/sim-input.md. The file is walked with tomlc99
 *               directly and not with the option loader of the positioning
 *               engines: that loader warns about a key it does not know, and
 *               here such a key is an error, so that a typo never silently
 *               changes a dataset.
 *
 *-----------------------------------------------------------------------------*/
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "mrtklib/mrtk_const.h"
#include "mrtklib/mrtk_coords.h"
#include "mrtklib/mrtk_obs.h"
#include "sim.h"
#include "toml.h"

#define MAXLINE 1024 /* max length of a line of the station file */

static const char* cfg_file = ""; /* file named in error messages */

/* signals this version generates: the scope of sim-truth.md section 1 */
static const char* const supported_signals[] = {"L1C", "L2W", NULL};

static const char* const comp_names[SIM_NCOMP] = {
    "sat_code_bias", "sat_phase_bias", "rcv_clock", "rcv_code_bias", "rcv_phase_bias", "ionosphere",
    "troposphere",   "multipath",      "noise",     "slips",         "outages",
};

/* parameter keys of the builtin models (sim-input.md section 1.5) */
static const char* const builtin_keys[SIM_NCOMP][SIM_MAXPARAM + 1] = {
    [SIM_COMP_SAT_CODE_BIAS] = {"sigma_m", "intra_freq_sigma_m", NULL},
    [SIM_COMP_RCV_CLOCK] = {"sigma_s", "tau_s", NULL},
    [SIM_COMP_RCV_CODE_BIAS] = {"sigma_m", NULL},
    [SIM_COMP_IONOSPHERE] = {"vtec_min_tecu", "vtec_amplitude_tecu", NULL},
    [SIM_COMP_TROPOSPHERE] = {"sigma_m", "tau_s", "grad_n_m", "grad_e_m", NULL},
    [SIM_COMP_MULTIPATH] = {"code_sigma_m", "phase_sigma_m", "tau_s", "elevation_dependence", NULL},
    [SIM_COMP_NOISE] = {"code_sigma_m", "phase_sigma_m", "elevation_dependence", NULL},
    [SIM_COMP_SLIPS] = {"signal_rate_per_h", "satellite_rate_per_h", "station_rate_per_h", "max_delta_cyc",
                        "lli_fraction", NULL},
    [SIM_COMP_OUTAGES] = {"rate_per_day", "mean_length_s", "reset_rate_per_day", NULL},
};

/* what the file of an external source holds: a time series (CSV), the
   parameters of a model per station (TOML) or a schedule of events (CSV). Only
   a time series has an interpolation */
enum { SERIES = 0, PARAMS, SCHEDULE };

static const int comp_kind[SIM_NCOMP] = {
    [SIM_COMP_SAT_CODE_BIAS] = SERIES, [SIM_COMP_SAT_PHASE_BIAS] = SERIES, [SIM_COMP_RCV_CLOCK] = SERIES,
    [SIM_COMP_RCV_CODE_BIAS] = SERIES, [SIM_COMP_RCV_PHASE_BIAS] = SERIES, [SIM_COMP_IONOSPHERE] = SERIES,
    [SIM_COMP_TROPOSPHERE] = SERIES,   [SIM_COMP_MULTIPATH] = PARAMS,      [SIM_COMP_NOISE] = PARAMS,
    [SIM_COMP_SLIPS] = SCHEDULE,       [SIM_COMP_OUTAGES] = SCHEDULE,
};

/* full names of the keys whose values are integers (sim-input.md section 1.6) */
static const char* const integer_keys[] = {"seed", "components.slips.max_delta_cyc", NULL};

static const char* const interp_names[] = {"hold", "linear", "cubic", NULL};

static const char* const rate_names[SIM_NRATE] = {"sat_orbit_clock", "sat_bias", "rcv_bias", "tropo", "iono"};

/* dotted name of a key for messages ------------------------------------------*/
static const char* keyname(const char* where, const char* key, char* buf, size_t size) {
    snprintf(buf, size, "%s%s%s", where, *where ? "." : "", key);
    return buf;
}
/* report an error of the configuration file ----------------------------------*/
static int key_error(const char* where, const char* key, const char* what) {
    char name[256];
    return sim_error("%s: '%s' %s", cfg_file, keyname(where, key, name, sizeof(name)), what);
}
/* reject keys that are not in a NULL-terminated list -------------------------*/
static int check_keys(const toml_table_t* tab, const char* where, const char* const* allowed) {
    const char* key;
    int i, j;

    for (i = 0; (key = toml_key_in(tab, i)); i++) {
        for (j = 0; allowed[j]; j++) {
            if (!strcmp(key, allowed[j])) {
                break;
            }
        }
        if (!allowed[j]) {
            return key_error(where, key, "is not a key of the specification");
        }
    }
    return 1;
}
/* getters: 1 = read, 0 = key absent, -1 = error (reported) -------------------*/
static int get_string(const toml_table_t* tab, const char* where, const char* key, char* buf, size_t size) {
    toml_datum_t d;

    if (!toml_key_exists(tab, key)) {
        return 0;
    }
    d = toml_string_in(tab, key);
    if (!d.ok) {
        key_error(where, key, "must be a string");
        return -1;
    }
    if (strlen(d.u.s) >= size) {
        free(d.u.s);
        key_error(where, key, "is too long");
        return -1;
    }
    strcpy(buf, d.u.s);
    free(d.u.s);
    return 1;
}
static int get_double(const toml_table_t* tab, const char* where, const char* key, double* val) {
    toml_datum_t d;

    if (!toml_key_exists(tab, key)) {
        return 0;
    }
    d = toml_double_in(tab, key);
    if (!d.ok || !isfinite(d.u.d)) {
        key_error(where, key, "must be a number");
        return -1;
    }
    *val = d.u.d;
    return 1;
}
static int get_bool(const toml_table_t* tab, const char* where, const char* key, int* val) {
    toml_datum_t d;

    if (!toml_key_exists(tab, key)) {
        return 0;
    }
    d = toml_bool_in(tab, key);
    if (!d.ok) {
        key_error(where, key, "must be true or false");
        return -1;
    }
    *val = d.u.b;
    return 1;
}
/* array of strings: n = number of elements, each shorter than size -----------*/
static int get_strings(const toml_table_t* tab, const char* where, const char* key, char* buf, size_t size, int nmax,
                       int* n) {
    const toml_array_t* arr;
    toml_datum_t d;
    int i;

    *n = 0;
    if (!toml_key_exists(tab, key)) {
        return 0;
    }
    if (!(arr = toml_array_in(tab, key))) {
        key_error(where, key, "must be an array of strings");
        return -1;
    }
    if (toml_array_nelem(arr) > nmax) {
        key_error(where, key, "has too many elements");
        return -1;
    }
    for (i = 0; i < toml_array_nelem(arr); i++) {
        d = toml_string_at(arr, i);
        if (!d.ok) {
            key_error(where, key, "must be an array of strings");
            return -1;
        }
        if (strlen(d.u.s) >= size) {
            free(d.u.s);
            key_error(where, key, "has an element that is too long");
            return -1;
        }
        strcpy(buf + (size_t)i * size, d.u.s);
        free(d.u.s);
    }
    *n = i;
    return 1;
}
/* sub-table: 1 = found, 0 = absent, -1 = the key is not a table --------------*/
static int get_table(const toml_table_t* tab, const char* where, const char* key, const toml_table_t** sub) {
    *sub = NULL;
    if (!toml_key_exists(tab, key)) {
        return 0;
    }
    if (!(*sub = toml_table_in(tab, key))) {
        key_error(where, key, "must be a table");
        return -1;
    }
    return 1;
}
/* turn "key absent" into an error ---------------------------------------------*/
static int required(int stat, const char* where, const char* key) {
    if (stat == 0) {
        key_error(where, key, "is required");
    }
    return stat > 0;
}
/* resolve a path of the configuration from the directory of the file ---------*/
static int resolve_path(const char* where, const char* key, const char* path, char* out) {
    const char* p = strrchr(cfg_file, FILEPATHSEP);
    int n;

    if (!*path) {
        return key_error(where, key, "must not be empty");
    }
    if (path[0] == FILEPATHSEP || !p) {
        n = snprintf(out, SIM_MAXPATH, "%s", path);
    } else {
        n = snprintf(out, SIM_MAXPATH, "%.*s%c%s", (int)(p - cfg_file), cfg_file, FILEPATHSEP, path);
    }
    if (n < 0 || n >= SIM_MAXPATH) {
        return key_error(where, key, "is too long");
    }
    return 1;
}
/* an input file: the manifest lists it with the path as written and its hash ----*/
static void add_input(sim_cfg_t* cfg, const char* role, int comp, const char* written, const char* path) {
    sim_input_t* in = cfg->input + cfg->ninput++;

    in->role = role;
    in->comp = comp;
    in->path = path;
    strcpy(in->written, written);
}
/* hash the input files: once the configuration is known to be valid, so that an
   error of the configuration is reported whether or not its files exist, and
   before the output directory is touched ----------------------------------------*/
static int hash_inputs(sim_cfg_t* cfg) {
    int i;

    for (i = 0; i < cfg->ninput; i++) {
        if (!sim_sha256_file(cfg->input[i].path, cfg->input[i].sha256)) {
            return 0;
        }
    }
    return 1;
}
/* GPST "YYYY-MM-DDThh:mm:ss[.sss]" to time ------------------------------------*/
int sim_parse_time(const char* str, gtime_t* time) {
    static const int mday[] = {31, 29, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    static const char form[] = "dddd-dd-ddTdd:dd:dd";
    double ep[6];
    int ymdhm[5], n, i;
    char sec[16];

    /* the form is checked character by character: sscanf() takes a sign or a
       blank where a digit belongs */
    for (n = 0; form[n]; n++) {
        if (form[n] == 'd' ? !isdigit((unsigned char)str[n]) : str[n] != form[n]) {
            return 0;
        }
    }
    if (str[n]) { /* a fraction of one to three digits */
        for (i = 1; isdigit((unsigned char)str[n + i]); i++) {
        }
        if (str[n] != '.' || i < 2 || i > 4 || str[n + i]) {
            return 0;
        }
    }
    sscanf(str, "%4d-%2d-%2dT%2d:%2d:%15s", ymdhm, ymdhm + 1, ymdhm + 2, ymdhm + 3, ymdhm + 4, sec);
    ep[5] = atof(sec);
    if (ymdhm[0] < 1980 || ymdhm[0] > 2099 || ymdhm[1] < 1 || ymdhm[1] > 12 || ymdhm[2] < 1 ||
        ymdhm[2] > mday[ymdhm[1] - 1] || ymdhm[3] > 23 || ymdhm[4] > 59 || ep[5] >= 60.0) {
        return 0;
    }
    if (ymdhm[1] == 2 && ymdhm[2] == 29 && ymdhm[0] % 4 != 0) {
        return 0; /* 1980 to 2099: every fourth year is a leap year */
    }
    for (n = 0; n < 5; n++) {
        ep[n] = ymdhm[n];
    }
    *time = epoch2time(ep);
    return 1;
}
/* [period] ---------------------------------------------------------------------*/
static int load_period(const toml_table_t* root, sim_cfg_t* cfg) {
    static const char* const keys[] = {"start", "end", "interval_s", NULL};
    const toml_table_t* tab;
    const char* where = "period";
    char str[64];
    double tint, ms;

    if (!required(get_table(root, "", where, &tab), "", where) || !check_keys(tab, where, keys)) {
        return 0;
    }
    if (!required(get_string(tab, where, "start", str, sizeof(str)), where, "start")) {
        return 0;
    }
    if (!sim_parse_time(str, &cfg->start)) {
        return key_error(where, "start", "must be a GPST time YYYY-MM-DDThh:mm:ss[.sss]");
    }
    if (!required(get_string(tab, where, "end", str, sizeof(str)), where, "end")) {
        return 0;
    }
    if (!sim_parse_time(str, &cfg->end)) {
        return key_error(where, "end", "must be a GPST time YYYY-MM-DDThh:mm:ss[.sss]");
    }
    if (!required(get_double(tab, where, "interval_s", &tint), where, "interval_s")) {
        return 0;
    }
    ms = tint * 1E3;
    if (ms < 0.5 || ms > 86400E3 || fabs(ms - floor(ms + 0.5)) > 1E-6) {
        return key_error(where, "interval_s", "must be a multiple of 0.001 between 0.001 and 86400");
    }
    cfg->interval_ms = (int64_t)floor(ms + 0.5);

    cfg->period_ms = (int64_t)floor(timediff(cfg->end, cfg->start) * 1E3 + 0.5);
    if (cfg->period_ms <= 0) {
        return key_error(where, "end", "must be later than the start");
    }
    cfg->nepoch = (cfg->period_ms + cfg->interval_ms - 1) / cfg->interval_ms;
    return 1;
}
/* [observables] -----------------------------------------------------------------*/
static int load_observables(const toml_table_t* root, sim_cfg_t* cfg) {
    static const char* const keys[] = {"systems", "signals", "elevation_mask_deg", NULL};
    const toml_table_t* tab;
    const char* where = "observables";
    char list[SIM_MAXSIG][16], msg[128];
    double mask;
    int i, j, n;

    if (!required(get_table(root, "", where, &tab), "", where) || !check_keys(tab, where, keys)) {
        return 0;
    }
    if (!required(get_strings(tab, where, "systems", list[0], sizeof(list[0]), SIM_MAXSIG, &n), where, "systems")) {
        return 0;
    }
    if (n != 1 || strcmp(list[0], "GPS")) {
        return key_error(where, "systems", "must be [\"GPS\"]: other systems are not supported in this version");
    }
    cfg->navsys = SYS_GPS;

    if (!required(get_strings(tab, where, "signals", list[0], sizeof(list[0]), SIM_MAXSIG, &n), where, "signals")) {
        return 0;
    }
    if (n < 1) {
        return key_error(where, "signals", "must name at least one signal");
    }
    for (i = 0; i < n; i++) {
        for (j = 0; supported_signals[j] && strcmp(list[i], supported_signals[j]); j++) {
        }
        if (!supported_signals[j]) {
            snprintf(msg, sizeof(msg), "has the signal '%s', which is not supported in this version (L1C, L2W)",
                     list[i]);
            return key_error(where, "signals", msg);
        }
        for (j = 0; j < i; j++) {
            if (!strcmp(list[i], list[j])) {
                return key_error(where, "signals", "names a signal twice");
            }
        }
        strcpy(cfg->sig[i].name, list[i]);
        cfg->sig[i].code = obs2code(list[i] + 1);
        cfg->sig[i].freq = code2freq(SYS_GPS, cfg->sig[i].code, 0, NULL);
        if (cfg->sig[i].freq <= 0.0) {
            return key_error(where, "signals", "names a signal without a carrier frequency");
        }
        cfg->sig[i].lambda = CLIGHT / cfg->sig[i].freq;
    }
    cfg->nsig = n;

    if (!required(get_double(tab, where, "elevation_mask_deg", &mask), where, "elevation_mask_deg")) {
        return 0;
    }
    if (mask < 0.0 || mask >= 90.0) {
        return key_error(where, "elevation_mask_deg", "must be at least 0 and less than 90");
    }
    cfg->elmask = mask * D2R;
    return 1;
}
/* cut the next field of a CSV line, without the blanks around it --------------*/
char* sim_csv_field(char** line) {
    char *p = *line, *q, *end;

    if (!p) {
        return NULL;
    }
    if ((q = strchr(p, ','))) {
        *q = '\0';
        *line = q + 1;
    } else {
        *line = NULL;
    }
    while (*p == ' ' || *p == '\t') {
        p++;
    }
    for (end = p + strlen(p); end > p && strchr(" \t\r\n", end[-1]); end--) {
    }
    *end = '\0';
    return p;
}
/* a station name is used in file names and as a key of random streams ---------*/
int sim_valid_name(const char* name) {
    size_t i, n = strlen(name);

    if (n < 1 || n >= SIM_MAXNAME) {
        return 0;
    }
    for (i = 0; i < n; i++) {
        if (!isalnum((unsigned char)name[i]) && name[i] != '_' && name[i] != '-') {
            return 0;
        }
    }
    return 1;
}
/* a label is copied to CSV and JSON outputs as it is ---------------------------*/
static int valid_label(const char* label) {
    size_t i, n = strlen(label);

    if (n >= SIM_MAXLABEL) {
        return 0;
    }
    for (i = 0; i < n; i++) {
        if ((unsigned char)label[i] < 0x20 || label[i] == '"' || label[i] == '\\' || label[i] == 0x7F) {
            return 0;
        }
    }
    return 1;
}
/* text of a file that the simulator parses itself: NULL = error (reported) ------------------
 * The parsers work on C strings, for which a NUL character ends the text: what
 * follows one would never be read, and so never be checked.
 *-----------------------------------------------------------------------------*/
static char* read_text(const char* path, const char* what) {
    FILE* fp;
    char *text = NULL, *tmp;
    size_t n = 0, size = 0, k = 0;
    int stat = 1;

    if (!(fp = fopen(path, "rb"))) {
        sim_error("%s: cannot open the %s", path, what);
        return NULL;
    }
    /* read to the end, without asking for the size: the file may be a pipe */
    do {
        if (n + 4096 >= size) {
            size = 2 * size + 8192;
            if (!(tmp = (char*)realloc(text, size))) {
                stat = 0;
                break;
            }
            text = tmp;
        }
        n += k = fread(text + n, 1, 4096, fp);
    } while (k == 4096);

    if (!stat || ferror(fp)) {
        fclose(fp);
        free(text);
        sim_error("%s: cannot read the %s", path, what);
        return NULL;
    }
    fclose(fp);
    text[n] = '\0';
    if (memchr(text, '\0', n)) {
        free(text);
        sim_error("%s: the %s holds a NUL character", path, what);
        return NULL;
    }
    return text;
}
/* station file (sim-input.md section 1.3) ---------------------------------------*/
static int load_stations(sim_cfg_t* cfg) {
    static const char* const header[] = {"station", "x_m", "y_m", "z_m", "antenna", "receiver", "tier"};
    FILE* fp;
    sim_sta_t *sta, *tmp;
    char buf[MAXLINE], *line, *field[7], *end;
    int i, j, lineno = 0, nmax = 0, header_seen = 0, stat = 0;

    /* fgets() below cannot tell a NUL character in a line from its end */
    if (!(line = read_text(cfg->stafile, "station file"))) {
        return 0;
    }
    free(line);
    if (!(fp = fopen(cfg->stafile, "r"))) {
        return sim_error("%s: cannot open the station file", cfg->stafile);
    }
    while (fgets(buf, sizeof(buf), fp)) {
        lineno++;
        if (!strchr(buf, '\n') && !feof(fp)) {
            sim_error("%s:%d: line too long", cfg->stafile, lineno);
            goto done;
        }
        line = buf;
        if (lineno == 1 && !strncmp(line, "\xEF\xBB\xBF", 3)) {
            line += 3; /* UTF-8 byte order mark */
        }
        for (i = 0; i < 7; i++) {
            field[i] = sim_csv_field(&line);
        }
        if (field[0] && !*field[0] && !field[1]) {
            continue; /* empty line */
        }
        if (!field[6] || line) {
            sim_error("%s:%d: a row has the 7 fields station, x_m, y_m, z_m, antenna, receiver, tier", cfg->stafile,
                      lineno);
            goto done;
        }
        if (!header_seen) {
            for (i = 0; i < 7; i++) {
                if (strcmp(field[i], header[i])) {
                    sim_error("%s:%d: the header is station,x_m,y_m,z_m,antenna,receiver,tier", cfg->stafile, lineno);
                    goto done;
                }
            }
            header_seen = 1;
            continue;
        }
        if (cfg->nsta >= nmax) {
            nmax = nmax ? nmax * 2 : 64;
            if (!(tmp = (sim_sta_t*)realloc(cfg->sta, sizeof(sim_sta_t) * (size_t)nmax))) {
                sim_error("%s: out of memory", cfg->stafile);
                goto done;
            }
            cfg->sta = tmp;
        }
        sta = cfg->sta + cfg->nsta;
        memset(sta, 0, sizeof(*sta));

        if (!sim_valid_name(field[0])) {
            sim_error("%s:%d: a station name has 1 to %d letters, digits, '_' or '-'", cfg->stafile, lineno,
                      SIM_MAXNAME - 1);
            goto done;
        }
        strcpy(sta->name, field[0]);
        for (j = 0; j < cfg->nsta; j++) {
            if (!strcmp(cfg->sta[j].name, sta->name)) {
                sim_error("%s:%d: station '%s' is listed twice", cfg->stafile, lineno, sta->name);
                goto done;
            }
        }
        for (i = 0; i < 3; i++) {
            sta->rr[i] = strtod(field[1 + i], &end);
            if (!*field[1 + i] || *end || !isfinite(sta->rr[i]) || strlen(field[1 + i]) >= sizeof(sta->xyz[i])) {
                sim_error("%s:%d: '%s' is not a coordinate", cfg->stafile, lineno, field[1 + i]);
                goto done;
            }
            strcpy(sta->xyz[i], field[1 + i]);
        }
        /* a geocentric radius far from the Earth's surface is a wrong unit or a
           swapped column, and the elevation of a satellite is undefined there */
        if (norm(sta->rr, 3) < 6.0E6 || norm(sta->rr, 3) > 7.0E6) {
            sim_error("%s:%d: station '%s' is not near the Earth's surface (ECEF metres expected)", cfg->stafile,
                      lineno, sta->name);
            goto done;
        }
        ecef2pos(sta->rr, sta->pos);
        if (!valid_label(field[4]) || !valid_label(field[5]) || !valid_label(field[6])) {
            sim_error("%s:%d: a label is shorter than %d characters and has no quote, backslash or control character",
                      cfg->stafile, lineno, SIM_MAXLABEL);
            goto done;
        }
        strcpy(sta->antenna, field[4]);
        strcpy(sta->receiver, field[5]);
        strcpy(sta->tier, field[6]);
        cfg->nsta++;
    }
    if (!header_seen) {
        sim_error("%s: the station file is empty", cfg->stafile);
    } else if (cfg->nsta < 1) {
        sim_error("%s: the station file has no station", cfg->stafile);
    } else {
        stat = 1;
    }
done:
    fclose(fp);
    return stat;
}
/* [stations] ----------------------------------------------------------------------*/
static int load_stations_table(const toml_table_t* root, sim_cfg_t* cfg) {
    static const char* const keys[] = {"file", NULL};
    const toml_table_t* tab;
    const char* where = "stations";
    char path[SIM_MAXPATH];

    if (!required(get_table(root, "", where, &tab), "", where) || !check_keys(tab, where, keys)) {
        return 0;
    }
    if (!required(get_string(tab, where, "file", path, sizeof(path)), where, "file") ||
        !resolve_path(where, "file", path, cfg->stafile)) {
        return 0;
    }
    if (!load_stations(cfg)) {
        return 0;
    }
    add_input(cfg, "stations", -1, path, cfg->stafile);
    return 1;
}
/* a file list of [orbit_clock] ---------------------------------------------------*/
static int load_files(const toml_table_t* tab, const char* key, int needed, sim_cfg_t* cfg, char files[][SIM_MAXPATH],
                      int* n) {
    const char* where = "orbit_clock";
    char (*list)[SIM_MAXPATH];
    int i, stat;

    *n = 0;
    if (!needed) {
        return toml_key_exists(tab, key) ? key_error(where, key, "is not used by this mode") : 1;
    }
    if (!(list = malloc(sizeof(*list) * SIM_MAXFILE))) {
        return sim_error("%s: out of memory", cfg_file);
    }
    stat = required(get_strings(tab, where, key, list[0], sizeof(list[0]), SIM_MAXFILE, n), where, key);
    if (stat && *n < 1) {
        stat = key_error(where, key, "must name at least one file");
    }
    for (i = 0; stat && i < *n; i++) {
        if ((stat = resolve_path(where, key, list[i], files[i]))) {
            add_input(cfg, key, -1, list[i], files[i]);
        }
    }
    free(list);
    return stat;
}
/* a key of [orbit_clock] with one accepted value ---------------------------------*/
static int load_fixed(const toml_table_t* tab, const char* key, int used, const char* value, const char* later) {
    const char* where = "orbit_clock";
    char str[64], msg[128];
    int stat;

    if (!used) {
        return toml_key_exists(tab, key) ? key_error(where, key, "is not used by this mode") : 1;
    }
    if ((stat = get_string(tab, where, key, str, sizeof(str))) <= 0) {
        return stat == 0;
    }
    if (!strcmp(str, value)) {
        return 1;
    }
    if (later && !strcmp(str, later)) {
        snprintf(msg, sizeof(msg), "= \"%s\" is not supported in this version", later);
    } else {
        snprintf(msg, sizeof(msg), "must be \"%s\"", value);
    }
    return key_error(where, key, msg);
}
/* [orbit_clock] --------------------------------------------------------------------*/
static int load_orbit_clock(const toml_table_t* root, sim_cfg_t* cfg) {
    static const char* const keys[] = {"mode", "nav", "sp3", "clk", "sp3_interp", "clk_interp", "clock_hf_noise", NULL};
    const toml_table_t* tab;
    const char* where = "orbit_clock";
    char mode[64] = "final-product";
    int final;

    if (!required(get_table(root, "", where, &tab), "", where) || !check_keys(tab, where, keys)) {
        return 0;
    }
    if (get_string(tab, where, "mode", mode, sizeof(mode)) < 0) {
        return 0;
    }
    if (!strcmp(mode, "final-product")) {
        cfg->mode = SIM_ORB_FINAL;
    } else if (!strcmp(mode, "none")) {
        cfg->mode = SIM_ORB_NONE;
    } else if (!strcmp(mode, "broadcast+synthetic") || !strcmp(mode, "propagated")) {
        return key_error(where, "mode", "names a mode that is not supported in this version");
    } else {
        return key_error(where, "mode", "must be \"final-product\", \"broadcast+synthetic\" or \"none\"");
    }
    final = cfg->mode == SIM_ORB_FINAL;

    return load_files(tab, "nav", 1, cfg, cfg->nav, &cfg->nnav) &&
           load_files(tab, "sp3", final, cfg, cfg->sp3, &cfg->nsp3) &&
           load_files(tab, "clk", final, cfg, cfg->clk, &cfg->nclk) &&
           load_fixed(tab, "sp3_interp", final, "lagrange-10", NULL) &&
           load_fixed(tab, "clk_interp", final, "linear", NULL) &&
           load_fixed(tab, "clock_hf_noise", 1, "off", "builtin");
}
/* [conventions] ---------------------------------------------------------------------*/
static int load_conventions(const toml_table_t* root, sim_cfg_t* cfg) {
    static const char* const keys[] = {"clock_datum", "tropo_mapping", NULL};
    const toml_table_t* tab;
    const char* where = "conventions";
    char str[64];
    int stat;

    if ((stat = get_table(root, "", where, &tab)) <= 0) {
        return stat == 0;
    }
    if (!check_keys(tab, where, keys)) {
        return 0;
    }
    if ((stat = get_string(tab, where, "clock_datum", str, sizeof(str))) < 0) {
        return 0;
    }
    if (stat && strcmp(str, "IF(C1W,C2W)")) {
        return key_error(where, "clock_datum", "must be \"IF(C1W,C2W)\"");
    }
    if ((stat = get_string(tab, where, "tropo_mapping", str, sizeof(str))) < 0) {
        return 0;
    }
    if (stat && strcmp(str, "GMF") && strcmp(str, "NMF")) {
        return key_error(where, "tropo_mapping", "must be \"GMF\" or \"NMF\"");
    }
    cfg->mapf = stat && !strcmp(str, "NMF") ? SIM_MAPF_NMF : SIM_MAPF_GMF;
    return 1;
}
/* a standard deviation, a rate or another number that is not negative: absent keeps the default --*/
static int get_sigma(const toml_table_t* tab, const char* where, const char* key, double* val) {
    if (get_double(tab, where, key, val) < 0) {
        return 0;
    }
    return *val >= 0.0 ? 1 : key_error(where, key, "must not be negative");
}
/* a correlation time or a mean length ------------------------------------------------*/
static int get_tau(const toml_table_t* tab, const char* where, const char* key, double* val) {
    if (get_double(tab, where, key, val) < 0) {
        return 0;
    }
    return *val > 0.0 ? 1 : key_error(where, key, "must be positive");
}
/* parameters of the builtin slips ----------------------------------------------------*/
static int load_slips(const toml_table_t* tab, const char* where, sim_par_t* par) {
    toml_datum_t d;

    if (!get_sigma(tab, where, "signal_rate_per_h", &par->slip_sig) ||
        !get_sigma(tab, where, "satellite_rate_per_h", &par->slip_sat) ||
        !get_sigma(tab, where, "station_rate_per_h", &par->slip_sta) ||
        !get_sigma(tab, where, "lli_fraction", &par->slip_lli)) {
        return 0;
    }
    if (par->slip_lli > 1.0) {
        return key_error(where, "lli_fraction", "must not be larger than 1");
    }
    if (toml_key_exists(tab, "max_delta_cyc")) {
        d = toml_int_in(tab, "max_delta_cyc");
        if (!d.ok || d.u.i < 1 || d.u.i > SIM_SLIP_MAX_BUILTIN) {
            return key_error(where, "max_delta_cyc", "must be an integer from 1 to 10000");
        }
        par->slip_max = (int)d.u.i;
    }
    return 1;
}
/* parameters of the noise or of the multipath, of the builtin model or of a file ----*/
static int load_err(const toml_table_t* tab, const char* where, int comp, sim_err_t* err) {
    char str[32];
    int stat;

    if (!get_sigma(tab, where, "code_sigma_m", &err->code) || !get_sigma(tab, where, "phase_sigma_m", &err->phase) ||
        (comp == SIM_COMP_MULTIPATH && !get_tau(tab, where, "tau_s", &err->tau)) ||
        (stat = get_string(tab, where, "elevation_dependence", str, sizeof(str))) < 0) {
        return 0;
    }
    if (stat && strcmp(str, "cosecant") && strcmp(str, "none")) {
        return key_error(where, "elevation_dependence", "must be \"cosecant\" or \"none\"");
    }
    if (stat) {
        err->cosecant = !strcmp(str, "cosecant");
    }
    return 1;
}
/* parameters of a builtin model (sim-input.md section 1.5) -------------------------*/
static int load_params(const toml_table_t* tab, const char* where, int comp, sim_par_t* par) {
    switch (comp) {
        case SIM_COMP_SAT_CODE_BIAS:
            return get_sigma(tab, where, "sigma_m", &par->sat_code_sigma) &&
                   get_sigma(tab, where, "intra_freq_sigma_m", &par->sat_code_intra);
        case SIM_COMP_RCV_CLOCK:
            return get_sigma(tab, where, "sigma_s", &par->clk_sigma) && get_tau(tab, where, "tau_s", &par->clk_tau);
        case SIM_COMP_RCV_CODE_BIAS:
            return get_sigma(tab, where, "sigma_m", &par->rcv_code_sigma);
        case SIM_COMP_IONOSPHERE:
            return get_sigma(tab, where, "vtec_min_tecu", &par->vtec_min) &&
                   get_sigma(tab, where, "vtec_amplitude_tecu", &par->vtec_amp);
        case SIM_COMP_TROPOSPHERE:
            return get_sigma(tab, where, "sigma_m", &par->zwd_sigma) && get_tau(tab, where, "tau_s", &par->zwd_tau) &&
                   get_double(tab, where, "grad_n_m", &par->grad_n) >= 0 &&
                   get_double(tab, where, "grad_e_m", &par->grad_e) >= 0;
        case SIM_COMP_MULTIPATH:
            return load_err(tab, where, comp, &par->mp);
        case SIM_COMP_NOISE:
            return load_err(tab, where, comp, &par->noise);
        case SIM_COMP_SLIPS:
            return load_slips(tab, where, par);
        case SIM_COMP_OUTAGES:
            return get_sigma(tab, where, "rate_per_day", &par->out_rate) &&
                   get_tau(tab, where, "mean_length_s", &par->out_len) &&
                   get_sigma(tab, where, "reset_rate_per_day", &par->out_reset);
        default:
            return 1;
    }
}
/* the file of an external source ------------------------------------------------------*/
static int load_external(const toml_table_t* tab, const char* where, int comp, sim_cfg_t* cfg) {
    static const char* const keys_series[] = {"source", "file", "interp", NULL};
    static const char* const keys_file[] = {"source", "file", NULL};
    char path[SIM_MAXPATH], str[32];
    int i;

    if (!check_keys(tab, where, comp_kind[comp] == SERIES ? keys_series : keys_file)) {
        return 0;
    }
    if (!required(get_string(tab, where, "file", path, sizeof(path)), where, "file") ||
        !resolve_path(where, "file", path, cfg->ext[comp])) {
        return 0;
    }
    add_input(cfg, "external", comp, path, cfg->ext[comp]);
    if (comp_kind[comp] != SERIES) {
        return 1;
    }
    if (!required(get_string(tab, where, "interp", str, sizeof(str)), where, "interp")) {
        return 0;
    }
    for (i = 0; interp_names[i] && strcmp(str, interp_names[i]); i++) {
    }
    if (!interp_names[i]) {
        return key_error(where, "interp", "must be \"hold\", \"linear\" or \"cubic\"");
    }
    cfg->interp[comp] = i;
    return 1;
}
/* [components.<name>] ---------------------------------------------------------------*/
static int load_component(const toml_table_t* tab, int comp, sim_cfg_t* cfg) {
    static const char* const keys_none[] = {"source", NULL};
    const char* keys_builtin[SIM_MAXPARAM + 2] = {"source"};
    char where[64], source[32];
    int i;

    snprintf(where, sizeof(where), "components.%s", comp_names[comp]);

    if (!required(get_string(tab, where, "source", source, sizeof(source)), where, "source")) {
        return 0;
    }
    if (!strcmp(source, "none")) {
        cfg->source[comp] = SIM_SRC_NONE;
        return check_keys(tab, where, keys_none);
    }
    if (!strcmp(source, "external")) {
        cfg->source[comp] = SIM_SRC_EXTERNAL;
        return load_external(tab, where, comp, cfg);
    }
    if (strcmp(source, "builtin")) {
        return key_error(where, "source", "must be \"builtin\", \"external\" or \"none\"");
    }
    cfg->source[comp] = SIM_SRC_BUILTIN;
    for (i = 0; builtin_keys[comp][i]; i++) {
        keys_builtin[1 + i] = builtin_keys[comp][i];
    }
    if (!check_keys(tab, where, keys_builtin)) {
        return 0;
    }
    return load_params(tab, where, comp, &cfg->par);
}
/* [components]: an omitted component has the source "none" -------------------------*/
static int load_components(const toml_table_t* root, sim_cfg_t* cfg) {
    const toml_table_t *tab, *sub;
    const char* where = "components";
    const char* key;
    int i, j, stat;

    for (i = 0; i < SIM_NCOMP; i++) {
        cfg->interp[i] = -1;
    }
    if ((stat = get_table(root, "", where, &tab)) <= 0) {
        return stat == 0;
    }
    for (i = 0; (key = toml_key_in(tab, i)); i++) {
        for (j = 0; j < SIM_NCOMP && strcmp(key, comp_names[j]); j++) {
        }
        if (j >= SIM_NCOMP) {
            return key_error(where, key, "is not a component of the specification");
        }
    }
    /* in the order of the manifest, whatever the order of the file: the list of
       the inputs follows it */
    for (i = 0; i < SIM_NCOMP; i++) {
        if ((stat = get_table(tab, where, comp_names[i], &sub)) < 0 || (stat && !load_component(sub, i, cfg))) {
            return 0;
        }
    }
    return 1;
}
/* [output] -----------------------------------------------------------------------------*/
static int load_output(const toml_table_t* root, sim_cfg_t* cfg) {
    static const char* const keys[] = {"dir", "observations", "table_rates_s", "link_diagnostics", "compress", NULL};
    const toml_table_t *tab, *rates;
    const char* where = "output";
    const char* key;
    char path[SIM_MAXPATH], list[4][32];
    double rate;
    int i, j, n, flag, stat;

    if (!required(get_table(root, "", where, &tab), "", where) || !check_keys(tab, where, keys)) {
        return 0;
    }
    if (!required(get_string(tab, where, "dir", path, sizeof(path)), where, "dir") ||
        !resolve_path(where, "dir", path, cfg->outdir)) {
        return 0;
    }
    /* room for "/obs/<station>.rnx": createdir() copies the path of a file to
       a buffer of 1024 characters */
    if (strlen(cfg->outdir) + SIM_MAXNAME + 16 > SIM_MAXPATH) {
        return key_error(where, "dir", "is too long");
    }
    if ((stat = get_strings(tab, where, "observations", list[0], sizeof(list[0]), 4, &n)) < 0) {
        return 0;
    }
    if (stat) {
        if (n < 1) {
            return key_error(where, "observations", "must name at least one format");
        }
        for (i = 0; i < n; i++) {
            if (strcmp(list[i], "rinex-3.05") && strcmp(list[i], "rtcm3-msm7")) {
                return key_error(where, "observations", "has a value other than \"rinex-3.05\" and \"rtcm3-msm7\"");
            }
        }
        if (n != 1 || strcmp(list[0], "rinex-3.05")) {
            return key_error(where, "observations", "must be [\"rinex-3.05\"]: RTCM3 is not supported in this version");
        }
    }
    for (i = 0; i < SIM_NRATE; i++) {
        cfg->rate_ms[i] = 30000;
    }
    if ((stat = get_table(tab, where, "table_rates_s", &rates)) < 0) {
        return 0;
    }
    if (stat) {
        where = "output.table_rates_s";
        for (i = 0; (key = toml_key_in(rates, i)); i++) {
            for (j = 0; j < SIM_NRATE && strcmp(key, rate_names[j]); j++) {
            }
            if (j >= SIM_NRATE) {
                return key_error(where, key, "is not a key of the specification");
            }
            if (get_double(rates, where, key, &rate) <= 0) {
                return 0;
            }
            /* a table is written on a grid of whole milliseconds from the period start */
            rate *= 1E3;
            if (rate < 0.5 || rate > 86400E3 || fabs(rate - floor(rate + 0.5)) > 1E-6) {
                return key_error(where, key, "must be a multiple of 0.001 between 0.001 and 86400");
            }
            cfg->rate_ms[j] = (int64_t)floor(rate + 0.5);
        }
        where = "output";
    }
    flag = 0;
    if (get_bool(tab, where, "link_diagnostics", &flag) < 0) {
        return 0;
    }
    if (flag) {
        return key_error(where, "link_diagnostics", "= true is not supported in this version");
    }
    flag = 0;
    if (get_bool(tab, where, "compress", &flag) < 0) {
        return 0;
    }
    if (flag) {
        return key_error(where, "compress", "= true is not supported in this version");
    }
    return 1;
}
/* satellites and signals in the order the tables list them ---------------------------*/
static void order_lists(sim_cfg_t* cfg) {
    char id[2][8];
    int i, j, sat;

    cfg->nsat = 0;
    for (sat = 1; sat <= MAXSAT; sat++) {
        if (!(satsys(sat, NULL) & cfg->navsys)) {
            continue;
        }
        satno2id(sat, id[0]);
        for (j = cfg->nsat; j > 0; j--) {
            satno2id(cfg->sat[j - 1], id[1]);
            if (strcmp(id[1], id[0]) <= 0) {
                break;
            }
            cfg->sat[j] = cfg->sat[j - 1];
        }
        cfg->sat[j] = sat;
        cfg->nsat++;
    }
    for (i = 0; i < cfg->nsig; i++) {
        for (j = i; j > 0 && strcmp(cfg->sig[cfg->sigorder[j - 1]].name, cfg->sig[i].name) > 0; j--) {
            cfg->sigorder[j] = cfg->sigorder[j - 1];
        }
        cfg->sigorder[j] = i;
    }
}
void sim_real_str(double val, char* str) {
    char* e;

    snprintf(str, 32, "%.17g", val);
    if (strchr(str, '.')) {
        return;
    }
    if ((e = strchr(str, 'e'))) {
        memmove(e + 2, e, strlen(e) + 1);
        memcpy(e, ".0", 2);
    } else {
        strcat(str, ".0");
    }
}
/* hash of the configuration (sim-input.md section 1.6) ------------------------------------
 * The keys that the file holds, each as a line "key=value", sorted by key. A
 * value is written from what the parser read, not as the file spells it, and
 * the path of an input file is replaced by the hash of the file, so that the
 * hash says what is configured and not where it lies.
 *-----------------------------------------------------------------------------*/
typedef struct {
    char key[128];
    char* value;
} canon_t;

typedef struct {
    canon_t* line;
    int n, nmax;
    int error; /* out of memory */
} canon_list_t;

static void canon_append(canon_list_t* list, char** value, const char* str) {
    size_t n = *value ? strlen(*value) : 0;
    char* tmp = (char*)realloc(*value, n + strlen(str) + 1);

    if (!tmp) {
        list->error = 1;
        return;
    }
    strcpy(tmp + n, str);
    *value = tmp;
}
static int is_integer(const char* name) {
    int i;

    for (i = 0; integer_keys[i] && strcmp(integer_keys[i], name); i++) {
    }
    return integer_keys[i] != NULL;
}
/* the value of one key that is not a table */
static char* canon_value(canon_list_t* list, const toml_table_t* tab, const char* key, const char* name,
                         const sim_cfg_t* cfg) {
    static const char* const file_keys[][2] = {{"stations.file", "stations"},
                                               {"orbit_clock.nav", "nav"},
                                               {"orbit_clock.sp3", "sp3"},
                                               {"orbit_clock.clk", "clk"}};
    const toml_array_t* arr;
    toml_datum_t d;
    char num[32], file[64], *value = NULL;
    int i, j, n = 0;

    canon_append(list, &value, "");
    /* the keys that name input files */
    for (i = 0; i < cfg->ninput; i++) {
        if (cfg->input[i].comp >= 0) {
            snprintf(file, sizeof(file), "components.%s.file", comp_names[cfg->input[i].comp]);
            if (!strcmp(name, file)) {
                canon_append(list, &value, cfg->input[i].sha256);
                return value;
            }
        }
    }
    for (i = 0; i < 4; i++) {
        if (strcmp(name, file_keys[i][0])) {
            continue;
        }
        for (j = 0; j < cfg->ninput; j++) {
            if (!strcmp(cfg->input[j].role, file_keys[i][1])) {
                canon_append(list, &value, n++ ? "," : "");
                canon_append(list, &value, cfg->input[j].sha256);
            }
        }
        return value;
    }
    if ((arr = toml_array_in(tab, key))) {
        for (i = 0; i < toml_array_nelem(arr); i++) {
            d = toml_string_at(arr, i);
            canon_append(list, &value, i ? "," : "");
            canon_append(list, &value, d.ok ? d.u.s : "");
            if (d.ok) {
                free(d.u.s);
            }
        }
    } else if ((d = toml_string_in(tab, key)).ok) {
        canon_append(list, &value, d.u.s);
        free(d.u.s);
    } else if ((d = toml_bool_in(tab, key)).ok) {
        canon_append(list, &value, d.u.b ? "true" : "false");
    } else if (is_integer(name)) {
        d = toml_int_in(tab, key);
        snprintf(num, sizeof(num), "%lld", (long long)d.u.i);
        canon_append(list, &value, num);
    } else {
        /* every other number of the specification is a real one */
        d = toml_double_in(tab, key);
        sim_real_str(d.u.d, num);
        canon_append(list, &value, num);
    }
    return value;
}
static void canon_table(canon_list_t* list, const toml_table_t* tab, const char* where, const sim_cfg_t* cfg) {
    const toml_table_t* sub;
    const char* key;
    canon_t* tmp;
    char name[128];
    int i;

    for (i = 0; (key = toml_key_in(tab, i)); i++) {
        keyname(where, key, name, sizeof(name));
        if ((sub = toml_table_in(tab, key))) {
            canon_table(list, sub, name, cfg);
            continue;
        }
        if (!strcmp(name, "output.dir")) {
            continue; /* where the dataset goes, not what it is */
        }
        if (list->n >= list->nmax) {
            if (!(tmp = (canon_t*)realloc(list->line, sizeof(canon_t) * (size_t)(list->nmax + 32)))) {
                list->error = 1;
                return;
            }
            list->line = tmp;
            list->nmax += 32;
        }
        strcpy(list->line[list->n].key, name);
        list->line[list->n++].value = canon_value(list, tab, key, name, cfg);
    }
}
static int cmp_canon(const void* p1, const void* p2) {
    return strcmp(((const canon_t*)p1)->key, ((const canon_t*)p2)->key);
}
static int config_hash(const toml_table_t* root, sim_cfg_t* cfg) {
    canon_list_t list = {0};
    sim_sha256_t ctx;
    uint8_t digest[32];
    int i;

    canon_table(&list, root, "", cfg);
    if (!list.error) {
        qsort(list.line, (size_t)list.n, sizeof(canon_t), cmp_canon);
        sim_sha256_init(&ctx);
        for (i = 0; i < list.n; i++) {
            sim_sha256_update(&ctx, list.line[i].key, strlen(list.line[i].key));
            sim_sha256_update(&ctx, "=", 1);
            sim_sha256_update(&ctx, list.line[i].value, strlen(list.line[i].value));
            sim_sha256_update(&ctx, "\n", 1);
        }
        sim_sha256_final(&ctx, digest);
        sim_sha256_hex(digest, cfg->config_sha256);
    }
    for (i = 0; i < list.n; i++) {
        free(list.line[i].value);
    }
    free(list.line);
    return list.error ? sim_error("%s: out of memory", cfg_file) : 1;
}
/* 1 = the text holds the escape of a NUL character --------------------------------------------
 * In a basic string or a quoted key an odd number of backslashes before
 * u0000 or U00000000 is that escape. The same characters in a literal string
 * or a comment are plain text and are refused as well: telling the cases
 * apart takes a second parser, and one that disagreed with the real one would
 * let a NUL character through.
 *-----------------------------------------------------------------------------*/
static int nul_escape(const char* text) {
    const char* p = text;
    size_t n;

    while ((p = strchr(p, '\\'))) {
        n = strspn(p, "\\");
        p += n;
        if (n % 2 && ((*p == 'u' && !strncmp(p + 1, "0000", 4)) || (*p == 'U' && !strncmp(p + 1, "00000000", 8)))) {
            return 1;
        }
    }
    return 0;
}
/* parse a TOML file: NULL = error (reported) ------------------------------------------------
 * The parser decodes strings and keys into C strings: a NUL character in the
 * file, or the escape of one, would cut off what follows it there.
 *-----------------------------------------------------------------------------*/
static toml_table_t* read_toml(const char* path, const char* what) {
    toml_table_t* root;
    char errbuf[256], *text;

    if (!(text = read_text(path, what))) {
        return NULL;
    }
    if (nul_escape(text)) {
        free(text);
        sim_error("%s: the escape of a NUL character (\\u0000) is not accepted", path);
        return NULL;
    }
    root = toml_parse(text, errbuf, sizeof(errbuf));
    free(text);
    if (!root) {
        sim_error("%s: %s", path, errbuf);
    }
    return root;
}
/* noise or multipath of the stations from an external file (sim-input.md section 3) ----------
 * [default] and [stations.<name>], each with every parameter of the model: a
 * default of the program would be recorded nowhere.
 *-----------------------------------------------------------------------------*/
static int load_err_table(const toml_table_t* tab, const char* where, int comp, sim_err_t* err) {
    int i;

    if (!check_keys(tab, where, builtin_keys[comp])) {
        return 0;
    }
    for (i = 0; builtin_keys[comp][i]; i++) {
        if (!required(toml_key_exists(tab, builtin_keys[comp][i]) != 0, where, builtin_keys[comp][i])) {
            return 0;
        }
    }
    return load_err(tab, where, comp, err);
}
static int load_err_file(const toml_table_t* root, int comp, sim_cfg_t* cfg) {
    static const char* const keys[] = {"default", "stations", NULL};
    const toml_table_t *def, *list, *tab;
    const char* key;
    char where[SIM_MAXNAME + 16];
    sim_err_t err = {0.0, 0.0, 1.0, 0}, *dst;
    int i, j;

    if (!check_keys(root, "", keys) || get_table(root, "", "default", &def) < 0 ||
        get_table(root, "", "stations", &list) < 0 || (def && !load_err_table(def, "default", comp, &err))) {
        return 0;
    }
    for (i = 0; list && (key = toml_key_in(list, i)); i++) {
        for (j = 0; j < cfg->nsta && strcmp(cfg->sta[j].name, key); j++) {
        }
        if (j >= cfg->nsta) {
            return key_error("stations", key, "is not a station of the station file");
        }
    }
    for (j = 0; j < cfg->nsta; j++) {
        dst = comp == SIM_COMP_NOISE ? &cfg->sta[j].noise : &cfg->sta[j].mp;
        *dst = err;
        if (!list || !toml_key_exists(list, cfg->sta[j].name)) {
            if (!def) {
                return sim_error("%s: no table for station '%s' and no [default]", cfg_file, cfg->sta[j].name);
            }
            continue;
        }
        snprintf(where, sizeof(where), "stations.%s", cfg->sta[j].name);
        if (get_table(list, "stations", cfg->sta[j].name, &tab) < 0 || !load_err_table(tab, where, comp, dst)) {
            return 0;
        }
    }
    return 1;
}
/* noise and multipath of every station --------------------------------------------------------*/
static int load_station_err(sim_cfg_t* cfg) {
    static const int comp[2] = {SIM_COMP_MULTIPATH, SIM_COMP_NOISE};
    toml_table_t* root;
    int i, stat = 1;

    for (i = 0; i < cfg->nsta; i++) {
        cfg->sta[i].noise = cfg->par.noise;
        cfg->sta[i].mp = cfg->par.mp;
    }
    for (i = 0; i < 2 && stat; i++) {
        if (cfg->source[comp[i]] != SIM_SRC_EXTERNAL) {
            continue;
        }
        if (!(root = read_toml(cfg->ext[comp[i]], "parameter file"))) {
            return 0;
        }
        cfg_file = cfg->ext[comp[i]]; /* the file that the messages name */
        stat = load_err_file(root, comp[i], cfg);
        cfg_file = cfg->path;
        toml_free(root);
    }
    return stat;
}
/* heights at which the standard atmosphere of tropmodel() has a value -------------------------*/
static int check_heights(const sim_cfg_t* cfg) {
    int i;

    for (i = 0; i < cfg->nsta; i++) {
        if (cfg->sta[i].pos[2] < -100.0 || cfg->sta[i].pos[2] > 1E4) {
            return sim_error(
                "%s: station '%s' has a height of %.0f m: the troposphere needs one between -100 and 10000",
                cfg->stafile, cfg->sta[i].name, cfg->sta[i].pos[2]);
        }
    }
    return 1;
}
/* top level ------------------------------------------------------------------------------*/
static int load_root(const toml_table_t* root, sim_cfg_t* cfg) {
    static const char* const keys[] = {"spec",        "seed",        "scenario",   "period", "observables", "stations",
                                       "orbit_clock", "conventions", "components", "output", NULL};
    toml_datum_t seed;
    char spec[64];
    const char* p;

    if (!check_keys(root, "", keys)) {
        return 0;
    }
    if (!required(get_string(root, "", "spec", spec, sizeof(spec)), "", "spec")) {
        return 0;
    }
    if (strcmp(spec, SIM_SPEC_INPUT)) {
        return key_error("", "spec", "must be \"" SIM_SPEC_INPUT "\"");
    }
    if (!toml_key_exists(root, "seed")) {
        return key_error("", "seed", "is required");
    }
    seed = toml_int_in(root, "seed");
    if (!seed.ok) {
        return key_error("", "seed", "must be an integer");
    }
    cfg->seed = seed.u.i;

    /* a label for the reader of the manifest: copied, never interpreted */
    if (get_string(root, "", "scenario", cfg->scenario, sizeof(cfg->scenario)) < 0) {
        return 0;
    }
    for (p = cfg->scenario; *p; p++) {
        if ((unsigned char)*p < 0x20 || *p == 0x7F) {
            return key_error("", "scenario", "must not hold a control character");
        }
    }

    /* defaults of the builtin models (sim-input.md section 1.5) */
    cfg->par.clk_sigma = 3.0E-8;
    cfg->par.clk_tau = 3600.0;
    cfg->par.sat_code_sigma = 1.0;
    cfg->par.sat_code_intra = 0.3;
    cfg->par.rcv_code_sigma = 1.0;
    cfg->par.vtec_min = 5.0;
    cfg->par.vtec_amp = 15.0;
    cfg->par.zwd_sigma = 0.02;
    cfg->par.zwd_tau = 21600.0;
    cfg->par.mp = (sim_err_t){0.3, 0.003, 100.0, 0};
    cfg->par.noise = (sim_err_t){0.3, 0.003, 0.0, 1};
    cfg->par.slip_sig = 0.02;
    cfg->par.slip_sat = 0.05;
    cfg->par.slip_sta = 0.01;
    cfg->par.slip_max = 100;
    cfg->par.slip_lli = 1.0;
    cfg->par.out_rate = 1.0;
    cfg->par.out_len = 300.0;
    cfg->par.out_reset = 0.0;

    if (!load_period(root, cfg) || !load_observables(root, cfg) || !load_stations_table(root, cfg) ||
        !load_orbit_clock(root, cfg) || !load_conventions(root, cfg) || !load_components(root, cfg) ||
        !load_output(root, cfg)) {
        return 0;
    }
    if (cfg->source[SIM_COMP_TROPOSPHERE] != SIM_SRC_NONE && !check_heights(cfg)) {
        return 0;
    }
    order_lists(cfg);
    return hash_inputs(cfg) && config_hash(root, cfg) && load_station_err(cfg);
}
int sim_load_config(const char* path, sim_cfg_t* cfg) {
    toml_table_t* root;
    int stat;

    if (strlen(path) >= SIM_MAXPATH) {
        return sim_error("%s: path too long", path);
    }
    strcpy(cfg->path, path);
    cfg_file = cfg->path;

    if (!(root = read_toml(path, "configuration file"))) {
        return 0;
    }
    stat = load_root(root, cfg);
    toml_free(root);
    return stat;
}
void sim_free_config(sim_cfg_t* cfg) {
    sim_free_series(cfg);
    sim_free_events(cfg);
    free(cfg->sta);
    free(cfg->sel);
    cfg->sta = NULL;
    cfg->sel = NULL;
    cfg->nsta = cfg->nsel = 0;
}
gtime_t sim_time(const sim_cfg_t* cfg, int64_t ms) {
    /* whole milliseconds from the second of the period start: no rounding
       error accumulates and the result does not depend on where a run starts */
    int64_t t = (int64_t)floor(cfg->start.sec * 1E3 + 0.5) + ms;
    int64_t sec = t >= 0 ? t / 1000 : -((999 - t) / 1000); /* floor: a table row can precede the period */
    gtime_t time = cfg->start;

    time.time += (time_t)sec;
    time.sec = (double)(t - sec * 1000) * 1E-3;
    return time;
}
gtime_t sim_epoch(const sim_cfg_t* cfg, int64_t k) { return sim_time(cfg, k * cfg->interval_ms); }

void sim_time_str(const sim_cfg_t* cfg, int64_t ms, char* str) {
    gtime_t time = sim_time(cfg, ms);
    double ep[6];
    int msec = (int)floor(time.sec * 1E3 + 0.5);

    time.sec = 0.0;
    time2epoch(time, ep);
    snprintf(str, 24, "%04d-%02d-%02dT%02d:%02d:%02d.%03d", (int)ep[0], (int)ep[1], (int)ep[2], (int)ep[3], (int)ep[4],
             (int)ep[5], msec);
}
/* offset of a time from the period start (ms) -------------------------------------------*/
int64_t sim_offset(const sim_cfg_t* cfg, gtime_t time) {
    return (int64_t)(time.time - cfg->start.time) * 1000 + (int64_t)floor((time.sec - cfg->start.sec) * 1E3 + 0.5);
}
static const sim_sta_t* sort_sta; /* stations of the configuration being sorted */

static int cmp_station(const void* p1, const void* p2) {
    return strcmp(sort_sta[*(const int*)p1].name, sort_sta[*(const int*)p2].name);
}
int sim_select(sim_cfg_t* cfg, const char* stations, const char* start, const char* end) {
    gtime_t time[2];
    int64_t period = sim_offset(cfg, cfg->end);
    const char *p, *q;
    char name[SIM_MAXNAME];
    int i, j;

    if (!(cfg->sel = (int*)malloc(sizeof(int) * (size_t)cfg->nsta))) {
        return sim_error("out of memory");
    }
    cfg->nsel = 0;
    if (!stations) {
        for (i = 0; i < cfg->nsta; i++) {
            cfg->sel[cfg->nsel++] = i;
        }
    }
    for (p = stations; p; p = *q ? q + 1 : NULL) {
        if (!(q = strchr(p, ','))) {
            q = p + strlen(p);
        }
        if (q == p || q - p >= SIM_MAXNAME) {
            return sim_error("--stations: '%.*s' is not a station name", (int)(q - p), p);
        }
        snprintf(name, sizeof(name), "%.*s", (int)(q - p), p);
        for (i = 0; i < cfg->nsta && strcmp(cfg->sta[i].name, name); i++) {
        }
        if (i >= cfg->nsta) {
            return sim_error("--stations: station '%s' is not in %s", name, cfg->stafile);
        }
        for (j = 0; j < cfg->nsel; j++) {
            if (cfg->sel[j] == i) {
                return sim_error("--stations: station '%s' is named twice", name);
            }
        }
        cfg->sel[cfg->nsel++] = i;
    }
    /* the order of the tables: by name, whatever the order of the station file */
    sort_sta = cfg->sta;
    qsort(cfg->sel, (size_t)cfg->nsel, sizeof(int), cmp_station);

    cfg->span_ms[0] = 0;
    cfg->span_ms[1] = period;
    if (start) {
        if (!sim_parse_time(start, time) || !sim_parse_time(end, time + 1)) {
            return sim_error("--span: a time has the form YYYY-MM-DDThh:mm:ss[.sss] (GPST)");
        }
        cfg->span_ms[0] = sim_offset(cfg, time[0]);
        cfg->span_ms[1] = sim_offset(cfg, time[1]);
        if (cfg->span_ms[0] < 0 || cfg->span_ms[1] > period) {
            return sim_error("--span: the span is not inside the period of %s", cfg->path);
        }
        if (cfg->span_ms[0] >= cfg->span_ms[1]) {
            return sim_error("--span: the end must be later than the start");
        }
    }
    /* epochs with span start <= epoch < span end */
    cfg->k0 = (cfg->span_ms[0] + cfg->interval_ms - 1) / cfg->interval_ms;
    cfg->k1 = (cfg->span_ms[1] + cfg->interval_ms - 1) / cfg->interval_ms;
    if (cfg->k0 >= cfg->k1) {
        return sim_error("--span: the span has no observation epoch");
    }
    cfg->partial = cfg->nsel != cfg->nsta || cfg->span_ms[0] != 0 || cfg->span_ms[1] != period;
    return 1;
}
const char* sim_comp_name(int comp) { return comp_names[comp]; }

int sim_params(const sim_cfg_t* cfg, int comp, sim_param_t par[SIM_MAXPARAM]) {
    const sim_par_t* p = &cfg->par;
    int n = 0;

    if (cfg->source[comp] != SIM_SRC_BUILTIN) {
        return 0;
    }
    /* in alphabetical order of the keys */
    switch (comp) {
        case SIM_COMP_SAT_CODE_BIAS:
            par[n++] = (sim_param_t){"intra_freq_sigma_m", NULL, p->sat_code_intra};
            par[n++] = (sim_param_t){"sigma_m", NULL, p->sat_code_sigma};
            break;
        case SIM_COMP_RCV_CLOCK:
            par[n++] = (sim_param_t){"sigma_s", NULL, p->clk_sigma};
            par[n++] = (sim_param_t){"tau_s", NULL, p->clk_tau};
            break;
        case SIM_COMP_RCV_CODE_BIAS:
            par[n++] = (sim_param_t){"sigma_m", NULL, p->rcv_code_sigma};
            break;
        case SIM_COMP_IONOSPHERE:
            par[n++] = (sim_param_t){"vtec_amplitude_tecu", NULL, p->vtec_amp};
            par[n++] = (sim_param_t){"vtec_min_tecu", NULL, p->vtec_min};
            break;
        case SIM_COMP_TROPOSPHERE:
            par[n++] = (sim_param_t){"grad_e_m", NULL, p->grad_e};
            par[n++] = (sim_param_t){"grad_n_m", NULL, p->grad_n};
            par[n++] = (sim_param_t){"sigma_m", NULL, p->zwd_sigma};
            par[n++] = (sim_param_t){"tau_s", NULL, p->zwd_tau};
            break;
        case SIM_COMP_MULTIPATH:
            par[n++] = (sim_param_t){"code_sigma_m", NULL, p->mp.code};
            par[n++] = (sim_param_t){"elevation_dependence", p->mp.cosecant ? "cosecant" : "none", 0.0};
            par[n++] = (sim_param_t){"phase_sigma_m", NULL, p->mp.phase};
            par[n++] = (sim_param_t){"tau_s", NULL, p->mp.tau};
            break;
        case SIM_COMP_NOISE:
            par[n++] = (sim_param_t){"code_sigma_m", NULL, p->noise.code};
            par[n++] = (sim_param_t){"elevation_dependence", p->noise.cosecant ? "cosecant" : "none", 0.0};
            par[n++] = (sim_param_t){"phase_sigma_m", NULL, p->noise.phase};
            break;
        case SIM_COMP_SLIPS:
            par[n++] = (sim_param_t){"lli_fraction", NULL, p->slip_lli};
            par[n++] = (sim_param_t){"max_delta_cyc", NULL, (double)p->slip_max, 1};
            par[n++] = (sim_param_t){"satellite_rate_per_h", NULL, p->slip_sat};
            par[n++] = (sim_param_t){"signal_rate_per_h", NULL, p->slip_sig};
            par[n++] = (sim_param_t){"station_rate_per_h", NULL, p->slip_sta};
            break;
        case SIM_COMP_OUTAGES:
            par[n++] = (sim_param_t){"mean_length_s", NULL, p->out_len};
            par[n++] = (sim_param_t){"rate_per_day", NULL, p->out_rate};
            par[n++] = (sim_param_t){"reset_rate_per_day", NULL, p->out_reset};
            break;
        default:
            break;
    }
    return n;
}
