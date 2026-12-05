/*------------------------------------------------------------------------------
 * fuzz_frame.h : frame checksums of the wire formats, for the fuzz harnesses
 *                and the negative decode tests (#671 S2, #297)
 *
 * A mutated frame fails its checksum, so a harness that feeds the raw input
 * only exercises the frame synchronisation. Each fix_*() walks a buffer the way
 * the decoder's own synchronisation does and rewrites the checksum of every
 * complete frame it finds, so the message decoders behind the checksum see the
 * mutated payload. The decoders are not changed for this.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 *----------------------------------------------------------------------------*/
#ifndef FUZZ_FRAME_H
#define FUZZ_FRAME_H

#include <stddef.h>
#include <stdint.h>

#include "mrtklib/mrtk_foundation.h"

extern uint32_t rtk_crc32(const uint8_t* buff, int len);
extern uint32_t rtk_crc24q(const uint8_t* buff, int len);
extern uint16_t rtk_crc16(const uint8_t* buff, int len);

static inline uint32_t ff_u2le(const uint8_t* p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8); }
static inline uint32_t ff_u2be(const uint8_t* p) { return (uint32_t)p[1] | ((uint32_t)p[0] << 8); }
static inline uint32_t ff_u4le(const uint8_t* p) { return ff_u2le(p) | (ff_u2le(p + 2) << 16); }

/* RTCM3: D3, 6 bits reserved, 10 bits length, payload, CRC-24Q */
static inline void fix_rtcm3(uint8_t* d, size_t n) {
    size_t i = 0;
    while (i + 6 <= n) {
        size_t len = 3 + ((((size_t)d[i + 1] & 3) << 8) | d[i + 2]);
        if (d[i] != 0xD3 || i + len + 3 > n) {
            i++;
            continue;
        }
        uint32_t crc = rtk_crc24q(d + i, (int)len);
        d[i + len] = (uint8_t)(crc >> 16);
        d[i + len + 1] = (uint8_t)(crc >> 8);
        d[i + len + 2] = (uint8_t)crc;
        i += len + 3;
    }
}
/* u-blox UBX, Allystar/DGS and Quectel QGC: two sync bytes, group, id,
 * little-endian payload length, payload, 8-bit Fletcher over group..payload */
static inline void fix_fletcher(uint8_t* d, size_t n, uint8_t sync1, uint8_t sync2) {
    size_t i = 0;
    while (i + 8 <= n) {
        size_t len = ff_u2le(d + i + 4) + 8;
        if (d[i] != sync1 || d[i + 1] != sync2 || len > MAXRAWLEN || i + len > n) {
            i++;
            continue;
        }
        uint8_t a = 0, b = 0;
        for (size_t j = 2; j < len - 2; j++) {
            a = (uint8_t)(a + d[i + j]);
            b = (uint8_t)(b + a);
        }
        d[i + len - 2] = a;
        d[i + len - 1] = b;
        i += len;
    }
}
/* Septentrio SBF: "$@", CRC-16, ID, length, body; CRC over ID..body */
static inline void fix_sbf(uint8_t* d, size_t n) {
    size_t i = 0;
    while (i + 8 <= n) {
        size_t len = ff_u2le(d + i + 6);
        if (d[i] != 0x24 || d[i + 1] != 0x40 || len <= 8 || len > MAXRAWLEN || i + len > n) {
            i++;
            continue;
        }
        uint16_t crc = rtk_crc16(d + i + 4, (int)len - 4);
        d[i + 2] = (uint8_t)crc;
        d[i + 3] = (uint8_t)(crc >> 8);
        i += len;
    }
}
/* NovAtel OEM4/6/7: AA 44 12, 28-byte header, body, CRC-32 */
static inline void fix_oem4(uint8_t* d, size_t n) {
    size_t i = 0;
    while (i + 10 <= n) {
        size_t len = ff_u2le(d + i + 8) + 28;
        if (d[i] != 0xAA || d[i + 1] != 0x44 || d[i + 2] != 0x12 || len > MAXRAWLEN - 4 || i + len + 4 > n) {
            i++;
            continue;
        }
        uint32_t crc = rtk_crc32(d + i, (int)len);
        d[i + len] = (uint8_t)crc;
        d[i + len + 1] = (uint8_t)(crc >> 8);
        d[i + len + 2] = (uint8_t)(crc >> 16);
        d[i + len + 3] = (uint8_t)(crc >> 24);
        i += len + 4;
    }
}
/* NovAtel OEM3: AA 44 11, checksum byte, type, length; XOR of the frame is 0 */
static inline void fix_oem3(uint8_t* d, size_t n) {
    size_t i = 0;
    while (i + 12 <= n) {
        size_t len = ff_u4le(d + i + 8);
        if (d[i] != 0xAA || d[i + 1] != 0x44 || d[i + 2] != 0x11 || len < 12 || len > MAXRAWLEN || i + len > n) {
            i++;
            continue;
        }
        uint8_t x = 0;
        for (size_t j = 0; j < len; j++) {
            x ^= d[i + j];
        }
        d[i + 3] ^= x;
        i += len;
    }
}
/* NovAtel Superstar II: SOH, id, ~id, length, body, 16-bit sum */
static inline void fix_ss2(uint8_t* d, size_t n) {
    size_t i = 0;
    while (i + 6 <= n) {
        size_t len = (size_t)d[i + 3] + 6;
        if (d[i] != 0x01 || (d[i + 1] ^ d[i + 2]) != 0xFF || i + len > n) {
            i++;
            continue;
        }
        uint16_t sum = 0;
        for (size_t j = 0; j < len - 2; j++) {
            sum = (uint16_t)(sum + d[i + j]);
        }
        d[i + len - 2] = (uint8_t)sum;
        d[i + len - 1] = (uint8_t)(sum >> 8);
        i += len;
    }
}
/* Hemisphere Crescent: "$BIN", id, length, body, 16-bit sum, CR LF */
static inline void fix_cres(uint8_t* d, size_t n) {
    size_t i = 0;
    while (i + 12 <= n) {
        size_t len = ff_u2le(d + i + 6) + 12;
        if (d[i] != '$' || d[i + 1] != 'B' || d[i + 2] != 'I' || d[i + 3] != 'N' || len > MAXRAWLEN || i + len > n) {
            i++;
            continue;
        }
        uint16_t sum = 0;
        for (size_t j = 8; j < len - 4; j++) {
            sum = (uint16_t)(sum + d[i + j]);
        }
        d[i + len - 4] = (uint8_t)sum;
        d[i + len - 3] = (uint8_t)(sum >> 8);
        d[i + len - 2] = 0x0D;
        d[i + len - 1] = 0x0A;
        i += len;
    }
}
/* SkyTraq: A0 A1, big-endian length, body, XOR, CR LF */
static inline void fix_stq(uint8_t* d, size_t n) {
    size_t i = 0;
    while (i + 7 <= n) {
        size_t len = ff_u2be(d + i + 2) + 7;
        if (d[i] != 0xA0 || d[i + 1] != 0xA1 || len > MAXRAWLEN || i + len > n) {
            i++;
            continue;
        }
        uint8_t x = 0;
        for (size_t j = 4; j < len - 3; j++) {
            x ^= d[i + j];
        }
        d[i + len - 3] = x;
        d[i + len - 2] = 0x0D;
        d[i + len - 1] = 0x0A;
        i += len;
    }
}
static inline int ff_ishex(uint8_t c) { return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'F'); }
static inline int ff_hexval(uint8_t c) { return c <= '9' ? c - '0' : c - 'A' + 10; }

/* Javad GREIS: CR or LF, two id characters, three hex digits of body length,
 * body; the last body byte is a rotate-and-XOR checksum of all before it */
static inline void fix_javad(uint8_t* d, size_t n) {
    size_t i = 0;
    while (i + 6 <= n) {
        const uint8_t* p = d + i + 1;
        if ((d[i] != '\r' && d[i] != '\n') || p[0] < '0' || p[0] > '~' || p[1] < '0' || p[1] > '~' || !ff_ishex(p[2]) ||
            !ff_ishex(p[3]) || !ff_ishex(p[4])) {
            i++;
            continue;
        }
        size_t len = (size_t)((ff_hexval(p[2]) << 8) | (ff_hexval(p[3]) << 4) | ff_hexval(p[4])) + 5;
        if (len <= 5 || i + 1 + len > n) {
            i++;
            continue;
        }
        uint8_t cs = 0;
        for (size_t j = 0; j < len - 1; j++) {
            cs = (uint8_t)((uint8_t)((cs << 2) | (cs >> 6)) ^ p[j]);
        }
        d[i + len] = (uint8_t)((cs << 2) | (cs >> 6));
        i += len;
    }
}
/* BINEX (big-endian, regular CRC): E2, record id, ubnxi length, body, then an
 * XOR byte (id..body shorter than 128 bytes) or CRC-16 */
static inline void fix_bnx(uint8_t* d, size_t n) {
    size_t i = 0;
    while (i + 5 <= n) {
        uint8_t rec = d[i + 1];
        if (d[i] != 0xE2 || !(rec <= 0x03 || (rec >= 0x7D && rec <= 0x7F))) {
            i++;
            continue;
        }
        uint32_t blen = 0;
        size_t k, lh;
        for (k = 0; k < 3 && i + 2 + k < n; k++) {
            blen = (blen << 7) + (d[i + 2 + k] & 0x7F);
            if (!(d[i + 2 + k] & 0x80)) {
                break;
            }
        }
        lh = k + 1;
        if (k == 3) {
            if (i + 5 >= n) {
                i++;
                continue;
            }
            blen = (blen << 8) + d[i + 5];
            lh = 4;
        }
        size_t len = blen + lh + 2; /* without the checksum */
        if (len - 1 > 4096) {
            i++;
            continue;
        }
        if (len - 1 < 128) {
            if (i + len + 1 > n) {
                i++;
                continue;
            }
            uint8_t x = 0;
            for (size_t j = 1; j < len; j++) {
                x ^= d[i + j];
            }
            d[i + len] = x;
            i += len + 1;
        } else {
            if (i + len + 2 > n) {
                i++;
                continue;
            }
            uint16_t crc = rtk_crc16(d + i + 1, (int)len - 1);
            d[i + len] = (uint8_t)(crc >> 8);
            d[i + len + 1] = (uint8_t)crc;
            i += len + 2;
        }
    }
}
/* Trimble RT17: STX, status, type, length, body, 8-bit sum, ETX */
static inline void fix_rt17(uint8_t* d, size_t n) {
    size_t i = 0;
    while (i + 6 <= n) {
        size_t len = (size_t)d[i + 3];
        if (d[i] != 0x02 || len == 0 || (d[i + 2] != 0x40 && d[i + 2] != 0x55 && d[i + 2] != 0x57) || i + len + 6 > n) {
            i++;
            continue;
        }
        uint8_t sum = 0;
        for (size_t j = 1; j < len + 4; j++) {
            sum = (uint8_t)(sum + d[i + j]);
        }
        d[i + len + 4] = sum;
        d[i + len + 5] = 0x03;
        i += len + 6;
    }
}
/* BeiDou PPP-B2b message (486 bits): CRC-24Q over the leading 462 bits */
static inline void fix_b2b(uint8_t* msg61) {
    uint32_t crc = 0;
    for (int i = 0; i < 462; i++) {
        crc ^= (uint32_t)((msg61[i / 8] >> (7 - i % 8)) & 1) << 23;
        crc = ((crc & 0x800000) ? (crc << 1) ^ 0x1864CFB : crc << 1) & 0xFFFFFF;
    }
    for (int i = 0; i < 24; i++) {
        int pos = 462 + i;
        uint8_t mask = (uint8_t)(1u << (7 - pos % 8));
        if ((crc >> (23 - i)) & 1) {
            msg61[pos / 8] |= mask;
        } else {
            msg61[pos / 8] &= (uint8_t)~mask;
        }
    }
}

#endif /* FUZZ_FRAME_H */
