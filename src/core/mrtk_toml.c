/*------------------------------------------------------------------------------
 * mrtk_toml.c : TOML configuration file loader for MRTKLIB
 *
 * Copyright (C) 2026 H.SHIONO (MRTKLIB Project)
 *
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Maps TOML semantic section.key paths → legacy sysopts[] option names,
 * then uses the existing str2opt() infrastructure to set values.
 *----------------------------------------------------------------------------*/
#include "mrtklib/mrtk_toml.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "mrtklib/mrtk_const.h"
#include "mrtklib/mrtk_trace.h"
#include "tomlc99/toml.h"

/* ── TOML path → legacy option name mapping ────────────────────────────────── */

typedef struct {
    const char* toml_section; /* e.g. "positioning" */
    const char* toml_key;     /* e.g. "mode" */
    const char* legacy_name;  /* e.g. "pos1-posmode" */
} toml_map_t;

static const toml_map_t toml_mapping[] = {
    /* ── positioning ───────────────────────────────────────────────────────── */
    {"positioning", "mode", "pos1-posmode"},
    {"positioning", "correction", "pos1-correction"},
    {"positioning", "frequency", "pos1-frequency"},
    {"positioning", "solution_type", "pos1-soltype"},
    {"positioning", "elevation_mask", "pos1-elmask"},
    {"positioning", "dynamics", "pos1-dynamics"},
    {"positioning", "satellite_ephemeris", "pos1-sateph"},
    {"positioning", "constellations", "pos1-navsys"},
    {"positioning", "excluded_sats", "pos1-exclsats"},
    {"positioning", "bds2_sats", "pos2-bds2prn"},
    {"positioning", "bds_geo_sats", "pos2-bdsgeo"},
    {"positioning", "signals", "pos1-signals"},
    {"positioning", "robust", "pos1-robust"},
    {"positioning", "robust_k0", "pos1-robustk0"},
    {"positioning", "robust_k1", "pos1-robustk1"},
    {"positioning", "tdcp", "pos1-tdcp"},
    {"positioning", "tdcp_jump", "pos1-tdcpjump"},

    /* ── positioning.clas ──────────────────────────────────────────────────── */
    {"positioning.clas", "grid_selection_radius", "pos1-gridsel"},
    {"positioning.clas", "receiver_type", "pos1-rectype"},
    {"positioning.clas", "enhanced_spp_seed", "pos1-seedenh"},

    /* ── positioning.snr_mask ──────────────────────────────────────────────── */
    {"positioning.snr_mask", "rover_enabled", "pos1-snrmask_r"},
    {"positioning.snr_mask", "base_enabled", "pos1-snrmask_b"},
    {"positioning.snr_mask", "L1", "pos1-snrmask_L1"},
    {"positioning.snr_mask", "L2", "pos1-snrmask_L2"},
    {"positioning.snr_mask", "L5", "pos1-snrmask_L5"},

    /* ── positioning.corrections ───────────────────────────────────────────── */
    {"positioning.corrections", "satellite_antenna", "pos1-posopt1"},
    {"positioning.corrections", "receiver_antenna", "pos1-posopt2"},
    {"positioning.corrections", "phase_windup", "pos1-posopt3"},
    {"positioning.corrections", "exclude_eclipse", "pos1-posopt4"},
    {"positioning.corrections", "raim_fde", "pos1-posopt5"},
    {"positioning.corrections", "iono_compensation", "pos1-posopt6"},
    {"positioning.corrections", "partial_ar", "pos1-posopt7"},
    {"positioning.corrections", "shapiro_delay", "pos1-posopt8"},
    {"positioning.corrections", "no_phase_bias_adj", "pos1-posopt10"},
    {"positioning.corrections", "gps_frequency", "pos1-posopt11"},
    {"positioning.corrections", "snr_fixed", "pos1-posopt12"},
    {"positioning.corrections", "qzs_frequency", "pos1-posopt13"},
    {"positioning.corrections", "tidal_correction", "pos1-tidecorr"},

    /* ── positioning.atmosphere ─────────────────────────────────────────────── */
    {"positioning.atmosphere", "ionosphere", "pos1-ionoopt"},
    {"positioning.atmosphere", "troposphere", "pos1-tropopt"},

    /* ── ambiguity_resolution ──────────────────────────────────────────────── */
    {"ambiguity_resolution", "mode", "pos2-armode"},
    {"ambiguity_resolution", "gps_ar", "pos2-gpsarmode"},
    {"ambiguity_resolution", "glonass_ar", "pos2-gloarmode"},
    {"ambiguity_resolution", "bds_ar", "pos2-bdsarmode"},
    {"ambiguity_resolution", "qzs_ar", "pos2-qzsarmode"},
    {"ambiguity_resolution", "bds3_igso_sats", "pos2-bds3igso"},
    {"ambiguity_resolution", "systems", "pos2-arsys"},

    /* ── ambiguity_resolution.thresholds ───────────────────────────────────── */
    {"ambiguity_resolution.thresholds", "ratio", "pos2-arthres"},
    {"ambiguity_resolution.thresholds", "ratio1", "pos2-arthres1"},
    {"ambiguity_resolution.thresholds", "ratio5", "pos2-arthres5"},
    {"ambiguity_resolution.thresholds", "ratio6", "pos2-arthres6"},
    {"ambiguity_resolution.thresholds", "alpha", "pos2-aralpha"},
    {"ambiguity_resolution.thresholds", "elevation_mask", "pos2-arelmask"},
    {"ambiguity_resolution.thresholds", "hold_elevation", "pos2-elmaskhold"},
    {"ambiguity_resolution.thresholds", "max_pdop_ar", "pos2-maxpdopar"},
    {"ambiguity_resolution.thresholds", "max_pdop_hold", "pos2-maxpdophold"},
    {"ambiguity_resolution.thresholds", "reference_dop", "pos2-refdop"},

    /* ── ambiguity_resolution.counters ─────────────────────────────────────── */
    {"ambiguity_resolution.counters", "lock_count", "pos2-arlockcnt"},
    {"ambiguity_resolution.counters", "min_fix", "pos2-arminfix"},
    {"ambiguity_resolution.counters", "max_iterations", "pos2-armaxiter"},
    {"ambiguity_resolution.counters", "out_count", "pos2-aroutcnt"},

    /* ── ambiguity_resolution.partial_ar ───────────────────────────────────── */
    {"ambiguity_resolution.partial_ar", "min_ambiguities", "pos2-arminamb"},
    {"ambiguity_resolution.partial_ar", "max_excluded_sats", "pos2-armaxdelsat"},
    {"ambiguity_resolution.partial_ar", "min_fix_sats", "pos2-arminfixsats"},
    {"ambiguity_resolution.partial_ar", "min_drop_sats", "pos2-armindropsats"},
    {"ambiguity_resolution.partial_ar", "min_hold_sats", "pos2-arminholdsats"},
    {"ambiguity_resolution.partial_ar", "ar_filter", "pos2-arfilter"},

    /* ── ambiguity_resolution.hold ─────────────────────────────────────────── */
    {"ambiguity_resolution.hold", "variance", "pos2-varholdamb"},

    /* ── rejection ─────────────────────────────────────────────────────────── */
    {"rejection", "innovation", "pos2-rejionno"},
    {"rejection", "code_innovation", "pos2-rejcode"},
    {"rejection", "l1_l2_residual", "pos2-rejionno1"},
    {"rejection", "dispersive", "pos2-rejionno2"},
    {"rejection", "non_dispersive", "pos2-rejionno3"},
    {"rejection", "hold_chi_square", "pos2-rejionno4"},
    {"rejection", "fix_chi_square", "pos2-rejionno5"},
    {"rejection", "spp_residual", "pos2-rejethres"},
    {"rejection", "spp_min_sats", "pos2-rejeminsat"},
    {"rejection", "gdop", "pos2-rejgdop"},
    {"rejection", "pseudorange_diff", "pos2-rejdiffpse"},
    {"rejection", "position_error_count", "pos2-poserrcnt"},

    /* ── slip_detection ────────────────────────────────────────────────────── */
    {"slip_detection", "threshold", "pos2-slipthres"},
    {"slip_detection", "doppler", "pos2-thresdop"},

    /* ── kalman_filter ─────────────────────────────────────────────────────── */
    {"kalman_filter", "iterations", "pos2-niter"},

    /* ── kalman_filter.measurement_error ───────────────────────────────────── */
    {"kalman_filter.measurement_error", "code_phase_ratio_L1", "stats-eratio1"},
    {"kalman_filter.measurement_error", "code_phase_ratio_L2", "stats-eratio2"},
    {"kalman_filter.measurement_error", "code_phase_ratio_L5", "stats-eratio3"},
    {"kalman_filter.measurement_error", "semicodeless_code_factor", "stats-semicodeless"},
    {"kalman_filter.measurement_error", "phase", "stats-errphase"},
    {"kalman_filter.measurement_error", "phase_elevation", "stats-errphaseel"},
    {"kalman_filter.measurement_error", "phase_baseline", "stats-errphasebl"},
    {"kalman_filter.measurement_error", "doppler", "stats-errdoppler"},
    {"kalman_filter.measurement_error", "snr_max", "stats-snrmax"},
    {"kalman_filter.measurement_error", "snr_error", "stats-errsnr"},
    {"kalman_filter.measurement_error", "ionosphere", "stats-erriono"},
    {"kalman_filter.measurement_error", "troposphere", "stats-errtrop"},
    {"kalman_filter.measurement_error", "ura_ratio", "stats-uraratio"},

    /* ── kalman_filter.initial_std ─────────────────────────────────────────── */
    {"kalman_filter.initial_std", "bias", "stats-stdbias"},
    {"kalman_filter.initial_std", "ionosphere", "stats-stdiono"},
    {"kalman_filter.initial_std", "troposphere", "stats-stdtrop"},

    /* ── kalman_filter.process_noise ───────────────────────────────────────── */
    {"kalman_filter.process_noise", "bias", "stats-prnbias"},
    {"kalman_filter.process_noise", "ionosphere", "stats-prniono"},
    {"kalman_filter.process_noise", "iono_max", "stats-prnionomax"},
    {"kalman_filter.process_noise", "troposphere", "stats-prntrop"},
    {"kalman_filter.process_noise", "accel_h", "stats-prnaccelh"},
    {"kalman_filter.process_noise", "accel_v", "stats-prnaccelv"},
    {"kalman_filter.process_noise", "position_h", "stats-prnposith"},
    {"kalman_filter.process_noise", "position_v", "stats-prnpositv"},
    {"kalman_filter.process_noise", "position", "stats-prnpos"},
    {"kalman_filter.process_noise", "ifb", "stats-prnifb"},
    {"kalman_filter.process_noise", "iono_time_const", "stats-tconstiono"},
    {"kalman_filter.process_noise", "clock_stability", "stats-clkstab"},

    /* ── positioning.clas.adaptive_filter ──────────────────────────────────── */
    {"positioning.clas.adaptive_filter", "enabled", "pos2-prnadpt"},
    {"positioning.clas.adaptive_filter", "iono_forgetting", "pos2-forgetion"},
    {"positioning.clas.adaptive_filter", "iono_gain", "pos2-afgainion"},
    {"positioning.clas.adaptive_filter", "pva_forgetting", "pos2-forgetpva"},
    {"positioning.clas.adaptive_filter", "pva_gain", "pos2-afgainpva"},

    /* ── signals ───────────────────────────────────────────────────────────── */
    {"signals", "gps", "pos2-siggps"},
    {"signals", "qzs", "pos2-sigqzs"},
    {"signals", "galileo", "pos2-siggal"},
    {"signals", "bds2", "pos2-sigbds2"},
    {"signals", "bds3", "pos2-sigbds3"},

    /* ── positioning engine options ───────────────────────────────────────── */
    {"positioning.spp", "ignore_chi_error", "pos2-ign_chierr"},
    {"positioning.madoca", "iono_correction", "pos2-ionocorr"},
    {"positioning.ppp", "satellite_clock_bias", "pos2-pppsatcb"},
    {"positioning.ppp", "satellite_phase_bias", "pos2-pppsatpb"},
    {"positioning.ppp", "drop_uncorrected_code", "pos2-uncorrbias"},
    {"positioning.ppp", "clock_jump", "pos2-clkjump"},
    {"positioning.ppp", "max_bias_dt", "pos2-maxbiasdt"},
    {"positioning.ppp", "options", "misc-pppopt"},
    {"positioning.clas.ambiguities", "phase_shift", "pos2-phasshft"},
    {"positioning.clas.ambiguities", "isb", "pos2-isb"},
    {"positioning.clas.ambiguities", "reference_type", "pos2-rectype"},
    {"positioning.clas.resilience", "max_obs_loss", "misc-maxobsloss"},
    {"positioning.clas.resilience", "float_count", "misc-floatcnt"},
    {"positioning.clas.resilience", "l6_merge", "misc-l6mrg"},
    {"positioning.clas.resilience", "reset_interval", "misc-regularly"},
    {"positioning.relative", "max_age", "pos2-maxage"},
    {"positioning.relative", "baseline_length", "pos2-baselen"},
    {"positioning.relative", "baseline_sigma", "pos2-basesig"},
    {"positioning.relative", "time_interpolation", "misc-timeinterp"},

    /* ── input decoding ───────────────────────────────────────────────────── */
    {"input.rinex", "option_1", "misc-rnxopt1"},
    {"input.rinex", "option_2", "misc-rnxopt2"},
    {"input.rtcm", "options", "misc-rtcmopt"},
    {"input.sbas", "satellite", "misc-sbasatsel"},

    /* ── antenna.rover ─────────────────────────────────────────────────────── */
    {"antenna.rover", "position_type", "ant1-postype"},
    {"antenna.rover", "position_1", "ant1-pos1"},
    {"antenna.rover", "position_2", "ant1-pos2"},
    {"antenna.rover", "position_3", "ant1-pos3"},
    {"antenna.rover", "type", "ant1-anttype"},
    {"antenna.rover", "delta_e", "ant1-antdele"},
    {"antenna.rover", "delta_n", "ant1-antdeln"},
    {"antenna.rover", "delta_u", "ant1-antdelu"},

    /* ── antenna.base ──────────────────────────────────────────────────────── */
    {"antenna.base", "position_type", "ant2-postype"},
    {"antenna.base", "position_1", "ant2-pos1"},
    {"antenna.base", "position_2", "ant2-pos2"},
    {"antenna.base", "position_3", "ant2-pos3"},
    {"antenna.base", "type", "ant2-anttype"},
    {"antenna.base", "delta_e", "ant2-antdele"},
    {"antenna.base", "delta_n", "ant2-antdeln"},
    {"antenna.base", "delta_u", "ant2-antdelu"},
    {"antenna.base", "max_average_epochs", "ant2-maxaveep"},
    {"antenna.base", "init_reset", "ant2-initrst"},

    /* ── output ────────────────────────────────────────────────────────────── */
    {"output", "format", "out-solformat"},
    {"output", "header", "out-outhead"},
    {"output", "options", "out-outopt"},
    {"output", "velocity", "out-outvel"},
    {"output", "time_system", "out-timesys"},
    {"output", "time_format", "out-timeform"},
    {"output", "time_decimals", "out-timendec"},
    {"output", "coordinate_format", "out-degform"},
    {"output", "field_separator", "out-fieldsep"},
    {"output", "single_output", "out-outsingle"},
    {"output", "max_solution_std", "out-maxsolstd"},
    {"output", "height_type", "out-height"},
    {"output", "geoid_model", "out-geoid"},
    {"output", "static_solution", "out-solstatic"},
    {"output", "nmea_interval_1", "out-nmeaintv1"},
    {"output", "nmea_interval_2", "out-nmeaintv2"},
    {"output", "clas_nmea_source_id", "out-clasrefid"},
    {"output", "solution_status", "out-outstat"},

    /* ── files ─────────────────────────────────────────────────────────────── */
    {"files", "satellite_atx", "file-satantfile"},
    {"files", "receiver_atx", "file-rcvantfile"},
    {"files", "station_pos", "file-staposfile"},
    {"files", "geoid", "file-geoidfile"},
    {"files", "ionosphere", "file-ionofile"},
    {"files", "dcb", "file-dcbfile"},
    {"files", "eop", "file-eopfile"},
    {"files", "ocean_loading", "file-blqfile"},
    {"files", "temp_dir", "file-tempdir"},
    {"files", "trace", "file-tracefile"},
    {"files", "fcb", "file-fcbfile"},
    {"files", "bias_sinex", "file-biafile"},
    {"files", "cssr_grid", "file-cssrgridfile"},
    {"files", "isb_table", "file-isbfile"},
    {"files", "phase_cycle", "file-phacycfile"},

    /* ── server (rtkrcv runtime only) ──────────────────────────────────────── */
    {"server", "cycle_ms", "misc-svrcycle"},
    {"server", "timeout_ms", "misc-timeout"},
    {"server", "reconnect_ms", "misc-reconnect"},
    {"server", "nmea_cycle_ms", "misc-nmeacycle"},
    {"server", "buffer_size", "misc-buffsize"},
    {"server", "nav_msg_select", "misc-navmsgsel"},
    {"server", "proxy", "misc-proxyaddr"},
    {"server", "swap_margin", "misc-fswapmargin"},
    {"server", "start_cmd", "misc-startcmd"},
    {"server", "stop_cmd", "misc-stopcmd"},

    /* ── streams (rtkrcv rcvopts) ──────────────────────────────────────────── */
    {"streams.input.rover", "type", "inpstr1-type"},
    {"streams.input.rover", "path", "inpstr1-path"},
    {"streams.input.rover", "format", "inpstr1-format"},
    {"streams.input.base", "type", "inpstr2-type"},
    {"streams.input.base", "path", "inpstr2-path"},
    {"streams.input.base", "format", "inpstr2-format"},
    {"streams.input.base", "nmeareq", "inpstr2-nmeareq"},
    {"streams.input.base", "nmealat", "inpstr2-nmealat"},
    {"streams.input.base", "nmealon", "inpstr2-nmealon"},
    {"streams.input.base", "nmeahgt", "inpstr2-nmeahgt"},
    {"streams.input.correction", "type", "inpstr3-type"},
    {"streams.input.correction", "path", "inpstr3-path"},
    {"streams.input.correction", "format", "inpstr3-format"},
    {"streams.output.stream1", "type", "outstr1-type"},
    {"streams.output.stream1", "path", "outstr1-path"},
    {"streams.output.stream1", "format", "outstr1-format"},
    {"streams.output.stream2", "type", "outstr2-type"},
    {"streams.output.stream2", "path", "outstr2-path"},
    {"streams.output.stream2", "format", "outstr2-format"},
    {"streams.log.stream1", "type", "logstr1-type"},
    {"streams.log.stream1", "path", "logstr1-path"},
    {"streams.log.stream2", "type", "logstr2-type"},
    {"streams.log.stream2", "path", "logstr2-path"},
    {"streams.log.stream3", "type", "logstr3-type"},
    {"streams.log.stream3", "path", "logstr3-path"},

    /* ── console (rtkrcv rcvopts) ──────────────────────────────────────────── */
    {"console", "passwd", "console-passwd"},
    {"console", "timetype", "console-timetype"},
    {"console", "soltype", "console-soltype"},
    {"console", "solflag", "console-solflag"},

    /* ── files (rtkrcv rcvopts) ────────────────────────────────────────────── */
    {"files", "cmd_file_1", "file-cmdfile1"},
    {"files", "cmd_file_2", "file-cmdfile2"},
    {"files", "cmd_file_3", "file-cmdfile3"},

    {NULL, NULL, NULL} /* terminator */
};

/* ── Deprecated section.key aliases ────────────────────────────────────────── */

/* Old TOML paths retired by the section-taxonomy refactor (#266) and later
 * renames. Each is still accepted for backward compatibility: loadopts_toml()
 * applies the value and emits a one-line deprecation warning pointing at the
 * new path. The new location wins when both are present. saveopts_toml() does
 * not consult this table, so a re-saved file always uses the new layout.
 * Add an entry here whenever a section.key is renamed (see #286). */
typedef struct {
    const char* old_section;
    const char* old_key;
    const char* new_section;
    const char* new_key;
    const char* legacy_name;
} toml_alias_t;

static const toml_alias_t toml_alias[] = {
    /* [receiver] dismantled (#266) */
    {"receiver", "phase_shift", "positioning.clas.ambiguities", "phase_shift", "pos2-phasshft"},
    {"receiver", "isb", "positioning.clas.ambiguities", "isb", "pos2-isb"},
    {"receiver", "reference_type", "positioning.clas.ambiguities", "reference_type", "pos2-rectype"},
    {"receiver", "iono_correction", "positioning.madoca", "iono_correction", "pos2-ionocorr"},
    {"receiver", "ignore_chi_error", "positioning.spp", "ignore_chi_error", "pos2-ign_chierr"},
    {"receiver", "ppp_sat_clock_bias", "positioning.ppp", "satellite_clock_bias", "pos2-pppsatcb"},
    {"receiver", "ppp_sat_phase_bias", "positioning.ppp", "satellite_phase_bias", "pos2-pppsatpb"},
    {"receiver", "max_bias_dt", "positioning.ppp", "max_bias_dt", "pos2-maxbiasdt"},
    {"receiver", "uncorr_bias", "positioning.ppp", "drop_uncorrected_code", "pos2-uncorrbias"},
    {"receiver", "max_age", "positioning.relative", "max_age", "pos2-maxage"},
    {"receiver", "baseline_length", "positioning.relative", "baseline_length", "pos2-baselen"},
    {"receiver", "baseline_sigma", "positioning.relative", "baseline_sigma", "pos2-basesig"},
    /* keys moved out of [server] (#266) */
    {"server", "max_obs_loss", "positioning.clas.resilience", "max_obs_loss", "misc-maxobsloss"},
    {"server", "float_count", "positioning.clas.resilience", "float_count", "misc-floatcnt"},
    {"server", "l6_margin", "positioning.clas.resilience", "l6_merge", "misc-l6mrg"},
    {"server", "regularly", "positioning.clas.resilience", "reset_interval", "misc-regularly"},
    {"server", "ppp_option", "positioning.ppp", "options", "misc-pppopt"},
    {"server", "time_interpolation", "positioning.relative", "time_interpolation", "misc-timeinterp"},
    {"server", "rinex_option_1", "input.rinex", "option_1", "misc-rnxopt1"},
    {"server", "rinex_option_2", "input.rinex", "option_2", "misc-rnxopt2"},
    {"server", "rtcm_option", "input.rtcm", "options", "misc-rtcmopt"},
    {"server", "sbas_satellite", "input.sbas", "satellite", "misc-sbasatsel"},
    /* [adaptive_filter] nested under CLAS (#287) */
    {"adaptive_filter", "enabled", "positioning.clas.adaptive_filter", "enabled", "pos2-prnadpt"},
    {"adaptive_filter", "iono_forgetting", "positioning.clas.adaptive_filter", "iono_forgetting", "pos2-forgetion"},
    {"adaptive_filter", "iono_gain", "positioning.clas.adaptive_filter", "iono_gain", "pos2-afgainion"},
    {"adaptive_filter", "pva_forgetting", "positioning.clas.adaptive_filter", "pva_forgetting", "pos2-forgetpva"},
    {"adaptive_filter", "pva_gain", "positioning.clas.adaptive_filter", "pva_gain", "pos2-afgainpva"},
    {NULL, NULL, NULL, NULL, NULL} /* terminator */
};

/* Sections owned by a specific app (not the positioning option table); their
 * keys must not be flagged as unknown. */
static const char* const toml_app_sections[] = {"cssr2rtcm3", "signal_remap", NULL};

/* ── Helper: navigate nested TOML tables ───────────────────────────────────── */

/**
 * @brief Navigate to a nested TOML table by dotted path.
 * @param[in] root  Root TOML table.
 * @param[in] path  Dotted path (e.g. "positioning.atmosphere").
 * @return Pointer to the nested table, or NULL if not found.
 */
static toml_table_t* navigate_table(toml_table_t* root, const char* path) {
    char buf[256];
    char *p, *tok;
    toml_table_t* tbl = root;

    if (!path || !*path) {
        return root;
    }

    strncpy(buf, path, sizeof(buf) - 1);
    buf[sizeof(buf) - 1] = '\0';

    for (tok = buf; (p = strchr(tok, '.')) != NULL; tok = p + 1) {
        *p = '\0';
        tbl = toml_table_in(tbl, tok);
        if (!tbl) {
            return NULL;
        }
    }
    /* last segment */
    if (*tok) {
        tbl = toml_table_in(tbl, tok);
    }
    return tbl;
}

/* ── Helper: unknown-key detection ─────────────────────────────────────────── */

/**
 * @brief Report whether a section.key pair is recognized by the loader.
 * @param[in] section  Dotted TOML section path.
 * @param[in] key      Leaf key name.
 * @return 1 if the key is in the mapping, an alias, or an app-owned section.
 */
static int is_known_key(const char* section, const char* key) {
    const toml_map_t* m;
    const toml_alias_t* a;
    const char* const* s;

    for (s = toml_app_sections; *s; s++) {
        if (!strcmp(section, *s)) {
            return 1;
        }
    }
    /* positioning.systems is a string-list key handled outside toml_mapping */
    if (!strcmp(section, "positioning") && !strcmp(key, "systems")) {
        return 1;
    }
    for (m = toml_mapping; m->toml_section; m++) {
        if (!strcmp(m->toml_section, section) && !strcmp(m->toml_key, key)) {
            return 1;
        }
    }
    for (a = toml_alias; a->old_section; a++) {
        if (!strcmp(a->old_section, section) && !strcmp(a->old_key, key)) {
            return 1;
        }
    }
    return 0;
}

/**
 * @brief Recursively walk a parsed TOML table and warn on unrecognized keys.
 *        Sub-tables extend the dotted section path; scalar/array leaves are
 *        checked against is_known_key(). Catches values silently dropped
 *        because their section.key is not in the mapping (typo or stale name).
 * @param[in] tab   TOML table to walk.
 * @param[in] path  Dotted section path accumulated so far ("" at the root).
 */
static void check_unknown_keys(toml_table_t* tab, const char* path) {
    int i, n = toml_table_nkval(tab) + toml_table_narr(tab) + toml_table_ntab(tab);
    char subpath[256];

    for (i = 0; i < n; i++) {
        const char* key = toml_key_in(tab, i);
        toml_table_t* sub;
        if (!key) {
            continue;
        }
        sub = toml_table_in(tab, key);
        if (sub) {
            if (*path) {
                snprintf(subpath, sizeof(subpath), "%s.%s", path, key);
            } else {
                snprintf(subpath, sizeof(subpath), "%s", key);
            }
            check_unknown_keys(sub, subpath);
        } else if (!is_known_key(path, key)) {
            fprintf(stderr, "TOML: unknown key [%s].%s (ignored)\n", *path ? path : "(root)", key);
        }
    }
}

/* ── Helper: read a TOML value as string for str2opt() ─────────────────────── */

/**
 * @brief Read a TOML key value and convert to string representation
 *        compatible with str2opt().
 * @param[in]  tbl   TOML table containing the key.
 * @param[in]  key   Key name within the table.
 * @param[out] buf   Buffer to receive the string value.
 * @param[in]  bufsz Size of buf.
 * @return 1 if key found and converted, 0 if not found.
 */
static int toml_val_to_str(toml_table_t* tbl, const char* key, char* buf, int bufsz) {
    toml_datum_t d;
    toml_array_t* arr;
    int i, n, len;
    char* p;

    /* Try string first */
    d = toml_string_in(tbl, key);
    if (d.ok) {
        strncpy(buf, d.u.s, bufsz - 1);
        buf[bufsz - 1] = '\0';
        free(d.u.s);
        return 1;
    }

    /* Try boolean */
    d = toml_bool_in(tbl, key);
    if (d.ok) {
        strncpy(buf, d.u.b ? "on" : "off", bufsz - 1);
        buf[bufsz - 1] = '\0';
        return 1;
    }

    /* Try integer */
    d = toml_int_in(tbl, key);
    if (d.ok) {
        snprintf(buf, bufsz, "%lld", (long long)d.u.i);
        return 1;
    }

    /* Try double */
    d = toml_double_in(tbl, key);
    if (d.ok) {
        snprintf(buf, bufsz, "%.15g", d.u.d);
        return 1;
    }

    /* Try array (comma-separated: numbers for SNR masks, strings for signals) */
    arr = toml_array_in(tbl, key);
    if (arr) {
        int rem;
        n = toml_array_nelem(arr);
        p = buf;
        for (i = 0; i < n; i++) {
            rem = (int)(bufsz - (p - buf));
            if (rem < 2) {
                break;
            }
            /* try string element first */
            d = toml_string_at(arr, i);
            if (d.ok) {
                if (i > 0) {
                    *p++ = ',';
                    rem--;
                }
                len = snprintf(p, rem, "%s", d.u.s);
                p += (len < rem) ? len : rem - 1;
                free(d.u.s);
                continue;
            }
            d = toml_double_at(arr, i);
            if (d.ok) {
                if (i > 0) {
                    *p++ = ',';
                    rem--;
                }
                len = snprintf(p, rem, "%.0f", d.u.d);
                p += (len < rem) ? len : rem - 1;
            } else {
                d = toml_int_at(arr, i);
                if (d.ok) {
                    if (i > 0) {
                        *p++ = ',';
                        rem--;
                    }
                    len = snprintf(p, rem, "%lld", (long long)d.u.i);
                    p += (len < rem) ? len : rem - 1;
                }
            }
        }
        *p = '\0';
        return 1;
    }

    return 0;
}

/* ── constellation name → bitmask conversion ──────────────────────────────── */

static int navsys_stricmp(const char* a, const char* b) {
    for (; *a && *b; a++, b++) {
        int ca = (*a >= 'A' && *a <= 'Z') ? *a + 32 : *a;
        int cb = (*b >= 'A' && *b <= 'Z') ? *b + 32 : *b;
        if (ca != cb) return ca - cb;
    }
    return (unsigned char)*a - (unsigned char)*b;
}

static int navsys_str2mask(const char* name) {
    static const struct {
        const char* str;
        int mask;
    } tbl[] = {
        {"GPS", SYS_GPS},  {"G", SYS_GPS},   {"SBAS", SYS_SBS},    {"S", SYS_SBS},      {"GLONASS", SYS_GLO},
        {"GLO", SYS_GLO},  {"R", SYS_GLO},   {"Galileo", SYS_GAL}, {"GAL", SYS_GAL},    {"E", SYS_GAL},
        {"QZSS", SYS_QZS}, {"QZS", SYS_QZS}, {"J", SYS_QZS},       {"BeiDou", SYS_CMP}, {"BDS", SYS_CMP},
        {"CMP", SYS_CMP},  {"C", SYS_CMP},   {"NavIC", SYS_IRN},   {"IRNSS", SYS_IRN},  {"IRN", SYS_IRN},
        {"I", SYS_IRN},
    };
    int i;
    for (i = 0; i < (int)(sizeof(tbl) / sizeof(tbl[0])); i++) {
        if (!navsys_stricmp(name, tbl[i].str)) return tbl[i].mask;
    }
    return 0;
}

/* ── loadopts_toml ─────────────────────────────────────────────────────────── */

extern int loadopts_toml(const char* file, opt_t* opts) {
    FILE* fp;
    toml_table_t* root;
    char errbuf[256];
    const toml_map_t* m;
    const toml_alias_t* a;
    toml_table_t* tbl;
    opt_t* opt;
    char valbuf[2048];
    int count = 0;

    trace(NULL, 3, "loadopts_toml: file=%s\n", file);

    if (!(fp = fopen(file, "r"))) {
        trace(NULL, 1, "loadopts_toml: file open error (%s)\n", file);
        return 0;
    }

    root = toml_parse_file(fp, errbuf, sizeof(errbuf));
    fclose(fp);

    if (!root) {
        trace(NULL, 1, "loadopts_toml: parse error (%s): %s\n", file, errbuf);
        fprintf(stderr, "TOML parse error in %s: %s\n", file, errbuf);
        return 0;
    }

    /* Walk the mapping table */
    for (m = toml_mapping; m->toml_section; m++) {
        /* Navigate to the TOML section */
        tbl = navigate_table(root, m->toml_section);
        if (!tbl) {
            continue;
        }

        /* Read the value */
        if (!toml_val_to_str(tbl, m->toml_key, valbuf, sizeof(valbuf))) {
            continue;
        }

        /* Find the legacy option and set it */
        opt = searchopt(m->legacy_name, opts);
        if (!opt) {
            trace(NULL, 2, "loadopts_toml: unknown legacy key %s\n", m->legacy_name);
            continue;
        }

        if (!str2opt(opt, valbuf)) {
            fprintf(stderr, "TOML: invalid value for %s.%s = %s (legacy: %s)\n", m->toml_section, m->toml_key, valbuf,
                    m->legacy_name);
            continue;
        }
        count++;
    }

    /* Accept retired section.key paths for backward compatibility, warning the
     * user to migrate. The new location (already read above) takes precedence.
     * Mirrors the main mapping loop's error handling: stay silent when this
     * opts table does not own the legacy option (e.g. the same file loaded
     * into rcvopts), and report an invalid value on a str2opt() failure. */
    for (a = toml_alias; a->old_section; a++) {
        toml_table_t* ntbl;
        tbl = navigate_table(root, a->old_section);
        if (!tbl || !toml_val_to_str(tbl, a->old_key, valbuf, sizeof(valbuf))) {
            continue; /* old key not present */
        }
        opt = searchopt(a->legacy_name, opts);
        if (!opt) {
            continue; /* legacy option not in this opts table */
        }
        ntbl = navigate_table(root, a->new_section);
        if (ntbl && toml_key_exists(ntbl, a->new_key)) {
            fprintf(stderr, "TOML: [%s].%s is deprecated and ignored; [%s].%s takes precedence\n", a->old_section,
                    a->old_key, a->new_section, a->new_key);
            continue;
        }
        fprintf(stderr, "TOML: [%s].%s is deprecated; move it to [%s].%s\n", a->old_section, a->old_key, a->new_section,
                a->new_key);
        if (!str2opt(opt, valbuf)) {
            fprintf(stderr, "TOML: invalid value for %s.%s = %s (legacy: %s)\n", a->old_section, a->old_key, valbuf,
                    a->legacy_name);
            continue;
        }
        count++;
    }

    /* Handle positioning.systems string list (overrides constellations) */
    {
        toml_table_t* pos_tbl = navigate_table(root, "positioning");
        if (pos_tbl) {
            toml_array_t* arr = toml_array_in(pos_tbl, "systems");
            if (arr) {
                int mask = 0, nelem = toml_array_nelem(arr);
                int k;
                for (k = 0; k < nelem; k++) {
                    toml_datum_t d = toml_string_at(arr, k);
                    if (d.ok) {
                        int sys = navsys_str2mask(d.u.s);
                        if (sys) {
                            mask |= sys;
                        } else {
                            fprintf(stderr, "TOML: unknown constellation '%s' in positioning.systems\n", d.u.s);
                        }
                        free(d.u.s);
                    }
                }
                {
                    opt_t* opt = searchopt("pos1-navsys", opts);
                    if (opt) {
                        *(int*)opt->var = mask;
                    }
                }
            }
        }
    }

    /* Handle positioning.excluded_sats as string list (joins to space-separated) */
    {
        toml_table_t* pos_tbl = navigate_table(root, "positioning");
        if (pos_tbl) {
            toml_array_t* arr = toml_array_in(pos_tbl, "excluded_sats");
            if (arr) {
                opt_t* opt = searchopt("pos1-exclsats", opts);
                if (opt) {
                    char* buf = (char*)opt->var;
                    int nelem = toml_array_nelem(arr), k, pos = 0;
                    buf[0] = '\0';
                    for (k = 0; k < nelem; k++) {
                        toml_datum_t d = toml_string_at(arr, k);
                        if (d.ok) {
                            if (pos > 0 && pos < 1023) {
                                buf[pos++] = ' ';
                            }
                            int len = (int)strlen(d.u.s);
                            if (pos + len < 1024) {
                                memcpy(buf + pos, d.u.s, len);
                                pos += len;
                            }
                            free(d.u.s);
                        }
                    }
                    buf[pos] = '\0';
                }
            }
        }
    }

    /* Warn on any key the loader does not recognize (typo, or a stale name with
     * no alias) so it does not silently fall back to a default. rtkrcv loads
     * the same file twice per logical load (once for rcvopts, once for
     * sysopts), which would print every warning twice; sweep once per file
     * fingerprint (path + mtime + size), so an edited file is re-checked on
     * reload but a back-to-back second pass is not. When the file cannot be
     * fingerprinted, fail open: sweeping twice beats losing the warnings. */
    {
        static char swept_path[MAXSTRPATH];
        static time_t swept_mtime;
        static off_t swept_size;
        struct stat st;
        if (stat(file, &st) != 0) {
            check_unknown_keys(root, "");
        } else if (strcmp(file, swept_path) != 0 || st.st_mtime != swept_mtime || st.st_size != swept_size) {
            check_unknown_keys(root, "");
            snprintf(swept_path, sizeof(swept_path), "%s", file);
            swept_mtime = st.st_mtime;
            swept_size = st.st_size;
        }
    }

    toml_free(root);

    trace(NULL, 3, "loadopts_toml: loaded %d options from %s\n", count, file);
    return 1;
}

/* ── saveopts_toml ─────────────────────────────────────────────────────────── */

extern int saveopts_toml(const char* file, const char* comment, const opt_t* opts) {
    FILE* fp;
    const toml_map_t *m, *k;
    opt_t* opt;
    char valbuf[2048];
    int nsec = 0, header;

    trace(NULL, 3, "saveopts_toml: file=%s\n", file);

    if (!(fp = fopen(file, "w"))) {
        trace(NULL, 1, "saveopts_toml: file open error (%s)\n", file);
        return 0;
    }

    fprintf(fp, "# MRTKLIB Configuration (TOML v1.0.0)\n");
    if (comment) {
        fprintf(fp, "# %s\n", comment);
    }
    fprintf(fp, "\n");

    /* One header per section: a section can appear at more than one place in
     * the mapping ([files] for sysopts and for the rtkrcv cmd_file_* keys), and
     * a table that holds both would otherwise get the header twice, which is
     * not valid TOML (#342). Keys go under the first place of their section. */
    for (m = toml_mapping; m->toml_section; m++) {
        for (k = toml_mapping; k < m && strcmp(k->toml_section, m->toml_section) != 0; k++) {
        }
        if (k < m) {
            continue; /* section already written */
        }
        header = 0;
        for (k = m; k->toml_section; k++) {
            if (strcmp(k->toml_section, m->toml_section) != 0 || !(opt = searchopt(k->legacy_name, (opt_t*)opts))) {
                continue;
            }
            if (!header) {
                if (nsec++ > 0) {
                    fprintf(fp, "\n");
                }
                fprintf(fp, "[%s]\n", m->toml_section);
                header = 1;
            }

            /* Value */
            opt2str(opt, valbuf);

            /* Format based on type */
            switch (opt->format) {
                case 0: /* int */
                    fprintf(fp, "%-24s = %s\n", k->toml_key, valbuf);
                    break;
                case 1: /* double */
                    fprintf(fp, "%-24s = %s\n", k->toml_key, valbuf);
                    break;
                case 2: /* string */
                    fprintf(fp, "%-24s = \"%s\"\n", k->toml_key, valbuf);
                    break;
                case 3: /* enum */
                    fprintf(fp, "%-24s = \"%s\"\n", k->toml_key, valbuf);
                    break;
            }
        }
    }

    fclose(fp);
    return 1;
}
