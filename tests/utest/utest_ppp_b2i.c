/* BeiDou B1I/B2I fallback in IGS iono-free PPP (#798). Include the
 * implementation to exercise the private corr_meas() without a test API. */
#include "../../src/pos/mrtk_ppp.c"

static int failed = 0;

/* A first-order ionospheric delay on code and the opposite advance on phase.
 * The combination must recover the two input ranges, in metres. */
static void set_observation(obsd_t* obs, int slot, uint8_t code, double freq) {
    double ion = 10.0 * SQR(FREQ1_CMP / freq);
    obs->code[slot] = code;
    obs->P[slot] = 24000000.0 + ion;
    obs->L[slot] = (24000100.0 - ion) * freq / CLIGHT;
}

static void check_pair(const nav_t* nav, const obsd_t* obs, const prcopt_t* opt, int expected) {
    double azel[2] = {0.0, 1.0}, ant[NFREQPCV] = {0.0}, L[NFREQ], P[NFREQ], Lc = 0.0, Pc = 0.0;
    int pair = -1;
    int ok = corr_meas(obs, nav, azel, opt, ant, ant, 0.0, L, P, &Lc, &Pc, 0, &pair);

    if (expected < 0) {
        if (ok) {
            printf("FAIL: formed a pair without a second carrier phase\n");
            failed++;
        }
        return;
    }
    if (!ok || pair != expected || !isfinite(Pc) || !isfinite(Lc) || fabs(Pc - 24000000.0) > 1E-6 ||
        fabs(Lc - 24000100.0) > 1E-6) {
        printf("FAIL: expected slot %d, got ok=%d pair=%d Pc=%.9f Lc=%.9f\n", expected, ok, pair, Pc, Lc);
        failed++;
    }
}

int main(void) {
    nav_t* nav = calloc(1, sizeof(*nav));
    obsd_t obs = {0};
    prcopt_t opt = {0};

    if (!nav) return 2;
    mrtk_sigplan_default(&nav->sigplan);
    opt.correction = CORR_IGS;
    opt.ionoopt = IONOOPT_IFLC;
    opt.nf = 2;
    obs.sat = satno(SYS_CMP, 10);
    set_observation(&obs, 0, CODE_L2I, FREQ1_CMP);
    set_observation(&obs, 2, CODE_L7I, FREQ2_CMP);
    check_pair(nav, &obs, &opt, 2); /* B1I + B2I, B3I absent */

    set_observation(&obs, 1, CODE_L6I, FREQ3_CMP);
    check_pair(nav, &obs, &opt, 1); /* prefer B3I when complete */
    obs.L[1] = 0.0;
    check_pair(nav, &obs, &opt, 2);
    obs.L[2] = 0.0;
    check_pair(nav, &obs, &opt, -1);

    free(nav);
    return failed ? 1 : 0;
}
