/*------------------------------------------------------------------------------
 * rtklib unit test : RINEX 4.00 CNAV/CNV2 navigation message parsing
 *
 * Test data: BRD400DLR_S_20260680000_01D_MN.rnx.gz (DLR merged broadcast)
 * Contains: GPS LNAV/CNAV, QZSS LNAV/CNAV/CNV2, GAL INAV/FNAV,
 *           BDS D1/D2/CNV1/CNV2/CNV3, GLO FDMA, SBAS, IRN LNAV
 *----------------------------------------------------------------------------*/
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

#include "mrtklib/rtklib.h"

/* count ephemeris by system and type */
static void count_eph(const nav_t* nav, int* n_gps_lnav, int* n_gps_cnav, int* n_qzs_cnv2, int* n_bds_cnv1,
                      int* n_bds_cnv2, int* n_bds_cnv3) {
    int i, sys, prn;
    *n_gps_lnav = *n_gps_cnav = *n_qzs_cnv2 = 0;
    *n_bds_cnv1 = *n_bds_cnv2 = *n_bds_cnv3 = 0;

    for (i = 0; i < nav->n; i++) {
        sys = satsys(nav->eph[i].sat, &prn);
        if (sys == SYS_GPS) {
            if (nav->eph[i].type == 0)
                (*n_gps_lnav)++;
            else if (nav->eph[i].type == 1)
                (*n_gps_cnav)++;
        } else if (sys == SYS_QZS && nav->eph[i].type == 2) {
            (*n_qzs_cnv2)++;
        } else if (sys == SYS_CMP) {
            if (nav->eph[i].type == 2)
                (*n_bds_cnv1)++;
            else if (nav->eph[i].type == 3)
                (*n_bds_cnv2)++;
            else if (nav->eph[i].type == 4)
                (*n_bds_cnv3)++;
        }
    }
}

/* test 1: parse BRD400 and verify record counts */
static void test_brd400_counts(void) {
    nav_t nav = {0};
    sta_t sta = {""};
    int stat;
    int n_gps_lnav, n_gps_cnav, n_qzs_cnv2;
    int n_bds_cnv1, n_bds_cnv2, n_bds_cnv3;

    stat = readrnx("../data/rinex4/BRD400DLR_S_20260680000_01D_MN.rnx", 1, "", NULL, &nav, &sta);
    assert(stat == 1);
    assert(nav.n > 0);
    assert(nav.ng > 0); /* GLONASS */
    assert(nav.ns > 0); /* SBAS */

    count_eph(&nav, &n_gps_lnav, &n_gps_cnav, &n_qzs_cnv2, &n_bds_cnv1, &n_bds_cnv2, &n_bds_cnv3);

    printf("  GPS LNAV=%d CNAV=%d\n", n_gps_lnav, n_gps_cnav);
    printf("  QZS CNV2=%d\n", n_qzs_cnv2);
    printf("  BDS CNV1=%d CNV2=%d CNV3=%d\n", n_bds_cnv1, n_bds_cnv2, n_bds_cnv3);
    printf("  GLO=%d SBAS=%d\n", nav.ng, nav.ns);

    assert(n_gps_lnav > 0);
    assert(n_gps_cnav > 0);
    assert(n_qzs_cnv2 > 0);
    assert(n_bds_cnv1 > 0);
    assert(n_bds_cnv2 > 0);
    assert(n_bds_cnv3 > 0);

    free(nav.eph);
    free(nav.geph);
    free(nav.seph);
    printf("  test_brd400_counts: OK\n");
}

/* test 2: GPS CNAV field sanity */
static void test_gps_cnav_fields(void) {
    nav_t nav = {0};
    int i, sys, prn, found = 0;

    readrnx("../data/rinex4/BRD400DLR_S_20260680000_01D_MN.rnx", 1, "", NULL, &nav, NULL);

    for (i = 0; i < nav.n; i++) {
        eph_t* e = &nav.eph[i];
        sys = satsys(e->sat, &prn);
        if (sys != SYS_GPS || e->type != 1) continue; /* CNAV */

        assert(e->week > 2000); /* reasonable GPS week */
        assert(e->toes >= 0.0 && e->toes < 604800.0);
        assert(e->A > 2.0e7); /* semi-major axis > 20000 km */
        assert(e->e >= 0.0 && e->e < 0.1);
        /* pseudo-IODE derived from toes for uniqeph dedup */
        assert(e->iode == (int)(e->toes / 300) % 256);
        assert(e->iodc == e->iode);
        found++;
    }
    assert(found > 0);

    free(nav.eph);
    free(nav.geph);
    free(nav.seph);
    printf("  test_gps_cnav_fields: OK (checked %d records)\n", found);
}

/* test 3: BDS CNAV week and IODE */
static void test_bds_cnav_fields(void) {
    nav_t nav = {0};
    int i, sys, prn;
    int cnv1_ok = 0, cnv2_ok = 0, cnv3_ok = 0;

    readrnx("../data/rinex4/BRD400DLR_S_20260680000_01D_MN.rnx", 1, "", NULL, &nav, NULL);

    for (i = 0; i < nav.n; i++) {
        eph_t* e = &nav.eph[i];
        sys = satsys(e->sat, &prn);
        if (sys != SYS_CMP) continue;

        if (e->type == 2) {        /* CNAV-1 */
            assert(e->week > 800); /* BDT week > 800 (2024+) */
            assert(e->toes >= 0.0 && e->toes < 604800.0);
            assert(e->A > 2.0e7);
            /* B1C ICD 7.4: IODE is 8 bits and IODC 10 bits, and 0 is a valid value */
            assert(e->iode >= 0 && e->iode <= 255);
            assert(e->iodc >= 0 && e->iodc <= 1023);
            cnv1_ok++;
        } else if (e->type == 3) { /* CNAV-2 */
            assert(e->week > 800);
            assert(e->A > 2.0e7);
            cnv2_ok++;
        } else if (e->type == 4) { /* CNAV-3 */
            assert(e->week > 800);
            assert(e->A > 2.0e7);
            /* pseudo-IODE derived from toes (CNV3 has no IODE field) */
            assert(e->iode == (int)(e->toes / 300) % 256);
            cnv3_ok++;
        }
    }
    assert(cnv1_ok > 0);
    assert(cnv2_ok > 0);
    assert(cnv3_ok > 0);

    free(nav.eph);
    free(nav.geph);
    free(nav.seph);
    printf("  test_bds_cnav_fields: OK (CNV1=%d CNV2=%d CNV3=%d)\n", cnv1_ok, cnv2_ok, cnv3_ok);
}

/* test 4: QZSS CNV2 fields */
static void test_qzs_cnv2_fields(void) {
    nav_t nav = {0};
    int i, sys, prn, found = 0;

    readrnx("../data/rinex4/BRD400DLR_S_20260680000_01D_MN.rnx", 1, "", NULL, &nav, NULL);

    for (i = 0; i < nav.n; i++) {
        eph_t* e = &nav.eph[i];
        sys = satsys(e->sat, &prn);
        if (sys != SYS_QZS || e->type != 2) continue; /* CNV2 */

        assert(e->week > 2000); /* GPS week */
        assert(e->A > 2.0e7);
        assert(e->toes >= 0.0 && e->toes < 604800.0);
        found++;
    }
    assert(found > 0);

    free(nav.eph);
    free(nav.geph);
    free(nav.seph);
    printf("  test_qzs_cnv2_fields: OK (checked %d records)\n", found);
}

/* records of the BRD400 file with the header lines unpadded, as sbf2rin writes them (#488).
 * The IRUT A2 is 0 in the file and was made nonzero here. */
static const char* unpadded_nav[] = {
    "     4.02           N: GNSS NAV DATA    M: MIXED            RINEX VERSION / TYPE\n",
    "                                                            END OF HEADER\n",
    "> EPH C06 D1\n",
    "C06 2026 03 09 00 00 00-5.668890662491e-05-2.087663375505e-11 0.000000000000e+00\n",
    "     1.000000000000e+00-1.246562500000e+02 1.217193558140e-09-1.927296340337e+00\n",
    "    -4.273373633623e-06 5.343150813133e-03 1.517543569207e-05 6.493857404709e+03\n",
    "     8.640000000000e+04-8.847564458847e-09-3.175105988480e-02-5.401670932770e-08\n",
    "     9.484550958989e-01-2.233125000000e+02-2.479430761855e+00-1.749001424358e-09\n",
    "    -6.307405585903e-10 0.000000000000e+00 1.053000000000e+03 0.000000000000e+00\n",
    "     2.000000000000e+00 0.000000000000e+00 8.400000000000e-09-1.400000000000e-09\n",
    "     8.640000000000e+04 0.000000000000e+00\n",
    "> EPH C01 D2\n",
    "C01 2026 03 09 00 00 00-2.099127741531e-04 3.776534640565e-12 0.000000000000e+00\n",
    "     1.000000000000e+00-3.078437500000e+02-2.677968691002e-09-6.493159539529e-01\n",
    "    -1.021195203066e-05 1.140507520176e-03 1.030415296555e-05 6.493335620880e+03\n",
    "     8.640000000000e+04 6.565824151039e-08-2.852518566505e+00-1.378357410431e-07\n",
    "     9.127494802510e-02-3.187656250000e+02-2.418698504844e-01 3.898376668750e-09\n",
    "     4.535903224290e-10 0.000000000000e+00 1.053000000000e+03 0.000000000000e+00\n",
    "     2.000000000000e+00 0.000000000000e+00-5.700000000000e-09-1.000000000000e-08\n",
    "     8.640000000000e+04 0.000000000000e+00\n",
    "> STO G25 CNVX\n",
    "    2026 03 12 16 38 24 GPUT                                  UTC(USNO)\n",
    "     1.680960000000e+05 1.688022166491e-09 0.000000000000e+00 0.000000000000e+00\n",
    "> STO R   FDMA\n",
    "    2026 03 09 00 00 00 GLUT                                  UTC(SU)\n",
    "     1.315660000000e+05 3.259629011154e-09 0.000000000000e+00 0.000000000000e+00\n",
    "> STO R   FDMA\n",
    "    2026 03 09 00 00 00 GLGP\n",
    "     1.186060000000e+05-7.450580596924e-09 0.000000000000e+00 0.000000000000e+00\n",
    "> STO E02 IFNV\n",
    "    2026 03 09 00 00 00 GAUT                                  UTCGAL\n",
    "     1.224670000000e+05-9.313225746155e-10 0.000000000000e+00 0.000000000000e+00\n",
    "> STO J03 CNVX\n",
    "    2026 03 12 03 00 00 QZUT                                  UTC(NICT)\n",
    "     9.748200000000e+04 2.037268131971e-10 0.000000000000e+00 0.000000000000e+00\n",
    "> STO C26 CNVX\n",
    "    2026 03 09 22 12 32 BDUT                                  UTC(NTSC)\n",
    "     1.692000000000e+05-1.804437488317e-09 0.000000000000e+00 0.000000000000e+00\n",
    "> STO I06 LNAV\n",
    "    2026 03 09 23 40 00 IRUT                                  UTC(NPLI)\n",
    "     1.717320000000e+05-7.974449545145e-09-8.881784197001e-16 1.110223024625e-16\n"};

static int is_utc(const double* utc, double a0, double a1, double tot, double week) {
    return utc[0] == a0 && utc[1] == a1 && utc[2] == tot && utc[3] == week;
}

/* test 5: BDS D1/D2 headers without padding, STO field order */
static void test_unpadded_header_sto(void) {
    const char* file = "t_rinex4_sto.nav";
    nav_t nav = {0};
    FILE* fp = fopen(file, "w");
    int i, prn;

    assert(fp);
    for (i = 0; i < (int)(sizeof(unpadded_nav) / sizeof(*unpadded_nav)); i++) {
        fputs(unpadded_nav[i], fp);
    }
    fclose(fp);
    readrnx(file, 1, "", NULL, &nav, NULL);
    remove(file);

    assert(nav.n == 2);
    assert(satsys(nav.eph[0].sat, &prn) == SYS_CMP && prn == 6);
    assert(satsys(nav.eph[1].sat, &prn) == SYS_CMP && prn == 1);

    /* Tot and week are those of the reference epoch, not of the transmission time */
    assert(is_utc(nav.utc_gps, 1.688022166491e-09, 0.0, 405504.0, 2409.0));
    assert(is_utc(nav.utc_gal, -9.313225746155e-10, 0.0, 86400.0, 2409.0));
    assert(is_utc(nav.utc_qzs, 2.037268131971e-10, 0.0, 356400.0, 2409.0));
    assert(is_utc(nav.utc_cmp, -1.804437488317e-09, 0.0, 166352.0, 1053.0)); /* BDT week */
    assert(is_utc(nav.utc_irn, -7.974449545145e-09, -8.881784197001e-16, 171600.0, 2409.0));
    assert(nav.utc_irn[8] == 1.110223024625e-16);  /* A2 */
    assert(nav.utc_glo[0] == -3.259629011154e-09); /* tau_C: sign as in the RINEX 3 header */
    assert(nav.utc_glo[1] == 7.450580596924e-09);  /* tau_GPS: RINEX 4 gives -tau_GPS */

    free(nav.eph);
    free(nav.geph);
    free(nav.seph);
    printf("  test_unpadded_header_sto: OK\n");
}

int main(void) {
    printf("t_rinex4: RINEX 4.00 CNAV parsing tests\n");
    test_brd400_counts();
    test_gps_cnav_fields();
    test_bds_cnav_fields();
    test_qzs_cnv2_fields();
    test_unpadded_header_sto();
    printf("t_rinex4: ALL PASSED\n");
    return 0;
}
