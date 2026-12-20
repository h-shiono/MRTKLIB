/*------------------------------------------------------------------------------
 * abi_layout.h : public struct layouts compared between C and C++ (tests)
 *
 * Copyright (C) 2026, MRTKLIB Contributors, All rights reserved.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 *----------------------------------------------------------------------------*/
/* X-macro list included by abi_probe.c (compiled as the library is) and by
 * abi_dump.cpp (compiled as a C++17 program that links mrtklib::mrtklib).
 * The test compares the two outputs line by line. ABI_SIZE(type) and
 * ABI_FIELD(type, member) are defined by the includer. */
ABI_SIZE(gtime_t)
ABI_SIZE(obsd_t)
ABI_FIELD(obsd_t, SNR)
ABI_FIELD(obsd_t, L)
ABI_FIELD(obsd_t, P)
ABI_FIELD(obsd_t, D)
ABI_FIELD(obsd_t, facility)
ABI_SIZE(obs_t)
ABI_SIZE(eph_t)
ABI_SIZE(geph_t)
ABI_SIZE(peph_t)
ABI_SIZE(pcv_t)
ABI_SIZE(sta_t)
ABI_SIZE(ssr_t)
ABI_SIZE(nav_t)
ABI_FIELD(nav_t, ssr_ch)
ABI_FIELD(nav_t, stas)
ABI_SIZE(prcopt_t)
ABI_FIELD(prcopt_t, nf)
ABI_FIELD(prcopt_t, navsys)
ABI_FIELD(prcopt_t, maxinno_code)
ABI_SIZE(solopt_t)
ABI_SIZE(filopt_t)
ABI_SIZE(rnxopt_t)
ABI_SIZE(sol_t)
ABI_SIZE(ssat_t)
ABI_SIZE(rtk_t)
ABI_FIELD(rtk_t, ssat)
ABI_FIELD(rtk_t, treset)
ABI_SIZE(raw_t)
ABI_FIELD(raw_t, freqn)
ABI_FIELD(raw_t, selcode)
ABI_FIELD(raw_t, rcv_data)
ABI_SIZE(rtcm_t)
ABI_SIZE(stream_t)
ABI_SIZE(rtksvr_t)
