/*------------------------------------------------------------------------------
 * unit test : Quectel LG290P stream decoder, QGC protocol + RTCM3 (#571)
 *
 * Coverage:
 *   (1) container: qgc_frame_len() / qgc_frame_ok() on the four examples of
 *       the Quectel LG29xP&LGx80P GNSS Protocol Specification V1.3 (3.2.1-3,
 *       3.3.3), a corrupted checksum, and the "QG" inside $GQGSV;
 *   (2) input_qgc() on the spec examples: NAV-TIME sets the time, PPP-B2b is
 *       staged (ret 14), the RS-decoded HAS message is staged for
 *       qgc_has_msg() (ret 18) and has_input_msg() rejects it without a
 *       mask, the L6 example (CLAS frame, absolute PRN 195) routes as CLAS
 *       (ret 10); an RS-failed L6 frame returns -1; frames before a
 *       synchronized NAV-TIME are not staged; a synthetic HAS frame (mask +
 *       orbit MT1, NAV-TIME 3 s after its TOH) runs through ret 18 into
 *       has_input_msg() and updates ssr[]; an RTC-only NAV-TIME stops the
 *       staging; L6 frames are tagged only at a NAV-TIME interval <= 1 s and
 *       while NAV-TIME keeps coming;
 *   (3) false syncs: $GQGSV before a frame, a frame with a bad checksum
 *       followed by a good one, and a 0xD3 not followed by the RTCM3 zero
 *       bits, do not lose the next frame;
 *   (4) RTCM3 inside the stream: the first frames of the public RTKLIB test
 *       file GMSD7_20121014.rtcm3 (MSM7, 1019, 1020, 1033), interleaved with
 *       QGC NAV-TIME frames and NMEA, reach raw_t as for a receiver format:
 *       observations (ret 1, week from NAV-TIME), ephemerides (ret 2, same
 *       index as in rtcm_t) and station data (ret 5); an L6 frame after an
 *       observation epoch is still tagged by NAV-TIME;
 *   (5) real LG290P03 frames (qgc_lg290p.bin: 30 s of NAV-TIME / QZSS L6E /
 *       PPP-B2b, no NMEA or RTCM3, cut with scripts/tests/make_qgc_fixture.py):
 *       frame counts per return code, L6 tags on whole NAV-TIME seconds, and a
 *       MADOCA decode (ret 15) leaves rtcm->time at NAV-TIME (the RTCM3 MSM
 *       week anchor).
 *
 * Explicit CHECK macro (not assert) so it is robust under -DNDEBUG.
 *-----------------------------------------------------------------------------*/
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "mrtklib/rtklib.h"

static int fails = 0;

#define CHECK(cond, msg)                 \
    do {                                 \
        if (!(cond)) {                   \
            printf("FAIL: %s\n", (msg)); \
            fails++;                     \
        }                                \
    } while (0)

/* examples of the protocol specification V1.3 */
static const uint8_t ex_navtime[56] = {
    0x51, 0x47, 0x08, 0x21, 0x30, 0x00, 0x01, 0x02, 0x00, 0x00, 0x00, 0x0D, 0x1F, 0x2F, 0xFB, 0x00, 0x59, 0x09, 0x03,
    0xA5, 0xCD, 0x21, 0xE9, 0x07, 0x0B, 0x16, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xBB, 0xDF,
};
static const uint8_t ex_pppb2b[93] = {
    0x51, 0x47, 0x0A, 0xB2, 0x55, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x3C, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x10, 0x35, 0xFC, 0x49, 0x04, 0x40, 0x01, 0x3F,
    0x77, 0x04, 0x00, 0x11, 0x00, 0x04, 0x40, 0x01, 0x10, 0x00, 0x44, 0x00, 0x11, 0x00, 0x05, 0x80, 0x00, 0x5F, 0x6B,
    0x84, 0x00, 0x11, 0x00, 0x07, 0x7D, 0x63, 0x10, 0x00, 0x78, 0x17, 0x0F, 0xFD, 0xD1, 0x02, 0x57, 0x10, 0x00, 0x44,
    0x00, 0x11, 0x00, 0x04, 0x40, 0x01, 0x10, 0x00, 0x58, 0x7F, 0x00, 0x01, 0x81, 0x36, 0xB0, 0x2B, 0xC6,
};
static const uint8_t ex_qzssl6[282] = {
    0x51, 0x47, 0x0A, 0xB6, 0x12, 0x01, 0x01, 0x00, 0x00, 0x00, 0x00, 0xC3, 0x81, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x1A, 0xCF, 0xFC, 0x1D, 0xC3, 0xA9, 0x7F, 0x48,
    0xAB, 0x08, 0x92, 0x88, 0xC0, 0x3A, 0xA8, 0x40, 0x30, 0x02, 0x02, 0x93, 0xDF, 0xDF, 0xF5, 0xD5, 0xDE, 0x43, 0x1C,
    0x00, 0x00, 0x02, 0x04, 0x80, 0x04, 0x70, 0x00, 0x00, 0x00, 0x00, 0x82, 0x40, 0x7F, 0x49, 0xE8, 0x11, 0x08, 0x04,
    0x7F, 0xED, 0x40, 0x0E, 0x9F, 0xE2, 0x01, 0x8B, 0x02, 0xB1, 0x02, 0x5C, 0x00, 0x5C, 0x06, 0x2F, 0xB1, 0x9F, 0xEA,
    0xBF, 0xEA, 0xBF, 0xF6, 0x00, 0x5D, 0x07, 0x7B, 0xF1, 0x03, 0xE8, 0xA7, 0xF5, 0x10, 0x6E, 0xDF, 0xD2, 0x5A, 0x04,
    0xA2, 0x3B, 0xFD, 0x0D, 0xFC, 0x40, 0x30, 0x0E, 0xFC, 0x5C, 0x02, 0x20, 0x0B, 0xC8, 0xBF, 0x0B, 0x03, 0x98, 0x0D,
    0x60, 0x5F, 0x0A, 0x80, 0xD4, 0x03, 0x98, 0xBF, 0x68, 0xFF, 0xDF, 0x03, 0x82, 0x87, 0xD5, 0x4F, 0xBA, 0x01, 0x8C,
    0xD7, 0xF0, 0x88, 0x4B, 0xFE, 0xD4, 0x31, 0xF4, 0x34, 0x08, 0xA0, 0x3A, 0x19, 0xFC, 0xE7, 0xF0, 0x10, 0x01, 0x17,
    0x7C, 0x3A, 0xFD, 0xB8, 0x23, 0x04, 0xBF, 0xB5, 0x1F, 0xF2, 0xFF, 0xE8, 0x93, 0xF7, 0x4C, 0x01, 0xC0, 0x04, 0x13,
    0xBE, 0xD9, 0x00, 0x2B, 0xFE, 0xA2, 0x77, 0xDE, 0xD0, 0x08, 0x7F, 0xD8, 0x4E, 0xFA, 0xBD, 0xFF, 0x70, 0x03, 0x09,
    0xDF, 0x89, 0xBF, 0xFA, 0x00, 0xCA, 0x5F, 0xCD, 0x1F, 0xB5, 0xFD, 0xCD, 0x2F, 0xD1, 0xB0, 0x0D, 0xFF, 0x8E, 0x97,
    0xBF, 0x17, 0xF6, 0x80, 0x55, 0xFD, 0x29, 0xA0, 0x4A, 0x20, 0x01, 0xFE, 0x80, 0x28, 0x00, 0x05, 0xC0, 0xA7, 0xF3,
    0x00, 0x15, 0x9C, 0xCD, 0xE1, 0x8B, 0xC4, 0xEE, 0x2D, 0xE8, 0x5C, 0xD1, 0xF1, 0x28, 0xF9, 0xA2, 0x81, 0x83, 0xDF,
    0xEB, 0x8E, 0x1B, 0x5F, 0xFE, 0x18, 0xF7, 0xD9, 0x21, 0x54, 0x33, 0x1C, 0x5C, 0x10, 0x02, 0x5B,
};
static const uint8_t ex_hase6[138] = {
    0x51, 0x47, 0x0A, 0xE6, 0x82, 0x00, 0x01, 0x00, 0x00, 0x00, 0x22, 0x01, 0x01, 0x00, 0x02, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x38, 0xB2, 0x00, 0xE8, 0x50, 0xE9,
    0xA0, 0x5E, 0x7F, 0xC6, 0x0D, 0x00, 0x31, 0xFF, 0x2E, 0x00, 0x00, 0x5B, 0xFE, 0x50, 0x2C, 0xC0, 0xE1, 0x00,
    0x00, 0x2F, 0x77, 0xE0, 0x0B, 0x20, 0xC6, 0xE5, 0x3F, 0x49, 0x79, 0xF0, 0x10, 0x50, 0x11, 0xF8, 0xCB, 0xEB,
    0x7F, 0x31, 0x04, 0x67, 0xD0, 0x80, 0xF2, 0x05, 0xC0, 0x0E, 0x81, 0xB2, 0x00, 0xE8, 0x50, 0xE9, 0xA0, 0x5E,
    0x7F, 0xC6, 0x0D, 0x00, 0x31, 0xFF, 0x2E, 0x00, 0x00, 0x5B, 0xFE, 0x50, 0x2C, 0xC0, 0xE1, 0x00, 0x00, 0x2F,
    0x77, 0xE0, 0x0B, 0x20, 0xC6, 0xE5, 0x3F, 0x49, 0x79, 0xF0, 0x10, 0x50, 0x11, 0xF8, 0xCB, 0xEB, 0x7F, 0x31,
    0x04, 0x67, 0xD0, 0x80, 0xF2, 0x05, 0xC0, 0x0E, 0x81, 0xC8, 0xC1, 0xAD,
};

static const char gqgsv[] = "$GQGSV,1,1,00,1*65\r\n";

static raw_t* raw;
static rtcm_t* rtcm;

static void reset(void) {
    free_raw(raw);
    free_rtcm(rtcm);
    CHECK(init_raw(raw, STRFMT_QGC), "init_raw");
    CHECK(init_rtcm(rtcm), "init_rtcm");
}
/* feed bytes, return the last non-zero return code (0: none) */
static int feed(const uint8_t* buff, int n) {
    int i, r, ret = 0;

    for (i = 0; i < n; i++) {
        if ((r = input_qgc(raw, rtcm, buff[i]))) {
            ret = r;
        }
    }
    return ret;
}
/* NAV-TIME frame with a given week / time of week (ms) and status */
static void make_navtime(uint8_t* f, int week, uint32_t tow_ms, int status) {
    uint8_t c1 = 0, c2 = 0;
    int i;

    memcpy(f, ex_navtime, sizeof(ex_navtime));
    f[6 + 1] = (uint8_t)status;
    f[6 + 10] = week & 0xFF;
    f[6 + 11] = (week >> 8) & 0xFF;
    for (i = 0; i < 4; i++) {
        f[6 + 12 + i] = (tow_ms >> (8 * i)) & 0xFF;
    }
    for (i = 2; i < (int)sizeof(ex_navtime) - 2; i++) {
        c1 = (uint8_t)(c1 + f[i]);
        c2 = (uint8_t)(c2 + c1);
    }
    f[sizeof(ex_navtime) - 2] = c1;
    f[sizeof(ex_navtime) - 1] = c2;
}

/* QGC frame from a payload: header, payload, checksum; returns the length */
static int make_qgc(uint8_t* f, int grp, int num, const uint8_t* payload, int len) {
    uint8_t c1 = 0, c2 = 0;
    int i;

    f[0] = 0x51;
    f[1] = 0x47;
    f[2] = (uint8_t)grp;
    f[3] = (uint8_t)num;
    f[4] = len & 0xFF;
    f[5] = (len >> 8) & 0xFF;
    memcpy(f + 6, payload, len);
    for (i = 2; i < 6 + len; i++) {
        c1 = (uint8_t)(c1 + f[i]);
        c2 = (uint8_t)(c2 + c1);
    }
    f[6 + len] = c1;
    f[7 + len] = c2;
    return len + 8;
}

/* (1) container ------------------------------------------------------------*/
static void test_container(void) {
    const uint8_t* ex[] = {ex_navtime, ex_pppb2b, ex_qzssl6, ex_hase6};
    const int len[] = {sizeof(ex_navtime), sizeof(ex_pppb2b), sizeof(ex_qzssl6), sizeof(ex_hase6)};
    uint8_t bad[sizeof(ex_pppb2b)];
    int i, n;

    for (i = 0; i < 4; i++) {
        CHECK(qgc_frame_len(ex[i], 3) == 0, "partial header needs more bytes");
        CHECK(qgc_frame_len(ex[i], 6) == len[i], "frame length from header");
        CHECK(qgc_frame_ok(ex[i], len[i]), "spec example checksum");
    }
    memcpy(bad, ex_pppb2b, sizeof(bad));
    bad[40] ^= 0x01;
    CHECK(!qgc_frame_ok(bad, sizeof(bad)), "corrupted checksum rejected");

    /* "QG" of $GQGSV: group 'S' is not a QGC group */
    for (n = 1; n <= 4; n++) {
        if (qgc_frame_len((const uint8_t*)gqgsv + 2, n) < 0) {
            break;
        }
    }
    CHECK(n == 3, "$GQGSV rejected at the group byte");

    /* raw messages must have their fixed payload lengths */
    memcpy(bad, ex_pppb2b, 6);
    bad[4] = 0x56;
    CHECK(qgc_frame_len(bad, 6) < 0, "PPP-B2b with a wrong length rejected");
}
/* (2) spec examples through input_qgc() --------------------------------------*/
static void test_examples(void) {
    uint8_t f[sizeof(ex_qzssl6)];
    const uint8_t* msg;
    gtime_t t;
    has_t* has;
    double tow;
    int week, nbyte = 0;

    reset();
    CHECK(feed(ex_pppb2b, sizeof(ex_pppb2b)) == 0, "PPP-B2b not staged before NAV-TIME");
    CHECK(feed(ex_hase6, sizeof(ex_hase6)) == 0, "HAS not staged before NAV-TIME");

    make_navtime(f, 2393, 567124251, 2); /* 1 s before the example: 1 Hz NAV-TIME */
    feed(f, sizeof(ex_navtime));
    CHECK(feed(ex_navtime, sizeof(ex_navtime)) == 0, "NAV-TIME returns 0");
    tow = time2gpst(raw->time, &week);
    CHECK(week == 2393 && tow == 567125.251, "NAV-TIME week / tow");
    CHECK(timediff(rtcm->time, raw->time) == 0.0, "NAV-TIME also sets rtcm time");

    CHECK(feed(ex_pppb2b, sizeof(ex_pppb2b)) == 14, "PPP-B2b staged");
    CHECK(raw->b2b_prn == 60, "PPP-B2b PRN");
    CHECK(!memcmp(raw->b2b_msg, ex_pppb2b + 6 + 24, 60) && (raw->b2b_msg[60] & 0x03) == 0, "PPP-B2b 486 bits");
    CHECK(timediff(raw->b2b_time, raw->time) == 0.0, "PPP-B2b time from NAV-TIME");

    CHECK(feed(ex_hase6, sizeof(ex_hase6)) == 18, "HAS message staged");
    msg = qgc_has_msg(raw, &nbyte);
    CHECK(msg && nbyte == 106 && !memcmp(msg, ex_hase6 + 6 + 24, 106), "HAS message = 2 pages of 53 bytes");
    CHECK(raw->has_prn == 34, "HAS PRN");
    has = has_new();
    CHECK(has != NULL, "has_new");
    if (has) {
        /* TOH 907 against a NAV-TIME 1925 s past the hour: the latency gate
         * refuses it (the success path is test_has_chain()) */
        CHECK(has_input_msg(has, raw->has_prn, msg, nbyte, raw->has_time) < 0, "spec HAS example refused (latency)");
        CHECK(has_input_msg(has, raw->has_prn, msg, 0, raw->has_time) == 0, "empty HAS message ignored");
        has_free(has);
    }

    CHECK(feed(ex_qzssl6, sizeof(ex_qzssl6)) == 10, "L6 example routes as CLAS");
    CHECK(raw->ephsat == satno(SYS_QZS, 195), "L6 transmitting satellite");
    CHECK(raw->l6tag == 2393 * 604800.0 + 567125.251, "L6 tag from NAV-TIME");

    memcpy(f, ex_qzssl6, sizeof(f));
    f[6 + 6] &= 0xFC; /* RS status 00 */
    f[sizeof(f) - 2] = f[sizeof(f) - 1] = 0;
    {
        uint8_t c1 = 0, c2 = 0;
        int i;
        for (i = 2; i < (int)sizeof(f) - 2; i++) {
            c1 = (uint8_t)(c1 + f[i]);
            c2 = (uint8_t)(c2 + c1);
        }
        f[sizeof(f) - 2] = c1;
        f[sizeof(f) - 1] = c2;
    }
    CHECK(feed(f, sizeof(f)) == -1, "RS-failed L6 frame returns -1");

    /* a NAV-TIME without synchronized time does not move the clock */
    make_navtime(f, 2400, 1000, 1);
    t = raw->time;
    feed(f, sizeof(ex_navtime));
    CHECK(timediff(raw->time, t) == 0.0, "RTC-only NAV-TIME ignored");
    CHECK(feed(ex_pppb2b, sizeof(ex_pppb2b)) == 0, "PPP-B2b not staged after an RTC-only NAV-TIME");
}
/* (2c) L6 tags only when NAV-TIME comes every second or faster ---------------*/
static void test_navtime_rate(void) {
    uint8_t nav[sizeof(ex_navtime)], l6[sizeof(ex_qzssl6)];
    int i, prn, n = (int)sizeof(l6);
    double tag0 = 2393 * 604800.0 + 567125.251;

    reset();
    feed(ex_navtime, sizeof(ex_navtime));
    feed(ex_qzssl6, sizeof(ex_qzssl6));
    CHECK(raw->l6tag == 0.0, "no L6 tag after a single NAV-TIME");

    make_navtime(nav, 2393, 567130251, 2); /* 5 s later */
    feed(nav, sizeof(nav));
    feed(ex_qzssl6, sizeof(ex_qzssl6));
    CHECK(raw->l6tag == 0.0, "no L6 tag at a 5 s NAV-TIME interval");

    make_navtime(nav, 2393, 567131251, 2); /* 1 s later */
    feed(nav, sizeof(nav));
    feed(ex_qzssl6, sizeof(ex_qzssl6));
    CHECK(raw->l6tag == tag0 + 6.0, "L6 tag at a 1 s NAV-TIME interval");
    for (prn = 4; prn <= 7; prn++) { /* ex_qzssl6 is PRN 195, bit 3 */
        uint8_t c1 = 0, c2 = 0;

        memcpy(l6, ex_qzssl6, sizeof(l6));
        l6[6 + 5] = (uint8_t)prn;
        for (i = 2; i < n - 2; i++) {
            c1 = (uint8_t)(c1 + l6[i]);
            c2 = (uint8_t)(c2 + c1);
        }
        l6[n - 2] = c1;
        l6[n - 1] = c2;
        feed(l6, n);
        CHECK(raw->l6tag == tag0 + 6.0, "frames of all satellites in the same second tagged");
    }
    feed(ex_qzssl6, sizeof(ex_qzssl6));
    CHECK(raw->l6tag == 0.0, "no L6 tag once NAV-TIME stops (2nd frame of a satellite)");
}
/* (2b) HAS through the whole chain: QGC frame -> ret 18 -> has_input_msg() -----*/
static void test_has_chain(void) {
    uint8_t pay[24 + 2 * 53], f[8 + sizeof(pay)], nav[sizeof(ex_navtime)];
    uint8_t* m = pay + 24;
    const uint8_t* msg;
    has_t* has;
    int bp = 32, n, nbyte = 0, sat = satno(SYS_GAL, 1);

    /* MT1 of TOH 900, mask + orbit, MID 0, IOD set 5, one Galileo satellite */
    memset(pay, 0, sizeof(pay));
    setbitu(m, 0, 12, 900);
    setbitu(m, 12, 6, 0x30);
    setbitu(m, 27, 5, 5);
    setbitu(m, bp, 4, 1); /* Nsys */
    bp += 4;
    setbitu(m, bp, 4, 2); /* GNSS ID: Galileo */
    bp += 4;
    setbitu(m, bp, 1, 1); /* satellite mask: PRN 1 */
    bp += 40;
    setbitu(m, bp, 1, 1); /* signal mask: signal 0 */
    bp += 16 + 1 + 3 + 6 + 4;
    setbitu(m, bp, 10, 42); /* IODref */
    bp += 10;
    setbitu(m, bp, 13, 100); /* radial */
    pay[0] = 1;              /* MsgVer */
    pay[4] = 1;              /* PRN E01 */
    pay[5] = 1;              /* operational */
    pay[6] = 1;              /* MT1 */
    pay[8] = 2;              /* pages */
    n = make_qgc(f, 0x0A, 0xE6, pay, sizeof(pay));

    reset();
    make_navtime(nav, 2400, (uint32_t)(3600 * 10 + 903) * 1000, 2); /* 3 s after the TOH */
    feed(nav, sizeof(nav));
    CHECK(feed(f, n) == 18, "chain: HAS frame staged");
    msg = qgc_has_msg(raw, &nbyte);
    has = has_new();
    CHECK(has && msg && nbyte == 106, "chain: staged message");
    if (has && msg) {
        CHECK(has_input_msg(has, raw->has_prn, msg, nbyte, raw->has_time) == 10, "chain: MT1 decoded");
        CHECK(sat > 0 && has->ssr[sat - 1].t0[0].time != 0 && has->ssr[sat - 1].iode == 42, "chain: orbit applied");
    }
    has_free(has);
}
/* (3) false syncs ------------------------------------------------------------*/
static void test_false_sync(void) {
    uint8_t buff[1024], bad[sizeof(ex_pppb2b)];
    int n = 0;
    double tow;
    int week;

    reset();
    memcpy(buff + n, gqgsv, strlen(gqgsv));
    n += (int)strlen(gqgsv);
    memcpy(buff + n, ex_navtime, sizeof(ex_navtime));
    n += sizeof(ex_navtime);
    feed(buff, n);
    tow = time2gpst(raw->time, &week);
    CHECK(week == 2393 && tow == 567125.251, "NAV-TIME after $GQGSV decoded");

    memcpy(bad, ex_pppb2b, sizeof(bad));
    bad[50] ^= 0x80;
    CHECK(feed(bad, sizeof(bad)) == -1, "bad checksum returns -1");
    CHECK(feed(ex_pppb2b, sizeof(ex_pppb2b)) == 14, "frame after a bad one decoded");

    buff[0] = 0xD3;
    buff[1] = 0xFF; /* not an RTCM3 header */
    memcpy(buff + 2, ex_pppb2b, sizeof(ex_pppb2b));
    CHECK(feed(buff, 2 + (int)sizeof(ex_pppb2b)) == 14, "frame after a stray 0xD3 decoded");

    buff[0] = 'Q'; /* sync byte right before a real frame */
    memcpy(buff + 1, ex_pppb2b, sizeof(ex_pppb2b));
    CHECK(feed(buff, 1 + (int)sizeof(ex_pppb2b)) == 14, "frame after a lone 'Q' decoded");
}
/* (4) RTCM3 frames in the stream ---------------------------------------------*/
static void test_rtcm3(void) {
    FILE* fp = fopen("../data/rtklib/rcvraw/GMSD7_20121014.rtcm3", "rb");
    uint8_t data[8192], nav[sizeof(ex_navtime)];
    int i, n, len, r, nobs = 0, neph = 0, nsta = 0, week = 0, ephok = 1;
    uint32_t tow_ms = 3600000;

    CHECK(fp != NULL, "open GMSD7_20121014.rtcm3");
    if (!fp) {
        return;
    }
    n = (int)fread(data, 1, sizeof(data), fp);
    fclose(fp);

    reset();
    make_navtime(nav, 1710, tow_ms, 2); /* 2012-10-14 is in GPS week 1710 */
    feed(nav, sizeof(nav));

    for (i = 0; i + 3 <= n; i += len) {
        len = (((data[i + 1] & 3) << 8) | data[i + 2]) + 6;
        if (data[i] != 0xD3 || i + len > n) {
            break;
        }
        r = feed(data + i, len);
        if (r == 1) {
            nobs++;
            CHECK(raw->obs.n > 0 && raw->obs.n == rtcm->obs.n, "observations copied");
            time2gpst(raw->obs.data[0].time, &week);
            /* frames are tagged by NAV-TIME, not by the observation epoch */
            feed(ex_qzssl6, sizeof(ex_qzssl6));
            CHECK(raw->l6tag == 1710 * 604800.0 + tow_ms * 1e-3, "L6 tag from NAV-TIME after an RTCM3 epoch");
        } else if (r == 2) {
            int sat = raw->ephsat, prn;
            neph++;
            if (satsys(sat, &prn) == SYS_GLO) {
                ephok &= raw->nav.geph[prn - 1].sat == sat;
            } else {
                ephok &= raw->nav.eph[sat - 1 + MAXSAT * raw->ephset].sat == sat;
            }
        } else if (r == 5) {
            nsta++;
            CHECK(!strcmp(raw->sta.antdes, rtcm->sta.antdes), "station data copied");
        }
        /* QGC and NMEA between the RTCM3 frames */
        feed((const uint8_t*)gqgsv, (int)strlen(gqgsv));
        tow_ms += 1000;
        make_navtime(nav, 1710, tow_ms, 2);
        feed(nav, sizeof(nav));
    }
    CHECK(nobs >= 1, "RTCM3 observation epoch");
    CHECK(week == 1710, "MSM week from NAV-TIME");
    CHECK(neph >= 2 && ephok, "RTCM3 ephemerides at the rtcm_t index");
    CHECK(nsta >= 1, "RTCM3 1033 station data");
}
/* (5) real LG290P03 frames ---------------------------------------------------*/
static void test_real(void) {
    FILE* fp = fopen("qgc_lg290p.bin", "rb");
    int c, r, n14 = 0, n15 = 0, nerr = 0, n17 = 0, nl6 = 0, tagok = 1, other = 1, timeok = 1;
    double last = 0.0;

    CHECK(fp != NULL, "open qgc_lg290p.bin");
    if (!fp) {
        return;
    }
    reset();
    /* the slice holds no satellite mask, and the decoder rejects the other
     * messages before one: start as after a mask without satellites, so that
     * the messages decode (to no correction) and set their epoch */
    init_mcssr(rtcm, gpst2time(2446, 0.0));
    rtcm->mcssr.tow0 = 0;
    while ((c = fgetc(fp)) != EOF) {
        r = input_qgc(raw, rtcm, (uint8_t)c);
        if (r == 14) {
            n14++;
        } else if (r == 15) {
            /* raw->time is the latest NAV-TIME here (no RTCM3 in the file):
             * the MADOCA SSR epoch must not leak into the RTCM3 week anchor */
            n15++;
            timeok &= timediff(rtcm->time, raw->time) == 0.0;
        } else if (r == -1) {
            /* the other -1s are the MADOCA decoder's PRN lock rejecting the
             * second L6E channel (two PRNs interleaved), as from UBX / SBF */
            if (raw->len == 6 + 274 + 2 && (raw->buff[6 + 6] & 3) != 1 && (raw->buff[6 + 6] & 3) != 2) {
                nerr++;
            } else {
                other &= raw->len == 6 + 274 + 2 && !(raw->buff[6 + 6] & 0x80);
            }
        } else if (r == 17) {
            n17++;
        }
        if (raw->nbyte == 0 && raw->len == 6 + 274 + 2 && r != -1 && raw->l6tag != last) {
            nl6++;
            tagok &= raw->l6tag > last && raw->l6tag == (double)(long)raw->l6tag;
            last = raw->l6tag;
        }
    }
    fclose(fp);
    CHECK(n14 == 48, "48 PPP-B2b messages");
    CHECK(nerr == 30, "30 RS-failed L6 frames");
    CHECK(other, "other -1 only from L6E frames");
    CHECK(n17 == 6, "6 QZNMA frames");
    CHECK(n15 > 0 && timeok, "MADOCA decode keeps rtcm->time at NAV-TIME");
    CHECK(nl6 > 0 && tagok, "L6 tags increase on whole NAV-TIME seconds");
}

int main(void) {
    raw = (raw_t*)calloc(1, sizeof(raw_t));
    rtcm = (rtcm_t*)calloc(1, sizeof(rtcm_t)); /* ~7.5 MB: never on the stack */
    if (!raw || !rtcm || !init_raw(raw, STRFMT_QGC) || !init_rtcm(rtcm)) {
        printf("FAIL: allocation\n");
        return 1;
    }
    test_container();
    test_examples();
    test_navtime_rate();
    test_has_chain();
    test_false_sync();
    test_rtcm3();
    test_real();
    free_raw(raw);
    free_rtcm(rtcm);
    free(raw);
    free(rtcm);
    if (fails) {
        printf("%d check(s) FAILED\n", fails);
        return 1;
    }
    printf("all checks passed\n");
    return 0;
}
