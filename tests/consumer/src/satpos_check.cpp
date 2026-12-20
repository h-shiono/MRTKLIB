// satpos_check.cpp : read a RINEX NAV file and compute one satellite position
//
// Copyright (C) 2026, MRTKLIB Contributors, All rights reserved.
// SPDX-License-Identifier: BSD-2-Clause
//
// A C++17 program that includes the public headers directly (no extern "C"
// of its own) and links mrtklib::mrtklib. It reads the GPS broadcast
// ephemeris of 2010-07-01 and compares the position of G02 at 00:00:00 GPST
// with the IGS final orbit of the same epoch.
//
// Reference: tests/data/rtklib/sp3/igs15904.sp3, line 25 (epoch line 23,
// "*  2010  7  1  0  0  0.00000000"):
//   PG02 -14889.160729  -5131.952946 -21416.801336    269.108429
// x, y, z in km (IGS05, centre of mass). The broadcast position is the
// antenna phase centre in WGS84; with the broadcast orbit error that is a
// difference of a few metres at most (0.31 m on the develop build of
// 2026-12). The 10 m tolerance catches a wrong ephemeris, time or layout,
// which are off by kilometres.
#include <mrtklib/rtklib.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: consumer_satpos <brdc1820.10n>\n");
        return 2;
    }
    const double ref[3] = {-14889.160729e3, -5131.952946e3, -21416.801336e3};
    const double tol = 10.0;

    // nav_t is large: never on the stack.
    nav_t* nav = static_cast<nav_t*>(std::calloc(1, sizeof(nav_t)));
    if (!nav) {
        std::fprintf(stderr, "FAIL: calloc nav_t\n");
        return 1;
    }
    int fails = 0;
    const int stat = readrnx(argv[1], 0, "", nullptr, nav, nullptr);
    if (stat != 1 || nav->n <= 0) {
        std::fprintf(stderr, "FAIL: readrnx status %d, %d ephemerides\n", stat, nav->n);
        freenav(nav, 0xFF);
        std::free(nav);
        return 1;
    }
    const double ep[6] = {2010, 7, 1, 0, 0, 0};
    const gtime_t t = epoch2time(ep);
    const int sat = satno(SYS_GPS, 2);
    double rs[6] = {0}, dts[2] = {0}, var = 0.0;
    int svh = -1;
    if (!satpos(t, t, sat, EPHOPT_BRDC, nav, rs, dts, &var, &svh)) {
        std::fprintf(stderr, "FAIL: satpos returned 0\n");
        fails++;
    }
    if (svh != 0) {
        std::fprintf(stderr, "FAIL: G02 health %d (want 0)\n", svh);
        fails++;
    }
    double d2 = 0.0;
    for (int i = 0; i < 3; i++) {
        if (!std::isfinite(rs[i])) {
            std::fprintf(stderr, "FAIL: rs[%d] is not finite\n", i);
            fails++;
        }
        d2 += (rs[i] - ref[i]) * (rs[i] - ref[i]);
    }
    if (!std::isfinite(dts[0]) || !std::isfinite(var)) {
        std::fprintf(stderr, "FAIL: clock or variance not finite\n");
        fails++;
    }
    const double d = std::sqrt(d2);
    std::printf("G02 %.3f %.3f %.3f m, %d ephemerides, health %d, 3D difference to IGS final %.4f m (tol %.1f m)\n",
                rs[0], rs[1], rs[2], nav->n, svh, d, tol);
    if (!(d <= tol)) {
        std::fprintf(stderr, "FAIL: 3D difference %.4f m > %.1f m\n", d, tol);
        fails++;
    }
    freenav(nav, 0xFF);
    std::free(nav);
    return fails ? 1 : 0;
}
