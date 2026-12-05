/* PPP-AR wavelengths (#496): from the observed signal of each slot, and from the
 * signal plan where the slot has no observation at this epoch.
 * Includes the implementation to reach the private get_wavelength(). No captured
 * receiver data used. */
#include "../../src/pos/mrtk_ppp_ar.c"

static int failed = 0;

static void check(const char* name, double lam, double freq) {
    if (fabs(lam - CLIGHT / freq) > 1e-12) {
        printf("FAIL %s: %.9f m, expected %.9f m\n", name, lam, CLIGHT / freq);
        failed++;
    }
}

int main(void) {
    nav_t* nav = calloc(1, sizeof(nav_t));
    obsd_t obs[2] = {{0}};
    double lam[NFREQ];
    int sat = satno(SYS_GPS, 2);

    /* default plan: GPS L1, L2, L5; the second slot holds L5 here */
    mrtk_sigplan_default(&nav->sigplan);
    obs[0].sat = (uint8_t)satno(SYS_GPS, 1);
    obs[1].sat = (uint8_t)sat;
    obs[1].code[0] = CODE_L1C;
    obs[1].code[1] = CODE_L5Q;

    get_wavelength(sat, obs, 2, nav, lam);
    check("observed L1", lam[0], FREQ1);
    check("observed code wins over the plan", lam[1], FREQ5);
    check("signal not observed: band of the plan", lam[2], FREQ5);

    obs[1].code[1] = CODE_NONE;
    get_wavelength(sat, obs, 2, nav, lam);
    check("second signal not observed: band of the plan", lam[1], FREQ2);

    get_wavelength(sat, obs, 1, nav, lam);
    check("satellite not observed: band of the plan", lam[1], FREQ2);

    free(nav);
    if (failed) {
        printf("utest_ppp_ar_wavelength: %d check(s) FAILED\n", failed);
        return 1;
    }
    printf("utest_ppp_ar_wavelength: ok\n");
    return 0;
}
