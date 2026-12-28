/*------------------------------------------------------------------------------
 * mrtk_trace.c : debug trace and logging functions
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
#include "mrtklib/mrtk_trace.h"

#include "mrtklib/mrtk_nav.h"
#include "mrtklib/mrtk_obs.h"
#include "mrtklib/mrtk_sys.h"
#include "mrtklib/mrtk_time.h"

/**
 * @brief Resolve context: use explicit ctx if non-NULL, else fall back to global.
 */
#define CTX(c) ((c) ? (c) : g_mrtk_ctx)

#ifdef TRACE

#include <pthread.h>
#include <stdarg.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Guards the trace file handle and every write to it. The sink callback runs outside it. */
static pthread_mutex_t trace_file_lock = PTHREAD_MUTEX_INITIALIZER;

struct mrtk_trace_sink {
    mrtk_trace_sink_cb_t fn;
    void* arg;
    atomic_int level;
};

/* Returns the trace file with trace_file_lock held, or NULL with the lock released. */
static FILE* trace_file_lock_if_open(mrtk_ctx_t* c) {
    FILE* fp;
    pthread_mutex_lock(&trace_file_lock);
    fp = c->trace_fp;
    if (!fp) {
        pthread_mutex_unlock(&trace_file_lock);
    }
    return fp;
}

extern int tracesink(mrtk_ctx_t* ctx, mrtk_trace_sink_cb_t fn, void* arg) {
    mrtk_ctx_t* c = CTX(ctx);
    mrtk_trace_sink_t* sink;

    if (!c || !fn || c->trace_sink) {
        return 0;
    }
    if (!(sink = (mrtk_trace_sink_t*)malloc(sizeof(mrtk_trace_sink_t)))) {
        return 0;
    }
    sink->fn = fn;
    sink->arg = arg;
    atomic_init(&sink->level, 0);
    c->trace_sink = sink;
    return 1;
}
extern int tracesinklevel(mrtk_ctx_t* ctx, int level) {
    mrtk_ctx_t* c = CTX(ctx);

    if (!c || !c->trace_sink || level < 0 || level > MRTK_TRACE_VERBOSE) {
        return 0;
    }
    atomic_store_explicit(&c->trace_sink->level, level, memory_order_relaxed);
    return 1;
}

/* Formats once for both destinations when the text fits the sink buffer.
   Longer text is formatted again so that the file gets it in full; the sink
   gets at most MRTK_TRACE_SINK_MSGLEN - 1 bytes. */
static void vtrace(mrtk_ctx_t* c, int level, int timed, const char* format, va_list ap) {
    char msg[MRTK_TRACE_SINK_MSGLEN];
    va_list ap_copy;
    FILE* fp = NULL;
    int n, sink;

    sink = c->trace_sink && level <= atomic_load_explicit(&c->trace_sink->level, memory_order_relaxed);
    if (level <= c->trace_level) {
        fp = trace_file_lock_if_open(c);
    }
    if (!fp && !sink) {
        return;
    }
    va_copy(ap_copy, ap);
    n = vsnprintf(msg, sizeof(msg), format, ap);
    if (fp) {
        if (timed) {
            fprintf(fp, "%d %9.3f: ", level, (tickget() - c->tick_trace) / 1000.0);
        }
        if (n >= 0 && n < (int)sizeof(msg)) {
            fwrite(msg, 1, (size_t)n, fp);
        } else {
            vfprintf(fp, format, ap_copy);
        }
        fflush(fp);
        pthread_mutex_unlock(&trace_file_lock);
    }
    va_end(ap_copy);
    if (sink) {
        if (n < 0) {
            msg[0] = '\0';
        }
        c->trace_sink->fn(c->trace_sink->arg, level, msg);
    }
}

extern void traceopen(mrtk_ctx_t* ctx, const char* file) {
    mrtk_ctx_t* c = CTX(ctx);
    FILE* fp = NULL;
    FILE* old;
    if (!c) {
        return;
    }

    /* Detach the old handle before the new file is truncated, so no writer can write
       through it into the reopened file. */
    pthread_mutex_lock(&trace_file_lock);
    old = c->trace_fp;
    c->trace_fp = NULL;
    pthread_mutex_unlock(&trace_file_lock);
    if (old && old != stdout && old != stderr) {
        fclose(old);
    }

    if (file && *file) {
        /* expand time/station keywords (%Y %m %d %h %M ...) like stream paths do (#83);
           reppath() does an unbounded strcpy into rpath, so skip expansion for an
           over-long path rather than overflow the buffer */
        char rpath[MAXSTRPATH];
        if (strlen(file) < sizeof(rpath)) {
            reppath(file, rpath, utc2gpst(timeget()), "", "");
            fp = fopen(rpath, "w");
        } else {
            fp = fopen(file, "w");
        }
    }

    pthread_mutex_lock(&trace_file_lock);
    c->trace_fp = fp;
    c->tick_trace = tickget();
    pthread_mutex_unlock(&trace_file_lock);
}
extern void traceclose(mrtk_ctx_t* ctx) {
    mrtk_ctx_t* c = CTX(ctx);
    FILE* fp;
    if (!c) {
        return;
    }

    pthread_mutex_lock(&trace_file_lock);
    fp = c->trace_fp;
    c->trace_fp = NULL;
    pthread_mutex_unlock(&trace_file_lock);
    if (fp && fp != stdout && fp != stderr) {
        fclose(fp);
    }
}
extern void tracelevel(mrtk_ctx_t* ctx, int level) {
    mrtk_ctx_t* c = CTX(ctx);
    if (!c) {
        return;
    }
    c->trace_level = level;
}
extern void trace(mrtk_ctx_t* ctx, int level, const char* format, ...) {
    mrtk_ctx_t* c = CTX(ctx);
    va_list ap;

    if (!c || level < 1) {
        return;
    }
    va_start(ap, format);
    vtrace(c, level, 0, format, ap);
    va_end(ap);
}
extern void tracet(mrtk_ctx_t* ctx, int level, const char* format, ...) {
    mrtk_ctx_t* c = CTX(ctx);
    va_list ap;

    if (!c || level < 1) {
        return;
    }
    va_start(ap, format);
    vtrace(c, level, 1, format, ap);
    va_end(ap);
}
extern void tracemat(mrtk_ctx_t* ctx, int level, const double* A, int n, int m, int p, int q) {
    mrtk_ctx_t* c = CTX(ctx);
    FILE* fp;
    int i, j;

    if (!c || level < 1 || level > c->trace_level || !(fp = trace_file_lock_if_open(c))) {
        return;
    }

    for (i = 0; i < n; i++) {
        for (j = 0; j < m; j++) {
            fprintf(fp, " %*.*f", p, q, A[i + j * n]);
        }
        fprintf(fp, "\n");
    }
    fflush(fp);
    pthread_mutex_unlock(&trace_file_lock);
}
extern void traceobs(mrtk_ctx_t* ctx, int level, const obsd_t* obs, int n) {
    mrtk_ctx_t* c = CTX(ctx);
    FILE* fp;
    char str[64], id[16];
    int i;

    if (!c || level < 1 || level > c->trace_level || !(fp = trace_file_lock_if_open(c))) {
        return;
    }

    for (i = 0; i < n; i++) {
        time2str(obs[i].time, str, 3);
        satno2id(obs[i].sat, id);
        fprintf(fp,
                " (%2d) %s %-3s rcv%d %13.3f %13.3f %13.3f %13.3f"
                " %d %d %d %d %3.1f %3.1f\n",
                i + 1, str, id, obs[i].rcv, obs[i].L[0], obs[i].L[1], obs[i].P[0], obs[i].P[1], obs[i].LLI[0],
                obs[i].LLI[1], obs[i].code[0], obs[i].code[1], obs[i].SNR[0] * SNR_UNIT, obs[i].SNR[1] * SNR_UNIT);
    }
    fflush(fp);
    pthread_mutex_unlock(&trace_file_lock);
}
extern void tracenav(mrtk_ctx_t* ctx, int level, const nav_t* nav) {
    mrtk_ctx_t* c = CTX(ctx);
    FILE* fp;
    char s1[64], s2[64], id[16];
    int i;

    if (!c || level < 1 || level > c->trace_level || !(fp = trace_file_lock_if_open(c))) {
        return;
    }

    for (i = 0; i < nav->n; i++) {
        time2str(nav->eph[i].toe, s1, 0);
        time2str(nav->eph[i].ttr, s2, 0);
        satno2id(nav->eph[i].sat, id);
        fprintf(fp, "(%3d) %-3s : %s %s %3d %3d %02x\n", i + 1, id, s1, s2, nav->eph[i].iode, nav->eph[i].iodc,
                nav->eph[i].svh);
    }
    fprintf(fp, "(ion) %9.4e %9.4e %9.4e %9.4e\n", nav->ion_gps[0], nav->ion_gps[1], nav->ion_gps[2], nav->ion_gps[3]);
    fprintf(fp, "(ion) %9.4e %9.4e %9.4e %9.4e\n", nav->ion_gps[4], nav->ion_gps[5], nav->ion_gps[6], nav->ion_gps[7]);
    fprintf(fp, "(ion) %9.4e %9.4e %9.4e %9.4e\n", nav->ion_gal[0], nav->ion_gal[1], nav->ion_gal[2], nav->ion_gal[3]);
    fflush(fp);
    pthread_mutex_unlock(&trace_file_lock);
}
extern void tracegnav(mrtk_ctx_t* ctx, int level, const nav_t* nav) {
    mrtk_ctx_t* c = CTX(ctx);
    FILE* fp;
    char s1[64], s2[64], id[16];
    int i;

    if (!c || level < 1 || level > c->trace_level || !(fp = trace_file_lock_if_open(c))) {
        return;
    }

    for (i = 0; i < nav->ng; i++) {
        time2str(nav->geph[i].toe, s1, 0);
        time2str(nav->geph[i].tof, s2, 0);
        satno2id(nav->geph[i].sat, id);
        fprintf(fp, "(%3d) %-3s : %s %s %2d %2d %8.3f\n", i + 1, id, s1, s2, nav->geph[i].frq, nav->geph[i].svh,
                nav->geph[i].taun * 1E6);
    }
    fflush(fp);
    pthread_mutex_unlock(&trace_file_lock);
}
extern void tracehnav(mrtk_ctx_t* ctx, int level, const nav_t* nav) {
    mrtk_ctx_t* c = CTX(ctx);
    FILE* fp;
    char s1[64], s2[64], id[16];
    int i;

    if (!c || level < 1 || level > c->trace_level || !(fp = trace_file_lock_if_open(c))) {
        return;
    }

    for (i = 0; i < nav->ns; i++) {
        time2str(nav->seph[i].t0, s1, 0);
        time2str(nav->seph[i].tof, s2, 0);
        satno2id(nav->seph[i].sat, id);
        fprintf(fp, "(%3d) %-3s : %s %s %2d %2d\n", i + 1, id, s1, s2, nav->seph[i].svh, nav->seph[i].sva);
    }
    fflush(fp);
    pthread_mutex_unlock(&trace_file_lock);
}
extern void tracepeph(mrtk_ctx_t* ctx, int level, const nav_t* nav) {
    mrtk_ctx_t* c = CTX(ctx);
    FILE* fp;
    char s[64], id[16];
    int i, j;

    if (!c || level < 1 || level > c->trace_level || !(fp = trace_file_lock_if_open(c))) {
        return;
    }

    for (i = 0; i < nav->ne; i++) {
        time2str(nav->peph[i].time, s, 0);
        for (j = 0; j < MAXSAT; j++) {
            satno2id(j + 1, id);
            fprintf(fp,
                    "%-3s %d %-3s %13.3f %13.3f %13.3f %13.3f"
                    " %6.3f %6.3f %6.3f %6.3f\n",
                    s, nav->peph[i].index, id, nav->peph[i].pos[j][0], nav->peph[i].pos[j][1], nav->peph[i].pos[j][2],
                    nav->peph[i].pos[j][3] * 1E9, nav->peph[i].std[j][0], nav->peph[i].std[j][1],
                    nav->peph[i].std[j][2], nav->peph[i].std[j][3] * 1E9);
        }
    }
    fflush(fp);
    pthread_mutex_unlock(&trace_file_lock);
}
extern void tracepclk(mrtk_ctx_t* ctx, int level, const nav_t* nav) {
    mrtk_ctx_t* c = CTX(ctx);
    FILE* fp;
    char s[64], id[16];
    int i, j;

    if (!c || level < 1 || level > c->trace_level || !(fp = trace_file_lock_if_open(c))) {
        return;
    }

    for (i = 0; i < nav->nc; i++) {
        time2str(nav->pclk[i].time, s, 0);
        for (j = 0; j < MAXSAT; j++) {
            satno2id(j + 1, id);
            fprintf(fp, "%-3s %d %-3s %13.3f %6.3f\n", s, nav->pclk[i].index, id, nav->pclk[i].clk[j][0] * 1E9,
                    nav->pclk[i].std[j][0] * 1E9);
        }
    }
    fflush(fp);
    pthread_mutex_unlock(&trace_file_lock);
}
extern void traceb(mrtk_ctx_t* ctx, int level, const uint8_t* p, int n) {
    mrtk_ctx_t* c = CTX(ctx);
    FILE* fp;
    int i;

    if (!c || level < 1 || level > c->trace_level || !(fp = trace_file_lock_if_open(c))) {
        return;
    }

    for (i = 0; i < n; i++) {
        fprintf(fp, "%02X%s", *p++, i % 8 == 7 ? " " : "");
    }
    fprintf(fp, "\n");
    fflush(fp);
    pthread_mutex_unlock(&trace_file_lock);
}
#else
extern int tracesink(mrtk_ctx_t* ctx, mrtk_trace_sink_cb_t fn, void* arg) {
    (void)ctx;
    (void)fn;
    (void)arg;
    return 0;
}
extern int tracesinklevel(mrtk_ctx_t* ctx, int level) {
    (void)ctx;
    (void)level;
    return 0;
}
extern void traceopen(mrtk_ctx_t* ctx, const char* file) {
    (void)ctx;
    (void)file;
}
extern void traceclose(mrtk_ctx_t* ctx) { (void)ctx; }
extern void tracelevel(mrtk_ctx_t* ctx, int level) {
    (void)ctx;
    (void)level;
}
extern void trace(mrtk_ctx_t* ctx, int level, const char* format, ...) {
    (void)ctx;
    (void)level;
    (void)format;
}
extern void tracet(mrtk_ctx_t* ctx, int level, const char* format, ...) {
    (void)ctx;
    (void)level;
    (void)format;
}
extern void tracemat(mrtk_ctx_t* ctx, int level, const double* A, int n, int m, int p, int q) {
    (void)ctx;
    (void)level;
    (void)A;
    (void)n;
    (void)m;
    (void)p;
    (void)q;
}
extern void traceobs(mrtk_ctx_t* ctx, int level, const obsd_t* obs, int n) {
    (void)ctx;
    (void)level;
    (void)obs;
    (void)n;
}
extern void tracenav(mrtk_ctx_t* ctx, int level, const nav_t* nav) {
    (void)ctx;
    (void)level;
    (void)nav;
}
extern void tracegnav(mrtk_ctx_t* ctx, int level, const nav_t* nav) {
    (void)ctx;
    (void)level;
    (void)nav;
}
extern void tracehnav(mrtk_ctx_t* ctx, int level, const nav_t* nav) {
    (void)ctx;
    (void)level;
    (void)nav;
}
extern void tracepeph(mrtk_ctx_t* ctx, int level, const nav_t* nav) {
    (void)ctx;
    (void)level;
    (void)nav;
}
extern void tracepclk(mrtk_ctx_t* ctx, int level, const nav_t* nav) {
    (void)ctx;
    (void)level;
    (void)nav;
}
extern void traceb(mrtk_ctx_t* ctx, int level, const uint8_t* p, int n) {
    (void)ctx;
    (void)level;
    (void)p;
    (void)n;
}

#endif /* TRACE */
