/*------------------------------------------------------------------------------
 * mrtk_opt.c : processing and solution option defaults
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
 * @file mrtk_opt.c
 * @brief MRTKLIB Options Module — Default processing and solution options.
 */
#include "mrtklib/mrtk_opt.h"

#include <stdio.h>

/*--- local constants (duplicated to avoid rtklib.h dependency) -------------*/
static const double D2R = 3.1415926535897932 / 180.0;

#define SYS_GPS 0x01
#define SYS_GAL 0x08

/*--- default option instances -----------------------------------------------*/

const prcopt_t prcopt_default = {
    /* defaults processing options */
    PMODE_SINGLE,
    0,
    2,
    SYS_GPS, /* mode,soltype,nf,navsys */
    15.0 * D2R,
    {{0, 0}}, /* elmin,snrmask */
    0,
    1,
    0,
    0,       /* sateph,modear,glomodear,bdsmodear */
    SYS_GPS, /* arsys */
    5,
    0,
    10,
    1, /* maxout,minlock,minfix,armaxiter */
    0,
    0,
    0,
    0, /* estion,esttrop,dynamics,tidecorr */
    1,
    0,
    0,
    0,
    0, /* niter,codesmooth,intpref,sbascorr,sbassatsel */
    0,
    0,                                   /* rovpos,refpos */
    {100.0, 100.0},                      /* eratio[] */
    1.0,                                 /* semicodeless_fact */
    {100.0, 0.003, 0.003, 0.0, 1.0},     /* err[] */
    {30.0, 0.03, 0.3},                   /* std[] */
    {1E-4, 1E-3, 1E-4, 1E-1, 1E-2, 0.0}, /* prn[] */
    5E-12,                               /* sclkstab */
    {3.0, 0.9999, 0.25, 0.1, 0.05},      /* thresar */
    0.0,
    0.0,
    0.05,
    0.0, /* elmaskar,almaskhold,thresslip,thresdop */
    30.0,
    30.0,
    30.0, /* maxtdif,maxinno,maxgdop */
    {0},
    {0},
    {0},      /* baseline,ru,rb */
    {"", ""}, /* anttype */
    {{0}},
    {{0}},
    {0} /* antdel,pcv,exsats */
    ,
    0,
    0 /* ign_chierr,bds2bias */
    ,
    0,
    0,
    0,
    0,            /* pppsatcb,pppsatpb,unbias,maxbiasdt */
    .alphaar = 3, /* 5% (#677) */
    .correction = CORR_AUTO,
    .enhanced_spp_seed = SEEDENH_BASE, /* default on: C/N0 + TDCP a-priori seed (PPP-RTK/VRS) */
    .rejethres = 0.0,                  /* standalone SPP off; CLAS seed applies upstream auto-default */
    .rejeminsat = 7,
    .maxinno_code = -1.0, /* unset: RTK code innovation uses maxinno (#563) */
    .varholdamb = 0.001,  /* hold variance when unset: RTK's former fixed value (#564) */
};
const solopt_t solopt_default = {
    /* defaults solution output options */
    SOLF_LLH,   TIMES_GPST, 1, 3,          /* posf,times,timef,timeu */
    0,          1,          0, 0, 0, 0, 0, /* degf,outhead,outopt,outvel,datum,height,geoid */
    0,          0,          0,             /* solstatic,sstat,trace */
    {0.0, 0.0},                            /* nmeaintv */
    " ",        "",                        /* separator/program name */
    0.0,        1                          /* maxsolstd,clasrefid */
};

/* resolve and validate correction source ------------------------------------
 * Resolve CORR_AUTO from mode + sateph (backward compatibility for configs that
 * omit `correction`), and enforce the (mode, correction) and (correction,
 * satellite_ephemeris) validity matrices. See docs/design/configuration.md.
 * args   : prcopt_t *opt   IO  processing options (opt->correction resolved in place)
 *          char     *msg   O   error text on failure (caller buffer)
 *          size_t    msgsz I   size of msg buffer
 * return : status (1:ok, 0:invalid combination -> caller should abort)
 *--------------------------------------------------------------------------*/
/* human-readable names for resolve_correction() error messages -------------*/
static const char* corr_name(int corr) {
    switch (corr) {
        case CORR_AUTO:
            return "auto";
        case CORR_NONE:
            return "none";
        case CORR_IGS:
            return "igs";
        case CORR_IGS_RTS:
            return "igs-rts";
        case CORR_QZS_MADOCA:
            return "qzs-madoca";
        case CORR_GAL_HAS:
            return "gal-has";
        case CORR_BDS_B2B:
            return "bds-b2b";
        case CORR_QZS_CLAS:
            return "qzs-clas";
        case CORR_SOUTHPAN_PVS:
            return "southpan-pvs";
        default:
            return "?";
    }
}
static const char* mode_name(int mode) {
    switch (mode) {
        case PMODE_SINGLE:
            return "single";
        case PMODE_DGPS:
            return "dgps";
        case PMODE_KINEMA:
            return "kinematic";
        case PMODE_STATIC:
            return "static";
        case PMODE_MOVEB:
            return "movingbase";
        case PMODE_FIXED:
            return "fixed";
        case PMODE_PPP_KINEMA:
            return "ppp-kine";
        case PMODE_PPP_STATIC:
            return "ppp-static";
        case PMODE_PPP_FIXED:
            return "ppp-fixed";
        case PMODE_PPP_RTK:
            return "ppp-rtk";
        case PMODE_SSR2OSR:
            return "ssr2osr";
        case PMODE_SSR2OSR_FIXED:
            return "ssr2osr-fixed";
        case PMODE_VRS_RTK:
            return "vrs-rtk";
        default:
            return "?";
    }
}
static const char* sateph_name(int sateph) {
    switch (sateph) {
        case EPHOPT_BRDC:
            return "brdc";
        case EPHOPT_PREC:
            return "precise";
        case EPHOPT_SBAS:
            return "brdc+sbas";
        case EPHOPT_SSRAPC:
            return "brdc+ssrapc";
        case EPHOPT_SSRCOM:
            return "brdc+ssrcom";
        default:
            return "?";
    }
}
/* satellite_ephemeris must supply the orbit and clock that the correction
 * source works with (#172). Returns NULL if opt->sateph does, else the
 * accepted set for the error message. */
static const char* sateph_required(const prcopt_t* opt) {
    switch (opt->correction) {
        case CORR_IGS:
            return opt->sateph == EPHOPT_PREC ? NULL : "precise";
        case CORR_IGS_RTS:
        case CORR_QZS_MADOCA:
            /* an RTCM-SSR stream, which qzs-madoca accepts too, corrects the
             * orbit to the antenna phase centre (SSRA) or to the centre of
             * mass (SSRC); MADOCA-PPP L6E is always the former */
            return opt->sateph == EPHOPT_SSRAPC || opt->sateph == EPHOPT_SSRCOM ? NULL : "brdc+ssrapc or brdc+ssrcom";
        case CORR_GAL_HAS:
        case CORR_BDS_B2B:
        case CORR_SOUTHPAN_PVS:
            /* the orbit corrected by these services still refers to the antenna
             * phase centre, as the broadcast orbit does: brdc+ssrcom would add
             * the satellite antenna offset to it (#837) */
            return opt->sateph == EPHOPT_SSRAPC ? NULL : "brdc+ssrapc";
        case CORR_QZS_CLAS:
            /* VRS-RTK differences the rover with OSR observations, which
             * already hold the corrections: like RTK it takes broadcast or
             * precise ephemeris */
            if (opt->mode == PMODE_VRS_RTK) {
                return opt->sateph == EPHOPT_BRDC || opt->sateph == EPHOPT_PREC ? NULL : "brdc or precise";
            }
            /* the corrected orbit is the phase centre, as for the services above */
            return opt->sateph == EPHOPT_SSRAPC ? NULL : "brdc+ssrapc";
        default:
            /* none: SPP and RTK work with every ephemeris source */
            return NULL;
    }
}
static int sateph_ok(const prcopt_t* opt, char* msg, size_t msgsz) {
    const char* required = sateph_required(opt);

    if (required && msg) {
        snprintf(msg, msgsz, "invalid satellite_ephemeris=%s for correction=%s, mode=%s (use %s)",
                 sateph_name(opt->sateph), corr_name(opt->correction), mode_name(opt->mode), required);
    }
    return !required;
}
/* SouthPAN PVS signal pair of one system: the DFMC clock refers to the GPS
 * L1 C/A + L5 / Galileo E1 + E5a iono-free combination and PVS sends no
 * satellite biases, so another pair would carry an uncorrected code bias.
 * idx is the system index of both pppsig[] and sigcfg[] (0:GPS, 2:GAL). */
static int pvs_signals_ok(const prcopt_t* opt, int sys, int idx, int pppsig, mrtk_band_t b1, mrtk_band_t b2) {
    const mrtk_sigcfg_t* c = &opt->sigcfg[idx];

    if (!(opt->navsys & sys)) {
        return 1;
    }
    if (opt->sigcfg_set && c->nsig > 0) {
        return c->nsig >= 2 && c->sig[0].band == b1 && c->sig[1].band == b2;
    }
    return opt->pppsig[idx] == pppsig;
}
extern int resolve_correction(prcopt_t* opt, char* msg, size_t msgsz) {
    int m = opt->mode, inferred = opt->correction == CORR_AUTO;

    /* infer when not explicitly configured (correction omitted -> CORR_AUTO) */
    if (inferred) {
        if (m == PMODE_PPP_RTK || m == PMODE_VRS_RTK) {
            opt->correction = CORR_QZS_CLAS;
        } else if (m == PMODE_PPP_KINEMA || m == PMODE_PPP_STATIC || m == PMODE_PPP_FIXED) {
            /* igs-rts is never inferred: it shares sateph=brdc+ssrapc with
             * qzs-madoca, so the two are indistinguishable here. Require an
             * explicit `correction = "igs-rts"` to take the RTCM-SSR path. */
            opt->correction = (opt->sateph == EPHOPT_PREC) ? CORR_IGS : CORR_QZS_MADOCA;
        } else {
            opt->correction = CORR_NONE;
        }
    }

    /* no reserved sources remain: igs-rts (#138), gal-has and bds-b2b all
     * decode into nav->ssr_ch[0] and run through the SSR branch of corr_meas
     * (gal-has / bds-b2b: float PPP, no broadcast phase biases). */

    /* validity matrix (see docs/design/configuration.md) */
    switch (m) {
        case PMODE_PPP_KINEMA:
        case PMODE_PPP_STATIC:
        case PMODE_PPP_FIXED:
            if (opt->correction != CORR_IGS && opt->correction != CORR_QZS_MADOCA && opt->correction != CORR_IGS_RTS &&
                opt->correction != CORR_GAL_HAS && opt->correction != CORR_BDS_B2B &&
                opt->correction != CORR_SOUTHPAN_PVS) {
                if (msg) {
                    snprintf(msg, msgsz,
                             "invalid correction=%s for mode=%s (use igs, igs-rts, qzs-madoca, gal-has, bds-b2b or "
                             "southpan-pvs)",
                             corr_name(opt->correction), mode_name(m));
                }
                return 0;
            }
            /* a source inferred from sateph is not checked against it:
             * configurations that omit `correction` keep working as before
             * the key existed */
            if (!inferred && !sateph_ok(opt, msg, msgsz)) {
                return 0;
            }
            /* the PVS clock is the L1/L5 (E1/E5a) iono-free clock */
            if (opt->correction == CORR_SOUTHPAN_PVS && opt->nf < 2) {
                if (msg) {
                    snprintf(msg, msgsz, "correction=southpan-pvs requires two frequencies (frequency = \"l1+2\")");
                }
                return 0;
            }
            /* PVS broadcasts orbit and clock only: no phase biases, float PPP */
            if (opt->correction == CORR_SOUTHPAN_PVS && opt->modear >= ARMODE_CONT) {
                if (msg) {
                    snprintf(msg, msgsz, "correction=southpan-pvs supports float PPP only (ambiguity_resolution off)");
                }
                return 0;
            }
            if (opt->correction == CORR_SOUTHPAN_PVS &&
                (!pvs_signals_ok(opt, SYS_GPS, 0, 1, MRTK_BAND_GPS_L1, MRTK_BAND_GPS_L5) ||
                 !pvs_signals_ok(opt, SYS_GAL, 2, 0, MRTK_BAND_GAL_E1, MRTK_BAND_GAL_E5a))) {
                if (msg) {
                    snprintf(msg, msgsz,
                             "correction=southpan-pvs needs GPS L1/L5 and Galileo E1/E5a "
                             "([signals] gps = \"L1/L5\", galileo = \"E1/E5a\")");
                }
                return 0;
            }
            /* #142: integer PPP-AR for IGS precise products needs the uncombined
             * measurement model. ppp_amb_ILS resolves per-frequency ambiguity
             * states, which only exist when ionosphere=est-stec; with the
             * iono-free combination there is one ambiguity per satellite and
             * ppp_ar() is a no-op. Flag the misconfiguration rather than silently
             * returning a float-only solution. */
            if (opt->correction == CORR_IGS && opt->modear >= ARMODE_CONT && opt->ionoopt != IONOOPT_EST) {
                if (msg) {
                    snprintf(msg, msgsz,
                             "correction=igs with ambiguity_resolution requires ionosphere=est-stec (uncombined)");
                }
                return 0;
            }
            break;
        case PMODE_PPP_RTK:
        case PMODE_VRS_RTK:
            if (opt->correction != CORR_QZS_CLAS) {
                if (msg) {
                    snprintf(msg, msgsz, "invalid correction=%s for mode=%s (use qzs-clas)", corr_name(opt->correction),
                             mode_name(m));
                }
                return 0;
            }
            /* checked for an omitted `correction` too: the mode alone implies
             * qzs-clas, and ppp-rtk with brdc reports a fix that is metres off */
            if (!sateph_ok(opt, msg, msgsz)) {
                return 0;
            }
            break;
        default:
            /* single / dgps / rtk-relative / ssr2osr: no augmentation source allowed */
            if (opt->correction != CORR_NONE) {
                if (msg) {
                    snprintf(msg, msgsz, "invalid correction=%s for mode=%s (use none)", corr_name(opt->correction),
                             mode_name(m));
                }
                return 0;
            }
            break;
    }
    return 1;
}
