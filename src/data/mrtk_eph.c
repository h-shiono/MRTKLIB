/*------------------------------------------------------------------------------
 * mrtk_eph.c : satellite ephemeris and clock functions
 *
 * Copyright (C) 2026 H.SHIONO (MRTKLIB Project)
 * Copyright (C) 2023-2025 Cabinet Office, Japan
 * Copyright (C) 2024-2025 Lighthouse Technology & Consulting Co. Ltd.
 * Copyright (C) 2023-2025 Japan Aerospace Exploration Agency
 * Copyright (C) 2023-2025 TOSHIBA ELECTRONIC TECHNOLOGIES CORPORATION
 * Copyright (C) 2015- Mitsubishi Electric Corp.
 * Copyright (C) 2014 Geospatial Information Authority of Japan
 * Copyright (C) 2014 T.SUZUKI
 * Copyright (C) 2007-2023 T.TAKASU
 *
 * SPDX-License-Identifier: BSD-2-Clause
 *----------------------------------------------------------------------------*/
/**
 * @file mrtk_eph.c
 * @brief MRTKLIB Broadcast Ephemeris Module — Kepler/GLONASS/SBAS orbit and
 *        clock computation functions.
 *
 * This file contains all broadcast ephemeris orbit/clock computation functions
 * extracted from ephemeris.c with zero algorithmic changes (pure cut-and-paste).
 */
#include "mrtklib/mrtk_eph.h"

#include <math.h>

#include "mrtklib/mrtk_astro.h"
#include "mrtklib/mrtk_const.h"
#include "mrtklib/mrtk_mat.h"
#include "mrtklib/mrtk_nav.h"
#include "mrtklib/mrtk_obs.h"
#include "mrtklib/mrtk_time.h"
#include "mrtklib/mrtk_trace.h"

/*============================================================================
 * Constants (duplicated from rtklib.h / ephemeris.c to avoid header dependency)
 *===========================================================================*/

#define PI 3.1415926535897932 /* pi */
#define CLIGHT 299792458.0    /* speed of light (m/s) */
#define OMGE 7.2921151467E-5  /* earth angular velocity (IS-GPS) (rad/s) */

#define SQR(x) ((x) * (x))

#define RE_GLO 6378136.0      /* radius of earth (m)            ref [2] */
#define MU_GPS 3.9860050E14   /* gravitational constant         ref [1] */
#define MU_GLO 3.9860044E14   /* gravitational constant         ref [2] */
#define MU_GAL 3.986004418E14 /* earth gravitational constant   ref [7] */
#define MU_CMP 3.986004418E14 /* earth gravitational constant   ref [9] */
#define J2_GLO 1.0826257E-3   /* 2nd zonal harmonic of geopot   ref [2] */

#define OMGE_GLO 7.292115E-5     /* earth angular velocity (rad/s) ref [2] */
#define OMGE_GAL 7.2921151467E-5 /* earth angular velocity (rad/s) ref [7] */
#define OMGE_CMP 7.292115E-5     /* earth angular velocity (rad/s) ref [9] */

#define SIN_5 -0.0871557427476582 /* sin(-5.0 deg) */
#define COS_5 0.9961946980917456  /* cos(-5.0 deg) */

#define ERREPH_GLO 5.0     /* error of glonass ephemeris (m) */
#define TSTEP 60.0         /* integration step glonass ephemeris (s) */
#define RTOL_KEPLER 1E-13  /* relative tolerance for Kepler equation */
#define MAX_ITER_KEPLER 30 /* max number of iteration of Kelpler */

#define STD_GAL_NAPA 500.0 /* error of galileo ephemeris for NAPA (m) */

/* navigation system identifiers */
#define SYS_NONE 0x00
#define SYS_GPS 0x01
#define SYS_SBS 0x02
#define SYS_GLO 0x04
#define SYS_GAL 0x08
#define SYS_QZS 0x10
#define SYS_CMP 0x20
#define SYS_IRN 0x40

/* max time differences to ephemeris Toe */
#define MAXDTOE 7200.0      /* max time diff to GPS Toe (s) */
#define MAXDTOE_QZS 7200.0  /* max time diff to QZSS Toe (s) */
#define MAXDTOE_GAL 14400.0 /* max time diff to Galileo Toe (s) */
#define MAXDTOE_CMP 21600.0 /* max time diff to BeiDou Toe (s) */
#define MAXDTOE_GLO 1800.0  /* max time diff to GLONASS Toe (s) */
#define MAXDTOE_IRN 7200.0  /* max time diff to IRNSS Toe (s) */
#define MAXDTOE_SBS 360.0   /* max time diff to SBAS Toe (s) */

/* ephemeris option constants */
#define EPHOPT_BRDC 0   /* broadcast ephemeris */
#define EPHOPT_PREC 1   /* precise ephemeris */
#define EPHOPT_SBAS 2   /* broadcast + SBAS */
#define EPHOPT_SSRAPC 3 /* broadcast + SSR_APC */
#define EPHOPT_SSRCOM 4 /* broadcast + SSR_COM */

/* SSR correction constants */
#define DEFURASSR 0.15             /* default accuracy of ssr corr (m) */
#define MAXECORSSR 10.0            /* max orbit correction of ssr (m) */
#define MAXCCORSSR (1E-6 * CLIGHT) /* max clock correction of ssr (m) */
#define MAXAGESSR 60.0             /* max age of ssr orbit and clock (s) */
#define MAXAGESSR_UDI 120.0        /* cap of the udi-extended ssr orbit age (s) */
#define MAXAGESSR_HRCLK 10.0       /* max age of ssr high-rate clock (s) */
#define MAXAGESSR_B2BCLK 30.0      /* max age of PPP-B2b clock correction (s) */
#define MAXAGESSR_PVS 100.0        /* max age of SouthPAN PVS correction from reception (s) */
#define STD_BRDCCLK 30.0           /* error of broadcast clock (m) */

/*============================================================================
 * Forward declarations for legacy functions (resolved at link time)
 *===========================================================================*/

extern int satsys(int sat, int* prn);
extern int sbssatcorr(gtime_t time, int sat, const nav_t* nav, double* rs, double* dts, double* var);

/*============================================================================
 * Static Helpers
 *===========================================================================*/

/* variance by ura ephemeris -------------------------------------------------*/
static double var_uraeph(int sys, int ura) {
    const double ura_value[] = {2.4,  3.4,   4.85,  6.85,  9.65,   13.65,  24.0,  48.0,
                                96.0, 192.0, 384.0, 768.0, 1536.0, 3072.0, 6144.0};
    if (sys == SYS_GAL) { /* galileo sisa (ref [7] 5.1.11) */
        if (ura <= 49) {
            return SQR(ura * 0.01);
        }
        if (ura <= 74) {
            return SQR(0.5 + (ura - 50) * 0.02);
        }
        if (ura <= 99) {
            return SQR(1.0 + (ura - 75) * 0.04);
        }
        if (ura <= 125) {
            return SQR(2.0 + (ura - 100) * 0.16);
        }
        return SQR(STD_GAL_NAPA);
    } else { /* gps ura (ref [1] 20.3.3.3.1.1) */
        return ura < 0 || 14 < ura ? SQR(6144.0) : SQR(ura_value[ura]);
    }
}
/* glonass orbit differential equations --------------------------------------*/
static void deq(const double* x, double* xdot, const double* acc) {
    double a, b, c, r2 = dot(x, x, 3), r3 = r2 * sqrt(r2), omg2 = SQR(OMGE_GLO);

    if (r2 <= 0.0) {
        xdot[0] = xdot[1] = xdot[2] = xdot[3] = xdot[4] = xdot[5] = 0.0;
        return;
    }
    /* ref [2] A.3.1.2 with bug fix for xdot[4],xdot[5] */
    a = 1.5 * J2_GLO * MU_GLO * SQR(RE_GLO) / r2 / r3; /* 3/2*J2*mu*Ae^2/r^5 */
    b = 5.0 * x[2] * x[2] / r2;                        /* 5*z^2/r^2 */
    c = -MU_GLO / r3 - a * (1.0 - b);                  /* -mu/r^3-a(1-b) */
    xdot[0] = x[3];
    xdot[1] = x[4];
    xdot[2] = x[5];
    xdot[3] = (c + omg2) * x[0] + 2.0 * OMGE_GLO * x[4] + acc[0];
    xdot[4] = (c + omg2) * x[1] - 2.0 * OMGE_GLO * x[3] + acc[1];
    xdot[5] = (c - 2.0 * a) * x[2] + acc[2];
}
/* glonass position and velocity by numerical integration --------------------*/
static void glorbit(double t, double* x, const double* acc) {
    double k1[6], k2[6], k3[6], k4[6], w[6];
    int i;

    deq(x, k1, acc);
    for (i = 0; i < 6; i++) {
        w[i] = x[i] + k1[i] * t / 2.0;
    }
    deq(w, k2, acc);
    for (i = 0; i < 6; i++) {
        w[i] = x[i] + k2[i] * t / 2.0;
    }
    deq(w, k3, acc);
    for (i = 0; i < 6; i++) {
        w[i] = x[i] + k3[i] * t;
    }
    deq(w, k4, acc);
    for (i = 0; i < 6; i++) {
        x[i] += (k1[i] + 2.0 * k2[i] + 2.0 * k3[i] + k4[i]) * t / 6.0;
    }
}

/*============================================================================
 * Public Functions
 *===========================================================================*/

/* almanac to satellite position and clock bias --------------------------------
 * compute satellite position and clock bias with almanac (gps, galileo, qzss)
 * args   : gtime_t time     I   time (gpst)
 *          alm_t *alm       I   almanac
 *          double *rs       O   satellite position (ecef) {x,y,z} (m)
 *          double *dts      O   satellite clock bias (s)
 * return : none
 * notes  : see ref [1],[7],[8]
 *-----------------------------------------------------------------------------*/
extern void alm2pos(gtime_t time, const alm_t* alm, double* rs, double* dts) {
    double tk, M, E, Ek, sinE, cosE, u, r, i, O, x, y, sinO, cosO, cosi, mu;
    int n;

    trace(NULL, 4, "alm2pos : time=%s sat=%2d\n", time_str(time, 3), alm->sat);

    tk = timediff(time, alm->toa);

    if (alm->A <= 0.0) {
        rs[0] = rs[1] = rs[2] = *dts = 0.0;
        return;
    }
    mu = satsys(alm->sat, NULL) == SYS_GAL ? MU_GAL : MU_GPS;

    M = alm->M0 + sqrt(mu / (alm->A * alm->A * alm->A)) * tk;
    for (n = 0, E = M, Ek = 0.0; fabs(E - Ek) > RTOL_KEPLER && n < MAX_ITER_KEPLER; n++) {
        Ek = E;
        E -= (E - alm->e * sin(E) - M) / (1.0 - alm->e * cos(E));
    }
    if (n >= MAX_ITER_KEPLER) {
        trace(NULL, 2, "alm2pos: kepler iteration overflow sat=%2d\n", alm->sat);
        return;
    }
    sinE = sin(E);
    cosE = cos(E);
    u = atan2(sqrt(1.0 - alm->e * alm->e) * sinE, cosE - alm->e) + alm->omg;
    r = alm->A * (1.0 - alm->e * cosE);
    i = alm->i0;
    O = alm->OMG0 + (alm->OMGd - OMGE) * tk - OMGE * alm->toas;
    x = r * cos(u);
    y = r * sin(u);
    sinO = sin(O);
    cosO = cos(O);
    cosi = cos(i);
    rs[0] = x * cosO - y * cosi * sinO;
    rs[1] = x * sinO + y * cosi * cosO;
    rs[2] = y * sin(i);
    *dts = alm->f0 + alm->f1 * tk;
}
/* broadcast ephemeris to satellite clock bias ---------------------------------
 * compute satellite clock bias with broadcast ephemeris (gps, galileo, qzss)
 * args   : gtime_t time     I   time by satellite clock (gpst)
 *          eph_t *eph       I   broadcast ephemeris
 * return : satellite clock bias (s) without relativeity correction
 * notes  : see ref [1],[7],[8]
 *          satellite clock does not include relativity correction and tdg
 *-----------------------------------------------------------------------------*/
extern double eph2clk(gtime_t time, const eph_t* eph) {
    double t, ts;
    int i;

    trace(NULL, 4, "eph2clk : time=%s sat=%2d\n", time_str(time, 3), eph->sat);

    t = ts = timediff(time, eph->toc);

    for (i = 0; i < 2; i++) {
        t = ts - (eph->f0 + eph->f1 * t + eph->f2 * t * t);
    }
    return eph->f0 + eph->f1 * t + eph->f2 * t * t;
}
/* broadcast ephemeris to satellite position and clock bias --------------------
 * compute satellite position and clock bias with broadcast ephemeris (gps,
 * galileo, qzss)
 * args   : gtime_t time     I   time (gpst)
 *          eph_t *eph       I   broadcast ephemeris
 *          double *rs       O   satellite position (ecef) {x,y,z} (m)
 *          double *dts      O   satellite clock bias (s)
 *          double *var      O   satellite position and clock variance (m^2)
 * return : none
 * notes  : see ref [1],[7],[8]
 *          satellite clock includes relativity correction without code bias
 *          (tgd or bgd)
 *-----------------------------------------------------------------------------*/
extern void eph2pos(gtime_t time, const eph_t* eph, double* rs, double* dts, double* var) {
    double tk, M, E, Ek, sinE, cosE, u, r, i, O, sin2u, cos2u, x, y, sinO, cosO, cosi, mu, omge, Ak;
    double xg, yg, zg, sino, coso;
    int n, sys, prn;

    trace(NULL, 4, "eph2pos : time=%s sat=%2d\n", time_str(time, 3), eph->sat);

    if (eph->A <= 0.0) {
        rs[0] = rs[1] = rs[2] = *dts = *var = 0.0;
        return;
    }
    tk = timediff(time, eph->toe);

    switch ((sys = satsys(eph->sat, &prn))) {
        case SYS_GAL:
            mu = MU_GAL;
            omge = OMGE_GAL;
            break;
        case SYS_CMP:
            mu = MU_CMP;
            omge = OMGE_CMP;
            break;
        default:
            mu = MU_GPS;
            omge = OMGE;
            break;
    }
    /* CNAV-family ephemerides (GPS CNAV, BDS B-CNAV1/2/3) broadcast a
     * time-varying semi-major axis A(tk) = A0 + Adot*tk and a mean-motion
     * rate correction n = n0 + deln + ndot/2*tk (e.g. BDS-SIS-ICD-B1C-1.0
     * Table 7-2). Legacy LNAV/D1/D2/INAV records decode with Adot=ndot=0,
     * which reduces both expressions to the previous code exactly. */
    Ak = eph->A + eph->Adot * tk;
    M = eph->M0 + (sqrt(mu / (eph->A * eph->A * eph->A)) + eph->deln + 0.5 * eph->ndot * tk) * tk;

    for (n = 0, E = M, Ek = 0.0; fabs(E - Ek) > RTOL_KEPLER && n < MAX_ITER_KEPLER; n++) {
        Ek = E;
        E -= (E - eph->e * sin(E) - M) / (1.0 - eph->e * cos(E));
    }
    if (n >= MAX_ITER_KEPLER) {
        trace(NULL, 2, "eph2pos: kepler iteration overflow sat=%2d\n", eph->sat);
        return;
    }
    sinE = sin(E);
    cosE = cos(E);

    trace(NULL, 4, "kepler: sat=%2d e=%8.5f n=%2d del=%10.3e\n", eph->sat, eph->e, n, E - Ek);

    u = atan2(sqrt(1.0 - eph->e * eph->e) * sinE, cosE - eph->e) + eph->omg;
    r = Ak * (1.0 - eph->e * cosE);
    i = eph->i0 + eph->idot * tk;
    sin2u = sin(2.0 * u);
    cos2u = cos(2.0 * u);
    u += eph->cus * sin2u + eph->cuc * cos2u;
    r += eph->crs * sin2u + eph->crc * cos2u;
    i += eph->cis * sin2u + eph->cic * cos2u;
    x = r * cos(u);
    y = r * sin(u);
    cosi = cos(i);

    /* beidou geo satellite */
    if (sys == SYS_CMP && (prn <= 5 || prn >= 59)) { /* ref [9] table 4-1 */
        O = eph->OMG0 + eph->OMGd * tk - omge * eph->toes;
        sinO = sin(O);
        cosO = cos(O);
        xg = x * cosO - y * cosi * sinO;
        yg = x * sinO + y * cosi * cosO;
        zg = y * sin(i);
        sino = sin(omge * tk);
        coso = cos(omge * tk);
        rs[0] = xg * coso + yg * sino * COS_5 + zg * sino * SIN_5;
        rs[1] = -xg * sino + yg * coso * COS_5 + zg * coso * SIN_5;
        rs[2] = -yg * SIN_5 + zg * COS_5;
    } else {
        O = eph->OMG0 + (eph->OMGd - omge) * tk - omge * eph->toes;
        sinO = sin(O);
        cosO = cos(O);
        rs[0] = x * cosO - y * cosi * sinO;
        rs[1] = x * sinO + y * cosi * cosO;
        rs[2] = y * sin(i);
    }
    tk = timediff(time, eph->toc);
    *dts = eph->f0 + eph->f1 * tk + eph->f2 * tk * tk;

    /* relativity correction */
    *dts -= 2.0 * sqrt(mu * eph->A) * eph->e * sinE / SQR(CLIGHT);

    /* position and clock error variance */
    *var = var_uraeph(sys, eph->sva);
}
/* glonass ephemeris to satellite clock bias -----------------------------------
 * compute satellite clock bias with glonass ephemeris
 * args   : gtime_t time     I   time by satellite clock (gpst)
 *          geph_t *geph     I   glonass ephemeris
 * return : satellite clock bias (s)
 * notes  : see ref [2]
 *-----------------------------------------------------------------------------*/
extern double geph2clk(gtime_t time, const geph_t* geph) {
    double t, ts;
    int i;

    trace(NULL, 4, "geph2clk: time=%s sat=%2d\n", time_str(time, 3), geph->sat);

    t = ts = timediff(time, geph->toe);

    for (i = 0; i < 2; i++) {
        t = ts - (-geph->taun + geph->gamn * t);
    }
    return -geph->taun + geph->gamn * t;
}
/* glonass ephemeris to satellite position and clock bias ----------------------
 * compute satellite position and clock bias with glonass ephemeris
 * args   : gtime_t time     I   time (gpst)
 *          geph_t *geph     I   glonass ephemeris
 *          double *rs       O   satellite position {x,y,z} (ecef) (m)
 *          double *dts      O   satellite clock bias (s)
 *          double *var      O   satellite position and clock variance (m^2)
 * return : none
 * notes  : see ref [2]
 *-----------------------------------------------------------------------------*/
extern void geph2pos(gtime_t time, const geph_t* geph, double* rs, double* dts, double* var) {
    double t, tt, x[6];
    int i;

    trace(NULL, 4, "geph2pos: time=%s sat=%2d\n", time_str(time, 3), geph->sat);

    t = timediff(time, geph->toe);

    *dts = -geph->taun + geph->gamn * t;

    for (i = 0; i < 3; i++) {
        x[i] = geph->pos[i];
        x[i + 3] = geph->vel[i];
    }
    for (tt = t < 0.0 ? -TSTEP : TSTEP; fabs(t) > 1E-9; t -= tt) {
        if (fabs(t) < TSTEP) {
            tt = t;
        }
        glorbit(tt, x, geph->acc);
    }
    for (i = 0; i < 3; i++) {
        rs[i] = x[i];
    }

    *var = SQR(ERREPH_GLO);
}
/* sbas ephemeris to satellite clock bias --------------------------------------
 * compute satellite clock bias with sbas ephemeris
 * args   : gtime_t time     I   time by satellite clock (gpst)
 *          seph_t *seph     I   sbas ephemeris
 * return : satellite clock bias (s)
 * notes  : see ref [3]
 *-----------------------------------------------------------------------------*/
extern double seph2clk(gtime_t time, const seph_t* seph) {
    double t, ts;
    int i;

    trace(NULL, 4, "seph2clk: time=%s sat=%2d\n", time_str(time, 3), seph->sat);

    t = ts = timediff(time, seph->t0);

    for (i = 0; i < 2; i++) {
        t = ts - (seph->af0 + seph->af1 * t); /* parentheses required: iterate clock bias */
    }
    return seph->af0 + seph->af1 * t;
}
/* sbas ephemeris to satellite position and clock bias -------------------------
 * compute satellite position and clock bias with sbas ephemeris
 * args   : gtime_t time     I   time (gpst)
 *          seph_t  *seph    I   sbas ephemeris
 *          double  *rs      O   satellite position {x,y,z} (ecef) (m)
 *          double  *dts     O   satellite clock bias (s)
 *          double  *var     O   satellite position and clock variance (m^2)
 * return : none
 * notes  : see ref [3]
 *-----------------------------------------------------------------------------*/
extern void seph2pos(gtime_t time, const seph_t* seph, double* rs, double* dts, double* var) {
    double t;
    int i;

    trace(NULL, 4, "seph2pos: time=%s sat=%2d\n", time_str(time, 3), seph->sat);

    t = timediff(time, seph->t0);

    for (i = 0; i < 3; i++) {
        rs[i] = seph->pos[i] + seph->vel[i] * t + seph->acc[i] * t * t / 2.0;
    }
    *dts = seph->af0 + seph->af1 * t;

    *var = var_uraeph(SYS_SBS, seph->sva);
}

/*============================================================================
 * Ephemeris Selection and Satellite Position Functions
 * (absorbed from ephemeris.c — pure cut-and-paste)
 *===========================================================================*/

/* variance by ura ssr (ref [10] table 3.3-1 DF389) --------------------------*/
static double var_urassr(int ura) {
    double std;
    if (ura <= 0) {
        return SQR(DEFURASSR);
    }
    if (ura >= 63) {
        return SQR(5.4665);
    }
    std = (pow(3.0, (ura >> 3) & 7) * (1.0 + (ura & 7) / 4.0) - 1.0) * 1E-3;
    return SQR(std);
}
/* navigation message an SSR IODE refers to (#547) ------------------------------
 * CLAS (IS-QZSS-L6-008 Table 4.1.2-13), MADOCA-PPP with anme = 0 (IS-QZSS-MDC
 * Tables 4.2.1-3, 4.2.2-12) and the other SSR services refer GPS/QZSS to LNAV
 * and BDS to D1/D2. RINEX 4 CNAV/CNV2 (pseudo-IODE) and BDS CNV1-3 (same toe
 * as D1) must not match such an IODE. BDS with sel == 1 (PPP-B2b) matches the
 * B-CNAV records in seleph() itself. No fallback to another message type.
 *-----------------------------------------------------------------------------*/
static int ssr_navtype(int sys, int sel, int type) {
    if (sys == SYS_GPS || sys == SYS_QZS) {
        return type == 0;
    }
    if (sys == SYS_CMP && sel != 1) {
        return type < 2;
    }
    return 1;
}
/* select ephemeris ----------------------------------------------------------*/
eph_t* seleph(gtime_t time, int sat, int iode, const nav_t* nav) {
    double t, tmax, tmin;
    int i, j = -1, sys, sel = 0;

    trace(NULL, 4, "seleph  : time=%s sat=%2d iode=%d\n", time_str(time, 3), sat, iode);

    sys = satsys(sat, NULL);
    switch (sys) {
        case SYS_GPS:
            tmax = MAXDTOE + 1.0;
            sel = nav->eph_sel[0];
            break;
        case SYS_GAL:
            tmax = MAXDTOE_GAL;
            sel = nav->eph_sel[2];
            break;
        case SYS_QZS:
            tmax = MAXDTOE_QZS + 1.0;
            sel = nav->eph_sel[3];
            break;
        case SYS_CMP:
            tmax = MAXDTOE_CMP + 1.0;
            sel = nav->eph_sel[4];
            break;
        case SYS_IRN:
            tmax = MAXDTOE_IRN + 1.0;
            sel = nav->eph_sel[5];
            break;
        default:
            tmax = MAXDTOE + 1.0;
            break;
    }
    tmin = tmax + 1.0;

    for (i = 0; i < nav->n; i++) {
        if (nav->eph[i].sat != sat) {
            continue;
        }
        if (iode >= 0 && !ssr_navtype(sys, sel, nav->eph[i].type)) {
            continue;
        }
        if (sys == SYS_CMP) {
            if (sel == 1) {
                /* B-CNAV (B1C/B2a) selection for PPP-B2b: corrections reference
                 * the CNAV IODC/IODE ([1 in mrtk_b2b.c] 6.2.3.2), so match the
                 * explicit iode of CNAV1/CNAV2 records (RINEX 4 types CNV1/CNV2;
                 * eph->type 2/3) instead of the D1/D2 toes-derived CSSR IODE. */
                if (nav->eph[i].type != 2 && nav->eph[i].type != 3) {
                    continue;
                }
                if (iode >= 0 && nav->eph[i].iode != iode) {
                    continue;
                }
            } else if (iode >= 0 && ((int)nav->eph[i].toes % 2048) != (iode * 8) % 2048) {
                continue;
            }
        } else {
            if (iode >= 0 && nav->eph[i].iode != iode) {
                continue;
            }
        }
        if (sys == SYS_GAL) {
            sel = getseleph(nav, SYS_GAL);
            if (sel == 0 && !(nav->eph[i].code & (1 << 9))) {
                continue; /* I/NAV */
            }
            if (sel == 1 && !(nav->eph[i].code & (1 << 8))) {
                continue; /* F/NAV */
            }
            if (timediff(nav->eph[i].toe, time) >= 0.0) {
                continue; /* AOD<=0 */
            }
        }
        if ((t = fabs(timediff(nav->eph[i].toe, time))) > tmax) {
            continue;
        }
        if (iode >= 0) {
            return nav->eph + i;
        }
        if (t <= tmin) {
            j = i;
            tmin = t;
        } /* toe closest to time */
    }
    if (iode >= 0 && nav->eph_prev) {
        /* IODE-specific lookup failed in nav->eph[]. Fall back to eph_prev[],
         * which keeps the previous-IODE eph for each satellite slot. This
         * matters when broadcast eph receives the new IODE (overwriting
         * eph[]) before the CSSR SSR transitions to that IODE; without this
         * fallback, seleph() returns NULL for ~55 s on every Galileo IODnav
         * update, causing periodic DGPS dips. See lessons.md L-041. */
        /* GAL has I/NAV + F/NAV, BDS B-CNAV1 (PPP-B2b) is in set 1 in real time */
        int slot_count = (sys == SYS_GAL || (sys == SYS_CMP && sel == 1)) ? 2 : 1;
        int k;
        for (k = 0; k < slot_count; k++) {
            int slot = (sat - 1) + MAXSAT * k;
            const eph_t* e = &nav->eph_prev[slot];
            if (e->sat != sat || !ssr_navtype(sys, sel, e->type)) {
                continue;
            }
            if (sys == SYS_CMP) {
                if (sel == 1) {
                    if ((e->type != 2 && e->type != 3) || e->iode != iode) {
                        continue;
                    }
                } else if (((int)e->toes % 2048) != (iode * 8) % 2048) {
                    continue;
                }
            } else if (e->iode != iode) {
                continue;
            }
            if (sys == SYS_GAL) {
                int gsel = getseleph(nav, SYS_GAL);
                if (gsel == 0 && !(e->code & (1 << 9))) {
                    continue; /* I/NAV */
                }
                if (gsel == 1 && !(e->code & (1 << 8))) {
                    continue; /* F/NAV */
                }
                if (timediff(e->toe, time) >= 0.0) {
                    continue;
                }
            }
            if (fabs(timediff(e->toe, time)) > tmax) {
                continue;
            }
            return (eph_t*)e;
        }
    }
    if (iode >= 0 || j < 0) {
        trace(NULL, 3, "no broadcast ephemeris: %s sat=%2d iode=%3d\n", time_str(time, 0), sat, iode);
        return NULL;
    }
    return nav->eph + j;
}
/* select glonass ephememeris ------------------------------------------------*/
static geph_t* selgeph(gtime_t time, int sat, int iode, const nav_t* nav) {
    double t, tmax = MAXDTOE_GLO, tmin = tmax + 1.0;
    int i, j = -1;

    trace(NULL, 4, "selgeph : time=%s sat=%2d iode=%2d\n", time_str(time, 3), sat, iode);

    for (i = 0; i < nav->ng; i++) {
        if (nav->geph[i].sat != sat) {
            continue;
        }
        if (iode >= 0 && nav->geph[i].iode != iode) {
            continue;
        }
        if ((t = fabs(timediff(nav->geph[i].toe, time))) > tmax) {
            continue;
        }
        if (iode >= 0) {
            return nav->geph + i;
        }
        if (t <= tmin) {
            j = i;
            tmin = t;
        } /* toe closest to time */
    }
    if (iode >= 0 || j < 0) {
        trace(NULL, 3, "no glonass ephemeris  : %s sat=%2d iode=%2d\n", time_str(time, 0), sat, iode);
        return NULL;
    }
    return nav->geph + j;
}
/* select sbas ephememeris ---------------------------------------------------*/
static seph_t* selseph(gtime_t time, int sat, const nav_t* nav) {
    double t, tmax = MAXDTOE_SBS, tmin = tmax + 1.0;
    int i, j = -1;

    trace(NULL, 4, "selseph : time=%s sat=%2d\n", time_str(time, 3), sat);

    for (i = 0; i < nav->ns; i++) {
        if (nav->seph[i].sat != sat) {
            continue;
        }
        if ((t = fabs(timediff(nav->seph[i].t0, time))) > tmax) {
            continue;
        }
        if (t <= tmin) {
            j = i;
            tmin = t;
        } /* toe closest to time */
    }
    if (j < 0) {
        trace(NULL, 3, "no sbas ephemeris     : %s sat=%2d\n", time_str(time, 0), sat);
        return NULL;
    }
    return nav->seph + j;
}
/* satellite clock with broadcast ephemeris ----------------------------------*/
static int ephclk(gtime_t time, gtime_t teph, int sat, const nav_t* nav, double* dts) {
    eph_t* eph;
    geph_t* geph;
    seph_t* seph;
    int sys;

    trace(NULL, 4, "ephclk  : time=%s sat=%2d\n", time_str(time, 3), sat);

    sys = satsys(sat, NULL);

    if (sys == SYS_GPS || sys == SYS_GAL || sys == SYS_QZS || sys == SYS_CMP || sys == SYS_IRN) {
        if (!(eph = seleph(teph, sat, -1, nav))) {
            return 0;
        }
        *dts = eph2clk(time, eph);
    } else if (sys == SYS_GLO) {
        if (!(geph = selgeph(teph, sat, -1, nav))) {
            return 0;
        }
        if (fabs(geph->taun) > 1.0) {
            return 0; /* reject corrupted GLO clock data */
        }
        *dts = geph2clk(time, geph);
    } else if (sys == SYS_SBS) {
        if (!(seph = selseph(teph, sat, nav))) {
            return 0;
        }
        *dts = seph2clk(time, seph);
    } else {
        return 0;
    }

    return 1;
}
/* satellite position and clock by broadcast ephemeris -----------------------*/
int ephpos(gtime_t time, gtime_t teph, int sat, const nav_t* nav, int iode, double* rs, double* dts, double* var,
           int* svh) {
    eph_t* eph;
    geph_t* geph;
    seph_t* seph;
    double rst[3], dtst[1], tt = 1E-3;
    int i, sys;

    trace(NULL, 4, "ephpos  : time=%s sat=%2d iode=%d\n", time_str(time, 3), sat, iode);

    sys = satsys(sat, NULL);

    *svh = -1;

    if (sys == SYS_GPS || sys == SYS_GAL || sys == SYS_QZS || sys == SYS_CMP || sys == SYS_IRN) {
        if (!(eph = seleph(teph, sat, iode, nav))) {
            return 0;
        }
        eph2pos(time, eph, rs, dts, var);
        time = timeadd(time, tt);
        eph2pos(time, eph, rst, dtst, var);
        *svh = eph->svh;
    } else if (sys == SYS_GLO) {
        if (!(geph = selgeph(teph, sat, iode, nav))) {
            return 0;
        }
        if (fabs(geph->taun) > 1.0) {
            return 0; /* reject corrupted GLO clock data (consistent with ephclk) */
        }
        geph2pos(time, geph, rs, dts, var);
        time = timeadd(time, tt);
        geph2pos(time, geph, rst, dtst, var);
        *svh = geph->svh;
    } else if (sys == SYS_SBS) {
        if (!(seph = selseph(teph, sat, nav))) {
            return 0;
        }
        seph2pos(time, seph, rs, dts, var);
        time = timeadd(time, tt);
        seph2pos(time, seph, rst, dtst, var);
        *svh = seph->svh;
    } else {
        return 0;
    }

    /* satellite velocity and clock drift by differential approx */
    for (i = 0; i < 3; i++) {
        rs[i + 3] = (rst[i] - rs[i]) / tt;
    }
    dts[1] = (dtst[0] - dts[0]) / tt;

    return 1;
}
/* satellite position and clock with sbas correction -------------------------*/
static int satpos_sbas(gtime_t time, gtime_t teph, int sat, const nav_t* nav, double* rs, double* dts, double* var,
                       int* svh) {
    const sbssatp_t* sbs = NULL;
    int i;

    trace(NULL, 4, "satpos_sbas: time=%s sat=%2d\n", time_str(time, 3), sat);

    /* search sbas satellite correciton */
    for (i = 0; i < nav->sbssat.nsat; i++) {
        sbs = nav->sbssat.sat + i;
        if (sbs->sat == sat) {
            break;
        }
    }
    if (i >= nav->sbssat.nsat) {
        trace(NULL, 2, "no sbas correction for orbit: %s sat=%2d\n", time_str(time, 0), sat);
        ephpos(time, teph, sat, nav, -1, rs, dts, var, svh);
        *svh = -1;
        return 0;
    }
    /* satellite position and clock by broadcast ephemeris */
    if (!ephpos(time, teph, sat, nav, sbs->lcorr.iode, rs, dts, var, svh)) {
        return 0;
    }

    /* sbas satellite correction (long term and fast) */
    if (sbssatcorr(time, sat, nav, rs, dts, var)) {
        return 1;
    }
    *svh = -1;
    return 0;
}
/* SSR channel index for satpos_ssr (multi-L6E) -----------------------------*/
static int _ssr_ch_idx = 0;
extern void set_ssr_ch_idx(int ch) {
    if (ch >= 0 && ch < SSR_CH_NUM) {
        _ssr_ch_idx = ch;
    }
}
extern int get_ssr_ch_idx(void) { return _ssr_ch_idx; }

/* satellite position and clock with ssr correction --------------------------*/
static int satpos_ssr(gtime_t time, gtime_t teph, int sat, const nav_t* nav, int opt, double* rs, double* dts,
                      double* var, int* svh) {
    const ssr_t* ssr;
    eph_t* eph;
    double t1, t2, t3, er[3], ea[3], ec[3], rc[3], deph[3], dclk, dant[3] = {0}, tk, maxage1, maxage2;
    int i, sys;

    trace(NULL, 4, "satpos_ssr: time=%s sat=%2d\n", time_str(time, 3), sat);

    ssr = nav->ssr_ch[_ssr_ch_idx] + sat - 1;

    if (!ssr->t0[0].time) {
        trace(NULL, 2, "no ssr orbit correction: %s sat=%2d\n", time_str(time, 0), sat);
        return 0;
    }
    if (!ssr->t0[1].time) {
        trace(NULL, 2, "no ssr clock correction: %s sat=%2d\n", time_str(time, 0), sat);
        return 0;
    }
    /* inconsistency between orbit and clock correction */
    if (ssr->iod[0] != ssr->iod[1]) {
        trace(NULL, 2, "inconsist ssr correction: %s sat=%2d iod=%d %d\n", time_str(time, 0), sat, ssr->iod[0],
              ssr->iod[1]);
        *svh = -1;
        return 0;
    }
    t1 = timediff(time, ssr->t0[0]);
    t2 = timediff(time, ssr->t0[1]);
    t3 = timediff(time, ssr->t0[2]);

    /* ssr orbit and clock correction (ref [4]).
     * The orbit age limit honours the service-declared update interval when it
     * exceeds MAXAGESSR: PPP-B2b broadcasts orbit corrections nominally valid
     * for 96 s (udi[0]=96, BDS-SIS-ICD-PPP-B2b-1.0 Table 6-12) and updates
     * each satellite roughly every 57 s, so a fixed 60 s gate rejects healthy
     * corrections. Sources with udi[0] <= MAXAGESSR (MADOCA, HAS) keep the
     * previous behaviour, and MAXAGESSR_UDI caps the extension so an RTCM-SSR
     * stream declaring a long udint (up to 10800 s) cannot make hours-old
     * orbits acceptable. */
    maxage1 = ssr->udi[0] > MAXAGESSR ? (ssr->udi[0] < MAXAGESSR_UDI ? ssr->udi[0] : MAXAGESSR_UDI) : MAXAGESSR;
    /* PPP-B2b clocks: Table 6-12 gives a 12 s nominal validity, but the live
     * corrections arrive 6-8 s after their epoch and are renewed every 6 s, so
     * a 12 s age limit rejects healthy clocks. MAXAGESSR_B2BCLK (as cssrlib's
     * clock limit) still stops a clock that is no longer renewed sooner than
     * MAXAGESSR. Other sources keep MAXAGESSR. */
    maxage2 = ssr->vendor == SSR_VENDOR_B2B ? MAXAGESSR_B2BCLK : MAXAGESSR;
    /* SouthPAN PVS: 100 s validity from reception of the MT32 (SBAS-STN-0001
     * 5.3.2); t0 is the reception time and udi is 0 */
    if (ssr->vendor == SSR_VENDOR_PVS) {
        maxage1 = maxage2 = MAXAGESSR_PVS;
    }
    if (fabs(t1) > maxage1 || fabs(t2) > maxage2) {
        trace(NULL, 2, "age of ssr error: %s sat=%2d t=%.0f %.0f\n", time_str(time, 0), sat, t1, t2);
        *svh = -1;
        return 0;
    }
    if (ssr->udi[0] >= 1.0) {
        t1 -= ssr->udi[0] / 2.0;
    }
    if (ssr->udi[1] >= 1.0) {
        t2 -= ssr->udi[1] / 2.0;
    }

    for (i = 0; i < 3; i++) {
        deph[i] = ssr->deph[i] + ssr->ddeph[i] * t1;
    }
    dclk = ssr->dclk[0] + ssr->dclk[1] * t2 + ssr->dclk[2] * t2 * t2;

    /* ssr highrate clock correction (ref [4]) */
    if (ssr->iod[0] == ssr->iod[2] && ssr->t0[2].time && fabs(t3) < MAXAGESSR_HRCLK) {
        dclk += ssr->hrclk;
    }
    if (norm(deph, 3) > MAXECORSSR || fabs(dclk) > MAXCCORSSR) {
        trace(NULL, 3, "invalid ssr correction: %s deph=%.1f dclk=%.1f\n", time_str(time, 0), norm(deph, 3), dclk);
        *svh = -1;
        return 0;
    }
    /* satellite position and clock by broadcast ephemeris */
    if (!ephpos(time, teph, sat, nav, ssr->iode, rs, dts, var, svh)) {
        return 0;
    }

    /* satellite clock for gps, galileo and qzss */
    sys = satsys(sat, NULL);
    if (sys == SYS_GPS || sys == SYS_GAL || sys == SYS_QZS || sys == SYS_CMP) {
        if (!(eph = seleph(teph, sat, ssr->iode, nav))) {
            return 0;
        }

        /* satellite clock by clock parameters */
        tk = timediff(time, eph->toc);
        dts[0] = eph->f0 + eph->f1 * tk + eph->f2 * tk * tk;
        dts[1] = eph->f1 + 2.0 * eph->f2 * tk;

        /* relativity correction */
        dts[0] -= 2.0 * dot(rs, rs + 3, 3) / CLIGHT / CLIGHT;

        /* SouthPAN PVS: the DFMC clock correction refers to the GPS L1/L5
         * iono-free clock, so TGD is removed (as cssrlib). Without it the GPS
         * L1/L5 PPP on ALBY 2025-233 has a 5.7 m vertical bias. */
        if (ssr->vendor == SSR_VENDOR_PVS && sys == SYS_GPS) {
            dts[0] -= eph->tgd[0];
        }
    }
    /* SouthPAN PVS: the MT32 orbit correction is ECEF and is added to the
     * broadcast position, which already refers to the antenna phase centre:
     * no satellite antenna offset is added (brdc+ssrcom is rejected for PVS) */
    if (ssr->vendor == SSR_VENDOR_PVS) {
        for (i = 0; i < 3; i++) {
            rs[i] += deph[i];
        }
        dts[0] += dclk / CLIGHT;
        *var = var_urassr(ssr->ura);
        trace(NULL, 5, "satpos_ssr: %s sat=%2d pvs deph=%6.3f %6.3f %6.3f dclk=%6.3f\n", time_str(time, 2), sat,
              deph[0], deph[1], deph[2], dclk);
        return 1;
    }
    /* radial-along-cross directions in ecef */
    if (!normv3(rs + 3, ea)) {
        return 0;
    }
    cross3(rs, rs + 3, rc);
    if (!normv3(rc, ec)) {
        *svh = -1;
        return 0;
    }
    cross3(ea, ec, er);

    /* satellite antenna offset correction */
    if (opt) {
        satantoff(time, rs, sat, nav, dant);
    }
    for (i = 0; i < 3; i++) {
        rs[i] += -(er[i] * deph[0] + ea[i] * deph[1] + ec[i] * deph[2]) + dant[i];
    }
    /* t_corr = t_sv - (dts(brdc) + dclk(ssr) / CLIGHT) (ref [10] eq.3.12-7) */
    dts[0] += dclk / CLIGHT;

    /* variance by ssr ura */
    *var = var_urassr(ssr->ura);

    trace(NULL, 5, "satpos_ssr: %s sat=%2d deph=%6.3f %6.3f %6.3f er=%6.3f %6.3f %6.3f dclk=%6.3f var=%6.3f\n",
          time_str(time, 2), sat, deph[0], deph[1], deph[2], er[0], er[1], er[2], dclk, *var);

    return 1;
}
/* satellite position and clock ------------------------------------------------
 * compute satellite position, velocity and clock
 * args   : gtime_t time     I   time (gpst)
 *          gtime_t teph     I   time to select ephemeris (gpst)
 *          int    sat       I   satellite number
 *          nav_t  *nav      I   navigation data
 *          int    ephopt    I   ephemeris option (EPHOPT_???)
 *          double *rs       O   sat position and velocity (ecef)
 *                               {x,y,z,vx,vy,vz} (m|m/s)
 *          double *dts      O   sat clock {bias,drift} (s|s/s)
 *          double *var      O   sat position and clock error variance (m^2)
 *          int    *svh      O   sat health flag (-1:correction not available)
 * return : status (1:ok,0:error)
 * notes  : satellite position is referenced to antenna phase center
 *          satellite clock does not include code bias correction (tgd or bgd)
 *-----------------------------------------------------------------------------*/
extern int satpos(gtime_t time, gtime_t teph, int sat, int ephopt, const nav_t* nav, double* rs, double* dts,
                  double* var, int* svh) {
    trace(NULL, 4, "satpos  : time=%s sat=%2d ephopt=%d\n", time_str(time, 3), sat, ephopt);

    *svh = 0;

    switch (ephopt) {
        case EPHOPT_BRDC:
            return ephpos(time, teph, sat, nav, -1, rs, dts, var, svh);
        case EPHOPT_SBAS:
            return satpos_sbas(time, teph, sat, nav, rs, dts, var, svh);
        case EPHOPT_SSRAPC:
            return satpos_ssr(time, teph, sat, nav, 0, rs, dts, var, svh);
        case EPHOPT_SSRCOM:
            return satpos_ssr(time, teph, sat, nav, 1, rs, dts, var, svh);
        case EPHOPT_PREC:
            if (!peph2pos(time, sat, nav, 1, rs, dts, var)) {
                break;
            } else {
                return 1;
            }
    }
    *svh = -1;
    return 0;
}
/* Cache ECEF signal PCOs relative to the IF phase center already in rs
 * (three components per ANTEX slot; unused slots stay zero). Use the same
 * transmit epoch as satposs() and the same nominal axes as satantoff(). */
extern void satantpco(gtime_t teph, const obsd_t* obs, const double* rs, const nav_t* nav, double* dant) {
    int sat = obs->sat, j, k, sys, a1, a2;
    double pr = 0.0, dt, xyz[6], clk[2], sun[3], erpv[5] = {0}, r[3], ez[3], ey[3], ex[3], es[3];
    double ref[3];
    gtime_t tx;
    const pcv_t* pcv;
    if (sat <= 0 || sat > MAXSAT) {
        return;
    }
    pcv = nav->pcvs + sat - 1;
    sys = satsys_bd2(sat, NULL);
    a1 = freq_idx2ant_idx(sys, 0, &nav->sigplan);
    a2 = freq_idx2ant_idx(sys, 1, &nav->sigplan);
    /* ANTEX currently has no per-slot presence flag. Do not guess a missing
     * reference or frequency from a zero placeholder or a neighboring slot. */
    if (pcv->sat != sat || a1 < 0 || a1 >= NFREQPCV - 1 || a2 < 0 || a2 >= NFREQPCV - 1 || a1 == a2 ||
        !norm(pcv->off[a1], 3) || !norm(pcv->off[a2], 3)) {
        trace(NULL, 3, "satantpco: missing reference ANTEX PCO sat=%d\n", sat);
        return;
    }
    for (j = 0; j < NFREQ; j++) {
        if ((pr = obs->P[j]) != 0.0) {
            break;
        }
    }
    if (j >= NFREQ || !isfinite(pr)) {
        return;
    }
    tx = timeadd(obs->time, -pr / CLIGHT);
    if (!ephclk(tx, teph, sat, nav, &dt) || !peph2pos(timeadd(tx, -dt), sat, nav, 0, xyz, clk, NULL)) {
        trace(NULL, 3, "satantpco: cannot recover precise CoM sat=%d\n", sat);
        return;
    }
    tx = timeadd(tx, -dt);
    sunmoonpos(gpst2utc(tx), erpv, sun, NULL, NULL);
    for (j = 0; j < 3; j++) {
        r[j] = -xyz[j];
        ref[j] = rs[j] - xyz[j];
    }
    if (!normv3(r, ez)) {
        return;
    }
    for (j = 0; j < 3; j++) {
        r[j] = sun[j] - xyz[j];
    }
    if (!normv3(r, es)) {
        return;
    }
    cross3(ez, es, r);
    if (!normv3(r, ey)) {
        return;
    }
    cross3(ey, ez, ex);
    for (j = 0; j < NFREQ; j++) {
        const char* signal;
        int slot;
        if (!obs->code[j] || obs->P[j] == 0.0 || obs->L[j] == 0.0) {
            continue;
        }
        signal = code2obs(obs->code[j]);
        slot = freq_num2ant_idx(sys, signal[0] >= '1' && signal[0] <= '9' ? signal[0] - '0' : 0);
        if (slot < 0 || slot >= NFREQPCV - 1 || slot != freq_idx2ant_idx(sys, j, &nav->sigplan) ||
            !norm(pcv->off[slot], 3)) {
            trace(NULL, 3, "satantpco: missing or mismatched ANTEX PCO sat=%d signal=%s slot=%d\n", sat, signal, slot);
            continue;
        }
        for (k = 0; k < 3; k++) {
            dant[3 * slot + k] =
                ex[k] * pcv->off[slot][0] + ey[k] * pcv->off[slot][1] + ez[k] * pcv->off[slot][2] - ref[k];
        }
    }
}
/* satellite positions and clocks ----------------------------------------------
 * compute satellite positions, velocities and clocks
 * args   : gtime_t teph     I   time to select ephemeris (gpst)
 *          obsd_t *obs      I   observation data
 *          int    n         I   number of observation data
 *          nav_t  *nav      I   navigation data
 *          int    ephopt    I   ephemeris option (EPHOPT_???)
 *          double *rs       O   satellite positions and velocities (ecef)
 *          double *dts      O   satellite clocks
 *          double *var      O   sat position and clock error variances (m^2)
 *          int    *svh      O   sat health flag (-1:correction not available)
 * return : none
 * notes  : rs [(0:2)+i*6]= obs[i] sat position {x,y,z} (m)
 *          rs [(3:5)+i*6]= obs[i] sat velocity {vx,vy,vz} (m/s)
 *          dts[(0:1)+i*2]= obs[i] sat clock {bias,drift} (s|s/s)
 *          var[i]        = obs[i] sat position and clock error variance (m^2)
 *          svh[i]        = obs[i] sat health flag
 *          if no navigation data, set 0 to rs[], dts[], var[] and svh[]
 *          satellite position and clock are values at signal transmission time
 *          satellite position is referenced to antenna phase center
 *          satellite clock does not include code bias correction (tgd or bgd)
 *          any pseudorange and broadcast ephemeris are always needed to get
 *          signal transmission time
 *-----------------------------------------------------------------------------*/
extern void satposs(gtime_t teph, const obsd_t* obs, int n, const nav_t* nav, int ephopt, double* rs, double* dts,
                    double* var, int* svh) {
    gtime_t time[2 * MAXOBS] = {{0}};
    double dt, pr;
    int i, j;

    trace(NULL, 3, "satposs : teph=%s n=%d ephopt=%d\n", time_str(teph, 3), n, ephopt);

    for (i = 0; i < n && i < 2 * MAXOBS; i++) {
        for (j = 0; j < 6; j++) {
            rs[j + i * 6] = 0.0;
        }
        for (j = 0; j < 2; j++) {
            dts[j + i * 2] = 0.0;
        }
        var[i] = 0.0;
        svh[i] = 0;

        /* search any pseudorange */
        for (j = 0, pr = 0.0; j < NFREQ; j++) {
            if ((pr = obs[i].P[j]) != 0.0) {
                break;
            }
        }

        if (j >= NFREQ) {
            trace(NULL, 3, "no pseudorange %s sat=%2d\n", time_str(obs[i].time, 3), obs[i].sat);
            continue;
        }
        /* transmission time by satellite clock */
        time[i] = timeadd(obs[i].time, -pr / CLIGHT);

        /* satellite clock bias by broadcast ephemeris */
        if (!ephclk(time[i], teph, obs[i].sat, nav, &dt)) {
            trace(NULL, 3, "no broadcast clock %s sat=%2d\n", time_str(time[i], 3), obs[i].sat);
            continue;
        }
        time[i] = timeadd(time[i], -dt);

        /* satellite position and clock at transmission time */
        if (!satpos(time[i], teph, obs[i].sat, ephopt, nav, rs + i * 6, dts + i * 2, var + i, svh + i)) {
            trace(NULL, 3, "no ephemeris %s sat=%2d\n", time_str(time[i], 3), obs[i].sat);
            continue;
        }
        /* if no precise clock available, use broadcast clock instead */
        if (dts[i * 2] == 0.0) {
            if (!ephclk(time[i], teph, obs[i].sat, nav, dts + i * 2)) {
                continue;
            }
            dts[1 + i * 2] = 0.0;
            var[i] = SQR(STD_BRDCCLK);
        }
    }
    for (i = 0; i < n && i < 2 * MAXOBS; i++) {
        trace(NULL, 4, "%s sat=%2d rs=%13.3f %13.3f %13.3f dts=%12.3f var=%7.3f svh=%02X\n", time_str(time[i], 6),
              obs[i].sat, rs[i * 6], rs[1 + i * 6], rs[2 + i * 6], dts[i * 2] * 1E9, var[i], svh[i]);
    }
}
/* set selected satellite ephemeris --------------------------------------------
 * Set selected satellite ephemeris for multiple ones like LNAV - CNAV, I/NAV -
 * F/NAV. Call it before calling satpos(),satposs() to use unselected one.
 * args   : nav_t  *nav      IO  navigation data
 *          int    sys       I   satellite system (SYS_???)
 *          int    sel       I   selection of ephemeris
 *                                 GPS,QZS : 0:LNAV ,1:CNAV  (default: LNAV)
 *                                 GAL     : 0:I/NAV,1:F/NAV (default: I/NAV)
 *                                 BDS     : 0:D1/D2,1:B-CNAV1/B-CNAV2 (default: D1/D2)
 *                                 others  : undefined
 * return : none
 * notes  : the selection is per nav_t, i.e. per solver (#469).
 *-----------------------------------------------------------------------------*/
extern void setseleph(nav_t* nav, int sys, int sel) {
    switch (sys) {
        case SYS_GPS:
            nav->eph_sel[0] = sel;
            break;
        case SYS_GLO:
            nav->eph_sel[1] = sel;
            break;
        case SYS_GAL:
            nav->eph_sel[2] = sel;
            break;
        case SYS_QZS:
            nav->eph_sel[3] = sel;
            break;
        case SYS_CMP:
            nav->eph_sel[4] = sel;
            break;
        case SYS_IRN:
            nav->eph_sel[5] = sel;
            break;
        case SYS_SBS:
            nav->eph_sel[6] = sel;
            break;
    }
}
/* get selected satellite ephemeris -------------------------------------------
 * Get the selected satellite ephemeris.
 * args   : nav_t  *nav      I   navigation data
 *          int    sys       I   satellite system (SYS_???)
 * return : selected ephemeris
 *            refer setseleph()
 *-----------------------------------------------------------------------------*/
extern int getseleph(const nav_t* nav, int sys) {
    switch (sys) {
        case SYS_GPS:
            return nav->eph_sel[0];
        case SYS_GLO:
            return nav->eph_sel[1];
        case SYS_GAL:
            return nav->eph_sel[2];
        case SYS_QZS:
            return nav->eph_sel[3];
        case SYS_CMP:
            return nav->eph_sel[4];
        case SYS_IRN:
            return nav->eph_sel[5];
        case SYS_SBS:
            return nav->eph_sel[6];
    }
    return 0;
}
