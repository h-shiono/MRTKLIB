/*------------------------------------------------------------------------------
 * unit test : MADOCA-PPP decoder state per stream (#359)
 *
 * The L6E (orbit, clock, bias) and L6D (wide-area ionosphere) decoders assemble
 * a message from several frames and keep the satellite mask between messages.
 * That state used to be global: two decoders in a process mixed their frames
 * and a new session started from the state of the previous one. It is now part
 * of rtcm_t and mdcl6d_t. Checked here, on the utest_l6_route SBF fixtures:
 *   (1) two L6E decoders fed the same blocks in turn give the messages and the
 *       corrections of a single one, and each keeps its own week reference
 *   (2) the same for two L6D decoders
 *   (3) init_rtcm(), init_mcssr() and init_miono() leave nothing of a previous
 *       stream
 *   (4) the RTK server with the same L6E stream in two inputs decodes both as
 *       one input alone, and a restart begins with empty decoders
 *   (5) the same for L6D, with the region delivered to nav.pppiono
 *   (6) the server starts at the wall clock (files without time tags), not at
 *       the time of the data: L6E and L6D get the GPS week of the rover, also
 *       L6D from a UBX receiver, whose L6 messages have no week
 *
 * Explicit CHECK macro (not assert) so it is robust under -DNDEBUG.
 *-----------------------------------------------------------------------------*/
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "mrtklib/rtklib.h"

#define FILE_L6E "l6route_g5.sbf"
#define FILE_L6D "l6route_iono.sbf"
#define FILE_L6D_UBX "l6route_ubx_iono.ubx"
#define WEEK_OFS 10 /* week reference of the second decoder relative to the first */

static int fails = 0;

#define CHECK(cond, msg)                 \
    do {                                 \
        if (!(cond)) {                   \
            printf("FAIL: %s\n", (msg)); \
            fails++;                     \
        }                                \
    } while (0)

static long read_file(const char* file, uint8_t** buf) {
    FILE* fp = fopen(file, "rb");
    long len;

    *buf = NULL;
    if (!fp) return 0;
    fseek(fp, 0, SEEK_END);
    len = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    if (len <= 0 || !(*buf = (uint8_t*)malloc(len)) || fread(*buf, 1, len, fp) != (size_t)len) {
        free(*buf);
        *buf = NULL;
        len = 0;
    }
    fclose(fp);
    return len;
}

/* length of the SBF block at buf[i] (0: none) */
static int sbf_block(const uint8_t* buf, long len, long i) {
    int n;

    if (i + 14 > len || buf[i] != '$' || buf[i + 1] != '@') return 0;
    n = buf[i + 6] | (buf[i + 7] << 8);
    return n < 14 || i + n > len ? 0 : n;
}

/* time of the first block, shifted by dweek weeks */
static gtime_t first_time(const uint8_t* buf, long len, int dweek) {
    gtime_t t0 = {0};
    long i;

    for (i = 0; i < len; i++) {
        if (sbf_block(buf, len, i)) {
            uint32_t tow = buf[i + 8] | (buf[i + 9] << 8) | (buf[i + 10] << 16) | ((uint32_t)buf[i + 11] << 24);
            return gpst2time((buf[i + 12] | (buf[i + 13] << 8)) + dweek, tow * 1e-3);
        }
    }
    return t0;
}

/* one stream: receiver decoder, L6E decoder (in rtcm) and L6D decoder */
typedef struct {
    raw_t* raw;
    rtcm_t* rtcm;
    mdcl6d_t* mdc;
    int nl6e, nl6d; /* messages decoded */
} dec_t;

static void dec_free(dec_t* d) {
    if (d->raw) free_raw(d->raw);
    if (d->rtcm) free_rtcm(d->rtcm);
    free(d->raw);
    free(d->rtcm);
    free(d->mdc);
    memset(d, 0, sizeof(*d));
}

static int dec_new(dec_t* d, gtime_t t) {
    d->raw = (raw_t*)calloc(1, sizeof(raw_t));
    d->rtcm = (rtcm_t*)calloc(1, sizeof(rtcm_t)); /* ~7.5 MB: heap only */
    d->mdc = (mdcl6d_t*)calloc(1, sizeof(mdcl6d_t));
    d->nl6e = d->nl6d = 0;
    if (!d->raw || !d->rtcm || !d->mdc || !init_raw(d->raw, STRFMT_SEPT) || !init_rtcm(d->rtcm)) {
        dec_free(d);
        return 0;
    }
    init_mcssr(d->rtcm, t);
    init_miono(d->mdc, t);
    return 1;
}

static void dec_input(dec_t* d, const uint8_t* blk, int len) {
    int i, j, ret;

    for (i = 0; i < len; i++) {
        ret = input_sbf(d->raw, d->rtcm, blk[i]);
        if (ret == 15) d->nl6e++;
        if (ret == 16) {
            d->mdc->ftag = d->raw->l6tag;
            for (j = 0; j < L6_FRAME_LEN; j++) {
                if (input_qzssl6d(d->mdc, d->rtcm->buff[j]) == 10) d->nl6d++;
            }
        }
    }
}

/* feed each block of a file to the n decoders in turn */
static void feed(dec_t* d, int n, const uint8_t* buf, long len) {
    long i;
    int j, nb;

    for (i = 0; i < len; i += nb) {
        if (!(nb = sbf_block(buf, len, i))) {
            nb = 1;
            continue;
        }
        for (j = 0; j < n; j++) dec_input(d + j, buf + i, nb);
    }
}

#define SAME(m) (!memcmp(&a[i].m, &b[i].m, sizeof(a[i].m)))

/* corrections equal, with the epochs of b later than those of a by dt s */
static int same_ssr(const ssr_t* a, const ssr_t* b, double dt) {
    int i, j, nt = 0;

    for (i = 0; i < MAXSAT; i++) {
        for (j = 0; j < 6; j++) {
            if (!a[i].t0[j].time != !b[i].t0[j].time) return 0;
            if (!a[i].t0[j].time) continue;
            if (timediff(b[i].t0[j], a[i].t0[j]) != dt) return 0;
            nt++;
        }
        if (!SAME(udi) || !SAME(iod) || !SAME(iode) || !SAME(ura) || !SAME(deph) || !SAME(ddeph) || !SAME(dclk) ||
            !SAME(cbias) || !SAME(vcbias) || !SAME(pbias) || !SAME(vpbias) || !SAME(discnt)) {
            return 0;
        }
    }
    return nt > 0;
}

static void test_l6e(const uint8_t* buf, long len) {
    dec_t solo = {0}, d[2] = {{0}};
    gtime_t t = first_time(buf, len, 0);

    if (!dec_new(&solo, t) || !dec_new(d, t) || !dec_new(d + 1, first_time(buf, len, WEEK_OFS))) {
        CHECK(0, "(1) allocation");
    } else {
        feed(&solo, 1, buf, len);
        feed(d, 2, buf, len);
        CHECK(solo.nl6e > 0, "(1) L6E: one decoder decodes the fixture");
        CHECK(d[0].nl6e == solo.nl6e && d[1].nl6e == solo.nl6e, "(1) L6E: messages of two decoders as of one");
        CHECK(same_ssr(solo.rtcm->ssr, d[0].rtcm->ssr, 0.0), "(1) L6E: corrections of the first decoder");
        CHECK(same_ssr(solo.rtcm->ssr, d[1].rtcm->ssr, WEEK_OFS * 604800.0),
              "(1) L6E: corrections of the second decoder, in the week of its own reference");
        printf("  (1) L6E: %d messages alone, %d and %d in turn\n", solo.nl6e, d[0].nl6e, d[1].nl6e);
    }
    dec_free(&solo);
    dec_free(d);
    dec_free(d + 1);
}

static void test_l6d(const uint8_t* buf, long len) {
    dec_t solo = {0}, d[2] = {{0}};
    gtime_t t = first_time(buf, len, 0);

    if (!dec_new(&solo, t) || !dec_new(d, t) || !dec_new(d + 1, first_time(buf, len, WEEK_OFS))) {
        CHECK(0, "(2) allocation");
    } else {
        feed(&solo, 1, buf, len);
        feed(d, 2, buf, len);
        CHECK(solo.nl6d > 0 && solo.mdc->re.rvalid, "(2) L6D: one decoder decodes the fixture");
        CHECK(d[0].nl6d == solo.nl6d && d[1].nl6d == solo.nl6d, "(2) L6D: messages of two decoders as of one");
        CHECK(!memcmp(&solo.mdc->re, &d[0].mdc->re, sizeof(miono_region_t)) && solo.mdc->rid == d[0].mdc->rid,
              "(2) L6D: region of the first decoder");
        CHECK(d[1].mdc->rid == solo.mdc->rid && d[1].mdc->re.narea == solo.mdc->re.narea &&
                  timediff(d[1].mdc->time, solo.mdc->time) == WEEK_OFS * 604800.0,
              "(2) L6D: region of the second decoder, in the week of its own reference");
        printf("  (2) L6D: %d messages alone, %d and %d in turn\n", solo.nl6d, d[0].nl6d, d[1].nl6d);
    }
    dec_free(&solo);
    dec_free(d);
    dec_free(d + 1);
}

static void test_init(const uint8_t* l6e, long nl6e, const uint8_t* l6d, long nl6d) {
    dec_t d = {0}, clean = {0};
    gtime_t t = gpst2time(2400, 0.0), time0 = {0};

    if (!dec_new(&d, first_time(l6e, nl6e, 0)) || !dec_new(&clean, t)) {
        CHECK(0, "(3) allocation");
    } else {
        feed(&d, 1, l6e, nl6e);
        feed(&d, 1, l6d, nl6d);
        CHECK(memcmp(&d.rtcm->mcssr, &clean.rtcm->mcssr, sizeof(mcssr_t)) &&
                  memcmp(d.mdc->st, clean.mdc->st, sizeof(d.mdc->st)),
              "(3) the decoders hold a state after the fixtures");
        init_mcssr(d.rtcm, t);
        init_miono(d.mdc, t);
        CHECK(!memcmp(&d.rtcm->mcssr, &clean.rtcm->mcssr, sizeof(mcssr_t)), "(3) init_mcssr() clears the L6E state");
        CHECK(!memcmp(d.mdc->st, clean.mdc->st, sizeof(d.mdc->st)), "(3) init_miono() clears the L6D state");

        feed(&d, 1, l6e, nl6e);
        free_rtcm(d.rtcm);
        CHECK(init_rtcm(d.rtcm), "(3) init_rtcm()");
        init_mcssr(clean.rtcm, time0);
        CHECK(!memcmp(&d.rtcm->mcssr, &clean.rtcm->mcssr, sizeof(mcssr_t)), "(3) init_rtcm() clears the L6E state");
    }
    dec_free(&d);
    dec_free(&clean);
}

/* run the server on an SBF file in the inputs of mask (bit i: input i), and on a
 * UBX file in the last input unless ubx is NULL, until they are read to the end and the L6E decoders are set up */
static int run_server(rtksvr_t* svr, const char* file, long len, int mask, const char* ubx, long nubx) {
    int strs[8] = {0}, formats[3] = {STRFMT_SEPT, STRFMT_SEPT, STRFMT_SEPT}, i, k, done = 0;
    uint64_t inb;
    char none[] = "", path[256], path_ubx[256], errmsg[MAXSTRPATH + 64] = "";
    char *paths[8], *cmds[3] = {none, none, none}, *opts[3] = {none, none, none};
    double pos[3] = {0};
    solopt_t solopt[2] = {solopt_default, solopt_default};
    prcopt_t opt = prcopt_default;
    gtime_t rst = {0};

    opt.correction = CORR_QZS_MADOCA;
    opt.ionocorr = 1;
    opt.ionoopt = IONOOPT_EST;
    snprintf(path, sizeof(path), "%s", file);
    for (i = 0; i < 8; i++) {
        paths[i] = none;
        if (i < 3 && (mask & (1 << i))) {
            strs[i] = STR_FILE;
            paths[i] = path;
        }
    }
    if (ubx) {
        snprintf(path_ubx, sizeof(path_ubx), "%s", ubx);
        strs[2] = STR_FILE;
        paths[2] = path_ubx;
        formats[2] = STRFMT_UBX;
        mask |= 4;
    }
    /* 4096 bytes (the minimum) a cycle and input: the inputs alternate within a message */
    if (!rtksvrstart(svr, 1, 4096, strs, paths, formats, 0, cmds, cmds, opts, 0, 0, pos, &opt, solopt, NULL, rst,
                     errmsg)) {
        printf("FAIL: rtksvrstart: %s\n", errmsg);
        return 0;
    }
    for (k = 0; k < 2000 && !done; k++) {
        rtksvrlock(svr);
        done = svr->mcssr_init;
        rtksvrunlock(svr);
        for (i = 0; i < 3; i++) {
            if (!(mask & (1 << i))) continue;
            strsum(svr->stream + i, &inb, NULL, NULL, NULL);
            done = done && inb >= (uint64_t)(ubx && i == 2 ? nubx : len);
        }
        if (!done) sleepms(5);
    }
    rtksvrstop(svr, cmds); /* the thread ends after decoding what it has read */
    return done;
}

static int in_week(gtime_t t, gtime_t ref) { return fabs(timediff(t, ref)) < 302400.0; }

static void test_server(const char* file, long len, int l6d, gtime_t tdata) {
    rtksvr_t* svr = rtksvrnew(); /* ~51 MB: heap only */
    mcssr_t* mc = (mcssr_t*)malloc(sizeof(mcssr_t));
    miono_t* mi = (miono_t*)malloc(sizeof(miono_t));
    const mdcl6d_t *m0, *m2;
    char msg[128];
    uint32_t n;
    int i, rid, nr = 0, nc = 0, nw = 0;

    if (!svr || !mc || !mi) {
        CHECK(0, "(4) allocation");
        if (svr) rtksvrfree(svr);
        free(svr);
        free(mc);
        free(mi);
        return;
    }
    snprintf(msg, sizeof(msg), "%s: server with one input", file);
    CHECK(run_server(svr, file, len, 1, NULL, 0), msg);
    n = svr->nmsg[0][7];
    *mc = svr->rtcm[0].mcssr;
    *mi = svr->mdciono ? svr->mdciono[0].st[0] : (miono_t){{0}};
    CHECK(!svr->mcssr_multi, "one input: not reported as several L6E streams");

    snprintf(msg, sizeof(msg), "%s: server with two inputs", file);
    CHECK(run_server(svr, file, len, 1 | 4, NULL, 0), msg);

    if (!l6d) {
        CHECK(n > 0 && svr->nmsg[0][7] == n && svr->nmsg[2][7] == n, "(4) server: L6E messages per input as alone");
        CHECK(mc->tow0 >= 0 && svr->rtcm[0].mcssr.ns == mc->ns && svr->rtcm[2].mcssr.ns == mc->ns,
              "(4) server: satellite mask per input as alone");
        CHECK(same_ssr(svr->rtcm[0].ssr, svr->rtcm[2].ssr, 0.0), "(4) server: same corrections from both inputs");
        CHECK(svr->mcssr_multi, "(4) server: L6E in two inputs reported");
        for (i = 0; i < MAXSAT; i++) {
            if (svr->rtcm[2].ssr[i].t0[1].time == 0) continue;
            nc++;
            nw += in_week(svr->rtcm[2].ssr[i].t0[1], tdata);
        }
        CHECK(in_week(svr->rtcm[0].mcssr.gt, tdata) && in_week(svr->rtcm[2].mcssr.gt, tdata),
              "(6) server L6E: week of the rover in both decoders");
        CHECK(nc > 0 && nw == nc, "(6) server L6E: clock corrections in the week of the rover");
        printf("  (6) server L6E: %d of %d clock corrections in the week of the rover\n", nw, nc);
        printf("  (4) server L6E: %u messages alone, %u and %u with two inputs\n", n, svr->nmsg[0][7], svr->nmsg[2][7]);

        CHECK(run_server(svr, file, len, 0, NULL, 0), "(4) restart without input");
        for (i = 0; i < 3; i++) {
            CHECK(svr->rtcm[i].mcssr.prn == -1 && svr->rtcm[i].mcssr.tow0 == -1 && svr->rtcm[i].mcssr.ns == 0,
                  "(4) restart: empty L6E decoders");
            CHECK(timediff(svr->rtcm[i].mcssr.gt, svr->rtcm[0].mcssr.gt) == 0.0 && svr->rtcm[i].mcssr.gt.time,
                  "(4) restart: one week reference for all inputs");
        }
        CHECK(!svr->mcssr_multi, "(4) restart: report armed again");
    } else if (svr->mdciono && svr->nav.pppiono) {
        m0 = svr->mdciono;
        m2 = svr->mdciono + 2 * MIONO_MAX_PRN;
        CHECK(mi->tow0 >= 0, "(5) server: L6D decoded with one input");
        CHECK(!memcmp(&m0->st[0], mi, sizeof(*mi)) && !memcmp(&m2->st[0], mi, sizeof(*mi)),
              "(5) server: L6D state per input as alone");
        for (rid = 0; rid < MIONO_MAX_RID; rid++) nr += svr->nav.pppiono->re[rid] != NULL;
        CHECK(nr > 0 && svr->nav.pppiono->re[m2->rid], "(5) server: region delivered to nav.pppiono");
        CHECK(in_week(m0->st[0].gt, tdata) && in_week(m2->st[0].gt, tdata),
              "(6) server L6D: week of the rover in both decoders");
        for (rid = 0; rid < MIONO_MAX_RID; rid++) {
            const miono_region_t* re = svr->nav.pppiono->re[rid];
            if (!re) continue;
            for (i = 0; i < MIONO_MAX_ANUM * MAXSAT; i++) {
                gtime_t t0 = re->area[i / MAXSAT].sat[i % MAXSAT].t0;
                if (t0.time == 0) continue;
                nc++;
                nw += in_week(t0, tdata);
            }
        }
        CHECK(nc > 0 && nw == nc, "(6) server L6D: corrections of the region in the week of the rover");
        printf("  (6) server L6D: %d of %d corrections in the week of the rover\n", nw, nc);
        printf("  (5) server L6D: %d region(s), rid %d and %d\n", nr, m0->rid, m2->rid);
    } else {
        CHECK(0, "(5) server: L6D decoders allocated");
    }
    rtksvrfree(svr);
    free(svr);
    free(mc);
    free(mi);
}

/* L6D from a UBX receiver next to an SBF rover without L6D */
static void test_server_ubx(const char* file, long len, const char* ubx, long nubx, gtime_t tdata) {
    rtksvr_t* svr = rtksvrnew(); /* ~51 MB: heap only */
    const miono_t* st;
    int i, n = 0;

    if (!svr) {
        CHECK(0, "(6) allocation");
        return;
    }
    CHECK(run_server(svr, file, len, 1, ubx, nubx), "(6) server with an SBF rover and UBX L6D");
    for (i = 0; svr->mdciono && i < MIONO_MAX_PRN; i++) {
        st = svr->mdciono[2 * MIONO_MAX_PRN + i].st + i;
        if (st->tow0 < 0) continue;
        n++;
        CHECK(in_week(st->gt, tdata), "(6) server UBX L6D: week of the rover");
    }
    CHECK(n > 0, "(6) server UBX L6D: decoded");
    printf("  (6) server UBX L6D: %d PRN(s) decoded\n", n);
    rtksvrfree(svr);
    free(svr);
}

int main(void) {
    uint8_t *l6e, *l6d, *ubx;
    long nl6e = read_file(FILE_L6E, &l6e), nl6d = read_file(FILE_L6D, &l6d), nubx = read_file(FILE_L6D_UBX, &ubx);

    printf("utest_madoca_ctx: MADOCA-PPP decoder state per stream (#359)\n");

    CHECK(nl6e > 0 && nl6d > 0 && nubx > 0, "read the fixtures");
    if (nl6e > 0 && nl6d > 0 && nubx > 0) {
        test_l6e(l6e, nl6e);
        test_l6d(l6d, nl6d);
        test_init(l6e, nl6e, l6d, nl6d);
        test_server(FILE_L6E, nl6e, 0, first_time(l6e, nl6e, 0));
        test_server(FILE_L6D, nl6d, 1, first_time(l6d, nl6d, 0));
        test_server_ubx(FILE_L6E, nl6e, FILE_L6D_UBX, nubx, first_time(l6e, nl6e, 0));
    }
    free(l6e);
    free(l6d);
    free(ubx);

    if (fails) {
        printf("utest_madoca_ctx: %d FAILED\n", fails);
        return 1;
    }
    printf("utest_madoca_ctx: all passed\n");
    return 0;
}
