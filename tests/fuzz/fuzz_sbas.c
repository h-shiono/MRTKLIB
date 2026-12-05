/*------------------------------------------------------------------------------
 * fuzz_sbas.c : fuzz harness for the SBAS and SouthPAN PVS message decoders
 *               (#671 S2)
 *
 * The input is a sequence of 31-byte records: a PRN offset (PRN 120 + n), a
 * band byte (bit 0: L5) and the 226-bit message without CRC, given to
 * sbsupdatecorr() and sbsupdatepvs() one second apart.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 *----------------------------------------------------------------------------*/
#include "fuzz_common.h"
#include "mrtklib/mrtk_nav.h"
#include "mrtklib/mrtk_sbas.h"

int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
    nav_t* nav = (nav_t*)calloc(1, sizeof(nav_t));
    int week;
    double tow = time2gpst(fuzz_time(), &week);

    if (!nav) {
        abort();
    }
    for (size_t i = 0; i + 31 <= size; i += 31) {
        sbsmsg_t msg = {0};
        msg.week = week;
        msg.tow = (int)tow++;
        msg.prn = 120 + data[i] % 39;
        msg.band = data[i + 1] & 1;
        memcpy(msg.msg, data + i + 2, 29);
        sbsupdatecorr(&msg, nav);
        sbsupdatepvs(&msg, nav);
    }
    free(nav);
    return 0;
}
