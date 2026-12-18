/*------------------------------------------------------------------------------
 * sim_rng.c : random streams of the `mrtk sim` observation simulator
 *
 * Copyright (C) 2026, MRTKLIB Contributors, All rights reserved.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * description : Counter-based random numbers. A value is a function of the
 *               seed, the names that identify its stream (component, station,
 *               satellite, signal, arc) and a counter, and of nothing else:
 *               there is no generator state, so a value does not depend on
 *               the order of generation, on which stations or epochs a run
 *               covers, or on how the work is split.
 *
 *               The stream key is the SHA-256 of the seed and the names. A
 *               value is the Threefry-2x64 block cipher of [1] with 20 rounds,
 *               applied to the counter under that key, written here from the
 *               description of the algorithm.
 *
 * references  : [1] J. K. Salmon, M. A. Moraes, R. O. Dror and D. E. Shaw,
 *                   Parallel random numbers: as easy as 1, 2, 3, SC '11, 2011
 *
 *-----------------------------------------------------------------------------*/
#include <math.h>
#include <string.h>

#include "mrtklib/mrtk_const.h"
#include "sim.h"

#define ROTL(x, n) (((x) << (n)) | ((x) >> (64 - (n))))
#define TWO53 9007199254740992.0 /* 2^53 */

/* one length-prefixed field of a stream key: "ab","c" differs from "a","bc" ---*/
static void key_field(sim_sha256_t* ctx, const char* str) {
    uint8_t len = (uint8_t)strlen(str);

    sim_sha256_update(ctx, &len, 1);
    sim_sha256_update(ctx, str, len);
}
static void key_int(sim_sha256_t* ctx, int64_t val) {
    uint8_t b[8];
    int i;

    for (i = 0; i < 8; i++) {
        b[i] = (uint8_t)((uint64_t)val >> (8 * i));
    }
    sim_sha256_update(ctx, b, 8);
}
void sim_stream(int64_t seed, const char* comp, const char* station, const char* sat, const char* signal, int64_t arc,
                sim_stream_t* stream) {
    sim_sha256_t ctx;
    uint8_t digest[32];
    int i, j;

    sim_sha256_init(&ctx);
    key_field(&ctx, "mrtk sim stream v0");
    key_int(&ctx, seed);
    key_field(&ctx, comp);
    key_field(&ctx, station);
    key_field(&ctx, sat);
    key_field(&ctx, signal);
    key_int(&ctx, arc);
    sim_sha256_final(&ctx, digest);

    for (i = 0; i < 2; i++) {
        stream->key[i] = 0;
        for (j = 0; j < 8; j++) {
            stream->key[i] |= (uint64_t)digest[8 * i + j] << (8 * j);
        }
    }
}
void sim_random(const sim_stream_t* stream, uint64_t counter, uint64_t draw, uint64_t* out) {
    static const int rot[8] = {16, 42, 12, 31, 16, 32, 24, 21};
    uint64_t ks[3], x0, x1;
    int r;

    ks[0] = stream->key[0];
    ks[1] = stream->key[1];
    ks[2] = UINT64_C(0x1BD11BDAA9FC1A22) ^ ks[0] ^ ks[1];
    x0 = counter + ks[0];
    x1 = draw + ks[1];

    for (r = 0; r < 20; r++) {
        x0 += x1;
        x1 = ROTL(x1, rot[r % 8]) ^ x0;
        if (r % 4 == 3) {
            x0 += ks[(r / 4 + 1) % 3];
            x1 += ks[(r / 4 + 2) % 3] + (uint64_t)(r / 4 + 1);
        }
    }
    out[0] = x0;
    out[1] = x1;
}
double sim_uniform(const sim_stream_t* stream, uint64_t counter, uint64_t draw) {
    uint64_t x[2];

    sim_random(stream, counter, draw, x);
    return (double)(x[0] >> 11) / TWO53;
}
double sim_normal(const sim_stream_t* stream, uint64_t counter, uint64_t draw) {
    uint64_t x[2];

    /* Box-Muller on the two words of one block; the second value of the
       transform is not kept, so the function has no state */
    sim_random(stream, counter, draw, x);
    return sqrt(-2.0 * log(((double)(x[0] >> 11) + 0.5) / TWO53)) * cos(2.0 * PI * ((double)(x[1] >> 11) / TWO53));
}
int64_t sim_integer(const sim_stream_t* stream, uint64_t counter, uint64_t draw, int64_t lo, int64_t hi) {
    uint64_t x[2];

    sim_random(stream, counter, draw, x);
    return lo + (int64_t)(x[0] % (uint64_t)(hi - lo + 1));
}
