/*------------------------------------------------------------------------------
 * unit test : seleph() with an SSR IODE takes the message the IODE refers to
 *             (#547)
 *
 * RINEX 4 navigation files carry GPS/QZSS CNAV/CNV2 records with a pseudo-IODE
 * (toes / 300 % 256) and BDS CNV1-3 records whose toe equals that of D1. SSR
 * corrections (CLAS, MADOCA-PPP with anme = 0, ...) refer to GPS/QZSS LNAV and
 * BDS D1/D2, so with iode >= 0 only those match, in nav->eph[] and in the
 * eph_prev[] fallback, and there is no fallback to another message type.
 * Without an IODE (iode = -1) the selection is unchanged.
 *-----------------------------------------------------------------------------*/
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "mrtklib/rtklib.h"

static gtime_t t0(void) {
    double ep[6] = {2026, 11, 8, 0, 0, 0};
    return epoch2time(ep);
}

static eph_t mkeph(int sat, int type, int iode, gtime_t toe, double toes, double dttr) {
    eph_t e = {0};
    e.sat = sat;
    e.type = type;
    e.iode = iode;
    e.toe = toe;
    e.toes = toes;
    e.ttr = timeadd(toe, dttr);
    return e;
}

/* GPS / QZSS: CNAV/CNV2 with the same (pseudo-)IODE as LNAV, sorted first */
static void test_gps_qzs(nav_t* nav) {
    static const int sys[2] = {SYS_GPS, SYS_QZS};
    static const int prn[2] = {5, 194};
    gtime_t toe = t0(), time = timeadd(toe, 600.0);
    eph_t eph[3];
    int k, sat;

    for (k = 0; k < 2; k++) {
        sat = satno(sys[k], prn[k]);
        eph[0] = mkeph(sat, 1, 0, toe, 0.0, -60.0); /* CNAV, pseudo-IODE 0 */
        eph[1] = mkeph(sat, 2, 0, toe, 0.0, -30.0); /* CNV2 */
        eph[2] = mkeph(sat, 0, 0, toe, 0.0, 0.0);   /* LNAV, IODE 0 */
        nav->eph = eph;
        nav->n = 3;
        assert(seleph(time, sat, 0, nav) == &eph[2]);

        nav->n = 2; /* no LNAV: no fallback to CNAV/CNV2 */
        assert(seleph(time, sat, 0, nav) == NULL);
        assert(seleph(time, sat, -1, nav) != NULL); /* broadcast use unchanged */
    }
    nav->eph = NULL;
    nav->n = 0;
}

/* BDS: CNV1-3 with the same toe as D1 (and earlier ttr, sorted first) */
static void test_bds(nav_t* nav) {
    gtime_t toe = t0(), time = timeadd(toe, 600.0);
    double toes = 345600.0; /* toes % 2048 = 1536 = IODE 192 * 8 */
    int sat = satno(SYS_CMP, 28);
    eph_t eph[4];

    eph[0] = mkeph(sat, 4, 99, toe, toes, -60.0); /* CNV3 */
    eph[1] = mkeph(sat, 2, 99, toe, toes, -50.0); /* CNV1 */
    eph[2] = mkeph(sat, 3, 99, toe, toes, -40.0); /* CNV2 */
    eph[3] = mkeph(sat, 0, 1, toe, toes, 0.0);    /* D1 */
    nav->eph = eph;
    nav->n = 4;
    assert(getseleph(nav, SYS_CMP) == 0);
    assert(seleph(time, sat, 192, nav) == &eph[3]);

    nav->n = 3; /* no D1: no fallback to CNV1-3 */
    assert(seleph(time, sat, 192, nav) == NULL);

    /* PPP-B2b (sel = 1) still matches the B-CNAV records by their IODE */
    setseleph(nav, SYS_CMP, 1);
    assert(seleph(time, sat, 99, nav) == &eph[1]);
    setseleph(nav, SYS_CMP, 0);
    nav->eph = NULL;
    nav->n = 0;
}

/* eph_prev[] fallback: the same message-type check */
static void test_eph_prev(nav_t* nav) {
    gtime_t toe = t0(), time = timeadd(toe, 600.0);
    double toes = 345600.0;
    int g05 = satno(SYS_GPS, 5), c28 = satno(SYS_CMP, 28);
    eph_t cur[2];

    nav->eph_prev = (eph_t*)calloc(2 * MAXSAT, sizeof(eph_t));
    assert(nav->eph_prev);

    /* the current records have another IODE / toe, so only eph_prev can match */
    cur[0] = mkeph(g05, 0, 7, toe, 0.0, 0.0);
    cur[1] = mkeph(c28, 0, 1, toe, toes + 3600.0, 0.0);
    nav->eph = cur;
    nav->n = 2;

    nav->eph_prev[g05 - 1] = mkeph(g05, 1, 0, toe, 0.0, 0.0); /* CNAV */
    assert(seleph(time, g05, 0, nav) == NULL);
    nav->eph_prev[g05 - 1].type = 0; /* LNAV */
    assert(seleph(time, g05, 0, nav) == &nav->eph_prev[g05 - 1]);

    nav->eph_prev[c28 - 1] = mkeph(c28, 4, 99, toe, toes, 0.0); /* CNV3 */
    assert(seleph(time, c28, 192, nav) == NULL);
    nav->eph_prev[c28 - 1].type = 0; /* D1 */
    assert(seleph(time, c28, 192, nav) == &nav->eph_prev[c28 - 1]);

    free(nav->eph_prev);
    nav->eph_prev = NULL;
    nav->eph = NULL;
    nav->n = 0;
}

int main(void) {
    nav_t* nav = (nav_t*)calloc(1, sizeof(nav_t)); /* large: heap only */

    assert(nav);
    test_gps_qzs(nav);
    test_bds(nav);
    test_eph_prev(nav);
    free(nav);
    printf("t_seleph_ssr: OK\n");
    return 0;
}
