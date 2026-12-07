/*------------------------------------------------------------------------------
 * unit test : CLAS CSSR ST10 service information, block count
 *
 * The Auxiliary Frame Data of ST10 is (Data Size + 1) blocks of 40 bits
 * (IS-QZSS-L6 Table 4.1.2-31). The decoder read Data Size blocks, as upstream
 * claslib does, so the bit cursor stopped 40 bits short: the message after an
 * ST10 was not found and the rest of the subframe was lost.
 *
 * A subframe of ST1 (G01), ST10 and ST3, for each Data Size 0-3:
 *   - the clock of ST3 is decoded
 *   - si_data[] holds Data Size + 1 blocks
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
#define COUNTER 5

static uint8_t sb[(SFBITS + 7) / 8];
static int sbn;

static void put(int nbit, uint32_t v) {
    setbitu(sb, sbn, nbit, v);
    sbn += nbit;
}

/* block k of the service information: 8 + 32 bits, different for every k */
static uint64_t block(int k) { return ((uint64_t)(0xA0 + k) << 32) | (0x11111111u * (uint32_t)(k + 1)); }

/* ST1 mask of G01, ST10 with data size sz, ST3 clock of G01 */
static void put_subframe(int sz) {
    int k;

    memset(sb, 0, sizeof(sb));
    sbn = 0;

    put(12, 4073);
    put(4, 1);
    put(20, TOW);
    put(4, 0);   /* update interval */
    put(1, 1);   /* multiple message */
    put(4, IOD); /* IOD SSR */
    put(4, 1);   /* GNSS */
    put(4, CSSR_SYS_GPS);
    put(8, 0x80); /* G01 */
    put(32, 0);
    put(16, 0x8000);
    put(1, 0);

    put(12, 4073);
    put(4, 10);
    put(1, 1); /* multiple message */
    put(3, COUNTER);
    put(2, (uint32_t)sz);
    for (k = 0; k <= sz; k++) {
        put(8, (uint32_t)(block(k) >> 32));
        put(32, (uint32_t)block(k));
    }

    put(12, 4073);
    put(4, 3);
    put(12, TOW % 3600);
    put(4, 0);
    put(1, 0); /* last message */
    put(4, IOD);
    put(15, 100);
}

/* input the subframe in sb, return number of last messages decoded */
static int input_subframe(clas_ctx_t* ctx) {
    uint8_t fr[250] = {0x1A, 0xCF, 0xFC, 0x1D, 193};
    int i, n, nmsg = 0;

    for (n = 0; n < 5; n++) {
        fr[5] = n == 0 ? 0xA1 : 0xA0; /* CLAS, subframe indicator on frame 1 */
        fr[6] = (uint8_t)getbitu(sb, 1695 * n, 7);
        for (i = 0; i < 211; i++) {
            fr[7 + i] = (uint8_t)getbitu(sb, 1695 * n + 7 + 8 * i, 8);
        }
        for (i = 0; i < 250; i++) {
            clas_input_cssr(ctx, fr[i], 0);
            while (clas_decode_msg(ctx, 0) == 10) {
                nmsg++;
            }
        }
    }
    return nmsg;
}

int main(void) {
    int sz, k, nmsg, ok;
    char msg[160];

    setvbuf(stdout, NULL, _IONBF, 0);
    printf("utest_clas_si: CSSR ST10 block count\n");

    for (sz = 0; sz <= 3; sz++) {
        clas_ctx_t* ctx = (clas_ctx_t*)calloc(1, sizeof(clas_ctx_t));
        const cssr_t* cssr;

        if (!ctx || clas_ctx_init(ctx) != 0) {
            printf("FAIL: clas_ctx_init\n");
            return 1;
        }
        clas_set_week_ref(ctx, WEEK);
        cssr = &ctx->cssr[0];

        put_subframe(sz);
        nmsg = input_subframe(ctx);

        snprintf(msg, sizeof(msg), "data size %d: clock after ST10 decoded (%d msg)", sz, nmsg);
        CHECK(nmsg == 1 && ctx->dec_ssr[0].update_cc && ctx->dec_ssr[0].dclk[0] == 100 * 0.0016, msg);

        for (k = 0, ok = cssr->si_cnt == COUNTER && cssr->si_sz == sz; ok && k <= sz; k++) {
            ok = cssr->si_data[k] == block(k);
        }
        snprintf(msg, sizeof(msg), "data size %d: counter %d, %d block%s stored", sz, cssr->si_cnt, sz + 1,
                 sz ? "s" : "");
        CHECK(ok, msg);

        clas_ctx_free(ctx);
        free(ctx);
    }
    printf("%s (%d failure%s)\n", fails ? "FAILED" : "PASSED", fails, fails == 1 ? "" : "s");
    return fails ? 1 : 0;
}
