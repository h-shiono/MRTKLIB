/* A damaged Bias-SINEX is reported by the reader. mrtk post keeps running.
 * A healthy file must yield exactly the same biases. */
#define _POSIX_C_SOURCE 200809L /* mkdtemp(), rmdir() under -std=c11 */
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include "mrtklib/mrtk_bias_sinex.h"
#include "mrtklib/mrtk_context.h"
#include "mrtklib/mrtk_opt.h"
#include "mrtklib/mrtk_postpos.h"

#define HEALTHY_HASH 1624952912822739602ULL
#define HEALTHY_N 667

extern int showmsg(const char* format, ...) {
    (void)format;
    return 0;
}
extern void settspan(gtime_t ts, gtime_t te) {
    (void)ts;
    (void)te;
}
extern void settime(gtime_t time) { (void)time; }

static int failed = 0;

static uint64_t mix(uint64_t h, uint64_t v) {
    h ^= v;
    return h * 0x100000001b3ULL;
}

static uint64_t mixd(uint64_t h, double d) {
    uint64_t u = 0;
    memcpy(&u, &d, sizeof u);
    return mix(h, u);
}

static uint64_t mixbia(uint64_t h, const bia_t* b) {
    h = mix(h, (uint64_t)b->type);
    h = mix(h, (uint64_t)b->t0.time);
    h = mixd(h, b->t0.sec);
    h = mix(h, (uint64_t)b->t1.time);
    h = mixd(h, b->t1.sec);
    h = mix(h, (uint64_t)b->code[0]);
    h = mix(h, (uint64_t)b->code[1]);
    h = mixd(h, b->val);
    h = mixd(h, b->valstd);
    h = mixd(h, b->slp);
    h = mixd(h, b->slpstd);
    return h;
}

/* Locks a healthy file: a change to any stored bias fails this test. */
static uint64_t fingerprint(int n) {
    biass_t* s = getbiass();
    uint64_t h = 14695981039346656037ULL;
    int i, k, j;

    h = mix(h, (uint64_t)(uint32_t)n);
    for (i = 0; i < MAXSAT; i++) {
        for (k = 0; k < s->sat.ncb[i]; k++) {
            h = mixbia(h, &s->sat.cb[i][k]);
        }
        for (k = 0; k < s->sat.npb[i]; k++) {
            h = mixbia(h, &s->sat.pb[i][k]);
        }
        h = mix(h, (uint64_t)s->sat.ncb[i]);
        h = mix(h, (uint64_t)s->sat.npb[i]);
    }
    h = mix(h, (uint64_t)s->nsta);
    for (i = 0; i < s->nsta; i++) {
        h = mix(h, (uint64_t)(unsigned char)s->sta[i].name[0]);
        for (k = 0; k < MAXBSNXSYS; k++) {
            for (j = 0; j < s->sta[i].nsyscb[k]; j++) {
                h = mixbia(h, &s->sta[i].syscb[k][j]);
            }
        }
        for (k = 0; k < MAXSAT; k++) {
            for (j = 0; j < s->sta[i].nsatcb[k]; j++) {
                h = mixbia(h, &s->sta[i].satcb[k][j]);
            }
        }
    }
    return h;
}

static void expect_healthy(const char* path) {
    int n = readbsnx(path);
    uint64_t h = fingerprint(n);

    if (n != HEALTHY_N || h != HEALTHY_HASH) {
        printf("FAIL healthy file: n=%d fingerprint=%llu (expected n=%d fingerprint=%llu)\n", n, (unsigned long long)h,
               HEALTHY_N, (unsigned long long)HEALTHY_HASH);
        failed++;
    }
}

/* One byte in every 200, as in the damaged bias file from the evaluation. */
static int write_damaged(const char* src, const char* dst) {
    FILE* in = fopen(src, "rb");
    FILE* out;
    long i = 0;
    int c;

    if (!in) {
        return -1;
    }
    out = fopen(dst, "wb");
    if (!out) {
        fclose(in);
        return -1;
    }
    while ((c = fgetc(in)) != EOF) {
        if (i % 200 == 0 && c != '\n' && c != '\r') {
            c = '?';
        }
        fputc(c, out);
        i++;
    }
    fclose(in);
    fclose(out);
    return 0;
}

static void expect_damaged_rejected(const char* path) {
    int n = readbsnx(path);

    if (n > 0 && n == HEALTHY_N && fingerprint(n) == HEALTHY_HASH) {
        printf("FAIL damaged file stored the healthy biases\n");
        failed++;
    }
}

static int run_post(const char* bin, char* const* av, char* err, size_t errlen) {
    int fds[2];
    pid_t pid;
    int status;
    size_t kept = 0;

    err[0] = '\0';
    if (pipe(fds) != 0) {
        return -1;
    }
    pid = fork();
    if (pid < 0) {
        close(fds[0]);
        close(fds[1]);
        return -1;
    }
    if (pid == 0) {
        dup2(fds[1], STDERR_FILENO);
        close(fds[0]);
        close(fds[1]);
        execv(bin, av);
        _exit(127);
    }
    close(fds[1]);
    for (;;) {
        char sink[256];
        char* dst = sink;
        size_t room = sizeof(sink);
        ssize_t n;

        if (kept + 1 < errlen) {
            dst = err + kept;
            room = errlen - 1 - kept;
        }
        n = read(fds[0], dst, room);
        if (n < 0) {
            continue;
        }
        if (n == 0) {
            break;
        }
        if (dst != sink) {
            kept += (size_t)n;
        }
    }
    err[kept] = '\0';
    close(fds[0]);
    if (waitpid(pid, &status, 0) < 0 || !WIFEXITED(status)) {
        return -1;
    }
    return WEXITSTATUS(status);
}

/* A line longer than 160, and a line longer than the 255-byte buffer. */
static void expect_long_records(const char* dir) {
    char path[256];
    char line[401];
    FILE* fp;
    int n;

    snprintf(path, sizeof path, "%s/long.bia", dir);
    fp = fopen(path, "w");
    if (!fp) {
        printf("FAIL writing the long line\n");
        failed++;
        return;
    }
    fputs("%=BIA 1.00 COD 2026:021:00000 COD 2026:021:00000 2026:022:00000 R 00000000\n", fp);
    fputs("+BIAS/SOLUTION\n", fp);
    memset(line, ' ', 200);
    line[200] = '\0';
    memcpy(line + 1, "OSB ", 4);
    memcpy(line + 11, "G01", 3);
    memcpy(line + 25, "C1C", 3);
    memcpy(line + 35, "2026:021:00000", 14);
    memcpy(line + 50, "2026:022:00000", 14);
    memcpy(line + 65, "ns", 2);
    memcpy(line + 70, "              -6.1961", 21);
    fprintf(fp, "%s\n", line);
    memset(line, ' ', 400);
    line[400] = '\0';
    memcpy(line + 1, "OSB ", 4);
    memcpy(line + 11, "G02", 3);
    memcpy(line + 25, "C1C", 3);
    memcpy(line + 35, "2026:021:00000", 14);
    memcpy(line + 50, "2026:022:00000", 14);
    memcpy(line + 65, "ns", 2);
    memcpy(line + 70, "              -1.0000", 21);
    fprintf(fp, "%s\n", line);
    fputs("-BIAS/SOLUTION\n", fp);
    fputs("%=ENDBIA\n", fp);
    fclose(fp);
    n = readbsnx(path);
    if (n != 2) {
        printf("FAIL long line: n=%d\n", n);
        failed++;
    }
    remove(path);
}

/* A station read before another file must not stay loaded. */
static void expect_station_then_healthy(const char* healthy, const char* dir) {
    char path[256];
    char line[128];
    FILE* fp;

    snprintf(path, sizeof path, "%s/sta.bia", dir);
    fp = fopen(path, "w");
    if (!fp) {
        printf("FAIL writing the station bias\n");
        failed++;
        return;
    }
    fputs("%=BIA 1.00 COD 2026:021:00000 COD 2026:021:00000 2026:022:00000 R 00000000\n", fp);
    fputs("+BIAS/SOLUTION\n", fp);
    memset(line, ' ', 103);
    line[103] = '\0';
    memcpy(line + 1, "OSB ", 4);
    memcpy(line + 11, "G01", 3);
    memcpy(line + 15, "TESTSTA  ", 9);
    memcpy(line + 25, "C1C", 3);
    memcpy(line + 35, "2026:021:00000", 14);
    memcpy(line + 50, "2026:022:00000", 14);
    memcpy(line + 65, "ns", 2);
    memcpy(line + 70, "              -6.1961", 21);
    fprintf(fp, "%s\n", line);
    fputs("-BIAS/SOLUTION\n", fp);
    fputs("%=ENDBIA\n", fp);
    fclose(fp);
    if (readbsnx(path) != 1) {
        printf("FAIL station bias was not read\n");
        failed++;
    }
    remove(path);
    expect_healthy(healthy);
}

static void expect_cli(const char* bin, const char* obs, const char* nav, const char* bad, const char* dir) {
    char err[4096];
    char out[256];
    char* av[10];
    int status;

    snprintf(out, sizeof out, "%s/bad.pos", dir);
    remove(out);
    av[0] = "mrtk";
    av[1] = "post";
    av[2] = "-p";
    av[3] = "0";
    av[4] = "-o";
    av[5] = out;
    av[6] = (char*)obs;
    av[7] = (char*)nav;
    av[8] = (char*)bad;
    av[9] = NULL;
    status = run_post(bin, av, err, sizeof err);
    if (status != 0 || !strstr(err, "bias sinex")) {
        printf("FAIL mrtk post damaged file: status %d (processing must continue) or no message\n", status);
        printf("stderr: %s\n", err);
        failed++;
    }
    remove(out);
}

/* One solution line: satellite id, station (empty or 9 chars), value of 21 characters. */
static int write_osb(const char* path, const char* sat, const char* sta, const char* val, int extra_good) {
    char line[128];
    FILE* fp = fopen(path, "w");

    if (!fp) {
        return -1;
    }
    fputs("%=BIA 1.00 COD 2026:021:00000 COD 2026:021:00000 2026:022:00000 R 00000000\n", fp);
    fputs("+BIAS/SOLUTION\n", fp);
    memset(line, ' ', 103);
    line[103] = '\0';
    memcpy(line + 1, "OSB ", 4);
    memcpy(line + 11, sat, 3);
    if (sta) {
        memcpy(line + 15, sta, 9);
    }
    memcpy(line + 25, "C1C", 3);
    memcpy(line + 35, "2026:021:00000", 14);
    memcpy(line + 50, "2026:022:00000", 14);
    memcpy(line + 65, "ns", 2);
    memcpy(line + 70, val, 21);
    fprintf(fp, "%s\n", line);
    if (extra_good) {
        memset(line, ' ', 103);
        line[103] = '\0';
        memcpy(line + 1, "OSB ", 4);
        memcpy(line + 11, "G01", 3);
        memcpy(line + 25, "C1C", 3);
        memcpy(line + 35, "2026:021:00000", 14);
        memcpy(line + 50, "2026:022:00000", 14);
        memcpy(line + 65, "ns", 2);
        memcpy(line + 70, "              -6.1961", 21);
        fprintf(fp, "%s\n", line);
    }
    fputs("-BIAS/SOLUTION\n", fp);
    fputs("%=ENDBIA\n", fp);
    fclose(fp);
    return 0;
}

/* An unknown PRN is skipped; the following good record stays. */
static void expect_unknown_sat(const char* dir) {
    char path[256];
    biass_t* s;

    snprintf(path, sizeof path, "%s/unk.bia", dir);
    if (write_osb(path, "G99", NULL, "              -6.1961", 1) != 0) {
        printf("FAIL writing the unknown-satellite file\n");
        failed++;
        return;
    }
    if (readbsnx(path) != 1) {
        printf("FAIL unknown satellite rejected the whole file\n");
        failed++;
        return;
    }
    s = getbiass();
    if (s->sat.ncb[0] != 1) {
        printf("FAIL unknown satellite dropped the good record\n");
        failed++;
    }
}

/* 1E+999 is not a finite bias. The record beside it is kept. */
static void expect_nonfinite(const char* dir) {
    char path[256];
    biass_t* s;

    snprintf(path, sizeof path, "%s/inf.bia", dir);
    if (write_osb(path, "G02", NULL, "               1E+999", 1) != 0) {
        printf("FAIL writing the non-finite file\n");
        failed++;
        return;
    }
    if (readbsnx(path) != 1) {
        printf("FAIL non-finite value rejected the whole file\n");
        failed++;
        return;
    }
    s = getbiass();
    if (s->sat.ncb[1] != 0 || s->sat.ncb[0] != 1) {
        printf("FAIL non-finite value was stored or the good record was dropped\n");
        failed++;
    }
}

static void write_osb_line(FILE* fp, const char* sat) {
    char line[128];

    memset(line, ' ', 103);
    line[103] = '\0';
    memcpy(line + 1, "OSB ", 4);
    memcpy(line + 11, sat, 3);
    memcpy(line + 25, "C1C", 3);
    memcpy(line + 35, "2026:021:00000", 14);
    memcpy(line + 50, "2026:022:00000", 14);
    memcpy(line + 65, "ns", 2);
    memcpy(line + 70, "              -6.1961", 21);
    fprintf(fp, "%s\n", line);
}

/* Several copies of one skipped record are one summary, not one line each. */
static void expect_skip_summary(const char* dir) {
    char path[256], errpath[256], buf[4096];
    FILE* fp;
    int saved, fd, n, hits;
    char* p;
    size_t got;

    snprintf(path, sizeof path, "%s/sum.bia", dir);
    snprintf(errpath, sizeof errpath, "%s/sum.err", dir);
    fp = fopen(path, "w");
    if (!fp) {
        printf("FAIL writing the repeated unknown-satellite file\n");
        failed++;
        return;
    }
    fputs("%=BIA 1.00 COD 2026:021:00000 COD 2026:021:00000 2026:022:00000 R 00000000\n", fp);
    fputs("+BIAS/SOLUTION\n", fp);
    write_osb_line(fp, "G99");
    write_osb_line(fp, "G99");
    write_osb_line(fp, "G99");
    write_osb_line(fp, "G01");
    fputs("-BIAS/SOLUTION\n", fp);
    fputs("%=ENDBIA\n", fp);
    fclose(fp);

    saved = dup(STDERR_FILENO);
    fd = open(errpath, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (saved < 0 || fd < 0 || dup2(fd, STDERR_FILENO) < 0) {
        printf("FAIL capturing the skip summary\n");
        failed++;
        if (fd >= 0) {
            close(fd);
        }
        if (saved >= 0) {
            close(saved);
        }
        return;
    }
    close(fd);
    n = readbsnx(path);
    fflush(stderr);
    dup2(saved, STDERR_FILENO);
    close(saved);

    fp = fopen(errpath, "r");
    got = fp ? fread(buf, 1, sizeof buf - 1, fp) : 0;
    if (fp) {
        fclose(fp);
    }
    buf[got] = '\0';
    hits = 0;
    for (p = buf; (p = strstr(p, "names an unknown satellite")) != NULL; p++) {
        hits++;
    }
    if (n != 1 || hits != 1 || strstr(buf, "3 records skipped (names an unknown satellite), first at line 3") == NULL) {
        printf("FAIL skip summary: n=%d hits=%d\n%s\n", n, hits, buf);
        failed++;
    }
}

/* A file readbsnx() rejects with -1 is a read error for mrtk bias. */
static void expect_rejected_read_error(const char* bin, const char* obs, const char* nav, const char* dir) {
    char bia[256], out[256], trace[300], buf[65536];
    char* av[20];
    char err[1024];
    FILE* fp;
    size_t got;

    snprintf(bia, sizeof bia, "%s/rej.bia", dir);
    snprintf(out, sizeof out, "%s/rej-out.bia", dir);
    snprintf(trace, sizeof trace, "%s.trace", out);
    fp = fopen(bia, "w");
    if (!fp) {
        printf("FAIL writing the rejected bias file\n");
        failed++;
        return;
    }
    fputs("%=BIA 1.00 COD 2026:021:00000 COD 2026:021:00000 2026:022:00000 R 00000000\n", fp);
    fputs("+BIAS/SOLUTION\n", fp);
    fputs("-BIAS/SOLUTION\n", fp);
    fclose(fp);
    if (readbsnx(bia) != -1) {
        printf("FAIL rejected file: readbsnx did not return -1\n");
        failed++;
        return;
    }
    av[0] = "mrtk";
    av[1] = "bias";
    av[2] = "-td";
    av[3] = "2005/04/02";
    av[4] = "-nav";
    av[5] = (char*)nav;
    av[6] = "-tec";
    av[7] = out;
    av[8] = "-scb";
    av[9] = bia;
    av[10] = "-pos";
    av[11] = "-3976219.5082,3382372.5671,3652512.9849";
    av[12] = "-out";
    av[13] = out;
    av[14] = "-bds2prn";
    av[15] = "";
    av[16] = "-t";
    av[17] = "2";
    av[18] = (char*)obs;
    av[19] = NULL;
    run_post(bin, av, err, sizeof err);
    fp = fopen(trace, "r");
    got = fp ? fread(buf, 1, sizeof buf - 1, fp) : 0;
    if (fp) {
        fclose(fp);
    }
    buf[got] = '\0';
    if (strstr(buf, "read bia file error") == NULL) {
        printf("FAIL rejected file was not reported as a read error\n");
        failed++;
    }
}
static void expect_reload(const char* obs, const char* nav, const char* bia, const char* dir) {
    prcopt_t popt = prcopt_default;
    solopt_t sopt = solopt_default;
    filopt_t fopt;
    mrtk_ctx_t* ctx;
    char out[256];
    char poison[256];
    char* infile[3];
    gtime_t ts = {0}, te = {0};
    uint64_t healthy;

    memset(&fopt, 0, sizeof fopt);
    popt.mode = PMODE_SINGLE;
    snprintf(out, sizeof out, "%s/reload.pos", dir);
    snprintf(poison, sizeof poison, "%s/poison.bia", dir);
    infile[0] = (char*)obs;
    infile[1] = (char*)nav;
    infile[2] = (char*)bia;
    ctx = mrtk_ctx_create();
    if (!ctx || postpos(ctx, ts, te, 0.0, 0.0, &popt, &sopt, &fopt, infile, 3, out, "", "") != 0) {
        printf("FAIL first postpos\n");
        failed++;
        mrtk_ctx_destroy(ctx);
        return;
    }
    healthy = fingerprint(HEALTHY_N);
    if (write_osb(poison, "G01", NULL, "               9.0000", 0) != 0 || readbsnx(poison) != 1) {
        printf("FAIL writing the poison bias\n");
        failed++;
        mrtk_ctx_destroy(ctx);
        return;
    }
    if (postpos(ctx, ts, te, 0.0, 0.0, &popt, &sopt, &fopt, infile, 3, out, "", "") != 0) {
        printf("FAIL second postpos\n");
        failed++;
        mrtk_ctx_destroy(ctx);
        return;
    }
    if (fingerprint(HEALTHY_N) != healthy) {
        printf("FAIL second postpos kept the biases loaded between the two calls\n");
        failed++;
    }
    mrtk_ctx_destroy(ctx);
    remove(out);
}

/* private directory: concurrent runs cannot collide and no pre-existing
 * (possibly symlinked) path in a shared temp folder is written to */
static void cleanup_dir(const char* dir) {
    static const char* names[] = {"long.bia", "sta.bia",     "bad.bia",          "bad.pos", "unk.bia",
                                  "inf.bia",  "poison.bia",  "reload.pos",       "sum.bia", "sum.err",
                                  "rej.bia",  "rej-out.bia", "rej-out.bia.trace"};
    char path[300];
    int i;

    for (i = 0; i < 13; i++) {
        snprintf(path, sizeof path, "%s/%s", dir, names[i]);
        remove(path);
    }
    rmdir(dir);
}

int main(int argc, char** argv) {
    char dir[] = "/tmp/mrtk-bia-XXXXXX";
    char bad[256];

    if (argc < 5) {
        printf("FAIL usage: utest_bias_incoherent <mrtk> <bia> <obs> <nav>\n");
        return 1;
    }
    if (!mkdtemp(dir)) {
        printf("FAIL creating the temporary directory\n");
        return 1;
    }
    expect_healthy(argv[2]);
    snprintf(bad, sizeof bad, "%s/bad.bia", dir);
    if (write_damaged(argv[2], bad) != 0) {
        printf("FAIL writing the damaged file\n");
        cleanup_dir(dir);
        return 1;
    }
    expect_damaged_rejected(bad);
    expect_long_records(dir);
    expect_station_then_healthy(argv[2], dir);
    expect_unknown_sat(dir);
    expect_nonfinite(dir);
    expect_skip_summary(dir);
    expect_rejected_read_error(argv[1], argv[3], argv[4], dir);
    expect_cli(argv[1], argv[3], argv[4], bad, dir);
    expect_reload(argv[3], argv[4], argv[2], dir);
    cleanup_dir(dir);
    if (failed) {
        printf("%d failure(s)\n", failed);
        return 1;
    }
    printf("ok\n");
    return 0;
}