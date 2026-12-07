/*------------------------------------------------------------------------------
 * fuzz_clas.c : fuzz harness for the CLAS L6 / Compact SSR decoder (#671 S2)
 *
 * The input is an L6 byte stream (2000-bit frames) after one control byte:
 * bit 0 selects the channel, bits 1-4 the network (modulo CLAS_MAX_NETWORK).
 * The stream goes through clas_input_cssr() and clas_decode_msg() as the
 * real-time server does. With a network other than 0 every decoded message is
 * followed by what the server does for the network of the rover: the bank read
 * clas_bank_get_close() and, when it finds a consistent set of corrections,
 * clas_update_global() and clas_check_grid_status(). An L6 frame has no
 * checksum that the decoder verifies (the Reed-Solomon parity is not used).
 *
 * SPDX-License-Identifier: BSD-2-Clause
 *----------------------------------------------------------------------------*/
#include "fuzz_common.h"
#include "mrtklib/mrtk_clas.h"
#include "mrtklib/mrtk_nav.h"

int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
    static nav_t* nav; /* only ssr_ch[] and facility[] are written: cleared for every input */
    clas_ctx_t* ctx;
    int ch, net;

    if (size < 1) {
        return 0;
    }
    if (!nav && !(nav = (nav_t*)calloc(1, sizeof(nav_t)))) {
        abort();
    }
    memset(nav->ssr_ch, 0, sizeof(nav->ssr_ch));
    memset(nav->facility, 0, sizeof(nav->facility));

    ctx = (clas_ctx_t*)calloc(1, sizeof(clas_ctx_t));
    if (!ctx || clas_ctx_init(ctx) != 0) {
        abort();
    }
    clas_set_week_ref(ctx, 2400);
    ch = data[0] & 1;
    net = ((data[0] >> 1) & 0x0F) % CLAS_MAX_NETWORK;

    for (size_t i = 1; i < size; i++) {
        clas_input_cssr(ctx, data[i], ch);
        while (clas_decode_msg(ctx, ch) == 10) {
            if (net > 0 && clas_bank_get_close(ctx, ctx->l6buf[ch].time, net, ch, &ctx->current[ch]) == 0) {
                clas_update_global(nav, &ctx->current[ch], ch);
                clas_check_grid_status(ctx, &ctx->current[ch], ch);
            }
        }
    }
    clas_ctx_free(ctx);
    free(ctx);
    return 0;
}
