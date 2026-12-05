/*------------------------------------------------------------------------------
 * fuzz_madoca.c : fuzz harness for the MADOCA-PPP L6 decoders (#671 S2)
 *
 * Compile with -DFUZZ_L6D=0 for L6E (orbit, clock, bias; input_qzssl6e()) or
 * -DFUZZ_L6D=1 for the L6D wide-area ionosphere (input_qzssl6d()). The input
 * is an L6 byte stream.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 *----------------------------------------------------------------------------*/
#include "fuzz_common.h"
#include "mrtklib/mrtk_madoca.h"
#include "mrtklib/mrtk_ppp.h"
#include "mrtklib/mrtk_rtcm.h"

int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
#if FUZZ_L6D
    mdcl6d_t* mdc = (mdcl6d_t*)calloc(1, sizeof(mdcl6d_t));

    if (!mdc) {
        abort();
    }
    init_miono(fuzz_time());
    for (size_t i = 0; i < size; i++) {
        input_qzssl6d(mdc, data[i]);
    }
    free(mdc);
#else
    rtcm_t* rtcm = (rtcm_t*)calloc(1, sizeof(rtcm_t));

    if (!rtcm || !init_rtcm(rtcm)) {
        abort();
    }
    rtcm->time = fuzz_time();
    set_mcssr_ch(0);
    init_mcssr(fuzz_time());
    for (size_t i = 0; i < size; i++) {
        input_qzssl6e(rtcm, data[i]);
    }
    free_rtcm(rtcm);
    free(rtcm);
#endif
    return 0;
}
