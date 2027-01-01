/*------------------------------------------------------------------------------
 * mrtk_has.h : Galileo HAS (High Accuracy Service) decode functions
 *
 * Copyright (C) 2026 H.SHIONO (MRTKLIB Project)
 *
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Reference:
 *   Galileo High Accuracy Service Signal-in-Space Interface Control Document
 *   (HAS SIS ICD), Issue 1.0, May 2022, European Union.
 *----------------------------------------------------------------------------*/
/**
 * @file mrtk_has.h
 * @brief MRTKLIB Galileo HAS Module — E6-B C/NAV HAS page collection and
 *        Message Type 1 (MT1) decode into ssr_t corrections.
 *
 * This header provides the public API for collecting Galileo HAS pages
 * (keyed by Message ID / Message Type), recovering the encoded message via
 * the RS(255,32) erasure decoder, decoding MT1 (mask, orbit, clock, code
 * bias, phase bias blocks) and filling an internal ssr_t array that callers
 * copy into nav->ssr_ch[0].
 *
 * @note Functions declared here are implemented in src/has/mrtk_has.c.
 */
#ifndef MRTK_HAS_H
#define MRTK_HAS_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>
#include <stdio.h>

#include "mrtklib/mrtk_foundation.h"
#include "mrtklib/mrtk_nav.h"
#include "mrtklib/mrtk_time.h"

/*============================================================================
 * Galileo HAS Constants
 *===========================================================================*/

#define HAS_MAX_MID 32      /* number of distinct Mask IDs (5-bit field) */
#define HAS_MAX_IODSET 32   /* number of distinct IOD Set IDs (5-bit field) */
#define HAS_MAX_PAGES 32    /* max non-encoded pages per message (MS, 1..32) */
#define HAS_PAGE_BYTES 53   /* encoded-page payload length (424 bits) */
#define HAS_MAX_INFLIGHT 2  /* in-flight collection slots (current + previous) */
#define HAS_MAX_GNSS_SAT 40 /* satellites per GNSS satellite mask (SatM) */
#define HAS_MAX_SIG 16      /* signals per GNSS signal mask (SigM) */

#define HAS_BLK_ORB 0    /* MT1 body block: orbit ([1] 5.2.2) */
#define HAS_BLK_CLK 1    /* MT1 body block: clock full set ([1] 5.2.3) */
#define HAS_BLK_CLKSUB 2 /* MT1 body block: clock subset ([1] 5.2.4) */
#define HAS_BLK_CB 3     /* MT1 body block: code bias ([1] 5.2.5) */
#define HAS_BLK_PB 4     /* MT1 body block: phase bias ([1] 5.2.6) */
#define HAS_NBLK 5       /* number of MT1 body blocks */

#define HAS_ST_NONE 0 /* entry not in the message */
#define HAS_ST_OK 1   /* value provided */
#define HAS_ST_NA 2   /* "data not available" */
#define HAS_ST_NU 3   /* clock "shall not be used" ([1] Table 31) */

/*============================================================================
 * Galileo HAS Decode Context
 *===========================================================================*/

typedef struct {                       /* cached HAS mask (per Mask ID) */
    int valid;                         /* 0:empty, 1:populated */
    gtime_t t0;                        /* reference time of the message that last defined it */
    uint32_t crc;                      /* CRC-24Q of the satellite list sat[0..nsat-1] */
    int nsys;                          /* number of GNSS in the mask */
    int nsat;                          /* total masked satellites (all GNSS) */
    int sat[MAXSAT];                   /* satno per mask slot (0:unsupported) */
    int gnssid[MAXSAT];                /* HAS GNSS ID per mask slot */
    uint8_t code[MAXSAT][HAS_MAX_SIG]; /* obs code per (sat,signal slot) */
    int nsig[MAXSAT];                  /* number of signals per satellite */
    uint16_t cellmask[MAXSAT];         /* signal cell mask per satellite (MSB=sig0) */
    int navmsg[MAXSAT];                /* navigation message index per satellite */
} has_mask_t;

typedef struct {        /* cached IOD set (per Mask ID + IOD Set ID) */
    int valid;          /* 0:empty, 1:populated */
    uint32_t maskcrc;   /* has_mask_t.crc of the mask the orbit block was read with */
    gtime_t t0;         /* reference time of the orbit block that defined it */
    int iodref[MAXSAT]; /* reference IOD per mask slot */
} has_iodset_t;

typedef struct {               /* one mask slot of a decoded MT1 (raw ICD values) */
    int sat;                   /* satellite number (0: not supported) */
    int iodref;                /* IODref of the orbit: orbit block, else IOD-set cache (-1: unknown) */
    uint8_t orb;               /* orbit status (HAS_ST_???) */
    uint8_t clk;               /* clock status (HAS_ST_???) */
    uint8_t clkblk;            /* block of the clock (HAS_BLK_CLK or HAS_BLK_CLKSUB) */
    int dr, dit, dct;          /* orbit radial (0.0025 m), in-track, cross-track (0.008 m) */
    int dcc, mult;             /* clock C0 (0.0025 m) and its multiplier (1-4) */
    int nsig;                  /* signals in the mask */
    uint8_t code[HAS_MAX_SIG]; /* obs code per signal (CODE_NONE: unmapped) */
    uint8_t cbst[HAS_MAX_SIG]; /* code bias status per signal (HAS_ST_???) */
    uint8_t pbst[HAS_MAX_SIG]; /* phase bias status per signal (HAS_ST_???) */
    int16_t cb[HAS_MAX_SIG];   /* code bias (0.02 m) */
    int16_t pb[HAS_MAX_SIG];   /* phase bias (0.01 cycle) */
    uint8_t pdi[HAS_MAX_SIG];  /* phase discontinuity indicator */
} has_msgsat_t;

typedef struct {              /* last decoded MT1, as broadcast */
    int valid;                /* 1: the last completed message decoded without error */
    gtime_t time;             /* reception time (GPST) */
    gtime_t t0;               /* reference time: TOH resolved to the hour ([1] 7.7) */
    int toh, mid, iodset;     /* TOH (s), Mask ID, IOD Set ID */
    int mask;                 /* 1: the message carries the mask block */
    int vi[HAS_NBLK];         /* validity interval index per block ([1] Table 23; -1: block absent) */
    uint32_t crc;             /* CRC-24Q of the recovered message (repeat detection) */
    int nsat;                 /* mask slots in sat[] */
    has_msgsat_t sat[MAXSAT]; /* per mask slot */
} has_msg_t;

typedef struct { /* counts of has_conv_bnc() */
    int nmsg;    /* messages decoded */
    int ndup;    /* repeats skipped */
    int nout;    /* messages written */
    int nblk;    /* blocks written */
    int nback;   /* blocks written with an epoch before the previous block of the same type (ORBIT, CLOCK,
                    CODE_BIAS, PHASE_BIAS) */
    int nclkiod; /* clocks never written: IODref unknown */
    int nclknu;  /* clocks skipped: "shall not be used" */
} has_bnc_stat_t;

typedef struct {                                 /* in-flight page collector */
    int active;                                  /* 0:idle, 1:collecting */
    int mid;                                     /* Message ID being collected */
    int mt;                                      /* Message Type being collected */
    int ms;                                      /* message size (distinct pages needed) */
    int npid;                                    /* number of distinct PIDs collected */
    gtime_t t0;                                  /* reception time of first page */
    uint8_t pid[HAS_MAX_PAGES];                  /* collected PIDs */
    uint8_t page[HAS_MAX_PAGES][HAS_PAGE_BYTES]; /* collected encoded-page payloads */
} has_collect_t;

typedef struct {                                      /* Galileo HAS decode context */
    has_collect_t collect[HAS_MAX_INFLIGHT];          /* in-flight collectors */
    has_mask_t mask[HAS_MAX_MID];                     /* mask cache keyed by Mask ID */
    has_iodset_t iodset[HAS_MAX_MID][HAS_MAX_IODSET]; /* IOD-set cache */
    ssr_t ssr[MAXSAT];                                /* decoded SSR corrections */
    has_msg_t msg;                                    /* last decoded MT1 */
} has_t;

/*============================================================================
 * Galileo HAS Functions
 *===========================================================================*/

/**
 * @brief Allocate and initialize a Galileo HAS decode context.
 * @return Pointer to a heap-allocated has_t (NULL on allocation failure or RS
 *         init failure). Free with has_free().
 * @note Calls has_rs_init() to build the RS(255,32) erasure-decoder tables.
 */
has_t* has_new(void);

/**
 * @brief Free a Galileo HAS decode context.
 * @param[in,out] has  Context allocated by has_new() (NULL: no-op)
 */
void has_free(has_t* has);

/**
 * @brief Input one received Galileo HAS page.
 * @param[in,out] has     HAS decode context
 * @param[in]     prn     Galileo PRN of the transmitting satellite (1-40)
 * @param[in]     page56  56-byte HAS page (24-bit header + 424-bit encoded page)
 * @param[in]     time    Page reception time (GPST)
 * @return 10 when a complete MT1 was decoded and ssr[] updated, 0 when no
 *         message completed, <0 on error.
 */
int has_input_page(has_t* has, int prn, const uint8_t* page56, gtime_t time);

/**
 * @brief Input one Galileo HAS message already recovered by the receiver.
 *
 * For receivers that output the Reed-Solomon decoded message instead of the
 * encoded pages (Quectel LG290P QGC-RAW-HASE6): the message (MT1 header +
 * body, 53 bytes per page) is decoded as has_input_page() does once a message
 * completes. The page-level collection (MID / MS / PID) and the HASS
 * "do not use" flush do not apply; the TOH and latency checks still do.
 *
 * @param[in,out] has    HAS decode context
 * @param[in]     prn    Galileo PRN of the transmitting satellite (1-36)
 * @param[in]     msg    Decoded HAS message, MT1 header first
 * @param[in]     nbyte  Message length (bytes)
 * @param[in]     time   Message reception time (GPST)
 * @return 10 when the MT1 was decoded and ssr[] updated, 0 when nothing was
 *         input, <0 on error.
 */
int has_input_msg(has_t* has, int prn, const uint8_t* msg, int nbyte, gtime_t time);

/**
 * @brief Read .has records from a file and feed them to has_input_page().
 * @param[in,out] has   HAS decode context
 * @param[in]     fp    Open .has file pointer (64-byte little-endian records)
 * @param[in]     tmax  Stop after reading records past this time (GPST)
 * @return 10 if any message completed during the call, 0 otherwise (including
 *         at end of file).
 */
int has_input_file(has_t* has, FILE* fp, gtime_t tmax);

/**
 * @brief Read one .has record (as written by mrtk l6extract).
 * @param[in]  fp      Open .has file pointer (64-byte little-endian records)
 * @param[out] prn     Galileo PRN of the transmitting satellite
 * @param[out] page56  56-byte HAS page (24-bit header + 424-bit encoded page)
 * @param[out] time    Page reception time (GPST)
 * @return 1 for a complete record, 0 on EOF, a short record or a read error.
 *         Check ferror(fp) to distinguish a read error from EOF.
 */
int has_read_record(FILE* fp, int* prn, uint8_t* page56, gtime_t* time);

/**
 * @brief Write a decoded MT1 as BNC broadcast-correction text blocks.
 *
 * Writes the ORBIT, CLOCK, CODE_BIAS and PHASE_BIAS blocks of the message in
 * the layout of the BNC help, section "Broadcast Corrections", as BNC wrote it
 * before 2026-08 (11-field epoch record, no ORBIT source-format record). The
 * epoch is the message reference time; the update-interval field holds the
 * HAS validity interval index of the block (HAS SIS ICD Table 23), which is
 * how the EUSPA HAS reference user algorithm reads a mountpoint containing
 * E6, HASIS or HASJRC. The clocks of a full-set and of a subset block are
 * written as two CLOCK blocks, each with its own interval. Values keep the
 * RTCM-SSR sense of ssr_t (orbit: subtracted from the broadcast position;
 * clock and biases: added).
 *
 * A clock is left out when it is marked "shall not be used", or when its
 * IODref is unknown: its IOD set was not received with the same satellite
 * list within 30 minutes (HAS SIS ICD 7.6.1). A block without records is not
 * written.
 *
 * @param[in]     msg         Decoded message (has_t.msg, valid)
 * @param[in,out] fp          Output text file
 * @param[in]     mountpoint  Source / stream indicator written in each epoch record
 * @param[in,out] stat        Counts to update (NULL: none)
 * @return Number of blocks written.
 */
int has_write_bnc(const has_msg_t* msg, FILE* fp, const char* mountpoint, has_bnc_stat_t* stat);

/**
 * @brief Convert a .has file to BNC broadcast-correction text.
 *
 * Decodes every record from the start of the file and writes each completed
 * MT1 once with has_write_bnc(): a message received again (the same reference
 * time and content) is skipped. One exception: when a repeat is decoded after
 * the orbit block of its IOD set and so gives the IODref of clocks that were
 * left out, the CLOCK blocks of the message are written again, unless a CLOCK
 * block of a later epoch has been written since. Messages are written in
 * decode order.
 *
 * @param[in]     fpin        Open .has file pointer
 * @param[in,out] fpout       Output text file
 * @param[in]     ts          Write messages with a reference time at or after ts ({0}: no limit)
 * @param[in]     te          Write messages with a reference time at or before te ({0}: no limit)
 * @param[in]     mountpoint  Source / stream indicator written in each epoch record
 * @param[out]    stat        Counts of the conversion (NULL: none)
 * @return 0 on success, -1 on allocation failure, -2 when fpout reports a
 *         write error (the caller still checks the final fclose / fflush),
 *         -3 on an input read error. An incomplete final record at EOF is ignored.
 */
int has_conv_bnc(FILE* fpin, FILE* fpout, gtime_t ts, gtime_t te, const char* mountpoint, has_bnc_stat_t* stat);

/**
 * @brief Select the HAS bias slot obs code for an observation code.
 * @param[in] sys   Satellite system (SYS_GPS or SYS_GAL)
 * @param[in] code  Observation code (CODE_???)
 * @return Obs code under which the HAS bias is stored, with same-frequency
 *         fallback (component <-> combined on the same carrier per HAS SIS ICD
 *         Table 20); 0 (CODE_NONE) if no mapping exists.
 */
int has_sel_biascode(int sys, uint8_t code);

/**
 * @brief Select the obs code under which HAS provides the bias of an observation.
 *
 * The observed code first, then the other codes of the same signal
 * (component <-> combined, has_sel_biascode()), e.g. observed C1C with a HAS
 * E1-C bias -> C1C, observed C1X with only an E1-C bias -> C1C.
 *
 * @param[in] ssr    SSR entry of the satellite (vcbias / vpbias are read)
 * @param[in] sys    Satellite system (SYS_GPS or SYS_GAL)
 * @param[in] code   Observation code (CODE_???)
 * @param[in] phase  0: code bias (vcbias), 1: phase bias (vpbias)
 * @return Obs code of a valid HAS bias; has_sel_biascode(sys, code) if none of
 *         the signal is valid; 0 (CODE_NONE) if the signal has no HAS mapping.
 */
int has_sel_bias(const ssr_t* ssr, int sys, uint8_t code, int phase);

#ifdef __cplusplus
}
#endif

#endif /* MRTK_HAS_H */
