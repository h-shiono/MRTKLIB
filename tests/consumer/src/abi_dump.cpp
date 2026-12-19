// abi_dump.cpp : public struct layouts as a C++17 program sees them (tests)
//
// Copyright (C) 2026, MRTKLIB Contributors, All rights reserved.
// SPDX-License-Identifier: BSD-2-Clause
//
// Same list and output format as abi_probe.c, which is compiled as the
// library is; the test fails on any difference.
#include <mrtklib/rtklib.h>

#include <cstddef>
#include <cstdio>

int main() {
#define ABI_SIZE(t) std::printf("sizeof %s %lu\n", #t, static_cast<unsigned long>(sizeof(t)));
#define ABI_FIELD(t, m) std::printf("offsetof %s.%s %lu\n", #t, #m, static_cast<unsigned long>(offsetof(t, m)));
#include "abi_layout.h"
    return 0;
}
