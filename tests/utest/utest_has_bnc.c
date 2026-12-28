/*------------------------------------------------------------------------------
 * unit test : Galileo HAS corrections as BNC broadcast-correction text (#763)
 *
 * (A) Golden text. Six synthetic MT1 messages (two GNSS, cell mask, clock
 *     multipliers 1-3, NA / "shall not be used" entries, both clock blocks in
 *     one message, phase biases on GPS L1 / L2 / L5 and Galileo E1 / E5a /
 *     E5b / E5 / E6) are written as .has records and converted with
 *     has_conv_bnc(). The expected text below was derived from the ICD fields
 *     and scale factors, not from the writer output. It pins choices that are
 *     PROVISIONAL until they are checked against the HAS reference user
 *     algorithm: BNC layout before 2026-08, orbit in the RTCM-SSR sense of
 *     ssr_t, GPS L2 P as 2W, the HAS validity interval index in the
 *     update-interval field, "shall not be used" clocks left out, masked
 *     satellites with no code bias written with a count of 0, phase-bias
 *     indicators 0 with the PDI as jump counter, two CLOCK blocks for a full
 *     set and a subset (a subset "not available" keeps the full-set clock).
 *
 * (B) A repeated message is written once. A clock-only message of an IOD set
 *     not received, or of an IOD set read with another mask, has no IODref and
 *     is left out. The IOD-set cache gives an IODref only within 30 minutes of
 *     the orbit block that defined the pair (HAS SIS ICD 7.6.1): with the mask
 *     re-sent, 1799 s keeps it and 1800 s does not. Without the mask the
 *     decoder drops the message itself (#805): the same pair an hour later
 *     without its mask + orbit message writes no CLOCK. A clock of an older IOD
 *     set after the orbit of a newer one keeps the IODref of its own set
 *     (ICD 7.6).
 *
 * (C) has_t.msg matches the ssr_t entries the decoder wrote for the message.
 *
 * (D) A rejected message leaves has_t.msg invalid.
 *
 * (E) With a .has file as argument: (C) for every message of the file.
 *
 * Explicit CHECK macro (not assert) so it is robust under -DNDEBUG.
 *-----------------------------------------------------------------------------*/
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "mrtklib/mrtk_const.h"
#include "mrtklib/mrtk_foundation.h"
#include "mrtklib/mrtk_has.h"
#include "mrtklib/mrtk_nav.h"
#include "mrtklib/mrtk_time.h"

extern void setbitu(uint8_t* buff, int pos, int len, uint32_t data);
extern int satno(int sys, int prn);

static int fails = 0;

#define CHECK(cond, msg)                 \
    do {                                 \
        if (!(cond)) {                   \
            printf("FAIL: %s\n", (msg)); \
            fails++;                     \
        } else {                         \
            printf("ok  : %s\n", (msg)); \
        }                                \
    } while (0)

#define PAGE_OCT 53
#define WEEK 2300

/* bit writer ----------------------------------------------------------------*/
typedef struct {
    uint8_t buf[2 * PAGE_OCT];
    int pos;
} bits_t;

static void put(bits_t* b, int len, int val) {
    setbitu(b->buf, b->pos, len, (uint32_t)val & (len < 32 ? (1u << len) - 1u : 0xFFFFFFFFu));
    b->pos += len;
}

/* satellite mask: bits of the given PRNs in a 40-bit field */
static void put_satm(bits_t* b, const int* prn, int n) {
    int k;
    for (k = 0; k < n; k++) {
        setbitu(b->buf, b->pos + prn[k] - 1, 1, 1);
    }
    b->pos += 40;
}

static void put_sigm(bits_t* b, const int* sig, int n) {
    int k;
    for (k = 0; k < n; k++) {
        setbitu(b->buf, b->pos + sig[k], 1, 1);
    }
    b->pos += 16;
}

static void put_header(bits_t* b, int toh, int flags6, int mid, int iodset) {
    memset(b, 0, sizeof(*b));
    put(b, 12, toh);
    put(b, 6, flags6);
    put(b, 4, 0);
    put(b, 5, mid);
    put(b, 5, iodset);
}

/* mask: GPS PRN 3, 5 (L1 C/A, L2 P; no cell mask), GAL PRN 1, 2 (E1-C, E5a-Q,
 * E6-C; cell mask 111 / 101) */
static void put_mask1(bits_t* b) {
    static const int gps[] = {3, 5}, gal[] = {1, 2}, sgps[] = {0, 9}, sgal[] = {1, 4, 13};
    put(b, 4, 2);
    put(b, 4, 0);
    put_satm(b, gps, 2);
    put_sigm(b, sgps, 2);
    put(b, 1, 0); /* CMAF */
    put(b, 3, 0); /* NM */
    put(b, 4, 2);
    put_satm(b, gal, 2);
    put_sigm(b, sgal, 3);
    put(b, 1, 1); /* CMAF */
    put(b, 3, 7); /* E01: 111 */
    put(b, 3, 5); /* E02: 101 */
    put(b, 3, 0); /* NM */
    put(b, 6, 0); /* Reserved */
}

/* mask with another satellite list: GPS PRN 3, GAL PRN 1, 2 (no cell mask) */
static void put_mask2(bits_t* b) {
    static const int gps[] = {3}, gal[] = {1, 2}, sgps[] = {0}, sgal[] = {1};
    put(b, 4, 2);
    put(b, 4, 0);
    put_satm(b, gps, 1);
    put_sigm(b, sgps, 1);
    put(b, 1, 0);
    put(b, 3, 0);
    put(b, 4, 2);
    put_satm(b, gal, 2);
    put_sigm(b, sgal, 1);
    put(b, 1, 0);
    put(b, 3, 0);
    put(b, 6, 0);
}

static void orbit(bits_t* b, int nb, int iodref, int dr, int dit, int dct) {
    put(b, nb, iodref);
    put(b, 13, dr);
    put(b, 12, dit);
    put(b, 12, dct);
}

static void pbias(bits_t* b, int pb, int pdi) {
    put(b, 11, pb);
    put(b, 2, pdi);
}

/* message 1: mask + orbit + clock full set + code bias + phase bias */
static void make_msg1(bits_t* b) {
    put_header(b, 10, 0x3B, 3, 7);
    put_mask1(b);
    put(b, 4, 10); /* orbit VI */
    orbit(b, 8, 45, 100, -50, 3);
    orbit(b, 8, 77, -4096, 0, 0); /* G05 NA */
    orbit(b, 10, 700, -7, 0, -1);
    orbit(b, 10, 701, 0, 12, -2047);
    put(b, 4, 5); /* clock VI */
    put(b, 2, 0); /* DCM GPS: x1 */
    put(b, 2, 2); /* DCM GAL: x3 */
    put(b, 13, 40);
    put(b, 13, -100);
    put(b, 13, 4095); /* E01 shall not be used */
    put(b, 13, -3);
    put(b, 4, 10); /* code bias VI */
    put(b, 11, 53);
    put(b, 11, -1024); /* G03 L2 P NA */
    put(b, 11, 0);
    put(b, 11, -1);
    put(b, 11, 10);
    put(b, 11, -24);
    put(b, 11, 1023);
    put(b, 11, -1024); /* E02 E1-C NA */
    put(b, 11, 5);
    put(b, 4, 4); /* phase bias VI */
    pbias(b, 100, 1);
    pbias(b, -1024, 0);
    pbias(b, -1, 0);
    pbias(b, 0, 3);
    pbias(b, 50, 2);
    pbias(b, -1024, 0);
    pbias(b, -1023, 0);
    pbias(b, 1, 0);
    pbias(b, 2, 1);
}

/* message 2: clock full set of the same IOD set */
static void make_msg2(bits_t* b) {
    put_header(b, 20, 0x08, 3, 7);
    put(b, 4, 3);
    put(b, 2, 1); /* GPS x2 */
    put(b, 2, 0); /* GAL x1 */
    put(b, 13, 10);
    put(b, 13, -4096); /* G05 NA */
    put(b, 13, 1);
    put(b, 13, -1);
}

/* clock full set of mask 3 at a given TOH and IOD set (as message 2) */
static void make_clk(bits_t* b, int toh, int iodset) {
    put_header(b, toh, 0x08, 3, iodset);
    put(b, 4, 3);
    put(b, 2, 1);
    put(b, 2, 0);
    put(b, 13, 10);
    put(b, 13, -4096);
    put(b, 13, 1);
    put(b, 13, -1);
}

/* mask + clock full set of mask 3 (the mask re-sent without an orbit block) */
static void make_mask_clk(bits_t* b, int toh, int iodset) {
    put_header(b, toh, 0x28, 3, iodset);
    put_mask1(b);
    put(b, 4, 3);
    put(b, 2, 1);
    put(b, 2, 0);
    put(b, 13, 10);
    put(b, 13, -4096);
    put(b, 13, 1);
    put(b, 13, -1);
}

/* orbit only, mask 3, IOD set 8 (newer than message 1's set 7) */
static void make_orb8(bits_t* b) {
    put_header(b, 60, 0x10, 3, 8);
    put(b, 4, 10);
    orbit(b, 8, 46, 1, 1, 1);
    orbit(b, 8, 78, 1, 1, 1);
    orbit(b, 10, 702, 1, 1, 1);
    orbit(b, 10, 703, 1, 1, 1);
}

/* orbit only, mask 3, a given TOH and IOD set */
static void make_orb(bits_t* b, int toh, int iodset) {
    put_header(b, toh, 0x10, 3, iodset);
    put(b, 4, 10);
    orbit(b, 8, 50, 1, 1, 1);
    orbit(b, 8, 80, 1, 1, 1);
    orbit(b, 10, 710, 1, 1, 1);
    orbit(b, 10, 711, 1, 1, 1);
}

/* clock subset only, mask 3: G03 and E01 */
static void make_sub(bits_t* b, int toh, int iodset) {
    put_header(b, toh, 0x04, 3, iodset);
    put(b, 4, 3); /* VI */
    put(b, 4, 2); /* Nsys */
    put(b, 4, 0); /* GPS */
    put(b, 2, 0);
    put(b, 2, 2); /* G03 */
    put(b, 13, 5);
    put(b, 4, 2); /* GAL */
    put(b, 2, 0);
    put(b, 2, 2); /* E01 */
    put(b, 13, 6);
}

/* number of occurrences of a string */
static int count_str(const char* text, const char* str) {
    int n = 0;

    for (; (text = strstr(text, str)); text++) {
        n++;
    }
    return n;
}

/* convert pages fed to a temporary file; the text is returned in text */
static void conv(FILE* fin, has_bnc_stat_t* stat, char* text, size_t size) {
    FILE* fout = tmpfile();
    size_t n;

    rewind(fin);
    has_conv_bnc(fin, fout, (gtime_t){0}, (gtime_t){0}, "HASIS", stat);
    rewind(fout);
    n = fread(text, 1, size - 1, fout);
    text[n] = '\0';
    fclose(fout);
}

/* message 3: clock full set of an IOD set not received */
static void make_msg3(bits_t* b) {
    put_header(b, 30, 0x08, 3, 9);
    put(b, 4, 3);
    put(b, 2, 0);
    put(b, 2, 0);
    put(b, 13, 1);
    put(b, 13, 1);
    put(b, 13, 1);
    put(b, 13, 1);
}

/* message 4: another satellite list under the same Mask ID, clock of IOD set 7 */
static void make_msg4(bits_t* b) {
    put_header(b, 40, 0x28, 3, 7);
    put_mask2(b);
    put(b, 4, 5);
    put(b, 2, 0);
    put(b, 2, 0);
    put(b, 13, 1);
    put(b, 13, 1);
    put(b, 13, 1);
}

/* message 5: mask (MID 4) + orbit + clock full set + clock subset + phase bias.
 * GPS PRN 7 (L2 CL, L5 Q), GAL PRN 3 (E5a-Q, E5b-Q, E5-Q), no cell mask */
static void make_msg5(bits_t* b) {
    static const int gps[] = {7}, gal[] = {3}, sgps[] = {7, 11}, sgal[] = {4, 7, 10};
    put_header(b, 50, 0x3D, 4, 1);
    put(b, 4, 2);
    put(b, 4, 0);
    put_satm(b, gps, 1);
    put_sigm(b, sgps, 2);
    put(b, 1, 0);
    put(b, 3, 0);
    put(b, 4, 2);
    put_satm(b, gal, 1);
    put_sigm(b, sgal, 3);
    put(b, 1, 0);
    put(b, 3, 0);
    put(b, 6, 0);
    put(b, 4, 10); /* orbit VI */
    orbit(b, 8, 9, 4, 0, 0);
    orbit(b, 10, 11, -4, 0, 0);
    put(b, 4, 5); /* clock full set VI */
    put(b, 2, 0);
    put(b, 2, 0);
    put(b, 13, 8);
    put(b, 13, 12); /* E03: replaced by the subset */
    put(b, 4, 3);   /* clock subset VI */
    put(b, 4, 2);   /* Nsys */
    put(b, 4, 0);   /* GPS */
    put(b, 2, 0);
    put(b, 1, 1);      /* G07 selected */
    put(b, 13, -4096); /* NA: the full-set clock stays */
    put(b, 4, 2);      /* GAL */
    put(b, 2, 1);      /* x2 */
    put(b, 1, 1);      /* E03 selected */
    put(b, 13, 7);
    put(b, 4, 2); /* phase bias VI */
    pbias(b, 200, 0);
    pbias(b, -300, 1);
    pbias(b, 400, 0);
    pbias(b, -500, 2);
    pbias(b, 600, 3);
}

/* pages of a message (PIDs 1..ms) as .has records or into has_input_page() */
static int feed(has_t* has, FILE* fp, const bits_t* b, int sow) {
    uint8_t page56[56], rec[64];
    uint32_t tow = (uint32_t)sow * 1000u;
    int ms = (b->pos + PAGE_OCT * 8 - 1) / (PAGE_OCT * 8), p, ret = 0;

    for (p = 1; p <= ms; p++) {
        memset(page56, 0, sizeof(page56));
        setbitu(page56, 0, 2, 1);       /* HASS */
        setbitu(page56, 4, 2, 1);       /* MT 1 */
        setbitu(page56, 6, 5, 0);       /* MID */
        setbitu(page56, 11, 5, ms - 1); /* MS - 1 */
        setbitu(page56, 16, 8, p);      /* PID */
        memcpy(page56 + 3, b->buf + (p - 1) * PAGE_OCT, PAGE_OCT);
        if (has) {
            ret = has_input_page(has, 1, page56, gpst2time(WEEK, sow));
        }
        if (fp) {
            memset(rec, 0, sizeof(rec));
            rec[0] = (uint8_t)tow;
            rec[1] = (uint8_t)(tow >> 8);
            rec[2] = (uint8_t)(tow >> 16);
            rec[3] = (uint8_t)(tow >> 24);
            rec[4] = (uint8_t)(WEEK & 0xFF);
            rec[5] = (uint8_t)(WEEK >> 8);
            rec[6] = 1;
            memcpy(rec + 8, page56, 56);
            fwrite(rec, 1, 64, fp);
        }
    }
    return ret;
}

static const char* golden =
    "> ORBIT 2024 02 04 01 00 10.0 10 3 HASIS\n"
    "G03          45    -0.2500     0.4000    -0.0240        0.0000     0.0000     0.0000\n"
    "E01         700     0.0175     0.0000     0.0080        0.0000     0.0000     0.0000\n"
    "E02         701     0.0000    -0.0960    16.3760        0.0000     0.0000     0.0000\n"
    "> CLOCK 2024 02 04 01 00 10.0 5 3 HASIS\n"
    "G03          45     0.1000     0.0000     0.0000\n"
    "G05          77    -0.2500     0.0000     0.0000\n"
    "E02         701    -0.0225     0.0000     0.0000\n"
    "> CODE_BIAS 2024 02 04 01 00 10.0 10 4 HASIS\n"
    "G03    1   1C     1.0600\n"
    "G05    2   1C     0.0000   2W    -0.0200\n"
    "E01    3   1C     0.2000   5Q    -0.4800   6C    20.4600\n"
    "E02    1   6C     0.1000\n"
    "> PHASE_BIAS 2024 02 04 01 00 10.0 4 4 HASIS\n"
    " 0   0\n"
    "G03   0.00000000   0.00000000    1   1C     0.1903   0   0   1\n"
    "G05   0.00000000   0.00000000    2   1C    -0.0019   0   0   0   2W     0.0000   0   0   3\n"
    "E01   0.00000000   0.00000000    2   1C     0.0951   0   0   2   6C    -2.3983   0   0   0\n"
    "E02   0.00000000   0.00000000    2   1C     0.0019   0   0   0   6C     0.0047   0   0   1\n"
    "> CLOCK 2024 02 04 01 00 20.0 3 3 HASIS\n"
    "G03          45     0.0500     0.0000     0.0000\n"
    "E01         700     0.0025     0.0000     0.0000\n"
    "E02         701    -0.0025     0.0000     0.0000\n"
    "> ORBIT 2024 02 04 01 00 50.0 10 2 HASIS\n"
    "G07           9    -0.0100     0.0000     0.0000        0.0000     0.0000     0.0000\n"
    "E03          11     0.0100     0.0000     0.0000        0.0000     0.0000     0.0000\n"
    "> CLOCK 2024 02 04 01 00 50.0 5 1 HASIS\n"
    "G07           9     0.0200     0.0000     0.0000\n"
    "> CLOCK 2024 02 04 01 00 50.0 3 1 HASIS\n"
    "E03          11     0.0350     0.0000     0.0000\n"
    "> PHASE_BIAS 2024 02 04 01 00 50.0 2 2 HASIS\n"
    " 0   0\n"
    "G07   0.00000000   0.00000000    2   2L     0.4884   0   0   0   5Q    -0.7645   0   0   1\n"
    "E03   0.00000000   0.00000000    3   5Q     1.0193   0   0   0   7Q    -1.2417   0   0   2   8Q     1.5093   0   "
    "0   3\n";

/* has_t.msg against the ssr_t entries the decoder wrote; returns mismatches */
static int cross_check(const has_t* has) {
    const has_msg_t* msg = &has->msg;
    const has_msgsat_t* rs;
    const ssr_t* ssr;
    double lam;
    int j, c, nbad = 0;

    for (j = 0; j < msg->nsat; j++) {
        rs = &msg->sat[j];
        if (!rs->sat) {
            continue;
        }
        ssr = &has->ssr[rs->sat - 1];
        if (rs->orb == HAS_ST_OK &&
            (timediff(ssr->t0[0], msg->t0) != 0.0 || ssr->iode != rs->iodref || ssr->deph[0] != -rs->dr * 0.0025 ||
             ssr->deph[1] != -rs->dit * 0.0080 || ssr->deph[2] != -rs->dct * 0.0080)) {
            nbad++;
        }
        if (rs->clk == HAS_ST_OK &&
            (timediff(ssr->t0[1], msg->t0) != 0.0 || ssr->dclk[0] != rs->dcc * 0.0025 * rs->mult)) {
            nbad++;
        }
        if (rs->clk == HAS_ST_NU && ssr->t0[1].time != 0) {
            nbad++;
        }
        for (c = 0; c < rs->nsig; c++) {
            if (rs->cbst[c] == HAS_ST_OK && rs->code[c] &&
                (!ssr->vcbias[rs->code[c] - 1] || ssr->cbias[rs->code[c] - 1] != (float)(rs->cb[c] * 0.02))) {
                nbad++;
            }
            if (rs->pbst[c] != HAS_ST_OK || !rs->code[c]) {
                continue;
            }
            lam = CLIGHT / sat2freq(rs->sat, rs->code[c], NULL);
            if (!ssr->vpbias[rs->code[c] - 1] || ssr->discnt[rs->code[c] - 1] != rs->pdi[c] ||
                ssr->pbias[rs->code[c] - 1] != rs->pb[c] * 0.01 * lam) {
                nbad++;
            }
        }
    }
    return nbad;
}

/* (E) every message of a .has file */
static void check_file(const char* path) {
    has_t* has = has_new();
    FILE* fp = fopen(path, "rb");
    uint8_t page56[56];
    gtime_t time;
    int prn, nmsg = 0, nbad = 0;
    char label[64];

    CHECK(has && fp, "E: open .has file");
    if (!has || !fp) {
        return;
    }
    while (has_read_record(fp, &prn, page56, &time)) {
        if (has_input_page(has, prn, page56, time) == 10) {
            nmsg++;
            nbad += !has->msg.valid || cross_check(has) != 0;
        }
    }
    fclose(fp);
    has_free(has);
    snprintf(label, sizeof(label), "E: %d messages, has_t.msg matches ssr_t", nmsg);
    CHECK(nmsg > 0 && nbad == 0, label);
}

int main(int argc, char** argv) {
    bits_t m1, m2, m3, m4, m5;

    make_msg1(&m1);
    make_msg2(&m2);
    make_msg3(&m3);
    make_msg4(&m4);
    make_msg5(&m5);
    CHECK(m1.pos <= 2 * PAGE_OCT * 8 && m5.pos <= PAGE_OCT * 8, "messages fit in their pages");

    /* ---- (A) + (B) golden text through has_conv_bnc() ---- */
    {
        FILE *fin = tmpfile(), *fout = tmpfile();
        has_bnc_stat_t stat;
        char text[4096];
        size_t n;

        feed(NULL, fin, &m1, 3612);
        feed(NULL, fin, &m2, 3622);
        feed(NULL, fin, &m1, 3624); /* received again */
        feed(NULL, fin, &m3, 3632);
        feed(NULL, fin, &m4, 3642);
        feed(NULL, fin, &m5, 3652);
        rewind(fin);
        CHECK(has_conv_bnc(fin, fout, (gtime_t){0}, (gtime_t){0}, "HASIS", &stat) == 0, "A: has_conv_bnc");
        rewind(fout);
        n = fread(text, 1, sizeof(text) - 1, fout);
        text[n] = '\0';
        CHECK(!strcmp(text, golden), "A: text equals the golden text");
        if (strcmp(text, golden)) {
            printf("--- written:\n%s--- expected:\n%s", text, golden);
        }
        CHECK(stat.nmsg == 6 && stat.ndup == 1 && stat.nout == 3 && stat.nblk == 9, "B: repeat written once");
        CHECK(stat.nclknu == 1, "B: clock not to be used counted");
        CHECK(stat.nclkiod == 7, "B: clocks without IODref (unknown IOD set 4, other mask 3) left out");
        CHECK(stat.nback == 0, "B: no block out of epoch order");
        fclose(fin);
        fclose(fout);
    }

    /* ---- (B) the same pair an hour later, its mask + orbit message not received:
     * the decoder drops the clock message (mask older than 30 minutes, #805) ---- */
    {
        FILE *fin = tmpfile(), *fout = tmpfile();
        has_bnc_stat_t stat;
        char text[8192];
        size_t n;

        feed(NULL, fin, &m1, 3612);
        feed(NULL, fin, &m2, 7222);
        feed(NULL, fin, &m1, 10812);
        feed(NULL, fin, &m2, 10822);
        rewind(fin);
        has_conv_bnc(fin, fout, (gtime_t){0}, (gtime_t){0}, "HASIS", &stat);
        rewind(fout);
        n = fread(text, 1, sizeof(text) - 1, fout);
        text[n] = '\0';
        CHECK(stat.nmsg == 3 && stat.ndup == 0 && stat.nout == 3 && stat.nblk == 9 && stat.nclkiod == 0 &&
                  stat.nclknu == 2,
              "B: clock an hour after its mask + orbit message left out");
        CHECK(!strstr(text, "> CLOCK 2024 02 04 02 00 20.0") && strstr(text, "> CLOCK 2024 02 04 03 00 20.0"),
              "B: clock after the orbit block of the same hour written");
        fclose(fin);
        fclose(fout);
    }

    /* ---- (B) 30-minute window boundary; older IOD set after a newer orbit ---- */
    {
        has_t* has = has_new();
        bits_t clk, orb8;

        feed(has, NULL, &m1, 3612);   /* orbit block of (3, 7) at 01:00:10 */
        make_mask_clk(&clk, 1809, 7); /* the mask re-sent, the orbit not */
        CHECK(feed(has, NULL, &clk, 5411) == 10 && has->msg.sat[0].iodref == 45, "B: 1799 s after the orbit: IODref");
        make_mask_clk(&clk, 1810, 7);
        CHECK(feed(has, NULL, &clk, 5412) == 10 && has->msg.sat[0].iodref == -1, "B: 1800 s after the orbit: none");
        CHECK(cross_check(has) == 0, "B: ssr_t unaffected by the window");
        has_free(has);

        /* without the mask the decoder itself drops the message (#805) */
        has = has_new();
        feed(has, NULL, &m1, 3612);
        make_clk(&clk, 1810, 7);
        CHECK(feed(has, NULL, &clk, 5412) == -1 && !has->msg.valid, "B: 1800 s after the mask: message dropped");
        has_free(has);

        has = has_new();
        feed(has, NULL, &m1, 3612);
        make_orb8(&orb8);
        CHECK(feed(has, NULL, &orb8, 3662) == 10, "B: orbit of IOD set 8 decoded");
        make_clk(&clk, 70, 7);
        CHECK(feed(has, NULL, &clk, 3672) == 10 && has->msg.sat[0].iodref == 45 && has->msg.sat[3].iodref == 701,
              "B: clock of IOD set 7 after set 8 keeps the IODref of set 7");
        has_free(has);
    }

    /* ---- (B) time window on the reference time ---- */
    {
        FILE *fin = tmpfile(), *fout = tmpfile();
        has_bnc_stat_t stat;

        feed(NULL, fin, &m1, 3612);
        feed(NULL, fin, &m2, 3622);
        rewind(fin);
        has_conv_bnc(fin, fout, gpst2time(WEEK, 3615), (gtime_t){0}, "HASIS", &stat);
        CHECK(stat.nmsg == 2 && stat.nout == 1 && stat.nblk == 1, "B: -ts drops the message before it");
        fclose(fin);
        fclose(fout);
    }

    /* ---- (B) a repeat decoded after the orbit of its IOD set ---- */
    {
        FILE* fin = tmpfile();
        has_bnc_stat_t stat;
        char text[8192];
        bits_t clk, orb;

        feed(NULL, fin, &m1, 3612);
        make_clk(&clk, 30, 9);
        feed(NULL, fin, &clk, 3632); /* IOD set 9 not received: no IODref */
        make_orb(&orb, 25, 9);
        feed(NULL, fin, &orb, 3634);
        feed(NULL, fin, &clk, 3636); /* repeat: IODref from the orbit of set 9 */
        feed(NULL, fin, &clk, 3638); /* repeat: written already */
        conv(fin, &stat, text, sizeof(text));
        CHECK(count_str(text, "> CLOCK 2024 02 04 01 00 30.0") == 1 && strstr(text, "G03          50 "),
              "B: clock written once, from the repeat after the orbit");
        CHECK(stat.nmsg == 5 && stat.ndup == 2 && stat.nout == 2 && stat.nblk == 6 && stat.nclkiod == 0 &&
                  stat.nback == 0,
              "B: clocks given an IODref by a repeat are not counted as left out");
        fclose(fin);

        fin = tmpfile();
        feed(NULL, fin, &m1, 3612);
        feed(NULL, fin, &clk, 3632);
        feed(NULL, fin, &orb, 3634);
        make_clk(&clk, 40, 9);
        feed(NULL, fin, &clk, 3642); /* a later clock of the same set */
        make_clk(&clk, 30, 9);
        feed(NULL, fin, &clk, 3644); /* repeat after a later CLOCK epoch */
        conv(fin, &stat, text, sizeof(text));
        CHECK(!strstr(text, "> CLOCK 2024 02 04 01 00 30.0") && strstr(text, "> CLOCK 2024 02 04 01 00 40.0") &&
                  stat.nclkiod == 3 && stat.nback == 0,
              "B: no repeat behind a later CLOCK epoch");
        fclose(fin);
    }

    /* ---- (B) epoch order of CLOCK blocks: full set and subset, written only ---- */
    {
        FILE* fin = tmpfile();
        has_bnc_stat_t stat;
        char text[8192];
        bits_t clk, sub;

        feed(NULL, fin, &m1, 3612);
        make_clk(&clk, 20, 7);
        feed(NULL, fin, &clk, 3622);
        make_sub(&sub, 15, 7);
        feed(NULL, fin, &sub, 3624); /* CLOCK at 15 after CLOCK at 20 */
        conv(fin, &stat, text, sizeof(text));
        CHECK(stat.nback == 1 && strstr(text, "> CLOCK 2024 02 04 01 00 15.0"),
              "B: subset after a later full set counted");
        fclose(fin);

        fin = tmpfile();
        feed(NULL, fin, &m1, 3612);
        make_clk(&clk, 50, 9);
        feed(NULL, fin, &clk, 3652); /* nothing written: no IODref */
        make_clk(&clk, 40, 7);
        feed(NULL, fin, &clk, 3654);
        conv(fin, &stat, text, sizeof(text));
        CHECK(stat.nback == 0 && stat.nclkiod == 3, "B: a block not written does not move the reference");
        fclose(fin);
    }

    /* ---- (B) output error ---- */
    {
        const char* path = "utest_has_bnc_ro.tmp";
        FILE *fin = tmpfile(), *fro = fopen(path, "w");

        if (fro) {
            fclose(fro);
        }
        feed(NULL, fin, &m1, 3612);
        rewind(fin);
        fro = fopen(path, "r"); /* a stream opened for reading: writes fail */
        CHECK(fro && has_conv_bnc(fin, fro, (gtime_t){0}, (gtime_t){0}, "HASIS", NULL) == -2,
              "B: a write error is returned");
        if (fro) {
            fclose(fro);
        }
        remove(path);
        fclose(fin);
    }

    /* ---- (C) record against ssr_t; record of each message ---- */
    {
        has_t* has = has_new();
        int g05 = satno(SYS_GPS, 5), j;

        CHECK(feed(has, NULL, &m1, 3612) == 10, "C: message 1 decoded");
        CHECK(has->msg.valid && has->msg.mid == 3 && has->msg.iodset == 7 && has->msg.toh == 10 && has->msg.mask,
              "C: header recorded");
        CHECK(has->msg.vi[HAS_BLK_ORB] == 10 && has->msg.vi[HAS_BLK_CLK] == 5 && has->msg.vi[HAS_BLK_CLKSUB] == -1 &&
                  has->msg.vi[HAS_BLK_CB] == 10 && has->msg.vi[HAS_BLK_PB] == 4,
              "C: validity interval per block");
        CHECK(has->msg.nsat == 4 && has->msg.sat[1].sat == g05 && has->msg.sat[1].orb == HAS_ST_NA, "C: G05 orbit NA");
        CHECK(has->msg.sat[2].clk == HAS_ST_NU && has->msg.sat[3].mult == 3, "C: E01 clock NU, GAL multiplier 3");
        CHECK(cross_check(has) == 0, "C: record matches ssr_t (message 1)");
        CHECK(feed(has, NULL, &m2, 3622) == 10, "C: message 2 decoded");
        CHECK(!has->msg.mask && has->msg.sat[0].iodref == 45 && has->msg.sat[2].iodref == 700,
              "C: clock-only message takes IODref from the IOD set");
        CHECK(has->msg.sat[1].clk == HAS_ST_NA && has->msg.sat[0].orb == HAS_ST_NONE, "C: entries not in message");
        CHECK(cross_check(has) == 0, "C: record matches ssr_t (message 2)");
        CHECK(feed(has, NULL, &m4, 3642) == 10, "C: message 4 decoded");
        for (j = 0; j < has->msg.nsat; j++) {
            if (has->msg.sat[j].iodref != -1) {
                break;
            }
        }
        CHECK(has->msg.nsat == 3 && j == 3, "C: IOD set read with another mask gives no IODref");
        CHECK(feed(has, NULL, &m5, 3652) == 10, "C: message 5 decoded");
        CHECK(has->msg.sat[0].clkblk == HAS_BLK_CLK && has->msg.sat[0].clk == HAS_ST_OK && has->msg.sat[0].dcc == 8 &&
                  has->msg.sat[1].clkblk == HAS_BLK_CLKSUB && has->msg.sat[1].mult == 2,
              "C: subset clock replaces the full set, subset NA keeps it");
        CHECK(cross_check(has) == 0, "C: record matches ssr_t (message 5, phase biases)");
        has_free(has);
    }

    /* ---- (D) rejected message leaves the record invalid ---- */
    {
        has_t* has = has_new();
        bits_t bad;
        FILE* fp = tmpfile();

        feed(has, NULL, &m1, 3612);
        put_header(&bad, 4000, 0x08, 3, 7); /* TOH out of range */
        put(&bad, 4, 3);
        CHECK(feed(has, NULL, &bad, 3650) != 10, "D: TOH >= 3600 rejected");
        CHECK(!has->msg.valid, "D: record invalid");
        CHECK(has_write_bnc(&has->msg, fp, "HASIS", NULL) == 0 && ftell(fp) == 0, "D: nothing written");
        fclose(fp);
        has_free(has);
    }

    if (argc > 1) {
        check_file(argv[1]);
    }

    if (fails) {
        printf("%d check(s) FAILED\n", fails);
        return 1;
    }
    printf("all checks passed\n");
    return 0;
}
