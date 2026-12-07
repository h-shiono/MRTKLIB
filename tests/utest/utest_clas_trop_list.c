/*------------------------------------------------------------------------------
 * unit test : CLAS troposphere/STEC bank, satellite list and bank clears (#329)
 *
 * A TropBank entry stores the satellites of a grid point as a list in message
 * order; prn[] and iono[] are sized CSSR_MAX_LOCAL_SV (32), the capacity of the
 * decoder's list (ssrn_t). A bank from clas_ctx_init() is not cleared again,
 * neither there nor at its first message; a facility change clears it.
 *   (1) a network of 32 satellites (16 GPS + 16 Galileo), ST12 and ST9: all 32
 *       are in the entry, in mask order, with the STEC of the decoder
 *   (2) an ST1 mask of 40 satellites (20 GPS + 20 Galileo): a network mask
 *       that selects the first 32 gives an entry of G01-G20 + E01-E12; one
 *       that selects all 40, more than the lists hold, is dropped and leaves
 *       no entry (#545)
 *   (3) first message on a new context: stored, Facility set
 *   (4) message of another facility: the entries of the first one are gone
 *   (5) clas_bank_init() on a used bank: every ring buffer zero, Facility -1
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

/* ST1 mask: PRN 1..n of GPS and of Galileo, one signal, no cell mask */
static void put_mask(int n) {
    uint64_t m = ((1ULL << n) - 1) << (40 - n);
    int id;

    put(12, 4073);
    put(4, CSSR_TYPE_MASK);
    put(20, TOW);
    put(4, 0);   /* update interval */
    put(1, 1);   /* multiple message */
    put(4, IOD); /* IOD SSR */
    put(4, 2);   /* GNSS */
    for (id = 0; id < 2; id++) {
        put(4, id == 0 ? CSSR_SYS_GPS : CSSR_SYS_GAL);
        put(8, (uint32_t)(m >> 32));
        put(32, (uint32_t)m);
        put(16, 0x8000);
        put(1, 0);
    }
}

static void put_head(int subtype, int dt) {
    put(12, 4073);
    put(4, (uint32_t)subtype);
    put(12, (uint32_t)(TOW % 3600 + dt));
    put(4, 0);
    put(1, 0); /* last message */
    put(4, IOD);
}

/* network mask of nmask satellites, the first nset of them set */
static void put_netmask(int nmask, int nset) {
    int k;
    for (k = 0; k < nmask; k++) {
        put(1, k < nset ? 1 : 0);
    }
}

/* ST12 atmospheric: troposphere 0th order + residuals, STEC 0th order (one
   value per satellite) + 4-bit residuals; the mask selects the first nlist
   of nmask satellites */
static void put_atmos(int net, int dt, int nmask, int nlist) {
    int j, k;
    put_head(CSSR_TYPE_ATMOS, dt);
    put(2, 3); /* troposphere available */
    put(2, 3); /* STEC available */
    put(5, (uint32_t)net);
    put(6, NGP);
    put(3, 1); /* troposphere quality */
    put(3, 1);
    put(2, 0); /* troposphere type */
    puts_(9, 10);
    put(1, 0); /* residual range */
    put(4, 2); /* offset */
    for (j = 0; j < NGP; j++) {
        puts_(6, 1 + j);
    }
    put_netmask(nmask, nlist);
    for (k = 0; k < nlist; k++) {
        put(3, 1); /* STEC quality */
        put(3, 1);
        put(2, 0); /* STEC type */
        puts_(14, 100 + 7 * k);
        put(2, 0); /* residual range */
        for (j = 0; j < NGP; j++) {
            puts_(4, 1 + j);
        }
    }
}

/* ST9 grid: troposphere type 1, 7-bit STEC residuals */
static void put_grid(int net, int dt, int nmask, int nlist) {
    int j, k;
    put_head(CSSR_TYPE_GRID, dt);
    put(2, 1); /* troposphere type */
    put(1, 0); /* STEC range */
    put(5, (uint32_t)net);
    put_netmask(nmask, nlist);
    put(3, 1); /* troposphere quality */
    put(3, 1);
    put(6, NGP);
    for (j = 0; j < NGP; j++) {
        puts_(9, 5 + j);
        puts_(8, 3 + j);
        for (k = 0; k < nlist; k++) {
            puts_(7, 1 + k + j);
        }
    }
}

/* fac: facility bits of the L6 message ID (0: facility 0, 1: facility 2) */
static void input_subframe(clas_ctx_t* ctx, int fac) {
    uint8_t fr[250] = {0x1A, 0xCF, 0xFC, 0x1D, 193};
    int i, n;

    for (n = 0; n < 5; n++) {
        fr[5] = (uint8_t)(0xA0 | (fac << 3) | (n == 0 ? 1 : 0)); /* CLAS, subframe indicator on frame 1 */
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

static int all_zero(const void* p, size_t n) {
    const unsigned char* c = (const unsigned char*)p;
    size_t i;
    for (i = 0; i < n; i++) {
        if (c[i]) {
            return 0;
        }
    }
    return 1;
}

/* one subframe: mask of ngnss satellites per system, then msg() for net */
static void send(clas_ctx_t* ctx, int ngnss, void (*msg)(int, int, int, int), int net, int nlist, int fac) {
    memset(sb, 0, sizeof(sb));
    sbn = 0;
    put_mask(ngnss);
    msg(net, 0, 2 * ngnss, nlist);
    input_subframe(ctx, fac);
}

/* the entry holds the first n satellites of the decoder's list for both grid
   points, with the STEC of the decoder */
static int entry_ok(const clas_ctx_t* ctx, const clas_trop_bank_t* t, int n) {
    const ssrn_t* s = &ctx->cssr[0].ssrn[1];
    int g, k;

    if (t->gridnum[0] != NGP) {
        return 0;
    }
    for (g = 0; g < NGP; g++) {
        if (t->satnum[0][g] != n) {
            return 0;
        }
        for (k = 0; k < n; k++) {
            if (t->prn[0][g][k] != s->sat[g][k] || t->iono[0][g][k] != 40.3E16 / (FREQ1 * FREQ2) * s->stec[g][k]) {
                return 0;
            }
        }
        if (k > 0 && t->iono[0][g][0] == t->iono[0][g][k - 1]) { /* values differ by satellite */
            return 0;
        }
    }
    return 1;
}

/* nothing written outside the NGP grid points of network 1 */
static int rest_untouched(const clas_trop_bank_t* t) {
    return all_zero(t->prn[0][NGP], sizeof(t->prn[0]) - NGP * sizeof(t->prn[0][0])) &&
           all_zero(t->iono[0][NGP], sizeof(t->iono[0]) - NGP * sizeof(t->iono[0][0])) &&
           all_zero(t->prn[1], sizeof(t->prn) - sizeof(t->prn[0])) &&
           all_zero(t->iono[1], sizeof(t->iono) - sizeof(t->iono[0])) && all_zero(t + 1, sizeof(*t));
}

static void test_list(const char* name, void (*msg)(int, int, int, int)) {
    clas_ctx_t* ctx = new_ctx();
    const clas_trop_bank_t* t = &ctx->bank[0]->TropBank[0];
    char m[160];

    send(ctx, 16, msg, 1, 32, 0);
    snprintf(m, sizeof(m), "%s: (1) 32 satellites: decoder list %d, bank list %d", name, ctx->cssr[0].ssrn[1].nsat[0],
             t->satnum[0][0]);
    CHECK(ctx->cssr[0].ssrn[1].nsat[0] == 32 && t->use && entry_ok(ctx, t, 32) &&
              t->prn[0][0][0] == satno(SYS_GPS, 1) && t->prn[0][0][15] == satno(SYS_GPS, 16) &&
              t->prn[0][0][16] == satno(SYS_GAL, 1) && t->prn[0][0][31] == satno(SYS_GAL, 16),
          m);
    snprintf(m, sizeof(m), "%s: (1) nothing written past the grid points sent", name);
    CHECK(rest_untouched(t), m);
    clas_ctx_free(ctx);
    free(ctx);

    ctx = new_ctx();
    t = &ctx->bank[0]->TropBank[0];
    send(ctx, 20, msg, 1, 32, 0);
    snprintf(m, sizeof(m), "%s: (2) first 32 of a mask of 40: decoder list %d, bank list %d", name,
             ctx->cssr[0].ssrn[1].nsat[0], t->satnum[0][0]);
    CHECK(ctx->cssr[0].ssrn[1].nsat[0] == 32 && t->use && entry_ok(ctx, t, 32) &&
              t->prn[0][0][0] == satno(SYS_GPS, 1) && t->prn[0][0][19] == satno(SYS_GPS, 20) &&
              t->prn[0][0][20] == satno(SYS_GAL, 1) && t->prn[0][0][31] == satno(SYS_GAL, 12),
          m);
    snprintf(m, sizeof(m), "%s: (2) nothing written past the grid points sent", name);
    CHECK(rest_untouched(t), m);
    clas_ctx_free(ctx);
    free(ctx);

    ctx = new_ctx();
    t = &ctx->bank[0]->TropBank[0];
    send(ctx, 20, msg, 1, 40, 0);
    snprintf(m, sizeof(m), "%s: (2) all 40 of a mask of 40: dropped, decoder list %d, no entry", name,
             ctx->cssr[0].ssrn[1].nsat[0]);
    CHECK(ctx->cssr[0].ssrn[1].nsat[0] == 0 && ctx->cssr[0].iod == -1 && all_zero(t, sizeof(*t)), m);
    clas_ctx_free(ctx);
    free(ctx);
}

static void test_clear(void) {
    clas_ctx_t* ctx = new_ctx();
    clas_bank_ctrl_t* b = ctx->bank[0];

    CHECK(b->Facility == -1 && b->use == 1 && b->fastfix[1] == 1 && b->fastfix[CLAS_MAX_NETWORK - 1] == 1 &&
              all_zero(b->TropBank, sizeof(b->TropBank)) && all_zero(&b->LatestTrop, sizeof(b->LatestTrop)),
          "(3) new context: bank empty, Facility -1, fastfix set");

    send(ctx, 4, put_atmos, 1, 8, 0);
    CHECK(b->Facility == 0 && b->NextTrop == 1 && b->TropBank[0].use && b->TropBank[0].gridnum[0] == NGP &&
              b->TropBank[0].satnum[0][0] == 8 && b->LatestTrop.gridnum[0] == NGP &&
              b->LatestTrop.prn[0][0][0] == satno(SYS_GPS, 1),
          "(3) first message stored, Facility 0");

    send(ctx, 4, put_atmos, 2, 8, 1); /* network 2 from facility 2 */
    CHECK(b->Facility == 2 && b->NextTrop == 1 && b->TropBank[0].use && b->TropBank[0].gridnum[0] == 0 &&
              b->TropBank[0].gridnum[1] == NGP && all_zero(b->TropBank[0].prn[0], sizeof(b->TropBank[0].prn[0])) &&
              all_zero(b->TropBank[0].iono[0], sizeof(b->TropBank[0].iono[0])) &&
              all_zero(&b->TropBank[1], sizeof(b->TropBank) - sizeof(b->TropBank[0])),
          "(4) facility change: TropBank holds the new facility only");
    CHECK(b->LatestTrop.gridnum[0] == 0 && all_zero(b->LatestTrop.prn[0], sizeof(b->LatestTrop.prn[0])) &&
              all_zero(b->LatestTrop.stec[0], sizeof(b->LatestTrop.stec[0])) && b->LatestTrop.gridnum[1] == NGP,
          "(4) facility change: LatestTrop holds the new facility only");

    clas_bank_init(ctx, 0);
    CHECK(b->Facility == -1 && b->use == 1 && b->NextTrop == 0 && b->separation == 0 &&
              all_zero(b->OrbitBank, sizeof(b->OrbitBank)) && all_zero(b->ClockBank, sizeof(b->ClockBank)) &&
              all_zero(b->BiasBank, sizeof(b->BiasBank)) && all_zero(b->TropBank, sizeof(b->TropBank)) &&
              all_zero(&b->LatestTrop, sizeof(b->LatestTrop)),
          "(5) clas_bank_init() on a used bank: ring buffers zero, Facility -1");

    clas_ctx_free(ctx);
    free(ctx);
}

int main(void) {
    test_list("ST12", put_atmos);
    test_list("ST9 ", put_grid);
    test_clear();

    printf("%s: utest_clas_trop_list (%d failure%s)\n", fails ? "FAILED" : "PASSED", fails, fails == 1 ? "" : "s");
    return fails ? 1 : 0;
}
