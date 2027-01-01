/*------------------------------------------------------------------------------
 * mrtk_obs.h : observation data type definitions and functions
 *
 * Copyright (C) 2026 H.SHIONO (MRTKLIB Project)
 * Copyright (C) 2023-2025 Cabinet Office, Japan
 * Copyright (C) 2024-2025 Lighthouse Technology & Consulting Co. Ltd.
 * Copyright (C) 2023-2025 Japan Aerospace Exploration Agency
 * Copyright (C) 2023-2025 TOSHIBA ELECTRONIC TECHNOLOGIES CORPORATION
 * Copyright (C) 2015- Mitsubishi Electric Corp.
 * Copyright (C) 2014 Geospatial Information Authority of Japan
 * Copyright (C) 2014 T.SUZUKI
 * Copyright (C) 2007-2023 T.TAKASU
 *
 * SPDX-License-Identifier: BSD-2-Clause
 *----------------------------------------------------------------------------*/
/**
 * @file mrtk_obs.h
 * @brief MRTKLIB Observation Module — Observation data types and utility
 *        functions.
 *
 * This header provides the fundamental GNSS observation data types
 * (obsd_t, obs_t, snrmask_t) and observation utility functions extracted
 * from rtklib.h/rtkcmn.c with zero algorithmic changes.
 *
 * @note Functions declared here are implemented in mrtk_obs.c.
 */
#ifndef MRTK_OBS_H
#define MRTK_OBS_H

#ifdef __cplusplus
extern "C" {
#endif

#include "mrtklib/mrtk_foundation.h"
#include "mrtklib/mrtk_time.h"

/*============================================================================
 * Signal Plan (#598, #600, #604)
 *===========================================================================*/

#define MRTK_SIGPLAN_NSYS 8  /* GPS, GLO, GAL, QZS, SBS, BDS-3, NavIC, BDS-2 */
#define MRTK_SIGPLAN_NSLOT 7 /* = MAXFREQ: slots a band can be placed in */

/**
 * @brief Per-solver signal plan: the band each observation slot stands for.
 *
 * Built once per run from the options (mrtk_apply_obsdef() into
 * prcopt_t.sigplan) and copied into the nav_t of each solver and decoder, which
 * read it through their own nav (#600). The slot lookups (code2freq_idx(),
 * freq_idx2freq_num(), ...) take a plan; a NULL plan, or one never built
 * (set == 0, e.g. a zero-initialised nav_t), stands for the default layout.
 * Engines address observations by slot f and read them through
 * mrtk_sigplan_resolve(), so the storage layout of obsd_t can later change
 * without touching the engines (#608). It holds the band of each slot and the
 * QZSS L1 code priority, not the code priority of other bands.
 */
typedef struct {
    uint8_t freq_num[MRTK_SIGPLAN_NSYS][MRTK_SIGPLAN_NSLOT]; /* frequency number of slot f (0: no band) */
    uint8_t set;                                             /* 1: built; 0: default layout */
    uint8_t qzs_l1_claslib;                                  /* 1: claslib QZSS L1 code order (C>S>L>X>Z) */
} mrtk_sigplan_t;

/*============================================================================
 * Observation Data Types
 *===========================================================================*/

/**
 * @brief Observation data record.
 */
typedef struct {
    gtime_t time;                 /* receiver sampling time (GPST) */
    uint8_t sat, rcv;             /* satellite/receiver number */
    uint16_t SNR[NFREQ + NEXOBS]; /* signal strength (0.001 dBHz) */
    uint8_t LLI[NFREQ + NEXOBS];  /* loss of lock indicator */
    uint8_t code[NFREQ + NEXOBS]; /* code indicator (CODE_???) */
    double L[NFREQ + NEXOBS];     /* observation data carrier-phase (cycle) */
    double P[NFREQ + NEXOBS];     /* observation data pseudorange (m) */
    float D[NFREQ + NEXOBS];      /* observation data doppler frequency (Hz) */
    int facility;                 /* L6 facility ID (for dual-channel VRS) */
} obsd_t;

/**
 * @brief Observation data collection.
 */
typedef struct {
    int n, nmax;  /* number of obervation data/allocated */
    obsd_t* data; /* observation data records */
} obs_t;

/**
 * @brief SNR mask type.
 */
typedef struct {
    int ena[2];            /* enable flag {rover,base} */
    double mask[NFREQ][9]; /* mask (dBHz) at 5,10,...85 deg */
} snrmask_t;

/*============================================================================
 * Observation Code Functions
 *===========================================================================*/

/**
 * @brief Convert obs code type string to obs code.
 * @param[in] obs  Obs code string ("1C","1P","1Y",...)
 * @return Obs code (CODE_???)
 */
uint8_t obs2code(const char* obs);

/**
 * @brief Convert obs code to obs code string.
 * @param[in] code  Obs code (CODE_???)
 * @return Obs code string ("1C","1P",...)
 */
char* code2obs(uint8_t code);

/**
 * @brief Extract frequency number from obs code.
 * @param[in] code  Obs code (CODE_???)
 * @return Frequency number (1,2,5,...) (0: error)
 */
int code2freq_num(uint8_t code);

/**
 * @brief Convert system and obs code to its slot (frequency index) in a plan.
 * @param[in] sys   Satellite system (SYS_???)
 * @param[in] code  Obs code (CODE_???)
 * @param[in] plan  Signal plan (NULL: default layout)
 * @return Frequency index (-1: error, or band not in the plan)
 */
int code2freq_idx(int sys, uint8_t code, const mrtk_sigplan_t* plan);

/**
 * @brief Convert system and obs code to carrier frequency.
 * @param[in] sys   Satellite system (SYS_???)
 * @param[in] code  Obs code (CODE_???)
 * @param[in] fcn   Frequency channel number for GLONASS
 * @param[in] plan  Signal plan (NULL: default layout, which has every band)
 * @return Carrier frequency (Hz) (0.0: error, or band not in the plan)
 */
double code2freq(int sys, uint8_t code, int fcn, const mrtk_sigplan_t* plan);

/**
 * @brief Get code priority for multiple codes in a frequency.
 * @param[in] sys   System (SYS_???)
 * @param[in] code  Obs code (CODE_???)
 * @param[in] opt   Code options (NULL:no option)
 * @param[in] plan  Signal plan, for its QZSS L1 order (NULL: default layout)
 * @return Priority (15:highest-1:lowest, 0:error)
 */
int getcodepri(int sys, uint8_t code, const char* opt, const mrtk_sigplan_t* plan);

/**
 * @brief Put the highest-priority code of a slot's band into the slot.
 *
 * Per satellite of @p sys, swaps the extended-slot observation of the band of
 * @p slot that has a higher getcodepri() than the slot's own code into the
 * slot (an empty slot takes any code of its band with a non-zero priority).
 * Called per epoch by decoders that place one code of a band in the slot and
 * the others in extended slots (GLONASS L2 of SBF / NovAtel / Javad, #665).
 * The code in a slot can thus change between epochs: with @p prev, a slot of
 * the band whose code differs from the last one seen there gets LLI_SLIP, so
 * slot-keyed state downstream (RTCM3 encoder phase offset / lock time,
 * mrtk convert slip cache) restarts with the new signal. Requires NEXOBS >= 2
 * for the decoders to keep the second code at all.
 * @param[in,out] data  Observation data records
 * @param[in]     n     Number of records
 * @param[in]     sys   System (SYS_???)
 * @param[in]     slot  Frequency slot (0..NFREQ-1; others: no-op)
 * @param[in]     opt   Code options (NULL: no option)
 * @param[in]     plan  Signal plan (NULL: default layout)
 * @param[in,out] prev  Last code per satellite and slot (NULL: no LLI_SLIP)
 */
void mrtk_obs_selcode(obsd_t* data, int n, int sys, int slot, const char* opt, const mrtk_sigplan_t* plan,
                      uint8_t (*prev)[NFREQ + NEXOBS]);

/*============================================================================
 * Observation Utility Functions
 *===========================================================================*/

/**
 * @brief Sort observation data by time, receiver, and satellite.
 * @param[in,out] obs  Observation data to sort
 * @return Number of epochs
 */
int sortobs(obs_t* obs);

/**
 * @brief Replace signal type in observation data.
 * @param[in,out] obs  Observation data record
 * @param[in]     idx  Frequency index
 * @param[in]     f    Frequency character
 * @param[in,out] c    Signal code string
 */
void signal_replace(obsd_t* obs, int idx, char f, char* c);

/**
 * @brief Screen data by time range and interval.
 * @param[in] time  Time to check (GPST)
 * @param[in] ts    Start time (GPST) (ts.time==0: no start limit)
 * @param[in] te    End time (GPST) (te.time==0: no end limit)
 * @param[in] tint  Time interval (s) (0.0: no interval limit)
 * @return 1:on, 0:off
 */
int screent(gtime_t time, gtime_t ts, gtime_t te, double tint);

/**
 * @brief Test SNR mask.
 * @param[in] base  Rover or base-station (0:rover, 1:base station)
 * @param[in] idx   Frequency index (0:L1, 1:L2, 2:L3,...)
 * @param[in] el    Elevation angle (rad)
 * @param[in] snr   C/N0 (dBHz); 0 or less means unknown and is never masked
 * @param[in] mask  SNR mask
 * @return Status (1:masked, 0:unmasked)
 */
int testsnr(int base, int idx, double el, double snr, const snrmask_t* mask);

/**
 * @brief Test elevation mask.
 * @param[in] azel    Azimuth/elevation angle {az,el} (rad)
 * @param[in] elmask  Elevation mask vector (360 x 1) (0.1 deg)
 * @return Status (1:masked, 0:unmasked)
 */
int testelmask(const double* azel, const int16_t* elmask);

/**
 * @brief Free observation data memory.
 * @param[in,out] obs  Observation data
 */
void freeobs(obs_t* obs);

/*============================================================================
 * Signal Configuration Types
 *===========================================================================*/

/**
 * @brief Signal specification: physical band + optional preferred code.
 */
typedef struct {
    mrtk_band_t band;       /* physical frequency band */
    uint8_t preferred_code; /* preferred obs code (CODE_???, 0=auto) */
} mrtk_signal_t;

/**
 * @brief Per-constellation signal configuration.
 */
#define MRTK_MAXSIG_PER_SYS 7 /* max signals per constellation */
#define MRTK_NSYS 7           /* number of constellations */

typedef struct {
    int nsig;                               /* number of configured signals */
    mrtk_signal_t sig[MRTK_MAXSIG_PER_SYS]; /* configured signals */
} mrtk_sigcfg_t;

/*============================================================================
 * Structured Signal Priority
 *===========================================================================*/

/** @brief Maximum number of codes in a priority list. */
#define MRTK_MAX_SIG_PRIORITY 15

/**
 * @brief Signal priority entry: band + priority-ordered code list.
 *
 * codes[] lists observation codes in descending priority order.
 * Remaining slots are zero-terminated (0 = no more codes).
 */
typedef struct {
    mrtk_band_t band;                     /* physical frequency band */
    uint8_t codes[MRTK_MAX_SIG_PRIORITY]; /* CODE_* in priority order, 0=end */
} mrtk_sig_priority_t;

/**
 * @brief Convert RINEX frequency digit to physical band for a given system.
 * @param[in] sys            Satellite system (SYS_???)
 * @param[in] rinex_freq_id  RINEX frequency digit (1,2,3,4,5,6,7,8,9)
 * @return Physical band (MRTK_BAND_UNKNOWN on error)
 */
mrtk_band_t mrtk_rinex_freq_to_band(int sys, int rinex_freq_id);

/**
 * @brief Get priority-ordered code list for a (system, band) pair.
 *
 * The QZSS L1 order is the claslib one (C>S>L>X>Z) when the plan says so
 * (mrtk_sigplan_t.qzs_l1_claslib, set for CLAS processing only: upstream
 * claslib and MADOCALIB disagree on that order).
 *
 * @param[in] sys   Satellite system (SYS_???)
 * @param[in] band  Physical frequency band
 * @param[in] plan  Signal plan (NULL: default layout)
 * @return Pointer to priority-ordered code array (MRTK_MAX_SIG_PRIORITY elements),
 *         or NULL if no match
 */
const uint8_t* mrtk_get_signal_priority(int sys, mrtk_band_t band, const mrtk_sigplan_t* plan);

/**
 * @brief claslib QZSS L1 code order (C > S > L > X > Z).
 * @return Code list in priority order, 0-terminated or MRTK_MAX_SIG_PRIORITY
 *         long. Independent of any plan.
 */
const uint8_t* mrtk_claslib_qzs_l1_priority(void);

/**
 * @brief Convert physical band to base carrier frequency (Hz).
 * @param[in] band  Physical frequency band
 * @return Base carrier frequency (Hz), 0.0 on error.
 *         For GLONASS G1/G2, returns the base frequency without FDMA offset.
 */
double mrtk_band2freq_hz(mrtk_band_t band);

/**
 * @brief Convert physical band back to RINEX frequency number for a given system.
 * @param[in] sys   Satellite system (SYS_???)
 * @param[in] band  Physical frequency band
 * @return RINEX frequency number (1,2,5,...) or 0 on error
 */
int mrtk_band_to_freq_num(int sys, mrtk_band_t band);

/**
 * @brief Parse a RINEX3-style signal string (e.g., "G1C") into components.
 * @param[in]  str   Signal string (3 chars: {sys}{freq}{attr})
 * @param[out] sys   Satellite system (SYS_???)
 * @param[out] band  Physical frequency band
 * @param[out] code  Observation code (CODE_???)
 * @return 0: success, -1: error
 */
int mrtk_parse_signal_str(const char* str, int* sys, mrtk_band_t* band, uint8_t* code);

/**
 * @brief Build per-constellation signal config from a signal string array.
 * @param[in]  sigs   Array of signal strings (e.g., "G1C", "E5Q")
 * @param[in]  nsig   Number of signal strings
 * @param[out] cfg    Per-constellation signal config array [MRTK_NSYS]
 * @param[out] nf     Derived number of frequencies (max signals per constellation)
 * @return 0: success, -1: error
 */
int mrtk_sigcfg_from_signals(const char** sigs, int nsig, mrtk_sigcfg_t* cfg, int* nf);

/**
 * @brief Apply a signal config to a signal plan.
 *
 * Each constellation with signals keeps only the listed bands, in list order.
 *
 * @param[in]     cfg   Per-constellation signal config array [MRTK_NSYS]
 * @param[in,out] plan  Signal plan
 * @return 0: success, -1: error
 */
int mrtk_sigcfg_to_obsdef(const mrtk_sigcfg_t* cfg, mrtk_sigplan_t* plan);

/** @brief mrtk_sigcfg_freq_idx() sentinel: this constellation has no sigcfg
 *         entry, so the caller should fall back to its default (-R/-G/...)
 *         option logic. Distinct from -1 (drop) and from valid slot indices. */
#define MRTK_SIGCFG_NOOPINION (-2)

/**
 * @brief Resolve the observation slot for a decoded (sys, code) from sigcfg.
 *
 * #189: lets `[positioning].signals` (sigcfg) drive raw-decoder code selection,
 * so e.g. GLONASS L2C/A can be placed in the iono-free 2nd frequency without the
 * legacy `-RL2C` receiver option. obsdef is band-level (cannot distinguish L2C
 * from L2P); sigcfg carries the per-band preferred code, which this consults.
 * SYS_BD2 uses the SYS_CMP code preferences and the BDS-2 slots of the plan.
 *
 * @param[in] sys   Satellite system (SYS_???)
 * @param[in] code  Observation code (CODE_???) just decoded
 * @param[in] cfg   Per-constellation signal config array [MRTK_NSYS]
 * @param[in] nex   Number of extra observation slots available (NEXOBS)
 * @param[in] plan  Signal plan (NULL: default layout)
 * @return main slot 0..NFREQ-1 (code selected for its band); -1 to drop (code
 *         not selected, or its band not configured for this system);
 *         MRTK_SIGCFG_NOOPINION if this system has no sigcfg entry.
 */
int mrtk_sigcfg_freq_idx(int sys, uint8_t code, const mrtk_sigcfg_t* cfg, int nex, const mrtk_sigplan_t* plan);

/*============================================================================
 * Signal Plan Resolver (#598, #604)
 *===========================================================================*/

/**
 * @brief Frequency number of an engine slot in a signal plan.
 *
 * The row is chosen by satsys_bd2(), so the bds2_sats setting in force at the
 * call decides whether a BeiDou satellite reads the BDS-2 row. For those
 * satellites the band matches the stored layout of RINEX input but not always
 * that of the RTCM3 MSM and receiver decoders, which place them by the BDS-3
 * table (see mrtk_sigplan_resolve()).
 *
 * @param[in] plan  Signal plan (NULL: default layout)
 * @param[in] sat   Satellite number
 * @param[in] f     Engine slot (0..NFREQ-1)
 * @return Frequency number (1,2,5,...); 0 if the plan has no band at slot f.
 */
int mrtk_sigplan_freq_num(const mrtk_sigplan_t* plan, int sat, int f);

/**
 * @brief Resolve an engine slot to the observation entry that holds it.
 *
 * The entry is an index into obs->P[], L[], D[], SNR[], LLI[] and code[]; it is
 * opaque to the caller. While obsd_t keeps the obsdef layout the entry of slot f
 * is f, so reading through the resolver is identical to a direct obs->P[f] read.
 * The entry may be empty (P / L / D zero) like a direct read, and the plan is
 * not consulted until the storage changes (#608).
 *
 * @param[in] plan  Signal plan
 * @param[in] obs   Observation record
 * @param[in] f     Engine slot (0..NFREQ-1)
 * @return Entry index; -1 if f is out of range (0..NFREQ-1).
 */
int mrtk_sigplan_resolve(const mrtk_sigplan_t* plan, const obsd_t* obs, int f);

/**
 * @brief Frequency number of an observation entry, from its observed code.
 * @param[in] obs  Observation record
 * @param[in] e    Entry index (mrtk_sigplan_resolve()); negative: none
 * @return Frequency number (1,2,5,...); 0 if e < 0 or the entry has no code.
 */
int mrtk_obs_entry_freq_num(const obsd_t* obs, int e);

#ifdef __cplusplus
}
#endif

#endif /* MRTK_OBS_H */
