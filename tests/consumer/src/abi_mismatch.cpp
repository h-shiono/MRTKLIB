// abi_mismatch.cpp : a translation unit that must not compile (tests)
//
// Copyright (C) 2026, MRTKLIB Contributors, All rights reserved.
// SPDX-License-Identifier: BSD-2-Clause
//
// Each CONSUMER_MISMATCH_* changes one macro that sets the layout of the
// public structs before the headers are read. mrtk_foundation.h must stop
// the compilation with its #error; the test checks the message.
#if defined(CONSUMER_MISMATCH_NFREQ)
#undef NFREQ
#define NFREQ 3
#elif defined(CONSUMER_MISMATCH_NEXOBS)
#undef NEXOBS
#define NEXOBS 0
#elif defined(CONSUMER_MISMATCH_MAXOBS)
#define MAXOBS 64
#elif defined(CONSUMER_MISMATCH_ENALEO)
#define ENALEO
#elif defined(CONSUMER_MISMATCH_NOGLO)
#undef ENAGLO
#endif

#include <mrtklib/rtklib.h>

int main() { return static_cast<int>(sizeof(obsd_t) == 0); }
