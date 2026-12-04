/*------------------------------------------------------------------------------
 * unit test : CLAS network 14 troposphere/STEC (#298)
 *
 * IS-QZSS-L6-001 to -003 defined compact networks 1-19; -004 (2021-07) deleted
 * 13 and above. L6 data of 2019 still carries ST9 of networks 14-19 (one grid
 * point, no satellite, invalid troposphere). The bank rows (LatestTrop,
 * TropBank) are sized CLAS_MAX_NETWORK = 13, for networks 1-12. The valid
 * values sent here for network 14 are synthetic: they reach every array.
 * Network 14 wrote row 13: past LatestTrop.stec into Facility and the ring
 * indices, LatestTrop.stec0[13] onto the STEC of network 1, and past a
 * TropBank entry into the next one. All of it stays inside clas_ctx_t, where
 * ASan does not see it. For ST9 (grid) and ST12 (atmospheric), network 1 then
 * network 14 at a later epoch, both with valid troposphere and STEC:
 *   (1) network 14 decodes (its ssrn holds the values sent)
 *   (2) the LatestTrop row of network 1 is unchanged
 *   (3) Facility, separation and the ring indices are unchanged, except
 *       NextTrop, which advances by one: network 14 takes a TropBank slot as
 *       with upstream's 32 network rows
 *   (4) that slot holds no network row, the slot of network 1 is unchanged
 *       and the slot after it is untouched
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

#define WEEK 2068
#define SFBITS (1695 * 5)
#define IOD 3
#define TOW 7170
#define NSAT 4 /* G01-G04, all in the network mask */
#define NGP 2

static uint8_t sb[(SFBITS + 7) / 8];
static int sbn;

static void put(int nbit, uint32_t v) {
    setbitu(sb, sbn, nbit, v);
    sbn += nbit;
}

static void puts_(int nbit, int v) {
    setbits(sb, sbn, nbit, v);
    sbn += nbit;
}

/* ST1 mask G01-G04, one signal, no cell mask */
static void put_mask(void) {
    put(12, 4073);
    put(4, CSSR_TYPE_MASK);
    put(20, TOW);
    put(4, 0);   /* update interval */
    put(1, 1);   /* multiple message */
    put(4, IOD); /* IOD SSR */
    put(4, 1);   /* GNSS */
    put(4, CSSR_SYS_GPS);
    put(8, 0xF0);
    put(32, 0);
    put(16, 0x8000);
    put(1, 0);
}

static void put_head(int subtype, int dt, int last) {
    put(12, 4073);
    put(4, (uint32_t)subtype);
    put(12, (uint32_t)(TOW % 3600 + dt));
    put(4, 0);
    put(1, last ? 0 : 1);
    put(4, IOD);
}

/* ST9 grid: troposphere type 1, 7-bit STEC residuals */
static void put_grid(int net, int dt, int hs, int wet, int dstec, int last) {
    int j, k;
    put_head(CSSR_TYPE_GRID, dt, last);
    put(2, 1); /* troposphere type */
    put(1, 0); /* STEC range */
    put(5, (uint32_t)net);
    put(NSAT, (1u << NSAT) - 1);
    put(3, 1); /* troposphere quality */
    put(3, 1);
    put(6, NGP);
    for (j = 0; j < NGP; j++) {
        puts_(9, hs + j);
        puts_(8, wet + j);
        for (k = 0; k < NSAT; k++) {
            puts_(7, dstec + k);
        }
    }
}

/* ST12 atmospheric: troposphere 0th order + residuals, STEC 0th order + 4-bit
   residuals */
static void put_atmos(int net, int dt, int ct0, int resid, int ci0, int dstec, int last) {
    int j, k;
    put_head(CSSR_TYPE_ATMOS, dt, last);
    put(2, 3); /* troposphere available */
    put(2, 3); /* STEC available */
    put(5, (uint32_t)net);
    put(6, NGP);
    put(3, 1); /* troposphere quality */
    put(3, 1);
    put(2, 0); /* troposphere type */
    puts_(9, ct0);
    put(1, 0); /* residual range */
    put(4, 2); /* offset */
    for (j = 0; j < NGP; j++) {
        puts_(6, resid + j);
    }
    put(NSAT, (1u << NSAT) - 1);
    for (k = 0; k < NSAT; k++) {
        put(3, 1); /* STEC quality */
        put(3, 1);
        put(2, 0); /* STEC type */
        puts_(14, ci0 + k);
        put(2, 0); /* residual range */
        for (j = 0; j < NGP; j++) {
            puts_(4, dstec + j);
        }
    }
}

static void input_subframe(clas_ctx_t* ctx) {
    uint8_t fr[250] = {0x1A, 0xCF, 0xFC, 0x1D, 193};
    int i, n;

    for (n = 0; n < 5; n++) {
        fr[5] = n == 0 ? 0xA1 : 0xA0; /* CLAS, subframe indicator on frame 1 */
        fr[6] = (uint8_t)getbitu(sb, 1695 * n, 7);
        for (i = 0; i < 211; i++) {
            fr[7 + i] = (uint8_t)getbitu(sb, 1695 * n + 7 + 8 * i, 8);
        }
        for (i = 0; i < 250; i++) {
            clas_input_cssr(ctx, fr[i], 0);
            while (clas_decode_msg(ctx, 0) == 10) {
            }
        }
    }
}

static clas_ctx_t* new_ctx(void) {
    clas_ctx_t* ctx = (clas_ctx_t*)calloc(1, sizeof(clas_ctx_t));
    if (!ctx || clas_ctx_init(ctx) != 0) {
        printf("FAIL: clas_ctx_init\n");
        exit(1);
    }
    clas_set_week_ref(ctx, WEEK);
    return ctx;
}

typedef struct {
    int gridnum;
    double total[CLAS_MAX_GP], wet[CLAS_MAX_GP];
    int prn[CLAS_MAX_GP][MAXSAT];
    double stec0[CLAS_MAX_GP][MAXSAT], stec[CLAS_MAX_GP][MAXSAT];
    int Facility, separation, NextOrbit, NextClock, NextBias, NextTrop;
} snap_t;

static void take(const clas_bank_ctrl_t* b, snap_t* s) {
    memset(s, 0, sizeof(*s));
    s->gridnum = b->LatestTrop.gridnum[0];
    memcpy(s->total, b->LatestTrop.total[0], sizeof(s->total));
    memcpy(s->wet, b->LatestTrop.wet[0], sizeof(s->wet));
    memcpy(s->prn, b->LatestTrop.prn[0], sizeof(s->prn));
    memcpy(s->stec0, b->LatestTrop.stec0[0], sizeof(s->stec0));
    memcpy(s->stec, b->LatestTrop.stec[0], sizeof(s->stec));
    s->Facility = b->Facility;
    s->separation = b->separation;
    s->NextOrbit = b->NextOrbit;
    s->NextClock = b->NextClock;
    s->NextBias = b->NextBias;
    s->NextTrop = b->NextTrop;
}

static int slot_empty_rows(const clas_trop_bank_t* t) {
    int n;
    for (n = 0; n < CLAS_MAX_NETWORK; n++) {
        if (t->gridnum[n] || t->total[n][0] != 0.0 || t->satnum[n][0] || t->prn[n][0][0]) {
            return 0;
        }
    }
    return 1;
}

static int slot_untouched(const clas_trop_bank_t* t) {
    static const clas_trop_bank_t zero;
    return memcmp(t, &zero, sizeof(zero)) == 0;
}

/* net1(): write network 1 into the subframe; net14(): network 14, 5 s later,
   check(): network 14 values in its ssrn */
static void run(const char* name, void (*net1)(void), void (*net14)(void), int (*check)(const ssrn_t*)) {
    clas_ctx_t* ctx = new_ctx();
    clas_bank_ctrl_t* b = ctx->bank[0];
    clas_trop_bank_t* slot0 = (clas_trop_bank_t*)malloc(sizeof(clas_trop_bank_t));
    snap_t* before = (snap_t*)malloc(sizeof(snap_t));
    snap_t* after = (snap_t*)malloc(sizeof(snap_t));
    gtime_t t14 = gpst2time(WEEK, TOW + 5);
    char msg[160];
    int k0;

    /* network 1 alone, then network 14 in the next subframe */
    memset(sb, 0, sizeof(sb));
    sbn = 0;
    put_mask();
    net1();
    input_subframe(ctx);
    snprintf(msg, sizeof(msg), "%s: network 1 decoded into the bank (gridnum %d)", name, b->LatestTrop.gridnum[0]);
    CHECK(b->LatestTrop.gridnum[0] == NGP && b->LatestTrop.prn[0][0][0] == 1, msg);
    take(b, before);
    k0 = b->NextTrop;
    memcpy(slot0, &b->TropBank[(k0 + CLAS_BANK_NUM - 1) % CLAS_BANK_NUM], sizeof(*slot0));

    memset(sb, 0, sizeof(sb));
    sbn = 0;
    put_mask();
    net14();
    input_subframe(ctx);
    take(b, after);

    snprintf(msg, sizeof(msg), "%s: (1) network 14 decoded", name);
    CHECK(check(&ctx->cssr[0].ssrn[14]), msg);
    snprintf(msg, sizeof(msg), "%s: (2) LatestTrop row of network 1 unchanged", name);
    CHECK(before->gridnum == after->gridnum && !memcmp(before->total, after->total, sizeof(before->total)) &&
              !memcmp(before->wet, after->wet, sizeof(before->wet)) &&
              !memcmp(before->prn, after->prn, sizeof(before->prn)) &&
              !memcmp(before->stec0, after->stec0, sizeof(before->stec0)) &&
              !memcmp(before->stec, after->stec, sizeof(before->stec)),
          msg);
    snprintf(msg, sizeof(msg), "%s: (3) Facility, separation, orbit/clock/bias indices unchanged", name);
    CHECK(before->Facility == after->Facility && before->separation == after->separation &&
              before->NextOrbit == after->NextOrbit && before->NextClock == after->NextClock &&
              before->NextBias == after->NextBias,
          msg);
    snprintf(msg, sizeof(msg), "%s: (3) NextTrop advanced by one (%d -> %d)", name, before->NextTrop, after->NextTrop);
    CHECK(after->NextTrop == (k0 + 1) % CLAS_BANK_NUM, msg);
    snprintf(msg, sizeof(msg), "%s: (4) network 14 slot taken at its epoch, no network row", name);
    CHECK(b->TropBank[k0].use == 1 && timediff(b->TropBank[k0].time, t14) == 0.0 && slot_empty_rows(&b->TropBank[k0]),
          msg);
    snprintf(msg, sizeof(msg), "%s: (4) network 1 slot unchanged", name);
    CHECK(!memcmp(slot0, &b->TropBank[(k0 + CLAS_BANK_NUM - 1) % CLAS_BANK_NUM], sizeof(*slot0)), msg);
    snprintf(msg, sizeof(msg), "%s: (4) next slot untouched", name);
    CHECK(slot_untouched(&b->TropBank[(k0 + 1) % CLAS_BANK_NUM]), msg);

    free(slot0);
    free(before);
    free(after);
    clas_ctx_free(ctx);
    free(ctx);
}

static void grid_net1(void) { put_grid(1, 0, 10, 20, 1, 1); }
static void grid_net14(void) { put_grid(14, 5, -50, -30, -20, 1); }
static int grid_check(const ssrn_t* s) {
    return s->ngp == NGP && s->nsat[1] == NSAT && s->sat[1][3] == 4 && s->stec[1][3] == (float)((-20 + 3) * 0.04) &&
           s->trop_wet[1] == (float)((-30 + 1) * 0.004 + 0.252);
}

static void atmos_net1(void) { put_atmos(1, 0, 30, 5, 100, 1, 1); }
static void atmos_net14(void) { put_atmos(14, 5, -60, -7, -200, -3, 1); }
static int atmos_check(const ssrn_t* s) {
    return s->ngp == NGP && s->nsat[1] == NSAT && s->sat[1][3] == 4 &&
           s->stec[1][3] == (float)((-200 + 3) * 0.05 + (-3 + 1) * 0.04) &&
           s->trop_wet[1] == (float)((-7 + 1) * 0.004 + 2 * 0.02);
}

int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0); /* keep the output of a case that crashes */
    printf("utest_clas_net14: CLAS network 14 troposphere/STEC (#298)\n");
    run("ST9 grid", grid_net1, grid_net14, grid_check);
    run("ST12 atmospheric", atmos_net1, atmos_net14, atmos_check);
    printf("%s (%d failure%s)\n", fails ? "FAILED" : "PASSED", fails, fails == 1 ? "" : "s");
    return fails ? 1 : 0;
}
