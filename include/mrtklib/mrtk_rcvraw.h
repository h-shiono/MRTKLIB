/*------------------------------------------------------------------------------
 * mrtk_rcvraw.h : receiver raw data type definitions and functions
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
 * @file mrtk_rcvraw.h
 * @brief MRTKLIB Receiver Raw Data Module — Receiver raw data types and
 *        decoder functions for various GNSS receiver protocols.
 *
 * This header provides the raw_t control struct, stream format constants,
 * and all receiver-specific decoder function declarations extracted from
 * rtklib.h/rcvraw.c with zero algorithmic changes.
 *
 * @note Core functions are implemented in mrtk_rcvraw.c.
 *       Receiver-specific decoders are in src/rcv/mrtk_rcv_*.c.
 */
#ifndef MRTK_RCVRAW_H
#define MRTK_RCVRAW_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stdio.h>

#include "mrtklib/mrtk_eph.h"
#include "mrtklib/mrtk_foundation.h"
#include "mrtklib/mrtk_nav.h"
#include "mrtklib/mrtk_obs.h"
#include "mrtklib/mrtk_opt.h"
#include "mrtklib/mrtk_rtcm.h"
#include "mrtklib/mrtk_time.h"

/*============================================================================
 * Stream Format Constants
 *===========================================================================*/

#define STRFMT_RTCM2 0   /* stream format: RTCM 2 */
#define STRFMT_RTCM3 1   /* stream format: RTCM 3 */
#define STRFMT_OEM4 2    /* stream format: NovAtel OEMV/4 */
#define STRFMT_OEM3 3    /* stream format: NovAtel OEM3 */
#define STRFMT_UBX 4     /* stream format: u-blox LEA-*T */
#define STRFMT_SS2 5     /* stream format: NovAtel Superstar II */
#define STRFMT_CRES 6    /* stream format: Hemisphere */
#define STRFMT_STQ 7     /* stream format: SkyTraq S1315F */
#define STRFMT_JAVAD 8   /* stream format: JAVAD GRIL/GREIS */
#define STRFMT_NVS 9     /* stream format: NVS NVC08C */
#define STRFMT_BINEX 10  /* stream format: BINEX */
#define STRFMT_RT17 11   /* stream format: Trimble RT17 */
#define STRFMT_SEPT 12   /* stream format: Septentrio */
#define STRFMT_RINEX 13  /* stream format: RINEX */
#define STRFMT_SP3 14    /* stream format: SP3 */
#define STRFMT_RNXCLK 15 /* stream format: RINEX CLK */
#define STRFMT_SBAS 16   /* stream format: SBAS messages */
#define STRFMT_NMEA 17   /* stream format: NMEA 0183 */
#define STRFMT_STAT 20   /* stream format: stat */
#define STRFMT_L6E 21    /* stream format: L6E CSSR */
#define STRFMT_CLAS 22   /* stream format: CLAS L6 CSSR */
#define STRFMT_DGS 23    /* stream format: DGS QZSS L6 frames (DATAGNSS QZS-6C / MA-10P) */
#define STRFMT_QGC 24    /* stream format: Quectel QGC + RTCM3 (LG290P / LGx80P) */

/*============================================================================
 * Receiver Raw Data Control Type
 *===========================================================================*/

/**
 * @brief Receiver raw data control type.
 */
typedef struct {
    gtime_t time;                           /**< message time */
    gtime_t tobs[MAXSAT][NFREQ + NEXOBS];   /**< observation data time */
    obs_t obs;                              /**< observation data */
    obs_t obuf;                             /**< observation data buffer */
    nav_t nav;                              /**< satellite ephemerides */
    sta_t sta;                              /**< station parameters */
    int ephsat;                             /**< update satellite of ephemeris (0:no satellite) */
    int ephset;                             /**< update set of ephemeris (0-1) */
    sbsmsg_t sbsmsg;                        /**< SBAS message */
    char msgtype[256];                      /**< last message type */
    uint8_t subfrm[MAXSAT][380];            /**< subframe buffer */
    double lockt[MAXSAT][NFREQ + NEXOBS];   /**< lock time (s) */
    double icpp[MAXSAT], off[MAXSAT], icpc; /**< carrier params for ss2 */
    double prCA[MAXSAT], dpCA[MAXSAT];      /**< L1/CA pseudrange/doppler for javad */
    uint8_t halfc[MAXSAT][NFREQ + NEXOBS];  /**< half-cycle add flag */
    char freqn[MAXOBS];                     /**< frequency number for javad */
    int nbyte;                              /**< number of bytes in message buffer */
    int len;                                /**< message length (bytes) */
    int iod;                                /**< issue of data */
    int tod;                                /**< time of day (ms) */
    int tbase;                              /**< time base (0:gpst,1:utc(usno),2:glonass,3:utc(su)) */
    int flag;                               /**< general purpose flag */
    int outtype;                            /**< output message type */
    uint8_t buff[MAXRAWLEN];                /**< message buffer */
    uint8_t has_page[56];                   /**< Galileo HAS page (56-byte, staged for ret=13) */
    int has_prn;                            /**< Galileo HAS transmitting PRN (1-40) */
    gtime_t has_time;                       /**< Galileo HAS page reception time (GPST) */
    double l6tag;                           /**< receiver time tag of the last QZSS L6 frame (s, 0: none) */
    uint8_t b2b_msg[61];                    /**< BeiDou PPP-B2b message (486-bit, staged for ret=14) */
    int b2b_prn;                            /**< BeiDou PPP-B2b transmitting PRN (1-63) */
    gtime_t b2b_time;                       /**< BeiDou PPP-B2b message reception time (GPST) */
    char opt[256];                          /**< receiver dependent options */
    mrtk_sigcfg_t sigcfg[MRTK_NSYS]; /**< #189: per-constellation signal config (drives decoder code selection) */
    int sigcfg_set;                  /**< #189: 1 if sigcfg is configured (else fall back to opt/-Rxxx defaults) */
    uint8_t selcode[MAXSAT][NFREQ + NEXOBS]; /**< #665: last code of each slot under mrtk_obs_selcode() */
    int format;                              /**< receiver stream format */
    void* rcv_data;                          /**< receiver dependent data */
} raw_t;

/**
 * @brief Select the GLONASS L2 code of the second-frequency slot (#665).
 *
 * L2C/A first, L2P when the satellite has no L2C/A, per satellite of the
 * epoch in raw->obs. A GLONASS L2 code listed in [positioning].signals
 * (raw->sigcfg) takes precedence over the receiver options -RL2C / -RL2P. A
 * slot whose code changed since the last epoch gets LLI_SLIP.
 * @param[in,out] raw  Receiver raw data control struct
 */
void mrtk_raw_selglol2(raw_t* raw);

/**
 * @brief GLONASS L2 code listed in [positioning].signals (#665).
 * @param[in] raw  Receiver raw data control struct
 * @return Code (CODE_???), CODE_NONE when signals lists no GLONASS L2 code
 */
int mrtk_raw_glol2code(const raw_t* raw);

/*============================================================================
 * Core Raw Data Functions
 *===========================================================================*/

/**
 * @brief Initialize receiver raw data control struct.
 * @param[out] raw     Receiver raw data control struct
 * @param[in]  format  Stream format (STRFMT_???)
 * @return Status (1:ok, 0:memory allocation error)
 */
int init_raw(raw_t* raw, int format);

/**
 * @brief Free receiver raw data control struct.
 * @param[in,out] raw  Receiver raw data control struct
 */
void free_raw(raw_t* raw);

/**
 * @brief Input receiver raw data from stream (byte-by-byte).
 * @param[in,out] raw    Receiver raw data control struct
 * @param[in,out] rtcm   RTCM control struct
 * @param[in]     format Receiver raw data format (STRFMT_???)
 * @param[in]     data   Stream data (1 byte)
 * @return Status (-1:error, 0:no message, 1:obs data, 2:ephemeris,
 *                 3:sbas message, 5:antenna position (QGC: RTCM3 station),
 *                 9:ion/utc parameter,
 *                 10:ssr message, or (UBX/SBF/QGC) CLAS L6 frame in rtcm->buff,
 *                 13:Galileo HAS page staged in raw->has_page/has_prn/has_time,
 *                 14:BeiDou PPP-B2b message staged in raw->b2b_msg/b2b_prn/b2b_time,
 *                 15:MADOCA-PPP L6E SSR decoded (UBX/SBF/QGC),
 *                 16:MADOCA-PPP iono L6 frame in rtcm->buff (UBX/SBF/QGC),
 *                 17:QZNMA L6 frame in rtcm->buff (UBX/SBF/QGC),
 *                 18:Galileo HAS message staged (QGC, see qgc_has_msg()))
 */
int input_raw(raw_t* raw, rtcm_t* rtcm, int format, uint8_t data);

/**
 * @brief Input receiver raw data from file.
 * @param[in,out] raw    Receiver raw data control struct
 * @param[in,out] rtcm   RTCM control struct
 * @param[in]     format Receiver raw data format (STRFMT_???)
 * @param[in]     fp     File pointer
 * @return Status (-2:end of file, -1...31:same as input_raw)
 */
int input_rawf(raw_t* raw, rtcm_t* rtcm, int format, FILE* fp);

/*============================================================================
 * Frame Decoding Functions
 *===========================================================================*/

int decode_frame(const uint8_t* buff, eph_t* eph, alm_t* alm, double* ion, double* utc);
int test_glostr(const uint8_t* buff);
int decode_glostr(const uint8_t* buff, geph_t* geph, double* utc);
int decode_bds_d1(const uint8_t* buff, eph_t* eph, double* ion, double* utc);
int decode_bds_d2(const uint8_t* buff, eph_t* eph, double* utc);
int decode_gal_inav(const uint8_t* buff, eph_t* eph, double* ion, double* utc);
int decode_gal_fnav(const uint8_t* buff, eph_t* eph, double* ion, double* utc);
int decode_irn_nav(const uint8_t* buff, eph_t* eph, double* ion, double* utc);

/**
 * @brief Route one QZSS L6 frame received in a UBX/SBF container.
 *
 * The service is taken from the L6 header (vendor ID + MADOCA CSID), not from
 * the PRN or the receiver's L6D/L6E channel. MADOCA-PPP frames are decoded
 * into rtcm->ssr; other services are left in rtcm->buff for the caller.
 *
 * @param[in,out] rtcm    RTCM control struct; rtcm->buff holds the 250-byte frame.
 * @param[in]     is_l6d  1 if the receiver reports the L6D signal (only used for null messages).
 * @param[in]     tag     Receiver time tag of the frame (s, 0: none); lets the MADOCA-PPP decoder
 *                        detect a frame lost inside a message (see set_mcssr_ftag()).
 * @return 10: CLAS frame, 15: MADOCA SSR decoded, 16: MADOCA iono frame,
 *         17: QZNMA frame, 0: no message / reserved vendor, -1: error.
 */
int decode_qzss_l6frame(rtcm_t* rtcm, int is_l6d, double tag);

/*============================================================================
 * DGS QZSS L6 Frame Container (DATAGNSS QZS-6C / MA-10P)
 *===========================================================================*/

#define DGS_SYNC1 0xF1         /* DGS frame sync code 1 */
#define DGS_SYNC2 0xD9         /* DGS frame sync code 2 */
#define DGS_GROUP_RAW 0x02     /* DGS message group: raw data */
#define DGS_ID_QZSSL6 0x10     /* DGS message id: QZSS L6 frame */
#define DGS_FRAME_LEN 272      /* DGS L6 frame length with sync and checksum (bytes) */
#define DGS_FLAG_RS 0x01       /* DGS status flag: Reed-Solomon decoding failed */
#define DGS_FLAG_WEEK 0x02     /* DGS status flag: GPS week not confirmed */
#define DGS_FLAG_TOW 0x04      /* DGS status flag: time of week not confirmed */
#define DGS_FLAG_UNUSABLE 0x07 /* DGS status flags of a frame to be discarded */

/** @brief Decoded DGS L6 frame container. */
typedef struct {
    int prn;           /**< L6 PRN reported by the receiver (SVN - 700) */
    int week;          /**< GPS week of the frame */
    double tow;        /**< time of week of the frame (s) */
    int snr;           /**< signal strength reported by the receiver (dB-Hz) */
    int flag;          /**< status flags (DGS_FLAG_*) */
    const uint8_t* l6; /**< 250-byte L6 frame, starting at the preamble (points into the input) */
} dgs_l6_t;

/**
 * @brief Decode the container of one DGS QZSS L6 frame.
 *
 * Checks the sync and message id, the lengths and the checksum. The status
 * flags are returned, not applied: a frame with any DGS_FLAG_UNUSABLE bit set
 * has a failed Reed-Solomon decoding or an unreliable time tag.
 *
 * @param[in]  frame  DGS frame starting at the sync; DGS_FRAME_LEN bytes.
 * @param[out] dgs    Decoded container fields (unchanged when the frame is invalid).
 * @return 1 if the frame is a valid DGS L6 frame, 0 otherwise.
 */
int dgs_decode_l6(const uint8_t* frame, dgs_l6_t* dgs);

/**
 * @brief Input one byte of a DGS stream (STRFMT_DGS).
 *
 * Other data in the stream (NMEA, RTCM3, other Allystar messages) is skipped.
 * A complete, usable L6 frame is copied to rtcm->buff and routed by its L6
 * header like the UBX / SBF L6 messages (decode_qzss_l6frame()), with
 * raw->l6tag and raw->time set from the frame week and time of week. Frames
 * flagged week / time of week not confirmed are dropped.
 *
 * @param[in,out] raw   Receiver raw data control struct.
 * @param[in,out] rtcm  RTCM control struct; receives the L6 frame and MADOCA-PPP SSR.
 * @param[in]     data  Stream data (1 byte).
 * @return 10: CLAS frame, 15: MADOCA SSR decoded, 16: MADOCA iono frame,
 *         17: QZNMA frame, 0: no message, -1: frame with a Reed-Solomon failure.
 */
int input_dgs(raw_t* raw, rtcm_t* rtcm, uint8_t data);

/*============================================================================
 * Quectel QGC Protocol (LG29xP / LGx80P)
 *===========================================================================*/

#define QGC_SYNC1 0x51           /* QGC frame sync code 1 ('Q') */
#define QGC_SYNC2 0x47           /* QGC frame sync code 2 ('G') */
#define QGC_HDR_LEN 6            /* sync(2) + group(1) + number(1) + length(2) */
#define QGC_HAS_MAXMSG (53 * 32) /* decoded Galileo HAS message, 32 pages of 53 bytes (bytes) */

/**
 * @brief Check the header of a (partial) QGC frame and give its length.
 *
 * Only the messages the decoder knows are accepted (group/number pairs of the
 * raw L6 / PPP-B2b / HAS and navigation messages), and the raw messages must
 * have their fixed payload lengths, so the "QG" inside NMEA ($GQGSV) is
 * rejected within the header.
 *
 * @param[in] buff   Frame bytes starting at the sync.
 * @param[in] nbyte  Number of bytes available in buff.
 * @return Total frame length including header and checksum (bytes), 0 when more
 *         bytes are needed to decide, -1 when buff does not start a QGC frame.
 */
int qgc_frame_len(const uint8_t* buff, int nbyte);

/**
 * @brief Verify the checksum of a complete QGC frame.
 *
 * The checksum is the 8-bit Fletcher sum (as UBX) over group, number, length
 * and payload.
 *
 * @param[in] frame  Complete frame starting at the sync.
 * @param[in] len    Frame length from qgc_frame_len() (bytes).
 * @return 1 if the checksum matches, 0 otherwise.
 */
int qgc_frame_ok(const uint8_t* frame, int len);

/**
 * @brief Decode the time of a QGC NAV-TIME (0x08 0x21) payload.
 * @param[in]  payload  NAV-TIME payload (48 bytes, after the 6-byte header).
 * @param[out] time     GPS time from week number and time of week.
 * @return 1 if the receiver reports the time as synchronized with the satellites, 0 otherwise.
 */
int qgc_navtime(const uint8_t* payload, gtime_t* time);

/**
 * @brief Get the Galileo HAS message staged by the last input_qgc() return of 18.
 * @param[in]  raw    Receiver raw data control struct (format STRFMT_QGC).
 * @param[out] nbyte  Message length (bytes, 53 per page).
 * @return Decoded HAS message (MT1 header + body), NULL if none is staged.
 */
const uint8_t* qgc_has_msg(const raw_t* raw, int* nbyte);

/**
 * @brief Input one byte of a Quectel LG290P stream (STRFMT_QGC).
 *
 * The receiver mixes NMEA, RTCM3 and QGC binary frames on one port. RTCM3
 * frames are decoded with rtcm and their observations, ephemerides and station
 * data copied to raw, so the caller reads them as for any receiver format; NMEA
 * is skipped. QGC frames:
 *   - NAV-TIME sets raw->time and rtcm->time, and tags the frames below.
 *   - QZSS L6: a frame that passed Reed-Solomon is copied to rtcm->buff and
 *     routed by its L6 header (decode_qzss_l6frame()).
 *   - PPP-B2b: the 486-bit message is staged in raw->b2b_msg/b2b_prn/b2b_time.
 *   - Galileo HAS: the receiver outputs the Reed-Solomon decoded message; it is
 *     staged for qgc_has_msg() with raw->has_prn/has_time.
 *
 * @param[in,out] raw   Receiver raw data control struct (init_raw(raw, STRFMT_QGC)).
 * @param[in,out] rtcm  RTCM control struct (init_rtcm()); decodes the RTCM3 frames and receives
 *                      the L6 frame and MADOCA-PPP SSR.
 * @param[in]     data  Stream data (1 byte).
 * @return 1: observation, 2: ephemeris, 5: station data, 10: CLAS frame, 14: PPP-B2b message,
 *         15: MADOCA SSR decoded, 16: MADOCA iono frame, 17: QZNMA frame, 18: HAS message,
 *         0: no message, -1: error (checksum, Reed-Solomon failure).
 */
int input_qgc(raw_t* raw, rtcm_t* rtcm, uint8_t data);

/*============================================================================
 * Receiver-Specific Initialization Functions
 *===========================================================================*/

int init_rt17(raw_t* raw);
void free_rt17(raw_t* raw);
/**
 * @brief Allocate the Quectel QGC receiver dependent data (raw->rcv_data).
 * @param[in,out] raw  Receiver raw data control struct
 * @return 1 on success, 0 on allocation error.
 */
int init_qgc(raw_t* raw);
/**
 * @brief Free the Quectel QGC receiver dependent data.
 * @param[in,out] raw  Receiver raw data control struct
 */
void free_qgc(raw_t* raw);

/*============================================================================
 * Receiver-Specific Decoder Functions (byte-by-byte input)
 *===========================================================================*/

int input_oem4(raw_t* raw, uint8_t data);
int input_oem3(raw_t* raw, uint8_t data);
int input_ubx(raw_t* raw, rtcm_t* rtcm, uint8_t data);
int input_ss2(raw_t* raw, uint8_t data);
int input_cres(raw_t* raw, uint8_t data);
int input_stq(raw_t* raw, uint8_t data);
int input_javad(raw_t* raw, uint8_t data);
int input_nvs(raw_t* raw, uint8_t data);
int input_bnx(raw_t* raw, uint8_t data);
int input_rt17(raw_t* raw, uint8_t data);
int input_sbf(raw_t* raw, rtcm_t* rtcm, uint8_t data);

/**
 * @brief Whether the SBF decoder can output an observation code (#653).
 *
 * Tells what the SBF format and the decoder can deliver, not what a receiver
 * model tracks: GPS L2W is in the table for a unit without L2P as well.
 *
 * @param[in] sys   Satellite system (SYS_???)
 * @param[in] code  Observation code (CODE_???)
 * @return 1: a signal of the SBF signal table has this code, 0: none has
 */
int sbf_has_code(int sys, uint8_t code);

/*============================================================================
 * Receiver-Specific Decoder Functions (file input)
 *===========================================================================*/

int input_oem4f(raw_t* raw, FILE* fp);
int input_oem3f(raw_t* raw, FILE* fp);
int input_ubxf(raw_t* raw, rtcm_t* rtcm, FILE* fp);
int input_ss2f(raw_t* raw, FILE* fp);
int input_cresf(raw_t* raw, FILE* fp);
int input_stqf(raw_t* raw, FILE* fp);
int input_javadf(raw_t* raw, FILE* fp);
int input_nvsf(raw_t* raw, FILE* fp);
int input_bnxf(raw_t* raw, FILE* fp);
int input_rt17f(raw_t* raw, FILE* fp);
int input_sbff(raw_t* raw, rtcm_t* rtcm, FILE* fp);
/**
 * @brief Input a Quectel QGC / RTCM3 stream from file (see input_qgc()).
 * @param[in,out] raw   Receiver raw data control struct
 * @param[in,out] rtcm  RTCM control struct of the RTCM3 part
 * @param[in]     fp    File pointer
 * @return Status as input_qgc(), -2 at the end of the file.
 */
int input_qgcf(raw_t* raw, rtcm_t* rtcm, FILE* fp);

/*============================================================================
 * BINEX File Reading Functions
 *===========================================================================*/

/**
 * @brief Read BINEX observation/navigation data from file(s).
 * @param[in]     file  File path (supports wildcards)
 * @param[in]     rcv   Receiver number (1:rover, 2:base)
 * @param[in]     ts    Start time (ts.time==0: no limit)
 * @param[in]     te    End time (te.time==0: no limit)
 * @param[in]     tint  Time interval (0: all)
 * @param[in]     opt   RINEX options string
 * @param[in,out] obs   Observation data
 * @param[in,out] nav   Navigation data
 * @param[in,out] sta   Station information (NULL: not output)
 * @param[in]     popt  Processing options (for navsys filtering)
 * @return Status (-1:error, 0:no data, 1:ok)
 */
int readbnxt(const char* file, int rcv, gtime_t ts, gtime_t te, double tint, const char* opt, obs_t* obs, nav_t* nav,
             sta_t* sta, const prcopt_t* popt);

/*============================================================================
 * Message Generation Functions
 *===========================================================================*/

int gen_ubx(const char* msg, uint8_t* buff);
int gen_stq(const char* msg, uint8_t* buff);
int gen_nvs(const char* msg, uint8_t* buff);

#ifdef __cplusplus
}
#endif

#endif /* MRTK_RCVRAW_H */
