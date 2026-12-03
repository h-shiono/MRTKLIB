/*------------------------------------------------------------------------------
 * unit test : GLONASS L2 code in slot 1 follows the code priority (#665)
 *
 * The SBF, NovAtel and Javad decoders put GLONASS L2P in slot 1 and L2C/A in
 * an extended slot, while the RINEX reader, RTCM3 MSM and BINEX take L2C/A
 * first (signal priority table). Without [positioning].signals the same
 * receiver data thus used L2P in `mrtk run` and L2C/A in `mrtk post`. The
 * decoders now call mrtk_obs_selcode() per epoch: L2C/A takes slot 1, L2P
 * when the satellite has no L2C/A, and -RL2P keeps the legacy L2P.
 *
 * Part 1 decodes the MeasEpoch of sbfqzs_g5.sbf (a real mosaic-G5 block, GLO
 * L2C/A and L2P) with no option, -RL2P and -RL2C, and one of sbfglo_mcla.sbf
 * (a mosaic-CLAS MeasEpoch of MCLA286a, GLO L2C/A only), where the legacy
 * placement left slot 1 empty (GLONASS single-frequency in `mrtk run`). Part 2 drives the helper
 * with synthetic records: L2P alone moves into an empty slot 1, the values
 * move with their code, other systems are untouched. Part 3 runs a sequence
 * of epochs in which L2C/A disappears and returns: a slot whose code changed
 * gets LLI_SLIP, so slot-keyed state downstream (RTCM3 encoder phase offset
 * and lock time, mrtk convert slip cache) restarts. Part 4 drives
 * mrtk_raw_selglol2() as the NovAtel / Javad decoders do: a GLONASS L2 code
 * listed in [positioning].signals wins over the receiver option.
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

/* decode one MeasEpoch with a receiver option into obs */
static int decode(const uint8_t* blk, const char* opt, obs_t* obs) {
    raw_t* raw = (raw_t*)calloc(1, sizeof(raw_t));
    int i, ret = 0;

    if (!raw || !init_raw(raw, STRFMT_SEPT)) {
        free(raw);
        return 0;
    }
    strcpy(raw->opt, opt);
    for (i = 0; i < blk_len(blk); i++) ret = input_sbf(raw, rtcm, blk[i]);
    if (ret == 1) {
        obs->n = raw->obs.n;
        memcpy(obs->data, raw->obs.data, sizeof(obsd_t) * raw->obs.n);
    }
    free_raw(raw);
    free(raw);
    return ret;
}

/* slot holding a code (-1: none) */
static int slot_of(const obsd_t* d, uint8_t code) {
    int k;
    for (k = 0; k < NSLOT; k++) {
        if (d->code[k] == code) return k;
    }
    return -1;
}

/* pseudorange of a satellite / code in obs (0: not stored) */
static double pr(const obs_t* obs, int sat, uint8_t code) {
    int i, k;
    for (i = 0; i < obs->n; i++) {
        if (obs->data[i].sat != sat) continue;
        if ((k = slot_of(obs->data + i, code)) >= 0) return obs->data[i].P[k];
    }
    return 0.0;
}

static void part1(void) {
    static obsd_t d_def[MAXOBS], d_p[MAXOBS], d_c[MAXOBS];
    obs_t def = {0, MAXOBS, d_def}, legacy = {0, MAXOBS, d_p}, conly = {0, MAXOBS, d_c};
    uint8_t *buf, *blk = NULL;
    long len = read_file("sbfqzs_g5.sbf", &buf), j;
    int i, nglo = 0, nboth = 0, ok_def = 0, ok_p = 0, ok_c = 0, ok_val = 0;
    char msg[128];

    for (j = 0; buf && j + 8 <= len && !blk; j += blk_len(buf + j)) {
        if (blk_len(buf + j) < 8) break;
        if (blk_id(buf + j) == ID_MEASEPOCH) blk = buf + j;
    }
    CHECK(blk != NULL, "read the MeasEpoch of sbfqzs_g5.sbf");
    CHECK(blk && decode(blk, "", &def) == 1, "decoded with no option");
    CHECK(blk && decode(blk, "-RL2P", &legacy) == 1, "decoded with -RL2P");
    CHECK(blk && decode(blk, "-RL2C", &conly) == 1, "decoded with -RL2C");

    for (i = 0; i < def.n; i++) {
        const obsd_t* d = def.data + i;
        int sat = d->sat, both;
        if (satsys(sat, NULL) != SYS_GLO) continue;
        nglo++;
        both = pr(&legacy, sat, CODE_L2C) != 0.0 && pr(&legacy, sat, CODE_L2P) != 0.0;
        nboth += both;
        /* default: L2C/A in slot 1, else L2P */
        if (slot_of(d, CODE_L2C) == 1 || (slot_of(d, CODE_L2C) < 0 && slot_of(d, CODE_L2P) == 1)) ok_def++;
        /* values move with their code */
        if (pr(&def, sat, CODE_L2C) == pr(&legacy, sat, CODE_L2C) &&
            pr(&def, sat, CODE_L2P) == pr(&legacy, sat, CODE_L2P)) {
            ok_val++;
        }
        for (j = 0; j < legacy.n; j++) {
            if (legacy.data[j].sat != sat) continue;
            if (slot_of(legacy.data + j, CODE_L2P) == 1 || slot_of(legacy.data + j, CODE_L2P) < 0) ok_p++;
        }
        for (j = 0; j < conly.n; j++) {
            if (conly.data[j].sat != sat) continue;
            if (slot_of(conly.data + j, CODE_L2P) < 0) ok_c++;
        }
    }
    snprintf(msg, sizeof(msg), "GLONASS satellites in the epoch: %d, with L2C/A and L2P: %d", nglo, nboth);
    CHECK(nglo > 0 && nboth > 0, msg);
    snprintf(msg, sizeof(msg), "default: slot 1 holds L2C/A, or L2P without L2C/A (%d / %d)", ok_def, nglo);
    CHECK(ok_def == nglo, msg);
    snprintf(msg, sizeof(msg), "default: P of 2C / 2P equal to the -RL2P decode (%d / %d)", ok_val, nglo);
    CHECK(ok_val == nglo, msg);
    snprintf(msg, sizeof(msg), "-RL2P: slot 1 holds L2P where tracked (%d / %d)", ok_p, nglo);
    CHECK(ok_p == nglo, msg);
    snprintf(msg, sizeof(msg), "-RL2C: no L2P stored (%d / %d)", ok_c, nglo);
    CHECK(ok_c == nglo, msg);
    free(buf);
}

/* mosaic-CLAS outputs GLONASS L2C/A only: legacy slot 1 stayed empty */
static void part1b(void) {
    static obsd_t d_def[MAXOBS], d_p[MAXOBS];
    obs_t def = {0, MAXOBS, d_def}, legacy = {0, MAXOBS, d_p};
    uint8_t* blk;
    long len = read_file("sbfglo_mcla.sbf", &blk);
    int i, nglo = 0, ok_def = 0, ok_p = 0;
    char msg[128];

    CHECK(len > 8 && blk_id(blk) == ID_MEASEPOCH, "read the MeasEpoch of sbfglo_mcla.sbf");
    CHECK(len > 8 && decode(blk, "", &def) == 1, "decoded with no option");
    CHECK(len > 8 && decode(blk, "-RL2P", &legacy) == 1, "decoded with -RL2P");

    for (i = 0; i < def.n; i++) {
        if (satsys(def.data[i].sat, NULL) != SYS_GLO || slot_of(def.data + i, CODE_L2C) < 0) continue;
        nglo++;
        ok_def += slot_of(def.data + i, CODE_L2C) == 1 && slot_of(def.data + i, CODE_L2P) < 0;
    }
    for (i = 0; i < legacy.n; i++) {
        if (satsys(legacy.data[i].sat, NULL) != SYS_GLO || slot_of(legacy.data + i, CODE_L2C) < 0) continue;
        ok_p += legacy.data[i].code[1] == CODE_NONE;
    }
    snprintf(msg, sizeof(msg), "GLONASS satellites with L2C/A (no L2P tracked): %d", nglo);
    CHECK(nglo > 0, msg);
    snprintf(msg, sizeof(msg), "default: L2C/A in slot 1 (%d / %d)", ok_def, nglo);
    CHECK(ok_def == nglo, msg);
    snprintf(msg, sizeof(msg), "-RL2P (legacy): slot 1 empty, GLONASS single-frequency (%d / %d)", ok_p, nglo);
    CHECK(ok_p == nglo, msg);
    free(blk);
}

static void part2(void) {
    obsd_t d[3];
    int glo = satno(SYS_GLO, 5), gps = satno(SYS_GPS, 5);

    memset(d, 0, sizeof(d));
    /* 0: GLO L2P only, in its extended slot (legacy placement) */
    d[0].sat = glo;
    d[0].code[0] = CODE_L1C, d[0].P[0] = 1.0;
    d[0].code[NFREQ + 2] = CODE_L2P, d[0].P[NFREQ + 2] = 2.0, d[0].L[NFREQ + 2] = 3.0;
    d[0].D[NFREQ + 2] = 4.0f, d[0].SNR[NFREQ + 2] = 5, d[0].LLI[NFREQ + 2] = 1;
    /* 1: GLO L2P in slot 1, L2C/A in an extended slot */
    d[1].sat = glo;
    d[1].code[1] = CODE_L2P, d[1].P[1] = 10.0;
    d[1].code[NFREQ + 1] = CODE_L2C, d[1].P[NFREQ + 1] = 20.0, d[1].LLI[NFREQ + 1] = 2;
    /* 2: GPS L2W in slot 1, L2L in an extended slot: not GLONASS, untouched */
    d[2].sat = gps;
    d[2].code[1] = CODE_L2W, d[2].P[1] = 30.0;
    d[2].code[NFREQ + 1] = CODE_L2L, d[2].P[NFREQ + 1] = 40.0;

    mrtk_obs_selcode(d, 3, SYS_GLO, 1, "", NULL, NULL);
    CHECK(d[0].code[1] == CODE_L2P && d[0].code[NFREQ + 2] == CODE_NONE, "L2P alone moves into the empty slot 1");
    CHECK(d[0].P[1] == 2.0 && d[0].L[1] == 3.0 && d[0].D[1] == 4.0f && d[0].SNR[1] == 5 && d[0].LLI[1] == 1,
          "its P / L / D / SNR / LLI move with it");
    CHECK(d[0].code[0] == CODE_L1C && d[0].P[0] == 1.0, "slot 0 untouched");
    CHECK(d[1].code[1] == CODE_L2C && d[1].P[1] == 20.0 && d[1].LLI[1] == 2, "L2C/A swapped into slot 1");
    CHECK(d[1].code[NFREQ + 1] == CODE_L2P && d[1].P[NFREQ + 1] == 10.0, "L2P swapped into the extended slot");
    CHECK(d[2].code[1] == CODE_L2W && d[2].P[1] == 30.0, "GPS untouched");

    mrtk_obs_selcode(d, 3, SYS_GLO, 1, "-RL2P", NULL, NULL);
    CHECK(d[1].code[1] == CODE_L2P && d[1].P[1] == 10.0, "-RL2P: L2P back in slot 1");
    CHECK(d[0].code[1] == CODE_L2P, "-RL2P: lone L2P stays in slot 1");
}

/* one GLONASS record in the legacy placement: L2P in slot 1, L2C/A extended */
static void legacy_rec(obsd_t* d, int sat, int has_c, int has_p) {
    memset(d, 0, sizeof(*d));
    d->sat = sat;
    d->code[0] = CODE_L1C, d->P[0] = 1.0, d->L[0] = 1.0;
    if (has_p) d->code[1] = CODE_L2P, d->P[1] = 2.0, d->L[1] = 2.0;
    if (has_c) d->code[NFREQ + 1] = CODE_L2C, d->P[NFREQ + 1] = 3.0, d->L[NFREQ + 1] = 3.0;
}

/* a code change in a slot between epochs is flagged LLI_SLIP */
static void part3(void) {
    static uint8_t prev[MAXSAT][NFREQ + NEXOBS];
    obsd_t d;
    int sat = satno(SYS_GLO, 7);

    legacy_rec(&d, sat, 1, 1); /* epoch 1: L2C/A + L2P */
    mrtk_obs_selcode(&d, 1, SYS_GLO, 1, "", NULL, prev);
    CHECK(d.code[1] == CODE_L2C && !(d.LLI[1] & LLI_SLIP), "epoch 1: L2C/A in slot 1, no slip (first epoch)");
    legacy_rec(&d, sat, 1, 1); /* epoch 2: same */
    mrtk_obs_selcode(&d, 1, SYS_GLO, 1, "", NULL, prev);
    CHECK(!(d.LLI[1] & LLI_SLIP) && !(d.LLI[NFREQ + 1] & LLI_SLIP), "epoch 2: same codes, no slip");
    legacy_rec(&d, sat, 0, 1); /* epoch 3: L2C/A lost */
    mrtk_obs_selcode(&d, 1, SYS_GLO, 1, "", NULL, prev);
    CHECK(d.code[1] == CODE_L2P && (d.LLI[1] & LLI_SLIP), "epoch 3: L2P takes slot 1 with LLI_SLIP");
    CHECK(!(d.LLI[0] & LLI_SLIP), "epoch 3: slot 0 not flagged");
    legacy_rec(&d, sat, 0, 1); /* epoch 4: L2P only again */
    mrtk_obs_selcode(&d, 1, SYS_GLO, 1, "", NULL, prev);
    CHECK(d.code[1] == CODE_L2P && !(d.LLI[1] & LLI_SLIP), "epoch 4: L2P stays, no slip");
    legacy_rec(&d, sat, 1, 1); /* epoch 5: L2C/A back */
    mrtk_obs_selcode(&d, 1, SYS_GLO, 1, "", NULL, prev);
    CHECK(d.code[1] == CODE_L2C && (d.LLI[1] & LLI_SLIP), "epoch 5: L2C/A back in slot 1 with LLI_SLIP");
    /* L2P held the extended slot in epochs 1-2 as well: same signal there, no slip */
    CHECK(d.code[NFREQ + 1] == CODE_L2P && !(d.LLI[NFREQ + 1] & LLI_SLIP),
          "epoch 5: L2P back in the extended slot it held before, no slip");
}

/* mrtk_raw_selglol2(): the GLONASS L2 code of [positioning].signals wins
 * over the receiver option (the NovAtel / Javad path: their decoders do not
 * filter by signals) */
static void part4(void) {
    raw_t* raw = (raw_t*)calloc(1, sizeof(raw_t));
    int sat = satno(SYS_GLO, 9);

    if (!raw || !init_raw(raw, STRFMT_OEM4)) {
        CHECK(0, "raw_t setup");
        free(raw);
        return;
    }
    raw->obs.n = 1;
    legacy_rec(raw->obs.data, sat, 1, 1);
    mrtk_raw_selglol2(raw);
    CHECK(raw->obs.data[0].code[1] == CODE_L2C, "no signals: L2C/A in slot 1");

    raw->sigcfg_set = 1;
    raw->sigcfg[1].nsig = 2;
    raw->sigcfg[1].sig[0].band = MRTK_BAND_GLO_G1, raw->sigcfg[1].sig[0].preferred_code = CODE_L1C;
    raw->sigcfg[1].sig[1].band = MRTK_BAND_GLO_G2, raw->sigcfg[1].sig[1].preferred_code = CODE_L2P;
    legacy_rec(raw->obs.data, sat, 1, 1);
    mrtk_raw_selglol2(raw);
    CHECK(raw->obs.data[0].code[1] == CODE_L2P, "signals R2P: L2P stays in slot 1");
    CHECK(mrtk_raw_glol2code(raw) == CODE_L2P, "mrtk_raw_glol2code(): R2P (the NovAtel / Javad -RL2C filter yields)");
    strcpy(raw->opt, "-RL2C");
    legacy_rec(raw->obs.data, sat, 1, 1);
    mrtk_raw_selglol2(raw);
    CHECK(raw->obs.data[0].code[1] == CODE_L2P, "signals R2P over -RL2C: L2P stays in slot 1");

    raw->sigcfg[1].sig[1].preferred_code = CODE_L2C;
    strcpy(raw->opt, "-RL2P");
    legacy_rec(raw->obs.data, sat, 1, 1);
    mrtk_raw_selglol2(raw);
    CHECK(raw->obs.data[0].code[1] == CODE_L2C, "signals R2C over -RL2P: L2C/A in slot 1");
    free_raw(raw);
    free(raw);
}

int main(void) {
    if (!(rtcm = (rtcm_t*)calloc(1, sizeof(rtcm_t))) || !init_rtcm(rtcm)) {
        printf("FAIL: rtcm_t setup\n");
        return 1;
    }
    part1();
    part1b();
    part2();
    part3();
    part4();
    free_rtcm(rtcm);
    free(rtcm);
    if (fails) {
        printf("\n%d check(s) FAILED\n", fails);
        return 1;
    }
    printf("\nall GLONASS L2 priority checks passed\n");
    return 0;
}
