/* A .gz RINEX must yield the same solution without the gzip command. */
#define _POSIX_C_SOURCE 200809L /* mkdtemp(), rmdir() under -std=c11 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include <zlib.h>

static int failed = 0;

static int copy_file(const char* src, const char* dst) {
    FILE* in = fopen(src, "rb");
    FILE* out;
    char buf[8192];
    size_t n;

    if (!in) {
        return -1;
    }
    out = fopen(dst, "wb");
    if (!out) {
        fclose(in);
        return -1;
    }
    while ((n = fread(buf, 1, sizeof buf, in)) > 0) {
        if (fwrite(buf, 1, n, out) != n) {
            fclose(in);
            fclose(out);
            return -1;
        }
    }
    fclose(in);
    fclose(out);
    return 0;
}

static int write_gz(const char* src, const char* dst) {
    FILE* in = fopen(src, "rb");
    gzFile out;
    char buf[8192];
    size_t n;

    if (!in) {
        return -1;
    }
    out = gzopen(dst, "wb");
    if (!out) {
        fclose(in);
        return -1;
    }
    while ((n = fread(buf, 1, sizeof buf, in)) > 0) {
        if (gzwrite(out, buf, (unsigned)n) != (int)n) {
            fclose(in);
            gzclose(out);
            return -1;
        }
    }
    fclose(in);
    return gzclose(out) == Z_OK ? 0 : -1;
}

static int run_post(const char* bin, const char* pathenv, const char* out, const char* obs, const char* nav) {
    pid_t pid = fork();
    int status;

    if (pid < 0) {
        return -1;
    }
    if (pid == 0) {
        setenv("PATH", pathenv, 1);
        execl(bin, "mrtk", "post", "-p", "0", "-o", out, obs, nav, (char*)NULL);
        _exit(127);
    }
    if (waitpid(pid, &status, 0) < 0 || !WIFEXITED(status)) {
        return -1;
    }
    return WEXITSTATUS(status);
}

/* The header names the input file, so only solution lines are compared.
 * Two empty files, or files of comments only, are not a solution. */
static int body_equal(const char* a, const char* b) {
    FILE* fa = fopen(a, "r");
    FILE* fb = fopen(b, "r");
    char la[2048], lb[2048];
    int nsol = 0;

    if (!fa || !fb) {
        if (fa) {
            fclose(fa);
        }
        if (fb) {
            fclose(fb);
        }
        return 0;
    }
    while (fgets(la, sizeof la, fa)) {
        if (la[0] == '%') {
            continue;
        }
        do {
            if (!fgets(lb, sizeof lb, fb)) {
                fclose(fa);
                fclose(fb);
                return 0;
            }
        } while (lb[0] == '%');
        if (strcmp(la, lb) != 0) {
            fclose(fa);
            fclose(fb);
            return 0;
        }
        nsol++;
    }
    while (fgets(lb, sizeof lb, fb)) {
        if (lb[0] != '%') {
            fclose(fa);
            fclose(fb);
            return 0;
        }
    }
    fclose(fa);
    fclose(fb);
    return nsol > 0;
}

static int reject_vacuous(const char* dir) {
    char a[160], b[160];
    FILE* fp;
    int bad = 0;

    snprintf(a, sizeof a, "%s/empty-a.pos", dir);
    snprintf(b, sizeof b, "%s/empty-b.pos", dir);
    fp = fopen(a, "w");
    if (!fp) {
        printf("FAIL writing an empty solution file\n");
        return 1;
    }
    fclose(fp);
    fp = fopen(b, "w");
    if (!fp) {
        printf("FAIL writing an empty solution file\n");
        return 1;
    }
    fclose(fp);
    if (body_equal(a, b)) {
        printf("FAIL empty solution files compared equal\n");
        bad++;
    }

    fp = fopen(a, "w");
    if (!fp) {
        printf("FAIL writing a comment-only solution file\n");
        return 1;
    }
    fputs("% comment only\n", fp);
    fclose(fp);
    fp = fopen(b, "w");
    if (!fp) {
        printf("FAIL writing a comment-only solution file\n");
        return 1;
    }
    fputs("% comment only\n", fp);
    fclose(fp);
    if (body_equal(a, b)) {
        printf("FAIL comment-only solution files compared equal\n");
        bad++;
    }
    remove(a);
    remove(b);
    return bad;
}

/* private directory: concurrent runs cannot collide and no pre-existing
 * (possibly symlinked) path in a shared temp folder is written to */
static void cleanup_dir(const char* dir) {
    static const char* files[] = {"bin/gzip",  "in/07590920.05o", "in/07590920.05o.gz", "in/07590920.05n",
                                  "plain.pos", "gz.pos",          "empty-a.pos",        "empty-b.pos"};
    char path[256];
    int i;

    for (i = 0; i < 8; i++) {
        snprintf(path, sizeof path, "%s/%s", dir, files[i]);
        remove(path);
    }
    snprintf(path, sizeof path, "%s/bin", dir);
    rmdir(path);
    snprintf(path, sizeof path, "%s/in", dir);
    rmdir(path);
    rmdir(dir);
}

int main(int argc, char** argv) {
    char dir[] = "/tmp/mrtk-gz-XXXXXX";
    char fakepath[96], gzdir[128], plain[160], gz[160], nav[160];
    char pos_plain[160], pos_gz[160], gzip_sh[128];
    const char* obs;
    const char* navsrc;
    FILE* fp;
    int status;

    if (argc < 4) {
        printf("FAIL usage: utest_gzip_zlib <mrtk> <obs> <nav>\n");
        return 1;
    }
    obs = argv[2];
    navsrc = argv[3];
    if (!mkdtemp(dir)) {
        printf("FAIL creating the temporary directory\n");
        return 1;
    }
    snprintf(fakepath, sizeof fakepath, "%s/bin", dir);
    snprintf(gzdir, sizeof gzdir, "%s/in", dir);
    if (mkdir(fakepath, 0755) != 0 || mkdir(gzdir, 0755) != 0) {
        printf("FAIL creating the temporary directory\n");
        cleanup_dir(dir);
        return 1;
    }
    snprintf(gzip_sh, sizeof gzip_sh, "%s/gzip", fakepath);
    fp = fopen(gzip_sh, "w");
    if (!fp) {
        printf("FAIL writing the fake gzip\n");
        cleanup_dir(dir);
        return 1;
    }
    fputs("#!/bin/sh\nexit 1\n", fp);
    fclose(fp);
    chmod(gzip_sh, 0755);

    snprintf(plain, sizeof plain, "%s/07590920.05o", gzdir);
    snprintf(gz, sizeof gz, "%s/07590920.05o.gz", gzdir);
    snprintf(nav, sizeof nav, "%s/07590920.05n", gzdir);
    snprintf(pos_plain, sizeof pos_plain, "%s/plain.pos", dir);
    snprintf(pos_gz, sizeof pos_gz, "%s/gz.pos", dir);
    if (copy_file(obs, plain) != 0 || copy_file(navsrc, nav) != 0) {
        printf("FAIL copying the RINEX files\n");
        cleanup_dir(dir);
        return 1;
    }
    if (write_gz(plain, gz) != 0) {
        printf("FAIL creating the .gz\n");
        cleanup_dir(dir);
        return 1;
    }

    failed += reject_vacuous(dir);
    status = run_post(argv[1], fakepath, pos_plain, plain, nav);
    if (status != 0) {
        printf("FAIL mrtk post plain file: status %d\n", status);
        failed++;
    }
    status = run_post(argv[1], fakepath, pos_gz, gz, nav);
    if (status != 0 || !body_equal(pos_plain, pos_gz)) {
        printf("FAIL mrtk post .gz without gzip: status %d\n", status);
        failed++;
    }
    cleanup_dir(dir);
    if (failed) {
        printf("%d failure(s)\n", failed);
        return 1;
    }
    printf("ok\n");
    return 0;
}
