/*------------------------------------------------------------------------------
 * mrtk_rtkpos.c : RTK positioning functions
 *
 * Copyright (C) 2026 H.SHIONO (MRTKLIB Project)
 * Copyright (C) 2023-2025 Cabinet Office, Japan
 * Copyright (C) 2024-2025 Lighthouse Technology & Consulting Co. Ltd.
 * Copyright (C) 2023-2025 Japan Aerospace Exploration Agency
 * Copyright (C) 2023-2025 TOSHIBA ELECTRONIC TECHNOLOGIES CORPORATION
 * Copyright (C) 2015- Mitsubishi Electric Corp.
 * Copyright (C) 2014 Geospatial Information Authority of Japan
 * Copyright (C) 2014 T.SUZUKI
 * Copyright (C) 2013- Tim Everett (rtklibexplorer) [demo5 RTK enhancements]
 * Copyright (C) 2007-2023 T.TAKASU
 *
 * SPDX-License-Identifier: BSD-2-Clause
 *----------------------------------------------------------------------------*/
#include "mrtklib/mrtk_rtkpos.h"

#include <math.h>
#include <stdarg.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../data/mrtk_obs_entry.h"
#include "mrtklib/mrtk_antenna.h"
#include "mrtklib/mrtk_atmos.h"
#include "mrtklib/mrtk_bias_sinex.h"
#include "mrtklib/mrtk_bits.h"
#include "mrtklib/mrtk_clas.h"
#include "mrtklib/mrtk_const.h"
#include "mrtklib/mrtk_coords.h"
#include "mrtklib/mrtk_fcb.h"
#include "mrtklib/mrtk_lambda.h"
#include "mrtklib/mrtk_madoca.h"
#include "mrtklib/mrtk_mat.h"
#include "mrtklib/mrtk_peph.h"
#include "mrtklib/mrtk_ppp.h"
#include "mrtklib/mrtk_ppp_rtk.h"
#include "mrtklib/mrtk_spp.h"
#include "mrtklib/mrtk_sys.h"
#include "mrtklib/mrtk_tides.h"
#include "mrtklib/mrtk_trace.h"
#include "mrtklib/mrtk_vrs.h"

/* local constants (duplicated from rtklib.h to avoid circular dependency) */
#define CLIGHT 299792458.0 /* speed of light (m/s) */
#define D2R (3.1415926535897932384626433832795 / 180.0)
#define R2D (180.0 / 3.1415926535897932384626433832795)
#define FREQ1 1.57542E9 /* L1/E1/B1C  frequency (Hz) */

#define SYS_NONE 0x00 /* navigation system: none */
#define SYS_GPS 0x01  /* navigation system: GPS */
#define SYS_SBS 0x02  /* navigation system: SBAS */
#define SYS_GLO 0x04  /* navigation system: GLONASS */
#define SYS_GAL 0x08  /* navigation system: Galileo */
#define SYS_QZS 0x10  /* navigation system: QZSS */
#define SYS_CMP 0x20  /* navigation system: BeiDou */
#define SYS_IRN 0x40  /* navigation system: IRNSS */

#define EFACT_GPS 1.0 /* error factor: GPS */
#define EFACT_GLO 1.5 /* error factor: GLONASS */
#define EFACT_SBS 3.0 /* error factor: SBAS */

#define INT_SWAP_STAT 86400.0 /* swap interval of solution status (s) */
#define SSR_VENDOR_L6 0       /* SSR vendor: L6 */
#define SSR_VENDOR_RTCM 1     /* SSR vendor: RTCM */
#define MAXAGESSRL6 60.0      /* max age of SSR L6 (s) */

/* forward declarations (implemented in rtkcmn.c/ppp_iono.c, resolved at link time) */
extern int miono_get_corr(const double* rr, nav_t* nav);

/* constants/macros ----------------------------------------------------------*/

#define SQR(x) ((x) * (x))
#define SQRT(x) ((x) <= 0.0 || (x) != (x) ? 0.0 : sqrt(x))
#define MIN(x, y) ((x) <= (y) ? (x) : (y))
#define ROUND(x) (int)floor((x) + 0.5)

#define VAR_POS SQR(30.0)   /* initial variance of receiver pos (m^2) */
#define VAR_VEL SQR(10.0)   /* initial variance of receiver vel ((m/s)^2) */
#define VAR_ACC SQR(10.0)   /* initial variance of receiver acc ((m/ss)^2) */
#define VAR_HWBIAS SQR(1.0) /* initial variance of h/w bias ((m/MHz)^2) */
#define VAR_GRA SQR(0.001)  /* initial variance of gradient (m^2) */
#define INIT_ZWD 0.15       /* initial zwd (m) */

#define PRN_HWBIAS 1E-6 /* process noise of h/w bias (m/MHz/sqrt(s)) */
#define GAP_RESION 120  /* gap to reset ionosphere parameters (epochs) */
#define MAXACC 30.0     /* max accel for doppler slip detection (m/s^2) */

#define TTOL_MOVEB (1.0 + 2 * DTTOL)
/* time sync tolerance for moving-baseline (s) */

/* number of parameters (pos,ionos,tropos,hw-bias,phase-bias,real,estimated) */
#define NF(opt) ((opt)->ionoopt == IONOOPT_IFLC ? 1 : (opt)->nf)
#define NP(opt) ((opt)->dynamics == 0 ? 3 : 9)
#define NI(opt) (((opt)->ionoopt != IONOOPT_EST && (opt)->ionoopt != IONOOPT_EST_ADPT) ? 0 : MAXSAT)
#define NT(opt) ((opt)->tropopt < TROPOPT_EST ? 0 : ((opt)->tropopt < TROPOPT_ESTG ? 2 : 6))
#define NL(opt) ((opt)->glomodear != 2 ? 0 : NFREQGLO)
#define NB(opt) ((opt)->mode <= PMODE_DGPS ? 0 : MAXSAT * NF(opt))
#define NR(opt) (NP(opt) + NI(opt) + NT(opt) + NL(opt))
#define NX(opt) (NR(opt) + NB(opt))

/* state variable index */
#define II(s, opt) (NP(opt) + (s) - 1)                     /* ionos (s:satellite no) */
#define IT(r, opt) (NP(opt) + NI(opt) + NT(opt) / 2 * (r)) /* tropos (r:0=rov,1:ref) */
#define IL(f, opt) (NP(opt) + NI(opt) + NT(opt) + (f))     /* receiver h/w bias */
#define IB(s, f, opt) (NR(opt) + MAXSAT * (f) + (s) - 1)   /* phase bias (s:satno,f:freq) */

/* polynomial coefficients for adaptive AR ratio threshold based on sat-pair count
   (fitted to LAMBDA reliability curves from TU Delft; valid for 1–50 pairs) */
static const double ar_poly_coeffs[3][5] = {
    {-1.94058448e-01, -7.79023476e+00, 1.24231120e+02, -4.03126050e+02, 3.50413202e+02},
    {6.42237302e-01, -8.39813962e+00, 2.92107285e+01, -2.37577308e+01, -1.14307128e+00},
    {-2.22600390e-02, 3.23169103e-01, -1.39837429e+00, 2.19282996e+00, -5.34583971e-02}};

/* global variables ----------------------------------------------------------*/
static int statlevel = 0;         /* rtk status output level (0:off) */
static FILE* fp_stat = NULL;      /* rtk status file pointer */
static char file_stat[1024] = ""; /* rtk status file original path */
static gtime_t time_stat = {0};   /* rtk status file time */

/* open solution status file ---------------------------------------------------
 * open solution status file and set output level
 * args   : char     *file   I   rtk status file
 *          int      level   I   rtk status level (0: off)
 * return : status (1:ok,0:error)
 * notes  : file can constain time keywords (%Y,%y,%m...) defined in reppath().
 *          The time to replace keywords is based on UTC of CPU time.
 * output : solution status file record format
 *
 *   $POS,week,tow,stat,posx,posy,posz,posxf,posyf,poszf
 *          week/tow : gps week no/time of week (s)
 *          stat     : solution status
 *          posx/posy/posz    : position x/y/z ecef (m) float
 *          posxf/posyf/poszf : position x/y/z ecef (m) fixed
 *
 *   $VELACC,week,tow,stat,vele,veln,velu,acce,accn,accu,velef,velnf,veluf,accef,accnf,accuf
 *          week/tow : gps week no/time of week (s)
 *          stat     : solution status
 *          vele/veln/velu    : velocity e/n/u (m/s) float
 *          acce/accn/accu    : acceleration e/n/u (m/s^2) float
 *          velef/velnf/veluf : velocity e/n/u (m/s) fixed
 *          accef/accnf/accuf : acceleration e/n/u (m/s^2) fixed
 *
 *   $CLK,week,tow,stat,clk1,clk2,clk3,clk4
 *          week/tow : gps week no/time of week (s)
 *          stat     : solution status
 *          clk1     : receiver clock bias GPS (ns)
 *          clk2     : receiver clock bias GLO-GPS (ns)
 *          clk3     : receiver clock bias GAL-GPS (ns)
 *          clk4     : receiver clock bias BDS-GPS (ns)
 *
 *   $CLK,week,tow,stat,rcv,clkG,clkR,clkE,clkC,clkI,clkJ,clkC2,
 *        stdG,stdR,stdE,stdC,stdI,stdJ,stdC2     (PPP modes 6-8, one line)
 *          week/tow : gps week no/time of week (s)
 *          stat     : solution status
 *          rcv      : receiver (1:rover)
 *          clk*     : receiver clock of GPS, GLO, GAL, BDS-3, IRN, QZS and
 *                     BDS-2 (ns), each the estimated state, not an offset to
 *                     GPS
 *          std*     : their standard deviations (ns)
 *                     a system with no satellite in the solution is 0 in both
 *
 *   $ION,week,tow,stat,sat,az,el,ion,ion-fixed
 *          week/tow : gps week no/time of week (s)
 *          stat     : solution status
 *          sat      : satellite id
 *          az/el    : azimuth/elevation angle(deg)
 *          ion      : vertical ionospheric delay L1 (m) float
 *          ion-fixed: vertical ionospheric delay L1 (m) fixed
 *
 *   $TROP,week,tow,stat,rcv,ztd,ztdf
 *          week/tow : gps week no/time of week (s)
 *          stat     : solution status
 *          rcv      : receiver (1:rover,2:base station)
 *          ztd      : zenith total delay (m) float
 *          ztdf     : zenith total delay (m) fixed
 *
 *   $HWBIAS,week,tow,stat,frq,bias,biasf
 *          week/tow : gps week no/time of week (s)
 *          stat     : solution status
 *          frq      : frequency (1:L1,2:L2,...)
 *          bias     : h/w bias coefficient (m/MHz) float
 *          biasf    : h/w bias coefficient (m/MHz) fixed
 *
 *   $SAT,week,tow,sat,frq,az,el,resp,resc,vsat,snr,fix,slip,lock,outc,slipc,rejc,code
 *          week/tow : gps week no/time of week (s)
 *          sat/frq  : satellite id/frequency (1:L1,2:L2,...)
 *          az/el    : azimuth/elevation angle (deg)
 *          resp     : pseudorange residual (m)
 *          resc     : carrier-phase residual (m)
 *          vsat     : valid data flag (0:invalid,1:valid)
 *          snr      : signal strength (dbHz)
 *          fix      : ambiguity flag  (0:no data,1:float,2:fixed,3:hold,4:ppp)
 *          slip     : cycle-slip flag (bit1:slip,bit2:parity unknown)
 *          lock     : carrier-lock count
 *          outc     : data outage count
 *          slipc    : cycle-slip count
 *          rejc     : data reject (outlier) count
 *          code     : observation code used (1C,2L,...; empty where the engine does
 *                     not record it; iono-free PPP: both codes, 1C+5Q)
 *
 *-----------------------------------------------------------------------------*/
extern int rtkopenstat(const char* file, int level) {
    gtime_t time = utc2gpst(timeget());
    char path[1024];

    trace(NULL, 3, "rtkopenstat: file=%s level=%d\n", file, level);

    if (level <= 0) {
        return 0;
    }

    reppath(file, path, time, "", "");

    if (!(fp_stat = fopen(path, "w"))) {
        trace(NULL, 1, "rtkopenstat: file open error path=%s\n", path);
        return 0;
    }
    strcpy(file_stat, file);
    time_stat = time;
    statlevel = level;
    return 1;
}
/* close solution status file --------------------------------------------------
 * close solution status file
 * args   : none
 * return : none
 *-----------------------------------------------------------------------------*/
extern void rtkclosestat(void) {
    trace(NULL, 3, "rtkclosestat:\n");

    if (fp_stat) {
        fclose(fp_stat);
    }
    fp_stat = NULL;
    file_stat[0] = '\0';
    statlevel = 0;
}
/* write solution status to buffer -------------------------------------------*/
extern int rtkoutstat(rtk_t* rtk, char* buff) {
    ssat_t* ssat;
    double tow, pos[3], vel[3], acc[3], vela[3] = {0}, acca[3] = {0}, xa[3];
    int i, j, week, est, nfreq, nf = NF(&rtk->opt);
    char id[32], *p = buff;

    if (rtk->sol.stat <= SOLQ_NONE) {
        return 0;
    }
    /* write ppp solution status to buffer */
    if (rtk->opt.mode >= PMODE_PPP_KINEMA) {
        return pppoutstat(rtk, buff);
    }
    est = rtk->opt.mode >= PMODE_DGPS;
    nfreq = est ? nf : 1;
    tow = time2gpst(rtk->sol.time, &week);

    /* receiver position */
    if (est) {
        for (i = 0; i < 3; i++) {
            xa[i] = i < rtk->na ? rtk->xa[i] : 0.0;
        }
        p += sprintf(p, "$POS,%d,%.3f,%d,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f\n", week, tow, rtk->sol.stat, rtk->x[0],
                     rtk->x[1], rtk->x[2], xa[0], xa[1], xa[2]);
    } else {
        p += sprintf(p, "$POS,%d,%.3f,%d,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f\n", week, tow, rtk->sol.stat, rtk->sol.rr[0],
                     rtk->sol.rr[1], rtk->sol.rr[2], 0.0, 0.0, 0.0);
    }
    /* receiver velocity and acceleration */
    if (est && rtk->opt.dynamics) {
        ecef2pos(rtk->sol.rr, pos);
        ecef2enu(pos, rtk->x + 3, vel);
        ecef2enu(pos, rtk->x + 6, acc);
        if (rtk->na >= 6) {
            ecef2enu(pos, rtk->xa + 3, vela);
        }
        if (rtk->na >= 9) {
            ecef2enu(pos, rtk->xa + 6, acca);
        }
        p += sprintf(p, "$VELACC,%d,%.3f,%d,%.4f,%.4f,%.4f,%.5f,%.5f,%.5f,%.4f,%.4f,%.4f,%.5f,%.5f,%.5f\n", week, tow,
                     rtk->sol.stat, vel[0], vel[1], vel[2], acc[0], acc[1], acc[2], vela[0], vela[1], vela[2], acca[0],
                     acca[1], acca[2]);
    } else {
        ecef2pos(rtk->sol.rr, pos);
        ecef2enu(pos, rtk->sol.rr + 3, vel);
        p += sprintf(p, "$VELACC,%d,%.3f,%d,%.4f,%.4f,%.4f,%.5f,%.5f,%.5f,%.4f,%.4f,%.4f,%.5f,%.5f,%.5f\n", week, tow,
                     rtk->sol.stat, vel[0], vel[1], vel[2], 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0);
    }
    /* receiver clocks */
    p += sprintf(p, "$CLK,%d,%.3f,%d,%d,%.3f,%.3f,%.3f,%.3f\n", week, tow, rtk->sol.stat, 1, rtk->sol.dtr[0] * 1E9,
                 rtk->sol.dtr[1] * 1E9, rtk->sol.dtr[2] * 1E9, rtk->sol.dtr[3] * 1E9);

    /* ionospheric parameters */
    if (est && rtk->opt.ionoopt == IONOOPT_EST) {
        for (i = 0; i < MAXSAT; i++) {
            ssat = rtk->ssat + i;
            if (!ssat->vs) {
                continue;
            }
            satno2id(i + 1, id);
            j = II(i + 1, &rtk->opt);
            xa[0] = j < rtk->na ? rtk->xa[j] : 0.0;
            p += sprintf(p, "$ION,%d,%.3f,%d,%s,%.1f,%.1f,%.4f,%.4f\n", week, tow, rtk->sol.stat, id,
                         ssat->azel[0] * R2D, ssat->azel[1] * R2D, rtk->x[j], xa[0]);
        }
    }
    /* tropospheric parameters */
    if (est && (rtk->opt.tropopt == TROPOPT_EST || rtk->opt.tropopt == TROPOPT_ESTG)) {
        for (i = 0; i < 2; i++) {
            j = IT(i, &rtk->opt);
            xa[0] = j < rtk->na ? rtk->xa[j] : 0.0;
            p += sprintf(p, "$TROP,%d,%.3f,%d,%d,%.4f,%.4f\n", week, tow, rtk->sol.stat, i + 1, rtk->x[j], xa[0]);
        }
    }
    /* receiver h/w bias */
    if (est && rtk->opt.glomodear == 2) {
        for (i = 0; i < nfreq; i++) {
            j = IL(i, &rtk->opt);
            xa[0] = j < rtk->na ? rtk->xa[j] : 0.0;
            p += sprintf(p, "$HWBIAS,%d,%.3f,%d,%d,%.4f,%.4f\n", week, tow, rtk->sol.stat, i + 1, rtk->x[j], xa[0]);
        }
    }
    return (int)(p - buff);
}
/* swap solution status file -------------------------------------------------*/
static void swapsolstat(void) {
    gtime_t time = utc2gpst(timeget());
    char path[1024];

    if ((int)(time2gpst(time, NULL) / INT_SWAP_STAT) == (int)(time2gpst(time_stat, NULL) / INT_SWAP_STAT)) {
        return;
    }
    time_stat = time;

    if (!reppath(file_stat, path, time, "", "")) {
        return;
    }
    if (fp_stat) {
        fclose(fp_stat);
    }

    if (!(fp_stat = fopen(path, "w"))) {
        trace(NULL, 2, "swapsolstat: file open error path=%s\n", path);
        return;
    }
    trace(NULL, 3, "swapsolstat: path=%s\n", path);
}
/* output solution status ----------------------------------------------------*/
static void outsolstat(rtk_t* rtk) {
    ssat_t* ssat;
    double tow;
    char buff[MAXSOLMSG + 1], id[32], code[16];
    int i, j, k, n, week, nfreq, nf = NF(&rtk->opt);
    int iflc =
        rtk->opt.mode >= PMODE_PPP_KINEMA && rtk->opt.mode <= PMODE_PPP_FIXED && rtk->opt.ionoopt == IONOOPT_IFLC;

    if (statlevel <= 0 || !fp_stat || !rtk->sol.stat) {
        return;
    }

    trace(NULL, 3, "outsolstat:\n");

    /* swap solution status file */
    swapsolstat();

    /* write solution status */
    n = rtkoutstat(rtk, buff);
    buff[n] = '\0';

    fputs(buff, fp_stat);

    if (rtk->sol.stat == SOLQ_NONE || statlevel <= 1) {
        return;
    }

    tow = time2gpst(rtk->sol.time, &week);
    nfreq = rtk->opt.mode >= PMODE_DGPS ? nf : 1;

    /* write residuals and status */
    for (i = 0; i < MAXSAT; i++) {
        ssat = rtk->ssat + i;
        if (!ssat->vs) {
            continue;
        }
        satno2id(i + 1, id);
        for (j = 0; j < nfreq; j++) {
            /* The trailing observation code is empty where the engine does not
             * record the code it used (ssat.code: CLAS PPP-RTK in clas_osr_zdres(),
             * PPP in ppp_res()). The one record of iono-free PPP names both codes
             * of the combination, slot 0 first (1C+5Q). */
            snprintf(code, sizeof(code), "%s", code2obs(ssat->code[j]));
            if (iflc && j == 0 && ssat->code[0] != CODE_NONE) {
                for (k = 1; k < NFREQ; k++) {
                    if (ssat->code[k] != CODE_NONE) {
                        snprintf(code, sizeof(code), "%s+%s", code2obs(ssat->code[0]), code2obs(ssat->code[k]));
                        break;
                    }
                }
            }
            fprintf(fp_stat, "$SAT,%d,%.3f,%s,%d,%.1f,%.1f,%.4f,%.4f,%d,%.1f,%d,%d,%d,%d,%d,%d,%s\n", week, tow, id,
                    j + 1, ssat->azel[0] * R2D, ssat->azel[1] * R2D, ssat->resp[j], ssat->resc[j], ssat->vsat[j],
                    ssat->snr[j] * SNR_UNIT, ssat->fix[j], ssat->slip[j] & 3, ssat->lock[j], ssat->outc[j],
                    ssat->slipc[j], ssat->rejc[j], code);
        }
    }
}
/* save error message --------------------------------------------------------*/
static void errmsg(rtk_t* rtk, const char* format, ...) {
    char buff[256], tstr[32];
    int n;
    va_list ap;
    time2str(rtk->sol.time, tstr, 2);
    n = sprintf(buff, "%s: ", tstr + 11);
    va_start(ap, format);
    n += vsprintf(buff + n, format, ap);
    va_end(ap);
    n = n < MAXERRMSG - rtk->neb ? n : MAXERRMSG - rtk->neb;
    memcpy(rtk->errbuf + rtk->neb, buff, n);
    rtk->neb += n;
    trace(NULL, 2, "%s", buff);
}
/* single-differenced observable of slot k (phase) or k - NFREQ (code) --------*/
static double sdobs(const prcopt_t* opt, const obsd_t* obs, int i, int j, int k) {
    int f = (k < NFREQ) ? k : k - NFREQ;
    int ei = mrtk_sigplan_resolve(&opt->sigplan, obs + i, f);
    int ej = mrtk_sigplan_resolve(&opt->sigplan, obs + j, f);
    double pi = (k < NFREQ) ? obsL(obs + i, ei) : obsP(obs + i, ei);
    double pj = (k < NFREQ) ? obsL(obs + j, ej) : obsP(obs + j, ej);
    return pi == 0.0 || pj == 0.0 ? 0.0 : pi - pj;
}
/* single-differenced geometry-free linear combination of phase --------------*/
static double gfobs(const prcopt_t* opt, const obsd_t* obs, int i, int j, int k, const nav_t* nav) {
    double freq1, freq2, L1, L2;

    freq1 = sat2freq(obs[i].sat, obscode(obs + i, mrtk_sigplan_resolve(&opt->sigplan, obs + i, 0)), nav);
    freq2 = sat2freq(obs[i].sat, obscode(obs + i, mrtk_sigplan_resolve(&opt->sigplan, obs + i, k)), nav);
    L1 = sdobs(opt, obs, i, j, 0);
    L2 = sdobs(opt, obs, i, j, k);
    if (freq1 == 0.0 || freq2 == 0.0 || L1 == 0.0 || L2 == 0.0) {
        return 0.0;
    }
    return L1 * CLIGHT / freq1 - L2 * CLIGHT / freq2;
}
/* single-differenced measurement error variance -----------------------------*/
/* select IFLC second frequency (L5 for Galileo if nf>=3, L2 otherwise) -----*/
static int seliflc(int optnf, int sys) { return (optnf == 2 || sys != SYS_GAL) ? 1 : 2; }
static double varerr(int sat, int sys, double el, double snr_rover, double snr_base, double bl, double dt, int f,
                     const prcopt_t* opt) {
    double a, b, c = opt->err[3] * bl / 1E4, d = CLIGHT * opt->sclkstab * dt, fact;
    double sinel = sin(el), var;
    int nf = NF(opt), frq, code;

    frq = f % nf;
    code = (f < nf) ? 0 : 1;
    /* code uses eratio[frq] directly; phase scaled relative to eratio[0].
     * An unset ratio (prcopt_default leaves eratio[2] = 0) means "same as L1":
     * code falls back to eratio[0], phase to 1.0 — falling back to eratio[0]
     * for phase too inflated 3rd-frequency phase noise by 100^2 (#556) */
    if (code) {
        fact = opt->eratio[frq] > 0.0 ? opt->eratio[frq] : opt->eratio[0];
    } else {
        fact = (opt->eratio[frq] > 0.0 && opt->eratio[0] > 0.0) ? opt->eratio[frq] / opt->eratio[0] : 1.0;
    }

    /* per-constellation error factor */
    switch (sys) {
        case SYS_GPS:
            fact *= EFACT_GPS;
            break;
        case SYS_GLO:
            fact *= EFACT_GLO;
            break;
        case SYS_GAL:
            fact *= EFACT_GAL;
            break;
        case SYS_SBS:
            fact *= EFACT_SBS;
            break;
        case SYS_QZS:
            fact *= EFACT_QZS;
            break;
        case SYS_CMP:
            fact *= EFACT_CMP;
            break;
        case SYS_IRN:
            fact *= EFACT_IRN;
            break;
        default:
            fact *= EFACT_GPS;
            break;
    }
    a = fact * opt->err[1];
    b = fact * opt->err[2];

    var = 2.0 * (a * a + b * b / sinel / sinel + c * c) + d * d;

    if (opt->err[6] > 0.0) { /* add SNR term; SNR=0 is an unknown C/N0, not 0 dBHz: no term for that receiver */
        double e = fact * opt->err[6];
        double snr_max = opt->err[5];
        double dr = snr_max - snr_rover, db = snr_max - snr_base;
        double tr = snr_rover > 0.0 ? pow(10.0, 0.1 * (dr > 0.0 ? dr : 0.0)) : 0.0;
        double tb = snr_base > 0.0 ? pow(10.0, 0.1 * (db > 0.0 ? db : 0.0)) : 0.0;
        var += e * e * (tr + tb);
    }
    /* IFLC noise amplification applied to entire variance (SQR(3)=9×) */
    var *= (opt->ionoopt == IONOOPT_IFLC) ? SQR(3.0) : 1.0;
    return var;
}
/* baseline length -----------------------------------------------------------*/
static double baseline(const double* ru, const double* rb, double* dr) {
    int i;
    for (i = 0; i < 3; i++) {
        dr[i] = ru[i] - rb[i];
    }
    return norm(dr, 3);
}
/* initialize state and covariance -------------------------------------------*/
static void initx(rtk_t* rtk, double xi, double var, int i) {
    int j;
    rtk->x[i] = xi;
    for (j = 0; j < rtk->nx; j++) {
        rtk->P[i + j * rtk->nx] = rtk->P[j + i * rtk->nx] = i == j ? var : 0.0;
    }
}
/* select common satellites between rover and reference station --------------*/
static int selsat(const obsd_t* obs, double* azel, int nu, int nr, const prcopt_t* opt, int* sat, int* iu, int* ir) {
    int i, j, k = 0;

    trace(NULL, 3, "selsat  : nu=%d nr=%d\n", nu, nr);

    for (i = 0, j = nu; i < nu && j < nu + nr; i++, j++) {
        if (obs[i].sat < obs[j].sat) {
            j--;
        } else if (obs[i].sat > obs[j].sat) {
            i--;
        } else if (azel[1 + j * 2] >= opt->elmin) { /* elevation at base station */
            sat[k] = obs[i].sat;
            iu[k] = i;
            ir[k++] = j;
            trace(NULL, 4, "(%2d) sat=%3d iu=%2d ir=%2d\n", k - 1, obs[i].sat, i, j);
        }
    }
    return k;
}
/* temporal update of position/velocity/acceleration -------------------------*/
static void udpos(rtk_t* rtk, double tt) {
    double *F, *P, *FP, *x, *xp, pos[3], Q[9] = {0}, Qv[9], var = 0.0;
    int i, j, *ix, nx;

    trace(NULL, 3, "udpos   : tt=%.3f\n", tt);

    /* fixed mode */
    if (rtk->opt.mode == PMODE_FIXED) {
        for (i = 0; i < 3; i++) {
            initx(rtk, rtk->opt.ru[i], 1E-8, i);
        }
        return;
    }
    /* initialize position for first epoch */
    if (norm(rtk->x, 3) <= 0.0) {
        for (i = 0; i < 3; i++) {
            initx(rtk, rtk->sol.rr[i], VAR_POS, i);
        }
        if (rtk->opt.dynamics) {
            for (i = 3; i < 6; i++) {
                initx(rtk, rtk->sol.rr[i], VAR_VEL, i);
            }
            for (i = 6; i < 9; i++) {
                initx(rtk, 1E-6, VAR_ACC, i);
            }
        }
    }
    /* static mode */
    if (rtk->opt.mode == PMODE_STATIC) {
        return;
    }

    /* kinmatic mode without dynamics */
    if (!rtk->opt.dynamics) {
        for (i = 0; i < 3; i++) {
            initx(rtk, rtk->sol.rr[i], VAR_POS, i);
        }
        return;
    }
    /* check variance of estimated position */
    for (i = 0; i < 3; i++) {
        var += rtk->P[i + i * rtk->nx];
    }
    var /= 3.0;

    if (var > VAR_POS) {
        /* reset position with large variance */
        for (i = 0; i < 3; i++) {
            initx(rtk, rtk->sol.rr[i], VAR_POS, i);
        }
        for (i = 3; i < 6; i++) {
            initx(rtk, rtk->sol.rr[i], VAR_VEL, i);
        }
        for (i = 6; i < 9; i++) {
            initx(rtk, 1E-6, VAR_ACC, i);
        }
        trace(NULL, 2, "reset rtk position due to large variance: var=%.3f\n", var);
        return;
    }
    /* F assumes the first nine slots are position, velocity and acceleration.
     * Keep those slots even when a motion component is exactly zero. */
    ix = imat(rtk->nx, 1);
    for (i = nx = 0; i < rtk->nx; i++) {
        if (i < 9 || (rtk->x[i] != 0.0 && rtk->P[i + i * rtk->nx] > 0.0)) {
            ix[nx++] = i;
        }
    }
    /* state transition of position/velocity/acceleration */
    F = eye(nx);
    P = mat(nx, nx);
    FP = mat(nx, nx);
    x = mat(nx, 1);
    xp = mat(nx, 1);

    for (i = 0; i < 6; i++) {
        F[i + (i + 3) * nx] = tt;
    }
    /* include accel coupling only when position variance is low (converged) */
    if (var < rtk->opt.thresar[1]) {
        for (i = 0; i < 3; i++) {
            F[i + (i + 6) * nx] = (tt >= 0.0 ? 1.0 : -1.0) * SQR(tt) / 2.0;
        }
    } else {
        trace(NULL, 3, "pos var too high for accel term: var=%.4f\n", var);
    }
    for (i = 0; i < nx; i++) {
        x[i] = rtk->x[ix[i]];
        for (j = 0; j < nx; j++) {
            P[i + j * nx] = rtk->P[ix[i] + ix[j] * rtk->nx];
        }
    }
    /* x=F*x, P=F*P*F+Q */
    matmul("NN", nx, 1, nx, 1.0, F, x, 0.0, xp);
    matmul("NN", nx, nx, nx, 1.0, F, P, 0.0, FP);
    matmul("NT", nx, nx, nx, 1.0, FP, F, 0.0, P);

    for (i = 0; i < nx; i++) {
        rtk->x[ix[i]] = xp[i];
        for (j = 0; j < nx; j++) {
            rtk->P[ix[i] + ix[j] * rtk->nx] = P[i + j * nx];
        }
    }
    /* process noise added to only acceleration */
    Q[0] = Q[4] = SQR(rtk->opt.prn[3]) * fabs(tt);
    Q[8] = SQR(rtk->opt.prn[4]) * fabs(tt);
    ecef2pos(rtk->x, pos);
    covecef(pos, Q, Qv);
    for (i = 0; i < 3; i++) {
        for (j = 0; j < 3; j++) {
            rtk->P[i + 6 + (j + 6) * rtk->nx] += Qv[i + j * 3];
        }
    }
    free(ix);
    free(F);
    free(P);
    free(FP);
    free(x);
    free(xp);
}
/* temporal update of ionospheric parameters ---------------------------------*/
static void udion(rtk_t* rtk, double tt, double bl, const int* sat, int ns) {
    double el, fact;
    int i, j;

    trace(NULL, 3, "udion   : tt=%.3f bl=%.0f ns=%d\n", tt, bl, ns);

    for (i = 1; i <= MAXSAT; i++) {
        j = II(i, &rtk->opt);
        if (rtk->x[j] != 0.0 && rtk->ssat[i - 1].outc[0] > GAP_RESION && rtk->ssat[i - 1].outc[1] > GAP_RESION) {
            rtk->x[j] = 0.0;
        }
    }
    for (i = 0; i < ns; i++) {
        j = II(sat[i], &rtk->opt);

        if (rtk->x[j] == 0.0) {
            initx(rtk, 1E-6, SQR(rtk->opt.std[1] * bl / 1E4), j);
        } else {
            /* elevation dependent factor of process noise */
            el = rtk->ssat[sat[i] - 1].azel[1];
            fact = cos(el);
            rtk->P[j + j * rtk->nx] += SQR(rtk->opt.prn[1] * bl / 1E4 * fact) * fabs(tt);
        }
    }
}
/* temporal update of tropospheric parameters --------------------------------*/
static void udtrop(rtk_t* rtk, double tt, double bl) {
    int i, j, k;

    trace(NULL, 3, "udtrop  : tt=%.3f\n", tt);

    for (i = 0; i < 2; i++) {
        j = IT(i, &rtk->opt);

        if (rtk->x[j] == 0.0) {
            initx(rtk, INIT_ZWD, SQR(rtk->opt.std[2]), j); /* initial zwd */

            if (rtk->opt.tropopt >= TROPOPT_ESTG) {
                for (k = 0; k < 2; k++) {
                    initx(rtk, 1E-6, VAR_GRA, ++j);
                }
            }
        } else {
            rtk->P[j + j * rtk->nx] += SQR(rtk->opt.prn[2]) * fabs(tt);

            if (rtk->opt.tropopt >= TROPOPT_ESTG) {
                for (k = 0; k < 2; k++) {
                    rtk->P[++j * (1 + rtk->nx)] += SQR(rtk->opt.prn[2] * 0.3) * fabs(tt);
                }
            }
        }
    }
}
/* temporal update of receiver h/w biases ------------------------------------*/
static void udrcvbias(rtk_t* rtk, double tt) {
    int i, j;

    trace(NULL, 3, "udrcvbias: tt=%.3f\n", tt);

    for (i = 0; i < NFREQGLO; i++) {
        j = IL(i, &rtk->opt);

        if (rtk->x[j] == 0.0) {
            initx(rtk, 1E-6, VAR_HWBIAS, j);
        }
        /* hold to fixed solution */
        else if (rtk->nfix >= rtk->opt.minfix && rtk->sol.ratio > rtk->opt.thresar[0]) {
            initx(rtk, rtk->xa[j], rtk->Pa[j + j * rtk->na], j);
        } else {
            rtk->P[j + j * rtk->nx] += SQR(PRN_HWBIAS) * fabs(tt);
        }
    }
}
/* detect cycle slip by LLI --------------------------------------------------*/
/* detect cycle slip by observation code change (e.g. C1C→C1S switch) --------*/
static void detslp_code(rtk_t* rtk, const obsd_t* obs, int i, int rcv) {
    int f, sat = obs[i].sat, nf = rtk->opt.nf < NFREQ ? rtk->opt.nf : NFREQ;
    for (f = 0; f < nf; f++) {
        uint8_t code = obscode(obs + i, mrtk_sigplan_resolve(&rtk->opt.sigplan, obs + i, f));
        if (code == CODE_NONE) {
            continue;
        }
        uint8_t ccode = rtk->ssat[sat - 1].codeprev[f][rcv - 1];
        if (code != ccode) {
            rtk->ssat[sat - 1].codeprev[f][rcv - 1] = code;
            /* if previously tracked, flag as cycle slip */
            if (ccode != CODE_NONE) {
                rtk->ssat[sat - 1].slip[f] |= 1;
                errmsg(rtk,
                       "slip detected code change (sat=%2d rcv=%d F=%d "
                       "%s->%s)\n",
                       sat, rcv, f + 1, code2obs(ccode), code2obs(code));
            }
        }
    }
}
/* detect cycle slip by LLI --------------------------------------------------*/
static void detslp_ll(rtk_t* rtk, const obsd_t* obs, int i, int rcv) {
    uint32_t slip, LLI;
    uint8_t lli;
    int f, e, sat = obs[i].sat;

    trace(NULL, 3, "detslp_ll: i=%d rcv=%d\n", i, rcv);

    for (f = 0; f < rtk->opt.nf; f++) {
        e = mrtk_sigplan_resolve(&rtk->opt.sigplan, obs + i, f);
        if (obsL(obs + i, e) == 0.0 || fabs(timediff(obs[i].time, rtk->ssat[sat - 1].pt[rcv - 1][f])) < DTTOL) {
            continue;
        }
        lli = obsLLI(obs + i, e);

        /* restore previous LLI */
        if (rcv == 1) {
            LLI = getbitu(&rtk->ssat[sat - 1].slip[f], 0, 2); /* rover */
        } else {
            LLI = getbitu(&rtk->ssat[sat - 1].slip[f], 2, 2); /* base  */
        }

        /* detect slip by cycle slip flag in LLI */
        if (rtk->tt >= 0.0) { /* forward */
            if (lli & 1) {
                errmsg(rtk, "slip detected forward  (sat=%2d rcv=%d F=%d LLI=%x)\n", sat, rcv, f + 1, lli);
            }
            slip = lli;
        } else { /* backward */
            if (LLI & 1) {
                errmsg(rtk, "slip detected backward (sat=%2d rcv=%d F=%d LLI=%x)\n", sat, rcv, f + 1, LLI);
            }
            slip = LLI;
        }
        /* detect slip by parity unknown flag transition in LLI */
        if (((LLI & 2) && !(lli & 2)) || (!(LLI & 2) && (lli & 2))) {
            errmsg(rtk, "slip detected half-cyc (sat=%2d rcv=%d F=%d LLI=%x->%x)\n", sat, rcv, f + 1, LLI, lli);
            slip |= 1;
        }
        /* save current LLI */
        if (rcv == 1) {
            setbitu(&rtk->ssat[sat - 1].slip[f], 0, 2, lli);
        } else {
            setbitu(&rtk->ssat[sat - 1].slip[f], 2, 2, lli);
        }

        /* save slip and half-cycle valid flag: the bits above them in slip[]
           hold the previous LLI saved above, so LLI_HALFA / LLI_HALFS /
           LLI_BOCTRK of a raw observation must not reach it (#160) */
        rtk->ssat[sat - 1].slip[f] |= (uint8_t)(slip & (LLI_SLIP | LLI_HALFC));
        rtk->ssat[sat - 1].half[f] = (lli & 2) ? 0 : 1;
    }
}
/* detect cycle slip by geometry free phase jump -----------------------------*/
static void detslp_gf(rtk_t* rtk, const obsd_t* obs, int i, int j, const nav_t* nav) {
    int k, sat = obs[i].sat;
    double g0, g1;

    trace(NULL, 3, "detslp_gf: i=%d j=%d\n", i, j);

    /* skip if disabled or slip already detected on any frequency */
    if (rtk->opt.thresslip == 0.0) {
        return;
    }
    for (k = 0; k < rtk->opt.nf; k++) {
        if (rtk->ssat[sat - 1].slip[k] & 1) {
            return;
        }
    }

    for (k = 1; k < rtk->opt.nf; k++) {
        if ((g1 = gfobs(&rtk->opt, obs, i, j, k, nav)) == 0.0) {
            continue; /* try next freq, not abort */
        }

        g0 = rtk->ssat[sat - 1].gf[k - 1];
        rtk->ssat[sat - 1].gf[k - 1] = g1;

        if (g0 != 0.0 && fabs(g1 - g0) > rtk->opt.thresslip) {
            rtk->ssat[sat - 1].slip[0] |= 1;
            rtk->ssat[sat - 1].slip[k] |= 1;
            errmsg(rtk, "slip detected GF jump (sat=%2d L1-L%d GF=%.3f %.3f)\n", sat, k + 1, g0, g1);
        }
    }
}
/* detect cycle slip by doppler and phase difference -------------------------*/
/* detect cycle slip by doppler-phase difference with mean clock-jump removal --
 *  Mean of all-sat doppler differences removes common receiver clock jump,
 *  allowing per-satellite slip detection without false positives.
 *  Controlled by opt.thresdop (cycle/s); set to 0 to disable.          */
static void detslp_dop(rtk_t* rtk, const obsd_t* obs, const int* ix, int ns, int rcv, const nav_t* nav) {
    (void)nav;
    int i, ii, f, ent, sat, ndop = 0, nf = MIN(rtk->opt.nf, NFREQ); /* clamp to array bounds */
    double dph, dpt, mean_dop = 0.0;
    double dopdif[MAXSAT][NFREQ], tt[MAXSAT][NFREQ];

    trace(NULL, 4, "detslp_dop: rcv=%d\n", rcv);

    if (rtk->opt.thresdop <= 0.0) {
        return; /* disabled */
    }

    /* compute per-sat doppler-phase difference rate (cycle/s) */
    for (i = 0; i < ns; i++) {
        ii = ix[i];
        sat = obs[ii].sat;
        for (f = 0; f < nf; f++) {
            dopdif[i][f] = 0.0;
            tt[i][f] = 0.0;
            ent = mrtk_sigplan_resolve(&rtk->opt.sigplan, obs + ii, f);
            if (obsL(obs + ii, ent) == 0.0 || obsD(obs + ii, ent) == 0.0 || rtk->ssat[sat - 1].ph[rcv - 1][f] == 0.0) {
                continue;
            }
            if (fabs(tt[i][f] = timediff(obs[ii].time, rtk->ssat[sat - 1].pt[rcv - 1][f])) < DTTOL) {
                continue;
            }
            dph = (obsL(obs + ii, ent) - rtk->ssat[sat - 1].ph[rcv - 1][f]) / tt[i][f];
            dpt = -obsD(obs + ii, ent);
            dopdif[i][f] = dph - dpt;
            /* include in mean only if not an extreme outlier (3× threshold) */
            if (fabs(dopdif[i][f]) < 3.0 * rtk->opt.thresdop) {
                mean_dop += dopdif[i][f];
                ndop++;
            }
        }
    }
    if (ndop == 0) {
        return; /* no valid obs — likely large clock error */
    }
    mean_dop /= ndop; /* mean ≈ common clock-jump component */

    /* flag slip if mean-removed difference exceeds threshold */
    for (i = 0; i < ns; i++) {
        sat = obs[ix[i]].sat;
        for (f = 0; f < nf; f++) {
            if (dopdif[i][f] == 0.0) {
                continue;
            }
            if (fabs(dopdif[i][f] - mean_dop) > rtk->opt.thresdop) {
                rtk->ssat[sat - 1].slip[f] |= 1;
                errmsg(rtk,
                       "slip detected doppler (sat=%2d rcv=%d dL%d=%.3f "
                       "off=%.3f tt=%.2f)\n",
                       sat, rcv, f + 1, dopdif[i][f] - mean_dop, mean_dop, tt[i][f]);
            }
        }
    }
}
/* temporal update of phase biases -------------------------------------------*/
static void udbias(rtk_t* rtk, double tt, const obsd_t* obs, const int* sat, const int* iu, const int* ir, int ns,
                   const nav_t* nav) {
    double cp, pr, cp1, cp2, pr1, pr2, *bias, offset, freqi, freq1, freq2, C1, C2;
    int i, j, k, e1, e2, slip, rejc, reset, nf = NF(&rtk->opt);

    trace(NULL, 3, "udbias  : tt=%.3f ns=%d\n", tt, ns);

    /* clear cycle-slip flags for all common sats */
    for (i = 0; i < ns; i++) {
        for (k = 0; k < rtk->opt.nf; k++) {
            rtk->ssat[sat[i] - 1].slip[k] &= 0xFC;
        }
    }
    /* detect cycle slip by doppler-phase difference (processes all sats at once
       to remove common clock-jump via mean subtraction) */
    detslp_dop(rtk, obs, iu, ns, 1, nav);
    detslp_dop(rtk, obs, ir, ns, 2, nav);

    for (i = 0; i < ns; i++) {
        /* detect cycle slip by observation code change */
        detslp_code(rtk, obs, iu[i], 1);
        detslp_code(rtk, obs, ir[i], 2);

        /* detect cycle slip by LLI */
        detslp_ll(rtk, obs, iu[i], 1);
        detslp_ll(rtk, obs, ir[i], 2);

        /* detect cycle slip by geometry-free phase jump */
        detslp_gf(rtk, obs, iu[i], ir[i], nav);

        /* update half-cycle valid flag */
        for (k = 0; k < nf; k++) {
            e1 = mrtk_sigplan_resolve(&rtk->opt.sigplan, obs + iu[i], k);
            e2 = mrtk_sigplan_resolve(&rtk->opt.sigplan, obs + ir[i], k);
            rtk->ssat[sat[i] - 1].half[k] = !((obsLLI(obs + iu[i], e1) & 2) || (obsLLI(obs + ir[i], e2) & 2));
        }
    }
    for (k = 0; k < nf; k++) {
        /* reset phase-bias if instantaneous AR or expire obs outage counter */
        for (i = 1; i <= MAXSAT; i++) {
            reset = ++rtk->ssat[i - 1].outc[k] > (uint32_t)rtk->opt.maxout;

            if (rtk->opt.modear == ARMODE_INST && rtk->x[IB(i, k, &rtk->opt)] != 0.0) {
                initx(rtk, 0.0, 0.0, IB(i, k, &rtk->opt));
            } else if (reset && rtk->x[IB(i, k, &rtk->opt)] != 0.0) {
                initx(rtk, 0.0, 0.0, IB(i, k, &rtk->opt));
                trace(NULL, 3, "udbias : obs outage counter overflow (sat=%3d L%d n=%d)\n", i, k + 1,
                      rtk->ssat[i - 1].outc[k]);
                rtk->ssat[i - 1].outc[k] = 0;
            }
            if (rtk->opt.modear != ARMODE_INST && reset) {
                rtk->ssat[i - 1].lock[k] = -rtk->opt.minlock;
            }
        }
        /* reset phase-bias if detecting cycle slip */
        for (i = 0; i < ns; i++) {
            j = IB(sat[i], k, &rtk->opt);
            rtk->P[j + j * rtk->nx] += rtk->opt.prn[0] * rtk->opt.prn[0] * fabs(tt);
            slip = rtk->ssat[sat[i] - 1].slip[k];
            if (rtk->opt.ionoopt == IONOOPT_IFLC) {
                int f2i = seliflc(rtk->opt.nf, rtk->ssat[sat[i] - 1].sys);
                slip |= rtk->ssat[sat[i] - 1].slip[f2i];
            }
            rejc = rtk->ssat[sat[i] - 1].rejc[k];
            if (rtk->opt.modear == ARMODE_INST || (!(slip & 1) && rejc < 2)) {
                continue;
            }
            rtk->x[j] = 0.0;
            rtk->ssat[sat[i] - 1].rejc[k] = 0;
            rtk->ssat[sat[i] - 1].lock[k] = -rtk->opt.minlock;
        }
        bias = zeros(ns, 1);

        /* estimate approximate phase-bias by phase - code */
        for (i = j = 0, offset = 0.0; i < ns; i++) {
            if (rtk->opt.ionoopt != IONOOPT_IFLC) {
                cp = sdobs(&rtk->opt, obs, iu[i], ir[i], k); /* cycle */
                pr = sdobs(&rtk->opt, obs, iu[i], ir[i], k + NFREQ);
                e1 = mrtk_sigplan_resolve(&rtk->opt.sigplan, obs + iu[i], k);
                freqi = sat2freq(sat[i], obscode(obs + iu[i], e1), nav);
                if (cp == 0.0 || pr == 0.0 || freqi == 0.0) {
                    continue;
                }

                bias[i] = cp - pr * freqi / CLIGHT;
            } else {
                int f2b = seliflc(rtk->opt.nf, rtk->ssat[sat[i] - 1].sys);
                cp1 = sdobs(&rtk->opt, obs, iu[i], ir[i], 0);
                cp2 = sdobs(&rtk->opt, obs, iu[i], ir[i], f2b);
                pr1 = sdobs(&rtk->opt, obs, iu[i], ir[i], NFREQ);
                pr2 = sdobs(&rtk->opt, obs, iu[i], ir[i], NFREQ + f2b);
                e1 = mrtk_sigplan_resolve(&rtk->opt.sigplan, obs + iu[i], 0);
                e2 = mrtk_sigplan_resolve(&rtk->opt.sigplan, obs + iu[i], f2b);
                freq1 = sat2freq(sat[i], obscode(obs + iu[i], e1), nav);
                freq2 = sat2freq(sat[i], obscode(obs + iu[i], e2), nav);
                if (cp1 == 0.0 || cp2 == 0.0 || pr1 == 0.0 || pr2 == 0.0 || freq1 == 0.0 || freq2 <= 0.0) {
                    continue;
                }

                C1 = SQR(freq1) / (SQR(freq1) - SQR(freq2));
                C2 = -SQR(freq2) / (SQR(freq1) - SQR(freq2));
                bias[i] = (C1 * cp1 * CLIGHT / freq1 + C2 * cp2 * CLIGHT / freq2) - (C1 * pr1 + C2 * pr2);
            }
            if (rtk->x[IB(sat[i], k, &rtk->opt)] != 0.0) {
                offset += bias[i] - rtk->x[IB(sat[i], k, &rtk->opt)];
                j++;
            }
        }
        /* correct phase-bias offset to ensure phase-code coherency */
        if (j > 0) {
            for (i = 1; i <= MAXSAT; i++) {
                if (rtk->x[IB(i, k, &rtk->opt)] != 0.0) {
                    rtk->x[IB(i, k, &rtk->opt)] += offset / j;
                }
            }
        }
        /* set initial states of phase-bias */
        for (i = 0; i < ns; i++) {
            if (bias[i] == 0.0 || rtk->x[IB(sat[i], k, &rtk->opt)] != 0.0) {
                continue;
            }
            initx(rtk, bias[i], SQR(rtk->opt.std[0]), IB(sat[i], k, &rtk->opt));
        }
        free(bias);
    }
}
/* temporal update of states --------------------------------------------------*/
static void udstate(rtk_t* rtk, const obsd_t* obs, const int* sat, const int* iu, const int* ir, int ns,
                    const nav_t* nav) {
    double tt = rtk->tt, bl = 0.0, dr[3];

    trace(NULL, 3, "udstate : ns=%d\n", ns);

    /* temporal update of position/velocity/acceleration */
    udpos(rtk, tt);

    /* temporal update of ionospheric parameters */
    if (rtk->opt.ionoopt >= IONOOPT_EST) {
        bl = baseline(rtk->x, rtk->rb, dr);
        udion(rtk, tt, bl, sat, ns);
    }
    /* temporal update of tropospheric parameters */
    if (rtk->opt.tropopt >= TROPOPT_EST) {
        udtrop(rtk, tt, bl);
    }
    /* temporal update of eceiver h/w bias */
    if (rtk->opt.glomodear == 2 && (rtk->opt.navsys & SYS_GLO)) {
        udrcvbias(rtk, tt);
    }
    /* temporal update of phase-bias */
    if (rtk->opt.mode > PMODE_DGPS) {
        udbias(rtk, tt, obs, sat, iu, ir, ns, nav);
    }
}
/* UD (undifferenced) phase/code residual for satellite ----------------------*/
static void zdres_sat(int base, double r, const obsd_t* obs, const nav_t* nav, const double* azel, const double* dant,
                      const prcopt_t* opt, double* y, double* freq) {
    double freq1, freq2, C1, C2, dant_if;
    int i, nf = NF(opt), f2, e1, e2;

    if (opt->ionoopt == IONOOPT_IFLC) { /* iono-free linear combination */
        /* opt->nf, not nf: NF(opt) is 1 here (#676) */
        f2 = seliflc(opt->nf, satsys(obs->sat, NULL));
        e1 = mrtk_sigplan_resolve(&opt->sigplan, obs, 0);
        e2 = mrtk_sigplan_resolve(&opt->sigplan, obs, f2);
        freq1 = sat2freq(obs->sat, obscode(obs, e1), nav);
        freq2 = sat2freq(obs->sat, obscode(obs, e2), nav);
        if (freq1 == 0.0 || freq2 == 0.0) {
            return;
        }

        if (testsnr(base, 0, azel[1], obsSNR(obs, e1) * SNR_UNIT, &opt->snrmask) ||
            testsnr(base, f2, azel[1], obsSNR(obs, e2) * SNR_UNIT, &opt->snrmask)) {
            return;
        }

        C1 = SQR(freq1) / (SQR(freq1) - SQR(freq2));
        C2 = -SQR(freq2) / (SQR(freq1) - SQR(freq2));
        dant_if = C1 * dant[0] + C2 * dant[f2];

        if (obsL(obs, e1) != 0.0 && obsL(obs, e2) != 0.0) {
            y[0] = C1 * obsL(obs, e1) * CLIGHT / freq1 + C2 * obsL(obs, e2) * CLIGHT / freq2 - r - dant_if;
        }
        if (obsP(obs, e1) != 0.0 && obsP(obs, e2) != 0.0) {
            y[1] = C1 * obsP(obs, e1) + C2 * obsP(obs, e2) - r - dant_if;
        }
        freq[0] = 1.0;
    } else {
        for (i = 0; i < nf; i++) {
            e1 = mrtk_sigplan_resolve(&opt->sigplan, obs, i);
            if ((freq[i] = sat2freq(obs->sat, obscode(obs, e1), nav)) == 0.0) {
                continue;
            }

            /* check SNR mask */
            if (testsnr(base, i, azel[1], obsSNR(obs, e1) * SNR_UNIT, &opt->snrmask)) {
                continue;
            }
            /* residuals = observable - pseudorange */
            if (obsL(obs, e1) != 0.0) {
                y[i] = obsL(obs, e1) * CLIGHT / freq[i] - r - dant[i];
            }
            if (obsP(obs, e1) != 0.0) {
                y[i + nf] = obsP(obs, e1) - r - dant[i];
            }
        }
    }
}
/* UD (undifferenced) phase/code residuals -----------------------------------*/
static int zdres(int base, const obsd_t* obs, int n, const double* rs, const double* dts, const double* var,
                 const int* svh, const nav_t* nav, const double* rr, const prcopt_t* opt, int index, double* y,
                 double* e, double* azel, double* freq) {
    double r, rr_[3], pos[3], dant[NFREQPCV] = {0}, disp[3];
    double zhd, zazel[] = {0.0, 90.0 * D2R};
    int i, nf = NF(opt);

    trace(NULL, 3, "zdres   : n=%d\n", n);

    for (i = 0; i < n * nf * 2; i++) {
        y[i] = 0.0;
    }

    if (norm(rr, 3) <= 0.0) {
        return 0; /* no receiver position */
    }

    for (i = 0; i < 3; i++) {
        rr_[i] = rr[i];
    }

    /* earth tide correction */
    if (opt->tidecorr) {
        tidedisp(gpst2utc(obs[0].time), rr_, opt->tidecorr, &nav->erp, opt->odisp[base], disp);
        for (i = 0; i < 3; i++) {
            rr_[i] += disp[i];
        }
    }
    ecef2pos(rr_, pos);

    for (i = 0; i < n; i++) {
        /* compute geometric-range and azimuth/elevation angle */
        if ((r = geodist(rs + i * 6, rr_, e + i * 3)) <= 0.0) {
            continue;
        }
        if (satazel(pos, e + i * 3, azel + i * 2) < opt->elmin) {
            continue;
        }

        /* test elevation mask for rover */
        if (!base && testelmask(azel + i * 2, opt->elmaskopt)) {
            continue;
        }

        /* excluded satellite? */
        if (satexclude(obs[i].sat, var[i], svh[i], opt)) {
            continue;
        }

        /* satellite clock-bias */
        r += -CLIGHT * dts[i * 2];

        /* troposphere delay model (hydrostatic) */
        zhd = tropmodel(obs[0].time, pos, zazel, 0.0);
        r += tropmapf(obs[i].time, pos, azel + i * 2, NULL) * zhd;

        /* receiver antenna phase center correction */
        antmodel(opt->pcvr + index, opt->antdel[index], azel + i * 2, opt->posopt[1], dant);

        /* UD phase/code residual for satellite */
        zdres_sat(base, r, obs + i, nav, azel + i * 2, dant, opt, y + i * nf * 2, freq + i * nf);
    }
    trace(NULL, 4, "rr_=%.3f %.3f %.3f\n", rr_[0], rr_[1], rr_[2]);
    trace(NULL, 4, "pos=%.9f %.9f %.3f\n", pos[0] * R2D, pos[1] * R2D, pos[2]);
    for (i = 0; i < n; i++) {
        trace(NULL, 4, "sat=%2d %13.3f %13.3f %13.3f %13.10f %6.1f %5.1f\n", obs[i].sat, rs[i * 6], rs[1 + i * 6],
              rs[2 + i * 6], dts[i * 2], azel[i * 2] * R2D, azel[1 + i * 2] * R2D);
    }
    trace(NULL, 4, "y=\n");
    tracemat(NULL, 4, y, nf * 2, n, 13, 3);

    return 1;
}
/* test valid observation data -----------------------------------------------*/
static int validobs(int i, int j, int f, int nf, double* y) {
    /* if no phase observable, psudorange is also unusable */
    return y[f + i * nf * 2] != 0.0 && y[f + j * nf * 2] != 0.0 &&
           (f < nf || (y[f - nf + i * nf * 2] != 0.0 && y[f - nf + j * nf * 2] != 0.0));
}
/* DD (double-differenced) measurement error covariance ----------------------*/
static void ddcov(const int* nb, int n, const double* Ri, const double* Rj, int nv, double* R) {
    int i, j, k = 0, b;

    trace(NULL, 3, "ddcov   : n=%d\n", n);

    for (i = 0; i < nv * nv; i++) {
        R[i] = 0.0;
    }
    for (b = 0; b < n; k += nb[b++]) {
        for (i = 0; i < nb[b]; i++) {
            for (j = 0; j < nb[b]; j++) {
                R[k + i + (k + j) * nv] = Ri[k + i] + (i == j ? Rj[k + i] : 0.0);
            }
        }
    }
    trace(NULL, 5, "R=\n");
    tracemat(NULL, 5, R, nv, nv, 8, 6);
}
/* baseline length constraint ------------------------------------------------*/
static int constbl(rtk_t* rtk, const double* x, const double* P, double* v, double* H, double* Ri, double* Rj,
                   int index) {
    const double thres = 0.1; /* threshold for nonliearity (v.2.3.0) */
    double xb[3], b[3], bb, var = 0.0;
    int i;

    trace(NULL, 3, "constbl : \n");

    /* no constraint */
    if (rtk->opt.baseline[0] <= 0.0) {
        return 0;
    }

    /* time-adjusted baseline vector and length */
    for (i = 0; i < 3; i++) {
        xb[i] = rtk->rb[i];
        b[i] = x[i] - xb[i];
    }
    bb = norm(b, 3);

    /* approximate variance of solution */
    if (P) {
        for (i = 0; i < 3; i++) {
            var += P[i + i * rtk->nx];
        }
        var /= 3.0;
    }
    /* check nonlinearity */
    if (var > SQR(thres * bb)) {
        trace(NULL, 3, "constbl : equation nonlinear (bb=%.3f var=%.3f)\n", bb, var);
        return 0;
    }
    /* constraint to baseline length */
    v[index] = rtk->opt.baseline[0] - bb;
    if (H) {
        for (i = 0; i < 3; i++) {
            H[i + index * rtk->nx] = b[i] / bb;
        }
    }
    Ri[index] = 0.0;
    Rj[index] = SQR(rtk->opt.baseline[1]);

    trace(NULL, 4, "baseline len   v=%13.3f R=%8.6f %8.6f\n", v[index], Ri[index], Rj[index]);

    return 1;
}
/* precise tropspheric model -------------------------------------------------*/
static double prectrop(gtime_t time, const double* pos, int r, const double* azel, const prcopt_t* opt, const double* x,
                       double* dtdx) {
    double m_w = 0.0, cotz, grad_n, grad_e;
    int i = IT(r, opt);

    /* wet mapping function */
    tropmapf(time, pos, azel, &m_w);

    if (opt->tropopt >= TROPOPT_ESTG && azel[1] > 0.0) {
        /* m_w=m_0+m_0*cot(el)*(Gn*cos(az)+Ge*sin(az)): ref [6] */
        cotz = 1.0 / tan(azel[1]);
        grad_n = m_w * cotz * cos(azel[0]);
        grad_e = m_w * cotz * sin(azel[0]);
        m_w += grad_n * x[i + 1] + grad_e * x[i + 2];
        dtdx[1] = grad_n * x[i];
        dtdx[2] = grad_e * x[i];
    } else {
        dtdx[1] = dtdx[2] = 0.0;
    }
    dtdx[0] = m_w;
    return m_w * x[i];
}
/* test satellite system (m=0:GPS/SBS,1:GLO,2:GAL,3:BDS,4:QZS,5:IRN) ---------*/
static int test_sys(int sys, int m) {
    switch (sys) {
        case SYS_GPS:
            return m == 0;
        case SYS_SBS:
            return m == 0;
        case SYS_GLO:
            return m == 1;
        case SYS_GAL:
            return m == 2;
        case SYS_CMP:
            return m == 3;
        case SYS_QZS:
            return m == 4;
        case SYS_IRN:
            return m == 5;
    }
    return 0;
}
/* DD (double-differenced) phase/code residuals ------------------------------*/
static int ddres(rtk_t* rtk, const nav_t* nav, const obsd_t* obs, double dt, const double* x, const double* P,
                 const double* Pbl, const int* sat, double* y, double* e, double* azel, double* freq, const int* iu,
                 const int* ir, int ns, double* v, double* H, double* R, int* vflg) {
    prcopt_t* opt = &rtk->opt;
    double bl, dr[3], posu[3], posr[3], didxi = 0.0, didxj = 0.0, *im;
    double *tropr, *tropu, *dtdxr, *dtdxu, *Ri, *Rj, freqi, freqj, *Hi = NULL;
    int i, j, k, m, f, nv = 0, nb[NFREQ * 6 * 2 + 2] = {0}, b = 0, sysi, sysj, nf = NF(opt);

    trace(NULL, 3, "ddres   : dt=%.1f nx=%d ns=%d\n", dt, rtk->nx, ns);

    bl = baseline(x, rtk->rb, dr);
    ecef2pos(x, posu);
    ecef2pos(rtk->rb, posr);

    Ri = mat(ns * nf * 2 + 2, 1);
    Rj = mat(ns * nf * 2 + 2, 1);
    im = mat(ns, 1);
    tropu = mat(ns, 1);
    tropr = mat(ns, 1);
    dtdxu = mat(ns, 3);
    dtdxr = mat(ns, 3);

    for (i = 0; i < MAXSAT; i++) {
        for (j = 0; j < NFREQ; j++) {
            rtk->ssat[i].resp[j] = rtk->ssat[i].resc[j] = 0.0;
        }
    }
    /* compute factors of ionospheric and tropospheric delay */
    for (i = 0; i < ns; i++) {
        if (opt->ionoopt >= IONOOPT_EST) {
            im[i] = (ionmapf(posu, azel + iu[i] * 2) + ionmapf(posr, azel + ir[i] * 2)) / 2.0;
        }
        if (opt->tropopt >= TROPOPT_EST) {
            tropu[i] = prectrop(rtk->sol.time, posu, 0, azel + iu[i] * 2, opt, x, dtdxu + i * 3);
            tropr[i] = prectrop(rtk->sol.time, posr, 1, azel + ir[i] * 2, opt, x, dtdxr + i * 3);
        }
    }
    for (m = 0; m < 6; m++) { /* m=0:GPS/SBS,1:GLO,2:GAL,3:BDS,4:QZS,5:IRN */

        for (f = opt->mode > PMODE_DGPS ? 0 : nf; f < nf * 2; f++) {
            /* search reference satellite with highest elevation */
            for (i = -1, j = 0; j < ns; j++) {
                sysi = rtk->ssat[sat[j] - 1].sys;
                if (!test_sys(sysi, m)) {
                    continue;
                }
                if (!validobs(iu[j], ir[j], f, nf, y)) {
                    continue;
                }
                if (i < 0 || azel[1 + iu[j] * 2] >= azel[1 + iu[i] * 2]) {
                    i = j;
                }
            }
            if (i < 0) {
                continue;
            }

            /* make DD (double difference) */
            for (j = 0; j < ns; j++) {
                if (i == j) {
                    continue;
                }
                sysi = rtk->ssat[sat[i] - 1].sys;
                sysj = rtk->ssat[sat[j] - 1].sys;
                freqi = freq[f % nf + iu[i] * nf];
                freqj = freq[f % nf + iu[j] * nf];
                if (!test_sys(sysj, m)) {
                    continue;
                }
                if (!validobs(iu[j], ir[j], f, nf, y)) {
                    continue;
                }

                if (H) {
                    Hi = H + nv * rtk->nx;
                    for (k = 0; k < rtk->nx; k++) {
                        Hi[k] = 0.0;
                    }
                }
                /* DD residual */
                v[nv] =
                    (y[f + iu[i] * nf * 2] - y[f + ir[i] * nf * 2]) - (y[f + iu[j] * nf * 2] - y[f + ir[j] * nf * 2]);

                /* partial derivatives by rover position */
                if (H) {
                    for (k = 0; k < 3; k++) {
                        Hi[k] = -e[k + iu[i] * 3] + e[k + iu[j] * 3];
                    }
                }
                /* DD ionospheric delay term */
                if (opt->ionoopt == IONOOPT_EST) {
                    didxi = (f < nf ? -1.0 : 1.0) * im[i] * SQR(FREQ1 / freqi);
                    didxj = (f < nf ? -1.0 : 1.0) * im[j] * SQR(FREQ1 / freqj);
                    v[nv] -= didxi * x[II(sat[i], opt)] - didxj * x[II(sat[j], opt)];
                    if (H) {
                        Hi[II(sat[i], opt)] = didxi;
                        Hi[II(sat[j], opt)] = -didxj;
                    }
                }
                /* DD tropospheric delay term */
                if (opt->tropopt == TROPOPT_EST || opt->tropopt == TROPOPT_ESTG) {
                    v[nv] -= (tropu[i] - tropu[j]) - (tropr[i] - tropr[j]);
                    for (k = 0; k < (opt->tropopt < TROPOPT_ESTG ? 1 : 3); k++) {
                        if (!H) {
                            continue;
                        }
                        Hi[IT(0, opt) + k] = (dtdxu[k + i * 3] - dtdxu[k + j * 3]);
                        Hi[IT(1, opt) + k] = -(dtdxr[k + i * 3] - dtdxr[k + j * 3]);
                    }
                }
                /* DD phase-bias term */
                if (f < nf) {
                    if (opt->ionoopt != IONOOPT_IFLC) {
                        v[nv] -= CLIGHT / freqi * x[IB(sat[i], f, opt)] - CLIGHT / freqj * x[IB(sat[j], f, opt)];
                        if (H) {
                            Hi[IB(sat[i], f, opt)] = CLIGHT / freqi;
                            Hi[IB(sat[j], f, opt)] = -CLIGHT / freqj;
                        }
                    } else {
                        v[nv] -= x[IB(sat[i], f, opt)] - x[IB(sat[j], f, opt)];
                        if (H) {
                            Hi[IB(sat[i], f, opt)] = 1.0;
                            Hi[IB(sat[j], f, opt)] = -1.0;
                        }
                    }
                }
                if (f < nf) {
                    rtk->ssat[sat[j] - 1].resc[f] = v[nv];
                } else {
                    rtk->ssat[sat[j] - 1].resp[f - nf] = v[nv];
                }

                /* choose the threshold before testing it against 0: disabling phase rejection
                   must not bypass an explicit code threshold (#563) */
                double maxinno = f < nf ? opt->maxinno : (opt->maxinno_code < 0.0 ? opt->maxinno : opt->maxinno_code);
                if (maxinno > 0.0) {
                    /* open threshold 10x if either phase-bias just initialized */
                    double threshadj = 1.0;
                    if (f < nf && opt->mode > PMODE_DGPS && P) {
                        int ii = IB(sat[i], f, opt), jj = IB(sat[j], f, opt);
                        if (P[ii + rtk->nx * ii] == SQR(opt->std[0]) || P[jj + rtk->nx * jj] == SQR(opt->std[0])) {
                            threshadj = 10.0;
                        }
                    }
                    if (fabs(v[nv]) > maxinno * threshadj) {
                        /* only count phase outliers: rejc[] drives phase-bias resets
                           in udbias(); code outliers must not trigger phase resets */
                        if (f < nf) {
                            rtk->ssat[sat[j] - 1].rejc[f]++;
                        }
                        errmsg(rtk, "outlier rejected (sat=%3d-%3d %s%d v=%.3f)\n", sat[i], sat[j], f < nf ? "L" : "P",
                               f % nf + 1, v[nv]);
                        continue;
                    }
                }
                /* SD (single-differenced) measurement error variances */
                {
                    int frq = f % nf, code = (f < nf) ? 0 : 1;
                    int eui = mrtk_sigplan_resolve(&opt->sigplan, obs + iu[i], frq);
                    int eri = mrtk_sigplan_resolve(&opt->sigplan, obs + ir[i], frq);
                    int euj = mrtk_sigplan_resolve(&opt->sigplan, obs + iu[j], frq);
                    int erj = mrtk_sigplan_resolve(&opt->sigplan, obs + ir[j], frq);
                    Ri[nv] = varerr(sat[i], sysi, azel[1 + iu[i] * 2], obsSNR(obs + iu[i], eui) * SNR_UNIT,
                                    obsSNR(obs + ir[i], eri) * SNR_UNIT, bl, dt, f, opt);
                    Rj[nv] = varerr(sat[j], sysj, azel[1 + iu[j] * 2], obsSNR(obs + iu[j], euj) * SNR_UNIT,
                                    obsSNR(obs + ir[j], erj) * SNR_UNIT, bl, dt, f, opt);
                    /* inflate variance for half-cycle uncertain phase observations */
                    if (!code && (obsLLI(obs + iu[i], eui) & LLI_HALFC)) {
                        Ri[nv] += 0.01;
                    }
                    if (!code && (obsLLI(obs + iu[j], euj) & LLI_HALFC)) {
                        Rj[nv] += 0.01;
                    }

                    /* set valid data flags: use code DD to flag valid (E5 reverted:
                       demo5 phase-only vsat caused nfix=0 deadlock in urban canyons) */
                    if (code) {
                        rtk->ssat[sat[i] - 1].vsat[frq] = rtk->ssat[sat[j] - 1].vsat[frq] = 1;
                    }
                }
                trace(NULL, 4, "sat=%3d-%3d %s%d v=%13.3f R=%8.6f %8.6f\n", sat[i], sat[j], f < nf ? "L" : "P",
                      f % nf + 1, v[nv], Ri[nv], Rj[nv]);

                vflg[nv++] = (sat[i] << 16) | (sat[j] << 8) | ((f < nf ? 0 : 1) << 4) | (f % nf);
                nb[b]++;
            }
            b++;
        }
    }
    /* end of system loop */

    /* baseline length constraint for moving baseline */
    if (opt->mode == PMODE_MOVEB && constbl(rtk, x, Pbl, v, H, Ri, Rj, nv)) {
        vflg[nv++] = 3 << 4;
        nb[b++]++;
    }
    if (H) {
        trace(NULL, 5, "H=\n");
        tracemat(NULL, 5, H, rtk->nx, nv, 7, 4);
    }

    /* DD measurement error covariance */
    ddcov(nb, b, Ri, Rj, nv, R);

    free(Ri);
    free(Rj);
    free(im);
    free(tropu);
    free(tropr);
    free(dtdxu);
    free(dtdxr);

    return nv;
}
/* time-interpolation of residuals (for post-processing) ---------------------*/
static double intpres(gtime_t time, const obsd_t* obs, int n, const nav_t* nav, rtk_t* rtk, double* y) {
    static obsd_t obsb[MAXOBS];
    static double yb[MAXOBS * NFREQ * 2], rs[MAXOBS * 6], dts[MAXOBS * 2], var[MAXOBS];
    static double e[MAXOBS * 3], azel[MAXOBS * 2], freq[MAXOBS * NFREQ];
    static int nb = 0, svh[MAXOBS * 2];
    prcopt_t* opt = &rtk->opt;
    double tt = timediff(time, obs[0].time), ttb, *p, *q;
    int i, j, k, nf = NF(opt);

    trace(NULL, 3, "intpres : n=%d tt=%.1f\n", n, tt);

    if (nb == 0 || fabs(tt) < DTTOL) {
        nb = n;
        for (i = 0; i < n; i++) {
            obsb[i] = obs[i];
        }
        return tt;
    }
    ttb = timediff(time, obsb[0].time);
    if (fabs(ttb) > opt->maxtdiff * 2.0 || ttb == tt) {
        return tt;
    }

    satposs(time, obsb, nb, nav, opt->sateph, rs, dts, var, svh);

    if (!zdres(1, obsb, nb, rs, dts, var, svh, nav, rtk->rb, opt, 1, yb, e, azel, freq)) {
        return tt;
    }
    for (i = 0; i < n; i++) {
        for (j = 0; j < nb; j++) {
            if (obsb[j].sat == obs[i].sat) {
                break;
            }
        }
        if (j >= nb) {
            continue;
        }
        for (k = 0, p = y + i * nf * 2, q = yb + j * nf * 2; k < nf * 2; k++, p++, q++) {
            if (*p == 0.0 || *q == 0.0) {
                *p = 0.0;
            } else {
                *p = (ttb * (*p) - tt * (*q)) / (ttb - tt);
            }
        }
    }
    return fabs(ttb) > fabs(tt) ? ttb : tt;
}
/* index for SD to DD transformation matrix D --------------------------------*/
static int ddidx(rtk_t* rtk, int* ix, int gps, int glo, int sbs) {
    int i, j, k, m, f, n, nb = 0, na = rtk->na, nf = NF(&rtk->opt), nofix;

    trace(NULL, 3, "ddidx   : gps=%d glo=%d sbs=%d\n", gps, glo, sbs);

    /* clear fix flag for all sats (1=float, 2=fix) */
    for (i = 0; i < MAXSAT; i++) {
        for (j = 0; j < NFREQ; j++) {
            rtk->ssat[i].fix[j] = 0;
        }
    }
    for (m = 0; m < 6; m++) { /* m=0:GPS/SBS,1:GLO,2:GAL,3:BDS,4:QZS,5:IRN */

        /* skip if ambiguity resolution turned off for this constellation; glomodear == off is
           checked here as in RTKLIB / MALIB (the demo5 glo argument alone is 1 for off) */
        nofix = (m == 0 && gps == 0) || (m == 1 && (glo == 0 || rtk->opt.glomodear == GLO_ARMODE_OFF)) ||
                (m == 3 && rtk->opt.bdsmodear == 0);

        for (f = 0, k = na; f < nf; f++, k += MAXSAT) {
            /* find reference satellite: must be valid, locked, no half-cycle,
               above elevation mask, and not in a no-fix constellation */
            for (i = k; i < k + MAXSAT; i++) {
                if (rtk->x[i] == 0.0 || !test_sys(rtk->ssat[i - k].sys, m) || !rtk->ssat[i - k].vsat[f]) {
                    continue;
                }
                if (rtk->ssat[i - k].lock[f] >= 0 && !(rtk->ssat[i - k].slip[f] & 2) &&
                    rtk->ssat[i - k].azel[1] >= rtk->opt.elmaskar && !nofix) {
                    rtk->ssat[i - k].fix[f] = 2; /* fix */
                    break;
                } else {
                    rtk->ssat[i - k].fix[f] = 1;
                }
            }
            /* no valid reference satellite found for this freq/constellation */
            if (i >= k + MAXSAT || rtk->ssat[i - k].fix[f] != 2) {
                continue;
            }

            /* build DD pairs using found reference satellite */
            for (n = 0, j = k; j < k + MAXSAT; j++) {
                if (i == j || rtk->x[j] == 0.0 || !test_sys(rtk->ssat[j - k].sys, m) || !rtk->ssat[j - k].vsat[f]) {
                    continue;
                }
                /* skip SBAS sats if sbs flag not set */
                if (sbs == 0 && satsys(j - k + 1, NULL) == SYS_SBS) {
                    continue;
                }
                if (rtk->ssat[j - k].lock[f] >= 0 && !(rtk->ssat[j - k].slip[f] & 2) && rtk->ssat[j - k].vsat[f] &&
                    rtk->ssat[j - k].azel[1] >= rtk->opt.elmaskar && !nofix) {
                    ix[nb * 2] = i;     /* state index of ref bias */
                    ix[nb * 2 + 1] = j; /* state index of target bias */
                    nb++;
                    rtk->ssat[j - k].fix[f] = 2; /* fix */
                    n++;
                } else {
                    rtk->ssat[j - k].fix[f] = 1;
                }
            }
            /* don't use ref sat if no valid pairs found */
            if (n == 0) {
                rtk->ssat[i - k].fix[f] = 1;
            }
        }
    }
    return nb;
}
/* restore SD (single-differenced) ambiguity ---------------------------------*/
static void restamb(rtk_t* rtk, const double* bias, double* xa) {
    int i, n, m, f, index[MAXSAT], nv = 0, nf = NF(&rtk->opt);

    trace(NULL, 3, "restamb :\n");

    for (i = 0; i < rtk->nx; i++) {
        xa[i] = rtk->x[i];
    }
    for (i = 0; i < rtk->na; i++) {
        xa[i] = rtk->xa[i];
    }

    for (m = 0; m < 5; m++) {
        for (f = 0; f < nf; f++) {
            for (n = i = 0; i < MAXSAT; i++) {
                if (!test_sys(rtk->ssat[i].sys, m) || rtk->ssat[i].fix[f] != 2) {
                    continue;
                }
                index[n++] = IB(i + 1, f, &rtk->opt);
            }
            if (n < 2) {
                continue;
            }

            xa[index[0]] = rtk->x[index[0]];

            for (i = 1; i < n; i++) {
                xa[index[i]] = xa[index[0]] - bias[nv++];
            }
        }
    }
}
/* hold integer ambiguity ----------------------------------------------------*/
static void holdamb(rtk_t* rtk, const double* xa) {
    double *v, *H, *R;
    int i, n, m, f, info, index[MAXSAT], nb = rtk->nx - rtk->na, nv = 0, nf = NF(&rtk->opt);

    trace(NULL, 3, "holdamb :\n");

    v = mat(nb, 1);
    H = zeros(rtk->nx, nb);

    for (m = 0; m < 6; m++) {
        for (f = 0; f < nf; f++) {
            for (n = i = 0; i < MAXSAT; i++) {
                if (!test_sys(rtk->ssat[i].sys, m) || rtk->ssat[i].fix[f] != 2 ||
                    rtk->ssat[i].azel[1] < rtk->opt.elmaskhold) {
                    continue;
                }
                index[n++] = IB(i + 1, f, &rtk->opt);
                rtk->ssat[i].fix[f] = 3; /* hold */
            }
            /* constraint to fixed ambiguity */
            for (i = 1; i < n; i++) {
                v[nv] = (xa[index[0]] - xa[index[i]]) - (rtk->x[index[0]] - rtk->x[index[i]]);

                H[index[0] + nv * rtk->nx] = 1.0;
                H[index[i] + nv * rtk->nx] = -1.0;
                nv++;
            }
        }
    }
    /* skip hold if not enough sats (only enforced in fix-and-hold mode) */
    if (rtk->opt.modear == ARMODE_FIXHOLD && rtk->opt.minholdsats > 0 && nv < rtk->opt.minholdsats) {
        trace(NULL, 3, "holdamb: not enough sats to hold ambiguity (nv=%d)\n", nv);
        free(v);
        free(H);
        return;
    }
    rtk->holdamb = 1; /* record that hold has occurred at least once */

    if (nv > 0) {
        /* values <= 0 or not finite fall back to 0.001 as in PPP-RTK: older mrtk run saved
           pos2-varholdamb = 0 (the uninitialized default) into .conf files, and RTK ignored the
           option before #564, so such files must not turn into a zero-variance hold */
        double var = rtk->opt.varholdamb > 0.0 && isfinite(rtk->opt.varholdamb) ? rtk->opt.varholdamb : 0.001;
        R = zeros(nv, nv);
        for (i = 0; i < nv; i++) {
            R[i + i * nv] = var;
        }

        /* update states with constraints */
        if ((info = filter(rtk->x, rtk->P, H, v, R, rtk->nx, nv))) {
            errmsg(rtk, "filter error (info=%d)\n", info);
        }
        free(R);
    }
    free(v);
    free(H);
}
/* resolve integer ambiguity by LAMBDA for one constellation set --------------*/
static int resamb_LAMBDA(rtk_t* rtk, double* bias, double* xa, int gps, int glo, int sbs) {
    prcopt_t* opt = &rtk->opt;
    int i, j, nb, info, nx = rtk->nx, na = rtk->na;
    double *DP, *y, *b, *db, *Qb, *Qab, *QQ, s[2];
    int* ix;

    trace(NULL, 3, "resamb_LAMBDA : nx=%d\n", nx);

    rtk->sol.ratio = 0.0;
    rtk->nb_ar = 0;

    /* create index of SD→DD transformation matrix */
    ix = imat(nx, 2);
    /* nb == 0 also aborts: with min_fix_sats = 0 an empty search would reach lambda() */
    if ((nb = ddidx(rtk, ix, gps, glo, sbs)) <= 0 || nb < opt->minfixsats - 1) {
        errmsg(rtk, "not enough valid double-differences\n");
        free(ix);
        return -1; /* flag abort — insufficient pairs */
    }
    rtk->nb_ar = nb;

    y = mat(nb, 1);
    DP = mat(nb, nx - na);
    b = mat(nb, 2);
    db = mat(nb, 1);
    Qb = mat(nb, nb);
    Qab = mat(na, nb);
    QQ = mat(na, nb);

    /* y=D*xc, Qb=D*Qc*D', Qab=Qac*D' */
    for (i = 0; i < nb; i++) {
        y[i] = rtk->x[ix[i * 2]] - rtk->x[ix[i * 2 + 1]];
    }
    for (j = 0; j < nx - na; j++) {
        for (i = 0; i < nb; i++) {
            DP[i + j * nb] = rtk->P[ix[i * 2] + (na + j) * nx] - rtk->P[ix[i * 2 + 1] + (na + j) * nx];
        }
    }
    for (j = 0; j < nb; j++) {
        for (i = 0; i < nb; i++) {
            Qb[i + j * nb] = DP[i + (ix[j * 2] - na) * nb] - DP[i + (ix[j * 2 + 1] - na) * nb];
        }
    }
    for (j = 0; j < nb; j++) {
        for (i = 0; i < na; i++) {
            Qab[i + j * na] = rtk->P[i + ix[j * 2] * nx] - rtk->P[i + ix[j * 2 + 1] * nx];
        }
    }
    /* LAMBDA/MLAMBDA ILS (integer least-square) estimation */
    if (!(info = lambda(nb, 2, y, Qb, b, s))) {
        trace(NULL, 4, "N(1)=");
        tracemat(NULL, 4, b, 1, nb, 10, 3);
        trace(NULL, 4, "N(2)=");
        tracemat(NULL, 4, b + nb, 1, nb, 10, 3);

        rtk->sol.ratio = s[0] > 0 ? (float)(s[1] / s[0]) : 0.0f;
        if (rtk->sol.ratio > 999.9) {
            rtk->sol.ratio = 999.9f;
        }

        /* adaptive AR ratio threshold: polynomial in 1/(nb+1) if min≠max */
        if (opt->thresar[5] != opt->thresar[6]) {
            int nb1 = nb < 50 ? nb : 50; /* poly fitted for up to 50 sat pairs */
            double coeff[3];
            /* evaluate each polynomial coefficient at thresar[0] */
            for (int ki = 0; ki < 3; ki++) {
                coeff[ki] = ar_poly_coeffs[ki][0];
                for (int kj = 1; kj < 5; kj++) {
                    coeff[ki] = coeff[ki] * opt->thresar[0] + ar_poly_coeffs[ki][kj];
                }
            }
            /* evaluate threshold polynomial in 1/(nb1+1) */
            rtk->sol.thres = (float)coeff[0];
            for (int ki = 1; ki < 3; ki++) {
                rtk->sol.thres = rtk->sol.thres * 1.0f / (float)(nb1 + 1) + (float)coeff[ki];
            }
            /* clamp to [thresar[5], thresar[6]] */
            if (rtk->sol.thres < (float)opt->thresar[5]) {
                rtk->sol.thres = (float)opt->thresar[5];
            }
            if (rtk->sol.thres > (float)opt->thresar[6]) {
                rtk->sol.thres = (float)opt->thresar[6];
            }
        } else {
            rtk->sol.thres = (float)opt->thresar[0];
        }

        /* validation by popular ratio-test */
        if (s[0] <= 0.0 || s[1] / s[0] >= rtk->sol.thres) {
            /* transform float to fixed solution (xa=x-Qab*Qb\(b0-b)) */
            for (i = 0; i < na; i++) {
                rtk->xa[i] = rtk->x[i];
                for (j = 0; j < na; j++) {
                    rtk->Pa[i + j * na] = rtk->P[i + j * nx];
                }
            }
            for (i = 0; i < nb; i++) {
                bias[i] = b[i];
                y[i] -= b[i];
            }
            if (!matinv(Qb, nb)) {
                matmul("NN", nb, 1, nb, 1.0, Qb, y, 0.0, db);
                matmul("NN", na, 1, nb, -1.0, Qab, db, 1.0, rtk->xa);

                /* covariance of fixed solution (Qa=Qa-Qab*Qb^-1*Qab') */
                matmul("NN", na, nb, nb, 1.0, Qab, Qb, 0.0, QQ);
                matmul("NT", na, na, nb, -1.0, QQ, Qab, 1.0, rtk->Pa);

                trace(NULL, 3, "resamb : validation ok (nb=%d ratio=%.2f thresh=%.2f s=%.2f/%.2f)\n", nb,
                      s[0] == 0.0 ? 0.0 : s[1] / s[0], rtk->sol.thres, s[0], s[1]);

                /* restore SD ambiguity */
                restamb(rtk, bias, xa);
            } else {
                nb = 0;
            }
        } else { /* validation failed */
            errmsg(rtk, "ambiguity validation failed (nb=%d ratio=%.2f thresh=%.2f s=%.2f/%.2f)\n", nb, s[1] / s[0],
                   rtk->sol.thres, s[0], s[1]);
            nb = 0;
        }
    } else {
        errmsg(rtk, "lambda error (info=%d)\n", info);
        nb = 0;
    }
    free(ix);
    free(y);
    free(DP);
    free(b);
    free(db);
    free(Qb);
    free(Qab);
    free(QQ);

    return nb; /* number of ambiguities (0=failed, -1=aborted) */
}
/* resolve integer ambiguity with partial AR and multi-attempt strategy -------*/
static int manage_amb_LAMBDA(rtk_t* rtk, double* bias, double* xa, const int* sat, int nf, int ns) {
    int gps1 = -1, glo1 = -1, sbas1 = -1, gps2, glo2, sbas2, nb, rerun, dly;
    float ratio1, posvar = 0.0f;

    /* compute mean diagonal position variance to guard against false fix */
    for (int i = 0; i < 3; i++) {
        posvar += rtk->P[i + i * rtk->nx];
    }
    posvar /= 3.0f;

    trace(NULL, 3, "manage_amb_LAMBDA: posvar=%.6f prevR=%.3f/%.3f nb_ar=%d\n", posvar, rtk->sol.prev_ratio1,
          rtk->sol.prev_ratio2, rtk->nb_ar);

    /* skip AR if basic criteria not met */
    if (rtk->opt.mode <= PMODE_DGPS || rtk->opt.modear == ARMODE_OFF || rtk->opt.thresar[0] < 1.0 ||
        (rtk->opt.thresar[1] > 0.0 && posvar > rtk->opt.thresar[1])) {
        trace(NULL, 3, "manage_amb_LAMBDA: skip AR\n");
        rtk->sol.ratio = 0.0f;
        rtk->sol.prev_ratio1 = rtk->sol.prev_ratio2 = 0.0f;
        rtk->nb_ar = 0;
        return 0;
    }

    /* partial AR: exclude next weakest satellite if still not fixed */
    int lockc[NFREQ], excsat = 0;
    if (rtk->opt.mindropsats > 0 && rtk->sol.prev_ratio2 < rtk->sol.thres && rtk->nb_ar >= rtk->opt.mindropsats) {
        /* find position of last excluded sat, then step to next */
        int i = 0;
        if (rtk->excsat != 0) {
            for (; i < ns; i++) {
                if (rtk->excsat == sat[i]) {
                    i++;
                    break;
                }
            }
            if (i >= ns) {
                i = 0; /* wrap if not found */
            }
        }
        /* find next sat currently used in AR (GLONASS is not when glonass_ar is off) */
        for (; i < ns; i++) {
            if (rtk->opt.glomodear == GLO_ARMODE_OFF && rtk->ssat[sat[i] - 1].sys == SYS_GLO) {
                continue;
            }
            for (int f = 0; f < nf; f++) {
                if (rtk->ssat[sat[i] - 1].vsat[f] && rtk->ssat[sat[i] - 1].lock[f] >= 0 &&
                    rtk->ssat[sat[i] - 1].azel[1] >= rtk->opt.elmin) {
                    excsat = sat[i];
                    break;
                }
            }
            if (excsat) {
                break;
            }
        }
        if (excsat) {
            for (int f = 0; f < nf; f++) {
                lockc[f] = rtk->ssat[excsat - 1].lock[f];
                /* temporarily mark sat as newly-locked to exclude from AR */
                rtk->ssat[excsat - 1].lock[f] = -rtk->nb_ar;
            }
            trace(NULL, 3, "manage_amb_LAMBDA: exclude sat %d\n", excsat);
        }
        rtk->excsat = excsat;
    }

    /* initial AR pass: always enable GPS; GLO depends on fix-and-hold state */
    gps1 = 1;
    glo1 = (rtk->opt.navsys & SYS_GLO) ? ((rtk->opt.glomodear == GLO_ARMODE_FIXHOLD && !rtk->holdamb) ? 0 : 1) : 0;
    sbas1 = (rtk->opt.navsys & SYS_SBS) ? 1 : 0; /* independent of GLO state */
    nb = resamb_LAMBDA(rtk, bias, xa, gps1, glo1, sbas1);
    ratio1 = rtk->sol.ratio;

    /* AR filter: if ratio dropped badly compared to previous epoch,
       remove any newly-locked satellites and rerun (Phase 2A: arfilter=1) */
    if (rtk->opt.arfilter) {
        rerun = 0;
        if (nb >= 0 && rtk->sol.prev_ratio2 >= rtk->sol.thres &&
            ((rtk->sol.ratio < rtk->sol.thres) ||
             (rtk->sol.ratio < rtk->opt.thresar[0] * 1.1 && rtk->sol.ratio < rtk->sol.prev_ratio1 / 2.0))) {
            trace(NULL, 3, "manage_amb_LAMBDA: low ratio, check new sats\n");
            dly = 2;
            for (int i = 0; i < ns; i++) {
                for (int f = 0; f < nf; f++) {
                    if (rtk->ssat[sat[i] - 1].fix[f] != 2) {
                        continue;
                    }
                    if (rtk->ssat[sat[i] - 1].lock[f] == 0) {
                        trace(NULL, 3, "manage_amb_LAMBDA: remove sat %d:%d\n", sat[i], f);
                        rtk->ssat[sat[i] - 1].lock[f] = -rtk->opt.minlock - dly;
                        dly += 2;
                        rerun = 1;
                    }
                }
            }
        }
        if (rerun) {
            trace(NULL, 3, "manage_amb_LAMBDA: rerun with new sats removed\n");
            nb = resamb_LAMBDA(rtk, bias, xa, gps1, glo1, sbas1);
        }
    }
    rtk->sol.prev_ratio1 = ratio1;

    /* GLO fix-and-hold second pass: re-run with final GLO settings if needed */
    if ((rtk->opt.navsys & SYS_GLO) && rtk->opt.glomodear == GLO_ARMODE_FIXHOLD && rtk->sol.ratio < rtk->sol.thres) {
        glo2 = sbas2 = 0;
        /* turn off GPS if gpsmodear==0 and already have good fix (debug use) */
        gps2 = (rtk->opt.gpsmodear == 0 && rtk->sol.ratio >= rtk->sol.thres) ? 0 : 1;
        if (glo1 != glo2 || gps1 != gps2) {
            nb = resamb_LAMBDA(rtk, bias, xa, gps2, glo2, sbas2);
        }
    }

    /* restore excluded satellite if still no fix or ratio didn't improve */
    if (excsat && (rtk->sol.ratio < rtk->sol.thres) && (rtk->sol.ratio < 1.5f * rtk->sol.prev_ratio2)) {
        for (int f = 0; f < nf; f++) {
            rtk->ssat[excsat - 1].lock[f] = lockc[f];
        }
        trace(NULL, 3, "manage_amb_LAMBDA: restore sat %d\n", excsat);
    }

    rtk->sol.prev_ratio1 = ratio1 > 0.0f ? ratio1 : rtk->sol.ratio;
    rtk->sol.prev_ratio2 = rtk->sol.ratio;

    return nb;
}
/* validation of solution ----------------------------------------------------*/
static int valpos(rtk_t* rtk, const double* v, const double* R, const int* vflg, int nv, double thres) {
    double fact = thres * thres;
    int i, stat = 1, sat1, sat2, type, freq;
    char* stype;

    trace(NULL, 3, "valpos  : nv=%d thres=%.1f\n", nv, thres);

    /* post-fit residual test */
    for (i = 0; i < nv; i++) {
        if (v[i] * v[i] <= fact * R[i + i * nv]) {
            continue;
        }
        sat1 = (vflg[i] >> 16) & 0xFF;
        sat2 = (vflg[i] >> 8) & 0xFF;
        type = (vflg[i] >> 4) & 0xF;
        freq = vflg[i] & 0xF;
        stype = type == 0 ? "L" : (type == 1 ? "L" : "C");
        errmsg(rtk, "large residual (sat=%2d-%2d %s%d v=%6.3f sig=%.3f)\n", sat1, sat2, stype, freq + 1, v[i],
               SQRT(R[i + i * nv]));
    }
    return stat;
}
/* relative positioning ------------------------------------------------------*/
static int relpos(rtk_t* rtk, const obsd_t* obs, int nu, int nr, const nav_t* nav) {
    prcopt_t* opt = &rtk->opt;
    gtime_t time = obs[0].time;
    double *rs, *dts, *var, *y, *e, *azel, *freq, *v, *H, *R, *xp, *Pp, *xa, *bias, dt;
    int i, j, f, n = nu + nr, ns, ny, nv, sat[MAXSAT], iu[MAXSAT], ir[MAXSAT], niter;
    int info, vflg[MAXOBS * NFREQ * 2 + 1], svh[MAXOBS * 2];
    int stat = rtk->opt.mode <= PMODE_DGPS ? SOLQ_DGPS : SOLQ_FLOAT;
    int nf = opt->ionoopt == IONOOPT_IFLC ? 1 : opt->nf;

    trace(NULL, 3, "relpos  : nx=%d nu=%d nr=%d\n", rtk->nx, nu, nr);

    dt = timediff(time, obs[nu].time);

    rs = mat(6, n);
    dts = mat(2, n);
    var = mat(1, n);
    y = mat(nf * 2, n);
    e = mat(3, n);
    azel = zeros(2, n);
    freq = zeros(nf, n);

    for (i = 0; i < MAXSAT; i++) {
        rtk->ssat[i].sys = satsys(i + 1, NULL);
        for (j = 0; j < NFREQ; j++) {
            rtk->ssat[i].vsat[j] = 0;
        }
        for (j = 1; j < NFREQ; j++) {
            rtk->ssat[i].snr[j] = 0;
        }
    }
    /* satellite positions/clocks */
    satposs(time, obs, n, nav, opt->sateph, rs, dts, var, svh);

    /* UD (undifferenced) residuals for base station */
    if (!zdres(1, obs + nu, nr, rs + nu * 6, dts + nu * 2, var + nu, svh + nu, nav, rtk->rb, opt, 1, y + nu * nf * 2,
               e + nu * 3, azel + nu * 2, freq + nu * nf)) {
        errmsg(rtk, "initial base station position error\n");

        free(rs);
        free(dts);
        free(var);
        free(y);
        free(e);
        free(azel);
        free(freq);
        return 0;
    }
    /* time-interpolation of residuals (for post-processing) */
    if (opt->intpref) {
        dt = intpres(time, obs + nu, nr, nav, rtk, y + nu * nf * 2);
    }
    /* select common satellites between rover and base-station */
    if ((ns = selsat(obs, azel, nu, nr, opt, sat, iu, ir)) <= 0) {
        errmsg(rtk, "no common satellite\n");

        free(rs);
        free(dts);
        free(var);
        free(y);
        free(e);
        free(azel);
        free(freq);
        return 0;
    }
    /* temporal update of states */
    udstate(rtk, obs, sat, iu, ir, ns, nav);

    trace(NULL, 4, "x(0)=");
    tracemat(NULL, 4, rtk->x, 1, NR(opt), 13, 4);

    xp = mat(rtk->nx, 1);
    Pp = mat(rtk->nx, rtk->nx);
    xa = mat(rtk->nx, 1);
    matcpy(xp, rtk->x, rtk->nx, 1);
    /* the first pre-fit ddres() reads Pp to open the innovation gate 10x for newly
       initialized phase biases (P == std[0]^2); a zero Pp kept that gate shut */
    matcpy(Pp, rtk->P, rtk->nx, rtk->nx);

    ny = ns * nf * 2 + 2;
    v = mat(ny, 1);
    H = zeros(rtk->nx, ny);
    R = mat(ny, ny);
    bias = mat(rtk->nx, 1);

    /* add 2 iterations for baseline-constraint moving-base */
    niter = opt->niter + (opt->mode == PMODE_MOVEB && opt->baseline[0] > 0.0 ? 2 : 0);

    for (i = 0; i < niter; i++) {
        /* UD (undifferenced) residuals for rover */
        if (!zdres(0, obs, nu, rs, dts, var, svh, nav, xp, opt, 0, y, e, azel, freq)) {
            errmsg(rtk, "rover initial position error\n");
            stat = SOLQ_NONE;
            break;
        }
        /* DD (double-differenced) residuals and partial derivatives */
        /* the moving-base baseline-length constraint gets no covariance on the first pass, so
           it is applied unconditionally there as in RTKLIB / MALIB (whose Pp is still zero);
           with only three other rows it supplies the fourth that lets the first update run */
        if ((nv = ddres(rtk, nav, obs, dt, xp, Pp, i == 0 ? NULL : Pp, sat, y, e, azel, freq, iu, ir, ns, v, H, R,
                        vflg)) < 4) {
            errmsg(rtk, "insufficient double-differenced residuals (%d)\n", nv);
            stat = SOLQ_NONE;
            break;
        }
        /* Kalman filter measurement update */
        matcpy(Pp, rtk->P, rtk->nx, rtk->nx);
        if ((info = filter(xp, Pp, H, v, R, rtk->nx, nv))) {
            errmsg(rtk, "filter error (info=%d)\n", info);
            stat = SOLQ_NONE;
            break;
        }
        trace(NULL, 4, "x(%d)=", i + 1);
        tracemat(NULL, 4, xp, 1, NR(opt), 13, 4);
    }
    if (stat != SOLQ_NONE && zdres(0, obs, nu, rs, dts, var, svh, nav, xp, opt, 0, y, e, azel, freq)) {
        /* post-fit residuals for float solution */
        nv = ddres(rtk, nav, obs, dt, xp, Pp, Pp, sat, y, e, azel, freq, iu, ir, ns, v, NULL, R, vflg);

        /* validation of float solution */
        if (valpos(rtk, v, R, vflg, nv, 4.0)) {
            /* update state and covariance matrix */
            matcpy(rtk->x, xp, rtk->nx, 1);
            matcpy(rtk->P, Pp, rtk->nx, rtk->nx);

            /* update ambiguity control struct */
            rtk->sol.ns = 0;
            for (i = 0; i < ns; i++) {
                for (f = 0; f < nf; f++) {
                    if (!rtk->ssat[sat[i] - 1].vsat[f]) {
                        continue;
                    }
                    /* increment lock unconditionally — conditional (demo5 Phase 4D) froze
                       lock counts on nfix=0 epochs, preventing satellite-set diversification
                       needed to escape false-fix/holdamb cycles in urban canyons */
                    rtk->ssat[sat[i] - 1].lock[f]++;
                    rtk->ssat[sat[i] - 1].outc[f] = 0;
                    if (f == 0) {
                        rtk->sol.ns++; /* valid satellite count by L1 */
                    }
                }
            }
            /* lack of valid satellites */
            if (rtk->sol.ns < 4) {
                stat = SOLQ_DGPS; /* degrade, not invalidate */
            }
        } else {
            stat = SOLQ_NONE;
        }
    }
    /* resolve integer ambiguity by LAMBDA (partial AR + multi-attempt) */
    if (stat == SOLQ_FLOAT && manage_amb_LAMBDA(rtk, bias, xa, sat, nf, ns) > 1) {
        if (zdres(0, obs, nu, rs, dts, var, svh, nav, xa, opt, 0, y, e, azel, freq)) {
            /* post-fit residuals for fixed solution */
            nv = ddres(rtk, nav, obs, dt, xa, NULL, NULL, sat, y, e, azel, freq, iu, ir, ns, v, NULL, R, vflg);

            /* validation of fixed solution */
            if (valpos(rtk, v, R, vflg, nv, 4.0)) {
                /* hold integer ambiguity if meet minfix count */
                if (++rtk->nfix >= rtk->opt.minfix && rtk->opt.modear == ARMODE_FIXHOLD) {
                    holdamb(rtk, xa);
                }
                stat = SOLQ_FIX;
            }
        }
    }
    /* save solution status */
    if (stat == SOLQ_FIX) {
        for (i = 0; i < 3; i++) {
            rtk->sol.rr[i] = rtk->xa[i];
            rtk->sol.qr[i] = (float)rtk->Pa[i + i * rtk->na];
        }
        rtk->sol.qr[3] = (float)rtk->Pa[1];
        rtk->sol.qr[4] = (float)rtk->Pa[1 + 2 * rtk->na];
        rtk->sol.qr[5] = (float)rtk->Pa[2];

        if (rtk->opt.dynamics) { /* velocity and covariance */
            for (i = 3; i < 6; i++) {
                rtk->sol.rr[i] = rtk->xa[i];
                rtk->sol.qv[i - 3] = (float)rtk->Pa[i + i * rtk->na];
            }
            rtk->sol.qv[3] = (float)rtk->Pa[4 + 3 * rtk->na];
            rtk->sol.qv[4] = (float)rtk->Pa[5 + 4 * rtk->na];
            rtk->sol.qv[5] = (float)rtk->Pa[5 + 3 * rtk->na];
        }
    } else {
        for (i = 0; i < 3; i++) {
            rtk->sol.rr[i] = rtk->x[i];
            rtk->sol.qr[i] = (float)rtk->P[i + i * rtk->nx];
        }
        rtk->sol.qr[3] = (float)rtk->P[1];
        rtk->sol.qr[4] = (float)rtk->P[1 + 2 * rtk->nx];
        rtk->sol.qr[5] = (float)rtk->P[2];

        if (rtk->opt.dynamics) { /* velocity and covariance */
            for (i = 3; i < 6; i++) {
                rtk->sol.rr[i] = rtk->x[i];
                rtk->sol.qv[i - 3] = (float)rtk->P[i + i * rtk->nx];
            }
            rtk->sol.qv[3] = (float)rtk->P[4 + 3 * rtk->nx];
            rtk->sol.qv[4] = (float)rtk->P[5 + 4 * rtk->nx];
            rtk->sol.qv[5] = (float)rtk->P[5 + 3 * rtk->nx];
        }
        rtk->nfix = 0;
    }
    for (i = 0; i < n; i++) {
        for (j = 0; j < nf; j++) {
            double L = obsL(obs + i, mrtk_sigplan_resolve(&rtk->opt.sigplan, obs + i, j));
            if (L == 0.0) {
                continue;
            }
            rtk->ssat[obs[i].sat - 1].pt[obs[i].rcv - 1][j] = obs[i].time;
            rtk->ssat[obs[i].sat - 1].ph[obs[i].rcv - 1][j] = L;
        }
    }
    for (i = 0; i < ns; i++) {
        for (j = 0; j < nf; j++) {
            /* output snr of rover receiver */
            rtk->ssat[sat[i] - 1].snr[j] = obsSNR(obs + iu[i], mrtk_sigplan_resolve(&rtk->opt.sigplan, obs + iu[i], j));
        }
    }
    for (i = 0; i < MAXSAT; i++) {
        for (j = 0; j < nf; j++) {
            /* retain fix[j]=2 across epochs to preserve AR candidates (demo5) */
            /* if (rtk->ssat[i].fix[j]==2&&stat!=SOLQ_FIX) rtk->ssat[i].fix[j]=1; */
            if (rtk->ssat[i].slip[j] & 1) {
                rtk->ssat[i].slipc[j]++;
            }
        }
    }
    free(rs);
    free(dts);
    free(var);
    free(y);
    free(e);
    free(azel);
    free(freq);
    free(xp);
    free(Pp);
    free(xa);
    free(v);
    free(H);
    free(R);
    free(bias);

    if (stat != SOLQ_NONE) {
        rtk->sol.stat = stat;
    }

    return stat != SOLQ_NONE;
}
/* initialize RTK control ------------------------------------------------------
 * initialize RTK control struct
 * args   : rtk_t    *rtk    IO  TKk control/result struct
 *          prcopt_t *opt    I   positioning options (see rtklib.h)
 * return : none
 *-----------------------------------------------------------------------------*/
extern void rtkinit(rtk_t* rtk, const prcopt_t* opt) {
    sol_t sol0 = {{0}};
    ambc_t ambc0 = {{{0}}};
    ssat_t ssat0 = {0};
    int i;

    trace(NULL, 3, "rtkinit :\n");

    rtk->sol = sol0;
    for (i = 0; i < 6; i++) {
        rtk->rb[i] = 0.0;
    }
    if (opt->mode == PMODE_PPP_RTK) {
        rtk->nx = ppp_rtk_nx(opt);
        rtk->na = ppp_rtk_na(opt);
    } else if (opt->mode <= PMODE_FIXED || opt->mode == PMODE_VRS_RTK) {
        rtk->nx = NX(opt);
        rtk->na = NR(opt);
    } else {
        rtk->nx = pppnx(opt);
        rtk->na = pppnx(opt);
    }
    rtk->tt = 0.0;
    rtk->x = zeros(rtk->nx, 1);
    rtk->P = zeros(rtk->nx, rtk->nx);
    rtk->xa = zeros(rtk->na, 1);
    rtk->Pa = zeros(rtk->na, rtk->na);
    rtk->Q = zeros(rtk->nx, rtk->nx);
    rtk->nfix = rtk->neb = 0;
    for (i = 0; i < MAXSAT; i++) {
        rtk->ambc[i] = ambc0;
        rtk->ssat[i] = ssat0;
    }
    for (i = 0; i < MAXERRMSG; i++) {
        rtk->errbuf[i] = 0;
    }
    for (i = 0; i < 6; i++) {
        rtk->prev_qr[i] = 0.0;
    }
    rtk->excsat = 0;
    rtk->nb_ar = 0;
    rtk->holdamb = 0;
    rtk->treset = sol0.time;
    rtk->opt = *opt;
    rtk->sol.thres = (float)opt->thresar[0];

    /* BeiDou generation of PRN 1-18, BDS-3 IGSO (#401) and GEO (#417) */
    if (!set_bdsopt(opt, 0)) {
        errmsg(rtk, "invalid bds2_sats=%s, bds3_igso_sats=%s or bds_geo_sats=%s\n", opt->bds2prn, opt->bds3igso,
               opt->bdsgeo);
    }
}
/* free rtk control ------------------------------------------------------------
 * free memory for rtk control struct
 * args   : rtk_t    *rtk    IO  rtk control/result struct
 * return : none
 *-----------------------------------------------------------------------------*/
extern void rtkfree(rtk_t* rtk) {
    trace(NULL, 3, "rtkfree :\n");

    rtk->nx = rtk->na = 0;
    free(rtk->x);
    rtk->x = NULL;
    free(rtk->P);
    rtk->P = NULL;
    free(rtk->Q);
    rtk->Q = NULL;
    free(rtk->xa);
    rtk->xa = NULL;
    free(rtk->Pa);
    rtk->Pa = NULL;
}

/* update satellite code bias ------------------------------------------------*/
static void udsatcb(gtime_t gt, nav_t* nav, osb_t* biaosb, const prcopt_t* popt) {
    int i, j, sys, udcnt = 0, ssrcode = CODE_NONE;
    double vp = MAXAGESSRL6;
    char* p;

    /* check the vendor and apply specific settings */
    for (i = 0; i < MAXSAT; i++) {
        if (nav->ssr_ch[0][i].vendor == SSR_VENDOR_RTCM) {
            if ((p = strstr(popt->rtcmopt, "-RTCM_CB_VALID=")) && sscanf(p, "-RTCM_CB_VALID=%lf", &vp) == 1) {
            }
            break;
        } else if (nav->ssr_ch[0][i].vendor == SSR_VENDOR_L6) {
            break;
        }
    }

    /* auto or ssr */
    if (popt->pppsatcb == 0 || popt->pppsatcb == 1) {
        for (i = 0; i < MAXSAT; i++) {
            sys = satsys(i + 1, NULL);
            if (timediff(gt, nav->ssr_ch[0][i].t0[4]) > vp) {
                continue;
            }
            for (j = 0; j < MAXCODE; j++) {
                ssrcode = mcssr_sel_biascode(sys, j + 1);
                if (ssrcode == CODE_NONE) {
                    continue;
                }
                nav->osb.vscb[i][j] = 1;
                nav->osb.scb[i][j] = nav->ssr_ch[0][i].cbias[ssrcode - 1];
                udcnt++;
            }
            if (0 < udcnt) {
                nav->osb.gt[0] = nav->ssr_ch[0][i].t0[4];
            }
        }
    }
    if (0 < udcnt || popt->pppsatcb == 1) {
        trace(NULL, 4, "%s ssr update satellite code bias cnt=%d vp=%.f\n", time_str(gt, 0), udcnt, vp);
        return;
    }

    /* auto or bia */
    if ((popt->pppsatcb == 0 || popt->pppsatcb == 2) && timediff(gt, biaosb->gt[0]) <= popt->maxbiasdt) {
        for (i = 0; i < MAXSAT; i++) {
            for (j = 0; j < MAXCODE; j++) {
                if (biaosb->vscb[i][j] != 0) {
                    udcnt++;
                }
            }
        }
        if (0 < udcnt) {
            memcpy(nav->osb.vscb, biaosb->vscb, sizeof(nav->osb.vscb));
            memcpy(nav->osb.scb, biaosb->scb, sizeof(nav->osb.scb));
            for (i = 0; i < MAXSAT; i++) {
                for (j = 0; j < MAXCODE; j++) {
                    nav->osb.scb[i][j] *= -1;
                }
            }
            nav->osb.gt[0] = biaosb->gt[0];
        }
    }

    if (0 < udcnt || popt->pppsatcb == 2) {
        trace(NULL, 4, "%s bia update satellite code bias cnt=%d dt=%.f\n", time_str(gt, 0), udcnt, popt->maxbiasdt);
        return;
    }

    /* auto or dcb */
    if (popt->pppsatcb == 0 || popt->pppsatcb == 3) {
        for (i = 0; i < MAXSAT; i++) {
            /* P1->P2 is not used, so it is excluded from processing */

            /* C1->P1 */
            if (nav->cbias[i][1] != 0.0) {
                nav->osb.vscb[i][CODE_L1C - 1] = 1;
                nav->osb.scb[i][CODE_L1C - 1] = nav->cbias[i][1];
                udcnt++;
            }
            /* C2->P2 */
            if (nav->cbias[i][2] != 0.0) {
                nav->osb.vscb[i][CODE_L2C - 1] = 1;
                nav->osb.scb[i][CODE_L2C - 1] = nav->cbias[i][2];
                udcnt++;
            }
        }
    }
    if (0 < udcnt) {
        trace(NULL, 4, "%s dcb update satellite code bias cnt=%d\n", time_str(gt, 0), udcnt);
        return;
    }
    trace(NULL, 3, "%s no update satellite code bias \n", time_str(gt, 0));
    return;
}

/* update satellite phase bias ------------------------------------------------*/
static void udsatpb(gtime_t gt, nav_t* nav, osb_t* biaosb, osb_t* fcbosb, const prcopt_t* popt) {
    int i, j, sys, udcnt = 0, ssrcode = CODE_NONE;
    double vp = MAXAGESSRL6;
    char* p;

    /* check the vendor and apply specific settings */
    for (i = 0; i < MAXSAT; i++) {
        if (nav->ssr_ch[0][i].vendor == SSR_VENDOR_RTCM) {
            if ((p = strstr(popt->rtcmopt, "-RTCM_PB_VALID=")) && sscanf(p, "-RTCM_PB_VALID=%lf", &vp) == 1) {
            }
            break;
        }
    }

    /* auto or ssr */
    if (popt->pppsatpb == 0 || popt->pppsatpb == 1) {
        for (i = 0; i < MAXSAT; i++) {
            sys = satsys(i + 1, NULL);
            if (timediff(gt, nav->ssr_ch[0][i].t0[5]) > vp) {
                continue;
            }
            for (j = 0; j < MAXCODE; j++) {
                ssrcode = mcssr_sel_biascode(sys, j + 1);
                if (ssrcode == CODE_NONE) {
                    continue;
                }
                nav->osb.vspb[i][j] = 1;
                nav->osb.spb[i][j] = nav->ssr_ch[0][i].pbias[ssrcode - 1];
                if (nav->ssr_ch[0][i].vendor == SSR_VENDOR_RTCM) {
                    nav->osb.spb[i][j] *= -1;
                }
                udcnt++;
            }
            if (0 < udcnt) {
                nav->osb.gt[0] = nav->ssr_ch[0][i].t0[5];
            }
        }
    }
    if (0 < udcnt || popt->pppsatpb == 1) {
        trace(NULL, 4, "%s ssr update satellite phase bias cnt=%d vp=%.f\n", time_str(gt, 0), udcnt, vp);
        return;
    }

    /* auto or fcb */
    if ((popt->pppsatpb == 0 || popt->pppsatpb == 3) && timediff(gt, fcbosb->gt[0]) <= popt->maxbiasdt) {
        for (i = 0; i < MAXSAT; i++) {
            for (j = 0; j < MAXCODE; j++) {
                if (fcbosb->vspb[i][j] != 0) {
                    udcnt++;
                }
            }
        }
        if (0 < udcnt) {
            memcpy(nav->osb.vspb, fcbosb->vspb, sizeof(nav->osb.vspb));
            memcpy(nav->osb.spb, fcbosb->spb, sizeof(nav->osb.spb));
            for (i = 0; i < MAXSAT; i++) {
                for (j = 0; j < MAXCODE; j++) {
                    nav->osb.spb[i][j] *= -1;
                }
            }
            nav->osb.gt[0] = fcbosb->gt[0];
        }
    }
    if (0 < udcnt) {
        trace(NULL, 4, "%s fcb update satellite phase bias cnt=%d\n", time_str(gt, 0), udcnt);
        return;
    }

    /* auto or bia (#142: satellite phase bias from the Bias-SINEX OSB product,
     * e.g. COD MGEX IAR OSB.BIA). Mirrors the bia branch of udsatcb(): only
     * reached when no SSR/FCB phase bias was found, so SSR-based engines
     * (MADOCA/CLAS/VRS) and FCB users are unaffected. Stored negated (*=-1) to
     * match the consumer-adds convention used for the code bias. */
    if ((popt->pppsatpb == 0 || popt->pppsatpb == 2) && timediff(gt, biaosb->gt[0]) <= popt->maxbiasdt) {
        for (i = 0; i < MAXSAT; i++) {
            for (j = 0; j < MAXCODE; j++) {
                if (biaosb->vspb[i][j] != 0) {
                    udcnt++;
                }
            }
        }
        if (0 < udcnt) {
            memcpy(nav->osb.vspb, biaosb->vspb, sizeof(nav->osb.vspb));
            memcpy(nav->osb.spb, biaosb->spb, sizeof(nav->osb.spb));
            for (i = 0; i < MAXSAT; i++) {
                for (j = 0; j < MAXCODE; j++) {
                    nav->osb.spb[i][j] *= -1;
                }
            }
            nav->osb.gt[0] = biaosb->gt[0];
        }
    }
    if (0 < udcnt || popt->pppsatpb == 2) {
        if (udcnt == 0) {
            /* forced bia but no valid OSB phase bias (e.g. expired past
             * maxbiasdt): drop any stale phase biases so corr_meas() does not
             * keep applying them. */
            memset(nav->osb.vspb, 0x00, sizeof(nav->osb.vspb));
            memset(nav->osb.spb, 0x00, sizeof(nav->osb.spb));
        }
        trace(NULL, 4, "%s bia update satellite phase bias cnt=%d dt=%.f\n", time_str(gt, 0), udcnt, popt->maxbiasdt);
        return;
    }

    trace(NULL, 3, "%s no update satellite phase bias \n", time_str(gt, 0));
    return;
}

/* update station code bias ------------------------------------------------*/
static void udstacb(gtime_t gt, nav_t* nav, osb_t* biaosb, const prcopt_t* popt) {
    int i, j, udcnt = 0;

    /* auto or bia */
    if (timediff(gt, biaosb->gt[0]) <= popt->maxbiasdt) {
        for (i = 0; i < MAXBSNXSYS; i++) {
            for (j = 0; j < MAXCODE; j++) {
                if (biaosb->vrsyscb[i][j] != 0) {
                    udcnt++;
                }
            }
        }
        if (0 < udcnt) {
            memcpy(nav->osb.vrsyscb, biaosb->vrsyscb, sizeof(nav->osb.vrsyscb));
            memcpy(nav->osb.rsyscb, biaosb->rsyscb, sizeof(nav->osb.rsyscb));
            for (i = 0; i < MAXBSNXSYS; i++) {
                for (j = 0; j < MAXCODE; j++) {
                    nav->osb.rsyscb[i][j] *= -1;
                }
            }
            nav->osb.gt[1] = biaosb->gt[1];
        }
        for (i = 0; i < MAXSAT; i++) {
            for (j = 0; j < MAXCODE; j++) {
                if (biaosb->vrsatcb[i][j] != 0) {
                    udcnt++;
                }
            }
        }
        if (0 < udcnt) {
            memcpy(nav->osb.vrsatcb, biaosb->vrsatcb, sizeof(nav->osb.vrsatcb));
            memcpy(nav->osb.rsatcb, biaosb->rsatcb, sizeof(nav->osb.rsatcb));
            for (i = 0; i < MAXSAT; i++) {
                for (j = 0; j < MAXCODE; j++) {
                    nav->osb.rsatcb[i][j] *= -1;
                }
            }
            nav->osb.gt[1] = biaosb->gt[1];
        }
    }

    if (0 < udcnt) {
        trace(NULL, 4, "%s bia update station code bias cnt=%d dt=%.f\n", time_str(gt, 0), udcnt, popt->maxbiasdt);
        return;
    }

    trace(NULL, 3, "%s no update station code bias \n", time_str(gt, 0));
    return;
}

/* update biass --------------------------------------------------------------*/
static int udbiass(gtime_t gt, prcopt_t* popt, nav_t* nav) {
    char path[1024];
    osb_t *biaosb = NULL, *fcbosb = NULL;
    int ret, bias_bad = 0;

    /* heap-allocate osb_t (~700KB each) to avoid thread stack overflow */
    biaosb = (osb_t*)calloc(1, sizeof(osb_t));
    fcbosb = (osb_t*)calloc(1, sizeof(osb_t));
    if (!biaosb || !fcbosb) {
        free(biaosb);
        free(fcbosb);
        return 0;
    }

    /* update bia file data */
    if (strlen(nav->biapath) > 0) {
        reppath(nav->biapath, path, gt, "", "");
        if (strcmp(nav->pr_biapath, path)) {
            int nbs = readbsnx(path);

            if (nbs < 0) {
                strncpy(nav->pr_biapath, path, sizeof(nav->pr_biapath) - 1);
                nav->pr_biapath[sizeof(nav->pr_biapath) - 1] = '\0';
                bias_bad = 1;
            } else if (nbs != 0) {
                trace(NULL, 3, "update bias sinex file data %s -> %s\n", nav->pr_biapath, path);
                strncpy(nav->pr_biapath, path, sizeof(nav->pr_biapath));
            }
        }
        /* update satellite osb */
        if ((ret = udosb_sat(biaosb, gt, 0)) == 0) {
            if (popt->maxbiasdt > 0) {
                if ((ret = udosb_sat(biaosb, gt, 1)) != 0) {
                    if (timediff(gt, biaosb->gt[0]) > popt->maxbiasdt) {
                        ret = 0;
                    }
                }
            }
        }
        if (ret == 0) {
            memset(biaosb->scb, 0x00, sizeof(biaosb->scb));
            memset(biaosb->spb, 0x00, sizeof(biaosb->spb));
            memset(biaosb->vscb, 0x00, sizeof(biaosb->vscb));
            memset(biaosb->vspb, 0x00, sizeof(biaosb->vspb));
        }
        trace(NULL, 4, "update satellite osb: %s num=%d\n", time_str(gt, 3), ret);

        /* update station osb */
        if ((ret = udosb_station(biaosb, gt, 0, popt->staname)) == 0) {
            if (popt->maxbiasdt > 0) {
                if ((ret = udosb_station(biaosb, gt, 1, popt->staname)) != 0) {
                    if (timediff(gt, biaosb->gt[1]) > popt->maxbiasdt) {
                        ret = 0;
                    }
                }
            }
        }
        if (ret == 0) {
            memset(biaosb->rsyscb, 0x00, sizeof(biaosb->rsyscb));
            memset(biaosb->rsatcb, 0x00, sizeof(biaosb->rsatcb));
            memset(biaosb->vrsyscb, 0x00, sizeof(biaosb->vrsyscb));
            memset(biaosb->vrsatcb, 0x00, sizeof(biaosb->vrsatcb));
        }
        trace(NULL, 4, "update station osb: %s num=%d\n", time_str(gt, 3), ret);
    }
    /* update fcb file data  */
    if (strlen(nav->fcbpath) > 0) {
        reppath(nav->fcbpath, path, gt, "", "");
        if (strcmp(nav->pr_fcbpath, path)) {
            if (readfcb(path) != 0) {
                trace(NULL, 3, "update fcb product file data %s -> %s\n", nav->pr_fcbpath, path);
                strncpy(nav->pr_fcbpath, path, sizeof(nav->pr_fcbpath));
            }
        }
        /* update satellite fcb */
        if ((ret = udfcb_sat(fcbosb, gt, 0)) == 0) {
            if (popt->maxbiasdt > 0) {
                if ((ret = udfcb_sat(fcbosb, gt, 1)) != 0) {
                    if (timediff(gt, fcbosb->gt[0]) > popt->maxbiasdt) {
                        ret = 0;
                    }
                }
            }
        }
        if (ret == 0) {
            memset(fcbosb->spb, 0x00, sizeof(fcbosb->scb));
            memset(fcbosb->vspb, 0x00, sizeof(fcbosb->vscb));
        }
        trace(NULL, 4, "update satellite fcb: %s num=%d\n", time_str(gt, 3), ret);
    }

    /* update satellite code bias and station codebias correction */
    udsatcb(gt, nav, biaosb, popt);
    udsatpb(gt, nav, biaosb, fcbosb, popt);
    udstacb(gt, nav, biaosb, popt);

    free(biaosb);
    free(fcbosb);
    return bias_bad ? -1 : 0;
}

/* The CLAS engines report SOLQ_SINGLE whenever they give no Fix or Float (no
 * correction, no grid, filter reset or failure), leaving the single-point
 * solution of this epoch in sol.rr. When that SPP failed (TDCP jump rejection
 * included) there is none: sol.rr is zero before the first position (written
 * as a fix at 90 deg S, -6378 km) or a stale earlier epoch, so nothing is
 * output (#717). */
static void drop_unseeded_single(rtk_t* rtk, int sppok) {
    if (!sppok && rtk->sol.stat == SOLQ_SINGLE) {
        rtk->sol.stat = SOLQ_NONE;
    }
}
/* Tell once per satellite that the solution uses it with a zero antenna offset
 * although a satellite antenna file is configured: the file has no entry for it,
 * or was not loaded (#797).
 * Only satantoff() applies the offset, for the two ephemeris options that refer
 * to the centre of mass. The check needs the solution of the epoch: the loaders
 * and satantoff() also see satellites that no solution uses, and a trimmed
 * antenna file lacks many of those. noted[] lives for the whole process, as in
 * osb_note_fallback() of the PPP engine; it is atomic because a program may run
 * several solvers in their own threads. */
static void note_missing_satant(const rtk_t* rtk, const obsd_t* obs, int n, const nav_t* nav) {
    static atomic_uchar noted[MAXSAT];
    const ssat_t* ssat;
    char satid[8];
    int i, j, sat, used;

    if (!nav->satant || (rtk->opt.sateph != EPHOPT_PREC && rtk->opt.sateph != EPHOPT_SSRCOM) ||
        rtk->sol.stat == SOLQ_NONE) {
        return;
    }
    for (i = 0; i < n; i++) {
        sat = obs[i].sat;
        if (sat <= 0 || sat > MAXSAT || nav->pcvs[sat - 1].sat == sat ||
            atomic_load_explicit(&noted[sat - 1], memory_order_relaxed)) {
            continue;
        }
        ssat = rtk->ssat + sat - 1;
        if (rtk->sol.stat == SOLQ_SINGLE) { /* the engines leave the SPP solution when they give none */
            used = ssat->vs;
        } else {
            for (j = used = 0; j < NFREQ && !used; j++) {
                used = ssat->vsat[j];
            }
        }
        if (!used || atomic_exchange_explicit(&noted[sat - 1], 1, memory_order_relaxed)) {
            continue;
        }
        satno2id(sat, satid);
        fprintf(stderr, "warning : no satellite antenna entry loaded for %s, used without its phase centre offset\n",
                satid);
        trace(NULL, 2, "no satellite antenna entry: %s %s\n", time_str(obs[0].time, 0), satid);
    }
}
/* precise positioning ---------------------------------------------------------
 * input observation data and navigation message, compute rover position by
 * precise positioning
 * args   : rtk_t *rtk       IO  RTK control/result struct
 *            rtk->sol       IO  solution
 *                .time      O   solution time
 *                .rr[]      IO  rover position/velocity
 *                               (I:fixed mode,O:single mode)
 *                .dtr[0]    O   receiver clock bias (s)
 *                .dtr[1-5]  O   receiver GLO/GAL/BDS/IRN/QZS-GPS time offset (s)
 *                .Qr[]      O   rover position covarinace
 *                .stat      O   solution status (SOLQ_???)
 *                .ns        O   number of valid satellites
 *                .age       O   age of differential (s)
 *                .ratio     O   ratio factor for ambiguity validation
 *            rtk->rb[]      IO  base station position/velocity
 *                               (I:relative mode,O:moving-base mode)
 *            rtk->nx        I   number of all states
 *            rtk->na        I   number of integer states
 *            rtk->ns        O   number of valid satellites in use
 *            rtk->tt        O   time difference between current and previous (s)
 *            rtk->x[]       IO  float states pre-filter and post-filter
 *            rtk->P[]       IO  float covariance pre-filter and post-filter
 *            rtk->xa[]      O   fixed states after AR
 *            rtk->Pa[]      O   fixed covariance after AR
 *            rtk->ssat[s]   IO  satellite {s+1} status
 *                .sys       O   system (SYS_???)
 *                .az   [r]  O   azimuth angle   (rad) (r=0:rover,1:base)
 *                .el   [r]  O   elevation angle (rad) (r=0:rover,1:base)
 *                .vs   [r]  O   data valid single     (r=0:rover,1:base)
 *                .resp [f]  O   freq(f+1) pseudorange residual (m)
 *                .resc [f]  O   freq(f+1) carrier-phase residual (m)
 *                .vsat [f]  O   freq(f+1) data vaild (0:invalid,1:valid)
 *                .fix  [f]  O   freq(f+1) ambiguity flag
 *                               (0:nodata,1:float,2:fix,3:hold)
 *                .slip [f]  O   freq(f+1) cycle slip flag
 *                               (bit8-7:rcv1 LLI, bit6-5:rcv2 LLI,
 *                                bit2:parity unknown, bit1:slip)
 *                .lock [f]  IO  freq(f+1) carrier lock count
 *                .outc [f]  IO  freq(f+1) carrier outage count
 *                .slipc[f]  IO  freq(f+1) cycle slip count
 *                .rejc [f]  IO  freq(f+1) data reject count
 *                .gf        IO  geometry-free phase (L1-L2) (m)
 *                .gf2       IO  geometry-free phase (L1-L5) (m)
 *            rtk->nfix      IO  number of continuous fixes of ambiguity
 *            rtk->neb       IO  bytes of error message buffer
 *            rtk->errbuf    IO  error message buffer
 *            rtk->tstr      O   time string for debug
 *            rtk->opt       I   processing options
 *          obsd_t *obs      I   observation data for an epoch
 *                               obs[i].rcv=1:rover,2:reference
 *                               sorted by receiver and satellte
 *          int    n         I   number of observation data
 *          nav_t  *nav      I   navigation messages
 * return : status (0:no solution,1:valid solution)
 * notes  : before calling function, base station position rtk->sol.rb[] should
 *          be properly set for relative mode except for moving-baseline
 *-----------------------------------------------------------------------------*/
extern int rtkpos(mrtk_ctx_t* ctx, rtk_t* rtk, const obsd_t* obs, int n, nav_t* nav) {
    prcopt_t* opt = &rtk->opt;
    sol_t solb = {{0}};
    gtime_t time;
    int i, nu, nr[2] = {0}, sppok;
    char msg[128] = "";

    trace(ctx, 3, "rtkpos  : time=%s n=%d\n", time_str(obs[0].time, 3), n);

    /* set base station position */
    if (opt->refpos <= POSOPT_RINEX && opt->mode != PMODE_SINGLE && opt->mode != PMODE_MOVEB) {
        for (i = 0; i < 6; i++) {
            rtk->rb[i] = i < 3 ? opt->rb[i] : 0.0;
        }
    }
    /* count rover/base station observations */
    for (nu = 0; nu < n && obs[nu].rcv == 1; nu++) {
        /* count via loop header */
    }
    for (nr[0] = 0; nu + nr[0] < n && obs[nu + nr[0]].rcv == 2; nr[0]++) {
        /* count via loop header */
    }
    if (opt->l6mrg) {
        for (nr[1] = 0; nu + nr[0] + nr[1] < n && obs[nu + nr[0] + nr[1]].rcv == 3; nr[1]++) {
            /* count via loop header */
        }
    }

    time = rtk->sol.time; /* previous epoch */

    /* update code/phase bias */
    if (udbiass(obs[0].time, opt, nav) < 0) {
        trace(NULL, 2, "rtkpos: bias sinex rejected\n");
    }

    /* rover position by single point positioning */
    {
        prcopt_t sppopt = rtk->opt;
        /* PPP-RTK/VRS: force broadcast ephemeris for SPP initial position */
        if (sppopt.mode == PMODE_PPP_RTK || sppopt.mode == PMODE_VRS_RTK) {
            sppopt.sateph = EPHOPT_BRDC;
            /* Upstream CLAS applies SPP pseudorange large-residual exclusion with
             * defaults of 20 m and 7 satellites. Keep standalone SPP bit-compatible
             * by applying the auto-default only to this private CLAS seed copy.
             * Set pos2-rejethres < 0 to force it off for CLAS diagnostics. */
            if (sppopt.rejethres == 0.0) {
                sppopt.rejethres = 20.0;
            }
            if (sppopt.rejeminsat <= 0) {
                sppopt.rejeminsat = 7;
            }
            /* Enhanced seed (default SEEDENH_BASE = cn0+tdcp; set OFF to disable):
             * apply the proven v0.6.10 SPP error model to this PRIVATE copy only.
             * err[5]/err[6] are the C/N0 snr_max/snr_error coefficients here; the
             * CLAS measurement model uses its dedicated atmosphere-error fields.
             * When the profile is OFF the seed is bit-identical to prior behaviour. */
            if (rtk->opt.enhanced_spp_seed >= SEEDENH_BASE) {
                sppopt.err[5] = 50.0;  /* C/N0 reference snr_max (dB-Hz) */
                sppopt.err[6] = 0.5;   /* C/N0 weighting coefficient (m) */
                sppopt.tdcp = 1;       /* TDCP velocity + jump-rejection QC */
                sppopt.tdcpjump = 5.0; /* reject seed epoch on code-vs-TDCP jump > 5 m */
                sppopt.thresdop = 1.0; /* TDCP cycle-slip Doppler threshold (cyc/s) */
                /* IGG-III robust is an explicit opt-in (SEEDENH_ROBUST), not the
                 * recommended default: it improves average seed accuracy but in deep
                 * urban canyons perturbs the seed enough to trip the filter into
                 * fix-and-hold mis-fixes (tokyo_run3 misfix 5->71). Auto-gating it
                 * from seed-local diagnostics proved infeasible (the harm is a filter
                 * coupling effect, invisible to the robust residual statistics); see
                 * docs/design/spp-accuracy.md. So it is left to the operator, who
                 * knows whether the environment is open-sky (use it) or urban (don't). */
                if (rtk->opt.enhanced_spp_seed == SEEDENH_ROBUST) {
                    sppopt.robust = 1;
                    sppopt.robustk[0] = 1.5;
                    sppopt.robustk[1] = 4.0;
                }
            }
        }
        if (!(sppok = pntpos(ctx, obs, nu, nav, &sppopt, &rtk->sol, NULL, rtk->ssat, msg))) {
            errmsg(rtk, "point pos error (%s)\n", msg);

            if (!rtk->opt.dynamics) {
                if (opt->mode >= PMODE_PPP_KINEMA && opt->mode <= PMODE_PPP_FIXED) {
                    /* The second epoch can already be a skip. Derive the pass
                     * direction before the early return, as for pppos(). */
                    if (time.time != 0) {
                        rtk->tt = timediff(obs[0].time, time);
                    }
                    pppskip(rtk, obs, nu, nav);
                }
                trace(ctx, 4, "obs=\n");
                traceobs(ctx, 4, obs, n);
                outsolstat(rtk);
                return 0;
            }
        }
    }
    if (time.time != 0) {
        rtk->tt = timediff(rtk->sol.time, time);
    }

    /* single point positioning */
    if (opt->mode == PMODE_SINGLE) {
        trace(ctx, 4, "obs=\n");
        traceobs(ctx, 4, obs, n);
        note_missing_satant(rtk, obs, nu, nav);
        outsolstat(rtk);
        return 1;
    }
    /* suppress output of single solution */
    if (!opt->outsingle) {
        rtk->sol.stat = SOLQ_NONE;
    }
    /* SSR2OSR conversion mode (upstream compat: dispatched via rtkpos) */
    if (opt->mode >= PMODE_SSR2OSR && opt->mode <= PMODE_SSR2OSR_FIXED) {
        clas_ctx_t* clas = (clas_ctx_t*)nav->clas_ctx;
        static clas_osrd_t osr_buf[MAXOBS];
        if (clas) {
            int nobs = clas_ssr2osr(rtk, obs, nu, nav, osr_buf, 0, clas);
            if (nobs > 0) {
                /* set solution for outsol() output */
                for (i = 0; i < 3; i++) {
                    rtk->sol.rr[i] = rtk->x[i];
                }
                rtk->sol.stat = SOLQ_PPP;
                rtk->sol.time = obs[0].time;
                rtk->sol.ns = (uint8_t)nobs;
            }
        }
        drop_unseeded_single(rtk, sppok);
        outsolstat(rtk);
        return 1;
    }
    /* PPP-RTK positioning (CLAS) */
    if (opt->mode == PMODE_PPP_RTK) {
        trace(ctx, 4, "obs=\n");
        traceobs(ctx, 4, obs, n);
        ppp_rtk_pos(rtk, obs, nu, nav);
        drop_unseeded_single(rtk, sppok);
        outsolstat(rtk);
        return 1;
    }
    /* VRS-RTK positioning (CLAS) */
    if (opt->mode == PMODE_VRS_RTK) {
        static int floatcnt = 0;
        trace(ctx, 4, "obs=\n");
        traceobs(ctx, 4, obs, n);
        relposvrs(rtk, obs, nu, nr, nav);
        drop_unseeded_single(rtk, sppok);
        if (opt->floatcnt > 0 && rtk->sol.stat == SOLQ_FLOAT) {
            if (++floatcnt > opt->floatcnt) {
                trace(ctx, 1, "float status continued than %d epoch: filter reset.\n", opt->floatcnt);
                nav->filreset = 1;
                floatcnt = 0;
            }
        } else {
            floatcnt = 0;
        }
        outsolstat(rtk);
        return 1;
    }
    /* precise point positioning */
    if (opt->mode >= PMODE_PPP_KINEMA) {
        miono_get_corr(rtk->sol.rr, nav);
        trace(ctx, 4, "obs=\n");
        traceobs(ctx, 4, obs, n);
        pppos(ctx, rtk, obs, nu, nav);
        note_missing_satant(rtk, obs, nu, nav);
        outsolstat(rtk);
        return 1;
    }
    trace(ctx, 4, "obs=\n");
    traceobs(ctx, 4, obs, n);
    /* check number of data of base station and age of differential */
    if (nr[0] == 0) {
        errmsg(rtk, "no base station observation data for rtk\n");
        note_missing_satant(rtk, obs, nu, nav);
        outsolstat(rtk);
        return 1;
    }
    if (opt->mode == PMODE_MOVEB) { /*  moving baseline */

        /* estimate position/velocity of base station */
        if (!pntpos(ctx, obs + nu, nr[0], nav, &rtk->opt, &solb, NULL, NULL, msg)) {
            errmsg(rtk, "base station position error (%s)\n", msg);
            return 0;
        }
        rtk->sol.age = (float)timediff(rtk->sol.time, solb.time);

        if (fabs(rtk->sol.age) > TTOL_MOVEB) {
            errmsg(rtk, "time sync error for moving-base (age=%.1f)\n", rtk->sol.age);
            return 0;
        }
        for (i = 0; i < 6; i++) {
            rtk->rb[i] = solb.rr[i];
        }

        /* time-synchronized position of base station */
        for (i = 0; i < 3; i++) {
            rtk->rb[i] += rtk->rb[i + 3] * rtk->sol.age;
        }
    } else {
        rtk->sol.age = (float)timediff(obs[0].time, obs[nu].time);

        if (fabs(rtk->sol.age) > opt->maxtdiff) {
            errmsg(rtk, "age of differential error (age=%.1f)\n", rtk->sol.age);
            note_missing_satant(rtk, obs, nu, nav);
            outsolstat(rtk);
            return 1;
        }
    }
    /* relative positioning */
    relpos(rtk, obs, nu, nr[0], nav);
    note_missing_satant(rtk, obs, nu, nav);
    outsolstat(rtk);

    return 1;
}
