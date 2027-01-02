/*------------------------------------------------------------------------------
 * mrtk_rtksvr.c : real-time RTK server functions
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
#include "mrtklib/mrtk_rtksvr.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "mrtklib/mrtk_coords.h"
#include "mrtklib/mrtk_eph.h"
#include "mrtklib/mrtk_l6.h"
#include "mrtklib/mrtk_madoca.h"
#include "mrtklib/mrtk_madoca_local_corr.h"
#include "mrtklib/mrtk_mat.h"
#include "mrtklib/mrtk_nav.h"
#include "mrtklib/mrtk_obs.h"
#include "mrtklib/mrtk_opt.h"
#include "mrtklib/mrtk_peph.h"
#include "mrtklib/mrtk_ppp.h"
#include "mrtklib/mrtk_rcvraw.h"
#include "mrtklib/mrtk_rinex.h"
#include "mrtklib/mrtk_rtcm.h"
#include "mrtklib/mrtk_rtkpos.h"
#include "mrtklib/mrtk_sbas.h"
#include "mrtklib/mrtk_sol.h"
#include "mrtklib/mrtk_spp.h"
#include "mrtklib/mrtk_stream.h"
#include "mrtklib/mrtk_sys.h"
#include "mrtklib/mrtk_time.h"
#include "mrtklib/mrtk_trace.h"

/* Local constants (duplicated from rtklib.h to avoid dependency) */
#define SYS_GPS 0x01
#define SYS_GLO 0x04
#define SYS_GAL 0x08
#define SYS_QZS 0x10
#define SYS_CMP 0x20

#define R2D (180.0 / 3.1415926535897932)

#define COMMENTH "%"

/* Forward declarations for functions in rtklib (resolved at link time) */
extern void timeset(gtime_t t);

#define HALFWEEK 302400.0 /* half a GPS week (s) */

#define MIN_INT_RESET 30000 /* mininum interval of reset command (ms) */

/* write solution header to output stream ------------------------------------*/
static void writesolhead(stream_t* stream, const solopt_t* solopt) {
    uint8_t buff[1024];
    int n;

    n = outsolheads(buff, solopt);
    strwrite(stream, buff, n);
}
/* save output buffer --------------------------------------------------------*/
static void saveoutbuf(rtksvr_t* svr, uint8_t* buff, int n, int index) {
    rtksvrlock(svr);

    n = n < svr->buffsize - svr->nsb[index] ? n : svr->buffsize - svr->nsb[index];
    memcpy(svr->sbuf[index] + svr->nsb[index], buff, n);
    svr->nsb[index] += n;

    rtksvrunlock(svr);
}
/* write solution to output stream -------------------------------------------*/
static void writesol(rtksvr_t* svr, int index) {
    solopt_t solopt = solopt_default;
    uint8_t buff[MAXSOLMSG + 1];
    int i, n;

    tracet(NULL, 4, "writesol: index=%d\n", index);

    for (i = 0; i < 2; i++) {
        if (svr->solopt[i].posf == SOLF_STAT) {
            /* output solution status */
            rtksvrlock(svr);
            n = rtkoutstat(&svr->rtk, (char*)buff);
            rtksvrunlock(svr);
        } else {
            /* output solution */
            n = outsols(buff, &svr->rtk.sol, svr->rtk.rb, svr->solopt + i);
        }
        strwrite(svr->stream + i + 3, buff, n);

        /* save output buffer */
        saveoutbuf(svr, buff, n, i);

        /* output extended solution */
        n = outsolexs(buff, &svr->rtk.sol, svr->rtk.ssat, svr->solopt + i);
        strwrite(svr->stream + i + 3, buff, n);

        /* save output buffer */
        saveoutbuf(svr, buff, n, i);
    }
    /* output solution to monitor port */
    if (svr->moni) {
        n = outsols(buff, &svr->rtk.sol, svr->rtk.rb, &solopt);
        strwrite(svr->moni, buff, n);
    }
    /* save solution buffer (check nsol under the lock: readers reset it) */
    rtksvrlock(svr);
    if (svr->nsol < MAXSOLBUF) {
        svr->solbuf[svr->nsol++] = svr->rtk.sol;
    }
    rtksvrunlock(svr);
}
/* update glonass frequency channel number in raw data struct ----------------*/
static void update_glofcn(rtksvr_t* svr) {
    int i, j, sat, frq;

    for (i = 0; i < MAXPRNGLO; i++) {
        sat = satno(SYS_GLO, i + 1);

        for (j = 0, frq = -999; j < 3; j++) {
            if (svr->raw[j].nav.geph[i].sat != sat) {
                continue;
            }
            frq = svr->raw[j].nav.geph[i].frq;
        }
        if (frq < -7 || frq > 6) {
            continue;
        }

        for (j = 0; j < 3; j++) {
            if (svr->raw[j].nav.geph[i].sat == sat) {
                continue;
            }
            svr->raw[j].nav.geph[i].sat = sat;
            svr->raw[j].nav.geph[i].frq = frq;
        }
    }
}
/* update observation data ---------------------------------------------------*/
static void update_obs(rtksvr_t* svr, obs_t* obs, int index, int iobs) {
    int i, n = 0, sat, sys;

    if (iobs < MAXOBSBUF) {
        for (i = 0; i < obs->n; i++) {
            sat = obs->data[i].sat;
            sys = satsys(sat, NULL);
            if (svr->rtk.opt.exsats[sat - 1] == 1 || !(sys & svr->rtk.opt.navsys)) {
                continue;
            }
            svr->obs[index][iobs].data[n] = obs->data[i];
            svr->obs[index][iobs].data[n++].rcv = index + 1;
        }
        svr->obs[index][iobs].n = n;
        sortobs(&svr->obs[index][iobs]);
    }
    svr->nmsg[index][0]++;
}
/* update ephemeris ----------------------------------------------------------*/
static void update_eph(rtksvr_t* svr, nav_t* nav, int ephsat, int ephset, int index) {
    eph_t *eph1, *eph2, *eph3;
    geph_t *geph1, *geph2, *geph3;
    int prn;

    if (satsys(ephsat, &prn) != SYS_GLO) {
        if (!svr->navsel || svr->navsel == index + 1) {
            /* svr->nav.eph={current_set1,current_set2,prev_set1,prev_set2} */
            eph1 = nav->eph + ephsat - 1 + MAXSAT * ephset;           /* received */
            eph2 = svr->nav.eph + ephsat - 1 + MAXSAT * ephset;       /* current */
            eph3 = svr->nav.eph + ephsat - 1 + MAXSAT * (2 + ephset); /* previous */
            if (eph2->ttr.time == 0 || (eph1->iode != eph3->iode && eph1->iode != eph2->iode) ||
                (timediff(eph1->toe, eph3->toe) != 0.0 && timediff(eph1->toe, eph2->toe) != 0.0) ||
                (timediff(eph1->toc, eph3->toc) != 0.0 && timediff(eph1->toc, eph2->toc) != 0.0)) {
                *eph3 = *eph2; /* current ->previous */
                *eph2 = *eph1; /* received->current */
            }
        }
        svr->nmsg[index][1]++;
    } else {
        if (!svr->navsel || svr->navsel == index + 1) {
            geph1 = nav->geph + prn - 1;
            geph2 = svr->nav.geph + prn - 1;
            geph3 = svr->nav.geph + prn - 1 + MAXPRNGLO;
            if (geph2->tof.time == 0 || (geph1->iode != geph3->iode && geph1->iode != geph2->iode)) {
                *geph3 = *geph2;
                *geph2 = *geph1;
                update_glofcn(svr);
            }
        }
        svr->nmsg[index][6]++;
    }
}
/* update sbas message -------------------------------------------------------*/
static void update_sbs(rtksvr_t* svr, sbsmsg_t* sbsmsg, int index) {
    int i, sbssat = svr->rtk.opt.sbassatsel;

    if (sbsmsg && (sbssat == sbsmsg->prn || sbssat == 0)) {
        sbsmsg->rcv = index + 1;
        if (svr->nsbs < MAXSBSMSG) {
            svr->sbsmsg[svr->nsbs++] = *sbsmsg;
        } else {
            for (i = 0; i < MAXSBSMSG - 1; i++) {
                svr->sbsmsg[i] = svr->sbsmsg[i + 1];
            }
            svr->sbsmsg[i] = *sbsmsg;
        }
        if (sbsmsg->band == SBS_BAND_L5) {
            if (svr->rtk.opt.correction == CORR_SOUTHPAN_PVS) {
                sbsupdatepvs(sbsmsg, &svr->nav);
            }
        } else {
            sbsupdatecorr(sbsmsg, &svr->nav);
        }
    }
    svr->nmsg[index][3]++;
}
/* update ion/utc parameters -------------------------------------------------*/
static void update_ionutc(rtksvr_t* svr, nav_t* nav, int index) {
    if (svr->navsel == 0 || svr->navsel == index + 1) {
        matcpy(svr->nav.utc_gps, nav->utc_gps, 8, 1);
        matcpy(svr->nav.utc_glo, nav->utc_glo, 8, 1);
        matcpy(svr->nav.utc_gal, nav->utc_gal, 8, 1);
        matcpy(svr->nav.utc_qzs, nav->utc_qzs, 8, 1);
        matcpy(svr->nav.utc_cmp, nav->utc_cmp, 8, 1);
        matcpy(svr->nav.utc_irn, nav->utc_irn, 9, 1);
        matcpy(svr->nav.utc_sbs, nav->utc_sbs, 4, 1);
        matcpy(svr->nav.ion_gps, nav->ion_gps, 8, 1);
        matcpy(svr->nav.ion_gal, nav->ion_gal, 4, 1);
        matcpy(svr->nav.ion_qzs, nav->ion_qzs, 8, 1);
        matcpy(svr->nav.ion_cmp, nav->ion_cmp, 8, 1);
        matcpy(svr->nav.ion_irn, nav->ion_irn, 8, 1);
    }
    svr->nmsg[index][2]++;
}
/* update antenna position ---------------------------------------------------*/
static void update_antpos(rtksvr_t* svr, int index) {
    sta_t* sta;
    double pos[3], del[3] = {0}, dr[3];
    int i;

    if (svr->rtk.opt.refpos == POSOPT_RTCM && index == 1) {
        if (svr->format[1] == STRFMT_RTCM2 || svr->format[1] == STRFMT_RTCM3) {
            sta = &svr->rtcm[1].sta;
        } else {
            sta = &svr->raw[1].sta;
        }
        /* update base station position */
        for (i = 0; i < 3; i++) {
            svr->rtk.rb[i] = sta->pos[i];
        }
        /* antenna delta */
        ecef2pos(svr->rtk.rb, pos);
        if (sta->deltype) {     /* xyz */
            del[2] = -sta->hgt; /* marker = ARP - ant-height */
            enu2ecef(pos, del, dr);
            for (i = 0; i < 3; i++) {
                svr->rtk.rb[i] += sta->del[i] + dr[i];
            }
        } else { /* enu */
            enu2ecef(pos, sta->del, dr);
            for (i = 0; i < 3; i++) {
                svr->rtk.rb[i] += dr[i];
            }
        }
    }
    svr->nmsg[index][4]++;
}
/* update ssr corrections ----------------------------------------------------*/
static void update_ssr(rtksvr_t* svr, int index) {
    int i, sys, prn, iode;
    int ephset = 0; /* augmentation target is Galileo I/NAV ref [1] */

    for (i = 0; i < MAXSAT; i++) {
        if (!svr->rtcm[index].ssr[i].update) {
            continue;
        }

        /* check consistency between iods of orbit and clock */
        if (svr->rtcm[index].ssr[i].iod[0] != svr->rtcm[index].ssr[i].iod[1]) {
            continue;
        }
        svr->rtcm[index].ssr[i].update = 0;

        iode = svr->rtcm[index].ssr[i].iode;
        sys = satsys(i + 1, &prn);

        /* check corresponding ephemeris exists */
        if (sys == SYS_GPS || sys == SYS_GAL || sys == SYS_QZS) {
            if (svr->nav.eph[i + MAXSAT * ephset].iode != iode &&
                svr->nav.eph[i + MAXSAT * (2 + ephset)].iode != iode) {
                continue;
            }
        } else if (sys == SYS_GLO) {
            if (svr->nav.geph[prn - 1].iode != iode && svr->nav.geph[prn - 1 + MAXPRNGLO].iode != iode) {
                continue;
            }
        }
        svr->nav.ssr_ch[0][i] = svr->rtcm[index].ssr[i];
    }
    svr->nmsg[index][7]++;
}
/* update stat corrections ---------------------------------------------------*/
static void update_stat(rtksvr_t* svr, int index) {
    int stano;
    char staname[8];
    stat_t* stat = &svr->nav.stat;
    sstat_t* sstat = &svr->sstat;

    /* update stat corrections */
    sprintf(staname, "sta%d", index);
    stano = getstano(stat, staname);

    stat->time[stano] = sstat->time;
    memcpy(&stat->sion[stano], &sstat->sion, sizeof(ion_t) * MAXSAT);
    memcpy(&stat->strp[stano], &sstat->strp, sizeof(trp_t));

    svr->nmsg[index][10]++;
}
/* update local corrections ---------------------------------------------------*/
static void update_lcl(rtksvr_t* svr, int index) {
    if (block2stat(&svr->rtcm[index], &svr->nav.stat) == 0) {
        return;
    }

    svr->nmsg[index][11]++;
}
/* SSR ownership of nav.ssr_ch[0] ---------------------------------------------
 * In CLAS/PPP-RTK mode the CLAS decoder owns nav->ssr_ch[0]: MADOCA-PPP SSR
 * must not overwrite the CLAS biases, whether it comes from a mixed UBX/SBF
 * L6D+L6E stream (code 15) or a raw L6E stream (STRFMT_L6E, code 10). In
 * PPP/MADOCA mode svr->clas is NULL and MADOCA SSR is applied like any other
 * ssr_ch[0] source; RTCM3 SSR (code 10) is applied in every mode except
 * Galileo HAS, PPP-B2b and SouthPAN PVS (#464): their own decoders own
 * ssr_ch[0], and corr_meas() applies the biases of that source, so a MADOCA /
 * RTCM3 entry there would silently replace the corrections of some satellites.
 * The UBX / SBF L6 decoders return code 15 for any MADOCA L6E frame, whatever
 * the correction source.
 *-----------------------------------------------------------------------------*/
extern int rtksvr_ssr_applicable(const rtksvr_t* svr, int index, int ret) {
    int corr = svr->rtk.opt.correction;

    if (corr == CORR_GAL_HAS || corr == CORR_BDS_B2B || corr == CORR_SOUTHPAN_PVS) {
        return 0;
    }
    if (!svr->clas) {
        return 1;
    }
    if (ret == 15) {
        return 0;
    }
    return !(ret == 10 && svr->format[index] == STRFMT_L6E);
}
/* report MADOCA-PPP SSR arriving in more than one stream ----------------------
 * Each stream decodes on its own and all are applied, so a satellite has the
 * correction that came last, which may alternate between generation facilities.
 * Reported once per server start. tow0 is set with the first mask of a stream.
 *-----------------------------------------------------------------------------*/
static void check_mcssr_multi(rtksvr_t* svr, int index) {
    int i;

    if (svr->mcssr_multi || svr->rtcm[index].mcssr.tow0 < 0) {
        return;
    }
    for (i = 0; i < 3; i++) {
        if (i != index && svr->rtcm[i].mcssr.tow0 >= 0) {
            svr->mcssr_multi = 1;
            tracet(NULL, 2, "MADOCA-PPP SSR in streams %d (prn=%d) and %d (prn=%d): the later one is used\n", i + 1,
                   svr->rtcm[i].mcssr.prn, index + 1, svr->rtcm[index].mcssr.prn);
            return;
        }
    }
}
/* update rtk server struct --------------------------------------------------*/
static void update_svr(rtksvr_t* svr, int ret, obs_t* obs, nav_t* nav, int ephsat, int ephset, sbsmsg_t* sbsmsg,
                       int index, int iobs) {
    tracet(NULL, 4, "updatesvr: ret=%d ephsat=%d ephset=%d index=%d\n", ret, ephsat, ephset, index);

    if (ret == 1) { /* observation data */
        update_obs(svr, obs, index, iobs);
    } else if (ret == 2) { /* ephemeris */
        update_eph(svr, nav, ephsat, ephset, index);
    } else if (ret == 3) { /* sbas message */
        update_sbs(svr, sbsmsg, index);
    } else if (ret == 9) { /* ion/utc parameters */
        update_ionutc(svr, nav, index);
    } else if (ret == 5) { /* antenna position */
        update_antpos(svr, index);
    } else if (ret == 7) { /* dgps correction */
        svr->nmsg[index][5]++;
    } else if (ret == 10 || ret == 15) { /* ssr message / MADOCA L6E SSR (raw SBF/UBX) */
        if (rtksvr_ssr_applicable(svr, index, ret)) {
            check_mcssr_multi(svr, index);
            update_ssr(svr, index);
        }
    } else if (ret == 17) { /* QZNMA L6 frame (UBX/SBF): no consumer until CMA (#353) */
        svr->nmsg[index][8]++;
    } else if (ret == 11) { /* stat message */
        update_stat(svr, index);
    } else if (ret == 12) { /* local message */
        update_lcl(svr, index);
    } else if (ret == -1) { /* error */
        svr->nmsg[index][9]++;
    }
}
/* current rover observation time ----------------------------------------------
 * The rover decodes into rtcm[0] (RTCM2/3) or raw[0] (receiver-raw formats).
 * rtksvrstart() sets both to the start time (file tag time, else wall clock)
 * and only the decoding one advances. With raw[0] read for an RTCM3 rover, the
 * CLAS L6 rate limit held L6 against the start time once it ran 60 s ahead
 * (#365); the demux re-lock timeout never fired (#205). The clock is chosen by
 * format, not as the fresher one: a raw rover replaying older data over TCP has
 * a wall-clock rtcm[0] ahead of its data, which the fresher-of rule would keep
 * picking (week anchored from the wall clock, demux clock frozen). */
static gtime_t rover_time(const rtksvr_t* svr) {
    if (svr->format[0] == STRFMT_RTCM2 || svr->format[0] == STRFMT_RTCM3) {
        return svr->rtcm[0].time;
    }
    return svr->raw[0].time;
}
/* receiver formats that deliver QZSS L6 frames in a container: input_raw()
 * returns 10 / 16 for a CLAS / MADOCA-PPP iono frame left in rtcm->buff, to be
 * redirected to the service decoder, not for decoded SSR */
static int l6_container(int format) {
    return format == STRFMT_UBX || format == STRFMT_SEPT || format == STRFMT_DGS || format == STRFMT_QGC;
}
/* GPS week of the MADOCA-PPP decoders -------------------------------------------
 * L6E and L6D give the time of week only. The decoders of all streams take the
 * week from the rover: a correction stream may have no time of its own (L6E
 * format, UBX). Before the first observation that is the start time, which is
 * the wall clock for a network or serial input. A decoder further than half a
 * week from the rover, where it cannot recover by itself, is moved to the rover
 * time (archived data over TCP, a receiver host without a valid clock). An RTCM3
 * rover has no week either: there the start time decides (mrtk run -rst).
 *-----------------------------------------------------------------------------*/
static void set_madoca_week(rtksvr_t* svr) {
    gtime_t t = rover_time(svr);
    mdcl6d_t* mdc;
    int i, j;

    if (t.time == 0) {
        return;
    }
    for (i = 0; i < 3; i++) {
        if (!svr->mcssr_init) {
            init_mcssr(svr->rtcm + i, t);
        } else if (fabs(timediff(t, svr->rtcm[i].mcssr.gt)) > HALFWEEK) {
            tracet(NULL, 3, "MADOCA-PPP L6E week from the rover time: stream=%d %s\n", i + 1, time_str(t, 0));
            svr->rtcm[i].mcssr.gt = t;
        }
    }
    svr->mcssr_init = 1;

    for (i = 0; svr->mdciono && i < 3 * MIONO_MAX_PRN; i++) {
        mdc = svr->mdciono + i;
        if (mdc->time.time == 0) {
            init_miono(mdc, t);
            mdc->time = t;
            strncpy(mdc->opt, svr->rtk.opt.pppopt, sizeof(mdc->opt) - 1);
            mdc->opt[sizeof(mdc->opt) - 1] = '\0'; /* guarantee NUL termination */
        }
        for (j = 0; j < MIONO_MAX_PRN; j++) {
            if (fabs(timediff(t, mdc->st[j].gt)) > HALFWEEK) {
                mdc->st[j].gt = t;
            }
        }
    }
}
/* decode receiver raw/rtcm data ---------------------------------------------*/
static int decoderaw(rtksvr_t* svr, int index) {
    obs_t* obs = {0};
    nav_t* nav = {0};
    sbsmsg_t* sbsmsg = NULL;
    int i, ret = 0, ephsat = 0, ephset = 0, fobs = 0;
    static char buff[3][4096];
    static int nbyte[3] = {0};

    tracet(NULL, 4, "decoderaw: index=%d\n", index);

    rtksvrlock(svr);

    set_madoca_week(svr);

    for (i = 0; i < svr->nb[index]; i++) {
        /* input rtcm/receiver raw data from stream */
        if (svr->format[index] == STRFMT_RTCM2) {
            ret = input_rtcm2(svr->rtcm + index, svr->buff[index][i]);
            obs = &svr->rtcm[index].obs;
            nav = &svr->rtcm[index].nav;
            ephsat = svr->rtcm[index].ephsat;
            ephset = svr->rtcm[index].ephset;
        } else if (svr->format[index] == STRFMT_RTCM3) {
            ret = input_rtcm3(svr->rtcm + index, svr->buff[index][i]);
            obs = &svr->rtcm[index].obs;
            nav = &svr->rtcm[index].nav;
            ephsat = svr->rtcm[index].ephsat;
            ephset = svr->rtcm[index].ephset;
        } else if (svr->format[index] == STRFMT_L6E) {
            ret = input_qzssl6e(svr->rtcm + index, svr->buff[index][i]);
        } else if (svr->format[index] == STRFMT_CLAS) {
            if (svr->clas) {
                int ch = (index == 1) ? 1 : 0; /* index 1 (inpstr2)→ch1, index 2 (inpstr3)→ch0 */

                /* rate-limit: stop processing L6 when it runs too
                 * far ahead of observation time.  This prevents the
                 * bank ring buffer from overwriting corrections that
                 * the positioning engine still needs.  The 60-second
                 * margin accommodates the initial time offset between
                 * obs and L6 data while keeping corrections within
                 * the trop age limit (120 s). */
                {
                    gtime_t l6t = svr->clas->l6buf[ch].time;
                    gtime_t obst = rover_time(svr);
                    if (l6t.time > 0 && obst.time > 0 && timediff(l6t, obst) > 60.0) {
                        /* shift unconsumed bytes to start of buffer */
                        int remain = svr->nb[index] - i;
                        if (remain > 0) {
                            memmove(svr->buff[index], svr->buff[index] + i, remain);
                        }
                        svr->nb[index] = remain;
                        break;
                    }
                }

                /* initialize GPS week reference from obs time (once) */
                if (!clas_week_ref_isset(svr->clas)) {
                    gtime_t t = rover_time(svr);
                    if (t.time > 0) {
                        int week;
                        time2gpst(t, &week);
                        clas_set_week_ref(svr->clas, week);
                    }
                }
                clas_input_cssr(svr->clas, svr->buff[index][i], ch);
                ret = clas_decode_msg(svr->clas, ch);
                if (ret == 10) {
                    int net = svr->clas->grid[ch].network;
                    if (net > 0) {
                        int rc =
                            clas_bank_get_close(svr->clas, svr->clas->l6buf[ch].time, net, ch, &svr->clas->current[ch]);
                        if (rc == 0) {
                            clas_update_global(&svr->nav, &svr->clas->current[ch], ch);
                            clas_check_grid_status(svr->clas, &svr->clas->current[ch], ch);
                        }
                    } else if (svr->clas->bank[ch] && svr->clas->bank[ch]->use) {
                        /* bootstrap: scan all networks until grid resolved */
                        clas_corr_t* tmp = (clas_corr_t*)calloc(1, sizeof(clas_corr_t));
                        if (tmp) {
                            int net2, nfound = 0;
                            for (net2 = 1; net2 < CLAS_MAX_NETWORK; net2++) {
                                if (clas_bank_get_close(svr->clas, svr->clas->l6buf[ch].time, net2, ch, tmp) == 0) {
                                    nfound++;
                                    clas_check_grid_status(svr->clas, tmp, ch);
                                    clas_update_global(&svr->nav, tmp, ch);
                                }
                            }
                            free(tmp);
                        }
                    }
                }
            }
        } else if (svr->format[index] == STRFMT_STAT) {
            /* decode stat */
            ret = input_stat(&svr->sstat, svr->buff[index][i], buff[index], &nbyte[index]);
        } else {
            ret = input_raw(svr->raw + index, svr->rtcm + index, svr->format[index], svr->buff[index][i]);
            obs = &svr->raw[index].obs;
            nav = &svr->raw[index].nav;
            ephsat = svr->raw[index].ephsat;
            ephset = svr->raw[index].ephset;
            sbsmsg = &svr->raw[index].sbsmsg;
        }
#if 0 /* record for receiving tick for debug */
        if (ret==1) {
            trace(NULL,0,"%d %10d T=%s NS=%2d\n",index,tickget(),
                  time_str(obs->data[0].time,0),obs->n);
        }
#endif
        /* update rtk server (skip update_ssr for UBX/SBF/DGS/QGC L6 frame-ready
         * codes: ret=10 means "CLAS L6 frame ready for redirect" and ret=16
         * means "MADOCA-PPP iono L6 frame ready", neither is a decoded SSR) */
        if (ret > 0 && !((ret == 10 || ret == 16) && l6_container(svr->format[index]))) {
            update_svr(svr, ret, obs, nav, ephsat, ephset, sbsmsg, index, fobs);
        }
        /* redirect a CLAS L6 frame to the CLAS decoder (UBX/SBF/DGS → CLAS
         * path). Raw L6D byte streams use STRFMT_CLAS above; STRFMT_L6E carries
         * MADOCA-PPP only (CLAS is broadcast on L6D only). */
        if (svr->clas && ret == 10 && l6_container(svr->format[index])) {
            int k, ch, cret, max_cret = 0;

            /* UBX/SBF: a multi-channel L6 receiver (e.g. u-blox D9C, 2ch)
             * interleaves L6D frames from several QZS PRNs in one stream.
             * Route each frame to a CLAS channel keyed by transmit pattern,
             * keeping each channel locked to a single active PRN so subframe
             * assembly stays coherent across a satellite handover (#197).
             * ch<0 means the frame is from a non-active PRN — drop it so the
             * locked channel's subframe stream is not corrupted by mixing. */
            l6_header_t hdr;
            l6_parse_header(svr->rtcm[index].buff, &hdr);
            /* rover time drives the demux re-lock timeout: with a clock that
             * does not advance, a set satellite's stale lock is never
             * released (#205) */
            ch = clas_route_l6frame(svr->clas, &hdr, svr->raw[index].l6tag, svr->rtk.opt.l6mrg, rover_time(svr));
            if (ch < 0) {
                continue;
            }

            trace(NULL, 3, "L6 redirect: fmt=%d ch=%d prn=%d index=%d\n", svr->format[index], ch,
                  svr->rtcm[index].buff[4], index);
            /* initialize week_ref from obs time (once) */
            if (!clas_week_ref_isset(svr->clas)) {
                gtime_t t = rover_time(svr);
                if (t.time > 0) {
                    int week;
                    time2gpst(t, &week);
                    clas_set_week_ref(svr->clas, week);
                    trace(NULL, 2, "L6 redirect: week_ref initialized to %d\n", week);
                }
            }
            /* feed 250-byte L6 frame from rtcm->buff to CLAS decoder */
            clas_set_l6tag(svr->clas, ch, svr->raw[index].l6tag);
            for (k = 0; k < 250; k++) {
                clas_input_cssr(svr->clas, svr->rtcm[index].buff[k], ch);
                cret = clas_decode_msg(svr->clas, ch);
                if (cret > max_cret) {
                    max_cret = cret;
                }
                if (cret == 10) {
                    trace(NULL, 2, "L6 CSSR epoch: ch=%d k=%d\n", ch, k);
                    int net = svr->clas->grid[ch].network;
                    if (net > 0) {
                        if (clas_bank_get_close(svr->clas, svr->clas->l6buf[ch].time, net, ch,
                                                &svr->clas->current[ch]) == 0) {
                            clas_update_global(&svr->nav, &svr->clas->current[ch], ch);
                            clas_check_grid_status(svr->clas, &svr->clas->current[ch], ch);
                        }
                    } else if (svr->clas->bank[ch] && svr->clas->bank[ch]->use) {
                        clas_corr_t* tmp = (clas_corr_t*)calloc(1, sizeof(clas_corr_t));
                        if (tmp) {
                            int net2;
                            for (net2 = 1; net2 < CLAS_MAX_NETWORK; net2++) {
                                if (clas_bank_get_close(svr->clas, svr->clas->l6buf[ch].time, net2, ch, tmp) == 0) {
                                    clas_check_grid_status(svr->clas, tmp, ch);
                                    clas_update_global(&svr->nav, tmp, ch);
                                }
                            }
                            free(tmp);
                        }
                    }
                }
            }
            if (max_cret > 0) {
                trace(NULL, 2, "L6 redirect: max_cret=%d ch=%d nframe=%d havebit=%d nbit=%d\n", max_cret, ch,
                      svr->clas->l6buf[ch].nframe, svr->clas->l6buf[ch].havebit, svr->clas->l6buf[ch].nbit);
            }
        }
        /* route an L6D MADOCA-PPP ionospheric frame (SBF/UBX, ret==16) to the
         * iono decoder of the stream and PRN; on a completed message copy the
         * decoded region into nav.pppiono (region rid), exactly as
         * update_qzssl6d() does in mrtk_postpos.c. The PRN slot comes from the L6 PRN table
         * (PRN 200/201); the L6 header PRN is at frame byte 4. */
        if (svr->mdciono && ret == 16 && l6_container(svr->format[index])) {
            int prn = svr->rtcm[index].buff[4];
            const l6_prn_info_t* info = l6_prn_info(prn);
            int j = info ? info->iono_slot : -1;
            if (j >= 0) {
                int k, a, s;
                set_madoca_week(svr);            /* the rover time may have moved since the start of the buffer */
                if (svr->mdciono[0].time.time) { /* feed only once the week is anchored */
                    mdcl6d_t* mdc = svr->mdciono + index * MIONO_MAX_PRN + j;
                    mdc->ftag = svr->raw[index].l6tag;
                    for (k = 0; k < 250; k++) {
                        if (input_qzssl6d(mdc, svr->rtcm[index].buff[k]) == 10 && mdc->re.rvalid) {
                            int rid = mdc->rid;
                            pppiono_set_region(svr->nav.pppiono, rid, &mdc->re);
                            mdc->re.rvalid = 0;
                            for (a = 0; a < MIONO_MAX_ANUM; a++) {
                                mdc->re.area[a].avalid = 0;
                                for (s = 0; s < MAXSAT; s++) {
                                    mdc->re.area[a].sat[s].t0.time = 0;
                                }
                            }
                            trace(NULL, 3, "L6D iono: prn=%d rid=%d index=%d\n", prn, rid, index);
                        }
                    }
                }
            }
        }
        /* route a staged Galileo HAS page (any SBF stream slot) to the HAS
         * decoder; on a completed MT1 (ret==10) copy corrections into the SSR
         * channel with the same gating as mrtk_postpos.c update_gal_has(). */
        if (svr->has && ret == 13) {
            gtime_t htime = svr->raw[index].has_time;
            int hret = has_input_page(svr->has, svr->raw[index].has_prn, svr->raw[index].has_page, htime);
            if (hret == 10) {
                int k;
                for (k = 0; k < MAXSAT; k++) {
                    if (!svr->has->ssr[k].update || svr->has->ssr[k].iod[0] != svr->has->ssr[k].iod[1] ||
                        timediff(htime, svr->has->ssr[k].t0[0]) < -1E-3) {
                        continue;
                    }
                    svr->nav.ssr_ch[0][k] = svr->has->ssr[k];
                    svr->has->ssr[k].update = 0;
                }
                trace(NULL, 2, "HAS MT1 decoded: prn=%d index=%d\n", svr->raw[index].has_prn, index);
            }
        }
        /* a HAS message the receiver recovered itself (QGC-RAW-HASE6, ret 18)
         * skips the page collection; same gating as a completed page set */
        if (svr->has && ret == 18) {
            gtime_t htime = svr->raw[index].has_time;
            const uint8_t* msg;
            int nmsg;

            if ((msg = qgc_has_msg(svr->raw + index, &nmsg)) &&
                has_input_msg(svr->has, svr->raw[index].has_prn, msg, nmsg, htime) == 10) {
                int k;
                for (k = 0; k < MAXSAT; k++) {
                    if (!svr->has->ssr[k].update || svr->has->ssr[k].iod[0] != svr->has->ssr[k].iod[1] ||
                        timediff(htime, svr->has->ssr[k].t0[0]) < -1E-3) {
                        continue;
                    }
                    svr->nav.ssr_ch[0][k] = svr->has->ssr[k];
                    svr->has->ssr[k].update = 0;
                }
                trace(NULL, 2, "HAS MT1 decoded (receiver-recovered): prn=%d index=%d\n", svr->raw[index].has_prn,
                      index);
            }
        }
        /* route a staged BeiDou PPP-B2b message (any SBF stream slot) to the
         * B2b decoder; on updated corrections (ret==10) copy into the SSR
         * channel with the same IOD/time gating as mrtk_postpos.c
         * update_bds_b2b(). */
        if (svr->b2b && ret == 14) {
            gtime_t btime = svr->raw[index].b2b_time;
            int bret = b2b_input_msg(svr->b2b, svr->raw[index].b2b_prn, svr->raw[index].b2b_msg, btime);
            if (bret == 10) {
                int k;
                for (k = 0; k < MAXSAT; k++) {
                    if (!svr->b2b->ssr[k].update || svr->b2b->ssr[k].iod[0] != svr->b2b->ssr[k].iod[1] ||
                        timediff(btime, svr->b2b->ssr[k].t0[0]) < -1E-3) {
                        continue;
                    }
                    svr->nav.ssr_ch[0][k] = svr->b2b->ssr[k];
                    svr->b2b->ssr[k].update = 0;
                }
                trace(NULL, 2, "PPP-B2b corrections decoded: prn=%d index=%d\n", svr->raw[index].b2b_prn, index);
            }
        }
        /* observation data received */
        if (ret == 1) {
            if (fobs < MAXOBSBUF) {
                fobs++;
            } else {
                svr->prcout++;
            }
        }
    }
    svr->nb[index] = 0;

    rtksvrunlock(svr);

    return fobs;
}
/* decode download file ------------------------------------------------------*/
static void decodefile(rtksvr_t* svr, int index) {
    nav_t* nav;
    char file[1024];
    int nb;

    tracet(NULL, 4, "decodefile: index=%d\n", index);

    rtksvrlock(svr);

    /* check file path completed */
    if ((nb = svr->nb[index]) <= 2 || svr->buff[index][nb - 2] != '\r' || svr->buff[index][nb - 1] != '\n') {
        rtksvrunlock(svr);
        return;
    }
    strncpy(file, (char*)svr->buff[index], nb - 2);
    file[nb - 2] = '\0';
    svr->nb[index] = 0;

    rtksvrunlock(svr);

    /* heap-allocate nav_t (too large for thread stack with ssr_ch[2][MAXSAT]) */
    if (!(nav = (nav_t*)calloc(1, sizeof(nav_t)))) {
        tracet(NULL, 1, "decodefile: nav_t alloc error\n");
        return;
    }

    if (svr->format[index] == STRFMT_SP3) { /* precise ephemeris */

        /* read sp3 precise ephemeris */
        readsp3(file, nav, 0);
        if (nav->ne <= 0) {
            tracet(NULL, 1, "sp3 file read error: %s\n", file);
            free(nav);
            return;
        }
        /* update precise ephemeris */
        rtksvrlock(svr);

        if (svr->nav.peph) {
            free(svr->nav.peph);
        }
        svr->nav.ne = svr->nav.nemax = nav->ne;
        svr->nav.peph = nav->peph;
        svr->ftime[index] = utc2gpst(timeget());
        strcpy(svr->files[index], file);

        rtksvrunlock(svr);
    } else if (svr->format[index] == STRFMT_RNXCLK) { /* precise clock */

        /* read rinex clock */
        if (readrnxc(file, nav) <= 0) {
            tracet(NULL, 1, "rinex clock file read error: %s\n", file);
            free(nav);
            return;
        }
        /* update precise clock */
        rtksvrlock(svr);

        if (svr->nav.pclk) {
            free(svr->nav.pclk);
        }
        svr->nav.nc = svr->nav.ncmax = nav->nc;
        svr->nav.pclk = nav->pclk;
        svr->ftime[index] = utc2gpst(timeget());
        strcpy(svr->files[index], file);

        rtksvrunlock(svr);
    }
    free(nav);
}

/* periodic command ----------------------------------------------------------*/
static void periodic_cmd(int cycle, const char* cmd, stream_t* stream) {
    const char *p = cmd, *q;
    char msg[1024], *r;
    int n, period;

    for (p = cmd;; p = q + 1) {
        for (q = p;; q++) {
            if (*q == '\r' || *q == '\n' || *q == '\0') {
                break;
            }
        }
        n = (int)(q - p);
        strncpy(msg, p, n);
        msg[n] = '\0';

        period = 0;
        if ((r = strrchr(msg, '#'))) {
            sscanf(r, "# %d", &period);
            *r = '\0';
            while (*--r == ' ') {
                *r = '\0'; /* delete tail spaces */
            }
        }
        if (period <= 0) {
            period = 1000;
        }
        if (*msg && cycle % period == 0) {
            strsendcmd(stream, msg);
        }
        if (!*q) {
            break;
        }
    }
}
/* baseline length -----------------------------------------------------------*/
static double baseline_len(const rtk_t* rtk) {
    double dr[3];
    int i;

    if (norm(rtk->sol.rr, 3) <= 0.0 || norm(rtk->rb, 3) <= 0.0) {
        return 0.0;
    }

    for (i = 0; i < 3; i++) {
        dr[i] = rtk->sol.rr[i] - rtk->rb[i];
    }
    return norm(dr, 3) * 0.001; /* (km) */
}
/* send nmea request to base/nrtk input stream -------------------------------*/
static void send_nmea(rtksvr_t* svr, uint32_t* tickreset) {
    sol_t sol_nmea = {{0}};
    double vel, bl;
    uint32_t tick = tickget();
    int i;

    if (svr->stream[1].state != 1) {
        return;
    }

    if (svr->nmeareq == 1) { /* lat-lon-hgt mode */
        sol_nmea.stat = SOLQ_SINGLE;
        sol_nmea.time = utc2gpst(timeget());
        matcpy(sol_nmea.rr, svr->nmeapos, 3, 1);
        strsendnmea(svr->stream + 1, &sol_nmea);
    } else if (svr->nmeareq == 2) { /* single-solution mode */
        if (norm(svr->rtk.sol.rr, 3) <= 0.0) {
            return;
        }
        sol_nmea.stat = SOLQ_SINGLE;
        sol_nmea.time = utc2gpst(timeget());
        matcpy(sol_nmea.rr, svr->rtk.sol.rr, 3, 1);
        strsendnmea(svr->stream + 1, &sol_nmea);
    } else if (svr->nmeareq == 3) { /* reset-and-single-sol mode */

        /* send reset command if baseline over threshold */
        bl = baseline_len(&svr->rtk);
        if (bl >= svr->bl_reset && (int)(tick - *tickreset) > MIN_INT_RESET) {
            strsendcmd(svr->stream + 1, svr->cmd_reset);

            tracet(NULL, 2, "send reset: bl=%.3f rr=%.3f %.3f %.3f rb=%.3f %.3f %.3f\n", bl, svr->rtk.sol.rr[0],
                   svr->rtk.sol.rr[1], svr->rtk.sol.rr[2], svr->rtk.rb[0], svr->rtk.rb[1], svr->rtk.rb[2]);
            *tickreset = tick;
        }
        if (norm(svr->rtk.sol.rr, 3) <= 0.0) {
            return;
        }
        sol_nmea.stat = SOLQ_SINGLE;
        sol_nmea.time = utc2gpst(timeget());
        matcpy(sol_nmea.rr, svr->rtk.sol.rr, 3, 1);

        /* set predicted position if velocity > 36km/h */
        if ((vel = norm(svr->rtk.sol.rr + 3, 3)) > 10.0) {
            for (i = 0; i < 3; i++) {
                sol_nmea.rr[i] += svr->rtk.sol.rr[i + 3] / vel * svr->bl_reset * 0.8;
            }
        }
        strsendnmea(svr->stream + 1, &sol_nmea);

        tracet(NULL, 3, "send nmea: rr=%.3f %.3f %.3f\n", sol_nmea.rr[0], sol_nmea.rr[1], sol_nmea.rr[2]);
    }
}
/* free run resources, preserving diagnostics for streams not opened --------*/
static void rtksvrcleanup(rtksvr_t* svr, int nstream) {
    int i;

    for (i = 0; i < nstream; i++) {
        strclose(svr->stream + i);
    }
    /* reset buffer counters under the lock before freeing buffers */
    rtksvrlock(svr);
    for (i = 0; i < 3; i++) {
        svr->nb[i] = svr->npb[i] = 0;
    }
    for (i = 0; i < 2; i++) {
        svr->nsb[i] = 0;
    }
    rtksvrunlock(svr);
    for (i = 0; i < 3; i++) {
        free(svr->buff[i]);
        svr->buff[i] = NULL;
        free(svr->pbuf[i]);
        svr->pbuf[i] = NULL;
        free_raw(svr->raw + i);
        free_rtcm(svr->rtcm + i);
    }
    for (i = 0; i < 2; i++) {
        free(svr->sbuf[i]);
        svr->sbuf[i] = NULL;
    }
    free(svr->obsdata);
    svr->obsdata = NULL;
}
/* read server state under the server lock ----------------------------------*/
static int rtksvrstate(rtksvr_t* svr) {
    int state;

    rtksvrlock(svr);
    state = svr->state;
    rtksvrunlock(svr);
    return state;
}
/* rtk server thread ---------------------------------------------------------*/
static void* rtksvrthread(void* arg) {
    rtksvr_t* svr = (rtksvr_t*)arg;
    mrtk_ctx_t* ctx = svr->ctx;
    obs_t obs;
    sol_t sol = {{0}};
    double tt;
    uint32_t tick, ticknmea, tick1hz, tickreset;
    uint8_t *p, *q;
    char msg[128];
    int i, j, n, fobs[3] = {0}, cycle, cputime, outage;

    tracet(ctx, 3, "rtksvrthread:\n");

    obs.data = svr->obsdata;
    rtksvrlock(svr);
    tick = svr->tick;
    rtksvrunlock(svr);
    ticknmea = tick1hz = tick - 1000;
    tickreset = tick - MIN_INT_RESET;

    for (cycle = 0; rtksvrstate(svr); cycle++) {
        tick = tickget();
        for (i = 0; i < 3; i++) {
            p = svr->buff[i] + svr->nb[i];
            q = svr->buff[i] + svr->buffsize;

            /* read receiver raw/rtcm data from input stream */
            if ((n = strread(svr->stream + i, p, q - p)) <= 0) {
                continue;
            }
            /* write receiver raw/rtcm data to log stream */
            strwrite(svr->stream + i + 5, p, n);

            /* count input bytes (read by other threads) and save peek buffer */
            rtksvrlock(svr);
            svr->nb[i] += n;
            n = n < svr->buffsize - svr->npb[i] ? n : svr->buffsize - svr->npb[i];
            memcpy(svr->pbuf[i] + svr->npb[i], p, n);
            svr->npb[i] += n;
            rtksvrunlock(svr);
        }
        for (i = 0; i < 3; i++) {
            if (svr->format[i] == STRFMT_SP3 || svr->format[i] == STRFMT_RNXCLK) {
                /* decode download file */
                decodefile(svr, i);
            } else {
                /* decode receiver raw/rtcm data */
                fobs[i] = decoderaw(svr, i);
            }
        }
        /* averaging single base pos */
        if (fobs[1] > 0 && svr->rtk.opt.refpos == POSOPT_SINGLE) {
            int ave =
                (svr->rtk.opt.maxaveep <= 0 || svr->nave < svr->rtk.opt.maxaveep) &&
                pntpos(ctx, svr->obs[1][0].data, svr->obs[1][0].n, &svr->nav, &svr->rtk.opt, &sol, NULL, NULL, msg);

            /* update the average (read by other threads) */
            rtksvrlock(svr);
            if (ave) {
                svr->nave++;
                for (i = 0; i < 3; i++) {
                    svr->rb_ave[i] += (sol.rr[i] - svr->rb_ave[i]) / svr->nave;
                }
            }
            for (i = 0; i < 3; i++) {
                svr->rtk.opt.rb[i] = svr->rb_ave[i];
            }
            rtksvrunlock(svr);
        }
        outage = 0;
        for (i = 0; i < fobs[0]; i++) { /* for each rover observation data */
            /* An empty rover epoch (e.g. SBF MeasEpoch with no satellites during
             * a signal blockage) has nothing to position: rtkpos() would read
             * obs[0] beyond the epoch and the solution would be written again
             * under the previous epoch's time (#382). postpos skips n == 0 too. */
            if (svr->obs[0][i].n <= 0) {
                continue;
            }
            obs.n = 0;
            for (j = 0; j < svr->obs[0][i].n && obs.n < MAXOBS * 2; j++) {
                obs.data[obs.n++] = svr->obs[0][i].data[j];
            }
            for (j = 0; j < svr->obs[1][0].n && obs.n < MAXOBS * 2; j++) {
                obs.data[obs.n++] = svr->obs[1][0].data[j];
            }
            /* rtk positioning */
            rtksvrlock(svr);
            rtkpos(ctx, &svr->rtk, obs.data, obs.n, &svr->nav);
            {
                int ii;
                for (ii = 0; ii < 6; ii++) {
                    svr->rtk.prev_qr[ii] = svr->rtk.sol.qr[ii];
                }
            }
            rtksvrunlock(svr);

            if (svr->rtk.sol.stat != SOLQ_NONE) {
                /* adjust current time */
                tt = (int)(tickget() - tick) / 1000.0 + DTTOL;
                timeset(gpst2utc(timeadd(svr->rtk.sol.time, tt)));

                /* write solution */
                writesol(svr, i);
            }
            /* if cpu overload, inclement obs outage counter and break */
            if ((int)(tickget() - tick) >= svr->cycle) {
                outage += fobs[0] - i - 1;
            }
        }
        /* send null solution if no solution (1hz) */
        if (svr->rtk.sol.stat == SOLQ_NONE && (int)(tick - tick1hz) >= 1000) {
            writesol(svr, 0);
            tick1hz = tick;
        }
        /* write periodic command to input stream */
        for (i = 0; i < 3; i++) {
            periodic_cmd(cycle * svr->cycle, svr->cmds_periodic[i], svr->stream + i);
        }
        /* send nmea request to base/nrtk input stream */
        if (svr->nmeacycle > 0 && (int)(tick - ticknmea) >= svr->nmeacycle) {
            send_nmea(svr, &tickreset);
            ticknmea = tick;
        }
        /* update cycle counters (read by other threads) */
        rtksvrlock(svr);
        cputime = (int)(tickget() - tick);
        svr->prcout += outage;
        if (cputime > 0) {
            svr->cputime = cputime;
        }
        rtksvrunlock(svr);

        /* sleep until next cycle */
        sleepms(svr->cycle - cputime);
    }
    rtksvrcleanup(svr, MAXSTRRTK);
    return 0;
}
/* initialize rtk server whose memory is all zero -------------------------------
 * The embedded nav_t, raw_t and rtcm_t (about 50 MB together) are not cleared
 * here: init_raw() and init_rtcm() set only part of them and rely on the rest
 * being zero, which the callers guarantee. A fresh calloc() block is left
 * unwritten, so the pages a run never uses do not become resident (#698).
 *-----------------------------------------------------------------------------*/
static int svrinit(rtksvr_t* svr) {
    gtime_t time0 = {0};
    sol_t sol0 = {{0}};
    eph_t eph0 = {0, -1, -1};
    geph_t geph0 = {0, -1};
    seph_t seph0 = {0};
    int i, j;

    tracet(NULL, 3, "rtksvrinit:\n");

    svr->state = svr->cycle = svr->nmeacycle = svr->nmeareq = 0;
    for (i = 0; i < 3; i++) {
        svr->nmeapos[i] = 0.0;
    }
    svr->buffsize = 0;
    for (i = 0; i < 3; i++) {
        svr->format[i] = 0;
    }
    for (i = 0; i < 2; i++) {
        svr->solopt[i] = solopt_default;
    }
    svr->navsel = svr->nsbs = svr->nsol = 0;
    rtkinit(&svr->rtk, &prcopt_default);
    for (i = 0; i < 3; i++) {
        svr->nb[i] = 0;
    }
    for (i = 0; i < 2; i++) {
        svr->nsb[i] = 0;
    }
    for (i = 0; i < 3; i++) {
        svr->npb[i] = 0;
    }
    for (i = 0; i < 3; i++) {
        svr->buff[i] = NULL;
    }
    for (i = 0; i < 2; i++) {
        svr->sbuf[i] = NULL;
    }
    for (i = 0; i < 3; i++) {
        svr->pbuf[i] = NULL;
    }
    svr->obsdata = NULL;
    for (i = 0; i < MAXSOLBUF; i++) {
        svr->solbuf[i] = sol0;
    }
    for (i = 0; i < 3; i++) {
        for (j = 0; j < 12; j++) {
            svr->nmsg[i][j] = 0;
        }
    }
    for (i = 0; i < 3; i++) {
        svr->ftime[i] = time0;
    }
    for (i = 0; i < 3; i++) {
        svr->files[i][0] = '\0';
    }
    svr->moni = NULL;
    svr->tick = 0;
    svr->thread = 0;
    svr->cputime = svr->prcout = svr->nave = 0;
    for (i = 0; i < 3; i++) {
        svr->rb_ave[i] = 0.0;
    }

    if (!(svr->nav.eph = (eph_t*)malloc(sizeof(eph_t) * MAXSAT * 4)) ||
        !(svr->nav.geph = (geph_t*)malloc(sizeof(geph_t) * NSATGLO * 2)) ||
        !(svr->nav.seph = (seph_t*)malloc(sizeof(seph_t) * NSATSBS * 2))) {
        tracet(NULL, 1, "rtksvrinit: malloc error\n");
        return 0;
    }
    for (i = 0; i < MAXSAT * 4; i++) {
        svr->nav.eph[i] = eph0;
    }
    for (i = 0; i < NSATGLO * 2; i++) {
        svr->nav.geph[i] = geph0;
    }
    for (i = 0; i < NSATSBS * 2; i++) {
        svr->nav.seph[i] = seph0;
    }
    svr->nav.n = MAXSAT * 4;
    svr->nav.ng = NSATGLO * 2;
    svr->nav.ns = NSATSBS * 2;

    for (i = 0; i < 3; i++) {
        for (j = 0; j < MAXOBSBUF; j++) {
            if (!(svr->obs[i][j].data = (obsd_t*)malloc(sizeof(obsd_t) * MAXOBS))) {
                tracet(NULL, 1, "rtksvrinit: malloc error\n");
                return 0;
            }
        }
    }
    for (i = 0; i < MAXSTRRTK; i++) {
        strinit(svr->stream + i);
    }

    for (i = 0; i < 3; i++) {
        *svr->cmds_periodic[i] = '\0';
    }
    *svr->cmd_reset = '\0';
    svr->bl_reset = 10.0;
    svr->clas = NULL;
    svr->has = NULL;
    svr->b2b = NULL;
    svr->mdciono = NULL;
    rtk_initlock(&svr->lock);

    return 1;
}
/* initialize rtk server -------------------------------------------------------
 * initialize rtk server in memory of any content
 * args   : rtksvr_t *svr    IO rtk server
 * return : status (0:error,1:ok)
 * notes  : writes the whole struct (about 51 MB); rtksvrnew() avoids that
 *-----------------------------------------------------------------------------*/
extern int rtksvrinit(rtksvr_t* svr) {
    memset(svr, 0, sizeof(rtksvr_t));
    return svrinit(svr);
}
/* new rtk server --------------------------------------------------------------
 * allocate and initialize rtk server
 * args   : none
 * return : rtk server (NULL: error)
 * notes  : release with rtksvrfree() and free()
 *-----------------------------------------------------------------------------*/
extern rtksvr_t* rtksvrnew(void) {
    rtksvr_t* svr = (rtksvr_t*)calloc(1, sizeof(rtksvr_t));

    if (!svr) {
        return NULL;
    }
    if (!svrinit(svr)) {
        rtksvrfree(svr);
        free(svr);
        return NULL;
    }
    return svr;
}
/* free rtk server -------------------------------------------------------------
 * free rtk server
 * args   : rtksvr_t *svr    IO rtk server
 * return : none
 *-----------------------------------------------------------------------------*/
extern void rtksvrfree(rtksvr_t* svr) {
    int i, j;

    free(svr->nav.eph);
    free(svr->nav.geph);
    free(svr->nav.seph);
    free(svr->nav.peph);
    free(svr->nav.pclk);
    free(svr->nav.isb);
    svr->nav.eph = NULL;
    svr->nav.geph = NULL;
    svr->nav.seph = NULL;
    svr->nav.peph = NULL;
    svr->nav.pclk = NULL;
    svr->nav.isb = NULL;
    for (i = 0; i < 3; i++) {
        for (j = 0; j < MAXOBSBUF; j++) {
            free(svr->obs[i][j].data);
        }
    }
    rtkfree(&svr->rtk);
    if (svr->clas) {
        clas_ctx_free(svr->clas);
        free(svr->clas);
        svr->clas = NULL;
    }
    if (svr->has) {
        has_free(svr->has);
        svr->has = NULL;
    }
    if (svr->b2b) {
        b2b_free(svr->b2b);
        svr->b2b = NULL;
    }
    if (svr->mdciono) {
        free(svr->mdciono);
        svr->mdciono = NULL;
    }
    /* pppiono is allocated by rtksvrstart only for RT MADOCA-PPP PPP-AR/IONO;
     * rtksvrfree frees nav arrays individually (it does not call freenav). */
    pppiono_free(svr->nav.pppiono);
    svr->nav.pppiono = NULL;
}
/* lock/unlock rtk server ------------------------------------------------------
 * lock/unlock rtk server
 * args   : rtksvr_t *svr    IO rtk server
 * return : status (1:ok 0:error)
 *-----------------------------------------------------------------------------*/
extern void rtksvrlock(rtksvr_t* svr) { rtk_lock(&svr->lock); }
extern void rtksvrunlock(rtksvr_t* svr) { rtk_unlock(&svr->lock); }

/* start rtk server ------------------------------------------------------------
 * start rtk server thread
 * Success means running; an immediate stop is safe. Failed setup leaves no
 * stream open or run buffer allocated, retaining failed stream diagnostics.
 * Serialize start/stop on the same server; read state under rtksvrlock.
 * args   : rtksvr_t *svr    IO rtk server
 *          int     cycle    I  server cycle (ms)
 *          int     buffsize I  input buffer size (bytes)
 *          int     *strs    I  stream types (STR_???)
 *                              types[0]=input stream rover
 *                              types[1]=input stream base station
 *                              types[2]=input stream correction
 *                              types[3]=output stream solution 1
 *                              types[4]=output stream solution 2
 *                              types[5]=log stream rover
 *                              types[6]=log stream base station
 *                              types[7]=log stream correction
 *          char    *paths   I  input stream paths
 *          int     *format  I  input stream formats (STRFMT_???)
 *                              format[0]=input stream rover
 *                              format[1]=input stream base station
 *                              format[2]=input stream correction
 *          int     navsel   I  navigation message select
 *                              (0:rover,1:base,2:ephem,3:all)
 *          char    **cmds   I  input stream start commands
 *                              cmds[0]=input stream rover (NULL: no command)
 *                              cmds[1]=input stream base (NULL: no command)
 *                              cmds[2]=input stream corr (NULL: no command)
 *          char    **cmds_periodic I input stream periodic commands
 *                              cmds[0]=input stream rover (NULL: no command)
 *                              cmds[1]=input stream base (NULL: no command)
 *                              cmds[2]=input stream corr (NULL: no command)
 *          char    **rcvopts I receiver options
 *                              rcvopt[0]=receiver option rover
 *                              rcvopt[1]=receiver option base
 *                              rcvopt[2]=receiver option corr
 *          int     nmeacycle I nmea request cycle (ms) (0:no request)
 *          int     nmeareq  I  nmea request type
 *                              (0:no,1:base pos,2:single sol,3:reset and single)
 *          double *nmeapos  I  transmitted nmea position (ecef) (m)
 *          prcopt_t *prcopt I  rtk processing options
 *          solopt_t *solopt I  solution options
 *                              solopt[0]=solution 1 options
 *                              solopt[1]=solution 2 options
 *          stream_t *moni   I  monitor stream (NULL: not used)
 *          gtime_t rst      I  raw/rtcm data start time
 *          char   *errmsg   O  error message
 * return : status (1:ok 0:error)
 *-----------------------------------------------------------------------------*/
extern int rtksvrstart(rtksvr_t* svr, int cycle, int buffsize, int* strs, char** paths, int* formats, int navsel,
                       char** cmds, char** cmds_periodic, char** rcvopts, int nmeacycle, int nmeareq,
                       const double* nmeapos, prcopt_t* prcopt, solopt_t* solopt, stream_t* moni, gtime_t rst,
                       char* errmsg) {
    gtime_t time, time0 = {0};
    int i, j, rw;

    tracet(NULL, 3, "rtksvrstart: cycle=%d buffsize=%d navsel=%d nmeacycle=%d nmeareq=%d\n", cycle, buffsize, navsel,
           nmeacycle, nmeareq);

    /* Per-frequency arrays are NFREQ long. Reject the value before any processing. */
    if (prcopt->nf < 1 || prcopt->nf > NFREQ) {
        tracet(NULL, 1, "rtksvrstart: nf=%d outside 1..%d\n", prcopt->nf, NFREQ);
        sprintf(errmsg, "number of frequencies %d is outside 1..%d", prcopt->nf, NFREQ);
        return 0;
    }

    if (rtksvrstate(svr)) {
        sprintf(errmsg, "server already started");
        return 0;
    }
    strinitcom();
    svr->cycle = cycle > 1 ? cycle : 1;
    svr->nmeacycle = nmeacycle > 1000 ? nmeacycle : 1000;
    svr->nmeareq = nmeareq;
    for (i = 0; i < 3; i++) {
        svr->nmeapos[i] = nmeapos[i];
    }
    svr->buffsize = buffsize > 4096 ? buffsize : 4096;
    for (i = 0; i < 3; i++) {
        svr->format[i] = formats[i];
    }
    svr->navsel = navsel;
    svr->nsbs = 0;
    svr->nsol = 0;
    svr->mcssr_init = svr->mcssr_multi = 0;
    rtkfree(&svr->rtk);
    rtkinit(&svr->rtk, prcopt);

    rtksvrlock(svr);
    svr->prcout = 0;
    if (prcopt->initrst) { /* init averaging pos by restart */
        svr->nave = 0;
        for (i = 0; i < 3; i++) {
            svr->rb_ave[i] = 0.0;
        }
    }
    for (i = 0; i < 3; i++) {
        svr->nb[i] = svr->npb[i] = 0;
    }
    for (i = 0; i < 2; i++) {
        svr->nsb[i] = 0;
    }
    rtksvrunlock(svr);
    for (i = 0; i < 3; i++) { /* input/log streams */
        if (!(svr->buff[i] = (uint8_t*)malloc(svr->buffsize)) || !(svr->pbuf[i] = (uint8_t*)malloc(svr->buffsize))) {
            goto malloc_error;
        }
        for (j = 0; j < 12; j++) {
            svr->nmsg[i][j] = 0;
        }
        for (j = 0; j < MAXOBSBUF; j++) {
            svr->obs[i][j].n = 0;
        }
        strcpy(svr->cmds_periodic[i], !cmds_periodic[i] ? "" : cmds_periodic[i]);

        /* initialize receiver raw and rtcm control */
        if (!init_raw(svr->raw + i, formats[i]) || !init_rtcm(svr->rtcm + i)) {
            goto malloc_error;
        }

        /* set receiver and rtcm option */
        strcpy(svr->raw[i].opt, rcvopts[i]);
        strcpy(svr->rtcm[i].opt, rcvopts[i]);

        /* #189: propagate the configured signal selection to the raw decoder so
         * `[positioning].signals` drives per-band code selection (e.g. GLONASS
         * L2C/A as the 2nd frequency). Empty sigcfg leaves sigcfg_set=0 and the
         * decoder keeps its legacy -R/-G option behaviour. */
        memcpy(svr->raw[i].sigcfg, prcopt->sigcfg, sizeof(svr->raw[i].sigcfg));
        svr->raw[i].sigcfg_set = prcopt->sigcfg_set;

        /* connect dgps corrections */
        svr->rtcm[i].dgps = svr->nav.dgps;
    }
    for (i = 0; i < 2; i++) { /* output peek buffer */
        if (!(svr->sbuf[i] = (uint8_t*)malloc(svr->buffsize))) {
            goto malloc_error;
        }
    }
    if (!(svr->obsdata = (obsd_t*)malloc(MAXOBS * 2 * sizeof(obsd_t)))) {
        goto malloc_error;
    }
    /* set solution options */
    for (i = 0; i < 2; i++) {
        svr->solopt[i] = solopt[i];
    }
    /* set base station position */
    if (prcopt->refpos != POSOPT_SINGLE) {
        for (i = 0; i < 6; i++) {
            svr->rtk.rb[i] = i < 3 ? prcopt->rb[i] : 0.0;
        }
    }
    /* update navigation data */
    for (i = 0; i < MAXSAT * 4; i++) {
        svr->nav.eph[i].ttr = time0;
    }
    for (i = 0; i < NSATGLO * 2; i++) {
        svr->nav.geph[i].tof = time0;
    }
    for (i = 0; i < NSATSBS * 2; i++) {
        svr->nav.seph[i].tof = time0;
    }

    /* set monitor stream */
    svr->moni = moni;

    /* store global context for thread use */
    svr->ctx = g_mrtk_ctx;

    /* initialize CLAS context if L6 source is available for PPP-RTK */
    for (i = 0; i < 3; i++) {
        if ((formats[i] == STRFMT_CLAS ||
             ((l6_container(formats[i]) || formats[i] == STRFMT_L6E) && prcopt->mode == PMODE_PPP_RTK)) &&
            !svr->clas) {
            svr->clas = (clas_ctx_t*)calloc(1, sizeof(clas_ctx_t));
            if (svr->clas) {
                clas_ctx_init(svr->clas);
            }
        }
    }
    /* wire CLAS context into nav for PPP-RTK engine access */
    svr->nav.clas_ctx = svr->clas;

    /* initialize Galileo HAS context for HAS float PPP (correction = gal-has).
     * Any input stream may carry SBF GALRawCNAV pages; routing is index-agnostic.
     * A context left by a previous run (rtkrcv `load` + `restart`) is freed, as
     * for PPP-B2b below (#459). */
    if (svr->has) {
        has_free(svr->has);
        svr->has = NULL;
    }
    if (prcopt->correction == CORR_GAL_HAS) {
        svr->has = has_new();
        if (!svr->has) {
            tracet(NULL, 1, "rtksvrstart: HAS context alloc error\n");
        }
    }

    /* initialize BeiDou PPP-B2b context for B2b float PPP (correction = bds-b2b).
     * Any input stream may carry SBF BDSRawB2b messages; routing is index-agnostic.
     * A context left by a previous run (rtkrcv `load` + `restart`) is freed, so
     * another correction source is not overwritten by B2b and a new B2b run
     * starts without the old mask and corrections. */
    if (svr->b2b) {
        b2b_free(svr->b2b);
        svr->b2b = NULL;
    }
    if (prcopt->correction == CORR_BDS_B2B) {
        svr->b2b = b2b_new();
        if (!svr->b2b) {
            tracet(NULL, 1, "rtksvrstart: PPP-B2b context alloc error\n");
        }
    }
    /* PPP-B2b orbit corrections reference the B-CNAV1 ephemeris (SBF BDSCNav1,
     * ephemeris set 1), not the D1/D2 AODE; as postpos(). The receiver
     * decoders have their own nav (SBF BDSCNav1 is decoded only under the
     * B-CNAV selection), so they get the same selection as the solver. */
    setseleph(&svr->nav, SYS_CMP, prcopt->correction == CORR_BDS_B2B ? 1 : 0);
    setseleph(&svr->nav, SYS_GAL, prcopt->correction == CORR_SOUTHPAN_PVS ? 1 : 0);
    for (i = 0; i < 3; i++) {
        setseleph(&svr->raw[i].nav, SYS_CMP, getseleph(&svr->nav, SYS_CMP));
        setseleph(&svr->raw[i].nav, SYS_GAL, getseleph(&svr->nav, SYS_GAL));
    }
    /* the signal plan of the run (#600): the solver and every decoder place
     * observations by it, so they all get the same one */
    svr->nav.sigplan = prcopt->sigplan;
    for (i = 0; i < 3; i++) {
        svr->raw[i].nav.sigplan = prcopt->sigplan;
        svr->rtcm[i].nav.sigplan = prcopt->sigplan;
    }

    /* free any iono state left over from a previous run so an in-process restart
     * (the rtkrcv shell can `load` a new config and `restart` in the same
     * process) starts clean: (1) a fresh mdciono has no part of a message and
     * no time of the previous run, and (2) a stale
     * nav.pppiono is not left non-NULL — miono_get_corr() consumes it on every
     * PPP epoch (mrtk_rtkpos.c) regardless of correction source — when
     * restarting into a non-PPP-AR/IONO mode (PR #235 review). */
    if (svr->mdciono) {
        free(svr->mdciono);
        svr->mdciono = NULL;
    }
    pppiono_free(svr->nav.pppiono);
    svr->nav.pppiono = NULL;

    /* initialize MADOCA-PPP L6D ionospheric augmentation contexts for real-time
     * PPP-AR/IONO (correction = qzs-madoca, ionosphere = est-stec,
     * iono_correction = on). The contexts, one per stream and PRN, decode L6D
     * PRN 200/201 iono into nav.pppiono, mirroring update_qzssl6d() in
     * mrtk_postpos.c. decoderaw() sets them up with the week of the rover
     * (set_madoca_week()). */
    if (prcopt->correction == CORR_QZS_MADOCA && prcopt->ionocorr && prcopt->ionoopt == IONOOPT_EST && !svr->mdciono) {
        svr->mdciono = (mdcl6d_t*)calloc(3 * MIONO_MAX_PRN, sizeof(mdcl6d_t));
        if (svr->mdciono && !svr->nav.pppiono) {
            svr->nav.pppiono = (pppiono_t*)calloc(1, sizeof(pppiono_t));
        }
        if (!svr->mdciono || !svr->nav.pppiono) {
            tracet(NULL, 1, "rtksvrstart: MADOCA iono context alloc error\n");
            free(svr->mdciono);
            svr->mdciono = NULL; /* fall back to plain PPP-AR (ppp_iono no-ops) */
        }
    }

    /* open input streams */
    for (i = 0; i < 8; i++) {
        rw = i < 3 ? STR_MODE_R : STR_MODE_W;
        if (strs[i] != STR_FILE) {
            rw |= STR_MODE_W;
        }
        if (!stropen(svr->stream + i, strs[i], rw, paths[i])) {
            sprintf(errmsg, "str%d open error path=%s", i + 1, paths[i]);
            rtksvrcleanup(svr, i);
            return 0;
        }
        /* set initial time for rtcm and raw */
        if (i < 3) {
            if (rst.time != 0) {
                time = rst;
            } else {
                time = utc2gpst(timeget());
            }
            if (strs[i] == STR_FILE) {
                svr->raw[i].time = strgettime(svr->stream + i);
                svr->rtcm[i].time = strgettime(svr->stream + i);
            } else {
                svr->raw[i].time = time;
                svr->rtcm[i].time = time;
            }
        }
    }
    /* sync input streams */
    strsync(svr->stream, svr->stream + 1);
    strsync(svr->stream, svr->stream + 2);

    /* write start commands to input streams */
    for (i = 0; i < 3; i++) {
        if (!cmds[i]) {
            continue;
        }
        strwrite(svr->stream + i, (uint8_t*)"", 0); /* for connect */
        sleepms(100);
        strsendcmd(svr->stream + i, cmds[i]);
    }
    /* write solution header to solution streams */
    for (i = 3; i < 5; i++) {
        writesolhead(svr->stream + i, &svr->solopt[i - 3]);
    }
    /* create rtk server thread */
    {
        pthread_attr_t attr;
        rtk_thread_t thread;
        int rc;
        pthread_attr_init(&attr);
        pthread_attr_setstacksize(&attr, 8 * 1024 * 1024); /* 8 MB (match Linux default) */
        rtksvrlock(svr);
        svr->tick = tickget();
        svr->state = 1;
        rc = pthread_create(&thread, &attr, rtksvrthread, svr);
        if (rc) {
            svr->state = 0;
        } else {
            svr->thread = thread;
        }
        rtksvrunlock(svr);
        pthread_attr_destroy(&attr);
        if (rc) {
            rtksvrcleanup(svr, MAXSTRRTK);
            sprintf(errmsg, "thread create error\n");
            return 0;
        }
    }
    return 1;

malloc_error:
    rtksvrcleanup(svr, 0);
    tracet(NULL, 1, "rtksvrstart: malloc error\n");
    sprintf(errmsg, "rtk server malloc error");
    return 0;
}
/* stop rtk server -------------------------------------------------------------
 * stop rtk server thread; no-op when stopped, returns after the thread ends
 * Serialize start/stop on the same server; read state under rtksvrlock.
 * args   : rtksvr_t *svr    IO rtk server
 *          char    **cmds   I  input stream stop commands
 *                              cmds[0]=input stream rover (NULL: no command)
 *                              cmds[1]=input stream base  (NULL: no command)
 *                              cmds[2]=input stream ephem (NULL: no command)
 * return : none
 *-----------------------------------------------------------------------------*/
extern void rtksvrstop(rtksvr_t* svr, char** cmds) {
    int i;
    rtk_thread_t thread;

    tracet(NULL, 3, "rtksvrstop:\n");

    /* write stop commands to input streams */
    rtksvrlock(svr);
    if (!svr->state) {
        rtksvrunlock(svr);
        return;
    }
    for (i = 0; i < 3; i++) {
        if (cmds[i]) {
            strsendcmd(svr->stream + i, cmds[i]);
        }
    }
    /* stop rtk server */
    svr->state = 0;
    thread = svr->thread;
    rtksvrunlock(svr);

    /* free rtk server thread */
    pthread_join(thread, NULL);
}
/* open output/log stream ------------------------------------------------------
 * open output/log stream
 * args   : rtksvr_t *svr    IO rtk server
 *          int     index    I  output/log stream index
 *                              (3:solution 1,4:solution 2,5:log rover,
 *                               6:log base station,7:log correction)
 *          int     str      I  output/log stream types (STR_???)
 *          char    *path    I  output/log stream path
 *          solopt_t *solopt I  solution options
 * return : status (1:ok 0:error)
 *-----------------------------------------------------------------------------*/
extern int rtksvropenstr(rtksvr_t* svr, int index, int str, const char* path, const solopt_t* solopt) {
    tracet(NULL, 3, "rtksvropenstr: index=%d str=%d path=%s\n", index, str, path);

    if (index < 3 || index > 7) {
        return 0;
    }

    rtksvrlock(svr);

    if (!svr->state || svr->stream[index].state > 0) {
        rtksvrunlock(svr);
        return 0;
    }
    if (!stropen(svr->stream + index, str, STR_MODE_W, path)) {
        tracet(NULL, 2, "stream open error: index=%d\n", index);
        rtksvrunlock(svr);
        return 0;
    }
    if (index <= 4) {
        svr->solopt[index - 3] = *solopt;

        /* write solution header to solution stream */
        writesolhead(svr->stream + index, svr->solopt + index - 3);
    }
    rtksvrunlock(svr);
    return 1;
}
/* close output/log stream -----------------------------------------------------
 * close output/log stream
 * args   : rtksvr_t *svr    IO rtk server
 *          int     index    I  output/log stream index
 *                              (3:solution 1,4:solution 2,5:log rover,
 *                               6:log base station,7:log correction)
 * return : none
 *-----------------------------------------------------------------------------*/
extern void rtksvrclosestr(rtksvr_t* svr, int index) {
    tracet(NULL, 3, "rtksvrclosestr: index=%d\n", index);

    if (index < 3 || index > 7) {
        return;
    }

    rtksvrlock(svr);

    if (!svr->state) {
        rtksvrunlock(svr);
        return;
    }
    strclose(svr->stream + index);

    rtksvrunlock(svr);
}
/* get observation data status -------------------------------------------------
 * get current observation data status
 * args   : rtksvr_t *svr    I  rtk server
 *          int     rcv      I  receiver (0:rover,1:base,2:ephem)
 *          gtime_t *time    O  time of observation data
 *          int     *sat     O  satellite prn numbers
 *          double  *az      O  satellite azimuth angles (rad)
 *          double  *el      O  satellite elevation angles (rad)
 *          int     **snr    O  satellite snr for each freq (dBHz)
 *                              snr[i][j] = sat i freq j snr
 *          int     *vsat    O  valid satellite flag
 * return : number of satellites
 *-----------------------------------------------------------------------------*/
extern int rtksvrostat(rtksvr_t* svr, int rcv, gtime_t* time, int* sat, double* az, double* el, int** snr, int* vsat) {
    int i, j, ns;

    tracet(NULL, 4, "rtksvrostat: rcv=%d\n", rcv);

    rtksvrlock(svr);
    if (!svr->state) {
        rtksvrunlock(svr);
        return 0;
    }
    ns = svr->obs[rcv][0].n;
    if (ns > 0) {
        *time = svr->obs[rcv][0].data[0].time;
    }
    for (i = 0; i < ns; i++) {
        sat[i] = svr->obs[rcv][0].data[i].sat;
        az[i] = svr->rtk.ssat[sat[i] - 1].azel[0];
        el[i] = svr->rtk.ssat[sat[i] - 1].azel[1];
        for (j = 0; j < NFREQ; j++) {
            snr[i][j] = (int)(svr->obs[rcv][0].data[i].SNR[j] * SNR_UNIT + 0.5);
        }
        if (svr->rtk.sol.stat == SOLQ_NONE || svr->rtk.sol.stat == SOLQ_SINGLE) {
            vsat[i] = svr->rtk.ssat[sat[i] - 1].vs;
        } else {
            vsat[i] = svr->rtk.ssat[sat[i] - 1].vsat[0];
        }
    }
    rtksvrunlock(svr);
    return ns;
}
/* get stream status -----------------------------------------------------------
 * get current stream status
 * args   : rtksvr_t *svr    I  rtk server
 *          int     *sstat   O  status of streams
 *          char    *msg     O  status messages
 * return : none
 *-----------------------------------------------------------------------------*/
extern void rtksvrsstat(rtksvr_t* svr, int* sstat, char* msg) {
    int i;
    char s[MAXSTRMSG], *p = msg;

    tracet(NULL, 4, "rtksvrsstat:\n");

    rtksvrlock(svr);
    for (i = 0; i < MAXSTRRTK; i++) {
        sstat[i] = strstat(svr->stream + i, s);
        if (*s) {
            p += sprintf(p, "(%d) %s ", i + 1, s);
        }
    }
    rtksvrunlock(svr);
}
/* mark current position -------------------------------------------------------
 * open output/log stream
 * args   : rtksvr_t *svr    IO rtk server
 *          char    *name    I  marker name
 *          char    *comment I  comment string
 * return : status (1:ok 0:error)
 *-----------------------------------------------------------------------------*/
extern int rtksvrmark(rtksvr_t* svr, const char* name, const char* comment) {
    char buff[MAXSOLMSG + 1], tstr[32], *p, *q;
    double tow, pos[3];
    int i, sum, week;

    tracet(NULL, 4, "rtksvrmark:name=%s comment=%s\n", name, comment);

    rtksvrlock(svr);
    if (!svr->state) {
        rtksvrunlock(svr);
        return 0;
    }

    time2str(svr->rtk.sol.time, tstr, 3);
    tow = time2gpst(svr->rtk.sol.time, &week);
    ecef2pos(svr->rtk.sol.rr, pos);

    for (i = 0; i < 2; i++) {
        p = buff;
        if (svr->solopt[i].posf == SOLF_STAT) {
            p += sprintf(p, "$MARK,%d,%.3f,%d,%.4f,%.4f,%.4f,%s,%s\r\n", week, tow, svr->rtk.sol.stat,
                         svr->rtk.sol.rr[0], svr->rtk.sol.rr[1], svr->rtk.sol.rr[2], name, comment);
        } else if (svr->solopt[i].posf == SOLF_NMEA) {
            p += sprintf(p, "$GPTXT,01,01,02,MARK:%s,%s,%.9f,%.9f,%.4f,%d,%s", name, tstr, pos[0] * R2D, pos[1] * R2D,
                         pos[2], svr->rtk.sol.stat, comment);
            for (q = (char*)buff + 1, sum = 0; *q; q++) {
                sum ^= *q; /* check-sum */
            }
            p += sprintf(p, "*%02X\r\n", sum);
        } else {
            p += sprintf(p, "%s MARK: %s,%s,%.9f,%.9f,%.4f,%d,%s\r\n", COMMENTH, name, tstr, pos[0] * R2D, pos[1] * R2D,
                         pos[2], svr->rtk.sol.stat, comment);
        }
        strwrite(svr->stream + i + 3, (uint8_t*)buff, (int)(p - buff));
        saveoutbuf(svr, (uint8_t*)buff, (int)(p - buff), i);
    }
    if (svr->moni) {
        p = buff;
        p += sprintf(p, "%s MARK: %s,%s,%.9f,%.9f,%.4f,%d,%s\r\n", COMMENTH, name, tstr, pos[0] * R2D, pos[1] * R2D,
                     pos[2], svr->rtk.sol.stat, comment);
        strwrite(svr->moni, (uint8_t*)buff, (int)(p - buff));
    }
    rtksvrunlock(svr);
    return 1;
}
