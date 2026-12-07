/*------------------------------------------------------------------------------
 * unit test : signal plan and resolver (#600, #604)
 *
 * A plan is per solver: building the claslib layout in one plan leaves the
 * default plan and the NULL plan as they were (#600). mrtk_sigplan_resolve() maps
 * engine slot f to entry f while obsd_t keeps the obsdef layout, and -1 outside
 * 0..NFREQ-1. mrtk_obs_entry_freq_num() reads the band from the observed code.
 *
 * The invariant later steps rely on (#605-#608): in the records the RINEX
 * reader returns, the band of each resolved entry equals the band the plan
 * gives the slot. Checked on a small multi-GNSS RINEX 3.04 file written here
 * (one satellite per plan row, BDS-2 included) and read with readrnx(). The
 * other decoders place BDS-2 by the BDS-3 table (#634) and are not covered.
 *-----------------------------------------------------------------------------*/
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "../../src/data/mrtk_obs_entry.h"
#include "mrtklib/rtklib.h"

#define RNXFILE "t_sigplan.obs"

/* header label at column 61 */
static void hline(FILE* fp, const char* body, const char* label) { fprintf(fp, "%-60s%s\n", body, label); }

/* one epoch, one satellite per plan row; C09 is BDS-2 (bds2_sats = C09) and
   carries B1I / B3I / B2I only */
static void write_rinex(void) {
    static const struct {
        const char* id;
        int nval;
    } sat[] = {{"G01", 3}, {"R01", 2}, {"E01", 5}, {"J01", 4}, {"S20", 2}, {"C19", 6}, {"C09", 3}, {"I01", 2}};
    FILE* fp = fopen(RNXFILE, "w");
    int i, j;

    assert(fp);
    hline(fp, "     3.04           OBSERVATION DATA    M", "RINEX VERSION / TYPE");
    hline(fp, "G    3 C1C C2W C5Q", "SYS / # / OBS TYPES");
    hline(fp, "R    2 C1C C2C", "SYS / # / OBS TYPES");
    hline(fp, "E    5 C1C C5Q C7Q C6C C8Q", "SYS / # / OBS TYPES");
    hline(fp, "J    4 C1C C5Q C2L C6L", "SYS / # / OBS TYPES");
    hline(fp, "S    2 C1C C5I", "SYS / # / OBS TYPES");
    hline(fp, "C    6 C2I C6I C7I C1P C5P C8X", "SYS / # / OBS TYPES");
    hline(fp, "I    2 C5A C9A", "SYS / # / OBS TYPES");
    hline(fp, "  2026     1     1     0     0    0.0000000     GPS", "TIME OF FIRST OBS");
    hline(fp, "", "END OF HEADER");
    fprintf(fp, "> 2026 01 01 00 00  0.0000000  0%3d\n", (int)(sizeof(sat) / sizeof(sat[0])));
    for (i = 0; i < (int)(sizeof(sat) / sizeof(sat[0])); i++) {
        fputs(sat[i].id, fp);
        for (j = 0; j < sat[i].nval; j++) {
            fprintf(fp, "%14.3f  ", 20000000.0 + 1000.0 * j);
        }
        fputs("\n", fp);
    }
    fclose(fp);
}

/* band of every resolved entry equals the plan's band for its slot, in the
   records readrnx() returns under the obsdef in force */
static int check_invariant(const mrtk_sigplan_t* plan) {
    obs_t obs = {0};
    nav_t* nav = (nav_t*)calloc(1, sizeof(nav_t)); /* large: heap only */
    int i, f, e, nchk = 0, bd2 = 0;

    assert(nav);
    nav->sigplan = *plan; /* the reader places observations by the plan of its nav */
    assert(readrnx(RNXFILE, 1, "", &obs, nav, NULL) > 0);
    assert(obs.n == 8);
    for (i = 0; i < obs.n; i++) {
        bd2 |= satsys_bd2(obs.data[i].sat, NULL) == SYS_BD2;
        for (f = 0; f < NFREQ; f++) {
            e = mrtk_sigplan_resolve(plan, obs.data + i, f);
            assert(e >= 0);
            if (!obs.data[i].code[e]) {
                continue;
            }
            assert(mrtk_obs_entry_freq_num(obs.data + i, e) == mrtk_sigplan_freq_num(plan, obs.data[i].sat, f));
            nchk++;
        }
    }
    assert(bd2);
    freeobs(&obs);
    free(nav);
    return nchk;
}

int main(void) {
    mrtk_sigplan_t def, clas;
    obsd_t obs = {0};
    int gps = satno(SYS_GPS, 1), gal = satno(SYS_GAL, 1), qzs = satno(SYS_QZS, 193), e, f, n;

    assert(set_bds2prn("C09") == 1);
    write_rinex();

    /* default layout, one row per system */
    mrtk_sigplan_default(&def);
    assert(mrtk_sigplan_freq_num(&def, gps, 0) == 1);
    assert(mrtk_sigplan_freq_num(&def, gps, 1) == 2);
    assert(mrtk_sigplan_freq_num(&def, satno(SYS_GLO, 1), 1) == 2);
    assert(mrtk_sigplan_freq_num(&def, gal, 1) == 5);
    assert(mrtk_sigplan_freq_num(&def, qzs, 1) == 5);
    assert(mrtk_sigplan_freq_num(&def, satno(SYS_SBS, 120), 1) == 5);
    assert(mrtk_sigplan_freq_num(&def, satno(SYS_CMP, 19), 0) == 2);
    assert(mrtk_sigplan_freq_num(&def, satno(SYS_CMP, 19), 1) == 6);
    assert(mrtk_sigplan_freq_num(&def, satno(SYS_IRN, 1), 0) == 5);
    assert(mrtk_sigplan_freq_num(&def, satno(SYS_IRN, 1), 1) == 9);
    assert(mrtk_sigplan_freq_num(&def, satno(SYS_BD2, 9), 0) == 2);
    if (NFREQ >= 4) {
        /* the BDS-2 row has no B1C, the BDS-3 row has it at slot 3 */
        assert(mrtk_sigplan_freq_num(&def, satno(SYS_CMP, 19), 3) == 1);
        assert(mrtk_sigplan_freq_num(&def, satno(SYS_BD2, 9), 3) == 0);
    }
    if (NFREQ >= 3) {
        assert(mrtk_sigplan_freq_num(&def, gps, 2) == 5);
        assert(mrtk_sigplan_freq_num(&def, gal, 2) == 7);
        assert(mrtk_sigplan_freq_num(&def, qzs, 2) == 2);
    }
    assert(mrtk_sigplan_freq_num(&def, gps, -1) == 0);
    assert(mrtk_sigplan_freq_num(&def, gps, NFREQ) == 0);
    assert(mrtk_sigplan_freq_num(&def, 0, 0) == 0);
    n = check_invariant(&def);
    assert(n >= 2 * 8);

    /* claslib layout: GAL slot 1 empty, E5a at slot 2, QZS L2 at slot 1 */
    clas = def;
    apply_claslib_ppprtk_obsdef(&clas);
    assert(mrtk_sigplan_freq_num(&clas, gal, 1) == 0);
    assert(mrtk_sigplan_freq_num(&clas, qzs, 1) == 2);
    if (NFREQ >= 3) {
        assert(mrtk_sigplan_freq_num(&clas, gal, 2) == 5);
    }
    assert(check_invariant(&clas) > 0);

    /* one plan does not change another (#600) */
    assert(mrtk_sigplan_freq_num(&def, gal, 1) == 5);
    assert(mrtk_sigplan_freq_num(NULL, gal, 1) == 5);

    /* resolver: entry f while the storage keeps the obsdef layout */
    obs.sat = (uint8_t)gal;
    for (f = 0; f < NFREQ; f++) {
        assert(mrtk_sigplan_resolve(&def, &obs, f) == f);
    }
    assert(mrtk_sigplan_resolve(&def, &obs, -1) == -1);
    assert(mrtk_sigplan_resolve(&def, &obs, NFREQ) == -1);

    /* entry accessors: the fields of the entry, empty when the slot is unresolved */
    obs.P[1] = 2.1E7;
    obs.L[1] = 1.1E8;
    obs.D[1] = -1234.5f;
    obs.SNR[1] = 45000;
    obs.LLI[1] = 3;
    obs.code[1] = CODE_L5Q;
    e = mrtk_sigplan_resolve(&def, &obs, 1);
    assert(obsP(&obs, e) == 2.1E7 && obsL(&obs, e) == 1.1E8 && obsD(&obs, e) == -1234.5f);
    assert(obsSNR(&obs, e) == 45000 && obsLLI(&obs, e) == 3 && obscode(&obs, e) == CODE_L5Q);
    e = mrtk_sigplan_resolve(&def, &obs, NFREQ);
    assert(obsP(&obs, e) == 0.0 && obsL(&obs, e) == 0.0 && obsD(&obs, e) == 0.0f);
    assert(obsSNR(&obs, e) == 0 && obsLLI(&obs, e) == 0 && obscode(&obs, e) == CODE_NONE);

    /* band of an entry from its observed code */
    obs.code[0] = CODE_L1C;
    obs.code[1] = CODE_L5Q;
    assert(mrtk_obs_entry_freq_num(&obs, 0) == 1);
    assert(mrtk_obs_entry_freq_num(&obs, 1) == 5);
    assert(mrtk_obs_entry_freq_num(&obs, NFREQ + NEXOBS - 1) == 0); /* no code */
    assert(mrtk_obs_entry_freq_num(&obs, -1) == 0);
    assert(mrtk_obs_entry_freq_num(&obs, NFREQ + NEXOBS) == 0);

    remove(RNXFILE);
    set_bds2prn(NULL);
    printf("t_sigplan: ok (%d invariant checks on readrnx() records, default layout)\n", n);
    return 0;
}
