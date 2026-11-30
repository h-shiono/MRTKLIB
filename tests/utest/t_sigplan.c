/*------------------------------------------------------------------------------
 * unit test : signal plan and resolver (#604)
 *
 * mrtk_sigplan_from_obsdef() snapshots the obsdef layout, so a later change of
 * the tables does not move a plan already built. mrtk_sigplan_resolve() maps
 * engine slot f to entry f while obsd_t keeps the obsdef layout, and -1 outside
 * 0..NFREQ-1. mrtk_obs_entry_freq_num() reads the band from the observed code.
 *
 * The invariant later steps rely on (#605-#608): for a record filled the way
 * the RINEX reader fills it (each code at code2freq_idx() of its system table),
 * the band of the resolved entry equals the band the plan gives the slot.
 *-----------------------------------------------------------------------------*/
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "mrtklib/rtklib.h"

/* one satellite per plan row, with the codes its system can carry */
static const struct {
    int sys, prn;
    const char* codes[6];
} SATS[] = {
    {SYS_GPS, 1, {"1C", "2W", "5Q"}},
    {SYS_GLO, 1, {"1C", "2C"}},
    {SYS_GAL, 1, {"1C", "5Q", "7Q", "6C", "8Q"}},
    {SYS_QZS, 193, {"1C", "5Q", "2L", "6L"}},
    {SYS_SBS, 120, {"1C", "5I"}},
    {SYS_CMP, 19, {"2I", "6I", "7I", "1P", "5P", "8X"}},
    {SYS_IRN, 1, {"5A", "9A"}},
    {SYS_BD2, 9, {"2I", "6I", "7I"}}, /* C09 with bds2_sats = C09 */
};
#define NSATS ((int)(sizeof(SATS) / sizeof(SATS[0])))

/* fill a record as the RINEX reader does under the obsdef in force */
static void fill(obsd_t* obs, int k) {
    int j, idx;
    uint8_t code;

    memset(obs, 0, sizeof(*obs));
    obs->sat = (uint8_t)satno(SATS[k].sys, SATS[k].prn);
    for (j = 0; j < 6 && SATS[k].codes[j]; j++) {
        code = obs2code(SATS[k].codes[j]);
        if ((idx = code2freq_idx(SATS[k].sys, code)) < 0 || idx >= NFREQ) {
            continue;
        }
        obs->code[idx] = code;
        obs->P[idx] = 2.0e7;
    }
}

/* band of every resolved entry equals the plan's band for its slot */
static int check_invariant(const mrtk_sigplan_t* plan) {
    obsd_t obs;
    int k, f, e, nchk = 0;

    for (k = 0; k < NSATS; k++) {
        fill(&obs, k);
        assert(obs.sat);
        for (f = 0; f < NFREQ; f++) {
            e = mrtk_sigplan_resolve(plan, &obs, f);
            assert(e >= 0);
            if (!obs.code[e]) {
                continue;
            }
            assert(mrtk_obs_entry_freq_num(&obs, e) == mrtk_sigplan_freq_num(plan, obs.sat, f));
            nchk++;
        }
    }
    return nchk;
}

int main(void) {
    mrtk_sigplan_t def, clas;
    obsd_t obs = {0};
    int gps = satno(SYS_GPS, 1), gal = satno(SYS_GAL, 1), qzs = satno(SYS_QZS, 193), f, n;

    assert(set_bds2prn("C09") == 1);

    /* default layout, one row per system */
    reset_obsdef();
    mrtk_sigplan_from_obsdef(&def);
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
    assert(n >= 2 * NSATS);

    /* claslib layout: GAL slot 1 empty, E5a at slot 2, QZS L2 at slot 1 */
    apply_claslib_ppprtk_obsdef();
    mrtk_sigplan_from_obsdef(&clas);
    assert(mrtk_sigplan_freq_num(&clas, gal, 1) == 0);
    assert(mrtk_sigplan_freq_num(&clas, qzs, 1) == 2);
    if (NFREQ >= 3) {
        assert(mrtk_sigplan_freq_num(&clas, gal, 2) == 5);
    }
    assert(check_invariant(&clas) > 0);

    /* the plan built before is a copy, not a view of the tables */
    assert(mrtk_sigplan_freq_num(&def, gal, 1) == 5);
    reset_obsdef();
    assert(mrtk_sigplan_freq_num(&clas, gal, 1) == 0);

    /* resolver: entry f while the storage keeps the obsdef layout */
    obs.sat = (uint8_t)gal;
    for (f = 0; f < NFREQ; f++) {
        assert(mrtk_sigplan_resolve(&def, &obs, f) == f);
    }
    assert(mrtk_sigplan_resolve(&def, &obs, -1) == -1);
    assert(mrtk_sigplan_resolve(&def, &obs, NFREQ) == -1);

    /* band of an entry from its observed code */
    obs.code[0] = CODE_L1C;
    obs.code[1] = CODE_L5Q;
    assert(mrtk_obs_entry_freq_num(&obs, 0) == 1);
    assert(mrtk_obs_entry_freq_num(&obs, 1) == 5);
    assert(mrtk_obs_entry_freq_num(&obs, NFREQ + NEXOBS - 1) == 0); /* no code */
    assert(mrtk_obs_entry_freq_num(&obs, -1) == 0);
    assert(mrtk_obs_entry_freq_num(&obs, NFREQ + NEXOBS) == 0);

    set_bds2prn(NULL);
    printf("t_sigplan: ok (%d invariant checks, default layout)\n", n);
    return 0;
}
