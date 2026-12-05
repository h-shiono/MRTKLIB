/*------------------------------------------------------------------------------
 * fuzz_raw.c : fuzz harness for the receiver raw decoders (#671 S2)
 *
 * One target per format: compile with -DFUZZ_FORMAT=STRFMT_xxx. The input is a
 * byte stream as the receiver would send it; frame checksums are rewritten
 * (fuzz_frame.h) and the stream goes through input_raw() byte by byte.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 *----------------------------------------------------------------------------*/
#include "fuzz_common.h"
#include "fuzz_frame.h"
#include "mrtklib/mrtk_rcvraw.h"
#include "mrtklib/mrtk_rtcm.h"

#ifndef FUZZ_FORMAT
#error "FUZZ_FORMAT not defined"
#endif

static void fix_frames(uint8_t* d, size_t n) {
    switch (FUZZ_FORMAT) {
        case STRFMT_OEM4:
            fix_oem4(d, n);
            break;
        case STRFMT_OEM3:
            fix_oem3(d, n);
            break;
        case STRFMT_UBX:
            fix_fletcher(d, n, 0xB5, 0x62);
            break;
        case STRFMT_SS2:
            fix_ss2(d, n);
            break;
        case STRFMT_CRES:
            fix_cres(d, n);
            break;
        case STRFMT_STQ:
            fix_stq(d, n);
            break;
        case STRFMT_JAVAD:
            fix_javad(d, n);
            break;
        case STRFMT_BINEX:
            fix_bnx(d, n);
            break;
        case STRFMT_RT17:
            fix_rt17(d, n);
            break;
        case STRFMT_SEPT:
            fix_sbf(d, n);
            break;
        case STRFMT_DGS:
            fix_fletcher(d, n, 0xF1, 0xD9);
            break;
        case STRFMT_QGC:
            fix_fletcher(d, n, 0x51, 0x47);
            fix_rtcm3(d, n);
            break;
        default: /* NVS: no checksum is verified */
            break;
    }
}
int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
    raw_t* raw = (raw_t*)calloc(1, sizeof(raw_t));
    rtcm_t* rtcm = (rtcm_t*)calloc(1, sizeof(rtcm_t));
    uint8_t* d = fuzz_copy(data, size);

    if (!raw || !rtcm || !init_raw(raw, FUZZ_FORMAT) || !init_rtcm(rtcm)) {
        abort();
    }
    raw->time = rtcm->time = fuzz_time();
    raw->outtype = rtcm->outtype = 1; /* also build the message type text */
    fix_frames(d, size);

    for (size_t i = 0; i < size; i++) {
        input_raw(raw, rtcm, FUZZ_FORMAT, d[i]);
    }
    free_raw(raw);
    free_rtcm(rtcm);
    free(raw);
    free(rtcm);
    free(d);
    return 0;
}
