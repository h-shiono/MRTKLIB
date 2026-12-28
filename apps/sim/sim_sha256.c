/*------------------------------------------------------------------------------
 * sim_sha256.c : SHA-256 for the `mrtk sim` observation simulator
 *
 * Copyright (C) 2026, MRTKLIB Contributors, All rights reserved.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * description : SHA-256 of FIPS 180-4, written for this file from the
 *               standard. The simulator uses it for the hashes of the truth
 *               manifest and to derive the keys of its random streams.
 *
 * references  : [1] FIPS PUB 180-4, Secure Hash Standard (SHS), August 2015
 *
 *-----------------------------------------------------------------------------*/
#include <stdio.h>
#include <string.h>

#include "sim.h"

#define ROTR(x, n) (((x) >> (n)) | ((x) << (32 - (n))))

static const uint32_t K[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
    0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2,
};

/* compress one 64-byte block --------------------------------------------------*/
static void sha256_block(uint32_t* h, const uint8_t* p) {
    uint32_t w[64], a[8], t1, t2;
    int i;

    for (i = 0; i < 16; i++) {
        w[i] = (uint32_t)p[4 * i] << 24 | (uint32_t)p[4 * i + 1] << 16 | (uint32_t)p[4 * i + 2] << 8 | p[4 * i + 3];
    }
    for (i = 16; i < 64; i++) {
        w[i] = (ROTR(w[i - 2], 17) ^ ROTR(w[i - 2], 19) ^ (w[i - 2] >> 10)) + w[i - 7] +
               (ROTR(w[i - 15], 7) ^ ROTR(w[i - 15], 18) ^ (w[i - 15] >> 3)) + w[i - 16];
    }
    memcpy(a, h, sizeof(a));
    for (i = 0; i < 64; i++) {
        t1 = a[7] + (ROTR(a[4], 6) ^ ROTR(a[4], 11) ^ ROTR(a[4], 25)) + ((a[4] & a[5]) ^ (~a[4] & a[6])) + K[i] + w[i];
        t2 = (ROTR(a[0], 2) ^ ROTR(a[0], 13) ^ ROTR(a[0], 22)) + ((a[0] & a[1]) ^ (a[0] & a[2]) ^ (a[1] & a[2]));
        memmove(a + 1, a, 7 * sizeof(a[0]));
        a[4] += t1;
        a[0] = t1 + t2;
    }
    for (i = 0; i < 8; i++) {
        h[i] += a[i];
    }
}
void sim_sha256_init(sim_sha256_t* ctx) {
    static const uint32_t h0[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
                                   0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    memcpy(ctx->h, h0, sizeof(h0));
    ctx->len = 0;
}
void sim_sha256_update(sim_sha256_t* ctx, const void* data, size_t n) {
    const uint8_t* p = (const uint8_t*)data;
    size_t fill = (size_t)(ctx->len % 64), take;

    ctx->len += n;
    while (n > 0) {
        take = 64 - fill < n ? 64 - fill : n;
        memcpy(ctx->buf + fill, p, take);
        fill += take;
        p += take;
        n -= take;
        if (fill == 64) {
            sha256_block(ctx->h, ctx->buf);
            fill = 0;
        }
    }
}
void sim_sha256_final(sim_sha256_t* ctx, uint8_t* digest) {
    uint64_t bits = ctx->len * 8;
    uint8_t pad[72] = {0x80}, len[8];
    int i;

    for (i = 0; i < 8; i++) {
        len[i] = (uint8_t)(bits >> (56 - 8 * i));
    }
    sim_sha256_update(ctx, pad, (size_t)((119 - ctx->len % 64) % 64 + 1));
    sim_sha256_update(ctx, len, 8);
    for (i = 0; i < 32; i++) {
        digest[i] = (uint8_t)(ctx->h[i / 4] >> (24 - 8 * (i % 4)));
    }
}
void sim_sha256_hex(const uint8_t* digest, char* hex) {
    int i;

    for (i = 0; i < 32; i++) {
        snprintf(hex + 2 * i, 3, "%02x", digest[i]);
    }
}
int sim_sha256_file(const char* path, char* hex) {
    sim_sha256_t ctx;
    uint8_t buf[4096], digest[32];
    size_t n;
    FILE* fp = fopen(path, "rb");

    if (!fp) {
        return sim_error("%s: cannot open the file", path);
    }
    sim_sha256_init(&ctx);
    while ((n = fread(buf, 1, sizeof(buf), fp)) > 0) {
        sim_sha256_update(&ctx, buf, n);
    }
    if (ferror(fp)) {
        fclose(fp);
        return sim_error("%s: cannot read the file", path);
    }
    fclose(fp);
    sim_sha256_final(&ctx, digest);
    sim_sha256_hex(digest, hex);
    return 1;
}
