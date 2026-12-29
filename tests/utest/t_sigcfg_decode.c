/*------------------------------------------------------------------------------
 * unit test : sigcfg-driven raw-decoder code selection (#189)
 *
 * Guards mrtk_sigcfg_freq_idx(), which lets [positioning].signals (sigcfg) drive
 * which obs code occupies a band's slot during raw decoding — e.g. GLONASS L2C/A
 * as the iono-free 2nd frequency without the legacy -RL2C receiver option.
 * Also sbf_has_code(), from which mrtk run warns about a listed code that SBF
 * input never has (#653).
 * Uses explicit checks (not assert) so it is robust under -DNDEBUG.
 *-----------------------------------------------------------------------------*/
#include <stdio.h>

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

int main(void) {
    /* full dual-frequency multi-GNSS list; GLONASS 2nd band = L2C/A (R2C) */
    const char* sigs[] = {"G1C", "G2W", "R1C", "R2C", "E1C", "E7Q", "J1C", "J2L"};
    mrtk_sigcfg_t cfg[MRTK_NSYS];
    mrtk_sigplan_t plan;
    int nf = 0;

    mrtk_sigplan_default(&plan);

    CHECK(mrtk_sigcfg_from_signals(sigs, 8, cfg, &nf) == 0, "parse signals list");
    CHECK(nf == 2, "derived nf == 2");

    /* mirror the real flow: the plan is built from sigcfg before decoding */
    CHECK(mrtk_sigcfg_to_obsdef(cfg, &plan) == 0, "apply sigcfg to the signal plan");

    /* GLONASS: L1 C/A -> slot 0; L2 C/A -> slot 1 (the #189 fix); L2P -> dropped */
    CHECK(mrtk_sigcfg_freq_idx(SYS_GLO, CODE_L1C, cfg, NEXOBS, &plan) == 0, "GLO L1C/A -> main slot 0");
    CHECK(mrtk_sigcfg_freq_idx(SYS_GLO, CODE_L2C, cfg, NEXOBS, &plan) == 1, "GLO L2C/A -> main slot 1 (R2C preferred)");
    CHECK(mrtk_sigcfg_freq_idx(SYS_GLO, CODE_L2P, cfg, NEXOBS, &plan) == -1,
          "GLO L2P -> dropped (not the preferred R2 code)");

    /* GPS: L2W selected (G2W) -> slot 1; L2L (2C-band, different code) -> dropped */
    CHECK(mrtk_sigcfg_freq_idx(SYS_GPS, CODE_L2W, cfg, NEXOBS, &plan) == 1, "GPS L2W -> main slot 1 (G2W preferred)");
    CHECK(mrtk_sigcfg_freq_idx(SYS_GPS, CODE_L2L, cfg, NEXOBS, &plan) == -1, "GPS L2L -> dropped (G2W preferred)");

    /* a constellation absent from the list yields NOOPINION (caller keeps -R/-G defaults) */
    CHECK(mrtk_sigcfg_freq_idx(SYS_CMP, CODE_L2I, cfg, NEXOBS, &plan) == MRTK_SIGCFG_NOOPINION,
          "BDS not configured -> NOOPINION (legacy fallback)");

    /* The same configured signal can occupy different BDS-2 and BDS-3 slots. */
    {
        const char* bds[] = {"C2I", "C7I"};
        CHECK(mrtk_sigcfg_from_signals(bds, 2, cfg, &nf) == 0, "parse BeiDou signals");
        CHECK(mrtk_sigcfg_to_obsdef(cfg, &plan) == 0, "apply BeiDou signals");
        CHECK(mrtk_sigcfg_freq_idx(SYS_CMP, CODE_L7I, cfg, NEXOBS, &plan) == 1, "BDS-3 slot for band 7");
        CHECK(mrtk_sigcfg_freq_idx(SYS_BD2, CODE_L7I, cfg, NEXOBS, &plan) == 2, "BDS-2 slot for band 7");
        CHECK(mrtk_sigcfg_freq_idx(SYS_BD2, CODE_L7Q, cfg, NEXOBS, &plan) == -1, "BDS-2 still prefers 7I");
        CHECK(mrtk_sigcfg_freq_idx(SYS_BD2, CODE_L6I, cfg, NEXOBS, &plan) == -1, "unselected BDS-2 band");
    }

    /* codes the SBF decoder can output (#653): Septentrio has QZSS L2C as 2L, so a
     * listed J2X would leave the band empty */
    CHECK(sbf_has_code(SYS_QZS, CODE_L2L) == 1, "SBF has J2L");
    CHECK(sbf_has_code(SYS_QZS, CODE_L2X) == 0, "SBF has no J2X");
    CHECK(sbf_has_code(SYS_GPS, CODE_L2W) == 1 && sbf_has_code(SYS_GLO, CODE_L2C) == 1, "SBF has G2W and R2C");
    CHECK(sbf_has_code(SYS_QZS, CODE_L2W) == 0, "a code of another system does not count (no J2W)");
    CHECK(sbf_has_code(SYS_QZS, CODE_L5Z) == 1, "highest signal number of the SBF signal table (J5Z)");
    CHECK(sbf_has_code(SYS_NONE, CODE_NONE) == 0 && sbf_has_code(SYS_GPS, CODE_NONE) == 0,
          "reserved table entries are not a signal");

    if (fails) {
        printf("\n%d check(s) FAILED\n", fails);
        return 1;
    }
    printf("\nall sigcfg-decode #189 checks passed\n");
    return 0;
}
