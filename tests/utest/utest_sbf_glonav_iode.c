/*------------------------------------------------------------------------------
 * unit test : IODE of an SBF GLONav ephemeris (#875)
 *
 * GLONav (4004) gives tb in minutes, GLORawCA (4026) and the SSR in 15-minute
 * units. The decoder must store the latter: 615 min is IODE 41.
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

#define ID_GLONAV 4004
#define LEN_GLONAV 96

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
    set_u2(blk + 4, ID_GLONAV);
    set_u2(blk + 6, LEN_GLONAV);
    crc = rtk_crc16(blk + 4, LEN_GLONAV - 4);
    set_u2(blk + 2, crc);
    for (i = 0; i < LEN_GLONAV; i++) ret = input_sbf(raw, rtcm, blk[i]);
    return ret;
}

/* GLONav of R01 (SVID 38) with tb in minutes */
static int feed_tb(raw_t* raw, rtcm_t* rtcm, unsigned int tb) {
    uint8_t blk[LEN_GLONAV] = {0};
    uint8_t* p = blk + 8;

    set_u4(p, 200000000);        /* TOW (ms) */
    set_u2(p + 4, 2400);         /* WNc */
    p[6] = 38;                   /* SVID */
    p[7] = 8;                    /* FreqNr: 0 */
    set_u4(p + 68, 200700);      /* t_oe (s) */
    set_u2(p + 72, 2400 % 1024); /* WN_toe */
    set_u2(p + 78, tb);
    return feed(raw, rtcm, blk);
}

int main(void) {
    raw_t* raw = (raw_t*)calloc(1, sizeof(raw_t));
    rtcm_t* rtcm = (rtcm_t*)calloc(1, sizeof(rtcm_t)); /* ~7.5 MB: heap only */

    if (!raw || !rtcm || !init_raw(raw, STRFMT_SEPT)) {
        printf("FAIL: memory allocation\n");
        return 1;
    }
    CHECK(feed_tb(raw, rtcm, 615) == 2, "GLONav decodes");
    CHECK(raw->nav.geph[0].iode == 41, "tb = 615 min is IODE 41");
    CHECK(feed_tb(raw, rtcm, 615) == 0, "the same ephemeris is not new");
    CHECK(feed_tb(raw, rtcm, 645) == 2, "the next ephemeris is new");
    CHECK(raw->nav.geph[0].iode == 43, "tb = 645 min is IODE 43");

    free_raw(raw);
    free(raw);
    free(rtcm);
    printf("%s: %s\n", __FILE__, fails ? "NG" : "OK");
    return fails ? 1 : 0;
}
