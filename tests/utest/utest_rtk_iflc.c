/* RTK iono-free residuals: second frequency slot of each system (#676). Includes
 * the implementation to reach the private zdres_sat(). Synthetic observations.
 *
 * With nf = 2 Galileo has E5a in slot 1. zdres_sat() passed NF(opt), which is 1
 * for the iono-free combination, so it read slot 2 and left Galileo out. */
#include "../../src/pos/mrtk_rtkpos.c"

static int failed = 0;

#define RANGE 2.3E7
#define IONO_L1 5.0

/* residuals of one satellite whose second frequency is in `slot` */
static void run(const char* name, int sys, int nf, int slot, uint8_t code1, uint8_t code2, const nav_t* nav) {
    prcopt_t opt = prcopt_default;
    obsd_t obs = {0};
    double azel[2] = {0.0, 45.0 * D2R}, dant[NFREQPCV] = {0}, y[2] = {0}, freq[1] = {0}, f, iono;
    int i, idx[2] = {0, slot};
    uint8_t code[2] = {code1, code2};

    opt.nf = nf;
    opt.ionoopt = IONOOPT_IFLC;
    obs.sat = satno(sys, 11);
    for (i = 0; i < 2; i++) {
        f = sat2freq(obs.sat, code[i], nav);
        iono = IONO_L1 * SQR(FREQ1 / f);
        obs.code[idx[i]] = code[i];
        obs.P[idx[i]] = RANGE + iono;
        obs.L[idx[i]] = (RANGE - iono) * f / CLIGHT;
    }
    zdres_sat(0, RANGE - 1.0, &obs, nav, azel, dant, &opt, y, freq);

    /* the ionospheric delay cancels; the 1 m range offset remains */
    if (fabs(y[0] - 1.0) > 1e-5 || fabs(y[1] - 1.0) > 1e-5) {
        printf("FAIL %s: phase %.6f code %.6f, expected 1.0\n", name, y[0], y[1]);
        failed++;
    }
}

int main(void) {
    nav_t* nav = (nav_t*)calloc(1, sizeof(nav_t));

    if (!nav) {
        return 1;
    }
    run("GPS nf=2", SYS_GPS, 2, 1, CODE_L1C, CODE_L2W, nav);
    run("GAL nf=2", SYS_GAL, 2, 1, CODE_L1X, CODE_L5X, nav);
    run("GPS nf=3", SYS_GPS, 3, 1, CODE_L1C, CODE_L2W, nav);
    run("GAL nf=3", SYS_GAL, 3, 2, CODE_L1X, CODE_L5X, nav);
    free(nav);

    if (failed) {
        printf("%d check(s) failed\n", failed);
        return 1;
    }
    printf("utest_rtk_iflc: all checks passed\n");
    return 0;
}
