/*------------------------------------------------------------------------------
 * fuzz_common.h : shared parts of the decoder fuzz harnesses (#671 S2, #297)
 *
 * Every harness defines LLVMFuzzerTestOneInput(). Built with MRTK_FUZZ_ENGINE
 * it links libFuzzer; otherwise it links fuzz_driver.c, which replays the
 * files of the committed corpus, so the same inputs run as ordinary tests
 * (and under the sanitizer job).
 *
 * SPDX-License-Identifier: BSD-2-Clause
 *----------------------------------------------------------------------------*/
#ifndef FUZZ_COMMON_H
#define FUZZ_COMMON_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "mrtklib/mrtk_time.h"

int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size);

/* The decoders resolve the week (and RTCM2/3 the day) from the current time
 * when they have none; a fixed time keeps an input's behaviour the same on
 * every day it is replayed. */
static inline gtime_t fuzz_time(void) {
    const double ep[] = {2026, 1, 1, 0, 0, 0};
    return epoch2time(ep);
}
/* Writable copy of the input (the fix_*() functions patch checksums). */
static inline uint8_t* fuzz_copy(const uint8_t* data, size_t size) {
    uint8_t* d = (uint8_t*)malloc(size ? size : 1);
    if (!d) {
        abort();
    }
    if (size) {
        memcpy(d, data, size);
    }
    return d;
}
/* Write the input to a file of this process, for decoders that take a path.
 * The file is created once with mkstemps(), so the name is not predictable. */
static inline const char* fuzz_tmpfile(const char* ext, const uint8_t* data, size_t size) {
    static char path[1024];
    const char* dir = getenv("TMPDIR");
    FILE* fp;

    if (!path[0]) {
        int fd;
        snprintf(path, sizeof(path), "%s/mrtk_fuzz_XXXXXX.%s", dir && *dir ? dir : "/tmp", ext);
        if ((fd = mkstemps(path, (int)strlen(ext) + 1)) < 0) {
            abort();
        }
        close(fd);
    }
    if (!(fp = fopen(path, "wb"))) {
        abort();
    }
    fwrite(data, 1, size, fp);
    fclose(fp);
    return path;
}

#endif /* FUZZ_COMMON_H */
