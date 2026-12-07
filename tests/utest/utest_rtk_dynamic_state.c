/* A zero velocity component must not shift the dynamic state layout (#645).
 * Include the implementation to test udpos() without receiver data. */
#include "../../src/pos/mrtk_rtkpos.c"

static int check(const char* name, int axis, double actual, double expected) {
    if (fabs(actual - expected) <= 1E-9) {
        return 0;
    }
    fprintf(stderr, "%s[%d]: got %.12g, expected %.12g\n", name, axis, actual, expected);
    return 1;
}

int main(void) {
    prcopt_t opt = prcopt_default;
    opt.mode = PMODE_KINEMA;
    opt.dynamics = 1;
    opt.nf = 1;
    opt.navsys = SYS_GPS;
    opt.thresar[1] = 10.0;

    rtk_t* rtk = calloc(1, sizeof(rtk_t));
    if (!rtk) {
        return 1;
    }
    rtkinit(rtk, &opt);
    const double seed[] = {-3961904.0, 3348994.0, 3698211.0, 0.0, 0.0, -3.0};
    memcpy(rtk->sol.rr, seed, sizeof(seed));
    udpos(rtk, 0.0);

    /* Stand in for a successful first measurement update. Use enough
     * nonzero ambiguities that the old code predicts with displaced states
     * rather than taking its fewer-than-nine-states early return. */
    const double acc[] = {2.0, -1.0, 0.5};
    const double ambiguity[] = {11.0, -17.0, 23.0};
    int bias[3];
    for (int i = 0; i < 3; i++) {
        rtk->P[i + i * rtk->nx] = 1.0;
        rtk->x[i + 6] = acc[i];
        bias[i] = IB(satno(SYS_GPS, i + 1), 0, &rtk->opt);
        initx(rtk, ambiguity[i], 1.0, bias[i]);
    }

    /* Second epoch, 2 s later: constant-acceleration prediction. */
    udpos(rtk, 2.0);
    const double expected_delta[] = {4.0, -2.0, -5.0};
    const double expected_velocity[] = {4.0, -2.0, -2.0};
    int failed = 0;
    for (int i = 0; i < 3; i++) {
        failed |= check("position increment", i, rtk->x[i] - seed[i], expected_delta[i]);
        failed |= check("velocity", i, rtk->x[i + 3], expected_velocity[i]);
        failed |= check("acceleration", i, rtk->x[i + 6], acc[i]);
        failed |= check("ambiguity", i, rtk->x[bias[i]], ambiguity[i]);
    }
    rtkfree(rtk);
    free(rtk);
    return failed;
}
