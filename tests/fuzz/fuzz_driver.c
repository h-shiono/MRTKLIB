/*------------------------------------------------------------------------------
 * fuzz_driver.c : replay driver for the fuzz harnesses (#671 S2, #297)
 *
 * usage : fuzz_<target> <file or directory> ...
 *
 * Runs LLVMFuzzerTestOneInput() once per file. Used when the harness is not
 * linked with libFuzzer: the committed corpus (seeds and the inputs that
 * crashed a decoder) is replayed as a regression test.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 *----------------------------------------------------------------------------*/
#include <dirent.h>
#include <sys/stat.h>

#include "fuzz_common.h"

static int run_file(const char* path) {
    FILE* fp = fopen(path, "rb");
    uint8_t* buf;
    long size;

    if (!fp) {
        fprintf(stderr, "cannot open %s\n", path);
        return 0;
    }
    fseek(fp, 0, SEEK_END);
    size = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    if (size < 0 || !(buf = (uint8_t*)malloc(size ? (size_t)size : 1))) {
        fclose(fp);
        return 0;
    }
    if (fread(buf, 1, (size_t)size, fp) != (size_t)size) {
        fprintf(stderr, "cannot read %s\n", path);
        free(buf);
        fclose(fp);
        return 0;
    }
    fclose(fp);
    printf("%s (%ld bytes)\n", path, size);
    fflush(stdout);
    LLVMFuzzerTestOneInput(buf, (size_t)size);
    free(buf);
    return 1;
}
int main(int argc, char** argv) {
    int n = 0, nerr = 0;

    for (int i = 1; i < argc; i++) {
        struct stat st;
        if (stat(argv[i], &st) != 0) {
            fprintf(stderr, "no such file or directory: %s\n", argv[i]);
            return 1;
        }
        if (!S_ISDIR(st.st_mode)) {
            run_file(argv[i]) ? n++ : nerr++;
            continue;
        }
        DIR* dir = opendir(argv[i]);
        struct dirent* ent;
        if (!dir) {
            fprintf(stderr, "cannot open directory %s\n", argv[i]);
            return 1;
        }
        while ((ent = readdir(dir))) {
            char path[2048];
            if (ent->d_name[0] == '.') {
                continue;
            }
            snprintf(path, sizeof(path), "%s/%s", argv[i], ent->d_name);
            if (stat(path, &st) == 0 && S_ISREG(st.st_mode)) {
                run_file(path) ? n++ : nerr++;
            }
        }
        closedir(dir);
    }
    printf("%d inputs, %d not replayed\n", n, nerr);
    return n > 0 && nerr == 0 ? 0 : 1;
}
