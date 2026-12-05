/*------------------------------------------------------------------------------
 * fuzz_b2b.c : fuzz harness for the BeiDou PPP-B2b decoder (#671 S2)
 *
 * The input is a sequence of 62-byte records, a PRN byte and a 61-byte (486
 * bits) message, given to b2b_input_msg() one second apart with the CRC of
 * the message rewritten.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 *----------------------------------------------------------------------------*/
#include "fuzz_common.h"
#include "fuzz_frame.h"
#include "mrtklib/mrtk_b2b.h"

int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
    b2b_t* b2b = b2b_new();
    gtime_t time = fuzz_time();

    if (!b2b) {
        abort();
    }
    for (size_t i = 0; i + 62 <= size; i += 62) {
        uint8_t msg[61];
        memcpy(msg, data + i + 1, 61);
        fix_b2b(msg);
        b2b_input_msg(b2b, data[i] % 64, msg, time);
        time = timeadd(time, 1.0);
    }
    b2b_free(b2b);
    return 0;
}
