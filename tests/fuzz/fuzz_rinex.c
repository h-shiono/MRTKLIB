/*------------------------------------------------------------------------------
 * fuzz_rinex.c : fuzz harness for the RINEX readers (#671 S2)
 *
 * The input is a RINEX file of any type. It is read twice: record by record
 * through open_rnxctr() / input_rnxctr(), and as a file through readrnx()
 * (observation, navigation) and readrnxc() (clock).
 *
 * SPDX-License-Identifier: BSD-2-Clause
 *----------------------------------------------------------------------------*/
#include "fuzz_common.h"
#include "mrtklib/mrtk_nav.h"
#include "mrtklib/mrtk_obs.h"
#include "mrtklib/mrtk_rinex.h"

int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
    rnxctr_t* rnx = (rnxctr_t*)calloc(1, sizeof(rnxctr_t));
    nav_t* nav = (nav_t*)calloc(1, sizeof(nav_t));
    obs_t obs = {0};
    sta_t sta = {{0}};
    const char* path;
    FILE* fp;

    if (!rnx || !nav || !init_rnxctr(rnx)) {
        abort();
    }
    if (size > 0 && (fp = fmemopen((void*)data, size, "rb"))) {
        if (open_rnxctr(rnx, fp)) {
            while (input_rnxctr(rnx, fp) != -2) {
            }
        }
        fclose(fp);
    }
    free_rnxctr(rnx);
    free(rnx);

    path = fuzz_tmpfile("rnx", data, size);
    readrnx(path, 1, "", &obs, nav, &sta);
    readrnxc(path, nav);
    remove(path);
    free(obs.data);
    freenav(nav, 0xFF);
    free(nav);
    return 0;
}
