/*------------------------------------------------------------------------------
 * t_sim_gmf.c : unit test of the Global Mapping Function of `mrtk sim`
 *
 * Copyright (C) 2026, MRTKLIB Contributors, All rights reserved.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * description : apps/sim/sim_gmf.c against the test case that the IERS
 *               Conventions software gives for its subroutine GMF, and against
 *               values of that subroutine (gmf.f, compiled as it is) at places
 *               and dates that the test case does not reach: the southern
 *               hemisphere has constants of its own.
 *
 *-----------------------------------------------------------------------------*/
#include <assert.h>
#include <math.h>
#include <stdio.h>

#include "mrtklib/mrtk_const.h"
#include "sim.h"

static void check(double lat, double lon, double hgt, double mjd, double el, double maph, double mapw) {
    double pos[3], h, w;
    sim_gmf_t gmf;

    pos[0] = lat;
    pos[1] = lon;
    pos[2] = hgt;
    sim_gmf_init(pos, &gmf);
    h = sim_gmf(&gmf, mjd, el, &w);
    printf("lat %.3f mjd %.2f el %.4f: %.15f %.15f\n", lat, mjd, el, h, w);
    assert(fabs(h / maph - 1.0) < 1E-13);
    assert(fabs(w / mapw - 1.0) < 1E-13);
}
int main(void) {
    /* the test case in the header of gmf.f */
    check(0.6708665767, -1.393397187, 844.715, 55055.0, PI / 2.0 - 1.278564131, 3.425245519339138678,
          3.449589116182419257);
    /* values of gmf.f */
    check(-0.6, 2.5, 120.0, 57023.25, 0.17453292519943295, 5.548520729796682, 5.659787560384758);
    check(-1.2, -1.0, 2500.0, 60000.0, 0.35, 2.892047315184396, 2.904760179611156);
    check(0.61, 2.356, 100.0, 61161.0, 0.17453292519943295, 5.550490347284315, 5.656595394057319);

    printf("%s : OK\n", __FILE__);
    return 0;
}
