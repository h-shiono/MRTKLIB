// link_check.cpp : link the API that needs the progress callbacks (tests)
//
// Copyright (C) 2026, MRTKLIB Contributors, All rights reserved.
// SPDX-License-Identifier: BSD-2-Clause
//
// postpos() and convrnx() call showmsg(), settspan() and settime(). This
// program defines none of them, so it links only if the library brings its
// defaults. The addresses go through a volatile array so that the optimizer
// cannot drop the references.
#include <mrtklib/mrtklib.h>
#include <mrtklib/rtklib.h>

#include <cstdio>

int main() {
    void (*const volatile fn[])() = {
        reinterpret_cast<void (*)()>(&readrnx),          reinterpret_cast<void (*)()>(&satpos),
        reinterpret_cast<void (*)()>(&postpos),          reinterpret_cast<void (*)()>(&convrnx),
        reinterpret_cast<void (*)()>(&mrtk_context_new), reinterpret_cast<void (*)()>(&mrtk_context_free),
    };
    int fails = 0;
    for (auto f : fn) {
        if (!f) fails++;
    }
    mrtk_context_t* ctx = mrtk_context_new();
    if (!ctx) {
        std::fprintf(stderr, "FAIL: mrtk_context_new returned NULL\n");
        fails++;
    }
    mrtk_context_free(ctx);
    std::printf("%zu functions linked, context created and freed\n", sizeof(fn) / sizeof(fn[0]));
    return fails ? 1 : 0;
}
