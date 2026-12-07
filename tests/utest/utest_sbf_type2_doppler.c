/*------------------------------------------------------------------------------
 * unit test : SBF MeasEpoch Type-2 Doppler without the Type-1 band (#600)
 *
 * A MeasEpoch Type-2 sub-block carries its Doppler as an offset from the
 * Type-1 Doppler, scaled by freq2 / freq1. decode_measepoch() took freq1 from
 * the slot layout, which has no frequency for a band left out of the signal
 * selection: with GPS L1 (the Type-1 band) not selected, every Type-2 Doppler
 * of the satellite was dropped. freq1 now comes from the band of the Type-1
 * signal, whatever the plan.
 *
 * The MeasEpoch of sbfqzs_g5.sbf (a real mosaic-G5 block, see
 * utest_sbf_qzss_svid.c) is decoded twice: by a decoder with the default
 * signal plan, and by one whose plan has GPS L2 + L5 only. Each GPS L2 / L5
 * signal the second decoder stores must carry the Doppler the first one stored
 * for the same satellite and code. L1 codes the decoder keeps in extended
 * slots (1L) have no frequency in that plan and no Doppler, as before.
 *
 * Explicit CHECK macro (not assert) so it is robust under -DNDEBUG.
 *-----------------------------------------------------------------------------*/
#include <math.h>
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
        } else {                         \
            printf("ok  : %s\n", (msg)); \
        }                                \
    } while (0)

#define ID_MEASEPOCH 4027
#define NSLOT (NFREQ + NEXOBS)

static rtcm_t* rtcm; /* ~7.5 MB: heap only */

static long read_file(const char* file, uint8_t** buf) {
    FILE* fp = fopen(file, "rb");
    long len;

    *buf = NULL;
    if (!fp) return 0;
    fseek(fp, 0, SEEK_END);
    len = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    if (len <= 0 || !(*buf = (uint8_t*)malloc(len)) || fread(*buf, 1, len, fp) != (size_t)len) {
        free(*buf);
        *buf = NULL;
        len = 0;
    }
    fclose(fp);
    return len;
}

static int blk_id(const uint8_t* blk) { return (blk[4] | blk[5] << 8) & 0x1FFF; }
static int blk_len(const uint8_t* blk) { return blk[6] | blk[7] << 8; }

/* decode one MeasEpoch with the given plan (NULL: default) into obs */
static int decode(const uint8_t* blk, const mrtk_sigplan_t* plan, obs_t* obs) {
    raw_t* raw = (raw_t*)calloc(1, sizeof(raw_t));
    int i, ret = 0;

    if (!raw || !init_raw(raw, STRFMT_SEPT)) {
        free(raw);
        return 0;
    }
    if (plan) raw->nav.sigplan = *plan;
    for (i = 0; i < blk_len(blk); i++) ret = input_sbf(raw, rtcm, blk[i]);
    if (ret == 1) {
        obs->n = raw->obs.n;
        memcpy(obs->data, raw->obs.data, sizeof(obsd_t) * raw->obs.n);
    }
    free_raw(raw);
    free(raw);
    return ret;
}

/* Doppler of a satellite / code in obs (NAN: not stored) */
static double dop(const obs_t* obs, int sat, uint8_t code) {
    int i, j;
    for (i = 0; i < obs->n; i++) {
        if (obs->data[i].sat != sat) continue;
        for (j = 0; j < NSLOT; j++) {
            if (obs->data[i].code[j] == code && obs->data[i].P[j] != 0.0) return obs->data[i].D[j];
        }
    }
    return NAN;
}

int main(void) {
    static const int fn_l2l5[MAXFREQ] = {2, 5, 0, 0, 0, 0, 0};
    static obsd_t data_def[MAXOBS], data_sel[MAXOBS];
    obs_t def = {0, MAXOBS, data_def}, sel = {0, MAXOBS, data_sel};
    mrtk_sigplan_t plan;
    uint8_t *buf, *blk = NULL;
    long len = read_file("sbfqzs_g5.sbf", &buf), j;
    int i, k, n = 0, nok = 0;
    double d;
    char msg[96];

    if (!(rtcm = (rtcm_t*)calloc(1, sizeof(rtcm_t))) || !init_rtcm(rtcm)) {
        printf("FAIL: rtcm_t setup\n");
        return 1;
    }
    for (j = 0; buf && j + 8 <= len && !blk; j += blk_len(buf + j)) {
        if (blk_len(buf + j) < 8) break;
        if (blk_id(buf + j) == ID_MEASEPOCH) blk = buf + j;
    }
    CHECK(blk != NULL, "read the MeasEpoch of sbfqzs_g5.sbf");

    mrtk_sigplan_default(&plan);
    set_obsdef(&plan, SYS_GPS, fn_l2l5);
    CHECK(blk && decode(blk, NULL, &def) == 1, "decoded with the default plan");
    CHECK(blk && decode(blk, &plan, &sel) == 1, "decoded with the GPS L2 + L5 plan");

    for (i = 0; i < sel.n; i++) {
        if (satsys(sel.data[i].sat, NULL) != SYS_GPS) continue;
        for (k = 0; k < NSLOT; k++) {
            if (!sel.data[i].code[k] || sel.data[i].P[k] == 0.0) continue;
            if (freq_num2freq_idx(SYS_GPS, code2freq_num(sel.data[i].code[k]), &plan) < 0) continue;
            d = dop(&def, sel.data[i].sat, sel.data[i].code[k]);
            if (isnan(d) || d == 0.0) continue;
            n++;
            nok += sel.data[i].D[k] == (float)d;
        }
    }
    snprintf(msg, sizeof(msg), "GPS L2 / L5 signals stored without the L1 band: %d", n);
    CHECK(n > 0, msg);
    snprintf(msg, sizeof(msg), "their Doppler equals the default-plan Doppler (%d / %d)", nok, n);
    CHECK(n > 0 && nok == n, msg);

    free(buf);
    free_rtcm(rtcm);
    free(rtcm);
    if (fails) {
        printf("\n%d check(s) FAILED\n", fails);
        return 1;
    }
    printf("\nall SBF Type-2 Doppler checks passed\n");
    return 0;
}
