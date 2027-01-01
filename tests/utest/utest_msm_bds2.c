/*------------------------------------------------------------------------------
 * RTCM3 MSM: choose BeiDou observation slots per satellite (#634).
 *
 * GMSD7 has 2I, 6I and 7I on both C10 and C11 in the same MSM7. Deliberately
 * mark just C10 as BDS-2 to exercise both layouts with identical signal masks.
 *-----------------------------------------------------------------------------*/
#include <stdio.h>
#include <stdlib.h>

#include "mrtklib/rtklib.h"

static int fails;

static void read_pair(const char* file, const char* bds2, const int* selection, obsd_t* pair) {
    rtcm_t* rtcm = (rtcm_t*)calloc(1, sizeof(rtcm_t));
    FILE* fp = fopen(file, "rb");
    int i, c, found = 0;

    if (!rtcm || !fp || !init_rtcm(rtcm) || set_bds2prn(bds2) < 0) {
        printf("FAIL: setup\n");
        exit(1);
    }
    mrtk_sigplan_default(&rtcm->nav.sigplan);
    if (selection) {
        apply_pppsig(&rtcm->nav.sigplan, selection);
    }
    while (found != 3 && (c = fgetc(fp)) != EOF) {
        if (input_rtcm3(rtcm, (uint8_t)c) != 1) {
            continue;
        }
        found = 0;
        for (i = 0; i < rtcm->obs.n; i++) {
            const obsd_t* d = rtcm->obs.data + i;
            if (d->sat == satno(SYS_CMP, 10)) {
                pair[0] = *d;
                found |= 1;
            } else if (d->sat == satno(SYS_CMP, 11)) {
                pair[1] = *d;
                found |= 2;
            }
        }
    }
    fclose(fp);
    free_rtcm(rtcm);
    free(rtcm);
    if (found != 3) {
        printf("FAIL: missing C10/C11 epoch\n");
        exit(1);
    }
}

/* Match the measurement itself: looking up the carrier in the wrong
 * plan can leave code and pseudorange intact but phase and Doppler zero. */
static void check_slot(const obsd_t* d, int slot, const obsd_t* ref, int k, uint8_t code) {
    if (ref->code[k] != code || d->code[slot] != code || d->P[slot] != ref->P[k] || d->L[slot] != ref->L[k] ||
        d->D[slot] != ref->D[k] || d->SNR[slot] != ref->SNR[k] || d->LLI[slot] != ref->LLI[k]) {
        printf("FAIL: sat %d slot %d expected %s with its original measurements\n", d->sat, slot, code2obs(code));
        fails++;
    }
}

static void check_absent(const obsd_t* d, uint8_t code) {
    int k;

    for (k = 0; k < NFREQ + NEXOBS; k++) {
        if (d->code[k] == code) {
            printf("FAIL: sat %d unexpected %s in slot %d\n", d->sat, code2obs(code), k);
            fails++;
        }
    }
}

int main(int argc, char** argv) {
    const int triple[] = {0, 0, 0, 2, 2}; /* B1I/B3I/B2I vs B1I/B3I/B2a */
    const int dual[] = {0, 0, 0, 1, 0};   /* B1I/B2I vs B1I/B3I */
    obsd_t ref[2], pair[2];
    int i;

    if (argc != 2) {
        return 1;
    }
    read_pair(argv[1], "", NULL, ref);
    read_pair(argv[1], "C10", triple, pair);
    for (i = 0; i < 2; i++) {
        check_slot(&pair[i], 0, &ref[i], 0, CODE_L2I);
        check_slot(&pair[i], 1, &ref[i], 1, CODE_L6I);
    }
    check_slot(&pair[0], 2, &ref[0], 2, CODE_L7I);
    check_absent(&pair[1], CODE_L7I);

    read_pair(argv[1], "C10", dual, pair);
    check_slot(&pair[0], 1, &ref[0], 2, CODE_L7I);
    check_absent(&pair[0], CODE_L6I);
    check_slot(&pair[1], 1, &ref[1], 1, CODE_L6I);
    check_absent(&pair[1], CODE_L7I);

    /* With no BDS-2 PRNs listed both satellites use the BDS-3 layout. */
    read_pair(argv[1], "", dual, pair);
    check_slot(&pair[0], 1, &ref[0], 1, CODE_L6I);
    check_absent(&pair[0], CODE_L7I);
    return fails != 0;
}
