/*------------------------------------------------------------------------------
 * mrtk_rcv_qgc.c : Quectel LG29xP / LGx80P stream (QGC protocol + RTCM3)
 *
 * Copyright (C) 2026 H.SHIONO (MRTKLIB Project)
 *
 * References:
 *   [1] Quectel, LG29xP&LGx80P Series GNSS Protocol Specification V1.3,
 *       2026-05-18, chapter 3 (QGC protocol), chapter 4 (RTCM protocol)
 *
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * notes  : The module has no raw observation message of its own: observations
 *          and ephemerides come as RTCM3, the correction service frames as
 *          QGC binary messages, and by default both share one UART with NMEA.
 *
 *          QGC frame ([1] 3.1):
 *            0  2  sync 0x51 0x47 ("QG")
 *            2  1  message group
 *            3  1  message number
 *            4  2  payload length (little-endian)
 *            6  n  payload (little-endian)
 *          6+n  2  8-bit Fletcher checksum over bytes 2..5+n
 *
 *          Raw message payloads ([1] 3.2), 24-byte wrapper + data:
 *            QZSS L6  (0A B6) 274: PRN(5) = 1-10 (QZS PRN - 192), flag(6) bits
 *                     1-0 Reed-Solomon status (01 passed, 10 passed after
 *                     correction), bit 7 L6D; 250-byte frame at 24
 *            PPP-B2b  (0A B2)  85: PRN(5) BDS, flag(6) bit 5 service abnormal;
 *                     486-bit message (MesType..CRC) at 24
 *            HAS E6   (0A E6) 24+53*pages: PRN(4) GAL, status(5), MsgType(6)
 *                     1 = MT1, pages(8); the Reed-Solomon decoded HAS message
 *                     (no page headers) at 24
 *          None of them carries a time; NAV-TIME (08 21, WN + TOW in GPST)
 *          tags them.
 *
 *          Findings on an LG290P03 (FW LG290P03AANR02A02S) that differ from
 *          the examples in [1]: the L6 PRN field is 1-10 (the example shows
 *          195), the B2b MsgType field equals the message's MesType (the
 *          example shows 0), and frames that failed Reed-Solomon are output
 *          with status 00 and a corrupted frame.
 *----------------------------------------------------------------------------*/
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "mrtklib/mrtk_const.h"
#include "mrtklib/mrtk_l6.h"
#include "mrtklib/mrtk_nav.h"
#include "mrtklib/mrtk_rcvraw.h"
#include "mrtklib/mrtk_time.h"
#include "mrtklib/mrtk_trace.h"

#define QGC_ID(grp, num) (((grp) << 8) | (num))
#define ID_RAW_PPPB2B QGC_ID(0x0A, 0xB2)
#define ID_RAW_QZSSL6 QGC_ID(0x0A, 0xB6)
#define ID_RAW_HASE6 QGC_ID(0x0A, 0xE6)
#define ID_NAV_TIME QGC_ID(0x08, 0x21)

#define LEN_RAW_PPPB2B 85 /* payload lengths of the fixed-size messages */
#define LEN_RAW_QZSSL6 274
#define LEN_NAV_TIME 48
#define RAW_WRAP_LEN 24 /* wrapper before the data of a raw message */
#define HAS_PAGE_LEN 53 /* decoded HAS message bytes per page */
#define QGC_MAX_PAYLOAD (RAW_WRAP_LEN + QGC_HAS_MAXMSG)
#define RTCM3_PREAMBLE 0xD3

typedef struct {                     /* QGC receiver dependent data */
    uint8_t has_msg[QGC_HAS_MAXMSG]; /* staged Galileo HAS message (ret 18) */
    int has_nbyte;                   /* staged HAS message length (0: none) */
    int time_ok;                     /* NAV-TIME synchronized time received */
    gtime_t time;                    /* latest synchronized NAV-TIME: tags the raw messages */
    double dt_nav;                   /* interval of the last two synchronized NAV-TIMEs (s) */
    uint32_t l6seen[2];              /* PRN bits of the L6E / L6D frames since the latest NAV-TIME */
} qgc_t;

static uint16_t U2(const uint8_t* p) { return (uint16_t)(p[0] | (p[1] << 8)); }
static uint32_t U4(const uint8_t* p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

/* known group/number pairs ([1] table 13) -----------------------------------*/
static int qgc_known(int grp, int num) {
    switch (grp) {
        case 0x0A:
            return num == 0xB2 || num == 0xB6 || num == 0xE6;
        case 0x08:
            return num == 0x01 || num == 0x11 || num == 0x21 || num == 0x31 || num == 0x41 || num == 0x51 ||
                   num == 0x52;
        case 0x09:
            return num == 0x01 || num == 0x11;
    }
    return 0;
}
/* payload length check ------------------------------------------------------*/
static int qgc_len_ok(int id, int len) {
    switch (id) {
        case ID_RAW_PPPB2B:
            return len == LEN_RAW_PPPB2B;
        case ID_RAW_QZSSL6:
            return len == LEN_RAW_QZSSL6;
        case ID_NAV_TIME:
            return len == LEN_NAV_TIME;
        case ID_RAW_HASE6:
            return len > RAW_WRAP_LEN && (len - RAW_WRAP_LEN) % HAS_PAGE_LEN == 0 && len <= QGC_MAX_PAYLOAD;
    }
    return len <= QGC_MAX_PAYLOAD;
}
/* check the header of a QGC frame -------------------------------------------*/
extern int qgc_frame_len(const uint8_t* buff, int nbyte) {
    int len;

    if (nbyte >= 1 && buff[0] != QGC_SYNC1) {
        return -1;
    }
    if (nbyte >= 2 && buff[1] != QGC_SYNC2) {
        return -1;
    }
    if (nbyte >= 3 && buff[2] != 0x08 && buff[2] != 0x09 && buff[2] != 0x0A) {
        return -1;
    }
    if (nbyte >= 4 && !qgc_known(buff[2], buff[3])) {
        return -1;
    }
    if (nbyte < QGC_HDR_LEN) {
        return 0;
    }
    len = U2(buff + 4);
    if (!qgc_len_ok(QGC_ID(buff[2], buff[3]), len)) {
        return -1;
    }
    return QGC_HDR_LEN + len + 2;
}
/* verify the checksum of a QGC frame ----------------------------------------*/
extern int qgc_frame_ok(const uint8_t* frame, int len) {
    uint8_t c1 = 0, c2 = 0;
    int i;

    for (i = 2; i < len - 2; i++) {
        c1 = (uint8_t)(c1 + frame[i]);
        c2 = (uint8_t)(c2 + c1);
    }
    return c1 == frame[len - 2] && c2 == frame[len - 1];
}
/* decode NAV-TIME ([1] 3.3.3) -----------------------------------------------*/
extern int qgc_navtime(const uint8_t* payload, gtime_t* time) {
    *time = gpst2time(U2(payload + 10), U4(payload + 12) * 1e-3);
    return payload[1] == 0x02; /* 0x02: time synchronized with the satellites */
}
/* staged HAS message --------------------------------------------------------*/
extern const uint8_t* qgc_has_msg(const raw_t* raw, int* nbyte) {
    const qgc_t* q = (const qgc_t*)raw->rcv_data;

    if (!q || q->has_nbyte <= 0) {
        return NULL;
    }
    *nbyte = q->has_nbyte;
    return q->has_msg;
}
/* receiver dependent data ---------------------------------------------------*/
extern int init_qgc(raw_t* raw) {
    if (!(raw->rcv_data = calloc(1, sizeof(qgc_t)))) {
        trace(NULL, 0, "qgc: memory allocation error\n");
        return 0;
    }
    return 1;
}
extern void free_qgc(raw_t* raw) {
    free(raw->rcv_data);
    raw->rcv_data = NULL;
}
/* frame time of an L6 frame (s, 0: none) -----------------------------------
 * The L6 decoders discard a message when consecutive frames of a channel are
 * not about 1 s apart. The latest NAV-TIME tags a frame only when NAV-TIME
 * comes every second or faster and has not stopped (a satellite sends
 * one frame per second, so its second frame after a NAV-TIME shows that one is
 * missing); otherwise frames between two NAV-TIMEs would share one tag and
 * every multi-frame message would be discarded.
 *----------------------------------------------------------------------------*/
static double qgc_tag(qgc_t* q, int prn, int is_l6d) {
    uint32_t bit = 1u << (prn & 31);
    int week, repeated = (q->l6seen[is_l6d] & bit) != 0;
    double tow;

    q->l6seen[is_l6d] |= bit;

    if (!q->time_ok || q->dt_nav <= 0.0 || q->dt_nav > 1.001 || repeated) {
        return 0.0;
    }
    tow = time2gpst(q->time, &week);
    return week * 604800.0 + tow;
}
/* decode NAV-TIME -----------------------------------------------------------*/
static int decode_navtime(raw_t* raw, rtcm_t* rtcm, qgc_t* q, const uint8_t* p) {
    gtime_t time;

    if (raw->outtype) {
        sprintf(raw->msgtype, "QGC NAV-TIME (%4d): week=%d tow=%.3f status=%d", raw->len, U2(p + 10), U4(p + 12) * 1e-3,
                p[1]);
    }
    if (!qgc_navtime(p, &time)) {
        q->time_ok = 0;
        return 0;
    }
    q->dt_nav = q->time_ok ? timediff(time, q->time) : 0.0;
    q->l6seen[0] = q->l6seen[1] = 0;
    raw->time = q->time = time;
    rtcm->time = time; /* week of the RTCM3 MSM time of week */
    q->time_ok = 1;
    return 0;
}
/* decode QGC-RAW-QZSSL6 ([1] 3.2.2) -----------------------------------------*/
static int decode_qzssl6(raw_t* raw, rtcm_t* rtcm, qgc_t* q, const uint8_t* p) {
    gtime_t time_rtcm = rtcm->time;
    int prn = p[5], rs = p[6] & 3, is_l6d = (p[6] >> 7) & 1, ret;

    if (raw->outtype) {
        sprintf(raw->msgtype, "QGC RAW-QZSSL6 (%4d): prn=%2d %s rs=%d", raw->len, prn, is_l6d ? "L6D" : "L6E", rs);
    }
    if (rs != 1 && rs != 2) {
        trace(NULL, 3, "qgc qzssl6 RS decode error: prn=%d flag=%02X\n", prn, p[6]);
        return -1;
    }
    memcpy(rtcm->buff, p + RAW_WRAP_LEN, L6_RAW_LEN);
    raw->l6tag = qgc_tag(q, prn, is_l6d);

    /* the MADOCA decoder sets rtcm->time to the SSR epoch, while the RTCM3
     * decoder sharing this rtcm_t takes the MSM week from it */
    ret = decode_qzss_l6frame(rtcm, is_l6d, raw->l6tag);
    rtcm->time = time_rtcm;
    if (ret == 10 || ret == 16) {
        /* transmitting satellite; the example in [1] gives the PRN itself */
        raw->ephsat = satno(SYS_QZS, prn < MINPRNQZS ? MINPRNQZS - 1 + prn : prn);
    }
    return ret;
}
/* decode QGC-RAW-PPPB2B ([1] 3.2.1) -----------------------------------------*/
static int decode_pppb2b(raw_t* raw, const qgc_t* q, const uint8_t* p) {
    int prn = p[5];

    if (raw->outtype) {
        sprintf(raw->msgtype, "QGC RAW-PPPB2B (%4d): prn=%2d mestype=%d flag=%02X", raw->len, prn, p[RAW_WRAP_LEN] >> 2,
                p[6]);
    }
    if (!q->time_ok || !satno(SYS_CMP, prn)) {
        return 0;
    }
    if (p[6] & 0x20) {
        trace(NULL, 3, "qgc pppb2b service abnormal: prn=%d\n", prn);
        return 0;
    }
    memcpy(raw->b2b_msg, p + RAW_WRAP_LEN, sizeof(raw->b2b_msg));
    raw->b2b_msg[60] &= 0xFC; /* 486 bits: the last 2 bits are not message bits */
    raw->b2b_prn = prn;
    raw->b2b_time = q->time;
    return 14;
}
/* decode QGC-RAW-HASE6 ([1] 3.2.3) ------------------------------------------*/
static int decode_hase6(raw_t* raw, qgc_t* q, const uint8_t* p) {
    int prn = p[4], mt = p[6], pages = p[8], nbyte = raw->len - QGC_HDR_LEN - 2 - RAW_WRAP_LEN;

    if (raw->outtype) {
        sprintf(raw->msgtype, "QGC RAW-HASE6 (%4d): prn=%2d status=%d mt=%d pages=%d", raw->len, prn, p[5] & 3, mt,
                pages);
    }
    q->has_nbyte = 0;
    if (!q->time_ok || mt != 1 || pages * HAS_PAGE_LEN != nbyte) {
        return 0;
    }
    memcpy(q->has_msg, p + RAW_WRAP_LEN, nbyte);
    q->has_nbyte = nbyte;
    raw->has_prn = prn;
    raw->has_time = q->time;
    return 18;
}
/* decode a QGC frame in raw->buff -------------------------------------------*/
static int decode_qgc(raw_t* raw, rtcm_t* rtcm) {
    qgc_t* q = (qgc_t*)raw->rcv_data;
    const uint8_t* p = raw->buff + QGC_HDR_LEN;
    int id = QGC_ID(raw->buff[2], raw->buff[3]);

    if (!qgc_frame_ok(raw->buff, raw->len)) {
        trace(NULL, 2, "qgc checksum error: id=%04X len=%d\n", id, raw->len);
        return -1;
    }
    switch (id) {
        case ID_NAV_TIME:
            return decode_navtime(raw, rtcm, q, p);
        case ID_RAW_QZSSL6:
            return decode_qzssl6(raw, rtcm, q, p);
        case ID_RAW_PPPB2B:
            return decode_pppb2b(raw, q, p);
        case ID_RAW_HASE6:
            return decode_hase6(raw, q, p);
    }
    return 0;
}
/* hand an RTCM3 result to the raw_t caller ----------------------------------
 * The caller reads observations, ephemerides and station data from raw. RTCM3
 * SSR (10) is dropped: the module does not send it, and 10 is the L6 CLAS code
 * of this format.
 *----------------------------------------------------------------------------*/
static int rtcm_to_raw(raw_t* raw, const rtcm_t* rtcm, int ret) {
    int sat = rtcm->ephsat, set = rtcm->ephset, prn;

    switch (ret) {
        case 1:
            raw->obs.n = rtcm->obs.n;
            memcpy(raw->obs.data, rtcm->obs.data, sizeof(obsd_t) * rtcm->obs.n);
            raw->time = rtcm->time;
            return 1;
        case 2:
            if (satsys(sat, &prn) == SYS_GLO) {
                raw->nav.geph[prn - 1] = rtcm->nav.geph[prn - 1];
            } else {
                raw->nav.eph[sat - 1 + MAXSAT * set] = rtcm->nav.eph[sat - 1 + MAXSAT * set];
            }
            raw->ephsat = sat;
            raw->ephset = set;
            return 2;
        case 5:
            raw->sta = rtcm->sta;
            return 5;
        case -1:
            return -1;
    }
    return 0;
}
/* input QGC / RTCM3 stream ---------------------------------------------------
 * A QGC frame starts on "QG" only when no RTCM3 frame is open, and an RTCM3
 * frame on 0xD3 only when no QGC frame is open, so the sync bytes inside one
 * frame never start the other. A QGC candidate that fails the header check is
 * dropped and the failing byte is examined again as a possible sync; the
 * header check rejects NMEA within four bytes, so no frame is lost to it. A
 * candidate that fails the checksum (bytes lost inside a frame) also takes the
 * start of the next frame with it, as in the u-blox decoder.
 *----------------------------------------------------------------------------*/
extern int input_qgc(raw_t* raw, rtcm_t* rtcm, uint8_t data) {
    int len;

    trace(NULL, 5, "input_qgc: data=%02x\n", data);

    if (raw->nbyte > 0) {
        raw->buff[raw->nbyte++] = data;
        if ((len = qgc_frame_len(raw->buff, raw->nbyte)) < 0) {
            raw->nbyte = 0;
            return data == QGC_SYNC1 || data == RTCM3_PREAMBLE ? input_qgc(raw, rtcm, data) : 0;
        }
        if (len == 0 || raw->nbyte < len) {
            return 0;
        }
        raw->len = len;
        raw->nbyte = 0;
        return decode_qgc(raw, rtcm);
    }
    if (rtcm->nbyte > 0) {
        if (rtcm->nbyte > 1 || !(data & 0xFC)) {
            return rtcm_to_raw(raw, rtcm, input_rtcm3(rtcm, data));
        }
        rtcm->nbyte = 0; /* 0xD3 not followed by the 6 reserved zero bits */
    }
    if (data == QGC_SYNC1) {
        raw->buff[0] = data;
        raw->nbyte = 1;
    } else if (data == RTCM3_PREAMBLE) {
        input_rtcm3(rtcm, data);
    }
    return 0;
}
/* input QGC / RTCM3 stream from file -----------------------------------------*/
extern int input_qgcf(raw_t* raw, rtcm_t* rtcm, FILE* fp) {
    int i, data, ret;

    for (i = 0; i < 4096; i++) {
        if ((data = fgetc(fp)) == EOF) {
            return -2;
        }
        if ((ret = input_qgc(raw, rtcm, (uint8_t)data))) {
            return ret;
        }
    }
    return 0;
}
