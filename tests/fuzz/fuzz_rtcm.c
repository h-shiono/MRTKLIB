/*------------------------------------------------------------------------------
 * fuzz_rtcm.c : fuzz harness for the RTCM 2 and RTCM 3 decoders (#671 S2)
 *
 * Compile with -DFUZZ_RTCM=2 or 3. RTCM 3: the CRC of every frame is rewritten
 * and the stream goes through input_rtcm3(). RTCM 2: the stream goes through
 * input_rtcm2(); its 30-bit word parity is not rewritten, so the input is also
 * given to decode_rtcm2() as one message with the parity already removed.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 *----------------------------------------------------------------------------*/
#include "fuzz_common.h"
#include "fuzz_frame.h"
#include "mrtklib/mrtk_rtcm.h"

static rtcm_t* new_rtcm(void) {
    rtcm_t* rtcm = (rtcm_t*)calloc(1, sizeof(rtcm_t));
    if (!rtcm || !init_rtcm(rtcm)) {
        abort();
    }
    rtcm->time = fuzz_time();
    rtcm->outtype = 1; /* also build the message type text */
    return rtcm;
}
int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
    rtcm_t* rtcm = new_rtcm();
    uint8_t* d = fuzz_copy(data, size);

#if FUZZ_RTCM == 3
    fix_rtcm3(d, size);
    for (size_t i = 0; i < size; i++) {
        input_rtcm3(rtcm, d[i]);
    }
#else
    for (size_t i = 0; i < size; i++) {
        input_rtcm2(rtcm, d[i]);
    }
    free_rtcm(rtcm);
    free(rtcm);
    rtcm = new_rtcm();
    if (size >= 6) {
        size_t len = (size_t)(d[5] >> 3) * 3 + 6;
        if (len <= size) {
            memcpy(rtcm->buff, d, len);
            rtcm->len = (int)len;
            decode_rtcm2(rtcm);
        }
    }
#endif
    free_rtcm(rtcm);
    free(rtcm);
    free(d);
    return 0;
}
