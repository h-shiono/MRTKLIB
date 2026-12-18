/*------------------------------------------------------------------------------
 * Unit test for the PPP geometry-free slip test with the observation interval (#802).
 *-----------------------------------------------------------------------------*/
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "mrtklib/rtklib.h"

extern int ppp_gfslip(ssat_t* ssat, int f, gtime_t time, double g1, double thres);

static const double thres = 0.05;
static ssat_t ssat;
static double t0, g;

/* next epoch: advance by dt seconds and change the geometry-free phase by dg */
static int step(double dt, double dg) {
    double ep[] = {2026, 5, 5, 0, 0, 0};
    t0 += dt;
    g += dg;
    return ppp_gfslip(&ssat, 1, timeadd(epoch2time(ep), t0), g, thres);
}
static void reset(void) {
    memset(&ssat, 0, sizeof(ssat));
    t0 = 0.0;
    g = 1.0;
    assert(!step(0.0, 0.0)); /* first value: nothing to compare */
}

int main(void) {
    /* 30 s: the fixed threshold, as upstream */
    reset();
    assert(!step(30.0, 0.04));
    assert(step(30.0, 0.06));
    assert(!step(30.0, 0.04));
    assert(step(30.0, 0.06)); /* a steady rate is not removed at 30 s */

    /* 120 s: the rate of the previous interval explains a steady ionospheric change */
    reset();
    assert(step(120.0, 0.10)); /* no rate yet: fixed threshold */
    assert(!step(120.0, 0.10));
    assert(!step(120.0, 0.12));
    assert(step(120.0, 0.10 + 0.19)); /* one L1 cycle on top */
    assert(step(120.0, 0.10));        /* rate learned over the slip: flagged again */
    assert(!step(120.0, 0.10));

    /* a long previous interval does not make the current one long */
    reset();
    assert(step(120.0, 0.10));
    assert(!step(120.0, 0.10));
    assert(step(30.0, 0.06)); /* 0.06 - 0.10 / 120 * 30 = 0.035, but the interval is 30 s */

    /* a short previous interval gives no rate */
    reset();
    assert(!step(30.0, 0.04));
    assert(step(120.0, 0.10)); /* the 30 s rate is not extrapolated */
    assert(!step(120.0, 0.10));

    /* time tags slightly off the second count as 30 s */
    reset();
    assert(!step(30.043, 0.04));
    assert(step(30.043, 0.06));

    /* backward pass: negative intervals */
    reset();
    assert(step(-120.0, 0.10));
    assert(!step(-120.0, 0.10));
    assert(step(-120.0, 0.10 + 0.19));

    /* jumps within the threshold never count, whatever the rate */
    reset();
    assert(step(120.0, 0.30));
    assert(!step(120.0, 0.04));

    printf("%s : OK\n", __FILE__);
    return 0;
}
