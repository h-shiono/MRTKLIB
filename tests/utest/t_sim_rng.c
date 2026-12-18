/*------------------------------------------------------------------------------
 * t_sim_rng.c : unit test of the random streams and the hash of `mrtk sim`
 *
 * Copyright (C) 2026, MRTKLIB Contributors, All rights reserved.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * description : A dataset of `mrtk sim` is a function of its configuration.
 *               That rests on two primitives of apps/sim, checked here against
 *               published values: SHA-256 (FIPS 180-4), which turns the names
 *               of a stream into its key, and Threefry-2x64-20 (Salmon et al.,
 *               Random123 known-answer tests), which turns a key and a counter
 *               into random bits.
 *
 *-----------------------------------------------------------------------------*/
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "sim.h"

/* sim_sha256_file() reports through it; no test reads a file */
int sim_error(const char* format, ...) {
    (void)format;
    return 0;
}
static void sha256(const char* msg, size_t repeat, char* hex) {
    sim_sha256_t ctx;
    uint8_t digest[32];
    size_t i;

    sim_sha256_init(&ctx);
    for (i = 0; i < repeat; i++) {
        sim_sha256_update(&ctx, msg, strlen(msg));
    }
    sim_sha256_final(&ctx, digest);
    sim_sha256_hex(digest, hex);
}
/* SHA-256 of the messages of FIPS 180-4 and of one million 'a' ------------------*/
static void utest1(void) {
    char hex[65];

    sha256("", 1, hex);
    assert(!strcmp(hex, "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"));
    sha256("abc", 1, hex);
    assert(!strcmp(hex, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
    sha256("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq", 1, hex);
    assert(!strcmp(hex, "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1"));
    /* in pieces of 10 bytes: the block buffer is filled across calls */
    sha256("aaaaaaaaaa", 100000, hex);
    assert(!strcmp(hex, "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0"));

    printf("%s utest1 : OK\n", __FILE__);
}
/* Threefry-2x64-20 known answers: {counter, key} -> output ------------------------*/
static void utest2(void) {
    static const uint64_t kat[3][6] = {
        {0, 0, 0, 0, UINT64_C(0xc2b6e3a8c2c69865), UINT64_C(0x6f81ed42f350084d)},
        {UINT64_C(0xffffffffffffffff), UINT64_C(0xffffffffffffffff), UINT64_C(0xffffffffffffffff),
         UINT64_C(0xffffffffffffffff), UINT64_C(0xe02cb7c4d95d277a), UINT64_C(0xd06633d0893b8b68)},
        {UINT64_C(0x243f6a8885a308d3), UINT64_C(0x13198a2e03707344), UINT64_C(0xa4093822299f31d0),
         UINT64_C(0x082efa98ec4e6c89), UINT64_C(0x263c7d30bb0f0af1), UINT64_C(0x56be8361d3311526)},
    };
    sim_stream_t stream;
    uint64_t out[2];
    int i;

    for (i = 0; i < 3; i++) {
        stream.key[0] = kat[i][2];
        stream.key[1] = kat[i][3];
        sim_random(&stream, kat[i][0], kat[i][1], out);
        assert(out[0] == kat[i][4] && out[1] == kat[i][5]);
    }
    printf("%s utest2 : OK\n", __FILE__);
}
/* a stream is identified by its names, each as a whole ----------------------------*/
static void utest3(void) {
    sim_stream_t a, b;

    sim_stream(1, "noise", "ST01", "G01", "L1C", 0, &a);
    sim_stream(1, "noise", "ST01", "G01", "L1C", 0, &b);
    assert(a.key[0] == b.key[0] && a.key[1] == b.key[1]);

    sim_stream(2, "noise", "ST01", "G01", "L1C", 0, &b);
    assert(a.key[0] != b.key[0] || a.key[1] != b.key[1]);
    sim_stream(1, "noise", "ST01", "G01", "L1C", 1, &b);
    assert(a.key[0] != b.key[0] || a.key[1] != b.key[1]);
    /* the same characters divided differently between two names */
    sim_stream(1, "noise", "ST0", "1G01", "L1C", 0, &b);
    assert(a.key[0] != b.key[0] || a.key[1] != b.key[1]);
    sim_stream(1, "noise", "ST01", "", "G01L1C", 0, &b);
    assert(a.key[0] != b.key[0] || a.key[1] != b.key[1]);

    printf("%s utest3 : OK\n", __FILE__);
}
/* ranges and moments of the derived values -----------------------------------------*/
static void utest4(void) {
    sim_stream_t stream;
    double u, z, mean = 0.0, var = 0.0, umean = 0.0;
    int64_t n, lo = 0, hi = 0;
    int i, count = 200000;

    sim_stream(1, "test", "", "", "", 0, &stream);
    for (i = 0; i < count; i++) {
        u = sim_uniform(&stream, (uint64_t)i, 0);
        assert(0.0 <= u && u < 1.0);
        umean += u / count;
        z = sim_normal(&stream, (uint64_t)i, 1);
        mean += z / count;
        var += z * z / count;
        n = sim_integer(&stream, (uint64_t)i, 2, -1000, 1000);
        assert(-1000 <= n && n <= 1000);
        lo = n < lo ? n : lo;
        hi = n > hi ? n : hi;
    }
    /* bounds of five standard deviations of each estimate */
    assert(umean > 0.5 - 0.0033 && umean < 0.5 + 0.0033);
    assert(mean > -0.0112 && mean < 0.0112);
    assert(var > 1.0 - 0.0159 && var < 1.0 + 0.0159);
    assert(lo == -1000 && hi == 1000);
    /* a value depends on its position only, not on the calls before it */
    assert(sim_normal(&stream, 7, 1) == sim_normal(&stream, 7, 1));
    assert(sim_normal(&stream, 7, 1) != sim_normal(&stream, 7, 0));

    printf("%s utest4 : OK\n", __FILE__);
}
int main(void) {
    utest1();
    utest2();
    utest3();
    utest4();
    return 0;
}
