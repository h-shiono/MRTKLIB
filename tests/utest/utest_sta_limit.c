/* The full station table must keep every stored bias and count each dropped station once. */
#define _POSIX_C_SOURCE 200809L /* mkdtemp(), rmdir() under -std=c11 */
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include "mrtklib/mrtk_bias_sinex.h"

static char shown[256];

int showmsg(const char* format, ...) {
    va_list ap;

    va_start(ap, format);
    vsnprintf(shown, sizeof shown, format, ap);
    va_end(ap);
    return 0;
}

void settspan(gtime_t ts, gtime_t te) {
    (void)ts;
    (void)te;
}

void settime(gtime_t time) { (void)time; }

static void write_record(FILE* fp, const char* sta) {
    char line[128];

    memset(line, ' ', 103);
    line[103] = '\0';
    memcpy(line + 1, "OSB ", 4);
    memcpy(line + 11, "G01", 3);
    memcpy(line + 15, sta, 9);
    memcpy(line + 25, "C1C", 3);
    memcpy(line + 35, "2026:021:00000", 14);
    memcpy(line + 50, "2026:022:00000", 14);
    memcpy(line + 65, "ns", 2);
    memcpy(line + 70, "              -6.1961", 21);
    fprintf(fp, "%s\n", line);
}

/* private directory: concurrent runs cannot collide and no pre-existing
 * (possibly symlinked) path in a shared temp folder is written to */
static int make_dir(char* dir, size_t n) {
    const char* tmp = getenv("TMPDIR");

    snprintf(dir, n, "%s/utest_sta_limit_XXXXXX", tmp && *tmp ? tmp : "/tmp");
    return mkdtemp(dir) != NULL;
}

static void cleanup_dir(const char* dir) {
    char path[1100];

    snprintf(path, sizeof path, "%s/bias.bia", dir);
    remove(path);
    snprintf(path, sizeof path, "%s/err", dir);
    remove(path);
    rmdir(dir);
}

static int check_kept(const biass_t* s, int nread) {
    const double expect = -6.1961 * 299792458.0 / 1e9;
    const bia_t* b;
    int i;

    if (nread != MAXSTA || s->nsta != MAXSTA) {
        printf("FAIL storage: n=%d nsta=%d (expected %d)\n", nread, s->nsta, MAXSTA);
        return 1;
    }
    for (i = 0; i < MAXSTA; i++) {
        char sta[16];

        snprintf(sta, sizeof sta, "S%08d", i);
        if (strcmp(s->sta[i].name, sta) != 0) {
            printf("FAIL station %d = %s\n", i, s->sta[i].name);
            return 1;
        }
    }
    if (s->sta[0].nsatcb[0] != 1 || s->sta[0].satcb[0] == NULL) {
        printf("FAIL station 0 records: %d\n", s->sta[0].nsatcb[0]);
        return 1;
    }
    b = s->sta[0].satcb[0];
    if (fabs(b->val - expect) > 1e-6) {
        printf("FAIL station 0 value %.6f (expected %.6f)\n", b->val, expect);
        return 1;
    }
    return 0;
}

static int scenario(int overflow) {
    char dir[1024], path[1100], errpath[1100], sta[16], expect[64];
    FILE* fp;
    biass_t* s;
    int i, n, ndrop, rc;

    if (!make_dir(dir, sizeof dir)) {
        printf("FAIL creating the temporary directory\n");
        return 1;
    }
    snprintf(path, sizeof path, "%s/bias.bia", dir);
    snprintf(errpath, sizeof errpath, "%s/err", dir);
    fp = fopen(path, "w");
    if (!fp) {
        printf("FAIL writing the bias file\n");
        cleanup_dir(dir);
        return 1;
    }
    fputs("%=BIA 1.00 COD 2026:021:00000 COD 2026:021:00000 2026:022:00000 R 00000000\n", fp);
    fputs("+BIAS/SOLUTION\n", fp);
    for (i = 0; i < MAXSTA; i++) {
        snprintf(sta, sizeof sta, "S%08d", i);
        write_record(fp, sta);
    }
    ndrop = 0;
    if (overflow) {
        snprintf(sta, sizeof sta, "S%08d", MAXSTA);
        write_record(fp, sta);
        write_record(fp, sta);
        snprintf(sta, sizeof sta, "S%08d", MAXSTA + 1);
        write_record(fp, sta);
        ndrop = 2;
    }
    fputs("-BIAS/SOLUTION\n%=ENDBIA\n", fp);
    fclose(fp);

    if (!freopen(errpath, "w", stderr)) {
        printf("FAIL redirecting stderr\n");
        cleanup_dir(dir);
        return 1;
    }
    shown[0] = '\0';
    n = readbsnx(path);
    fflush(stderr);
    fp = fopen(errpath, "r");
    if (fp) {
        if (!fgets(shown, sizeof shown, fp)) {
            shown[0] = '\0';
        }
        fclose(fp);
    }
    s = getbiass();
    rc = check_kept(s, n);
    if (!rc) {
        snprintf(expect, sizeof expect, "warning : %d stations discarded", ndrop);
        if (overflow) {
            if (strstr(shown, expect) == NULL) {
                printf("FAIL message: \"%s\" (expected \"%s\")\n", shown, expect);
                rc = 1;
            }
        } else if (shown[0] != '\0') {
            printf("FAIL unexpected message: \"%s\"\n", shown);
            rc = 1;
        }
    }
    cleanup_dir(dir);
    return rc;
}

int main(void) {
    pid_t pid;
    int status, overflow, rc = 0;

    for (overflow = 0; overflow <= 1; overflow++) {
        pid = fork();
        if (pid < 0) {
            printf("FAIL fork\n");
            return 1;
        }
        if (pid == 0) {
            int child = scenario(overflow);

            fflush(stdout);
            _exit(child);
        }
        if (waitpid(pid, &status, 0) < 0 || !WIFEXITED(status) || WEXITSTATUS(status) != 0) {
            rc = 1;
        }
    }
    if (rc) {
        return 1;
    }
    printf("ok\n");
    return 0;
}
