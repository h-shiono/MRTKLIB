/*------------------------------------------------------------------------------
 * sim.h : internal definitions of the `mrtk sim` observation simulator
 *
 * Copyright (C) 2026, MRTKLIB Contributors, All rights reserved.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * description : Types and functions shared by the sources of `mrtk sim`. The
 *               interface the simulator is built to is specified in
 *               docs/reference/sim-input.md (configuration and inputs) and
 *               docs/reference/sim-truth.md (conventions and outputs).
 *
 *-----------------------------------------------------------------------------*/
#ifndef MRTK_SIM_H
#define MRTK_SIM_H

#include <stdint.h>

#include "mrtklib/mrtk_foundation.h"
#include "mrtklib/mrtk_nav.h"
#include "mrtklib/mrtk_time.h"

#define SIM_SPEC_INPUT "sim-input-v0" /* identifier of the input specification */

#define SIM_MAXPATH 1024 /* max length of a file path, terminator included */
#define SIM_MAXFILE 16   /* max number of files of one orbit/clock key */
#define SIM_MAXSIG NFREQ /* max number of signals: one observation slot each */
#define SIM_MAXNAME 32   /* max length of a station name, terminator included */
#define SIM_MAXLABEL 64  /* max length of a free-form station label, terminator included */

/* orbit and clock modes (sim-truth.md section 4) */
enum { SIM_ORB_FINAL = 0, SIM_ORB_NONE };

/* component sources */
enum { SIM_SRC_NONE = 0, SIM_SRC_BUILTIN, SIM_SRC_EXTERNAL };

/* components, in the order the truth manifest lists them */
enum {
    SIM_COMP_SAT_CODE_BIAS = 0,
    SIM_COMP_SAT_PHASE_BIAS,
    SIM_COMP_RCV_CLOCK,
    SIM_COMP_RCV_CODE_BIAS,
    SIM_COMP_RCV_PHASE_BIAS,
    SIM_COMP_IONOSPHERE,
    SIM_COMP_TROPOSPHERE,
    SIM_COMP_MULTIPATH,
    SIM_COMP_NOISE,
    SIM_COMP_SLIPS,
    SIM_COMP_OUTAGES,
    SIM_NCOMP
};

/* tables whose rate `output.table_rates_s` sets */
enum { SIM_RATE_SAT_ORBIT_CLOCK = 0, SIM_RATE_SAT_BIAS, SIM_RATE_RCV_BIAS, SIM_RATE_TROPO, SIM_RATE_IONO, SIM_NRATE };

/** @brief One simulated signal. Signal i fills observation slot i. */
typedef struct {
    char name[4];  /**< name of the specification, e.g. "L1C" */
    uint8_t code;  /**< observation code (CODE_???) */
    double freq;   /**< carrier frequency (Hz) */
    double lambda; /**< carrier wavelength (m) */
} sim_sig_t;

/** @brief One station of the station file. */
typedef struct {
    char name[SIM_MAXNAME];      /**< station name: the identifier everywhere */
    double rr[3];                /**< true position, ECEF (m) */
    double pos[3];               /**< true position, geodetic {lat,lon,h} (rad,rad,m) */
    char antenna[SIM_MAXLABEL];  /**< free-form label, copied through */
    char receiver[SIM_MAXLABEL]; /**< free-form label, copied through */
    char tier[SIM_MAXLABEL];     /**< free-form label, copied through */
} sim_sta_t;

/** @brief A loaded `sim.toml`. Paths are resolved (sim-input.md section 1). */
typedef struct {
    char path[SIM_MAXPATH]; /**< the configuration file as given */
    int64_t seed;           /**< random seed */
    gtime_t start, end;     /**< period (GPST), end not included */
    int64_t interval_ms;    /**< epoch interval (ms) */
    int64_t nepoch;         /**< number of epochs of the period */
    int navsys;             /**< systems (SYS_???) */
    int nsig;               /**< number of signals */
    sim_sig_t sig[SIM_MAXSIG];
    double elmask; /**< elevation mask (rad) */
    char stafile[SIM_MAXPATH];
    int nsta;
    sim_sta_t* sta; /**< stations, in the order of the station file */
    int mode;       /**< orbit and clock mode (SIM_ORB_???) */
    int nnav, nsp3, nclk;
    char nav[SIM_MAXFILE][SIM_MAXPATH];
    char sp3[SIM_MAXFILE][SIM_MAXPATH];
    char clk[SIM_MAXFILE][SIM_MAXPATH];
    int source[SIM_NCOMP];        /**< source of each component (SIM_SRC_???) */
    char outdir[SIM_MAXPATH];     /**< dataset directory */
    double table_rate[SIM_NRATE]; /**< table rates (s) */
} sim_cfg_t;

/**
 * @brief Report an error of `mrtk sim` on stderr.
 * @param[in] format  printf format, without the trailing newline
 * @return 0, so that a caller can `return sim_error(...)`
 */
int sim_error(const char* format, ...);

/**
 * @brief Load and validate a configuration file.
 *
 * Every key the specification does not define is an error, and so is a value
 * the specification defines but this version does not implement.
 *
 * @param[in]  path  configuration file (`sim.toml`)
 * @param[out] cfg   configuration, zeroed by the caller; release with sim_free_config()
 * @return 1 on success, 0 on error (reported on stderr)
 */
int sim_load_config(const char* path, sim_cfg_t* cfg);

/**
 * @brief Release what sim_load_config() allocated.
 * @param[in,out] cfg  configuration
 */
void sim_free_config(sim_cfg_t* cfg);

/**
 * @brief Time of an observation epoch (the receiver clock reading).
 * @param[in] cfg  configuration
 * @param[in] k    epoch index in the period, 0 at the period start
 * @return `start + k * interval`, computed from k so that it does not depend
 *         on where a run starts
 */
gtime_t sim_epoch(const sim_cfg_t* cfg, int64_t k);

/**
 * @brief Read the navigation, orbit and clock files the mode uses.
 * @param[in]     cfg  configuration
 * @param[in,out] nav  navigation data, zeroed by the caller
 * @return 1 on success, 0 on error (reported on stderr)
 */
int sim_load_products(const sim_cfg_t* cfg, nav_t* nav);

/**
 * @brief True satellite position, velocity and clock at a GPST time.
 * @param[in]  cfg   configuration (orbit and clock mode)
 * @param[in]  nav   navigation data
 * @param[in]  time  time (GPST)
 * @param[in]  teph  observation epoch that selects the broadcast record
 * @param[in]  sat   satellite number
 * @param[out] rs    position and velocity, ECEF at `time` {x,y,z,vx,vy,vz} (m|m/s)
 * @param[out] dts   effective clock {bias,drift} (s|s/s), periodic relativistic term included
 * @return 1 on success, 0 when the mode has no truth for the satellite at that time
 */
int sim_sat_truth(const sim_cfg_t* cfg, const nav_t* nav, gtime_t time, gtime_t teph, int sat, double* rs, double* dts);

/**
 * @brief Generate the observation files of all stations.
 * @param[in] cfg  configuration
 * @param[in] nav  navigation data
 * @return 1 on success, 0 on error (reported on stderr)
 */
int sim_generate(const sim_cfg_t* cfg, const nav_t* nav);

#endif /* MRTK_SIM_H */
