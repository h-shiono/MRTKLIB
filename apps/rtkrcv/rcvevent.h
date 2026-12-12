/*------------------------------------------------------------------------------
 * rcvevent.h : event buffer of the rtk receiver command layer
 *
 * Copyright (C) 2026 H.SHIONO (MRTKLIB Project)
 *
 * SPDX-License-Identifier: BSD-2-Clause
 *----------------------------------------------------------------------------*/
/**
 * @file rcvevent.h
 * @brief Fixed-capacity ring of monotonic sequence-numbered events (seq starts at 1).
 *
 * Allocates only in rcvevent_init(). Caller holds publish_lock except for init/free.
 */
#ifndef RCVEVENT_H
#define RCVEVENT_H

#include <stddef.h>
#include <stdint.h>

#include "mrtklib/mrtk_sol.h"

#ifdef __cplusplus
extern "C" {
#endif

/* RTK and VRS errmsg() format each solver message in a 256-byte buffer. */
#define RCVEVENT_TEXT 256

typedef enum { RCVEVENT_STATUS, RCVEVENT_SOLUTION, RCVEVENT_LOG } rcvevent_kind_t;

typedef struct {
    int state;       /* rcvcmd_state_t */
    int stop_reason; /* rcvcmd_stop_reason_t */
    int last_error;  /* rcvcmd_start_error_t */
} rcvevent_status_t;

typedef struct {
    sol_t sol;          /* the solution as the server produced it */
    double rb[3];       /* rtk.rb (ecef) when collected, as the telnet display uses it */
    int geoid_model;    /* geoid model used for the separation */
    int height_type;    /* 0 ellipsoidal, 1 geodetic */
    int has_separation; /* separation is valid */
    double separation;  /* geoid height above the ellipsoid (m) */
} rcvevent_solution_t;

typedef struct {
    char text[RCVEVENT_TEXT];
} rcvevent_log_t;

typedef struct {
    uint64_t seq; /* > 0 once published */
    int kind;     /* rcvevent_kind_t */
    union {
        rcvevent_status_t status;
        rcvevent_solution_t solution;
        rcvevent_log_t log;
    } data;
} rcvevent_t;

typedef struct {
    rcvevent_t* buf;
    size_t cap;
    uint64_t last; /* last published seq, 0 when none */
} rcvevent_ring_t;

/** @brief Return 1 if numeric fields used by the solution display are finite. */
int rcvevent_solution_finite(const rcvevent_solution_t* s);

/** @brief Allocate an empty ring of @p cap (> 0) entries; return 1 on success. */
int rcvevent_init(rcvevent_ring_t* ring, size_t cap);
/** @brief Free ring storage. */
void rcvevent_free(rcvevent_ring_t* ring);

/** @brief Append @p ev with the next seq (@p ev->seq ignored), dropping oldest when full. */
uint64_t rcvevent_publish(rcvevent_ring_t* ring, const rcvevent_t* ev);
/** @brief Return the oldest seq still held, or 0 if empty. */
uint64_t rcvevent_oldest(const rcvevent_ring_t* ring);
/** @brief Return the entry for @p seq, or NULL if not held (valid until next publish). */
const rcvevent_t* rcvevent_get(const rcvevent_ring_t* ring, uint64_t seq);
/** @brief Copy up to @p limit newest events of @p kind with seq > @p after (oldest first).
 * Skips overwritten entries without notice and sets *@p next to ring->last. */
int rcvevent_read_newest(const rcvevent_ring_t* ring, uint64_t after, int kind, rcvevent_t* out, int limit,
                         uint64_t* next);

#ifdef __cplusplus
}
#endif

#endif /* RCVEVENT_H */
