/*------------------------------------------------------------------------------
 * Unit test for the PPP code weight of the GPS semi-codeless P(Y) code (#616).
 *-----------------------------------------------------------------------------*/
#include <assert.h>
#include <math.h>
#include <stdio.h>

#include "mrtklib/rtklib.h"

extern double ppp_varerr(int sat, int sys, double el, int idx, int type, int code, const prcopt_t* opt);

/* variance ratio factor 1.5 / default for one measurement */
static double ratio(int sys, int idx, int type, int code, int ionoopt) {
    prcopt_t a = prcopt_default, b = prcopt_default;
    const double el = 30.0 * D2R;

    a.ionoopt = b.ionoopt = ionoopt;
    b.semicodeless_fact = 1.5;
    return ppp_varerr(1, sys, el, idx, type, code, &b) / ppp_varerr(1, sys, el, idx, type, code, &a);
}

int main(void) {
    const int semi[] = {CODE_L1P, CODE_L1Y, CODE_L1W, CODE_L2P, CODE_L2Y, CODE_L2W, CODE_L2D};
    const double tol = 1e-12;
    int i;

    assert(prcopt_default.semicodeless_fact == 1.0);

    /* GPS P(Y) code, uncombined: sigma x1.5 -> variance x2.25, phase unchanged */
    for (i = 0; i < (int)(sizeof(semi) / sizeof(semi[0])); i++) {
        assert(fabs(ratio(SYS_GPS, i < 3 ? 0 : 1, 1, semi[i], IONOOPT_EST) - 2.25) < tol);
        assert(fabs(ratio(SYS_GPS, i < 3 ? 0 : 1, 0, semi[i], IONOOPT_EST) - 1.0) < tol);
    }
    /* other GPS codes */
    assert(fabs(ratio(SYS_GPS, 0, 1, CODE_L1C, IONOOPT_EST) - 1.0) < tol);
    assert(fabs(ratio(SYS_GPS, 1, 1, CODE_L2L, IONOOPT_EST) - 1.0) < tol);
    assert(fabs(ratio(SYS_GPS, 1, 1, CODE_L2X, IONOOPT_EST) - 1.0) < tol);
    /* other systems: GLONASS P is an open code sharing CODE_L1P/L2P */
    assert(fabs(ratio(SYS_GLO, 0, 1, CODE_L1P, IONOOPT_EST) - 1.0) < tol);
    assert(fabs(ratio(SYS_GLO, 1, 1, CODE_L2P, IONOOPT_EST) - 1.0) < tol);
    assert(fabs(ratio(SYS_GAL, 1, 1, CODE_L5Q, IONOOPT_EST) - 1.0) < tol);
    assert(fabs(ratio(SYS_QZS, 1, 1, CODE_L2L, IONOOPT_EST) - 1.0) < tol);
    /* iono-free model */
    assert(fabs(ratio(SYS_GPS, 0, 1, CODE_L1W, IONOOPT_IFLC) - 1.0) < tol);
    assert(fabs(ratio(SYS_GPS, 1, 1, CODE_L2W, IONOOPT_IFLC) - 1.0) < tol);

    printf("t_ppp_varerr: OK\n");
    return 0;
}
