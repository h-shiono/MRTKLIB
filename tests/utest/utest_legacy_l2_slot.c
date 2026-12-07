/*------------------------------------------------------------------------------
 * unit test : RTCM3 1004 / 1012 place L2 at the slot of its band (#649)
 *
 * A GPS 1004 epoch (L1C + L2W) and a GLONASS 1012 epoch (L1C + L2P) are
 * encoded from obs in the default layout and decoded by an rtcm_t under three
 * signal plans:
 *   default      L1 in slot 0, L2 in slot 1
 *   L2 moved     GPS L1/L5/L2, GLONASS G1/-/G2: L2 in slot 2, slot 1 empty
 *   L2 dropped   GPS L1/L5, GLONASS G1: no L2 anywhere
 * Each observation must land in the slot of its band with its pseudorange and
 * a carrier phase scaled by the frequency of its band.
 *
 * A synthetic Hemisphere / Crescent bin 76 frame (GPS L1 C/A + L2P) is
 * decoded under the same three plans: the default-plan observations must
 * appear unchanged in the slot of their band.
 *
 * The decoders used to write L2 into slot 1 whatever the plan, where it stood
 * in the L5 slot (and was dropped downstream because the band had no
 * frequency there): P-20 in docs/dev/pitfalls-public.md.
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

#define TOL_P 0.011 /* 1004/1012 pseudorange 0.02 m resolution */
#define TOL_L 0.01  /* cycles: phase-pseudorange 0.5 mm resolution */
#define NSLOT (NFREQ + NEXOBS)
#define FCN 3 /* GLONASS frequency channel of the test satellite */
_Static_assert(NFREQ >= 3, "utest_legacy_l2_slot moves L2 to slot 2");

enum { PLAN_DEFAULT, PLAN_MOVED, PLAN_DROPPED };

typedef struct {
    int sys, prn, type;
    uint8_t codes[2];
    double P[2];
} case_t;

static const case_t cases[] = {
    {SYS_GPS, 5, 1004, {CODE_L1C, CODE_L2W}, {22000000.000, 22000004.240}},
    {SYS_GLO, 7, 1012, {CODE_L1C, CODE_L2P}, {21000000.000, 21000003.180}},
};

static double band_freq(int sys, uint8_t code) { return code2freq(sys, code, sys == SYS_GLO ? FCN : 0, NULL); }

static void set_plan(mrtk_sigplan_t* plan, int which) {
    static const int gps_moved[MAXFREQ] = {1, 5, 2, 0, 0, 0, 0};
    static const int glo_moved[MAXFREQ] = {1, 0, 2, 0, 0, 0, 0};
    static const int gps_dropped[MAXFREQ] = {1, 5, 0, 0, 0, 0, 0};
    static const int glo_dropped[MAXFREQ] = {1, 0, 0, 0, 0, 0, 0};

    mrtk_sigplan_default(plan);
    if (which == PLAN_MOVED) {
        set_obsdef(plan, SYS_GPS, gps_moved);
        set_obsdef(plan, SYS_GLO, glo_moved);
    } else if (which == PLAN_DROPPED) {
        set_obsdef(plan, SYS_GPS, gps_dropped);
        set_obsdef(plan, SYS_GLO, glo_dropped);
    }
}

static const obsd_t* find_sat(const obs_t* obs, int sat) {
    int i;
    for (i = 0; i < obs->n; i++) {
        if (obs->data[i].sat == sat) {
            return &obs->data[i];
        }
    }
    return NULL;
}

/* encode case c from obs in the default layout, decode under plan `which`,
 * want[] = expected slot of L1 / L2 (-1: dropped) */
static void run(const case_t* c, int which, const int* want, const char* label) {
    rtcm_t* enc = (rtcm_t*)calloc(1, sizeof(rtcm_t)); /* never stack-allocate rtcm_t (~7.5 MB) */
    rtcm_t* dec = (rtcm_t*)calloc(1, sizeof(rtcm_t));
    double ep[] = {2026, 12, 6, 12, 0, 0.0};
    gtime_t t0 = epoch2time(ep);
    const obsd_t* d;
    obsd_t* e;
    char msg[160];
    int i, k, ret = 0, sat = satno(c->sys, c->prn), nonempty;

    printf("--- %d %s\n", c->type, label);
    if (!enc || !dec || init_rtcm(enc) != 1 || init_rtcm(dec) != 1) {
        printf("FAIL: rtcm_t setup\n");
        fails++;
        free(enc);
        free(dec);
        return;
    }
    enc->time = t0;
    enc->staid = 1;
    enc->obs.n = 1;
    enc->nav.glo_fcn[c->prn - 1] = FCN + 8; /* fcn+8 */
    e = &enc->obs.data[0];
    e->time = t0;
    e->sat = (uint8_t)sat;
    for (i = 0; i < 2; i++) {
        e->code[i] = c->codes[i];
        e->P[i] = c->P[i];
        e->L[i] = c->P[i] * band_freq(c->sys, c->codes[i]) / CLIGHT - 3.25;
        e->SNR[i] = (uint16_t)(40.0 / SNR_UNIT + 0.5);
    }
    snprintf(msg, sizeof(msg), "gen_rtcm3 type %d succeeds", c->type);
    CHECK(gen_rtcm3(enc, c->type, 0, 0) == 1, msg);

    /* the decoder places observations by the signal plan of its own nav (#600) */
    set_plan(&dec->nav.sigplan, which);
    dec->time = t0;
    for (i = 0; i < enc->nbyte; i++) {
        ret = input_rtcm3(dec, enc->buff[i]);
    }
    CHECK(ret == 1, "final byte completes the obs message (ret==1)");
    d = find_sat(&dec->obs, sat);
    CHECK(d != NULL, "satellite present in decoded epoch");

    for (i = 0; d && i < 2; i++) {
        k = want[i];
        if (k < 0) {
            continue;
        }
        snprintf(msg, sizeof(msg), "%s in slot %d (code there %s)", code2obs(c->codes[i]), k, code2obs(d->code[k]));
        CHECK(d->code[k] == c->codes[i], msg);
        snprintf(msg, sizeof(msg), "%s P round-trips (|dP|=%.3f m)", code2obs(c->codes[i]), fabs(d->P[k] - c->P[i]));
        CHECK(fabs(d->P[k] - c->P[i]) < TOL_P, msg);
        snprintf(msg, sizeof(msg), "%s L round-trips at its band frequency (|dL|=%.4f cyc)", code2obs(c->codes[i]),
                 fabs(d->L[k] - e->L[i]));
        CHECK(fabs(d->L[k] - e->L[i]) < TOL_L, msg);
    }
    /* every slot not expected to hold an observation is empty */
    for (k = 0; d && k < NSLOT; k++) {
        if (k == want[0] || k == want[1]) {
            continue;
        }
        nonempty = d->code[k] || d->P[k] != 0.0 || d->L[k] != 0.0 || d->SNR[k];
        snprintf(msg, sizeof(msg), "slot %d empty (code %s P %.3f L %.3f)", k, code2obs(d->code[k]), d->P[k], d->L[k]);
        CHECK(!nonempty, msg);
    }
    free_rtcm(enc);
    free_rtcm(dec);
    free(enc);
    free(dec);
}

/* Crescent bin 76 frame: "$BIN", type, payload length, payload, checksum, CRLF */
#define CRES_PAYLOAD 448
#define CRES_LEN (CRES_PAYLOAD + 12)

static void put_u4(uint8_t* p, uint32_t v) { memcpy(p, &v, 4); } /* little-endian host, as the decoder reads */
static void put_u2(uint8_t* p, uint16_t v) { memcpy(p, &v, 2); }

static void cres_frame(uint8_t* buff) {
    uint8_t* p = buff + 8;
    double tow = 302400.0;
    uint16_t week = 2447, sum = 0;
    uint32_t pr1msb = 21000000 / 256; /* upper 19 bits of the L1 C/A pseudorange in units of 256 m */
    int i;

    memset(buff, 0, CRES_LEN);
    memcpy(buff, "$BIN", 4);
    put_u2(buff + 4, 76);
    put_u2(buff + 6, CRES_PAYLOAD);
    memcpy(p, &tow, 8);
    put_u2(p + 8, week);
    p += 16;
    /* satellite 0: G05, L1 C/A in L1CASatObs[0], L2P in L2PSatObs[0] */
    put_u4(p + 324, 5u | (pr1msb << 13));
    put_u4(p + 144, 0x00000300u); /* SNR count, no slip */
    put_u4(p + 148, 0x00000400u); /* doppler */
    put_u4(p + 152, 0x12340040u); /* phase bits | pseudorange fraction (0.25 m) */
    put_u4(p + 0, 0x00000200u);
    put_u4(p + 4, 0x00000400u);
    put_u4(p + 8, 0x567804C0u); /* pseudorange fraction 4.75 m */
    for (i = 8; i < CRES_LEN - 4; i++) {
        sum += buff[i];
    }
    buff[CRES_LEN - 4] = (uint8_t)(sum & 0xFF);
    buff[CRES_LEN - 3] = (uint8_t)(sum >> 8);
    buff[CRES_LEN - 2] = 0x0D;
    buff[CRES_LEN - 1] = 0x0A;
}

/* decode the frame under plan `which` into *out (the G05 record) */
static int cres_decode(int which, obsd_t* out) {
    raw_t* raw = (raw_t*)calloc(1, sizeof(raw_t));
    uint8_t buff[CRES_LEN];
    const obsd_t* d;
    int i, ret = 0;

    if (!raw || !init_raw(raw, STRFMT_CRES)) {
        free(raw);
        return 0;
    }
    set_plan(&raw->nav.sigplan, which);
    cres_frame(buff);
    for (i = 0; i < CRES_LEN; i++) {
        ret = input_cres(raw, buff[i]);
    }
    if (ret == 1 && (d = find_sat(&raw->obs, satno(SYS_GPS, 5)))) {
        *out = *d;
    } else {
        ret = 0;
    }
    free_raw(raw);
    free(raw);
    return ret == 1;
}

static void run_cres(void) {
    static const int want[3][2] = {{0, 1}, {0, 2}, {0, -1}};
    static const char* label[3] = {"default", "L2 moved", "L2 dropped"};
    obsd_t ref = {0}, d = {0};
    char msg[160];
    int w, j, k, f;

    printf("--- crescent bin 76\n");
    CHECK(cres_decode(PLAN_DEFAULT, &ref), "bin 76 decodes G05 under the default plan");
    CHECK(ref.code[0] == CODE_L1C && ref.code[1] == CODE_L2P && ref.P[0] != 0.0 && ref.P[1] != 0.0,
          "default plan: L1C in slot 0 and L2P in slot 1");
    for (w = PLAN_MOVED; w <= PLAN_DROPPED; w++) {
        snprintf(msg, sizeof(msg), "bin 76 decodes G05 (%s)", label[w]);
        CHECK(cres_decode(w, &d), msg);
        for (k = 0; k < NFREQ; k++) {
            for (f = -1, j = 0; j < 2; j++) {
                if (want[w][j] == k) {
                    f = j;
                }
            }
            if (f >= 0) {
                snprintf(msg, sizeof(msg), "%s: slot %d holds %s as decoded under the default plan", label[w], k,
                         code2obs(ref.code[f]));
                CHECK(d.code[k] == ref.code[f] && d.P[k] == ref.P[f] && d.L[k] == ref.L[f] && d.SNR[k] == ref.SNR[f],
                      msg);
            } else {
                snprintf(msg, sizeof(msg), "%s: slot %d empty (code %s)", label[w], k, code2obs(d.code[k]));
                CHECK(!d.code[k] && d.P[k] == 0.0 && d.L[k] == 0.0, msg);
            }
        }
    }
}

int main(void) {
    static const int want_default[2] = {0, 1};
    static const int want_moved[2] = {0, 2};
    static const int want_dropped[2] = {0, -1};
    size_t i;

    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        run(&cases[i], PLAN_DEFAULT, want_default, "default plan: L2 in slot 1");
        run(&cases[i], PLAN_MOVED, want_moved, "L2 moved to slot 2: slot 1 empty");
        run(&cases[i], PLAN_DROPPED, want_dropped, "L2 not in the plan: dropped");
    }
    run_cres();
    if (fails) {
        printf("utest_legacy_l2_slot: %d check(s) FAILED\n", fails);
        return 1;
    }
    printf("utest_legacy_l2_slot: all checks passed\n");
    return 0;
}
