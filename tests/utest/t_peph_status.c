/*------------------------------------------------------------------------------
 * t_peph_status.c : how peph2pos_ex() says it obtained a position and a clock (#818)
 *
 * A satellite on a circular orbit with a linear clock: SP3 records every 300 s
 * with a clock that differs from the one of the 30 s clock records, so that the
 * value shows which of the two was used. Records are left out to make gaps.
 *-----------------------------------------------------------------------------*/
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "mrtklib/rtklib.h"

#define SAT 1
#define RADIUS 26560E3
#define RATE 1.0E-4   /* angular rate (rad/s) */
#define CLK0 1E-4     /* clock of the clock records (s) */
#define SP3_CLK0 2E-4 /* clock of the SP3 records (s) */
#define DRIFT 1E-9    /* clock drift (s/s) */
#define SPAN 7200     /* time span of the records (s) */

static gtime_t t0;

/* 1 = t is one of the times left out: from <= t <= to */
static int left_out(int t, const int (*gap)[2], int n) {
    int i;

    for (i = 0; i < n; i++) {
        if (gap[i][0] <= t && t <= gap[i][1]) {
            return 1;
        }
    }
    return 0;
}
static nav_t* make_nav(const int (*ogap)[2], int nogap, const int (*cgap)[2], int ncgap, int clk_int, int clk_end) {
    nav_t* nav = (nav_t*)calloc(1, sizeof(nav_t));
    int t;

    assert(nav);
    nav->peph = (peph_t*)calloc(SPAN / 300 + 1, sizeof(peph_t));
    nav->pclk = (pclk_t*)calloc(SPAN / 30 + 1, sizeof(pclk_t));
    assert(nav->peph && nav->pclk);

    for (t = 0; t <= SPAN; t += 300) {
        if (left_out(t, ogap, nogap)) {
            continue;
        }
        nav->peph[nav->ne].time = timeadd(t0, t);
        nav->peph[nav->ne].pos[SAT - 1][0] = RADIUS * cos(RATE * t);
        nav->peph[nav->ne].pos[SAT - 1][1] = RADIUS * sin(RATE * t) * 0.6;
        nav->peph[nav->ne].pos[SAT - 1][2] = RADIUS * sin(RATE * t) * 0.8;
        nav->peph[nav->ne++].pos[SAT - 1][3] = SP3_CLK0 + DRIFT * t;
    }
    for (t = 0; clk_int > 0 && t <= clk_end; t += clk_int) {
        if (left_out(t, cgap, ncgap)) {
            continue;
        }
        nav->pclk[nav->nc].time = timeadd(t0, t);
        nav->pclk[nav->nc++].clk[SAT - 1][0] = CLK0 + DRIFT * t;
    }
    return nav;
}
static void free_nav(nav_t* nav) {
    free(nav->peph);
    free(nav->pclk);
    free(nav);
}
/* status at t (s); -1 = no value. The values must be those of peph2pos() to the bit */
static int status_at(const nav_t* nav, double t) {
    double rs1[6] = {0}, rs2[6] = {0}, dts1[2] = {0}, dts2[2] = {0}, var1 = 0.0, var2 = 0.0;
    int stat, stat1, stat2;

    stat1 = peph2pos(timeadd(t0, t), SAT, nav, 0, rs1, dts1, &var1);
    stat2 = peph2pos_ex(timeadd(t0, t), SAT, nav, 0, rs2, dts2, &var2, &stat);
    assert(stat1 == stat2);
    assert(!memcmp(rs1, rs2, sizeof(rs1)) && !memcmp(dts1, dts2, sizeof(dts1)) && var1 == var2);
    assert(stat2 || !stat);
    return stat2 ? stat : -1;
}
static void expect(const nav_t* nav, double t, int status) {
    int s = status_at(nav, t);

    if (s != status) {
        printf("t=%.3f: status %d, expected %d\n", t, s, status);
        assert(0);
    }
}
/* complete records, and the times outside them */
static void utest1(void) {
    nav_t* nav = make_nav(NULL, 0, NULL, 0, 30, SPAN);
    int t;

    for (t = 0; t <= SPAN; t += 5) {
        expect(nav, t, 0);
    }
    expect(nav, -0.07, PEPH_ORB_EXT | PEPH_CLK_EXT);
    expect(nav, SPAN + 0.07, PEPH_ORB_EXT | PEPH_CLK_EXT);
    expect(nav, SPAN + 899, PEPH_ORB_EXT | PEPH_CLK_EXT);
    expect(nav, SPAN + 900, -1); /* the velocity takes the time 1 ms later */
    free_nav(nav);
    printf("%s utest1 : OK\n", __FILE__);
}
/* the clock file ends early, or there is none: held, then the clock of the SP3 file */
static void utest2(void) {
    const int ogap[1][2] = {{4500, 4500}};
    double rs[6], dts[2], rel;
    int stat;
    nav_t* nav = make_nav(ogap, 1, NULL, 0, 30, 3000);

    expect(nav, 3000, 0);
    expect(nav, 3001, PEPH_CLK_EXT);
    expect(nav, 3900, PEPH_CLK_EXT);
    expect(nav, 3901, PEPH_CLK_SP3);
    expect(nav, 4400, PEPH_ORB_GAP | PEPH_CLK_GAP | PEPH_CLK_SP3);
    expect(nav, SPAN + 1, PEPH_ORB_EXT | PEPH_CLK_EXT | PEPH_CLK_SP3);

    assert(peph2pos_ex(timeadd(t0, 3901), SAT, nav, 0, rs, dts, NULL, &stat));
    rel = -2.0 * dot(rs, rs + 3, 3) / CLIGHT / CLIGHT;
    assert(fabs(dts[0] - rel - (SP3_CLK0 + DRIFT * 3901)) < 1E-14);
    /* without an output for the status */
    assert(peph2pos_ex(timeadd(t0, 3901), SAT, nav, 0, rs, dts, NULL, NULL));
    free_nav(nav);

    nav = make_nav(NULL, 0, NULL, 0, 0, 0);
    expect(nav, 3000, PEPH_CLK_SP3);
    expect(nav, 3010, PEPH_CLK_SP3);
    free_nav(nav);
    printf("%s utest2 : OK\n", __FILE__);
}
/* missing epochs: between the records on both sides, and not at them */
static void utest3(void) {
    const int ogap[2][2] = {{3000, 3000}, {5100, 5700}}, cgap[2][2] = {{2010, 2010}, {4020, 6000}};
    nav_t* nav = make_nav(ogap, 2, cgap, 2, 30, SPAN);

    /* one orbit epoch, 45 min and more from both ends */
    expect(nav, 2700, 0);
    expect(nav, 2700.01, PEPH_ORB_GAP);
    expect(nav, 3000, PEPH_ORB_GAP);
    expect(nav, 3299.99, PEPH_ORB_GAP);
    expect(nav, 3300, 0);
    expect(nav, 3310, 0);
    /* one clock epoch */
    expect(nav, 1980, 0);
    expect(nav, 1990, PEPH_CLK_GAP);
    expect(nav, 2030, PEPH_CLK_GAP);
    expect(nav, 2040, 0);
    /* 66 clock epochs, longer than the window of the records around, and three
       orbit epochs in the same time */
    expect(nav, 3990, 0);
    expect(nav, 4000, PEPH_CLK_GAP);
    expect(nav, 4800, PEPH_CLK_GAP);
    expect(nav, 5000, PEPH_ORB_GAP | PEPH_CLK_GAP);
    expect(nav, 5999, PEPH_ORB_GAP | PEPH_CLK_GAP);
    expect(nav, 6000, PEPH_CLK_GAP);
    expect(nav, 6029, PEPH_CLK_GAP);
    expect(nav, 6030, 0);
    free_nav(nav);
    printf("%s utest3 : OK\n", __FILE__);
}
/* gaps next to the first and the last record, where the window is one-sided, and
   next to each other */
static void utest4(void) {
    const int ogap[3][2] = {{300, 300}, {3000, 3000}, {6900, 6900}}, cgap[3][2] = {{30, 60}, {120, 150}, {7170, 7170}};
    nav_t* nav = make_nav(ogap, 3, cgap, 3, 30, SPAN);

    expect(nav, 0, 0);
    expect(nav, 10, PEPH_ORB_GAP | PEPH_CLK_GAP);
    expect(nav, 100, PEPH_ORB_GAP | PEPH_CLK_GAP);
    expect(nav, 170, PEPH_ORB_GAP | PEPH_CLK_GAP);
    expect(nav, 190, PEPH_ORB_GAP);
    expect(nav, 610, 0);
    expect(nav, 7150, PEPH_ORB_GAP | PEPH_CLK_GAP);
    expect(nav, 7200, 0);
    free_nav(nav);
    printf("%s utest4 : OK\n", __FILE__);
}
/* records every 600 s, then every 900 s: a ratio of exactly the limit is no gap,
   and the rounding of the time asked for must not decide it (whole seconds and
   transmit times alike) */
static void utest6(void) {
    nav_t* nav = make_nav(NULL, 0, NULL, 0, 0, 0);
    int i;

    for (i = 0; i < nav->ne; i++) {
        nav->peph[i].time = timeadd(t0, i <= 10 ? i * 600.0 : 6000.0 + (i - 10) * 900.0);
    }
    for (i = 0; i < 1000; i++) {
        expect(nav, 6000.0 + 0.9 * i, PEPH_CLK_SP3);
        expect(nav, 6000.0 + 0.9 * i + 0.0312345678, PEPH_CLK_SP3);
    }
    free_nav(nav);
    printf("%s utest6 : OK\n", __FILE__);
}
/* the record of the satellite is missing, not the epoch: no value, as before */
static void utest5(void) {
    nav_t* nav = make_nav(NULL, 0, NULL, 0, 30, SPAN);

    nav->pclk[100].clk[SAT - 1][0] = 0.0; /* 3000 s */
    expect(nav, 2965, 0);
    expect(nav, 2990, -1);
    expect(nav, 3030, 0);
    memset(nav->peph[4].pos[SAT - 1], 0, sizeof(nav->peph[4].pos[0])); /* 1200 s */
    expect(nav, 1000, -1);
    free_nav(nav);
    printf("%s utest5 : OK\n", __FILE__);
}
int main(void) {
    const double ep[6] = {2026, 5, 1};

    t0 = epoch2time(ep);
    utest1();
    utest2();
    utest3();
    utest4();
    utest5();
    utest6();
    return 0;
}
