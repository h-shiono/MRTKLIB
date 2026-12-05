/*------------------------------------------------------------------------------
 * mrtk_obs_entry.h : read an observation entry (internal, not installed)
 *
 * Copyright (C) 2026 H.SHIONO (MRTKLIB Project)
 *
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Engines address observations by slot f. Resolve the slot once per satellite,
 *
 *     int e = mrtk_sigplan_resolve(plan, obs, f);
 *
 * and read every quantity of that signal through the entry e. The entry indexes
 * obsd_t only: ssat_t arrays, the SNR mask and the plan stay indexed by slot.
 * An unresolved slot (e < 0) reads as empty.
 *----------------------------------------------------------------------------*/
#ifndef MRTK_OBS_ENTRY_H
#define MRTK_OBS_ENTRY_H

#include <stdint.h>

#include "mrtklib/mrtk_obs.h"

/** @brief Pseudorange of entry e (m); 0.0: none. */
static inline double obsP(const obsd_t* obs, int e) { return e < 0 ? 0.0 : obs->P[e]; }

/** @brief Carrier phase of entry e (cycle); 0.0: none. */
static inline double obsL(const obsd_t* obs, int e) { return e < 0 ? 0.0 : obs->L[e]; }

/** @brief Doppler of entry e (Hz); 0.0: none. */
static inline float obsD(const obsd_t* obs, int e) { return e < 0 ? 0.0f : obs->D[e]; }

/** @brief Signal strength of entry e (SNR_UNIT dBHz); 0: none. */
static inline uint16_t obsSNR(const obsd_t* obs, int e) { return e < 0 ? 0 : obs->SNR[e]; }

/** @brief Loss-of-lock indicator of entry e. */
static inline uint8_t obsLLI(const obsd_t* obs, int e) { return e < 0 ? 0 : obs->LLI[e]; }

/** @brief Observation code of entry e; CODE_NONE: none. */
static inline uint8_t obscode(const obsd_t* obs, int e) { return e < 0 ? CODE_NONE : obs->code[e]; }

#endif /* MRTK_OBS_ENTRY_H */
