/*------------------------------------------------------------------------------
 * t_rinex_facility.c : CLAS L6 facility id on the RINEX 3 epoch line (#622)
 *
 * A VRS observation file written by claslib ssr2obs carries the CLAS L6
 * facility id after the satellite count of each epoch line (columns 36-37).
 * The two-channel VRS-RTK engine resets its filter when it changes, so the
 * reader must copy it into every observation of the epoch, and set 0 where the
 * field is blank (any other RINEX 3 file).
 *
 * Synthetic RINEX 3.04, G01 C1C/L1C:
 *   20:00:01  facility 3
 *   20:00:02  facility 3
 *   20:00:03  facility 2
 *   20:00:04  blank -> 0
 *
 * Explicit checks, not assert(), so the test also runs under -DNDEBUG.
 *-----------------------------------------------------------------------------*/
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "mrtklib/rtklib.h"

static int fails = 0;

#define CHECK(cond, msg)                 \
    do {                                 \
        if (!(cond)) {                   \
            printf("FAIL: %s\n", (msg)); \
            fails++;                     \
        }                                \
    } while (0)

static const char* FILE_IN = "t_rinex_facility.obs";

static void hdr(FILE* fp, const char* body, const char* label) { fprintf(fp, "%-60s%-20s\n", body, label); }

static int write_input(void) {
    static const int fac[4] = {3, 3, 2, -1}; /* -1: blank field */
    FILE* fp = fopen(FILE_IN, "w");
    int i;

    if (!fp) return 0;
    hdr(fp, "     3.04           OBSERVATION DATA    M", "RINEX VERSION / TYPE");
    hdr(fp, "VRS", "MARKER NAME");
    hdr(fp, "  -3957000.0000  3310000.0000  3737000.0000", "APPROX POSITION XYZ");
    hdr(fp, "G    2 C1C L1C", "SYS / # / OBS TYPES");
    hdr(fp, "  2025     6     6    20     0    1.0000000     GPS", "TIME OF FIRST OBS");
    hdr(fp, "", "END OF HEADER");
    for (i = 0; i < 4; i++) {
        if (fac[i] < 0) {
            fprintf(fp, "> 2025 06 06 20 00 %10.7f  0  2\n", 1.0 + i);
        } else {
            fprintf(fp, "> 2025 06 06 20 00 %10.7f  0  2 %1d\n", 1.0 + i, fac[i]);
        }
        fprintf(fp, "G01%14.3f  %14.3f  \n", 21000000.0 + i, 110000000.0 + i);
        fprintf(fp, "G02%14.3f  %14.3f  \n", 22000000.0 + i, 115000000.0 + i);
    }
    fclose(fp);
    return 1;
}

int main(void) {
    static const int expect[4] = {3, 3, 2, 0};
    obs_t obs = {0};
    char msg[64];
    int i;

    if (!write_input()) {
        printf("FAIL: cannot write %s\n", FILE_IN);
        return 1;
    }
    readrnx(FILE_IN, 2, "", &obs, NULL, NULL);
    CHECK(obs.n == 8, "readrnx: 8 observation records");
    for (i = 0; i < obs.n && i < 8; i++) {
        snprintf(msg, sizeof(msg), "record %d (epoch %d): facility %d, expected %d", i, i / 2, obs.data[i].facility,
                 expect[i / 2]);
        CHECK(obs.data[i].facility == expect[i / 2], msg);
        CHECK(obs.data[i].rcv == 2, "receiver number kept");
    }
    free(obs.data);
    remove(FILE_IN);

    if (fails) {
        printf("%d check(s) failed\n", fails);
        return 1;
    }
    printf("OK: facility id read from the RINEX 3 epoch line\n");
    return 0;
}
