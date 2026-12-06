/*------------------------------------------------------------------------------
 * unit test : MADOCA-PPP L6D regions of pppiono_t, allocated when decoded (#331)
 *
 * pppiono_t held its 256 regions by value (about 125 MiB). It now holds
 * pointers: pppiono_set_region() allocates a region the first time it is
 * decoded and overwrites it afterwards, the area search skips the ids never
 * received, and pppiono_free() / freenav(nav, 0x80) release the regions with
 * the struct. Leaks are caught by the sanitizer job in CI.
 *
 * Explicit CHECK macro (not assert) so it is robust under -DNDEBUG.
 *-----------------------------------------------------------------------------*/
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "mrtklib/rtklib.h"

/* no public header declares it; mrtk_rtkpos.c does the same */
extern int miono_get_corr(const double* rr, nav_t* nav);

static int fails = 0;

#define CHECK(cond, msg)                 \
    do {                                 \
        if (!(cond)) {                   \
            printf("FAIL: %s\n", (msg)); \
            fails++;                     \
        }                                \
    } while (0)

/* a region with one rectangular area of 5 x 5 deg half span around (lat, lon),
 * and a constant STEC of `stec` TECU for G01 */
static void make_region(miono_region_t* re, int anum, double lat, double lon, double stec) {
    miono_area_t* a = re->area + anum;

    memset(re, 0, sizeof(*re));
    re->rvalid = 1;
    re->narea = 1;
    a->avalid = 1;
    a->sid = 0;
    a->type = 0;
    a->ref[0] = lat;
    a->ref[1] = lon;
    a->span[0] = a->span[1] = 5.0;
    a->sat[0].t0.time = 1700000000;
    a->sat[0].sqi = 9;
    a->sat[0].coef[0] = stec;
}

static int count_regions(const pppiono_t* p) {
    int i, n = 0;
    for (i = 0; i < MIONO_MAX_RID; i++) {
        if (p->re[i]) n++;
    }
    return n;
}

int main(void) {
    nav_t* nav = (nav_t*)calloc(1, sizeof(nav_t));
    miono_region_t* re = (miono_region_t*)malloc(sizeof(miono_region_t));
    const miono_region_t* first;
    const double fact = 40.31E16 / FREQ1 / FREQ1;
    double llh[3] = {35.0 * D2R, 139.0 * D2R, 0.0}, rr[3];

    if (!nav || !re || !(nav->pppiono = (pppiono_t*)calloc(1, sizeof(pppiono_t)))) {
        printf("FAIL: memory allocation\n");
        return 1;
    }
    pos2ecef(llh, rr);

    /* the struct no longer embeds the regions */
    CHECK(sizeof(pppiono_t) < 64 * 1024, "pppiono_t under 64 KiB");

    /* no region received: nothing to search, nothing allocated */
    CHECK(miono_get_corr(rr, nav) == 0, "no correction without a region");
    CHECK(count_regions(nav->pppiono) == 0, "search allocates nothing");

    /* region ID out of range */
    make_region(re, 0, 35.0, 139.0, 10.0);
    CHECK(pppiono_set_region(nav->pppiono, -1, re) == 0, "rid -1 refused");
    CHECK(pppiono_set_region(nav->pppiono, MIONO_MAX_RID, re) == 0, "rid 256 refused");
    CHECK(count_regions(nav->pppiono) == 0, "refused rid allocates nothing");

    /* first and last region ID; the rover is in the area of the last one only */
    make_region(re, 0, -30.0, 20.0, 99.0);
    CHECK(pppiono_set_region(nav->pppiono, 0, re) == 1, "rid 0 stored");
    make_region(re, MIONO_MAX_ANUM - 1, 35.0, 139.0, 10.0);
    CHECK(pppiono_set_region(nav->pppiono, MIONO_MAX_RID - 1, re) == 1, "rid 255 stored");
    CHECK(count_regions(nav->pppiono) == 2, "two regions allocated");
    CHECK(nav->pppiono->re[0] && nav->pppiono->re[MIONO_MAX_RID - 1], "rid 0 and 255 allocated");
    CHECK(nav->pppiono->re[MIONO_MAX_RID - 1] != re && !memcmp(nav->pppiono->re[MIONO_MAX_RID - 1], re, sizeof(*re)),
          "region stored as a copy");

    CHECK(miono_get_corr(rr, nav) == 1, "correction from rid 255");
    CHECK(nav->pppiono->rid == MIONO_MAX_RID - 1 && nav->pppiono->anum == MIONO_MAX_ANUM - 1,
          "selected region and area");
    CHECK(nav->pppiono->corr.t0[0].time == 1700000000, "G01 correction time");
    CHECK(fabs(nav->pppiono->corr.dly[0] - fact * 10.0) < 1E-12, "G01 delay of 10 TECU");
    CHECK(nav->pppiono->corr.t0[1].time == 0, "G02 has no correction");

    /* the same region ID again: same block, new content */
    first = nav->pppiono->re[MIONO_MAX_RID - 1];
    make_region(re, 3, 35.0, 139.0, 20.0);
    CHECK(pppiono_set_region(nav->pppiono, MIONO_MAX_RID - 1, re) == 1, "rid 255 stored again");
    CHECK(nav->pppiono->re[MIONO_MAX_RID - 1] == first, "region block reused");
    CHECK(count_regions(nav->pppiono) == 2, "still two regions");
    CHECK(miono_get_corr(rr, nav) == 1 && nav->pppiono->anum == 3, "new area selected");
    CHECK(fabs(nav->pppiono->corr.dly[0] - fact * 20.0) < 1E-12, "G01 delay of 20 TECU");

    /* a region received as invalid is kept but not used */
    make_region(re, 3, 35.0, 139.0, 30.0);
    re->rvalid = 0;
    CHECK(pppiono_set_region(nav->pppiono, MIONO_MAX_RID - 1, re) == 1, "invalid region stored");
    CHECK(miono_get_corr(rr, nav) == 0, "invalid region not used");

    /* release through freenav(); pppiono_free(NULL) is a no-op */
    freenav(nav, 0x80);
    CHECK(nav->pppiono == NULL, "freenav clears the pointer");
    pppiono_free(nav->pppiono);

    free(re);
    free(nav);

    printf("%s: utest_pppiono_region (%d failures)\n", fails ? "FAILED" : "OK", fails);
    return fails ? 1 : 0;
}
