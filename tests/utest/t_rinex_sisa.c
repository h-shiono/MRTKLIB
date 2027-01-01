/*------------------------------------------------------------------------------
 * RINEX NAV: every Galileo SISA index must survive a write and read.
 *-----------------------------------------------------------------------------*/
#include <stdio.h>
#include <stdlib.h>

#include "mrtklib/rtklib.h"

int main(void) {
    const char* file = "t_rinex_sisa.nav";
    rnxopt_t* opt = (rnxopt_t*)calloc(1, sizeof(rnxopt_t));
    nav_t* nav = (nav_t*)calloc(1, sizeof(nav_t));
    eph_t eph = {0};
    FILE* fp;
    int i, want, fails = 0;

    if (!opt || !nav || !(fp = fopen(file, "w"))) {
        printf("FAIL: setup\n");
        free(opt);
        free(nav);
        return 1;
    }
    opt->rnxver = 304;
    opt->navsys = SYS_GAL;
    outrnxnavh(fp, opt, nav);
    eph.sat = satno(SYS_GAL, 1);
    eph.code = 513; /* I/NAV E1-B */
    eph.week = 2350;
    eph.A = 29600000.0;
    /* 0..125 are defined. 255 (NAPA) is written as -1 m. */
    for (i = 0; i <= 126; i++) {
        eph.sva = i == 126 ? 255 : i;
        eph.toes = 600.0 * i;
        eph.toc = eph.toe = eph.ttr = gpst2time(eph.week, eph.toes);
        outrnxnavb(fp, opt, &eph);
    }
    fclose(fp);
    readrnx(file, 1, "", NULL, nav, NULL);
    remove(file);

    if (nav->n != 127) {
        printf("FAIL: read %d ephemerides, expected 127\n", nav->n);
        fails++;
    }
    for (i = 0; i < nav->n; i++) {
        want = i == 126 ? 255 : i;
        if (nav->eph[i].sva != want) {
            printf("FAIL: SISA index %d read back as %d\n", want, nav->eph[i].sva);
            fails++;
        }
    }
    freenav(nav, 0xFF);
    free(nav);
    free(opt);
    return fails != 0;
}
