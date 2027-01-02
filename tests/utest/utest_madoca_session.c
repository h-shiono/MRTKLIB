/*------------------------------------------------------------------------------
 * unit test : MADOCA-PPP decoders over several postpos() sessions (#359)
 *
 * postpos() with a processing unit time (tu), or called again in the same
 * process, starts a session from new L6E and L6D decoders and closes the L6
 * files at its end. The decoder state used to outlive the session: a later
 * session began in the week, the satellite mask and the PRN lock of the one
 * before, and the L6D files of an earlier time were not read.
 *
 * args : output directory, configuration, rover obs, nav, L6E, L6D, L6D (2025/04/01 0:00 - 1:00)
 *
 *   (1) the first half hour after the second one: the epochs and positions of
 *       the first half hour alone
 *   (2) both halves as sessions of one call (tu = 1800 s): all epochs
 *   (3) no file is left open
 *   (4) the L6E file wrapped into RTCM3 type 4050: the epochs and positions of
 *       the L6E file, in the week of the observations
 *   (5) two rovers in one call (%r, the same observations): both have the
 *       epochs and positions of the first half hour alone
 *
 * Writes .pos files into the output directory.
 *-----------------------------------------------------------------------------*/
#include <fcntl.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "mrtklib/rtklib.h"

#define MAXEP 200
#define MAXDIFF 0.10 /* position difference (m): numerical noise of a threaded BLAS, not a missing correction */

static int fails = 0;

#define CHECK(cond, msg)                 \
    do {                                 \
        if (!(cond)) {                   \
            printf("FAIL: %s\n", (msg)); \
            fails++;                     \
        }                                \
    } while (0)

typedef struct {
    char time[24];
    double rr[3];
} epoch_t;

/* read a solution file (x/y/z or lat/lon/height), converted to ECEF */
static int read_pos(const char* file, epoch_t* ep) {
    FILE* fp = fopen(file, "r");
    char line[512];
    double p[3];
    int n = 0;

    if (!fp) return 0;
    while (n < MAXEP && fgets(line, sizeof(line), fp)) {
        if (line[0] == '%' || strlen(line) < 24 || sscanf(line + 23, "%lf %lf %lf", p, p + 1, p + 2) != 3) continue;
        memcpy(ep[n].time, line, 23);
        ep[n].time[23] = '\0';
        if (fabs(p[0]) <= 90.0) {
            p[0] *= D2R;
            p[1] *= D2R;
            pos2ecef(p, ep[n].rr);
        } else {
            memcpy(ep[n].rr, p, sizeof(p));
        }
        n++;
    }
    fclose(fp);
    return n;
}

/* wrap the frames of an L6E file into RTCM3 type 4050 */
static int wrap_4050(const char* l6e, const char* rtcm3) {
    FILE *fi = fopen(l6e, "rb"), *fo = fopen(rtcm3, "wb");
    uint8_t f[L6_RAW_LEN], m[3 + 219 + 3];
    int n = 0;

    while (fi && fo && fread(f, 1, sizeof(f), fi) == sizeof(f)) {
        memset(m, 0, sizeof(m));
        setbitu(m, 0, 8, 0xD3);
        setbitu(m, 14, 10, 219);
        setbitu(m, 24, 12, 4050);
        memcpy(m + 8, f + 4, 214); /* frame after the preamble, without R-S parity */
        setbitu(m, 222 * 8, 24, rtk_crc24q(m, 222));
        n += fwrite(m, 1, sizeof(m), fo) == sizeof(m);
    }
    if (fi) fclose(fi);
    if (fo) fclose(fo);
    return n;
}

static int copy_file(const char* src, const char* dst) {
    FILE *fi = fopen(src, "rb"), *fo = fopen(dst, "wb");
    char buff[65536];
    size_t n;
    int ok = fi && fo;

    while (ok && (n = fread(buff, 1, sizeof(buff), fi)) > 0) ok = fwrite(buff, 1, n, fo) == n;
    if (fi) fclose(fi);
    if (fo) ok = !fclose(fo) && ok;
    return ok;
}

/* largest position difference (m) over the epochs of a (-1: other epochs) */
static double max_diff(const epoch_t* a, int na, const epoch_t* b, int nb) {
    double dr[3], dmax = 0.0;
    int i, j;

    if (na != nb) return -1.0;
    for (i = 0; i < na; i++) {
        if (strcmp(a[i].time, b[i].time)) return -1.0;
        for (j = 0; j < 3; j++) dr[j] = a[i].rr[j] - b[i].rr[j];
        dmax = fmax(dmax, norm(dr, 3));
    }
    return dmax;
}

static int count_open(void) {
    int i, n = 0;

    for (i = 0; i < 1024; i++) n += fcntl(i, F_GETFD) != -1;
    return n;
}

int main(int argc, char** argv) {
    static prcopt_t prcopt;
    static solopt_t solopt;
    static filopt_t filopt;
    static epoch_t a[MAXEP], b[MAXEP], c[MAXEP], d[MAXEP], e[MAXEP], f[2][MAXEP];
    const double ep0[] = {2025, 4, 1, 0, 0, 0};
    gtime_t t0 = epoch2time(ep0), t1 = timeadd(t0, 1799.0), t2 = timeadd(t0, 1800.0), t3 = timeadd(t0, 3570.0);
    static const char* name[6] = {"first_alone.pos", "second.pos",   "first_after.pos",
                                  "units.pos",       "type4050.pos", "type4050.rtcm3"};
    static const char* rov[2] = {"AAAA", "BBBB"};
    static char file[6][MAXSTRPATH], robs[MAXSTRPATH], rpos[MAXSTRPATH], path[MAXSTRPATH];
    char* obs;
    mrtk_ctx_t* ctx;
    double diff, diff4050, diffr[2];
    int i, na, nb, nc, nd, ne, nf[2], nopen, nwrap;

    if (argc < 8) {
        printf("usage: utest_madoca_session outdir conf obs nav l6e l6d l6d\n");
        return 1;
    }
    printf("utest_madoca_session: MADOCA-PPP decoders over postpos() sessions (#359)\n");

    for (i = 0; i < 6; i++) snprintf(file[i], sizeof(file[i]), "%s/%s", argv[1], name[i]);

    ctx = mrtk_ctx_create();
    g_mrtk_ctx = ctx;
    resetsysopts();
    if (!loadopts(argv[2], sysopts)) {
        printf("FAIL: read %s\n", argv[2]);
        return 1;
    }
    getsysopts(&prcopt, &solopt, &filopt);

    nopen = count_open();
    postpos(ctx, t0, t1, 30.0, 0.0, &prcopt, &solopt, &filopt, argv + 3, argc - 3, file[0], "", "");
    postpos(ctx, t2, t3, 30.0, 0.0, &prcopt, &solopt, &filopt, argv + 3, argc - 3, file[1], "", "");
    postpos(ctx, t0, t1, 30.0, 0.0, &prcopt, &solopt, &filopt, argv + 3, argc - 3, file[2], "", "");
    postpos(ctx, t0, t3, 30.0, 1800.0, &prcopt, &solopt, &filopt, argv + 3, argc - 3, file[3], "", "");
    for (i = 0; i < 2; i++) {
        snprintf(path, sizeof(path), "%s/%s.obs", argv[1], rov[i]);
        CHECK(copy_file(argv[3], path), "copy the observations of a rover");
        snprintf(path, sizeof(path), "%s/rover_%s.pos", argv[1], rov[i]);
        remove(path);
    }
    snprintf(robs, sizeof(robs), "%s/%%r.obs", argv[1]);
    snprintf(rpos, sizeof(rpos), "%s/rover_%%r.pos", argv[1]);
    obs = argv[3];
    argv[3] = robs;
    postpos(ctx, t0, t1, 30.0, 0.0, &prcopt, &solopt, &filopt, argv + 3, argc - 3, rpos, "AAAA BBBB", "");
    argv[3] = obs;
    nwrap = wrap_4050(argv[5], file[5]);
    argv[5] = file[5];
    postpos(ctx, t0, t1, 30.0, 0.0, &prcopt, &solopt, &filopt, argv + 3, argc - 3, file[4], "", "");
    nopen = count_open() - nopen;
    g_mrtk_ctx = NULL;
    mrtk_ctx_destroy(ctx);

    na = read_pos(file[0], a);
    nb = read_pos(file[1], b);
    nc = read_pos(file[2], c);
    nd = read_pos(file[3], d);
    ne = read_pos(file[4], e);
    for (i = 0; i < 2; i++) {
        snprintf(path, sizeof(path), "%s/rover_%s.pos", argv[1], rov[i]);
        nf[i] = read_pos(path, f[i]);
        diffr[i] = max_diff(a, na, f[i], nf[i]);
        printf("  rover %s: %d epochs, largest difference %.4f m\n", rov[i], nf[i], diffr[i]);
        CHECK(diffr[i] >= 0.0 && diffr[i] < MAXDIFF, "(5) each rover: epochs and positions of a run alone");
    }
    printf("  epochs: first half %d, second half %d, first half again %d, both with tu %d\n", na, nb, nc, nd);
    CHECK(na > 50 && nb > 50, "(1) both halves have solutions");
    diff = max_diff(a, na, c, nc);
    diff4050 = max_diff(a, na, e, ne);
    printf("  first half again: largest difference %.4f m, files left open %d\n", diff, nopen);
    printf("  type 4050: %d messages, %d epochs, largest difference %.4f m\n", nwrap, ne, diff4050);
    CHECK(nc == na && diff >= 0.0, "(1) first half after the second: same epochs as alone");
    CHECK(diff >= 0.0 && diff < MAXDIFF, "(1) first half after the second: same positions as alone");
    CHECK(nd == na + nb, "(2) sessions of one call: epochs of both halves");
    CHECK(nopen == 0, "(3) no file left open");
    CHECK(nwrap > 0 && diff4050 >= 0.0 && diff4050 < MAXDIFF, "(4) type 4050: epochs and positions of the L6E file");

    if (fails) {
        printf("utest_madoca_session: %d FAILED\n", fails);
        return 1;
    }
    printf("utest_madoca_session: all passed\n");
    return 0;
}
