/* PPP-AR partial AR: which satellite is excluded after lambda() fails (#611).
 * Includes the implementation to reach the private search_amb_lambda() and
 * exc_sat_par(). No captured receiver data used.
 *
 * The lowest pair is not part of the searched subset but carries a stale flag,
 * which must not decide the exclusion. */
#include "../../src/pos/mrtk_ppp_ar.c"

static int failed = 0;

#define NS 5
#define NA (NS - 1) /* searched subset: all pairs but the lowest */

static void check(const char* name, int ok) {
    if (!ok) {
        printf("FAIL %s\n", name);
        failed++;
    }
}

/* Search with the given float ambiguity and variance, then exclude one pair.
 * Returns the index of the excluded pair, -1 if none, -2 if several. */
static int run(double amb, double var) {
    int sat1[NS], sat2[NS], sat1s[NS], sat2s[NS], frqs[NS] = {0}, flag[MAXSAT] = {0};
    double el1[NS], el2[NS], a[NS], N[NS * 2] = {0}, Q[NS * NS] = {0};
    rtk_t* rtk = calloc(1, sizeof(rtk_t));
    rtk->opt = prcopt_default;

    /* descending elevation, as gen_sat_sd() makes them */
    for (int i = 0; i < NS; i++) {
        sat1[i] = sat1s[i] = satno(SYS_GPS, i + 2);
        sat2[i] = sat2s[i] = satno(SYS_GPS, 1);
        el1[i] = (70.0 - 10.0 * i) * D2R;
        el2[i] = 80.0 * D2R;
        a[i] = amb;
    }
    for (int i = 0; i < NA; i++) {
        Q[i + i * NA] = var;
    }
    flag[sat1[NS - 1] - 1] = 1; /* stale */

    int nfix = search_amb_lambda(rtk, NULL, 0, NULL, sat1s, sat2s, frqs, NULL, NULL, NULL, Q, a, N, NA, flag);
    check("failed search fixes nothing", nfix == 0);
    exc_sat_par(rtk, sat1, sat2, el1, el2, NS, flag);
    free(rtk);

    int idx = -1;
    for (int i = 0; i < NS; i++) {
        if (!sat1[i]) {
            idx = idx == -1 ? i : -2;
        }
    }
    return idx;
}

int main(void) {
    check("LD factorisation error: lowest pair of the subset excluded", run(0.1, 0.0) == NA - 1);
    check("zero residual: lowest pair of the subset excluded", run(3.0, 1e-4) == NA - 1);
    check("NaN ambiguity: lowest pair of the subset excluded", run(NAN, 1e-4) == NA - 1);

    /* nothing flagged: nothing excluded */
    int sat1[1] = {satno(SYS_GPS, 2)}, sat2[1] = {satno(SYS_GPS, 1)}, flag[MAXSAT] = {0};
    double el1[1] = {0.5}, el2[1] = {1.0};
    exc_sat_par(NULL, sat1, sat2, el1, el2, 1, flag);
    check("nothing flagged: nothing excluded", sat1[0] != 0);

    if (failed) {
        printf("utest_ppp_ar_exc_sat: %d check(s) FAILED\n", failed);
        return 1;
    }
    printf("utest_ppp_ar_exc_sat: all checks passed\n");
    return 0;
}
