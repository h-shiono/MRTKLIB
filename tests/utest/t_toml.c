/*------------------------------------------------------------------------------
 * t_toml.c : unit test for the TOML loader deprecation aliases and unknown-key
 *            detection (#286), the TOML saveopts() append error (#342), and
 *            the BeiDou PRN-reassignment lists and their presence flag (#401),
 *            and the enum options that share a value list (geoid_model), and
 *            the RTK code innovation threshold: unset vs explicit 0 (#563), and
 *            the hold variance default (#564), and one TOML document for two
 *            option tables, as rtkrcv "save x.toml" writes it (#342).
 *
 * Uses explicit failure returns (not assert) so the checks run even in
 * NDEBUG builds where assert() is a no-op (see #277).
 *-----------------------------------------------------------------------------*/
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "mrtklib/mrtk_options.h"
#include "mrtklib/mrtk_toml.h"
#include "mrtklib/rtklib.h"

#define FIXTURE "t_toml_fixture.toml"
#define CAPTURE "t_toml_stderr.txt"
#define SAVED "t_toml_saved.toml"
#define FIXTURE_BDS "t_toml_fixture_bds.toml"
#define FIXTURE_INNO "t_toml_fixture_inno.toml"
#define FIXTURE_INNO_CONF "t_toml_fixture_inno.conf"
#define SAVED_RCV "t_toml_saved_rcv.toml"

/* Number of lines of a file equal to the given one (without newline). */
static int line_count(const char* file, const char* line) {
    char buff[1024];
    int n = 0;
    FILE* fp = fopen(file, "r");

    if (!fp) {
        return -1;
    }
    while (fgets(buff, sizeof(buff), fp)) {
        buff[strcspn(buff, "\r\n")] = '\0';
        if (!strcmp(buff, line)) {
            n++;
        }
    }
    fclose(fp);
    return n;
}

/* Load a [rejection] TOML body and return the resulting options. */
static prcopt_t load_rejection(const char* body) {
    prcopt_t prcopt;
    solopt_t solopt;
    filopt_t filopt;
    FILE* fp = fopen(FIXTURE_INNO, "w");
    if (fp) {
        fprintf(fp, "[rejection]\n%s", body);
        fclose(fp);
    }
    resetsysopts();
    loadopts_toml(FIXTURE_INNO, sysopts);
    getsysopts(&prcopt, &solopt, &filopt);
    return prcopt;
}

static int fail = 0;

static void expect(int cond, const char* what) {
    printf("%s: %s\n", cond ? "PASS" : "FAIL", what);
    if (!cond) {
        fail = 1;
    }
}

static int capture_count(const char* needle) {
    char buf[8192];
    size_t n;
    FILE* fp = fopen(CAPTURE, "r");
    const char* p;
    int count = 0;
    if (!fp) {
        return 0;
    }
    n = fread(buf, 1, sizeof(buf) - 1, fp);
    buf[n] = '\0';
    fclose(fp);
    for (p = buf; (p = strstr(p, needle)) != NULL; p += strlen(needle)) {
        count++;
    }
    return count;
}

static int capture_contains(const char* needle) { return capture_count(needle) > 0; }

int main(void) {
    prcopt_t prcopt;
    solopt_t solopt;
    filopt_t filopt;
    FILE* fp;
    int i;

    /* fixture: deprecated aliases that must apply, one deprecated key shadowed
     * by its new location (new must win), one typo (unknown), and the special
     * string-list / integer keys whose types changed in the redesign. */
    fp = fopen(FIXTURE, "w");
    if (!fp) {
        printf("FAIL: cannot write fixture\n");
        return 1;
    }
    fprintf(fp,
            "[receiver]\n"
            "phase_shift = \"table\"\n"     /* alias -> pos2-phasshft -> phasshft=1 */
            "max_age = 99.0\n"              /* deprecated, but shadowed below */
            "uncorr_bias = true\n"          /* alias -> pos2-uncorrbias -> unbias=1 */
            "iono_correction = \"maybe\"\n" /* deprecated + invalid enum value */
            "[server]\n"
            "regularly = 600\n" /* alias -> regularly=600 */
            "[adaptive_filter]\n"
            "enabled = true\n" /* alias (#287 nesting) -> pos2-prnadpt -> prnadpt=1 */
            "[positioning.relative]\n"
            "max_age = 5.0\n" /* new location wins over [receiver].max_age */
            "[positioning]\n"
            "elevaton_mask = 15.0\n" /* typo -> unknown key */
            "systems = [\"GPS\", \"GAL\"]\n"
            "excluded_sats = [\"G05\"]\n"
            "bds2_sats = [\"C09\", \"C10\"]\n"
            "bds_geo_sats = \"C59-C62\"\n"
            "[output]\n"
            "geoid_model = \"egm96\"\n"
            "[ambiguity_resolution]\n"
            "bds3_igso_sats = [\"C38-C40\"]\n"
            "[positioning.corrections]\n"
            "snr_fixed = 45\n");
    fclose(fp);

    /* Capture loader warnings. stdout stays on the console for PASS/FAIL. */
    if (!freopen(CAPTURE, "w", stderr)) {
        printf("FAIL: cannot redirect stderr\n");
        return 1;
    }

    resetsysopts();
    loadopts_toml(FIXTURE, sysopts);
    getsysopts(&prcopt, &solopt, &filopt);
    fflush(stderr);

    /* Aliases applied their values. */
    expect(prcopt.phasshft == 1, "[receiver].phase_shift alias sets phasshft=1");
    expect(prcopt.regularly == 600, "[server].regularly alias sets regularly=600");
    expect(prcopt.prnadpt == 1, "[adaptive_filter].enabled alias sets prnadpt=1");
    expect(prcopt.unbias == 1, "[receiver].uncorr_bias alias sets unbias=1");
    /* New location wins over the deprecated one. */
    expect(prcopt.maxtdiff == 5.0, "[positioning.relative].max_age wins over [receiver].max_age");

    /* Keys whose types changed in the redesign parse into the right options. */
    expect(prcopt.navsys == (SYS_GPS | SYS_GAL), "systems string list sets the navsys mask");
    expect(satid2no("G05") > 0 && prcopt.exsats[satid2no("G05") - 1] == 1,
           "excluded_sats string list marks the satellite excluded");
    expect(prcopt.posopt[11] == 45, "snr_fixed integer parses into posopt[11]");
    expect(!strcmp(prcopt.bds2prn, "C09,C10") && prcopt.bds2prn_set,
           "bds2_sats string list joins into bds2prn and marks it set");
    expect(!strcmp(prcopt.bds3igso, "C38-C40"), "bds3_igso_sats string list joins into bds3igso");
    expect(!strcmp(prcopt.bdsgeo, "C59-C62"), "bds_geo_sats string parses into bdsgeo");
    /* out-geoid read the B2b GEO list as its value list after v0.7.16 redefined
     * GEOOPT, so every geoid_model value was rejected. */
    expect(solopt.geoid == 1, "geoid_model = \"egm96\" sets solopt.geoid=1");

    /* Warnings emitted. */
    expect(capture_contains("[receiver].phase_shift is deprecated; move it to"),
           "deprecation warning for [receiver].phase_shift");
    expect(capture_contains("[server].regularly is deprecated; move it to"),
           "deprecation warning for [server].regularly");
    expect(capture_contains("[adaptive_filter].enabled is deprecated; move it to"),
           "deprecation warning for [adaptive_filter].enabled");
    expect(capture_contains("[receiver].max_age is deprecated and ignored"),
           "shadowed-alias warning for [receiver].max_age");
    expect(capture_contains("[receiver].uncorr_bias is deprecated; move it to"),
           "deprecation warning for [receiver].uncorr_bias");
    expect(capture_contains("unknown key [positioning].elevaton_mask"), "unknown-key warning for typo");
    expect(capture_contains("invalid value for receiver.iono_correction"),
           "invalid-value warning for a deprecated key with a bad value");
    expect(!capture_contains("invalid value for output.geoid_model"), "geoid_model = \"egm96\" is a valid value");
    /* The specially-handled string-list keys must not trip the unknown-key sweep. */
    expect(capture_count("unknown key [positioning].systems") == 0 &&
               capture_count("unknown key [positioning].excluded_sats") == 0 &&
               capture_count("unknown key [positioning].bds2_sats") == 0 &&
               capture_count("unknown key [ambiguity_resolution].bds3_igso_sats") == 0,
           "systems / excluded_sats / bds2_sats / bds3_igso_sats are not flagged as unknown keys");

    /* rtkrcv loads the same file twice per logical load (rcvopts, then
     * sysopts); the unknown-key sweep must not run again for an unchanged
     * file, so the typo warning stays single. */
    loadopts_toml(FIXTURE, sysopts);
    fflush(stderr);
    expect(capture_count("unknown key [positioning].elevaton_mask") == 1,
           "unknown-key sweep runs once for an unchanged file loaded twice");

    /* saveopts(): TOML has no append mode. A request must fail, not report
     * success with nothing written (#342: rtkrcv "save x.toml" lost every
     * positioning option). Overwrite mode still works. */
    expect(saveopts(SAVED, "w", NULL, sysopts) == 1, "saveopts .toml overwrite succeeds");
    expect(saveopts(SAVED, "a", NULL, sysopts) == 0, "saveopts .toml append reports an error");

    /* The saved file (bds2_sats written as a string) reloads to the same list. */
    resetsysopts();
    loadopts_toml(SAVED, sysopts);
    getsysopts(&prcopt, &solopt, &filopt);
    expect(!strcmp(prcopt.bds2prn, "C09,C10") && prcopt.bds2prn_set && !strcmp(prcopt.bds3igso, "C38-C40"),
           "saved bds2_sats / bds3_igso_sats reload unchanged");

    /* bds2_sats absent: not set, so mrtk post / run warn (#401). */
    fp = fopen(FIXTURE_BDS, "w");
    if (!fp) {
        printf("FAIL: cannot write fixture\n");
        return 1;
    }
    fprintf(fp, "[positioning]\nsystems = [\"GPS\", \"BDS\"]\n");
    fclose(fp);
    resetsysopts();
    loadopts_toml(FIXTURE_BDS, sysopts);
    getsysopts(&prcopt, &solopt, &filopt);
    expect(prcopt.bds2prn[0] == '\0' && !prcopt.bds2prn_set, "absent bds2_sats leaves bds2prn empty and unset");
    set_bdsopt(&prcopt, 1);
    fflush(stderr);
    expect(capture_count("bds2_sats is not set") == 1, "BeiDou enabled + absent bds2_sats warns");

    /* bds2_sats = []: explicit "no BDS-2", which counts as set. */
    fp = fopen(FIXTURE_BDS, "w");
    if (!fp) {
        printf("FAIL: cannot write fixture\n");
        return 1;
    }
    fprintf(fp, "[positioning]\nsystems = [\"GPS\", \"BDS\"]\nbds2_sats = []\n");
    fclose(fp);
    resetsysopts();
    loadopts_toml(FIXTURE_BDS, sysopts);
    getsysopts(&prcopt, &solopt, &filopt);
    expect(prcopt.bds2prn[0] == '\0' && prcopt.bds2prn_set, "bds2_sats = [] leaves bds2prn empty but set");
    set_bdsopt(&prcopt, 1);
    fflush(stderr);
    expect(capture_count("bds2_sats is not set") == 1, "bds2_sats = [] silences the warning");
    strcpy(prcopt.bds2prn, "X09");
    strcpy(prcopt.bds3igso, "C06-C99");
    expect(set_bdsopt(&prcopt, 1) == 0, "set_bdsopt reports an invalid list");
    fflush(stderr);
    expect(capture_contains("invalid [positioning] bds2_sats = \"X09\"") &&
               capture_contains("invalid [ambiguity_resolution] bds3_igso_sats = \"C06-C99\"; C06-C08 used"),
           "invalid bds2_sats / bds3_igso_sats warn and fall back");
    set_bdsopt(&prcopt_default, 0);

    /* setsysopts() -> getsysopts() round trip keeps the flag (cssr2rtcm3, ssr2obs). */
    setsysopts(&prcopt, NULL, NULL);
    getsysopts(&prcopt, &solopt, &filopt);
    expect(prcopt.bds2prn_set, "setsysopts/getsysopts keeps bds2prn_set");
    resetsysopts();
    getsysopts(&prcopt, &solopt, &filopt);
    expect(!prcopt.bds2prn_set, "resetsysopts clears bds2prn_set");

    /* Lists longer than the 256-byte prcopt_t fields are rejected, not copied
     * past the field (string and array forms; the loader accepts 2047 bytes). */
    fp = fopen(FIXTURE_BDS, "w");
    if (!fp) {
        printf("FAIL: cannot write fixture\n");
        return 1;
    }
    fprintf(fp, "[positioning]\nsystems = [\"GPS\", \"BDS\"]\nbds2_sats = \"C09");
    for (i = 0; i < 100; i++) fprintf(fp, ",C10");
    fprintf(fp, "\"\n[ambiguity_resolution]\nbds3_igso_sats = [\"C06\"");
    for (i = 0; i < 100; i++) fprintf(fp, ", \"C07\"");
    fprintf(fp, "]\n");
    fclose(fp);
    resetsysopts();
    loadopts_toml(FIXTURE_BDS, sysopts);
    getsysopts(&prcopt, &solopt, &filopt);
    fflush(stderr);
    expect(prcopt.bds2prn[0] == '\0' && !prcopt.bds2prn_set && prcopt.bds3igso[0] == '\0',
           "oversized bds2_sats / bds3_igso_sats are rejected and leave the defaults");
    expect(capture_contains("invalid value for positioning.bds2_sats") &&
               capture_contains("invalid value for ambiguity_resolution.bds3_igso_sats"),
           "oversized bds2_sats / bds3_igso_sats are reported as invalid");
    resetsysopts();

    /* #563: code_innovation unset (inherit innovation) vs explicit 0 (off). */
    prcopt = load_rejection("innovation = 1.0\n");
    expect(prcopt.maxinno == 1.0 && prcopt.maxinno_code < 0.0, "code_innovation unset stays < 0 (inherits innovation)");
    prcopt = load_rejection("innovation = 1.0\ncode_innovation = 0.0\n");
    expect(prcopt.maxinno == 1.0 && prcopt.maxinno_code == 0.0, "code_innovation = 0 is kept as 0 (code test off)");
    prcopt = load_rejection("innovation = 1.0\ncode_innovation = 10.0\n");
    expect(prcopt.maxinno_code == 10.0, "code_innovation = 10 is applied");

    /* AR significance level: 5% when absent, and 0.1% (index 0) is a value, not
     * "unset" (#677). */
    expect(load_rejection("").alphaar == 3, "alpha defaults to 5%");
    expect(load_rejection("[ambiguity_resolution.thresholds]\nalpha = \"0.1%\"\n").alphaar == 0, "alpha = \"0.1%\"");

    /* legacy .conf: demo5 names pos2-rejphase / pos2-rejcode, explicit 0 kept */
    fp = fopen(FIXTURE_INNO_CONF, "w");
    if (fp) {
        fprintf(fp, "pos2-rejionno =30\npos2-rejphase =1\npos2-rejcode =0\n");
        fclose(fp);
    }
    resetsysopts();
    loadopts(FIXTURE_INNO_CONF, sysopts);
    getsysopts(&prcopt, &solopt, &filopt);
    expect(prcopt.maxinno == 1.0 && prcopt.maxinno_code == 0.0,
           ".conf pos2-rejphase sets the phase threshold, pos2-rejcode = 0 is kept");
    /* pos2-rejphase is read only: a saved .conf must not carry a second copy of the
       phase threshold that would override an edited pos2-rejionno on reload */
    saveopts(FIXTURE_INNO_CONF, "w", NULL, sysopts);
    {
        char line[512];
        int rejphase = 0, rejcode = 0;
        fp = fopen(FIXTURE_INNO_CONF, "r");
        while (fp && fgets(line, sizeof(line), fp)) {
            rejphase |= strncmp(line, "pos2-rejphase", 13) == 0;
            rejcode |= strncmp(line, "pos2-rejcode", 12) == 0;
        }
        if (fp) {
            fclose(fp);
        }
        expect(!rejphase && rejcode, "saved .conf has pos2-rejcode and no pos2-rejphase");
    }
    resetsysopts();
    getsysopts(&prcopt, &solopt, &filopt);
    expect(prcopt.maxinno_code < 0.0, "default code threshold is unset");

    /* #564: hold variance defaults to 0.001 (RTK's former fixed value); an explicit 0
       is kept (RTK and VRS use the value as given) */
    expect(prcopt.varholdamb == 0.001, "default hold variance is 0.001");
    fp = fopen(FIXTURE_INNO, "w");
    if (fp) {
        fprintf(fp, "[ambiguity_resolution.hold]\nvariance = 0.0\n");
        fclose(fp);
    }
    resetsysopts();
    loadopts_toml(FIXTURE_INNO, sysopts);
    getsysopts(&prcopt, &solopt, &filopt);
    expect(prcopt.varholdamb == 0.0, "hold variance = 0 is kept");

    /* rtkrcv "save x.toml" (#342): its own options and sysopts in one table,
     * written in one call. [files] holds keys of both (cmd_file_1, satellite_atx)
     * and must be written once; the file reloads to both. */
    {
        static char cmdfile1[1024], passwd[64];
        static opt_t rcvopts[] = {
            {"console-passwd", 2, (void*)passwd, ""}, {"file-cmdfile1", 2, (void*)cmdfile1, ""}, {"", 0, NULL, ""}};
        opt_t* opts;
        int n1 = 2, n2;

        for (n2 = 0; *sysopts[n2].name; n2++) {
        }
        if (!(opts = (opt_t*)calloc(n1 + n2 + 1, sizeof(opt_t)))) {
            printf("FAIL: alloc\n");
            return 1;
        }
        memcpy(opts, rcvopts, n1 * sizeof(opt_t));
        memcpy(opts + n1, sysopts, (n2 + 1) * sizeof(opt_t));

        resetsysopts();
        getsysopts(&prcopt, &solopt, &filopt);
        prcopt.mode = PMODE_PPP_RTK;
        strcpy(filopt.satantp, "igs20.atx");
        setsysopts(&prcopt, &solopt, &filopt);
        strcpy(cmdfile1, "start.cmd");
        strcpy(passwd, "pw");
        expect(saveopts(SAVED_RCV, "w", "t_toml", opts) == 1, "combined table saved to TOML");
        expect(line_count(SAVED_RCV, "[files]") == 1, "[files] written once for keys of both tables");
        expect(line_count(SAVED_RCV, "[console]") == 1 && line_count(SAVED_RCV, "[positioning]") == 1,
               "[console] and [positioning] written");

        resetsysopts();
        cmdfile1[0] = passwd[0] = '\0';
        expect(loadopts_toml(SAVED_RCV, opts) == 1, "combined TOML reloads");
        getsysopts(&prcopt, &solopt, &filopt);
        expect(prcopt.mode == PMODE_PPP_RTK, "positioning mode kept through save / load");
        expect(!strcmp(filopt.satantp, "igs20.atx"), "satellite_atx kept through save / load");
        expect(!strcmp(cmdfile1, "start.cmd") && !strcmp(passwd, "pw"), "rtkrcv options kept through save / load");
        free(opts);
    }

    remove(FIXTURE);
    remove(CAPTURE);
    remove(SAVED);
    remove(SAVED_RCV);
    remove(FIXTURE_BDS);
    remove(FIXTURE_INNO);
    remove(FIXTURE_INNO_CONF);
    return fail;
}
