/*------------------------------------------------------------------------------
 * mrtk_has_bnc.c : Galileo HAS corrections as BNC broadcast-correction text
 *
 * Copyright (C) 2026 H.SHIONO (MRTKLIB Project)
 *
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Reference:
 *   [1] Galileo High Accuracy Service Signal-in-Space Interface Control
 *       Document (HAS SIS ICD), Issue 1.0, May 2022, European Union.
 *   [2] BKG Ntrip Client (BNC) help, section "Broadcast Corrections"; layout
 *       as written by BNC before 2026-08 (11-field epoch record, no ORBIT
 *       source-format record, two indicators in the PHASE_BIAS block).
 *   [3] Galileo HAS Reference User Algorithm, Software User Manual, Issue 1.0,
 *       section 3.1.1 (mountpoint and validity interval of SIS corrections).
 *----------------------------------------------------------------------------*/
#include <stdio.h>
#include <string.h>

#include "mrtklib/mrtk_const.h"
#include "mrtklib/mrtk_has.h"
#include "mrtklib/mrtk_obs.h"
#include "mrtklib/mrtk_time.h"

/* forward declarations (resolved at link time) ------------------------------*/
extern void satno2id(int sat, char* id);

#define HAS_BNC_NKEY 64 /* recent messages remembered to skip repeats */

/* types of text block (a full-set and a subset clock are both CLOCK) */
#define BNC_ORB 0
#define BNC_CLK 1
#define BNC_CB 2
#define BNC_PB 3
#define BNC_NTYPE 4

/* value in units of 0.1 mm as metres with 4 decimals (exact, no "-0.0000") ----*/
static void fmt_01mm(char* buf, long v) {
    long a = v < 0 ? -v : v;

    sprintf(buf, "%s%ld.%04ld", v < 0 ? "-" : "", a / 10000, a % 10000);
}

/* carrier wavelength of a HAS phase-bias signal (m) -------------------------*/
static double bnc_code2lam(int sat, uint8_t code) {
    double freq = sat2freq(sat, code, NULL);

    return freq > 0.0 ? CLIGHT / freq : 0.0;
}

/* epoch record ([2]) --------------------------------------------------------*/
static void write_epoch(FILE* fp, const char* type, gtime_t t0, int vi, int n, const char* mountpoint) {
    double ep[6];

    time2epoch(t0, ep);
    fprintf(fp, "> %s %04.0f %02.0f %02.0f %02.0f %02.0f %04.1f %d %d %s\n", type, ep[0], ep[1], ep[2], ep[3], ep[4],
            ep[5], vi, n, mountpoint);
}

/* ORBIT block ---------------------------------------------------------------*/
static int write_orbit(const has_msg_t* msg, FILE* fp, const char* mountpoint) {
    const has_msgsat_t* rs;
    char id[8], r[16], a[16], c[16];
    int j, n = 0;

    for (j = 0; j < msg->nsat; j++) {
        rs = &msg->sat[j];
        n += rs->sat && rs->orb == HAS_ST_OK;
    }
    if (n == 0) {
        return 0;
    }
    write_epoch(fp, "ORBIT", msg->t0, msg->vi[HAS_BLK_ORB], n, mountpoint);
    for (j = 0; j < msg->nsat; j++) {
        rs = &msg->sat[j];
        if (!rs->sat || rs->orb != HAS_ST_OK) {
            continue;
        }
        /* ssr_t sense: subtracted from the broadcast position ([1] 7.1 adds) */
        fmt_01mm(r, -25L * rs->dr);
        fmt_01mm(a, -80L * rs->dit);
        fmt_01mm(c, -80L * rs->dct);
        satno2id(rs->sat, id);
        fprintf(fp, "%s %11d %10s %10s %10s    %10s %10s %10s\n", id, rs->iodref, r, a, c, "0.0000", "0.0000",
                "0.0000");
    }
    return 1;
}

/* CLOCK block of the clocks of one MT1 block (full set or subset) -----------
 * Each block has its own validity interval. A clock in both blocks of one
 * message is recorded once, from the subset, which the decoder applies last. */
static int write_clock(const has_msg_t* msg, int blk, FILE* fp, const char* mountpoint, has_bnc_stat_t* stat) {
    const has_msgsat_t* rs;
    char id[8], c0[16];
    int j, n = 0;

    for (j = 0; j < msg->nsat; j++) {
        rs = &msg->sat[j];
        if (!rs->sat || rs->clk == HAS_ST_NONE || rs->clkblk != blk) {
            continue;
        }
        if (rs->clk == HAS_ST_OK && rs->iodref < 0 && stat) {
            stat->nclkiod++;
        }
        if (rs->clk == HAS_ST_NU && stat) {
            stat->nclknu++;
        }
        n += rs->clk == HAS_ST_OK && rs->iodref >= 0;
    }
    if (n == 0) {
        return 0;
    }
    write_epoch(fp, "CLOCK", msg->t0, msg->vi[blk], n, mountpoint);
    for (j = 0; j < msg->nsat; j++) {
        rs = &msg->sat[j];
        if (!rs->sat || rs->clk != HAS_ST_OK || rs->clkblk != blk || rs->iodref < 0) {
            continue;
        }
        fmt_01mm(c0, 25L * rs->dcc * rs->mult);
        satno2id(rs->sat, id);
        fprintf(fp, "%s %11d %10s %10s %10s\n", id, rs->iodref, c0, "0.0000", "0.0000");
    }
    return 1;
}

/* CODE_BIAS block: every masked satellite, with the biases provided --------*/
static int write_codebias(const has_msg_t* msg, FILE* fp, const char* mountpoint) {
    const has_msgsat_t* rs;
    char id[8], v[16];
    int j, c, n = 0, nb;

    for (j = 0; j < msg->nsat; j++) {
        n += msg->sat[j].sat != 0;
    }
    if (n == 0) {
        return 0;
    }
    write_epoch(fp, "CODE_BIAS", msg->t0, msg->vi[HAS_BLK_CB], n, mountpoint);
    for (j = 0; j < msg->nsat; j++) {
        rs = &msg->sat[j];
        if (!rs->sat) {
            continue;
        }
        for (c = nb = 0; c < rs->nsig; c++) {
            nb += rs->cbst[c] == HAS_ST_OK && rs->code[c] != CODE_NONE;
        }
        satno2id(rs->sat, id);
        fprintf(fp, "%s   %2d", id, nb);
        for (c = 0; c < rs->nsig; c++) {
            if (rs->cbst[c] != HAS_ST_OK || rs->code[c] == CODE_NONE) {
                continue;
            }
            fmt_01mm(v, 200L * rs->cb[c]);
            fprintf(fp, "   %s %10s", code2obs(rs->code[c]), v);
        }
        fprintf(fp, "\n");
    }
    return 1;
}

/* PHASE_BIAS block: every masked satellite, with the biases provided -------*/
static int write_phasebias(const has_msg_t* msg, FILE* fp, const char* mountpoint) {
    const has_msgsat_t* rs;
    char id[8];
    double v;
    int j, c, n = 0, nb;

    for (j = 0; j < msg->nsat; j++) {
        n += msg->sat[j].sat != 0;
    }
    if (n == 0) {
        return 0;
    }
    write_epoch(fp, "PHASE_BIAS", msg->t0, msg->vi[HAS_BLK_PB], n, mountpoint);
    /* dispersive-bias and MW consistency indicators: not defined by HAS */
    fprintf(fp, " 0   0\n");
    for (j = 0; j < msg->nsat; j++) {
        rs = &msg->sat[j];
        if (!rs->sat) {
            continue;
        }
        for (c = nb = 0; c < rs->nsig; c++) {
            nb += rs->pbst[c] == HAS_ST_OK && rs->code[c] != CODE_NONE && bnc_code2lam(rs->sat, rs->code[c]) > 0.0;
        }
        satno2id(rs->sat, id);
        fprintf(fp, "%s %12.8f %12.8f   %2d", id, 0.0, 0.0, nb);
        for (c = 0; c < rs->nsig; c++) {
            if (rs->pbst[c] != HAS_ST_OK || rs->code[c] == CODE_NONE) {
                continue;
            }
            v = bnc_code2lam(rs->sat, rs->code[c]);
            if (v <= 0.0) {
                continue;
            }
            v *= rs->pb[c] * 0.01; /* cycles -> m ([1] Eq. 26) */
            /* integer and wide-lane integer indicators 0, jump counter = PDI */
            fprintf(fp, "   %s %10.4f %3d %3d %3d", code2obs(rs->code[c]), v, 0, 0, rs->pdi[c]);
        }
        fprintf(fp, "\n");
    }
    return 1;
}

/* write the blocks of a message (clocks only: the CLOCK blocks); the types of
 * the blocks written are set in *types (bit BNC_*) ---------------------------*/
static int write_msg(const has_msg_t* msg, FILE* fp, const char* mountpoint, has_bnc_stat_t* stat, int clkonly,
                     int* types) {
    int nblk = 0, n;

    *types = 0;
    if (!msg->valid) {
        return 0;
    }
    if (!clkonly && msg->vi[HAS_BLK_ORB] >= 0 && write_orbit(msg, fp, mountpoint)) {
        nblk++;
        *types |= 1 << BNC_ORB;
    }
    if (msg->vi[HAS_BLK_CLK] >= 0 && (n = write_clock(msg, HAS_BLK_CLK, fp, mountpoint, stat))) {
        nblk += n;
        *types |= 1 << BNC_CLK;
    }
    if (msg->vi[HAS_BLK_CLKSUB] >= 0 && (n = write_clock(msg, HAS_BLK_CLKSUB, fp, mountpoint, stat))) {
        nblk += n;
        *types |= 1 << BNC_CLK;
    }
    if (!clkonly && msg->vi[HAS_BLK_CB] >= 0 && write_codebias(msg, fp, mountpoint)) {
        nblk++;
        *types |= 1 << BNC_CB;
    }
    if (!clkonly && msg->vi[HAS_BLK_PB] >= 0 && write_phasebias(msg, fp, mountpoint)) {
        nblk++;
        *types |= 1 << BNC_PB;
    }
    return nblk;
}

/* clocks of a message that write_clock() leaves out for an unknown IODref ---*/
static int clk_noiod(const has_msg_t* msg) {
    int j, n = 0;

    for (j = 0; j < msg->nsat; j++) {
        n += msg->sat[j].sat && msg->sat[j].clk == HAS_ST_OK && msg->sat[j].iodref < 0;
    }
    return n;
}

/* count the blocks written before the last block of the same type ---------*/
static void check_order(gtime_t t0, int types, gtime_t* tlast, has_bnc_stat_t* st) {
    int k;

    for (k = 0; k < BNC_NTYPE; k++) {
        if (!(types & (1 << k))) {
            continue;
        }
        if (tlast[k].time && timediff(t0, tlast[k]) < 0.0) {
            st->nback++;
        }
        tlast[k] = t0;
    }
}

/* ---------------------------------------------------------------------------*/
extern int has_write_bnc(const has_msg_t* msg, FILE* fp, const char* mountpoint, has_bnc_stat_t* stat) {
    int nblk, types;

    nblk = write_msg(msg, fp, mountpoint, stat, 0, &types);
    if (stat) {
        stat->nblk += nblk;
    }
    return nblk;
}

/* ---------------------------------------------------------------------------*/
extern int has_conv_bnc(FILE* fpin, FILE* fpout, gtime_t ts, gtime_t te, const char* mountpoint, has_bnc_stat_t* stat) {
    has_t* has;
    has_bnc_stat_t st;
    struct {
        gtime_t t0;
        uint32_t crc;
        int nomit; /* clocks left out for an unknown IODref when it was written */
    } key[HAS_BNC_NKEY];
    gtime_t tlast[BNC_NTYPE], time;
    uint8_t page56[56];
    int prn, k, nkey = 0, dup, n, nblk, types;

    if (!(has = has_new())) {
        return -1;
    }
    memset(&st, 0, sizeof(st));
    memset(key, 0, sizeof(key));
    memset(tlast, 0, sizeof(tlast));
    while (has_read_record(fpin, &prn, page56, &time)) {
        if (has_input_page(has, prn, page56, time) != 10) {
            continue;
        }
        st.nmsg++;
        /* the collector restarts on the next page of a completed message, so a
         * message is usually decoded several times */
        for (k = 0, dup = -1; k < HAS_BNC_NKEY && dup < 0; k++) {
            if (key[k].crc == has->msg.crc && timediff(key[k].t0, has->msg.t0) == 0.0) {
                dup = k;
            }
        }
        if (dup >= 0) {
            st.ndup++;
            /* a repeat decoded after the orbit block of its IOD set gives the
             * IODref of clocks left out before: their CLOCK blocks are written
             * again, unless a later CLOCK epoch has been written since */
            if (key[dup].nomit > 0 && (n = clk_noiod(&has->msg)) < key[dup].nomit &&
                (!tlast[BNC_CLK].time || timediff(has->msg.t0, tlast[BNC_CLK]) >= 0.0)) {
                nblk = write_msg(&has->msg, fpout, mountpoint, NULL, 1, &types);
                st.nblk += nblk;
                check_order(has->msg.t0, types, tlast, &st);
                st.nclkiod -= key[dup].nomit - n;
                key[dup].nomit = n;
            }
            continue;
        }
        key[nkey].t0 = has->msg.t0;
        key[nkey].crc = has->msg.crc;
        key[nkey].nomit = 0;

        if ((ts.time && timediff(has->msg.t0, ts) < 0.0) || (te.time && timediff(has->msg.t0, te) > 0.0)) {
            nkey = (nkey + 1) % HAS_BNC_NKEY;
            continue;
        }
        key[nkey].nomit = clk_noiod(&has->msg);
        nkey = (nkey + 1) % HAS_BNC_NKEY;

        nblk = write_msg(&has->msg, fpout, mountpoint, &st, 0, &types);
        st.nblk += nblk;
        check_order(has->msg.t0, types, tlast, &st);
        if (nblk > 0) {
            st.nout++;
        }
    }
    has_free(has);
    if (stat) {
        *stat = st;
    }
    /* has_read_record() returns zero for both EOF and a failed read. */
    if (ferror(fpin)) {
        return -3;
    }
    return ferror(fpout) ? -2 : 0;
}
