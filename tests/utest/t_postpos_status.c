/*------------------------------------------------------------------------------
 * t_postpos_status.c : status of postpos() over several sessions (#646)
 *
 * A session that cannot run (here: no observation data) is an error, the other
 * sessions still run, and the error is the status at the end whether the failed
 * session comes first or last. The three session loops collect the status
 * separately, so each has its case:
 *   - processing units (tu): a unit before the data, a unit after the data
 *   - rover keyword (%r): a rover without a file, before and after a good one
 *   - base keyword (%b): the same through the base station loop
 * The sample RINEX file 07590920.05o holds 2005/04/02 00:00:00-00:59:30.
 *
 * usage: t_postpos_status <rinex dir> (run in a scratch working directory)
 *-----------------------------------------------------------------------------*/
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "mrtklib/mrtklib.h"
#include "mrtklib/rtklib.h"

static int fails = 0;

/* callbacks the library expects from the application (as in mrtk_main.c) */
extern int showmsg(const char* format, ...) {
    va_list arg;
    va_start(arg, format);
    vfprintf(stderr, format, arg);
    va_end(arg);
    fprintf(stderr, *format ? "\r" : "\n");
    return 0;
}
extern void settspan(gtime_t ts, gtime_t te) {
    (void)ts;
    (void)te;
}
extern void settime(gtime_t time) { (void)time; }

/* count solution lines in a .pos file */
static int count_sol(const char* path) {
    char line[1024];
    FILE* fp;
    int cnt = 0;

    if (!(fp = fopen(path, "r"))) {
        return 0;
    }
    while (fgets(line, sizeof(line), fp)) {
        if (line[0] != '%' && line[0] != '\n') {
            cnt++;
        }
    }
    fclose(fp);
    return cnt;
}

/* run postpos() and check its status and the solutions of the good session.
 * want_err: 1 = a session fails (status < 0), 0 = all sessions run (status 0) */
static void run(const char* name, mrtk_ctx_t* ctx, const double* ep0, const double* ep1, double tu, char** infile,
                const char* outfile, const char* solfile, const char* rov, const char* base, int want_err) {
    prcopt_t popt = prcopt_default;
    solopt_t sopt = solopt_default;
    filopt_t fopt;
    char out[256];
    int stat, nsol;

    memset(&fopt, 0, sizeof(fopt));
    popt.mode = PMODE_SINGLE;
    popt.navsys = SYS_GPS;
    snprintf(out, sizeof(out), "%s", outfile);
    remove(solfile);

    stat = postpos(ctx, epoch2time(ep0), epoch2time(ep1), 0.0, tu, &popt, &sopt, &fopt, infile, 2, out, rov, base);
    nsol = count_sol(solfile);

    if (want_err ? stat >= 0 : stat != 0) {
        printf("FAIL: %s: status %d (want %s)\n", name, stat, want_err ? "< 0" : "0");
        fails++;
    }
    if (nsol <= 0) {
        printf("FAIL: %s: no solution in %s\n", name, solfile);
        fails++;
    }
    printf("%-28s status %2d, %d solutions\n", name, stat, nsol);
}

int main(int argc, char** argv) {
    /* the data span, and spans of two 20 min units with one unit outside it */
    double d0[] = {2005, 4, 2, 0, 0, 0}, d1[] = {2005, 4, 2, 0, 59, 30};
    double b0[] = {2005, 4, 1, 23, 40, 0}, b1[] = {2005, 4, 2, 0, 19, 30};
    double a0[] = {2005, 4, 2, 0, 40, 0}, a1[] = {2005, 4, 2, 1, 19, 30};
    char obs[1024], key_r[1024], key_b[1024], nav[1024], *infile[2];
    mrtk_ctx_t* ctx;

    if (argc < 2) {
        printf("usage: t_postpos_status <rinex dir>\n");
        return 2;
    }
    snprintf(obs, sizeof(obs), "%s/07590920.05o", argv[1]);
    snprintf(key_r, sizeof(key_r), "%s/%%r0920.05o", argv[1]);
    snprintf(key_b, sizeof(key_b), "%s/%%b0920.05o", argv[1]);
    snprintf(nav, sizeof(nav), "%s/07590920.05n", argv[1]);
    infile[1] = nav;

    ctx = mrtk_ctx_create();
    g_mrtk_ctx = ctx;
    g_mrtk_legacy_ctx = mrtk_context_new();

    /* processing units */
    infile[0] = obs;
    run("units, all with data", ctx, d0, d1, 1200.0, infile, "status_units.pos", "status_units.pos", "", "", 0);
    run("units, first without data", ctx, b0, b1, 1200.0, infile, "status_before.pos", "status_before.pos", "", "", 1);
    run("units, last without data", ctx, a0, a1, 1200.0, infile, "status_after.pos", "status_after.pos", "", "", 1);

    /* rover keyword */
    infile[0] = key_r;
    run("rovers, all with data", ctx, d0, d1, 0.0, infile, "status_r_%r.pos", "status_r_0759.pos", "0759", "", 0);
    run("rovers, first without data", ctx, d0, d1, 0.0, infile, "status_r1_%r.pos", "status_r1_0759.pos", "XXXX 0759",
        "", 1);
    run("rovers, last without data", ctx, d0, d1, 0.0, infile, "status_r2_%r.pos", "status_r2_0759.pos", "0759 XXXX",
        "", 1);

    /* base station keyword */
    infile[0] = key_b;
    run("bases, all with data", ctx, d0, d1, 0.0, infile, "status_b_%b.pos", "status_b_0759.pos", "", "0759", 0);
    run("bases, first without data", ctx, d0, d1, 0.0, infile, "status_b1_%b.pos", "status_b1_0759.pos", "",
        "XXXX 0759", 1);
    run("bases, last without data", ctx, d0, d1, 0.0, infile, "status_b2_%b.pos", "status_b2_0759.pos", "", "0759 XXXX",
        1);

    mrtk_context_free(g_mrtk_legacy_ctx);
    g_mrtk_legacy_ctx = NULL;
    g_mrtk_ctx = NULL;
    mrtk_ctx_destroy(ctx);

    if (fails) {
        printf("%s: %d check(s) FAILED\n", argv[0], fails);
        return 1;
    }
    printf("%s: OK\n", argv[0]);
    return 0;
}
