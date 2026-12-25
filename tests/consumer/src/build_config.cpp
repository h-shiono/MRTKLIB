// build_config.cpp : the layout check off and on without CMake (tests)
//
// Copyright (C) 2026, MRTKLIB Contributors, All rights reserved.
// SPDX-License-Identifier: BSD-2-Clause
//
// Compiled with the source include directory only and none of the compile
// definitions of mrtklib, as a build that does not go through CMake.
// Without MRTK_USE_BUILD_CONFIG the header defaults apply as before (NFREQ 3)
// and this compiles. With MRTK_USE_BUILD_CONFIG=1 the generated
// mrtk_build_config.h is required, and its absence must be an error.
#include <mrtklib/mrtk_foundation.h>

#if !defined(MRTK_USE_BUILD_CONFIG)
static_assert(NFREQ == 3, "header default NFREQ without CMake");
static_assert(NEXOBS == 0, "header default NEXOBS without CMake");
#endif

int consumer_build_config_marker() { return NFREQ; }
