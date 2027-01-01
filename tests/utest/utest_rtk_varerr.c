/* RTK measurement error variance under unset error ratios (#556) and
 * unknown C/N0. Includes the implementation to reach the private varerr(). No
 * captured receiver data used.
 *
 * prcopt_default leaves eratio[2] at 0 ("same as L1"). Carrier phase must then
 * weigh like L1 phase (factor 1.0) and code like L1 code (eratio[0]); falling
 * back to eratio[0] for phase made 3rd-frequency phase 100^2 noisier. With
 * baseline and clock terms zero the variance scales exactly with fact^2, so
 * every check compares variances as ratios.
 *
 * The snr_error term is checked for C/N0 known and unknown at each receiver. */
#include "../../src/pos/mrtk_rtkpos.c"

static int failed = 0;

#define NFRQ 3
#define EL (45.0 * D2R)

/* f < nf: carrier phase of frequency f; f >= nf: code of frequency f - nf */
static double var(const prcopt_t* opt, int sys, int f) { return varerr(1, sys, EL, 45.0, 45.0, 0.0, 0.0, f, opt); }

static void check(const char* name, double got, double expected) {
    if (!(fabs(got - expected) <= 1e-12 * fabs(expected))) {
        printf("FAIL %s: ratio %.6g, expected %.6g\n", name, got, expected);
        failed++;
    }
}

static void run(int sys, const char* sname) {
    prcopt_t opt = prcopt_default;
    char name[128];

    opt.nf = NFRQ;

    /* defaults: eratio = {100, 100, 0} */
    snprintf(name, sizeof(name), "%s unset eratio[2] phase", sname);
    check(name, var(&opt, sys, 2) / var(&opt, sys, 0), 1.0);
    snprintf(name, sizeof(name), "%s unset eratio[2] code", sname);
    check(name, var(&opt, sys, NFRQ + 2) / var(&opt, sys, NFRQ + 0), 1.0);
    snprintf(name, sizeof(name), "%s eratio[1] = eratio[0] phase", sname);
    check(name, var(&opt, sys, 1) / var(&opt, sys, 0), 1.0);
    snprintf(name, sizeof(name), "%s L1 code / phase", sname);
    check(name, var(&opt, sys, NFRQ + 0) / var(&opt, sys, 0), 100.0 * 100.0);

    /* a configured ratio keeps its scaling relative to L1 */
    opt.eratio[2] = 300.0;
    snprintf(name, sizeof(name), "%s eratio[2] = 300 phase", sname);
    check(name, var(&opt, sys, 2) / var(&opt, sys, 0), 3.0 * 3.0);
    snprintf(name, sizeof(name), "%s eratio[2] = 300 code", sname);
    check(name, var(&opt, sys, NFRQ + 2) / var(&opt, sys, NFRQ + 0), 3.0 * 3.0);

    /* negative ratio is treated as unset as well */
    opt.eratio[2] = -1.0;
    snprintf(name, sizeof(name), "%s negative eratio[2] phase", sname);
    check(name, var(&opt, sys, 2) / var(&opt, sys, 0), 1.0);
    snprintf(name, sizeof(name), "%s negative eratio[2] code", sname);
    check(name, var(&opt, sys, NFRQ + 2) / var(&opt, sys, NFRQ + 0), 1.0);
}

static double var_snr(const prcopt_t* opt, double snr_rover, double snr_base) {
    return varerr(1, SYS_GPS, EL, snr_rover, snr_base, 0.0, 0.0, 0, opt);
}

/* snr_error: SNR = 0 is an unknown C/N0 and adds no term for that receiver */
static void run_snr(void) {
    prcopt_t opt = prcopt_default;
    double base, e2;

    opt.nf = NFRQ;
    opt.err[5] = 50.0;
    opt.err[6] = 0.0;
    base = var_snr(&opt, 45.0, 45.0);
    opt.err[6] = 0.003;
    e2 = opt.err[6] * opt.err[6];

    check("snr_error, C/N0 unknown at both", var_snr(&opt, 0.0, 0.0) / base, 1.0);
    check("snr_error, C/N0 unknown at rover", var_snr(&opt, 0.0, 40.0) / base, (base + e2 * 10.0) / base);
    check("snr_error, C/N0 unknown at base", var_snr(&opt, 40.0, 0.0) / base, (base + e2 * 10.0) / base);
    check("snr_error, C/N0 known at both", var_snr(&opt, 40.0, 30.0) / base, (base + e2 * 110.0) / base);
    check("snr_error, C/N0 above snr_max", var_snr(&opt, 55.0, 55.0) / base, (base + e2 * 2.0) / base);
}

int main(void) {
    run_snr();
    run(SYS_GPS, "GPS");
    run(SYS_GAL, "GAL");
    run(SYS_QZS, "QZS");

    if (failed) {
        printf("%d check(s) failed\n", failed);
        return 1;
    }
    printf("utest_rtk_varerr: all checks passed\n");
    return 0;
}
