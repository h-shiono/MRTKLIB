/*------------------------------------------------------------------------------
 * t_rinex_glut.c : sign of the GLUT time offset in a RINEX 3 header (#836)
 *
 * The GLUT line of TIME SYSTEM CORR holds +tau_C up to RINEX 3.02 and -tau_C
 * from 3.03 on. The writer switched the sign, but the reader took -tau_C for
 * every version, so MRTKLIB did not read back its own 3.02 files.
 *
 * Explicit checks, not assert(), so the test also runs under -DNDEBUG.
 *-----------------------------------------------------------------------------*/
#include <stdio.h>
#include <stdlib.h>

#include "mrtklib/rtklib.h"

static int fails = 0;

#define CHECK(cond, msg)                 \
    do {                                 \
        if (!(cond)) {                   \
            printf("FAIL: %s\n", (msg)); \
            fails++;                     \
        }                                \
    } while (0)

static const char* file = "t_rinex_glut.nav";

/* tau_C of the header in the file, 0 if it has no GLUT line */
static double read_tau_c(void) {
    nav_t* nav = (nav_t*)calloc(1, sizeof(nav_t)); /* large: heap only */
    double tau_c;

    if (!nav) {
        printf("FAIL: setup\n");
        exit(1);
    }
    readrnx(file, 1, "", NULL, nav, NULL);
    tau_c = nav->utc_glo[0];
    freenav(nav, 0xFF);
    free(nav);
    return tau_c;
}

/* the same GLUT value under a header of each version */
static void test_read(void) {
    static const struct {
        const char* ver;
        double tau_c;
    } cases[] = {{"3.00", 3.2596290112E-09},  {"3.01", 3.2596290112E-09},  {"3.02", 3.2596290112E-09},
                 {"3.03", -3.2596290112E-09}, {"3.04", -3.2596290112E-09}, {"3.05", -3.2596290112E-09}};
    char msg[64];
    int i;

    for (i = 0; i < (int)(sizeof(cases) / sizeof(*cases)); i++) {
        FILE* fp = fopen(file, "w");

        fprintf(fp, "     %s           N: GNSS NAV DATA    M: MIXED            RINEX VERSION / TYPE\n", cases[i].ver);
        fprintf(fp, "GLUT  3.2596290112E-09 0.000000000E+00      0 2409          TIME SYSTEM CORR\n");
        fprintf(fp, "                                                            END OF HEADER\n");
        fclose(fp);
        sprintf(msg, "read %s: tau_C", cases[i].ver);
        CHECK(read_tau_c() == cases[i].tau_c, msg);
        remove(file);
    }
}

/* tau_C written by outrnxnavh() in each version and read back */
static void test_round_trip(void) {
    static const int vers[] = {300, 301, 302, 303, 304, 305};
    const double tau_c = -3.259629011E-09; /* the writer keeps 10 digits */
    rnxopt_t* opt = (rnxopt_t*)calloc(1, sizeof(rnxopt_t));
    nav_t* nav = (nav_t*)calloc(1, sizeof(nav_t));
    char msg[64];
    int i;

    if (!opt || !nav) {
        printf("FAIL: setup\n");
        exit(1);
    }
    nav->utc_glo[0] = tau_c;
    opt->navsys = SYS_ALL;
    opt->outtime = 1;

    for (i = 0; i < (int)(sizeof(vers) / sizeof(*vers)); i++) {
        FILE* fp = fopen(file, "w");

        opt->rnxver = vers[i];
        outrnxnavh(fp, opt, nav);
        fclose(fp);
        sprintf(msg, "write and read %.2f: tau_C", vers[i] / 100.0);
        CHECK(fabs(read_tau_c() - tau_c) < 1E-18, msg);
        remove(file);
    }
    free(opt);
    free(nav);
}

int main(void) {
    test_read();
    test_round_trip();
    printf("%s\n", fails ? "FAILED" : "all checks passed");
    return fails ? 1 : 0;
}
