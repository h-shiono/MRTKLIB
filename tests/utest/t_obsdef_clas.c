/*------------------------------------------------------------------------------
 * unit test : observation slot set-up for a run, mrtk_apply_obsdef() (#535)
 *
 * The CLAS PPP-RTK / VRS-RTK engines address observation slots, and the
 * claslib layout puts GPS / QZSS L5 and Galileo E5a in slot 2. The layout
 * belongs to those engines: the mode selects it, not the application (#606).
 * This test guards that, for mode ppp-rtk and vrs-rtk:
 *   - the layout is applied over the signals list (list order does not matter);
 *   - nf follows the highest slot 0-2 the listed bands occupy, so an L1 + L5
 *     list needs no placeholder signal, E5b (slot 4) does not raise it, and an
 *     nf given apart from the list (mrtk post -f) is kept;
 *   - gps_frequency / qzs_frequency left unset (auto) resolve from the list:
 *     l1+l5 without L2, l1 for L1 only, unchanged when L2 is listed; an
 *     explicit value is kept;
 * and that loading options never touches the tables, while the SSR2OSR modes
 * (ssr2obs, ssr2osr, cssr2rtcm3: the OSR code indexes CSSR signals there) and
 * the other engines keep the list order, whatever the correction says.
 *-----------------------------------------------------------------------------*/
#include <stdio.h>

#include "mrtklib/mrtk_toml.h"
#include "mrtklib/rtklib.h"

#define FIXTURE "t_obsdef_clas_fixture.toml"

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

static int slot(const prcopt_t* opt, int sys, int idx) { return freq_idx2freq_num(sys, idx, &opt->sigplan); }

/* load a TOML body for a mode; the correction is not resolved (CORR_AUTO) */
static prcopt_t load_mode(const char* mode, const char* body) {
    prcopt_t prcopt;
    solopt_t solopt;
    filopt_t filopt;
    FILE* fp = fopen(FIXTURE, "w");

    if (fp) {
        fprintf(fp, "[positioning]\nmode = \"%s\"\n%s", mode, body);
        fclose(fp);
    }
    resetsysopts();
    loadopts_toml(FIXTURE, sysopts);
    getsysopts(&prcopt, &solopt, &filopt);
    remove(FIXTURE);
    return prcopt;
}
/* PPP-RTK options, correction resolved to qzs-clas as resolve_correction() would */
static prcopt_t load(const char* body) {
    prcopt_t prcopt = load_mode("ppp-rtk", body);

    prcopt.correction = CORR_QZS_CLAS;
    return prcopt;
}

int main(void) {
    prcopt_t opt, prev;
    const int flags = MRTK_OBSDEF_PPPSIG;

    /* L1 + L5 receiver (DATAGNSS MA-10P, #585) */
    opt = load("signals = [\"G1C\", \"G5Q\", \"E1X\", \"E5Q\", \"J1C\", \"J5Q\"]\n");
    CHECK(opt.sigcfg_set && opt.nf == 2, "L1+L5 list: nf 2 from the signal count");
    mrtk_apply_obsdef(&opt, flags);
    CHECK(slot(&opt, SYS_GPS, 1) == 2 && slot(&opt, SYS_GPS, 2) == 5, "L1+L5 list: GPS L5 in slot 2 (claslib layout)");
    CHECK(slot(&opt, SYS_QZS, 2) == 5 && slot(&opt, SYS_GAL, 2) == 5, "L1+L5 list: QZS L5 / GAL E5a in slot 2");
    CHECK(opt.nf == 3, "L1+L5 list: nf 3 without a placeholder");
    CHECK(opt.posopt[10] == 3 && opt.posopt[12] == 3, "L1+L5 list: gps/qzs_frequency auto -> l1+l5");

    /* bundled CLAS list: L2 listed, E5b at slot 4 */
    opt = load("signals = [\"G1C\", \"G2W\", \"E1C\", \"E5Q\", \"E7Q\", \"J1C\", \"J5Q\", \"J2X\"]\n");
    mrtk_apply_obsdef(&opt, flags);
    CHECK(opt.nf == 3, "bundled list: nf 3 (E5b in slot 4 ignored)");
    CHECK(opt.posopt[10] == 0 && opt.posopt[12] == 0, "bundled list: L2 listed, frequency pair left at the default");

    /* F9P list: L1 + L2, Galileo E1 + E5b */
    opt = load("signals = [\"G1C\", \"G2L\", \"E1C\", \"E7Q\", \"J1C\", \"J2L\"]\n");
    mrtk_apply_obsdef(&opt, flags);
    CHECK(opt.nf == 2, "F9P list: nf 2");

    /* single frequency */
    opt = load("signals = [\"G1C\", \"E1C\", \"J1C\"]\n");
    mrtk_apply_obsdef(&opt, flags);
    CHECK(opt.nf == 1 && opt.posopt[10] == 1 && opt.posopt[12] == 1, "L1 list: nf 1, frequency pair l1");

    /* explicit values are kept */
    opt = load(
        "signals = [\"G1C\", \"G5Q\", \"J1C\", \"J5Q\"]\n"
        "[positioning.corrections]\ngps_frequency = \"l1+l2\"\nqzs_frequency = \"auto\"\n");
    CHECK(opt.posopt[10] == 2 && opt.posopt[12] == 0, "gps_frequency l1+l2 and qzs_frequency auto parse");
    opt.nf = 1; /* as mrtk post -f 1 */
    mrtk_apply_obsdef(&opt, flags);
    CHECK(opt.posopt[10] == 2 && opt.posopt[12] == 3, "explicit gps_frequency kept, auto qzs_frequency resolved");
    CHECK(opt.nf == 1, "nf given apart from the signals list kept");

    /* an explicit nf equal to the signal count (mrtk post -f 2 on an L1 + L5 list) */
    opt = load("signals = [\"G1C\", \"G5Q\", \"E1X\", \"E5Q\", \"J1C\", \"J5Q\"]\n");
    opt.nf = 2;
    mrtk_apply_obsdef(&opt, flags | MRTK_OBSDEF_NF_SET);
    CHECK(opt.nf == 2, "explicit nf equal to the signal count kept (MRTK_OBSDEF_NF_SET)");

    /* loading options does not build a plan, and leaves a plan built before alone (#600) */
    opt = load("signals = [\"G1C\", \"G5Q\", \"E1X\", \"E5Q\", \"J1C\", \"J5Q\"]\n");
    mrtk_apply_obsdef(&opt, flags);
    prev = opt;
    opt = load("signals = [\"G1C\", \"G2W\", \"E1C\", \"E7Q\", \"J1C\", \"J2X\"]\n");
    CHECK(!opt.sigplan.set, "getsysopts does not build a plan");
    CHECK(slot(&prev, SYS_GPS, 2) == 5 && slot(&prev, SYS_GAL, 2) == 5, "getsysopts leaves a running plan alone");

    /* VRS-RTK is the other CLAS engine: same layout */
    opt = load_mode("vrs-rtk", "signals = [\"G1C\", \"G5Q\", \"E1X\", \"E5Q\", \"J1C\", \"J5Q\"]\n");
    opt.correction = CORR_QZS_CLAS;
    mrtk_apply_obsdef(&opt, flags);
    CHECK(slot(&opt, SYS_GPS, 2) == 5 && slot(&opt, SYS_GAL, 1) == 0 && slot(&opt, SYS_GAL, 2) == 5,
          "vrs-rtk: claslib layout (L5 / E5a in slot 2, Galileo slot 1 empty)");
    CHECK(opt.sigplan.qzs_l1_claslib == 1 && opt.nf == 3, "vrs-rtk: claslib QZSS L1 code order, nf 3");

    /* SSR2OSR mode, as ssr2obs / ssr2osr / cssr2rtcm3 call it (no flag, the
     * correction never resolved): list order, nf and frequency pair untouched */
    opt = load_mode("ssr2osr",
                    "signals = [\"G1C\", \"G2W\", \"G5X\", \"E1C\", \"E5Q\", \"E7Q\", \"J1C\", \"J5Q\", \"J2X\"]\n");
    CHECK(opt.correction == CORR_AUTO && opt.nf == 3, "ssr2osr: correction not resolved, nf 3 from the signal count");
    mrtk_apply_obsdef(&opt, 0);
    CHECK(slot(&opt, SYS_GAL, 1) == 5 && slot(&opt, SYS_GAL, 2) == 7,
          "ssr2osr: list order (Galileo E5a slot 1, E5b slot 2)");
    CHECK(slot(&opt, SYS_QZS, 1) == 5 && slot(&opt, SYS_QZS, 2) == 2,
          "ssr2osr: list order (QZSS L5 slot 1, L2 slot 2)");
    CHECK(opt.sigplan.qzs_l1_claslib == 0, "ssr2osr: default QZSS L1 code order");
    CHECK(opt.nf == 3 && opt.posopt[10] == 0 && opt.posopt[12] == 0, "ssr2osr: nf and frequency pair unchanged");

    /* the mode decides, not the correction: an L1 + L5 list would get nf 3 and
     * the l1+l5 pair under the claslib layout */
    opt = load_mode("ssr2osr", "signals = [\"G1C\", \"G5Q\", \"E1X\", \"E5Q\", \"J1C\", \"J5Q\"]\n");
    opt.correction = CORR_QZS_CLAS;
    mrtk_apply_obsdef(&opt, MRTK_OBSDEF_PPPSIG);
    CHECK(slot(&opt, SYS_GPS, 1) == 5 && slot(&opt, SYS_GAL, 1) == 5,
          "ssr2osr + qzs-clas: list order (L5 / E5a in slot 1)");
    CHECK(opt.nf == 2 && opt.posopt[10] == 0, "ssr2osr + qzs-clas: nf and frequency pair unchanged");

    /* CLAS run followed by a PPP run with another correction and no signals list */
    opt = load("signals = [\"G1C\", \"G5Q\", \"E1X\", \"E5Q\", \"J1C\", \"J5Q\"]\n");
    mrtk_apply_obsdef(&opt, flags);
    opt = load_mode("ppp-kine", "");
    opt.correction = CORR_IGS;
    mrtk_apply_obsdef(&opt, flags);
    CHECK(slot(&opt, SYS_GAL, 1) == 5 && slot(&opt, SYS_GAL, 2) == 7, "CLAS then igs: default layout restored");
    CHECK(opt.sigplan.qzs_l1_claslib == 0, "CLAS then igs: default QZSS L1 code order");

    if (fails) {
        printf("%d check(s) FAILED\n", fails);
        return 1;
    }
    printf("all checks passed\n");
    return 0;
}
