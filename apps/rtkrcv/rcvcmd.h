/*------------------------------------------------------------------------------
 * rcvcmd.h : rtk receiver command layer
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
 *-----------------------------------------------------------------------------*/
/**
 * @file rcvcmd.h
 * @brief Internal RTK receiver command layer shared by adapters.
 *
 * Single instance while core sysopts is process-global.
 * Lock invariants:
 * - config_lock -> publish_lock is allowed; never wait on config_lock under publish_lock.
 * - Never trace, take server/stream locks, or invoke adapter callbacks under publish_lock.
 * - A transition (STARTING/STOPPING) makes competing transitions and non-console
 *   option changes busy. It excludes server/stream readers only while it starts or
 *   stops the server and collects the final events, never around a callback.
 *   Event readers work in any state.
 * - Pointer members inside copied rtk_t are not live; stream snapshots copy display fields only.
 */
#ifndef RCVCMD_H
#define RCVCMD_H

#include "mrtklib/mrtk_options.h"
#include "mrtklib/mrtk_rtksvr.h"
#include "rcvevent.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct rcvcmd rcvcmd_t;

typedef struct {
    opt_t* opt;
    int system;
    int index;
} rcvcmd_option_t;

typedef enum {
    RCVCMD_NOTICE_CORRECTION_ERROR,
    RCVCMD_NOTICE_NO_COMMAND_FILE,
    RCVCMD_NOTICE_NO_ANTENNA,
    RCVCMD_NOTICE_ANTENNA_FILE_ERROR,
    RCVCMD_NOTICE_GEOID_FILE_ERROR,
    RCVCMD_NOTICE_START_COMMAND_ERROR,
    RCVCMD_NOTICE_STOP_COMMAND_ERROR,
    RCVCMD_NOTICE_SERVER_START_ERROR,
    RCVCMD_NOTICE_SERVER_STOPPED
} rcvcmd_notice_code_t;

/* Fields are borrowed for the synchronous callback only. text contains the
 * antenna name, command, or core error detail, never a formatted console line.
 * Trace messages use separate, credential-free diagnostics. */
typedef struct {
    rcvcmd_notice_code_t code;
    const char* path;
    const char* text;
    int status;
} rcvcmd_notice_t;

typedef struct {
    void* arg;
    void (*notice)(void* arg, const rcvcmd_notice_t* notice);
    int (*confirm_overwrite)(void* arg, const char* path); /* 1: overwrite / no file, 0: abort */
} rcvcmd_io_t;

typedef enum { RCVCMD_STOPPED, RCVCMD_STARTING, RCVCMD_RUNNING, RCVCMD_STOPPING } rcvcmd_state_t;

typedef enum { RCVCMD_STOP_NONE, RCVCMD_STOP_REQUEST, RCVCMD_STOP_ERROR } rcvcmd_stop_reason_t;

typedef enum {
    RCVCMD_START_ERROR_NONE,
    RCVCMD_START_ERROR_CORRECTION,
    RCVCMD_START_ERROR_OVERWRITE,
    RCVCMD_START_ERROR_SERVER
} rcvcmd_start_error_t;

typedef struct {
    rcvcmd_state_t state;
    rcvcmd_stop_reason_t stop_reason;
    rcvcmd_start_error_t last_error;
} rcvcmd_lifecycle_t;

typedef enum {
    RCVCMD_SUCCESS,
    RCVCMD_ALREADY_RUNNING,
    RCVCMD_BUSY,
    RCVCMD_SHUTTING_DOWN,
    RCVCMD_START_FAILED
} rcvcmd_result_kind_t;

typedef struct {
    rcvcmd_result_kind_t kind;
    rcvcmd_state_t state; /* current state, including the transition for busy */
    uint64_t seq;         /* claim event, or current boundary for an unchanged request */
} rcvcmd_result_t;

/** @brief Return the last published sequence under publish_lock. */
uint64_t rcvcmd_last_seq(rcvcmd_t* cmd);

/** @brief Start the server (both callbacks in @p io must be supplied). */
rcvcmd_result_t rcvcmd_start(rcvcmd_t* cmd, const rcvcmd_io_t* io);
/** @brief Stop the server; a stopped server succeeds without effect. */
rcvcmd_result_t rcvcmd_stop(rcvcmd_t* cmd, const rcvcmd_io_t* io);
/** @brief Restart under one claim; when stopped, behaves like start. */
rcvcmd_result_t rcvcmd_restart(rcvcmd_t* cmd, const rcvcmd_io_t* io);

/** @brief Record an idempotent shutdown request without waiting. */
void rcvcmd_request_shutdown(rcvcmd_t* cmd);
/** @brief Return 1 if shutdown has been requested, 0 otherwise. */
int rcvcmd_shutdown_requested(rcvcmd_t* cmd);
/** @brief Wait for any active transition, then stop a running server. */
void rcvcmd_shutdown(rcvcmd_t* cmd, const rcvcmd_io_t* io);

/** @brief Allocate the sole instance and start the collector (NULL on failure or duplicate). */
rcvcmd_t* rcvcmd_create(void);
/** @brief Close and free the instance once all callers have finished. */
void rcvcmd_destroy(rcvcmd_t* cmd);
/** @brief Load startup options, nav, status and monitor.
 * @p file is a 1024-byte buffer filled with the default path if empty;
 * @p password (-w) is applied before console-passwd from the file. */
void rcvcmd_initialize(rcvcmd_t* cmd, char* file, const char* password, const char* staname, int moniport, int outstat,
                       gtime_t rst);
/** @brief Join the collector and close monitor/status before runtime/trace teardown. */
void rcvcmd_close(rcvcmd_t* cmd);
/** @brief Save navigation on normal shutdown, before trace/context teardown. */
void rcvcmd_save_navigation(rcvcmd_t* cmd);

/** @brief Copy console password (up to @p size bytes including NUL) under config_lock. */
void rcvcmd_password(rcvcmd_t* cmd, char* password, size_t size);
/** @brief Read console time format. */
int rcvcmd_time_type(rcvcmd_t* cmd);
/** @brief Read console solution format. */
int rcvcmd_solution_type(rcvcmd_t* cmd);
/** @brief Read console solution flags. */
int rcvcmd_solution_flags(rcvcmd_t* cmd);
/** @brief Read requested monitor port. */
int rcvcmd_monitor_port(rcvcmd_t* cmd);

/** @brief Lock configuration while reading option tables; release before I/O or callbacks. */
void rcvcmd_lock_options(rcvcmd_t* cmd);
/** @brief Release configuration lock. */
void rcvcmd_unlock_options(rcvcmd_t* cmd);
/** @brief Return option table (@p system 0: receiver, 1: core sysopts). */
const opt_t* rcvcmd_options(rcvcmd_t* cmd, int system);
/** @brief Return whether option @p index is marked modified (hold options lock). */
int rcvcmd_option_modified(rcvcmd_t* cmd, int system, int index);
/** @brief Look up receiver option then system option; return 1 if found. */
int rcvcmd_find_option(rcvcmd_t* cmd, const char* name, rcvcmd_option_t* option);
typedef enum { RCVCMD_CONFIG_SUCCESS, RCVCMD_CONFIG_ERROR, RCVCMD_CONFIG_REFUSED } rcvcmd_config_result_t;

/** @brief Return 1 if @p option is non-console and needs restart. */
int rcvcmd_option_requires_restart(const rcvcmd_option_t* option);
/** @brief Check whether @p option can currently be changed (non-console: not during a transition). */
int rcvcmd_can_set_option(rcvcmd_t* cmd, const rcvcmd_option_t* option);
/** @brief Apply and mark an option value under config_lock; the next start uses it. */
rcvcmd_config_result_t rcvcmd_set_option(rcvcmd_t* cmd, const rcvcmd_option_t* option, const char* value);
/** @brief Load options unless a transition is in progress; the next start uses them.
 * Preserves partial changes on failure. */
rcvcmd_config_result_t rcvcmd_load(rcvcmd_t* cmd, const char* file);
/** @brief Write receiver and system options to @p file; return 1 on success. */
int rcvcmd_save(rcvcmd_t* cmd, const char* file);

typedef struct {
    rtk_t rtk;
    uint32_t nmsg2[3][100], nmsg3[3][400];
    unsigned long long thread; /* server thread ID as an integer, for display only */
    int cycle, state, rtkstat, nsat0, nsat1, prcout, nave;
    int cputime, nb[3], nmsg[3][10];
    double runtime;
    double x3[3], P_diag[3], xa3[3], Pa_diag[3];
    int has_x, has_P, has_xa, has_Pa;
} rcvcmd_status_t;

typedef struct {
    rtk_t rtk;
} rcvcmd_satellite_t;

typedef struct {
    obsd_t obs[MAXOBS * 2];
    int n;
} rcvcmd_observ_t;

typedef struct {
    eph_t eph[MAXSAT * 2];
    geph_t geph[MAXPRNGLO];
    double ion[8], utc[8];
    gtime_t time;
} rcvcmd_navidata_t;

typedef struct {
    ssr_t ssr[MAXSAT];
    gtime_t time;
} rcvcmd_ssr_t;

typedef struct {
    /* Only type, state, inb/inr, outb/outr, path and msg are copied. Other
     * stream_t members are not snapshot data and must not be used. Keeping
     * this storage type avoids coupling the lock fix to adapter changes. */
    stream_t stream[9];
    int format[9];
} rcvcmd_stream_t;

typedef struct {
    char errbuf[MAXERRMSG + 1];
    int n;
} rcvcmd_error_t;

typedef struct {
    rcvevent_t events[MAXSOLBUF];
    int nsol;
} rcvcmd_solution_t;

/** @brief Copy newest solutions of the latest run after @p cursor (oldest first, any state).
 * Skips solutions before the latest start event and advances @p cursor to the last seq. */
int rcvcmd_read_solutions(rcvcmd_t* cmd, uint64_t* cursor, rcvcmd_solution_t* data);
/** @brief Copy up to @p limit newest lifecycle status events after @p cursor (oldest first, any state).
 * Advances @p cursor to the last seq. */
int rcvcmd_read_status_events(rcvcmd_t* cmd, uint64_t* cursor, rcvevent_t* events, int limit);
/** @brief Copy solver messages separated by '\n' in any state, advancing @p cursor.
 * Skips dropped events and stops before overflowing @p data->errbuf. */
int rcvcmd_read_errors(rcvcmd_t* cmd, uint64_t* cursor, rcvcmd_error_t* data);

/* Display readers below fill caller-owned storage and return 1 when accepted,
 * or 0 without writing to data while a transition starts or stops the server. */

/** @brief Copy status fields and deep-copied vector values. */
int rcvcmd_read_status(rcvcmd_t* cmd, rcvcmd_status_t* data);
/** @brief Copy satellite display RTK values. */
int rcvcmd_read_satellite(rcvcmd_t* cmd, rcvcmd_satellite_t* data);
/** @brief Copy rover then base observations matching @p sys. */
int rcvcmd_read_observ(rcvcmd_t* cmd, int sys, rcvcmd_observ_t* data);
/** @brief Copy navigation time, ephemerides, ionosphere and UTC parameters. */
int rcvcmd_read_navidata(rcvcmd_t* cmd, rcvcmd_navidata_t* data);
/** @brief Copy solution time and channel-zero SSR values. */
int rcvcmd_read_ssr(rcvcmd_t* cmd, rcvcmd_ssr_t* data);
/** @brief Copy stream formats under server lock and display fields under each stream lock. */
int rcvcmd_read_stream(rcvcmd_t* cmd, rcvcmd_stream_t* data);

#ifdef __cplusplus
}
#endif

#endif /* RCVCMD_H */
