/*------------------------------------------------------------------------------
 * l6extract.c : extract QZSS L6 frames from SBF/UBX/DGS binary files
 *
 * Copyright (C) 2026, MRTKLIB Contributors, All rights reserved.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * description : Extracts L6D (CLAS) and/or L6E (MADOCA) raw 250-byte frames
 *               from Septentrio SBF, u-blox UBX, DATAGNSS DGS (QZS-6C / MA-10P)
 *               or Quectel QGC (LG290P) binary files, writing per-PRN
 *               {prefix}.{PRN}.l6d / .l6e files that mrtk post reads. The signal
 *               (L6D/L6E) and PRN come from the L6 frame header, not from the
 *               receiver container (SBF block ID / Source / SVID, UBX svId /
 *               message type, DGS SVN), see IS-QZSS-L6-008 4.1.2.
 *
 *               For SBF input it also extracts Galileo HAS pages from
 *               GALRawCNAV blocks (block ID 4024) into a single .has file in
 *               the 64-byte record format of docs/design/gal-has.md §3.
 *
 *               Parses the receiver framing directly without calling the
 *               full receiver decoders, avoiding SSR decode side-effects.
 *
 *-----------------------------------------------------------------------------*/
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h> /* strcasecmp */

#include "mrtklib/mrtk_cli.h"
#include "mrtklib/mrtk_l6.h"
#include "mrtklib/mrtk_nav.h"
#include "mrtklib/mrtk_rcvraw.h"
#include "mrtklib/mrtk_time.h"

/* byte extraction macros (little-endian, matching RTKLIB convention) */
#define U1(p) ((uint8_t)(p)[0])
#define U2(p) ((uint16_t)(p)[0] | ((uint16_t)(p)[1] << 8))
#define U4(p) ((uint32_t)(p)[0] | ((uint32_t)(p)[1] << 8) | ((uint32_t)(p)[2] << 16) | ((uint32_t)(p)[3] << 24))

/* constants */
#define L6_FRAME_LEN 250    /* L6 payload size (bytes) */
#define SBF_SYNC_1 0x24     /* '$' */
#define SBF_SYNC_2 0x40     /* '@' */
#define SBF_QZSRAWL6 4069   /* SBF block ID: QZSRawL6 (L6D or L6E) */
#define SBF_QZSRAWL6D 4270  /* SBF block ID: QZSRawL6D (mosaic-G5) */
#define SBF_QZSRAWL6E 4271  /* SBF block ID: QZSRawL6E (mosaic-G5) */
#define SBF_GALRAWCNAV 4024 /* SBF block ID: GALRawCNAV (E6-B C/NAV / HAS) */
#define UBX_SYNC_1 0xB5
#define UBX_SYNC_2 0x62
#define UBX_RXM_QZSSL6_CLS 0x02
#define UBX_RXM_QZSSL6_ID 0x73

/* L6 header PRNs: L6D 193..202, L6E 203..212 (L6E PRN = L6D PRN + 10) */
#define MIN_L6_PRN 193
#define MIN_L6E_PRN 203
#define MAX_L6_PRN 20

/* Galileo HAS constants */
#define GAL_SVID_OFFSET 70        /* GAL PRN = SVID - 70 */
#define MAX_GAL_PRN 40            /* E01..E40 */
#define HAS_PAGE_LEN 56           /* 448-bit HAS page (bytes) */
#define HAS_RECORD_LEN 64         /* .has fixed record size (bytes) */
#define HAS_DUMMY_HEADER 0xAF3BC3 /* 24-bit dummy-page header */
#define TOW_INVALID 0xFFFFFFFFu   /* SBF do-not-use TOW sentinel */

/* BeiDou PPP-B2b constants */
#define SBF_BDSRAWB2B 4242   /* SBF block ID: BDSRawB2b (B2b-I PPP message) */
#define MAX_BDS_PRN 63       /* C01..C63 */
#define B2B_MSG_LEN 61       /* 486-bit message (bytes, MSB-first) */
#define B2B_RECORD_LEN 72    /* .b2b fixed record size (bytes) */
#define B2B_MSG_START_BIT 12 /* message offset in NAVBits: PRN(6)+reserved(6) */

/* format type */
enum { FMT_UNKNOWN = 0, FMT_SBF, FMT_UBX, FMT_DGS, FMT_QGC };

/* L6 type */
enum { L6_D = 0, L6_E = 1 };

/* per-PRN output file */
typedef struct {
    FILE* fp;
    int count;
    char path[512];
} l6_output_t;

/* global state */
static l6_output_t out[2][MAX_L6_PRN]; /* [L6_D/L6_E][prn-MIN_L6_PRN] */
static char prefix[256] = "l6";
static int filter_l6d = 0; /* -l6d flag */
static int filter_l6e = 0; /* -l6e flag */
static int total_frames = 0;
static int total_skipped = 0;
static int total_badhdr = 0;

/* Galileo HAS state (SBF GALRawCNAV → single .has file) */
static int has_enable = 1; /* HAS extraction on by default (disable: -no-has) */
static char has_path[512];
static FILE* has_fp = NULL;
static int has_records = 0;            /* records written */
static int has_blocks = 0;             /* GALRawCNAV blocks seen */
static int has_crc_fail = 0;           /* CRCPassed == 0 */
static int has_dummy = 0;              /* dummy pages skipped */
static int has_prn_count[MAX_GAL_PRN]; /* per-PRN valid record count */

/* BeiDou PPP-B2b state (SBF BDSRawB2b → single .b2b file) */
static int b2b_enable = 1; /* B2b extraction on by default (disable: -no-b2b) */
static char b2b_path[512];
static FILE* b2b_fp = NULL;
static int b2b_records = 0;            /* records written (GEO correction frames) */
static int b2b_blocks = 0;             /* BDSRawB2b blocks seen */
static int b2b_crc_fail = 0;           /* CRCPassed == 0 */
static int b2b_nav_skipped = 0;        /* non-GEO B-CNAV3 nav frames skipped */
static int b2b_prn_count[MAX_BDS_PRN]; /* per-PRN valid record count */
static int qgc_has_msgs = 0;           /* QGC HAS messages seen (not written, see process_qgc) */
static int qgc_b2b_dropped = 0;        /* QGC B2b: no synchronized NAV-TIME yet or service abnormal */

/* ---- output file management ---- */

/* write one 250-byte frame to {prefix}.{PRN}.l6d|l6e by its L6 header */
static int write_frame(const uint8_t* data) {
    l6_header_t h;
    l6_output_t* o;
    int idx, type;

    if (!l6_parse_header(data, &h) || h.prn < MIN_L6_PRN || h.prn >= MIN_L6_PRN + MAX_L6_PRN) {
        total_badhdr++;
        return 0;
    }
    idx = h.prn - MIN_L6_PRN;
    type = h.prn >= MIN_L6E_PRN ? L6_E : L6_D;

    /* check filter */
    if (filter_l6d && type != L6_D) return 0;
    if (filter_l6e && type != L6_E) return 0;

    o = &out[type][idx];

    /* open file on first frame */
    if (!o->fp) {
        snprintf(o->path, sizeof(o->path), "%s.%d.%s", prefix, h.prn, type == L6_D ? "l6d" : "l6e");
        o->fp = fopen(o->path, "wb");
        if (!o->fp) {
            fprintf(stderr, "Error: cannot open %s\n", o->path);
            return -1;
        }
    }

    if (fwrite(data, 1, L6_FRAME_LEN, o->fp) != L6_FRAME_LEN) {
        fprintf(stderr, "Error: write failed to %s\n", o->path);
        return -1;
    }
    o->count++;
    total_frames++;
    return 0;
}

static void close_all(void) {
    int t, i;
    for (t = 0; t < 2; t++) {
        for (i = 0; i < MAX_L6_PRN; i++) {
            if (out[t][i].fp) fclose(out[t][i].fp);
        }
    }
    if (has_fp) {
        fclose(has_fp);
        has_fp = NULL;
    }
    if (b2b_fp) {
        fclose(b2b_fp);
        b2b_fp = NULL;
    }
}

static void print_stats(void) {
    int t, i;
    int any = 0;

    fprintf(stderr, "\nL6 Frame Extraction Summary:\n");
    fprintf(stderr, "  %-6s %-5s %8s %10s  %s\n", "PRN", "Type", "Frames", "Bytes", "File");
    fprintf(stderr, "  %-6s %-5s %8s %10s  %s\n", "------", "-----", "--------", "----------", "----");

    for (t = 0; t < 2; t++) {
        for (i = 0; i < MAX_L6_PRN; i++) {
            if (out[t][i].count > 0) {
                fprintf(stderr, "  %-6d %-5s %8d %10d  %s\n", i + MIN_L6_PRN, t == L6_D ? "L6D" : "L6E",
                        out[t][i].count, out[t][i].count * L6_FRAME_LEN, out[t][i].path);
                any = 1;
            }
        }
    }

    if (!any) {
        fprintf(stderr, "  (no L6 frames found)\n");
    }
    fprintf(stderr, "\n  Total: %d frames extracted, %d skipped (parity/status error), %d skipped (bad L6 header)\n",
            total_frames, total_skipped, total_badhdr);
}

static void print_has_stats(void) {
    int i;

    if (!has_enable || has_blocks == 0) return;

    fprintf(stderr, "\nGalileo HAS Extraction Summary:\n");
    if (has_records > 0) {
        fprintf(stderr, "  %-6s %8s\n", "PRN", "Records");
        fprintf(stderr, "  %-6s %8s\n", "------", "--------");
        for (i = 0; i < MAX_GAL_PRN; i++) {
            if (has_prn_count[i] > 0) {
                fprintf(stderr, "  E%-5d %8d\n", i + 1, has_prn_count[i]);
            }
        }
        fprintf(stderr, "\n  File: %s (%d records x %d bytes = %ld bytes)\n", has_path, has_records, HAS_RECORD_LEN,
                (long)has_records * HAS_RECORD_LEN);
    } else {
        fprintf(stderr, "  (no valid HAS pages found)\n");
    }
    fprintf(stderr, "  GALRawCNAV blocks: %d, %d CRC-failed, %d dummy pages, %d valid records\n", has_blocks,
            has_crc_fail, has_dummy, has_records);
}

static void print_b2b_stats(void) {
    int i;

    if (!b2b_enable || b2b_blocks == 0) return;

    fprintf(stderr, "\nBeiDou PPP-B2b Extraction Summary:\n");
    if (b2b_records > 0) {
        fprintf(stderr, "  %-6s %8s\n", "PRN", "Records");
        fprintf(stderr, "  %-6s %8s\n", "------", "--------");
        for (i = 0; i < MAX_BDS_PRN; i++) {
            if (b2b_prn_count[i] > 0) {
                fprintf(stderr, "  C%-5d %8d\n", i + 1, b2b_prn_count[i]);
            }
        }
        fprintf(stderr, "\n  File: %s (%d records x %d bytes = %ld bytes)\n", b2b_path, b2b_records, B2B_RECORD_LEN,
                (long)b2b_records * B2B_RECORD_LEN);
    } else {
        fprintf(stderr,
                "  (no PPP-B2b corrections found: the GEO satellites that broadcast\n"
                "   PPP-B2b were not tracked/output in this capture, or are not in -b2b-geo)\n");
    }
    fprintf(stderr, "  PPP-B2b messages read: %d, %d CRC-failed, %d B-CNAV3 nav skipped, %d GEO correction records\n",
            b2b_blocks, b2b_crc_fail, b2b_nav_skipped, b2b_records);
    if (qgc_b2b_dropped > 0) {
        fprintf(stderr, "  %d QGC PPP-B2b messages dropped: no synchronized NAV-TIME or service abnormal\n",
                qgc_b2b_dropped);
    }
}

/* ---- SBF L6 extraction ---- */

/**
 * @brief Extract 250-byte L6 payload from SBF block data.
 *
 * SBF L6 blocks store 63 x 4-byte words in big-endian order starting at
 * offset +20 from block start (+12 from TOW). First 250 bytes are the
 * L6 payload.
 */
static void sbf_extract_l6_payload(const uint8_t* block, uint8_t* payload) {
    const uint8_t* p = block + 20; /* offset to data words */
    int i, j;
    uint32_t w;
    /* SBF stores L6 words as 32-bit big-endian values in a little-endian
     * block. U4() reads 4 bytes as little-endian uint32, then we extract
     * bytes MSB-first. The data area is 63 x 4-byte words = 252 bytes, but
     * the L6 payload is only 250 bytes (the final 2 bytes are SBF 4-byte
     * alignment padding). Unpack the first 62 words fully, then only the top
     * 2 bytes of word 63 to avoid writing past payload[249]. */
    for (i = 0, j = 0; i < 62; i++, j += 4) {
        w = U4(p + i * 4);
        payload[j] = (w >> 24) & 0xFF;
        payload[j + 1] = (w >> 16) & 0xFF;
        payload[j + 2] = (w >> 8) & 0xFF;
        payload[j + 3] = w & 0xFF;
    }
    w = U4(p + 62 * 4);
    payload[248] = (w >> 24) & 0xFF;
    payload[249] = (w >> 16) & 0xFF;
}

/* ---- SBF Galileo HAS extraction ---- */

/**
 * @brief Extract one 64-byte .has record from an SBF GALRawCNAV block.
 *
 * Payload (after the 8-byte SBF header) is: TOW u4, WNc u2, SVID u1,
 * CRCPassed u1, ViterbiCnt u1, Source u1, FreqNr u1, RxChannel u1,
 * NAVBits u4[16]. The 16 little-endian words are concatenated MSB-first into
 * 512 bits; the 448-bit HAS page is bits 14..461 (56 bytes). Dummy pages
 * (24-bit header 0xAF3BC3), CRC failures, and TOW sentinels are skipped.
 */
static void sbf_extract_has_page(const uint8_t* block) {
    uint8_t bits[64]; /* 512 bits, MSB-first */
    uint8_t page[HAS_PAGE_LEN];
    uint8_t rec[HAS_RECORD_LEN];
    uint32_t tow, hdr24;
    uint16_t wnc;
    uint8_t svid, crc_ok;
    int prn, i, srcbit, b;

    has_blocks++;

    tow = U4(block + 8);
    wnc = U2(block + 12);
    svid = U1(block + 14);
    crc_ok = U1(block + 15);

    if (tow == TOW_INVALID) return;
    if (crc_ok == 0) {
        has_crc_fail++;
        return;
    }

    prn = (int)svid - GAL_SVID_OFFSET;
    if (prn < 1 || prn > MAX_GAL_PRN) return;

    /* concatenate 16 NAVBits words MSB-first into a 512-bit buffer */
    for (i = 0; i < 16; i++) {
        uint32_t w = U4(block + 20 + i * 4);
        bits[i * 4] = (w >> 24) & 0xFF;
        bits[i * 4 + 1] = (w >> 16) & 0xFF;
        bits[i * 4 + 2] = (w >> 8) & 0xFF;
        bits[i * 4 + 3] = w & 0xFF;
    }

    /* HAS page = bits 14..461 (448 bits = 56 bytes), MSB-first */
    for (i = 0; i < HAS_PAGE_LEN * 8; i++) {
        srcbit = 14 + i;
        b = (bits[srcbit >> 3] >> (7 - (srcbit & 7))) & 1;
        if (b)
            page[i >> 3] |= (uint8_t)(1 << (7 - (i & 7)));
        else
            page[i >> 3] &= (uint8_t)~(1 << (7 - (i & 7)));
    }

    /* skip dummy pages (24-bit HAS header == 0xAF3BC3) */
    hdr24 = ((uint32_t)page[0] << 16) | ((uint32_t)page[1] << 8) | page[2];
    if (hdr24 == HAS_DUMMY_HEADER) {
        has_dummy++;
        return;
    }

    /* open output on first valid page */
    if (!has_fp) {
        has_fp = fopen(has_path, "wb");
        if (!has_fp) {
            fprintf(stderr, "Error: cannot open %s\n", has_path);
            return;
        }
    }

    /* assemble 64-byte little-endian record: tow_ms u4, wnc u2, prn u1,
     * flags u1, page u8[56] */
    rec[0] = tow & 0xFF;
    rec[1] = (tow >> 8) & 0xFF;
    rec[2] = (tow >> 16) & 0xFF;
    rec[3] = (tow >> 24) & 0xFF;
    rec[4] = wnc & 0xFF;
    rec[5] = (wnc >> 8) & 0xFF;
    rec[6] = (uint8_t)prn;
    rec[7] = 0; /* flags reserved */
    memcpy(rec + 8, page, HAS_PAGE_LEN);

    if (fwrite(rec, 1, HAS_RECORD_LEN, has_fp) != HAS_RECORD_LEN) {
        fprintf(stderr, "Error: write failed to %s\n", has_path);
        return;
    }
    has_records++;
    has_prn_count[prn - 1]++;
}

/* ---- SBF BeiDou PPP-B2b extraction ---- */

/* write one 72-byte .b2b record (docs/design/bds-b2b.md §5) */
static void write_b2b_record(int prn, uint32_t tow, uint16_t wnc, const uint8_t* msg) {
    uint8_t rec[B2B_RECORD_LEN];

    /* open output on first valid message */
    if (!b2b_fp) {
        b2b_fp = fopen(b2b_path, "wb");
        if (!b2b_fp) {
            fprintf(stderr, "Error: cannot open %s\n", b2b_path);
            return;
        }
    }

    memset(rec, 0, sizeof(rec));
    rec[0] = tow & 0xFF;
    rec[1] = (tow >> 8) & 0xFF;
    rec[2] = (tow >> 16) & 0xFF;
    rec[3] = (tow >> 24) & 0xFF;
    rec[4] = wnc & 0xFF;
    rec[5] = (wnc >> 8) & 0xFF;
    rec[6] = (uint8_t)prn;
    rec[7] = 0x01; /* flags bit0 = receiver CRC pass */
    memcpy(rec + 8, msg, B2B_MSG_LEN);

    if (fwrite(rec, 1, B2B_RECORD_LEN, b2b_fp) != B2B_RECORD_LEN) {
        fprintf(stderr, "Error: write failed to %s\n", b2b_path);
        return;
    }
    b2b_records++;
    b2b_prn_count[prn - 1]++;
}

/**
 * @brief Extract one 72-byte .b2b record from an SBF BDSRawB2b block (4242).
 *
 * Payload (after the 8-byte SBF header) is: TOW u4, WNc u2, SVID u1,
 * CRCPassed u1, ViterbiCnt u1, Source u1, FreqNr u1, RxChannel u1,
 * NAVBits u4[16]. The 16 little-endian words are concatenated MSB-first into
 * 512 bits. The receiver has performed LDPC channel decoding; the NAVBits
 * carry PRN(6) + reserved(6) followed by the 486-bit PPP-B2b message
 * (MesType + data + CRC-24Q), so the message starts at bit 12. CRC failures
 * and TOW sentinels are skipped. The output record matches b2b_input_file():
 * [tow_ms u4][wnc u2][prn u1][flags u1][msg u8[61]][pad u8[3]].
 */
static void sbf_extract_b2b_msg(const uint8_t* block) {
    uint8_t bits[64]; /* 512 bits, MSB-first */
    uint8_t msg[B2B_MSG_LEN];
    uint32_t tow;
    uint16_t wnc;
    uint8_t svid, crc_ok;
    int prn, i, srcbit, b;

    b2b_blocks++;

    tow = U4(block + 8);
    wnc = U2(block + 12);
    svid = U1(block + 14);
    crc_ok = U1(block + 15);

    if (tow == TOW_INVALID) return;
    if (crc_ok == 0) {
        b2b_crc_fail++;
        return;
    }

    /* Septentrio BDS SVID -> PRN: 141..180 = C01..C40, 223..245 = C41..C63 */
    if (svid >= 141 && svid <= 180)
        prn = (int)svid - 140;
    else if (svid >= 223 && svid <= 245)
        prn = (int)svid - 182;
    else
        return;
    if (prn < 1 || prn > MAX_BDS_PRN) return;

    /* PPP-B2b SSR corrections are broadcast only by the BDS-3 GEO satellites
     * (set_bdsgeo(), -b2b-geo). The B2b-I frames from IGSO/MEO are B-CNAV3
     * navigation, not corrections, so they are not written to the .b2b file. */
    if (!is_bdsgeo(prn)) {
        b2b_nav_skipped++;
        return;
    }

    /* concatenate 16 NAVBits words MSB-first into a 512-bit buffer */
    for (i = 0; i < 16; i++) {
        uint32_t w = U4(block + 20 + i * 4);
        bits[i * 4] = (w >> 24) & 0xFF;
        bits[i * 4 + 1] = (w >> 16) & 0xFF;
        bits[i * 4 + 2] = (w >> 8) & 0xFF;
        bits[i * 4 + 3] = w & 0xFF;
    }

    /* 486-bit message = bits 12..497 (after PRN(6)+reserved(6)), MSB-first */
    memset(msg, 0, sizeof(msg));
    for (i = 0; i < 486; i++) {
        srcbit = B2B_MSG_START_BIT + i;
        b = (bits[srcbit >> 3] >> (7 - (srcbit & 7))) & 1;
        if (b) msg[i >> 3] |= (uint8_t)(1 << (7 - (i & 7)));
    }

    write_b2b_record(prn, tow, wnc, msg);
}

static int process_sbf(FILE* fp) {
    uint8_t hdr[8];
    uint8_t* block = NULL;
    uint8_t payload[L6_FRAME_LEN];
    uint16_t id, len;
    uint8_t parity;
    int c, synced = 0;

    while (1) {
        /* sync to "$@" */
        if (!synced) {
            int prev = 0;
            while ((c = fgetc(fp)) != EOF) {
                if (prev == SBF_SYNC_1 && c == SBF_SYNC_2) {
                    synced = 1;
                    break;
                }
                prev = c;
            }
            if (!synced) break; /* EOF */
        }

        /* read remaining 6 bytes of header (sync already consumed) */
        if (fread(hdr + 2, 1, 6, fp) != 6) break;
        hdr[0] = SBF_SYNC_1;
        hdr[1] = SBF_SYNC_2;

        id = U2(hdr + 4) & 0x1FFF; /* block ID (13 bits) */
        len = U2(hdr + 6);         /* block length */

        if (len < 8 || len > 65535) {
            synced = 0;
            continue;
        }

        /* read rest of block */
        block = realloc(block, len);
        if (!block) {
            fprintf(stderr, "Error: out of memory\n");
            return -1;
        }
        memcpy(block, hdr, 8);
        if (fread(block + 8, 1, len - 8, fp) != (size_t)(len - 8)) break;

        synced = 0; /* resync after each block */

        /* Galileo HAS pages from GALRawCNAV (block 4024).
         * Payload needs 8 hdr + 12 fields + 64 NAVBits = 84 bytes. */
        if (id == SBF_GALRAWCNAV) {
            if (has_enable && len >= 84) sbf_extract_has_page(block);
            continue;
        }

        /* BeiDou PPP-B2b messages from BDSRawB2b (block 4242).
         * Payload needs 8 hdr + 12 fields + 64 NAVBits = 84 bytes. */
        if (id == SBF_BDSRAWB2B) {
            if (b2b_enable && len >= 84) sbf_extract_b2b_msg(block);
            continue;
        }

        /* L6 blocks. The block ID, Source and SVID are not used for the
         * signal or PRN: 4069 (mosaic-CLAS) carries L6D with Source = 1, and
         * 4271 (mosaic-G5) carries the L6D satellite's SVID. */
        if (id != SBF_QZSRAWL6 && id != SBF_QZSRAWL6D && id != SBF_QZSRAWL6E) continue;
        if (len < 272) continue;

        parity = U1(block + 15);
        if (parity == 0) {
            total_skipped++;
            continue;
        }

        sbf_extract_l6_payload(block, payload);
        write_frame(payload);
    }

    free(block);
    return 0;
}

/* ---- UBX L6 extraction ---- */

static int process_ubx(FILE* fp) {
    uint8_t hdr[6];
    uint8_t* msg = NULL;
    uint8_t cls;
    uint16_t len;
    int stat;
    int c, synced = 0;

    while (1) {
        /* sync to 0xB5 0x62 */
        if (!synced) {
            int prev = 0;
            while ((c = fgetc(fp)) != EOF) {
                if (prev == UBX_SYNC_1 && c == UBX_SYNC_2) {
                    synced = 1;
                    break;
                }
                prev = c;
            }
            if (!synced) break;
        }

        /* read class, ID, length (4 bytes) */
        if (fread(hdr + 2, 1, 4, fp) != 4) break;
        hdr[0] = UBX_SYNC_1;
        hdr[1] = UBX_SYNC_2;

        cls = hdr[2];
        len = U2(hdr + 4); /* payload length */

        if (len > 8192) {
            synced = 0;
            continue;
        }

        /* read payload + 2-byte checksum */
        msg = realloc(msg, len + 2);
        if (!msg) {
            fprintf(stderr, "Error: out of memory\n");
            return -1;
        }
        if (fread(msg, 1, len + 2, fp) != (size_t)(len + 2)) break;

        synced = 0;

        /* check for RXM-QZSSL6 */
        if (cls != UBX_RXM_QZSSL6_CLS || hdr[3] != UBX_RXM_QZSSL6_ID) continue;
        if (len < 264) continue; /* minimum: 14 header + 250 payload */

        stat = (U2(msg + 10) >> 12) & 3; /* 1=error-free */
        if (stat != 1) {
            total_skipped++;
            continue;
        }
        write_frame(msg + 14);
    }

    free(msg);
    return 0;
}

/* ---- DGS L6 extraction ---- */

static int process_dgs(FILE* fp) {
    static const uint8_t sync[4] = {DGS_SYNC1, DGS_SYNC2, DGS_GROUP_RAW, DGS_ID_QZSSL6};
    uint8_t frame[DGS_FRAME_LEN];
    dgs_l6_t dgs;
    size_t nr;
    int c, n = 0;

    while ((c = fgetc(fp)) != EOF) {
        if (c != sync[n]) {
            n = c == sync[0] ? 1 : 0;
            continue;
        }
        if (++n < 4) continue;
        n = 0;

        memcpy(frame, sync, 4);
        nr = fread(frame + 4, 1, DGS_FRAME_LEN - 4, fp);
        if (nr != DGS_FRAME_LEN - 4 || !dgs_decode_l6(frame, &dgs)) {
            /* the NMEA / RTCM3 messages of the same stream can contain the
             * sync bytes: resume right after them so that a frame starting
             * inside the bytes just read is not lost */
            if (fseek(fp, -(long)nr, SEEK_CUR)) break;
            continue;
        }
        if (dgs.flag & DGS_FLAG_UNUSABLE) {
            total_skipped++;
            continue;
        }
        write_frame(dgs.l6);
    }
    return 0;
}

/* ---- Quectel QGC (LG290P) ---- */

/*
 * The LG290P port mixes NMEA, RTCM3 and QGC frames. A QGC candidate that fails
 * the header or checksum check is dropped one byte at a time, so a frame
 * starting inside it is still found. The raw messages carry no time; PPP-B2b
 * records take the latest synchronized NAV-TIME. HAS arrives as an already
 * Reed-Solomon decoded message, which the page records of .has cannot hold,
 * so it is only counted.
 */
static int process_qgc(FILE* fp) {
    static uint8_t buf[4096];
    gtime_t t = {0};
    uint32_t tow = 0;
    int n = 0, len, c, week = 0, time_ok = 0, eof = 0;

    while (!eof || n > 0) {
        while (!eof && n < (int)sizeof(buf)) {
            if ((c = fgetc(fp)) == EOF) {
                eof = 1;
                break;
            }
            buf[n++] = (uint8_t)c;
            if ((len = qgc_frame_len(buf, n)) < 0 || (len > 0 && n >= len)) {
                break;
            }
        }
        if (n == 0) {
            break;
        }
        len = qgc_frame_len(buf, n);
        if (len == 0 || len > n) {
            if (!eof) {
                continue;
            }
            len = -1; /* truncated frame at the end of the file */
        }
        if (len < 0 || !qgc_frame_ok(buf, len)) {
            memmove(buf, buf + 1, --n);
            continue;
        }
        if (buf[2] == 0x08 && buf[3] == 0x21) { /* NAV-TIME */
            if ((time_ok = qgc_navtime(buf + QGC_HDR_LEN, &t))) {
                tow = (uint32_t)(time2gpst(t, &week) * 1000.0 + 0.5);
            }
        } else if (buf[2] == 0x0A && buf[3] == 0xB6) { /* QZSS L6 */
            int rs = buf[QGC_HDR_LEN + 6] & 3;
            if (rs == 1 || rs == 2) {
                write_frame(buf + QGC_HDR_LEN + 24);
            } else {
                total_skipped++;
            }
        } else if (buf[2] == 0x0A && buf[3] == 0xB2) { /* PPP-B2b */
            int prn = buf[QGC_HDR_LEN + 5];
            b2b_blocks++;
            if (b2b_enable && prn >= 1 && prn <= MAX_BDS_PRN) {
                if (!is_bdsgeo(prn)) {
                    b2b_nav_skipped++;
                } else if (!time_ok || (buf[QGC_HDR_LEN + 6] & 0x20)) { /* as the stream decoder */
                    qgc_b2b_dropped++;
                } else {
                    uint8_t msg[B2B_MSG_LEN];
                    memcpy(msg, buf + QGC_HDR_LEN + 24, B2B_MSG_LEN);
                    msg[B2B_MSG_LEN - 1] &= 0xFC;
                    write_b2b_record(prn, tow, (uint16_t)week, msg);
                }
            }
        } else if (buf[2] == 0x0A && buf[3] == 0xE6) { /* Galileo HAS */
            qgc_has_msgs++;
        }
        memmove(buf, buf + len, n - len);
        n -= len;
    }
    if (qgc_has_msgs > 0) {
        fprintf(stderr,
                "\nGalileo HAS: %d decoded messages in the QGC stream, not written\n"
                "  (.has holds encoded pages; use mrtk run with format = \"qgc\")\n",
                qgc_has_msgs);
    }
    return 0;
}

/* ---- format detection ---- */

static int detect_format(const char* path) {
    const char* ext = strrchr(path, '.');
    if (!ext) return FMT_UNKNOWN;
    if (!strcasecmp(ext, ".sbf")) return FMT_SBF;
    if (!strcasecmp(ext, ".ubx")) return FMT_UBX;
    if (!strcasecmp(ext, ".dgs")) return FMT_DGS;
    if (!strcasecmp(ext, ".qgc")) return FMT_QGC;
    return FMT_UNKNOWN;
}

/* ---- CLI ---- */

/* long-option aliases */
static const mrtk_optmap_t opt_aliases[] = {
    {"--input", "-in"},
    {"--output", "-o"},
    {"--b2b-geo", "-b2b-geo"},
    {NULL, NULL},
};

static void print_usage(void) {
    static const char* lines[] = {
        "mrtk l6extract: extract QZSS L6 / Galileo HAS / BeiDou PPP-B2b from SBF/UBX/DGS/QGC files",
        "",
        "Usage: mrtk l6extract [OPTIONS] [FILE]",
        "",
        "Options:",
        "  -in, --input  FILE     Input SBF, UBX, DGS or QGC binary file (required)",
        "  -r   FORMAT            Receiver format: sbf, ubx, dgs, qgc (auto-detect",
        "                         from the extension .sbf / .ubx / .dgs / .qgc)",
        "  -o,  --output PREFIX   Output file prefix                  [\"l6\"]",
        "  -l6d                   Extract L6D frames only (CLAS, MADOCA iono)",
        "  -l6e                   Extract L6E frames only (MADOCA, QZNMA)",
        "  -no-has                Disable Galileo HAS extraction",
        "  -no-b2b                Disable BeiDou PPP-B2b extraction",
        "  -b2b-geo, --b2b-geo LIST",
        "                         BeiDou GEO PRNs carrying PPP-B2b    [\"C01-C04\"]",
        "                         (use C59-C62 for data before 2026-04-17)",
        "  -h,  --help            Show this help",
        "",
        "Output files:",
        "  {prefix}.{PRN}.l6d            Concatenated 250-byte QZSS L6 frames,",
        "  {prefix}.{PRN}.l6e            one file per L6 signal. Signal and PRN",
        "                                (L6D 193-202, L6E 203-212) come from",
        "                                the L6 frame header. DGS is the L6",
        "                                output of DATAGNSS QZS-6C / MA-10P.",
        "  {input-basename}.has          Galileo HAS pages from SBF GALRawCNAV",
        "                                (block 4024), 64-byte records per",
        "                                docs/design/gal-has.md §3, all PRNs in",
        "                                one file. SBF input only; on by default.",
        "  {input-basename}.b2b          BeiDou PPP-B2b messages from SBF BDSRawB2b",
        "                                (block 4242), 72-byte records per",
        "                                docs/design/bds-b2b.md §5, all GEO PRNs",
        "                                in one file. SBF (block 4242) or QGC",
        "                                (QGC-RAW-PPPB2B, time from NAV-TIME)",
        "                                input; on by default.",
        "",
        "QGC (Quectel LG290P) input: the port may mix NMEA, RTCM3 and QGC; only",
        "  the QGC frames are read. Enable NAV-TIME (0x08 0x21) for the .b2b times.",
        "",
        "Examples:",
        "  mrtk l6extract --input rover.sbf --output session1",
        "  mrtk l6extract rover.sbf            # L6 + rover.has",
        NULL,
    };
    int i;
    for (i = 0; lines[i]; i++) {
        fprintf(stderr, "%s\n", lines[i]);
    }
}

int mrtk_l6extract(int argc, char** argv) {
    const char* infile = NULL;
    int fmt = FMT_UNKNOWN;
    int i;
    FILE* fp;

    memset(out, 0, sizeof(out));

    /* translate --long flags to their -short aliases before parsing */
    mrtk_normalize_args(argc, argv, opt_aliases);

    for (i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-in") && i + 1 < argc) {
            infile = argv[++i];
        } else if (!strcmp(argv[i], "-r") && i + 1 < argc) {
            i++;
            if (!strcasecmp(argv[i], "sbf"))
                fmt = FMT_SBF;
            else if (!strcasecmp(argv[i], "ubx"))
                fmt = FMT_UBX;
            else if (!strcasecmp(argv[i], "dgs"))
                fmt = FMT_DGS;
            else if (!strcasecmp(argv[i], "qgc"))
                fmt = FMT_QGC;
            else {
                fprintf(stderr, "Error: unknown format '%s'\n", argv[i]);
                return 1;
            }
        } else if (!strcmp(argv[i], "-o") && i + 1 < argc) {
            snprintf(prefix, sizeof(prefix), "%s", argv[++i]);
        } else if (!strcmp(argv[i], "-l6d")) {
            filter_l6d = 1;
        } else if (!strcmp(argv[i], "-l6e")) {
            filter_l6e = 1;
        } else if (!strcmp(argv[i], "-no-has")) {
            has_enable = 0;
        } else if (!strcmp(argv[i], "-no-b2b")) {
            b2b_enable = 0;
        } else if (!strcmp(argv[i], "-b2b-geo") && i + 1 < argc) {
            if (set_bdsgeo(argv[++i]) < 0) {
                fprintf(stderr, "Error: invalid -b2b-geo list '%s'\n", argv[i]);
                return 1;
            }
        } else if (argv[i][0] != '-' && !infile) {
            infile = argv[i];
        } else if (!strcmp(argv[i], "-h") || !strcmp(argv[i], "--help")) {
            print_usage();
            return 0;
        } else {
            fprintf(stderr, "Error: unknown option '%s'\n", argv[i]);
            print_usage();
            return 1;
        }
    }

    if (!infile) {
        fprintf(stderr, "Error: -in FILE is required\n\n");
        print_usage();
        return 1;
    }

    if (filter_l6d && filter_l6e) {
        fprintf(stderr,
                "Error: -l6d and -l6e are mutually exclusive\n"
                "       (specifying both filters out every frame).\n"
                "       Omit both flags to extract L6D and L6E together.\n");
        return 1;
    }

    /* auto-detect format if not specified */
    if (fmt == FMT_UNKNOWN) {
        fmt = detect_format(infile);
        if (fmt == FMT_UNKNOWN) {
            fprintf(stderr, "Error: cannot determine format from '%s'. Use -r sbf|ubx|dgs|qgc\n", infile);
            return 1;
        }
    }

    fp = fopen(infile, "rb");
    if (!fp) {
        fprintf(stderr, "Error: cannot open '%s'\n", infile);
        return 1;
    }

    fprintf(stderr, "l6extract: %s (%s)\n", infile,
            fmt == FMT_SBF   ? "SBF"
            : fmt == FMT_UBX ? "UBX"
            : fmt == FMT_DGS ? "DGS"
                             : "QGC");

    /* HAS output path: <input-basename>.has (only SBF carries GALRawCNAV) */
    if (has_enable && fmt == FMT_SBF) {
        const char* base = strrchr(infile, '/');
        const char* dot;
        base = base ? base + 1 : infile;
        dot = strrchr(base, '.');
        if (dot && dot != base)
            snprintf(has_path, sizeof(has_path), "%.*s.has", (int)(dot - base), base);
        else
            snprintf(has_path, sizeof(has_path), "%s.has", base);
    } else {
        has_enable = 0;
    }

    /* PPP-B2b output path: <input-basename>.b2b (only SBF and QGC carry PPP-B2b) */
    if (b2b_enable && (fmt == FMT_SBF || fmt == FMT_QGC)) {
        const char* base = strrchr(infile, '/');
        const char* dot;
        base = base ? base + 1 : infile;
        dot = strrchr(base, '.');
        if (dot && dot != base)
            snprintf(b2b_path, sizeof(b2b_path), "%.*s.b2b", (int)(dot - base), base);
        else
            snprintf(b2b_path, sizeof(b2b_path), "%s.b2b", base);
    } else {
        b2b_enable = 0;
    }

    if (fmt == FMT_SBF) {
        process_sbf(fp);
    } else if (fmt == FMT_QGC) {
        process_qgc(fp);
    } else if (fmt == FMT_UBX) {
        process_ubx(fp);
    } else {
        process_dgs(fp);
    }

    fclose(fp);
    close_all();
    print_stats();
    print_has_stats();
    print_b2b_stats();

    return 0;
}
