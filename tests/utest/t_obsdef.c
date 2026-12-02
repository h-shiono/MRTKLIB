/*------------------------------------------------------------------------------
 * unit test : signal plan selection idempotency and independence (#186, #600)
 *
 * apply_pppsig()/set_obsdef() select the bands of a signal plan. This test
 * guards that:
 *   - selection rebuilds from the default layout, so switching the selected
 *     2nd band restores a band a previous selection had trimmed (#186: before
 *     that fix a trimmed band stayed 0, which corrupted code2freq_idx() slot
 *     mapping after an rtkrcv restart);
 *   - mrtk_sigplan_default() returns a plan to the full multi-band layout;
 *   - a plan is per solver (#600): selecting bands in one plan leaves another
 *     plan, a never-built (zero) plan and the NULL plan at the default layout.
 * Uses explicit checks (not assert) so it is robust under -DNDEBUG.
 *-----------------------------------------------------------------------------*/
#include <stdio.h>
#include <string.h>

#include "mrtklib/rtklib.h"

static int fails = 0;

#define CHECK(cond, msg)                 \
    do {                                 \
        if (!(cond)) {                   \
            printf("FAIL: %s\n", (msg)); \
            fails++;                     \
        } else {                         \
            printf("ok  : %s\n", (msg)); \
        }                                \
    } while (0)

static int gal(const mrtk_sigplan_t* p, int idx) { return freq_idx2freq_num(SYS_GAL, idx, p); }
static int gps(const mrtk_sigplan_t* p, int idx) { return freq_idx2freq_num(SYS_GPS, idx, p); }

int main(void) {
    mrtk_sigplan_t plan, other, zero;
    int pppsig[5];

    /* 1. default layout */
    mrtk_sigplan_default(&plan);
    CHECK(gal(&plan, 0) == 1 && gal(&plan, 1) == 5 && gal(&plan, 2) == 7 && gal(&plan, 3) == 6 && gal(&plan, 4) == 8,
          "GAL default = E1,E5a,E5b,E6,E5ab");
    CHECK(gps(&plan, 0) == 1 && gps(&plan, 1) == 2 && gps(&plan, 2) == 5, "GPS default = L1,L2,L5");
    other = plan;

    /* 2. select GAL E1-E5b (pppsig[2]=1) and GPS L1-L5 (pppsig[0]=1) */
    pppsig[0] = 1;
    pppsig[1] = 0;
    pppsig[2] = 1;
    pppsig[3] = 0;
    pppsig[4] = 0;
    apply_pppsig(&plan, pppsig);
    CHECK(gal(&plan, 0) == 1 && gal(&plan, 1) == 7 && gal(&plan, 2) == 0, "GAL E1-E5b: idx1=E5b(7), idx2 trimmed");
    CHECK(gps(&plan, 0) == 1 && gps(&plan, 1) == 5 && gps(&plan, 2) == 0, "GPS L1-L5: idx1=L5(5), idx2 trimmed");

    /* 3. #186 idempotency: switch GAL to E1-E5a and GPS to L1-L2 from the trimmed
     *    state. The restored band must reappear (not stay 0). */
    pppsig[0] = 0;
    pppsig[2] = 0;
    apply_pppsig(&plan, pppsig);
    CHECK(gal(&plan, 1) == 5, "GAL E1-E5a after E1-E5b: idx1 restored to E5a(5), not 0");
    CHECK(gps(&plan, 1) == 2, "GPS L1-L2 after L1-L5: idx1 restored to L2(2), not 0");

    /* 4. #600: the selection stays in its plan */
    pppsig[0] = 1;
    pppsig[2] = 1;
    apply_pppsig(&plan, pppsig); /* leave the plan trimmed */
    memset(&zero, 0, sizeof(zero));
    CHECK(gal(&other, 1) == 5 && gal(&other, 2) == 7 && gps(&other, 2) == 5, "a second plan keeps the default layout");
    CHECK(gal(&zero, 1) == 5 && gal(&zero, 4) == 8 && gps(&zero, 2) == 5, "a never-built plan is the default layout");
    CHECK(gal(NULL, 1) == 5 && gal(NULL, 4) == 8 && gps(NULL, 2) == 5, "the NULL plan is the default layout");
    CHECK(freq_num2freq_idx(SYS_GPS, 5, &plan) == 1 && freq_num2freq_idx(SYS_GPS, 5, &other) == 2 &&
              freq_num2freq_idx(SYS_GPS, 2, &plan) == -1,
          "freq_num2freq_idx follows the plan it is given");
    CHECK(freq_num2freq(SYS_GPS, 2, 0, &plan) == 0.0 && freq_num2freq(SYS_GPS, 2, 0, &other) == FREQ2 &&
              freq_num2freq(SYS_GPS, 2, 0, NULL) == FREQ2,
          "a band has a frequency only in a plan that has a slot for it");

    /* 5. mrtk_sigplan_default() restores the full multi-band layout from any state */
    mrtk_sigplan_default(&plan);
    CHECK(gal(&plan, 1) == 5 && gal(&plan, 2) == 7 && gal(&plan, 3) == 6 && gal(&plan, 4) == 8,
          "mrtk_sigplan_default restores GAL E5a/E5b/E6/E5ab");
    CHECK(gps(&plan, 2) == 5, "mrtk_sigplan_default restores GPS L5");

    if (fails) {
        printf("\n%d check(s) FAILED\n", fails);
        return 1;
    }
    printf("\nall signal plan #186/#600 checks passed\n");
    return 0;
}
