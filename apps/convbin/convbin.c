/*------------------------------------------------------------------------------
 * convbin.c : convert receiver binary log file to RINEX obs/nav, SBAS messages
 *
 * Copyright (C) 2026 H.SHIONO (MRTKLIB Project)
 * Copyright (C) 2007-2020 T.TAKASU
 *
 * SPDX-License-Identifier: BSD-2-Clause
 *----------------------------------------------------------------------------*/
/**
 * @file convbin.c
 * @brief CLI application to convert receiver binary log to RINEX.
 *
 * version : $Revision: 1.1 $ $Date: 2008/07/17 22:13:04 $
 * history : 2008/06/22 1.0 new
 *           2009/06/17 1.1 support glonass
 *           2009/12/19 1.2 fix bug on disable of glonass
 *                          fix bug on inproper header for rtcm2 and rtcm3
 *           2010/07/18 1.3 add option -v, -t, -h, -x
 *           2011/01/15 1.4 add option -ro, -hc, -hm, -hn, -ht, -ho, -hr, -ha,
 *                            -hp, -hd, -y, -c, -q
 *                          support gw10 and javad receiver, galileo, qzss
 *                          support rinex file name convention
 *           2012/10/22 1.5 add option -scan, -oi, -ot, -ol
 *                          change default rinex version to 2.11
 *                          fix bug on default output directory (/ -> .)
 *                          support galileo nav (LNAV) output
 *                          support compass
 *           2012/11/19 1.6 fix bug on setting code mask in rinex options
 *           2013/02/18 1.7 support binex
 *           2013/05/19 1.8 support auto format for file path with wild-card
 *           2014/02/08 1.9 add option -span -trace -mask
 *           2014/08/26 1.10 add Trimble RT17 support
 *           2014/12/26 1.11 add option -nomask
 *           2016/01/23 1.12 enable septentrio
 *           2016/05/25 1.13 fix bug on initializing output file paths in
 *                           convbin()
 *           2016/06/09 1.14 fix bug on output file with -v 3.02
 *           2016/07/01 1.15 support log format CMR/CMR+
 *           2016/07/31 1.16 add option -halfc
 *           2017/05/26 1.17 add input format tersus
 *           2017/06/06 1.18 fix bug on output beidou and irnss nav files
 *                           add option -tt
 *           2018/10/10 1.19 default options are changed.
 *                             scan input file: off - on
 *                             number of freq: 2 -> 3
 *                           add option -noscan
 *           2020/11/30 1.20 include NavIC in default systems
 *                           force option -scan
 *                           delete option -noscan
 *                           surppress warnings
 */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "mrtklib/mrtk_cli.h"
#include "mrtklib/mrtk_context.h"
#include "mrtklib/rtklib.h"

#define PRGNAME "CONVBIN"
#define TRACEFILE "convbin.trace"
#define NOUTFILE 9 /* number of output files */

/* long-option aliases -------------------------------------------------------*/
/* Note: -h is reserved for the RINEX HNAV output file in this subcommand,
 * so we do not map --help to -h. --help is recognized explicitly below. */
static const mrtk_optmap_t opt_aliases[] = {
    {"--start", "-ts"}, {"--end", "-te"}, {"--interval", "-ti"}, {"--freq", "-f"},
    {"--output", "-o"}, {"--nav", "-n"},  {"--trace", "-trace"}, {NULL, NULL},
};

/* help text -----------------------------------------------------------------*/
static const char* help[] = {
    "mrtk convert: convert receiver binary log to RINEX (convbin)",
    "",
    "Usage: mrtk convert [OPTIONS] FILE",
    "",
    "  Convert RTCM, receiver raw-data logs, and RINEX files to RINEX OBS/NAV",
    "  and SBAS/LEX message files (RTKLIB SBAS/LEX message format).",
    "  Supported inputs:",
    "",
    "    RTCM 2                : Type 1, 3, 9, 14, 16, 17, 18, 19, 22",
    "    RTCM 3                : Type 1002, 1004, 1005, 1006, 1010, 1012, 1019, 1020",
    "                            Type 1071-1127 (MSM except for compact msg)",
    "    NovAtel OEMV/4,OEMStar: RANGECMPB, RANGEB, RAWEPHEMB, IONUTCB, RAWWASSFRAMEB",
    "    NovAtel OEM3          : RGEB, REGD, REPB, FRMB, IONB, UTCB",
    "    u-blox LEA-4T/5T/6T   : RXM-RAW, RXM-SFRB",
    "    NovAtel Superstar II  : ID#20, ID#21, ID#22, ID#23, ID#67",
    "    Hemisphere            : BIN76, BIN80, BIN94, BIN95, BIN96",
    "    SkyTraq S1315F        : msg0xDD, msg0xE0, msg0xDC",
    "    GW10                  : msg0x08, msg0x03, msg0x27, msg0x20",
    "    Javad                 : [R*],[r*],[*R],[*r],[P*],[p*],[*P],[*p],[D*],[*d],",
    "                            [E*],[*E],[F*],[TC],[GE],[NE],[EN],[QE],[UO],[IO],[WD]",
    "    NVS                   : BINR",
    "    BINEX                 : big-endian, regular CRC, forward record (0xE2)",
    "                            0x01-01,0x01-02,0x01-03,0x01-04,0x01-06,0x7f-05",
    "    Trimble               : RT17",
    "    Septentrio            : SBF",
    "    RINEX                 : OBS, NAV, GNAV, HNAV, LNAV, QNAV",
    "",
    "Options:",
    "  FILE                       Input receiver binary log file",
    "  -ts, --start Y/M/D H:M:S   Start time                            [all]",
    "  -te, --end   Y/M/D H:M:S   End time                              [all]",
    "  -tr  Y/M/D H:M:S           Approximated time for RTCM",
    "  -ti, --interval SEC        Observation data interval (s)         [all]",
    "  -tt  TTOL                  Observation epoch tolerance (s)       [0.005]",
    "  -span H                    Time span (h)                         [all]",
    "  -r   FORMAT                Log format type:",
    "                               rtcm2  rtcm3  nov  oem3  ubx  ss2",
    "                               hemis  stq    javad nvs binex rt17 sbf  qgc",
    "                               rinex",
    "  -ro  OPT                   Receiver-dependent options",
    "  -f,  --freq N              Number of frequencies                 [5]",
    "  -hc  COMMENT               RINEX header: comment line",
    "  -hm  MARKER                RINEX header: marker name",
    "  -hn  MARKNO                RINEX header: marker number",
    "  -ht  MARKTYPE              RINEX header: marker type",
    "  -ho  OBSERVER              RINEX header: observer/agency (sep '/')",
    "  -hr  REC                   RINEX header: receiver no/type/ver (sep '/')",
    "  -ha  ANT                   RINEX header: antenna no/type (sep '/')",
    "  -hp  POS                   RINEX header: approx position x/y/z (sep '/')",
    "  -hd  DELTA                 RINEX header: antenna delta h/e/n (sep '/')",
    "  -v   VER                   RINEX version                         [3.04]",
    "                             NAV output requires RINEX 2 or 3.",
    "                             For RINEX 4 OBS only, specify -o OFILE.",
    "  -od                        Include doppler in RINEX OBS          [on]",
    "  -os                        Include SNR in RINEX OBS              [on]",
    "  -oi                        Include iono correction in NAV header [off]",
    "  -ot                        Include time correction in NAV header [off]",
    "  -ol                        Include leap seconds in NAV header    [off]",
    "  -halfc                     Half-cycle ambiguity correction       [off]",
    "  -mask  SIG[,...]           Signal mask (sig={G|R|E|J|S|C|I}L{1C|1P|...})",
    "  -nomask SIG[,...]          Signal no-mask (same syntax as -mask)",
    "  -x   SAT                   Exclude satellite",
    "  -y   SYS                   Exclude system (G/R/E/J/S/C/I)",
    "  -d   DIR                   Output directory                      [input dir]",
    "  -c   STAID                 Use RINEX file name convention        [off]",
    "  -o,  --output OFILE        Output RINEX OBS file",
    "  -n,  --nav    NFILE        Output RINEX NAV file",
    "  -g   GFILE                 Output RINEX GNAV file",
    "  -h   HFILE                 Output RINEX HNAV file (NOT a help flag)",
    "  -q   QFILE                 Output RINEX QNAV file",
    "  -l   LFILE                 Output RINEX LNAV file",
    "  -b   CFILE                 Output RINEX CNAV file",
    "  -i   IFILE                 Output RINEX INAV file",
    "  -s   SFILE                 Output SBAS message file",
    "  -trace, --trace LEVEL      Trace level                           [off]",
    "  --help                     Show this help",
    "                               (-h is the HNAV output flag, not help)",
    "",
    "  If no output file is specified, defaults are used: <file>.obs, <file>.nav,",
    "  <file>.gnav, <file>.hnav, <file>.qnav, <file>.lnav, <file>.cnav,",
    "  <file>.inav, <file>.sbs. For RTCM input use -tr to set the approximate log",
    "  start time; otherwise the week number comes from the time-tag file or the",
    "  log's last-modified time.",
    "",
    "  If the receiver type is not given, it is inferred from the file extension:",
    "    *.rtcm2 *.rtcm3 *.gps *.ubx *.log *.bin *.stq *.jps *.bnx *.binex",
    "    *.rt17 *.sbf *.qgc *.obs *.*o *.rnx *.nav *.*n",
    "",
    "Examples:",
    "  mrtk convert --start 2024/01/15 00:00:00 -r ubx -o out.obs raw.ubx",
    "  mrtk convert -r sbf --interval 1 --output rover.obs --nav rover.nav rover.sbf",
    NULL,
};
/* print help ----------------------------------------------------------------*/
static void printhelp(void) {
    int i;
    for (i = 0; help[i]; i++) {
        fprintf(stderr, "%s\n", help[i]);
    }
    exit(0);
}
/* convert main --------------------------------------------------------------*/
static int convbin(int format, rnxopt_t* opt, const char* ifile, char** file, char* dir) {
    int i, def;
    static char work[1024], ofile_[NOUTFILE][1024] = {"", "", "", "", "", "", "", "", ""};
    char ifile_[1024], *ofile[NOUTFILE], *p;
    char* extnav = (opt->rnxver <= 299 || opt->navsys == SYS_GPS) ? "N" : "P";
    char* extlog = "sbs";

    /* replace wild-card (*) in input file by 0 */
    strcpy(ifile_, ifile);
    for (p = ifile_; *p; p++)
        if (*p == '*') *p = '0';

    def = !file[0] && !file[1] && !file[2] && !file[3] && !file[4] && !file[5] && !file[6] && !file[7] && !file[8];

    for (i = 0; i < NOUTFILE; i++) ofile[i] = ofile_[i];

    if (file[0])
        strcpy(ofile[0], file[0]);
    else if (*opt->staid) {
        strcpy(ofile[0], "%r%n0.%yO");
    } else if (def) {
        strcpy(ofile[0], ifile_);
        if ((p = strrchr(ofile[0], '.')))
            strcpy(p, ".obs");
        else
            strcat(ofile[0], ".obs");
    }
    if (file[1])
        strcpy(ofile[1], file[1]);
    else if (*opt->staid) {
        strcpy(ofile[1], "%r%n0.%y");
        strcat(ofile[1], extnav);
    } else if (def) {
        strcpy(ofile[1], ifile_);
        if ((p = strrchr(ofile[1], '.')))
            strcpy(p, ".nav");
        else
            strcat(ofile[1], ".nav");
    }
    if (file[2])
        strcpy(ofile[2], file[2]);
    else if (opt->rnxver <= 299 && *opt->staid) {
        strcpy(ofile[2], "%r%n0.%yG");
    } else if (opt->rnxver <= 299 && def) {
        strcpy(ofile[2], ifile_);
        if ((p = strrchr(ofile[2], '.')))
            strcpy(p, ".gnav");
        else
            strcat(ofile[2], ".gnav");
    }
    if (file[3])
        strcpy(ofile[3], file[3]);
    else if (opt->rnxver <= 299 && *opt->staid) {
        strcpy(ofile[3], "%r%n0.%yH");
    } else if (opt->rnxver <= 299 && def) {
        strcpy(ofile[3], ifile_);
        if ((p = strrchr(ofile[3], '.')))
            strcpy(p, ".hnav");
        else
            strcat(ofile[3], ".hnav");
    }
    if (file[4])
        strcpy(ofile[4], file[4]);
    else if (opt->rnxver <= 299 && *opt->staid) {
        strcpy(ofile[4], "%r%n0.%yQ");
    } else if (opt->rnxver <= 299 && def) {
        strcpy(ofile[4], ifile_);
        if ((p = strrchr(ofile[4], '.')))
            strcpy(p, ".qnav");
        else
            strcat(ofile[4], ".qnav");
    }
    if (file[5])
        strcpy(ofile[5], file[5]);
    else if (opt->rnxver <= 299 && *opt->staid) {
        strcpy(ofile[5], "%r%n0.%yL");
    } else if (opt->rnxver <= 299 && def) {
        strcpy(ofile[5], ifile_);
        if ((p = strrchr(ofile[5], '.')))
            strcpy(p, ".lnav");
        else
            strcat(ofile[5], ".lnav");
    }
    if (file[6])
        strcpy(ofile[6], file[6]);
    else if (opt->rnxver <= 299 && *opt->staid) {
        strcpy(ofile[6], "%r%n0.%yC");
    } else if (opt->rnxver <= 299 && def) {
        strcpy(ofile[6], ifile_);
        if ((p = strrchr(ofile[6], '.')))
            strcpy(p, ".cnav");
        else
            strcat(ofile[6], ".cnav");
    }
    if (file[7])
        strcpy(ofile[7], file[7]);
    else if (opt->rnxver <= 299 && *opt->staid) {
        strcpy(ofile[7], "%r%n0.%yI");
    } else if (opt->rnxver <= 299 && def) {
        strcpy(ofile[7], ifile_);
        if ((p = strrchr(ofile[7], '.')))
            strcpy(p, ".inav");
        else
            strcat(ofile[7], ".inav");
    }
    if (file[8])
        strcpy(ofile[8], file[8]);
    else if (*opt->staid) {
        strcpy(ofile[8], "%r%n0_%y.");
        strcat(ofile[8], extlog);
    } else if (def) {
        strcpy(ofile[8], ifile_);
        if ((p = strrchr(ofile[8], '.')))
            strcpy(p, ".");
        else
            strcat(ofile[8], ".");
        strcat(ofile[8], extlog);
    }
    for (i = 0; i < NOUTFILE; i++) {
        if (!*dir || !*ofile[i]) continue;
        if ((p = strrchr(ofile[i], FILEPATHSEP)))
            strcpy(work, p + 1);
        else
            strcpy(work, ofile[i]);
        sprintf(ofile[i], "%s%c%s", dir, FILEPATHSEP, work);
    }
    fprintf(stderr, "input file  : %s (%s)\n", ifile, formatstrs[format]);

    if (*ofile[0]) fprintf(stderr, "->rinex obs : %s\n", ofile[0]);
    if (*ofile[1]) fprintf(stderr, "->rinex nav : %s\n", ofile[1]);
    if (*ofile[2]) fprintf(stderr, "->rinex gnav: %s\n", ofile[2]);
    if (*ofile[3]) fprintf(stderr, "->rinex hnav: %s\n", ofile[3]);
    if (*ofile[4]) fprintf(stderr, "->rinex qnav: %s\n", ofile[4]);
    if (*ofile[5]) fprintf(stderr, "->rinex lnav: %s\n", ofile[5]);
    if (*ofile[6]) fprintf(stderr, "->rinex cnav: %s\n", ofile[6]);
    if (*ofile[7]) fprintf(stderr, "->rinex inav: %s\n", ofile[7]);
    if (*ofile[8]) fprintf(stderr, "->sbas log  : %s\n", ofile[8]);

    if (!convrnx(format, opt, ifile, ofile)) {
        fprintf(stderr, "\n");
        return -1;
    }
    fprintf(stderr, "\n");
    return 0;
}
/* set signal mask -----------------------------------------------------------*/
static void setmask(const char* argv, rnxopt_t* opt, int mask) {
    char buff[1024], *p;
    int i, code;

    strcpy(buff, argv);
    for (p = strtok(buff, ","); p; p = strtok(NULL, ",")) {
        if (strlen(p) < 4 || p[1] != 'L') continue;
        if (p[0] == 'G')
            i = 0;
        else if (p[0] == 'R')
            i = 1;
        else if (p[0] == 'E')
            i = 2;
        else if (p[0] == 'J')
            i = 3;
        else if (p[0] == 'S')
            i = 4;
        else if (p[0] == 'C')
            i = 5;
        else if (p[0] == 'I')
            i = 6;
        else
            continue;
        if ((code = obs2code(p + 2))) {
            opt->mask[i][code - 1] = mask ? '1' : '0';
        }
    }
}
/* get start time of input file -----------------------------------------------*/
static int get_filetime(const char* file, gtime_t* time) {
    FILE* fp;
    struct stat st;
    struct tm* tm;
    uint32_t time_time;
    double time_sec;
    uint8_t buff[64];
    double ep[6];
    char path[1024], *paths[1], path_tag[1024];

    paths[0] = path;

    if (!expath(file, paths, 1)) return 0;

    /* get start time of time-tag file */
    sprintf(path_tag, "%.1019s.tag", path);
    if ((fp = fopen(path_tag, "rb"))) {
        if (fread(buff, 64, 1, fp) == 1 && !strncmp((char*)buff, "TIMETAG", 7) && fread(&time_time, 4, 1, fp) == 1) {
            time->time = time_time;
            time->sec = (fread(&time_sec, sizeof(double), 1, fp) == 1) ? time_sec : 0.0;
            fclose(fp);
            return 1;
        }
        fclose(fp);
    }
    /* get modified time of input file */
    if (!stat(path, &st) && (tm = gmtime(&st.st_mtime))) {
        ep[0] = tm->tm_year + 1900;
        ep[1] = tm->tm_mon + 1;
        ep[2] = tm->tm_mday;
        ep[3] = tm->tm_hour;
        ep[4] = tm->tm_min;
        ep[5] = tm->tm_sec;
        *time = utc2gpst(epoch2time(ep));
        return 1;
    }
    return 0;
}
/* parse command line options ------------------------------------------------*/
static int cmdopts(int argc, char** argv, rnxopt_t* opt, char** ifile, char** ofile, char** dir, int* trace) {
    double eps[] = {1980, 1, 1, 0, 0, 0}, epe[] = {2037, 12, 31, 0, 0, 0};
    double epr[] = {2010, 1, 1, 0, 0, 0}, span = 0.0;
    int i, j, k, sat, nf = 5, nc = 2, format = -1;
    char *p, *sys, *fmt = "", *paths[1], path[1024], buff[256];

    opt->rnxver = 304;
    opt->obstype = OBSTYPE_PR | OBSTYPE_CP | OBSTYPE_DOP | OBSTYPE_SNR;
    opt->navsys = SYS_GPS | SYS_GLO | SYS_GAL | SYS_QZS | SYS_SBS | SYS_CMP | SYS_IRN;

    for (i = 0; i < 7; i++)
        for (j = 0; j < MAXCODE; j++) opt->mask[i][j] = '1';

    /* translate --long flags to their -short aliases before parsing */
    mrtk_normalize_args(argc, argv, opt_aliases);

    for (i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--help")) {
            printhelp();
        } else if (!strcmp(argv[i], "-ts") && i + 2 < argc) {
            sscanf(argv[++i], "%lf/%lf/%lf", eps, eps + 1, eps + 2);
            sscanf(argv[++i], "%lf:%lf:%lf", eps + 3, eps + 4, eps + 5);
            opt->ts = epoch2time(eps);
        } else if (!strcmp(argv[i], "-te") && i + 2 < argc) {
            sscanf(argv[++i], "%lf/%lf/%lf", epe, epe + 1, epe + 2);
            sscanf(argv[++i], "%lf:%lf:%lf", epe + 3, epe + 4, epe + 5);
            opt->te = epoch2time(epe);
        } else if (!strcmp(argv[i], "-tr") && i + 2 < argc) {
            sscanf(argv[++i], "%lf/%lf/%lf", epr, epr + 1, epr + 2);
            sscanf(argv[++i], "%lf:%lf:%lf", epr + 3, epr + 4, epr + 5);
            opt->trtcm = epoch2time(epr);
        } else if (!strcmp(argv[i], "-ti") && i + 1 < argc) {
            opt->tint = atof(argv[++i]);
        } else if (!strcmp(argv[i], "-tt") && i + 1 < argc) {
            opt->ttol = atof(argv[++i]);
        } else if (!strcmp(argv[i], "-span") && i + 1 < argc) {
            span = atof(argv[++i]);
        } else if (!strcmp(argv[i], "-r") && i + 1 < argc) {
            fmt = argv[++i];
        } else if (!strcmp(argv[i], "-ro") && i + 1 < argc) {
            strcpy(opt->rcvopt, argv[++i]);
        } else if (!strcmp(argv[i], "-f") && i + 1 < argc) {
            nf = atoi(argv[++i]);
        } else if (!strcmp(argv[i], "-hc") && i + 1 < argc) {
            if (nc < MAXCOMMENT) strcpy(opt->comment[nc++], argv[++i]);
        } else if (!strcmp(argv[i], "-hm") && i + 1 < argc) {
            strcpy(opt->marker, argv[++i]);
        } else if (!strcmp(argv[i], "-hn") && i + 1 < argc) {
            strcpy(opt->markerno, argv[++i]);
        } else if (!strcmp(argv[i], "-ht") && i + 1 < argc) {
            strcpy(opt->markertype, argv[++i]);
        } else if (!strcmp(argv[i], "-ho") && i + 1 < argc) {
            strcpy(buff, argv[++i]);
            for (j = 0, p = strtok(buff, "/"); j < 2 && p; j++, p = strtok(NULL, "/")) {
                strcpy(opt->name[j], p);
            }
        } else if (!strcmp(argv[i], "-hr") && i + 1 < argc) {
            strcpy(buff, argv[++i]);
            for (j = 0, p = strtok(buff, "/"); j < 3 && p; j++, p = strtok(NULL, "/")) {
                strcpy(opt->rec[j], p);
            }
        } else if (!strcmp(argv[i], "-ha") && i + 1 < argc) {
            strcpy(buff, argv[++i]);
            for (j = 0, p = strtok(buff, "/"); j < 3 && p; j++, p = strtok(NULL, "/")) {
                strcpy(opt->ant[j], p);
            }
        } else if (!strcmp(argv[i], "-hp") && i + 1 < argc) {
            strcpy(buff, argv[++i]);
            for (j = 0, p = strtok(buff, "/"); j < 3 && p; j++, p = strtok(NULL, "/")) {
                opt->apppos[j] = atof(p);
            }
        } else if (!strcmp(argv[i], "-hd") && i + 1 < argc) {
            strcpy(buff, argv[++i]);
            for (j = 0, p = strtok(buff, "/"); j < 3 && p; j++, p = strtok(NULL, "/")) {
                opt->antdel[j] = atof(p);
            }
        } else if (!strcmp(argv[i], "-v") && i + 1 < argc) {
            opt->rnxver = (int)(atof(argv[++i]) * 100.0);
        } else if (!strcmp(argv[i], "-od")) {
            opt->obstype |= OBSTYPE_DOP;
        } else if (!strcmp(argv[i], "-os")) {
            opt->obstype |= OBSTYPE_SNR;
        } else if (!strcmp(argv[i], "-oi")) {
            opt->outiono = 1;
        } else if (!strcmp(argv[i], "-ot")) {
            opt->outtime = 1;
        } else if (!strcmp(argv[i], "-ol")) {
            opt->outleaps = 1;
        } else if (!strcmp(argv[i], "-scan")) {
            /* obsolute */;
        } else if (!strcmp(argv[i], "-halfc")) {
            opt->halfcyc = 1;
        } else if (!strcmp(argv[i], "-mask") && i + 1 < argc) {
            for (j = 0; j < 7; j++)
                for (k = 0; k < MAXCODE; k++) opt->mask[j][k] = '0';
            setmask(argv[++i], opt, 1);
        } else if (!strcmp(argv[i], "-nomask") && i + 1 < argc) {
            setmask(argv[++i], opt, 0);
        } else if (!strcmp(argv[i], "-x") && i + 1 < argc) {
            if ((sat = satid2no(argv[++i]))) opt->exsats[sat - 1] = 1;
        } else if (!strcmp(argv[i], "-y") && i + 1 < argc) {
            sys = argv[++i];
            if (!strcmp(sys, "G"))
                opt->navsys &= ~SYS_GPS;
            else if (!strcmp(sys, "R"))
                opt->navsys &= ~SYS_GLO;
            else if (!strcmp(sys, "E"))
                opt->navsys &= ~SYS_GAL;
            else if (!strcmp(sys, "J"))
                opt->navsys &= ~SYS_QZS;
            else if (!strcmp(sys, "S"))
                opt->navsys &= ~SYS_SBS;
            else if (!strcmp(sys, "C"))
                opt->navsys &= ~SYS_CMP;
            else if (!strcmp(sys, "I"))
                opt->navsys &= ~SYS_IRN;
        } else if (!strcmp(argv[i], "-d") && i + 1 < argc) {
            *dir = argv[++i];
        } else if (!strcmp(argv[i], "-c") && i + 1 < argc) {
            strcpy(opt->staid, argv[++i]);
        } else if (!strcmp(argv[i], "-o") && i + 1 < argc)
            ofile[0] = argv[++i];
        else if (!strcmp(argv[i], "-n") && i + 1 < argc)
            ofile[1] = argv[++i];
        else if (!strcmp(argv[i], "-g") && i + 1 < argc)
            ofile[2] = argv[++i];
        else if (!strcmp(argv[i], "-h") && i + 1 < argc)
            ofile[3] = argv[++i];
        else if (!strcmp(argv[i], "-q") && i + 1 < argc)
            ofile[4] = argv[++i];
        else if (!strcmp(argv[i], "-l") && i + 1 < argc)
            ofile[5] = argv[++i];
        else if (!strcmp(argv[i], "-b") && i + 1 < argc)
            ofile[6] = argv[++i];
        else if (!strcmp(argv[i], "-i") && i + 1 < argc)
            ofile[7] = argv[++i];
        else if (!strcmp(argv[i], "-s") && i + 1 < argc)
            ofile[8] = argv[++i];
        else if (!strcmp(argv[i], "-trace") && i + 1 < argc) {
            *trace = atoi(argv[++i]);
        } else if (!strncmp(argv[i], "-", 1))
            printhelp();

        else
            *ifile = argv[i];
    }
    if (span > 0.0 && opt->ts.time) {
        opt->te = timeadd(opt->ts, span * 3600.0 - 1e-3);
    }
    if (nf >= 1) opt->freqtype |= FREQTYPE_L1;
    if (nf >= 2) opt->freqtype |= FREQTYPE_L2;
    if (nf >= 3) opt->freqtype |= FREQTYPE_L3;
    if (nf >= 4) opt->freqtype |= FREQTYPE_L4;
    if (nf >= 5) opt->freqtype |= FREQTYPE_L5;

    if (!opt->trtcm.time) {
        get_filetime(*ifile, &opt->trtcm);
    }
    if (*fmt) {
        if (!strcmp(fmt, "rtcm2"))
            format = STRFMT_RTCM2;
        else if (!strcmp(fmt, "rtcm3"))
            format = STRFMT_RTCM3;
        else if (!strcmp(fmt, "nov"))
            format = STRFMT_OEM4;
        else if (!strcmp(fmt, "oem3"))
            format = STRFMT_OEM3;
        else if (!strcmp(fmt, "ubx"))
            format = STRFMT_UBX;
        else if (!strcmp(fmt, "ss2"))
            format = STRFMT_SS2;
        else if (!strcmp(fmt, "hemis"))
            format = STRFMT_CRES;
        else if (!strcmp(fmt, "stq"))
            format = STRFMT_STQ;
        else if (!strcmp(fmt, "javad"))
            format = STRFMT_JAVAD;
        else if (!strcmp(fmt, "nvs"))
            format = STRFMT_NVS;
        else if (!strcmp(fmt, "binex"))
            format = STRFMT_BINEX;
        else if (!strcmp(fmt, "rt17"))
            format = STRFMT_RT17;
        else if (!strcmp(fmt, "sbf"))
            format = STRFMT_SEPT;
        else if (!strcmp(fmt, "qgc"))
            format = STRFMT_QGC;
        else if (!strcmp(fmt, "rinex"))
            format = STRFMT_RINEX;
    } else {
        paths[0] = path;
        if (!expath(*ifile, paths, 1) || !(p = strrchr(path, '.'))) return -1;
        if (!strcmp(p, ".rtcm2"))
            format = STRFMT_RTCM2;
        else if (!strcmp(p, ".rtcm3"))
            format = STRFMT_RTCM3;
        else if (!strcmp(p, ".gps"))
            format = STRFMT_OEM4;
        else if (!strcmp(p, ".ubx"))
            format = STRFMT_UBX;
        else if (!strcmp(p, ".log"))
            format = STRFMT_SS2;
        else if (!strcmp(p, ".bin"))
            format = STRFMT_CRES;
        else if (!strcmp(p, ".stq"))
            format = STRFMT_STQ;
        else if (!strcmp(p, ".jps"))
            format = STRFMT_JAVAD;
        else if (!strcmp(p, ".bnx"))
            format = STRFMT_BINEX;
        else if (!strcmp(p, ".binex"))
            format = STRFMT_BINEX;
        else if (!strcmp(p, ".rt17"))
            format = STRFMT_RT17;
        else if (!strcmp(p, ".sbf"))
            format = STRFMT_SEPT;
        else if (!strcmp(p, ".qgc"))
            format = STRFMT_QGC;
        else if (!strcmp(p, ".obs"))
            format = STRFMT_RINEX;
        else if (!strcmp(p + 3, "o"))
            format = STRFMT_RINEX;
        else if (!strcmp(p + 3, "O"))
            format = STRFMT_RINEX;
        else if (!strcmp(p, ".rnx"))
            format = STRFMT_RINEX;
        else if (!strcmp(p, ".nav"))
            format = STRFMT_RINEX;
        else if (!strcmp(p + 3, "n"))
            format = STRFMT_RINEX;
        else if (!strcmp(p + 3, "N"))
            format = STRFMT_RINEX;
    }
    return format;
}
/* main ----------------------------------------------------------------------*/
int mrtk_convert(int argc, char** argv) {
    mrtk_ctx_t* ctx = NULL;
    rnxopt_t opt = {{0}};
    int format, trace = 0, stat;
    char *ifile = "", *ofile[NOUTFILE] = {0}, *dir = "";

    /* parse command line options */
    format = cmdopts(argc, argv, &opt, &ifile, ofile, &dir, &trace);

    if (!*ifile) {
        fprintf(stderr, "no input file\n");
        return -1;
    }
    if (format < 0) {
        fprintf(stderr, "input format can not be recognized\n");
        return -1;
    }
    sprintf(opt.prog, "%s %s", PRGNAME, MRTKLIB_VERSION_STRING);

    if (trace > 0) {
        /* without a runtime context traceopen() no-ops (#827) */
        ctx = mrtk_ctx_create();
        g_mrtk_ctx = ctx;
        traceopen(NULL, TRACEFILE);
        tracelevel(NULL, trace);
    }
    stat = convbin(format, &opt, ifile, ofile, dir);

    traceclose(NULL);
    g_mrtk_ctx = NULL;
    mrtk_ctx_destroy(ctx);

    return stat;
}
