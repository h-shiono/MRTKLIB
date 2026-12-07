/*------------------------------------------------------------------------------
 * fuzz_toml.c : fuzz harness for the TOML configuration loader (#671 S2)
 *
 * The input is a configuration file, loaded with loadopts_toml() into the
 * system options and converted to the processing options.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 *----------------------------------------------------------------------------*/
#include "fuzz_common.h"
#include "mrtklib/mrtk_opt.h"
#include "mrtklib/mrtk_options.h"
#include "mrtklib/mrtk_toml.h"

int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
    static prcopt_t prcopt;
    static solopt_t solopt;
    static filopt_t filopt;
    const char* path = fuzz_tmpfile("toml", data, size);

    resetsysopts();
    loadopts_toml(path, sysopts);
    getsysopts(&prcopt, &solopt, &filopt);
    remove(path);
    return 0;
}
