/* nf outside 1..NFREQ used to walk off per-frequency arrays (-f 0 and -f -1
 * crashed). postpos() and rtksvrstart() reject it before processing, and
 * `mrtk post -f` / `--freq` does the same with a message on stderr.
 * argv[1] is the mrtk binary. */
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include "mrtklib/mrtk_opt.h"
#include "mrtklib/mrtk_postpos.h"
#include "mrtklib/mrtk_rtksvr.h"

static int failed = 0;

extern int showmsg(const char* format, ...) {
    (void)format;
    return 0;
}
extern void settspan(gtime_t ts, gtime_t te) {
    (void)ts;
    (void)te;
}
extern void settime(gtime_t time) { (void)time; }

static void reject_library(int nf) {
    prcopt_t opt = prcopt_default;
    solopt_t sol = solopt_default;
    filopt_t fil = {""};
    rtksvr_t* svr = calloc(1, sizeof(*svr));
    char errmsg[128] = "";
    double nmeapos[3] = {0};
    int rc;

    opt.nf = nf;
    rc = postpos(NULL, (gtime_t){0}, (gtime_t){0}, 0.0, 0.0, &opt, &sol, &fil, NULL, 0, "", "", "");
    if (rc != -1) {
        printf("FAIL postpos nf=%d returned %d, expected -1\n", nf, rc);
        failed++;
    }
    if (!svr) {
        printf("FAIL rtksvrstart nf=%d: calloc\n", nf);
        failed++;
        return;
    }
    rc = rtksvrstart(svr, 10, 4096, NULL, NULL, NULL, 0, NULL, NULL, NULL, 0, 0, nmeapos, &opt, &sol, NULL,
                     (gtime_t){0}, errmsg);
    if (rc != 0 || errmsg[0] == '\0') {
        printf("FAIL rtksvrstart nf=%d returned %d errmsg='%s'\n", nf, rc, errmsg);
        failed++;
    }
    free(svr);
}

/* Runs `mrtk post <flag> <value>` and keeps stderr. Returns the exit status,
 * or -1 if the process could not be started. The pipe is read until EOF: at
 * most errlen-1 bytes are kept, and anything beyond that is discarded so the
 * child cannot block on a full pipe. */
static int run_cli(const char* bin, const char* flag, const char* value, char* err, size_t errlen) {
    int fds[2];
    pid_t pid;
    int status;
    size_t kept = 0;
    int read_err = 0;

    if (errlen < 1) {
        return -1;
    }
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
        execl(bin, "mrtk", "post", flag, value, (char*)NULL);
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
            if (errno == EINTR) {
                continue;
            }
            read_err = 1;
            break;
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
    for (;;) {
        if (waitpid(pid, &status, 0) < 0) {
            if (errno == EINTR) {
                continue;
            }
            return -1;
        }
        break;
    }
    if (read_err || !WIFEXITED(status)) {
        return -1;
    }
    return WEXITSTATUS(status);
}

static void reject_cli(const char* bin, const char* flag, const char* value) {
    char err[512];
    int status = run_cli(bin, flag, value, err, sizeof(err));

    if (status == 0 || !strstr(err, "outside 1..")) {
        printf("FAIL %s %s: status %d stderr '%s'\n", flag, value, status, err);
        failed++;
    }
}

int main(int argc, char** argv) {
    const int bad[] = {0, -1, NFREQ + 1};
    char value[32];
    char err[512];
    int i, status;

    if (argc < 2) {
        printf("FAIL: usage: utest_nf_reject <mrtk>\n");
        return 1;
    }
    for (i = 0; i < 3; i++) {
        reject_library(bad[i]);
        snprintf(value, sizeof(value), "%d", bad[i]);
        reject_cli(argv[1], "-f", value);
        reject_cli(argv[1], "--freq", value);
    }
    /* 1 is inside the range: the CLI must get past the check and then
     * complain that no observation file was given. */
    status = run_cli(argv[1], "-f", "1", err, sizeof(err));
    if (status == 0 || strstr(err, "outside 1..") || !strstr(err, "no input file")) {
        printf("FAIL -f 1 should pass the range check: status %d stderr '%s'\n", status, err);
        failed++;
    }
    if (failed) {
        printf("%d failure(s)\n", failed);
        return 1;
    }
    printf("ok\n");
    return 0;
}
