/*------------------------------------------------------------------------------
 * unit test : resolve_correction() (#172)
 *
 *   1. an explicit correction accepts only the satellite_ephemeris values it
 *      works with, in every mode that accepts the correction; the error names
 *      both values and the accepted set;
 *   2. an omitted correction is inferred; its ephemeris is checked only for the
 *      CLAS engines, where the mode alone gives the correction;
 *   3. every configuration file given as an argument (the bundled conf/ files)
 *      is accepted.
 *-----------------------------------------------------------------------------*/
#include <stdio.h>
#include <string.h>

#include "mrtklib/mrtk_toml.h"
#include "mrtklib/rtklib.h"

#define NEPH 5 /* EPHOPT_BRDC ... EPHOPT_SSRCOM */
#define ANY "yyyyy"

static int fails = 0;

#define CHECK(cond, ...)         \
    do {                         \
        if (!(cond)) {           \
            printf("FAIL: ");    \
            printf(__VA_ARGS__); \
            printf("\n");        \
            fails++;             \
        }                        \
    } while (0)

static const char* eph_name[NEPH] = {"brdc", "precise", "brdc+sbas", "brdc+ssrapc", "brdc+ssrcom"};

/* accepted satellite_ephemeris per (mode, correction), in EPHOPT_??? order */
static const struct {
    int mode, corr;
    const char *corr_name, *accept, *use;
} explicit_corr[] = {
    {PMODE_SINGLE, CORR_NONE, "none", ANY, ""},
    {PMODE_KINEMA, CORR_NONE, "none", ANY, ""},
    {PMODE_SSR2OSR, CORR_NONE, "none", ANY, ""},
    {PMODE_PPP_KINEMA, CORR_IGS, "igs", "nynnn", "(use precise)"},
    {PMODE_PPP_STATIC, CORR_IGS, "igs", "nynnn", "(use precise)"},
    {PMODE_PPP_FIXED, CORR_IGS, "igs", "nynnn", "(use precise)"},
    {PMODE_PPP_KINEMA, CORR_IGS_RTS, "igs-rts", "nnnyy", "(use brdc+ssrapc or brdc+ssrcom)"},
    {PMODE_PPP_KINEMA, CORR_QZS_MADOCA, "qzs-madoca", "nnnyy", "(use brdc+ssrapc or brdc+ssrcom)"},
    {PMODE_PPP_KINEMA, CORR_GAL_HAS, "gal-has", "nnnyy", "(use brdc+ssrapc or brdc+ssrcom)"},
    {PMODE_PPP_KINEMA, CORR_BDS_B2B, "bds-b2b", "nnnyy", "(use brdc+ssrapc or brdc+ssrcom)"},
    {PMODE_PPP_KINEMA, CORR_SOUTHPAN_PVS, "southpan-pvs", "nnnyn", "(use brdc+ssrapc)"},
    {PMODE_PPP_RTK, CORR_QZS_CLAS, "qzs-clas", "nnnyy", "(use brdc+ssrapc or brdc+ssrcom)"},
    {PMODE_VRS_RTK, CORR_QZS_CLAS, "qzs-clas", "yynnn", "(use brdc or precise)"},
};
/* correction inferred per mode and satellite_ephemeris, and what is accepted */
static const struct {
    int mode;
    int corr[NEPH];
    const char* accept;
} inferred_corr[] = {
    {PMODE_SINGLE, {CORR_NONE, CORR_NONE, CORR_NONE, CORR_NONE, CORR_NONE}, ANY},
    {PMODE_KINEMA, {CORR_NONE, CORR_NONE, CORR_NONE, CORR_NONE, CORR_NONE}, ANY},
    {PMODE_PPP_KINEMA, {CORR_QZS_MADOCA, CORR_IGS, CORR_QZS_MADOCA, CORR_QZS_MADOCA, CORR_QZS_MADOCA}, ANY},
    {PMODE_PPP_RTK, {CORR_QZS_CLAS, CORR_QZS_CLAS, CORR_QZS_CLAS, CORR_QZS_CLAS, CORR_QZS_CLAS}, "nnnyy"},
    {PMODE_VRS_RTK, {CORR_QZS_CLAS, CORR_QZS_CLAS, CORR_QZS_CLAS, CORR_QZS_CLAS, CORR_QZS_CLAS}, "yynnn"},
};

/* options that pass every check but the ones under test */
static prcopt_t options(int mode, int corr, int sateph) {
    prcopt_t opt = prcopt_default;

    opt.mode = mode;
    opt.correction = corr;
    opt.sateph = sateph;
    opt.navsys = SYS_GPS | SYS_GAL;
    opt.modear = ARMODE_OFF;
    opt.pppsig[0] = 1; /* GPS L1/L5, for southpan-pvs */
    opt.pppsig[2] = 0; /* Galileo E1/E5a */
    return opt;
}

static void check_file(const char* file) {
    prcopt_t prcopt;
    solopt_t solopt;
    filopt_t filopt;
    char msg[256] = "";

    resetsysopts();
    CHECK(loadopts_toml(file, sysopts), "%s: not loaded", file);
    getsysopts(&prcopt, &solopt, &filopt);
    CHECK(resolve_correction(&prcopt, msg, sizeof(msg)), "%s: %s", file, msg);
}

int main(int argc, char** argv) {
    prcopt_t opt;
    char msg[256], want[64];
    int i, j, ok;

    for (i = 0; i < (int)(sizeof(explicit_corr) / sizeof(*explicit_corr)); i++) {
        for (j = 0; j < NEPH; j++) {
            opt = options(explicit_corr[i].mode, explicit_corr[i].corr, j);
            msg[0] = '\0';
            ok = resolve_correction(&opt, msg, sizeof(msg));
            CHECK(ok == (explicit_corr[i].accept[j] == 'y'), "1: mode %d, %s with %s: returned %d (%s)",
                  explicit_corr[i].mode, explicit_corr[i].corr_name, eph_name[j], ok, msg);
            if (ok) {
                continue;
            }
            snprintf(want, sizeof(want), "satellite_ephemeris=%s for correction=%s,", eph_name[j],
                     explicit_corr[i].corr_name);
            CHECK(strstr(msg, want) && strstr(msg, explicit_corr[i].use), "1: message '%s' lacks '%s' or '%s'", msg,
                  want, explicit_corr[i].use);
        }
    }
    opt = options(PMODE_PPP_KINEMA, CORR_IGS, EPHOPT_BRDC);
    CHECK(!resolve_correction(&opt, NULL, 0), "1: refused without a message buffer");

    for (i = 0; i < (int)(sizeof(inferred_corr) / sizeof(*inferred_corr)); i++) {
        for (j = 0; j < NEPH; j++) {
            opt = options(inferred_corr[i].mode, CORR_AUTO, j);
            msg[0] = '\0';
            ok = resolve_correction(&opt, msg, sizeof(msg));
            CHECK(ok == (inferred_corr[i].accept[j] == 'y'), "2: mode %d with %s: returned %d (%s)",
                  inferred_corr[i].mode, eph_name[j], ok, msg);
            CHECK(opt.correction == inferred_corr[i].corr[j], "2: mode %d with %s: inferred %d", inferred_corr[i].mode,
                  eph_name[j], opt.correction);
        }
    }

    CHECK(argc > 1, "3: no configuration files given");
    for (i = 1; i < argc; i++) {
        check_file(argv[i]);
    }
    printf("%s: %d failure(s), %d configuration files\n", fails ? "FAILED" : "PASSED", fails, argc - 1);
    return fails ? 1 : 0;
}
