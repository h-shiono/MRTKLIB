/*------------------------------------------------------------------------------
 * unit test : SBF BDSNav satellite numbers and update check (#877)
 *
 * SBF numbers C01-C40 as SVID 141-180 and C41-C63 as SVID 223-245 (mosaic-G5
 * Reference Guide 4.1.9). The IODE of a D1/D2 ephemeris is AODE, an age, so
 * only toe tells if an ephemeris is new.
 *
 * The blocks are built in memory, with only the fields the checks need.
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

#define ID_BDSNAV 4081
#define LEN_BDSNAV 140

static void set_u2(uint8_t* p, unsigned int v) {
    p[0] = (uint8_t)(v & 0xFF);
    p[1] = (uint8_t)(v >> 8);
}

static void set_u4(uint8_t* p, uint32_t v) {
    set_u2(p, v & 0xFFFF);
    set_u2(p + 2, v >> 16);
}

/* header and CRC of the block, then feed it; returns the decoder result */
static int feed(raw_t* raw, rtcm_t* rtcm, uint8_t* blk) {
    int i, ret = 0;
    uint16_t crc;

    blk[0] = 0x24;
    blk[1] = 0x40;
    set_u2(blk + 4, ID_BDSNAV);
    set_u2(blk + 6, LEN_BDSNAV);
    crc = rtk_crc16(blk + 4, LEN_BDSNAV - 4);
    set_u2(blk + 2, crc);
    for (i = 0; i < LEN_BDSNAV; i++) ret = input_sbf(raw, rtcm, blk[i]);
    return ret;
}

/* BDSNav of a satellite with AODE 1 */
static int feed_svid(raw_t* raw, rtcm_t* rtcm, int svid, uint32_t toes) {
    uint8_t blk[LEN_BDSNAV] = {0};

    set_u4(blk + 8, 200000000); /* TOW (ms) */
    set_u2(blk + 12, 2400);     /* WNc */
    blk[14] = (uint8_t)svid;
    blk[21] = 1;                    /* AODE */
    set_u4(blk + 32, toes);         /* t_oc (s) */
    set_u4(blk + 88, toes);         /* t_oe (s) */
    set_u2(blk + 136, 2400 - 1356); /* WN_toc */
    set_u2(blk + 138, 2400 - 1356); /* WN_toe */
    return feed(raw, rtcm, blk);
}

int main(void) {
    raw_t* raw = (raw_t*)calloc(1, sizeof(raw_t));
    rtcm_t* rtcm = (rtcm_t*)calloc(1, sizeof(rtcm_t)); /* ~7.5 MB: heap only */

    if (!raw || !rtcm || !init_raw(raw, STRFMT_SEPT)) {
        printf("FAIL: memory allocation\n");
        return 1;
    }
    static const int svids[] = {141, 180, 223, 245}, prns[] = {1, 40, 41, 63};
    char msg[64];
    int i;

    for (i = 0; i < 4; i++) {
        snprintf(msg, sizeof(msg), "SVID %d decodes as C%02d", svids[i], prns[i]);
        CHECK(feed_svid(raw, rtcm, svids[i], 198000) == 2 && raw->ephsat == satno(SYS_CMP, prns[i]), msg);
    }
    CHECK(feed_svid(raw, rtcm, 181, 198000) == -1, "SVID 181 (QZSS) is refused");
    CHECK(feed_svid(raw, rtcm, 222, 198000) == -1, "SVID 222 (NavIC) is refused");

    CHECK(feed_svid(raw, rtcm, 223, 198000) == 0, "the same ephemeris is not new");
    CHECK(feed_svid(raw, rtcm, 223, 201600) == 2, "a new toe with the same AODE is new");
    CHECK(raw->nav.eph[satno(SYS_CMP, 41) - 1].toes == 201600.0, "the new ephemeris is stored");

    free_raw(raw);
    free(raw);
    free(rtcm);
    printf("%s: %s\n", __FILE__, fails ? "NG" : "OK");
    return fails ? 1 : 0;
}
