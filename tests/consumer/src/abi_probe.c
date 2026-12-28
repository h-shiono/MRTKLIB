/*------------------------------------------------------------------------------
 * abi_probe.c : public struct layouts as the library sees them (tests)
 *
 * Copyright (C) 2026, MRTKLIB Contributors, All rights reserved.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 *----------------------------------------------------------------------------*/
/* Built in the MRTKLIB tree with every compile definition and option of
 * mrtklib itself; its output is the reference for abi_dump.cpp. */
#include <stddef.h>
#include <stdio.h>

#include "mrtklib/rtklib.h"

int main(void) {
#define ABI_SIZE(t) printf("sizeof %s %lu\n", #t, (unsigned long)sizeof(t));
#define ABI_FIELD(t, m) printf("offsetof %s.%s %lu\n", #t, #m, (unsigned long)offsetof(t, m));
#include "abi_layout.h"
    return 0;
}
