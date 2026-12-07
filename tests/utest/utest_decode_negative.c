/*------------------------------------------------------------------------------
 * unit test : malformed input to the wire decoders (#297)
 *
 * usage : utest_decode_negative <tests/fuzz/corpus>
 *
 * For every framed receiver format, one frame of real data from the fuzz corpus
 * (a message that decodes to a positive status) is damaged in the ways a
 * stream damages it, and the decoder must reject it:
 *
 *   valid      the frame decodes (so the cases below test something)
 *   truncated  the last byte is missing: no message
 *   checksum   one payload bit flipped: no message (RTCM 2: word parity)
 *   length     the length field at its maximum: no message
 *   resync     a damaged frame followed by valid ones: a valid one decodes
 *   garbage    pseudo-random bytes with the sync pattern scattered in: only
 *              "does not crash" (formats with an 8-bit checksum accept some)
 *
 * The L6 decoders (CLAS, MADOCA L6E/L6D), HAS, PPP-B2b, RINEX and TOML have no
 * frame checksum or are text: they get truncated and garbage input. Most of
 * the value is under the sanitizer build, where an out-of-bounds access in any
 * case fails the test. Inputs that crashed a decoder under fuzzing are kept in
 * the corpus and replayed by the fuzz_replay_* tests (#671).
 *
 * Explicit CHECK macro (not assert) so it is robust under -DNDEBUG.
 *-----------------------------------------------------------------------------*/
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../fuzz/fuzz_frame.h"
#include "mrtklib/mrtk_b2b.h"
#include "mrtklib/mrtk_clas.h"
#include "mrtklib/mrtk_has.h"
#include "mrtklib/mrtk_madoca.h"
#include "mrtklib/mrtk_nav.h"
#include "mrtklib/mrtk_obs.h"
#include "mrtklib/mrtk_opt.h"
#include "mrtklib/mrtk_options.h"
#include "mrtklib/mrtk_ppp.h"
#include "mrtklib/mrtk_rcvraw.h"
#include "mrtklib/mrtk_rinex.h"
#include "mrtklib/mrtk_rtcm.h"
#include "mrtklib/mrtk_time.h"
#include "mrtklib/mrtk_toml.h"

static int fails = 0;
static const char* corpus = ".";

#define CHECK(cond, ...)      \
    do {                      \
        if (!(cond)) {        \
            printf("FAIL: "); \
            fails++;          \
        } else {              \
            printf("ok  : "); \
        }                     \
        printf(__VA_ARGS__);  \
        printf("\n");         \
    } while (0)

static uint8_t* load(const char* dir, const char* name, size_t* n) {
    char path[1024];
    FILE* fp;
    uint8_t* buf;
    long size;

    snprintf(path, sizeof(path), "%s/%s/%s", corpus, dir, name);
    if (!(fp = fopen(path, "rb"))) {
        printf("FAIL: cannot open %s\n", path);
        exit(1);
    }
    fseek(fp, 0, SEEK_END);
    size = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    buf = (uint8_t*)malloc((size_t)size + 1);
    if (fread(buf, 1, (size_t)size, fp) != (size_t)size) {
        printf("FAIL: cannot read %s\n", path);
        exit(1);
    }
    fclose(fp);
    *n = (size_t)size;
    return buf;
}
/* pseudo-random bytes (fixed sequence) */
static uint32_t lcg_state;
static uint8_t lcg(void) {
    lcg_state = lcg_state * 1664525u + 1013904223u;
    return (uint8_t)(lcg_state >> 24);
}
static gtime_t t0(void) {
    const double ep[] = {2026, 1, 1, 0, 0, 0};
    return epoch2time(ep);
}

/* framed receiver formats ---------------------------------------------------*/
typedef struct {
    const char* name; /* corpus directory */
    const char* seed; /* one frame that decodes to a positive status */
    int format;       /* STRFMT_??? */
    int lenoff;       /* offset of the length field in the frame */
    int lensize;      /* size of the length field (bytes; 0: none to damage) */
    int cksum;        /* the decoder verifies a frame checksum */
    uint8_t sync[4];  /* sync pattern, for the garbage case */
    int nsync;
} fmt_t;

static const fmt_t fmts[] = {
    {"rtcm2", "glo_pair", STRFMT_RTCM2, 0, 0, 1, {0x66, 0x41}, 2}, /* two messages: the first gives the parity bits */
    {"rtcm3", "glo_1019", STRFMT_RTCM3, 1, 2, 1, {0xD3, 0x00}, 2},
    {"ubx", "lea_0210", STRFMT_UBX, 4, 2, 1, {0xB5, 0x62}, 2},
    {"sbf", "g5_4027", STRFMT_SEPT, 6, 2, 1, {0x24, 0x40}, 2},
    {"oem4", "140", STRFMT_OEM4, 8, 2, 1, {0xAA, 0x44, 0x12}, 3},
    {"oem3", "32", STRFMT_OEM3, 8, 4, 1, {0xAA, 0x44, 0x11}, 3},
    {"javad", "4745", STRFMT_JAVAD, 3, 3, 1, {'\n', 'G', 'E'}, 3},
    {"binex", "01_01", STRFMT_BINEX, 2, 3, 1, {0xE2, 0x01}, 2},
    {"ss2", "23", STRFMT_SS2, 3, 1, 1, {0x01, 0x17, 0xE8}, 3},
    {"cres", "96", STRFMT_CRES, 6, 2, 1, {'$', 'B', 'I', 'N'}, 4},
    {"dgs", "ma10p_0210", STRFMT_DGS, 4, 2, 1, {0xF1, 0xD9}, 2},
    {"qgc", "rtcm_1019", STRFMT_QGC, 1, 2, 1, {0xD3, 0x00}, 2}, /* RTCM3 inside a QGC stream */
};

/* feed a stream to a new decoder; the largest status any byte returned */
static int feed(const fmt_t* f, const uint8_t* d, size_t n) {
    raw_t* raw = (raw_t*)calloc(1, sizeof(raw_t));
    rtcm_t* rtcm = (rtcm_t*)calloc(1, sizeof(rtcm_t)); /* ~7.5 MB: heap only */
    int ret, max = -1;

    if (!raw || !rtcm || !init_raw(raw, f->format) || !init_rtcm(rtcm)) {
        printf("FAIL: init\n");
        exit(1);
    }
    raw->time = rtcm->time = t0();
    for (size_t i = 0; i < n; i++) {
        if (f->format == STRFMT_RTCM2) {
            ret = input_rtcm2(rtcm, d[i]);
        } else if (f->format == STRFMT_RTCM3) {
            ret = input_rtcm3(rtcm, d[i]);
        } else {
            ret = input_raw(raw, rtcm, f->format, d[i]);
        }
        if (ret > max) {
            max = ret;
        }
    }
    free_raw(raw);
    free_rtcm(rtcm);
    free(raw);
    free(rtcm);
    return max;
}
static void test_framed(const fmt_t* f) {
    size_t n, m;
    uint8_t* seed = load(f->name, f->seed, &n);
    uint8_t* buf = (uint8_t*)malloc(n * 42 + 70000);
    int valid = feed(f, seed, n);

    CHECK(valid > 0, "%-6s valid frame decodes (status %d, %zu bytes)", f->name, valid, n);

    CHECK(feed(f, seed, n - 1) <= 0, "%-6s truncated frame: no message", f->name);

    if (f->cksum) {
        memcpy(buf, seed, n);
        buf[n - n / 4] ^= 0x10; /* in the last quarter: the RTCM 2 seed ends with the message under test */
        CHECK(feed(f, buf, n) <= 0, "%-6s payload bit flipped: no message", f->name);

        /* damaged frame, then valid frames: the decoder finds one again */
        m = n;
        for (int i = 0; i < 3; i++, m += n) {
            memcpy(buf + m, seed, n);
        }
        CHECK(feed(f, buf, m) == valid, "%-6s valid frame after a damaged one decodes", f->name);
    }
    if (f->lensize) {
        memcpy(buf, seed, n);
        memset(buf + f->lenoff, f->format == STRFMT_JAVAD ? 'F' : 0xFF, (size_t)f->lensize);
        CHECK(feed(f, buf, n) <= 0, "%-6s length field at maximum: no message", f->name);

        /* the decoder may wait for the claimed length: give it enough frames */
        m = n;
        for (int i = 0; i < 41 && m + n <= n * 42 + 70000; i++, m += n) {
            memcpy(buf + m, seed, n);
        }
        while (m + n <= n * 42 + 70000 && m < 70000) {
            memcpy(buf + m, seed, n);
            m += n;
        }
        CHECK(feed(f, buf, m) == valid, "%-6s valid frame after an over-long one decodes", f->name);
    }
    /* garbage with the sync pattern every 61 bytes: must not crash */
    lcg_state = 12345u + (uint32_t)f->format;
    for (size_t i = 0; i < 65536; i++) {
        buf[i] = lcg();
    }
    for (size_t i = 0; i + 8 < 65536; i += 61) {
        memcpy(buf + i, f->sync, (size_t)f->nsync);
    }
    feed(f, buf, 65536);
    printf("ok  : %-6s garbage survived\n", f->name);

    /* every prefix of the frame followed by a full frame */
    for (size_t k = 1; k < n; k += (n > 400 ? n / 200 : 1)) {
        memcpy(buf, seed, k);
        memcpy(buf + k, seed, n);
        feed(f, buf, k + n);
    }
    printf("ok  : %-6s cut at every offset survived\n", f->name);

    free(seed);
    free(buf);
}

/* QZSS L6: CLAS and MADOCA --------------------------------------------------*/
static int feed_clas(const uint8_t* d, size_t n) {
    clas_ctx_t* ctx = (clas_ctx_t*)calloc(1, sizeof(clas_ctx_t));
    int ndec = 0;

    if (!ctx || clas_ctx_init(ctx) != 0) {
        printf("FAIL: clas_ctx_init\n");
        exit(1);
    }
    clas_set_week_ref(ctx, 2400);
    for (size_t i = 0; i < n; i++) {
        clas_input_cssr(ctx, d[i], 0);
        while (clas_decode_msg(ctx, 0) == 10) {
            ndec++;
        }
    }
    clas_ctx_free(ctx);
    free(ctx);
    return ndec;
}
static int feed_l6e(const uint8_t* d, size_t n) {
    rtcm_t* rtcm = (rtcm_t*)calloc(1, sizeof(rtcm_t));
    int ndec = 0;

    if (!rtcm || !init_rtcm(rtcm)) {
        printf("FAIL: init_rtcm\n");
        exit(1);
    }
    rtcm->time = t0();
    set_mcssr_ch(0);
    init_mcssr(t0());
    for (size_t i = 0; i < n; i++) {
        if (input_qzssl6e(rtcm, d[i]) == 10) {
            ndec++;
        }
    }
    free_rtcm(rtcm);
    free(rtcm);
    return ndec;
}
static int feed_l6d(const uint8_t* d, size_t n) {
    mdcl6d_t* mdc = (mdcl6d_t*)calloc(1, sizeof(mdcl6d_t));
    int ndec = 0;

    init_miono(t0());
    for (size_t i = 0; i < n; i++) {
        if (input_qzssl6d(mdc, d[i]) == 10) {
            ndec++;
        }
    }
    free(mdc);
    return ndec;
}
/* An L6 frame has no checksum the decoders verify, so damaged data bits reach
 * the message decoders: keep the frame headers and replace the data part. */
static void test_l6(const char* name, const char* dir, const char* seedname, int skip,
                    int (*feedfn)(const uint8_t*, size_t)) {
    size_t n;
    uint8_t* seed = load(dir, seedname, &n);
    uint8_t* buf = (uint8_t*)malloc(n);
    const uint8_t* d = seed + skip;
    int ndec;

    n -= (size_t)skip;
    ndec = feedfn(d, n);
    CHECK(ndec > 0, "%-6s valid frames decode (%d messages)", name, ndec);

    for (int pass = 0; pass < 8; pass++) {
        lcg_state = 777u + (uint32_t)pass;
        memcpy(buf, d, n);
        for (size_t i = 0; i + 250 <= n; i += 250) {
            /* 49-bit header kept; data part: all ones, all zeros or random */
            for (size_t j = 7; j < 218; j++) {
                buf[i + j] = pass == 0 ? 0xFF : pass == 1 ? 0x00 : lcg();
            }
        }
        feedfn(buf, n);
    }
    printf("ok  : %-6s frames with damaged data part survived\n", name);

    for (size_t k = 1; k < n; k += 97) {
        feedfn(d, k);
    }
    printf("ok  : %-6s cut at every 97th offset survived\n", name);

    free(seed);
    free(buf);
}

/* HAS pages and PPP-B2b messages --------------------------------------------*/
static void test_has_b2b(void) {
    size_t n;
    uint8_t* seed = load("has", "g5p3_296u_200p", &n);
    uint8_t rec[62];
    has_t* has;
    b2b_t* b2b;
    int ndec = 0;

    has = has_new();
    for (size_t i = 0; i + 57 <= n; i += 57) {
        if (has_input_page(has, seed[i], seed + i + 1, timeadd(t0(), (double)(i / 57))) == 10) {
            ndec++;
        }
    }
    has_free(has);
    CHECK(ndec > 0, "has    valid pages decode (%d messages)", ndec);

    for (int pass = 0; pass < 16; pass++) {
        lcg_state = 4242u + (uint32_t)pass;
        has = has_new();
        for (size_t i = 0; i + 57 <= n; i += 57) {
            uint8_t page[56];
            memcpy(page, seed + i + 1, 56);
            /* 24-bit page header kept, so the pages still assemble */
            for (int j = 3; j < 56; j++) {
                page[j] = pass == 0 ? 0xFF : pass == 1 ? 0x00 : (lcg() & 3) ? page[j] : lcg();
            }
            has_input_page(has, seed[i], page, timeadd(t0(), (double)(i / 57)));
        }
        has_free(has);
    }
    printf("ok  : has    pages with damaged content survived\n");

    has = has_new();
    for (size_t k = 1; k <= 53 * 4; k++) {
        has_input_msg(has, 1, seed, (int)k, t0());
    }
    has_free(has);
    printf("ok  : has    recovered message of every length survived\n");
    free(seed);

    seed = load("b2b", "g5p3_296u_a", &n);
    b2b = b2b_new();
    ndec = 0;
    for (size_t i = 0; i + 62 <= n; i += 62) {
        if (b2b_input_msg(b2b, seed[i], seed + i + 1, timeadd(t0(), (double)(i / 62))) > 0) {
            ndec++;
        }
    }
    CHECK(ndec > 0, "b2b    valid messages decode (%d)", ndec);
    memcpy(rec, seed, 62);
    rec[30] ^= 0x04;
    CHECK(b2b_input_msg(b2b, rec[0], rec + 1, t0()) == -1, "b2b    payload bit flipped: CRC error");
    b2b_free(b2b);

    for (int pass = 0; pass < 16; pass++) {
        lcg_state = 9000u + (uint32_t)pass;
        b2b = b2b_new();
        for (size_t i = 0; i + 62 <= n; i += 62) {
            memcpy(rec, seed + i, 62);
            /* message type kept; content: all ones, all zeros or random, CRC valid */
            for (int j = 2; j < 58; j++) {
                rec[j] = pass == 0 ? 0xFF : pass == 1 ? 0x00 : lcg();
            }
            fix_b2b(rec + 1);
            b2b_input_msg(b2b, rec[0], rec + 1, timeadd(t0(), (double)(i / 62)));
        }
        b2b_free(b2b);
    }
    printf("ok  : b2b    messages with damaged content and a valid CRC survived\n");
    free(seed);
}

/* RINEX and TOML: a file cut at any point ------------------------------------*/
static void write_file(const char* path, const uint8_t* d, size_t n) {
    FILE* fp = fopen(path, "wb");
    if (!fp) {
        printf("FAIL: cannot write %s\n", path);
        exit(1);
    }
    fwrite(d, 1, n, fp);
    fclose(fp);
}
static void test_text(void) {
    static const char* rnx[] = {"obs2", "obs3", "nav2", "nav3", "nav4dlr", "gnav2", "clk"};
    static prcopt_t prcopt;
    static solopt_t solopt;
    static filopt_t filopt;
    size_t n;

    for (size_t r = 0; r < sizeof(rnx) / sizeof(rnx[0]); r++) {
        uint8_t* seed = load("rinex", rnx[r], &n);
        int nfull = 0;
        for (size_t k = 0; k <= n; k += (k + 211 <= n || k == n) ? 211 : n - k) {
            nav_t* nav = (nav_t*)calloc(1, sizeof(nav_t));
            obs_t obs = {0};
            sta_t sta = {{0}};
            int stat;
            write_file("decode_negative.rnx", seed, k);
            stat = readrnx("decode_negative.rnx", 1, "", &obs, nav, &sta);
            readrnxc("decode_negative.rnx", nav);
            if (k == n) {
                nfull = stat;
            }
            free(obs.data);
            freenav(nav, 0xFF);
            free(nav);
        }
        CHECK(nfull >= 0, "rinex  %-5s cut every 211 bytes survived (full file status %d)", rnx[r], nfull);
        free(seed);
    }
    {
        uint8_t* seed = load("toml", "igs_rnx2rtkp_ppp", &n);
        for (size_t k = 0; k <= n; k += (k + 37 <= n || k == n) ? 37 : n - k) {
            write_file("decode_negative.toml", seed, k);
            resetsysopts();
            loadopts_toml("decode_negative.toml", sysopts);
            getsysopts(&prcopt, &solopt, &filopt);
        }
        printf("ok  : toml   cut every 37 bytes survived\n");
        resetsysopts();
        free(seed);
    }
    remove("decode_negative.rnx");
    remove("decode_negative.toml");
}

int main(int argc, char** argv) {
    if (argc > 1) {
        corpus = argv[1];
    }
    for (size_t i = 0; i < sizeof(fmts) / sizeof(fmts[0]); i++) {
        test_framed(&fmts[i]);
    }
    test_l6("clas", "clas", "2025_157_ch1_30f", 1, feed_clas);
    test_l6("l6e", "l6e", "2025_157_204_a", 0, feed_l6e);
    test_l6("l6d", "l6d", "2025_157_200_b", 0, feed_l6d);
    test_has_b2b();
    test_text();

    printf("%s: %d failure(s)\n", fails ? "FAILED" : "PASSED", fails);
    return fails ? 1 : 0;
}
