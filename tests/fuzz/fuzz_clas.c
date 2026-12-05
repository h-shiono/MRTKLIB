/*------------------------------------------------------------------------------
 * fuzz_clas.c : fuzz harness for the CLAS L6 / Compact SSR decoder (#671 S2)
 *
 * The input is an L6 byte stream (2000-bit frames). Bit 0 of the first byte
 * selects the channel; the rest goes through clas_input_cssr() and
 * clas_decode_msg() as the real-time server does. An L6 frame has no checksum
 * that the decoder verifies (the Reed-Solomon parity is not used).
 *
 * SPDX-License-Identifier: BSD-2-Clause
 *----------------------------------------------------------------------------*/
#include "fuzz_common.h"
#include "mrtklib/mrtk_clas.h"

int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
    clas_ctx_t* ctx;
    int ch;

    if (size < 1) {
        return 0;
    }
    ctx = (clas_ctx_t*)calloc(1, sizeof(clas_ctx_t));
    if (!ctx || clas_ctx_init(ctx) != 0) {
        abort();
    }
    clas_set_week_ref(ctx, 2400);
    ch = data[0] & 1;

    for (size_t i = 1; i < size; i++) {
        clas_input_cssr(ctx, data[i], ch);
        while (clas_decode_msg(ctx, ch) == 10) {
        }
    }
    clas_ctx_free(ctx);
    free(ctx);
    return 0;
}
