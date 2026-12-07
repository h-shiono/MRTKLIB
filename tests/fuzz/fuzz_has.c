/*------------------------------------------------------------------------------
 * fuzz_has.c : fuzz harness for the Galileo HAS decoder (#671 S2)
 *
 * The input is a sequence of 57-byte records, a PRN byte and a 56-byte C/NAV
 * page, given to has_input_page() one second apart. The whole input is then
 * given to has_input_msg() as one recovered message (the path of receivers
 * that do the Reed-Solomon decoding themselves).
 *
 * SPDX-License-Identifier: BSD-2-Clause
 *----------------------------------------------------------------------------*/
#include "fuzz_common.h"
#include "mrtklib/mrtk_has.h"

int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
    has_t* has = has_new();
    gtime_t time = fuzz_time();

    if (!has) {
        abort();
    }
    for (size_t i = 0; i + 57 <= size; i += 57) {
        has_input_page(has, data[i] % 37, data + i + 1, time);
        time = timeadd(time, 1.0);
    }
    has_free(has);

    if (!(has = has_new())) {
        abort();
    }
    has_input_msg(has, 1, data, (int)size, time);
    has_free(has);
    return 0;
}
