// callbacks.cpp : progress callbacks of a C++17 program (tests)
//
// Copyright (C) 2026, MRTKLIB Contributors, All rights reserved.
// SPDX-License-Identifier: BSD-2-Clause
//
// Built three times: with none of showmsg(), settspan() and settime()
// defined (the library defaults are used), with showmsg() only, and with all
// three (CONSUMER_SHOWMSG, CONSUMER_SETTSPAN, CONSUMER_SETTIME). It runs a
// one-hour single-point solution with postpos() and checks that every
// callback this program defines was called by the library. The definitions
// get C linkage from the declarations in the header included first.
#include <mrtklib/rtklib.h>

#include <cstdio>
#include <cstring>
#include <string>

namespace {
int n_showmsg = 0, n_settspan = 0, n_settime = 0;
}

#ifdef CONSUMER_SHOWMSG
int showmsg(const char* format, ...) {
    (void)format;
    n_showmsg++;
    return 0;
}
#endif
#ifdef CONSUMER_SETTSPAN
void settspan(gtime_t ts, gtime_t te) {
    (void)ts;
    (void)te;
    n_settspan++;
}
#endif
#ifdef CONSUMER_SETTIME
void settime(gtime_t time) {
    (void)time;
    n_settime++;
}
#endif

static int count_solutions(const char* path) {
    char line[1024];
    int n = 0;
    FILE* fp = std::fopen(path, "r");
    if (!fp) return 0;
    while (std::fgets(line, sizeof(line), fp)) {
        if (line[0] != '%' && line[0] != '\n') n++;
    }
    std::fclose(fp);
    return n;
}

int main(int argc, char** argv) {
    if (argc < 3) {
        std::fprintf(stderr, "usage: consumer_cb_* <rinex dir> <output .pos>\n");
        return 2;
    }
    const std::string obs = std::string(argv[1]) + "/07590920.05o";
    const std::string nav = std::string(argv[1]) + "/07590920.05n";
    char* infile[2] = {const_cast<char*>(obs.c_str()), const_cast<char*>(nav.c_str())};
    char out[1024];
    std::snprintf(out, sizeof(out), "%s", argv[2]);
    std::remove(out);

    prcopt_t popt = prcopt_default;
    solopt_t sopt = solopt_default;
    filopt_t fopt;
    std::memset(&fopt, 0, sizeof(fopt));
    popt.mode = PMODE_SINGLE;
    popt.navsys = SYS_GPS;
    const double ep0[6] = {2005, 4, 2, 0, 0, 0}, ep1[6] = {2005, 4, 2, 0, 59, 30};

    mrtk_ctx_t* ctx = mrtk_ctx_create();
    const int stat =
        postpos(ctx, epoch2time(ep0), epoch2time(ep1), 0.0, 0.0, &popt, &sopt, &fopt, infile, 2, out, "", "");
    mrtk_ctx_destroy(ctx);
    const int nsol = count_solutions(out);

    int fails = 0;
    if (stat != 0 || nsol <= 0) {
        std::fprintf(stderr, "FAIL: postpos status %d, %d solutions\n", stat, nsol);
        fails++;
    }
#ifdef CONSUMER_SHOWMSG
    if (n_showmsg <= 0) {
        std::fprintf(stderr, "FAIL: the program's showmsg() was not called\n");
        fails++;
    }
#endif
#ifdef CONSUMER_SETTSPAN
    if (n_settspan <= 0) {
        std::fprintf(stderr, "FAIL: the program's settspan() was not called\n");
        fails++;
    }
#endif
#ifdef CONSUMER_SETTIME
    if (n_settime <= 0) {
        std::fprintf(stderr, "FAIL: the program's settime() was not called\n");
        fails++;
    }
#endif
    std::printf("postpos status %d, %d solutions; calls: showmsg %d, settspan %d, settime %d\n", stat, nsol, n_showmsg,
                n_settspan, n_settime);
    return fails ? 1 : 0;
}
