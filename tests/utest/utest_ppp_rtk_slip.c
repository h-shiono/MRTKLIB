/* PPP-RTK cycle-slip flag must stay inside ssat_t.slip[NFREQ].
 *
 * Observations have NFREQ+NEXOBS slots. detslp_ll() used to index slip[]
 * with opt.nf, so a slip on the first extra slot wrote the next field
 * (half[0]). Includes the engine to reach the private detslp_ll(). No
 * captured receiver data used.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../src/pos/mrtk_ppp_rtk.c"

int main(void) {
#if NEXOBS < 1
    printf("skip: NEXOBS=0\n");
    return 0;
#endif
    rtk_t* rtk = calloc(1, sizeof(*rtk));
    obsd_t obs = {0};

    if (!rtk) {
        printf("FAIL calloc\n");
        return 1;
    }
    rtk->opt.nf = NFREQ + 1;
    obs.sat = 1;
    obs.L[NFREQ] = 1.0;
    obs.LLI[NFREQ] = 1;
    rtk->ssat[0].half[0] = 0x5A;

    detslp_ll(rtk, &obs, 1);
    if (rtk->ssat[0].half[0] != 0x5A) {
        printf("FAIL extra slot wrote half[0]=%02x\n", rtk->ssat[0].half[0]);
        free(rtk);
        return 1;
    }

    memset(&obs, 0, sizeof(obs));
    obs.sat = 1;
    obs.L[NFREQ - 1] = 1.0;
    obs.LLI[NFREQ - 1] = 1;
    detslp_ll(rtk, &obs, 1);
    if (rtk->ssat[0].slip[NFREQ - 1] != 1) {
        printf("FAIL slip[%d]=%u, expected 1\n", NFREQ - 1, rtk->ssat[0].slip[NFREQ - 1]);
        free(rtk);
        return 1;
    }

    free(rtk);
    printf("ok\n");
    return 0;
}
