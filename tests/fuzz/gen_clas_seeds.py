#!/usr/bin/env python3
"""Generate the synth_* seeds of the CLAS fuzz corpus (docs/dev/fuzzing.md).

The CLAS seeds cut from the test data have masks of at most 20 satellites, so
they never reach the upper half of the 64-satellite arrays or a network mask
wider than 32 bits, and the fuzzer did not report the defect known there
(#545). Each file written here is one fuzz input: the control byte, then five
250-byte L6 frames (one subframe) with an ST1 mask of 33 to 64 satellites, or
of 14 signals, and messages sized by that mask. Field values are random with a
fixed seed; only the lengths, and the flags that set the lengths, follow
IS-QZSS-L6.

    python3 tests/fuzz/gen_clas_seeds.py tests/fuzz/corpus/clas
"""

import random
import sys
from pathlib import Path

SF_BITS = 1695 * 5
GAL = 2


class Bits:
    """Bit string, most significant bit first."""

    def __init__(self):
        """Start empty."""
        self.b = []

    def put(self, n, v):
        """Append the n-bit value v."""
        for k in range(n - 1, -1, -1):
            self.b.append((v >> k) & 1)

    def rnd(self, rng, n):
        """Append n random bits."""
        for _ in range(n):
            self.b.append(rng.getrandbits(1))

    def __len__(self):
        """Return the number of bits."""
        return len(self.b)


class Mask:
    """ST1 content.

    A group is (GNSS ID, satellite indexes 0-39, signal indexes 0-15, cell masks or None).
    """

    def __init__(self, groups):
        """Sort the groups by GNSS ID, as the decoder lists the satellites."""
        self.groups = sorted(groups, key=lambda g: g[0])
        self.sats = []  # (gnss, nsig of this satellite)
        for gid, prns, sigs, cells in self.groups:
            for k, _ in enumerate(sorted(prns)):
                n = bin(cells[k]).count("1") if cells else len(sigs)
                self.sats.append((gid, n))
        self.nsat = len(self.sats)


def head(b, st, tow, iod, sync):
    """Message number, subtype and the common header (hourly epoch for ST2-ST12)."""
    b.put(12, 4073)
    b.put(4, st)
    if st == 1:
        b.put(20, tow)
    else:
        b.put(12, tow % 3600)
    b.put(4, 2)  # update interval
    b.put(1, sync)
    b.put(4, iod)


def st1(b, m, tow, iod, sync):
    """ST1 mask."""
    head(b, 1, tow, iod, sync)
    b.put(4, len(m.groups))
    for gid, prns, sigs, cells in m.groups:
        sv = 0
        for p in prns:
            sv |= 1 << (39 - p)
        sg = 0
        for s in sigs:
            sg |= 1 << (15 - s)
        b.put(4, gid)
        b.put(40, sv)
        b.put(16, sg)
        b.put(1, 1 if cells else 0)
        if cells:
            for c in cells:
                b.put(len(sigs), c)


def netmask(b, rng, m, nset, high):
    """Append a network mask that selects exactly nset satellites.

    With high, the first two satellites of the ST1 mask are among them: in a mask of more than
    32 satellites these are the bits a 32-bit read loses.
    """
    idx = list(range(2 if high else 0, m.nsat))
    rng.shuffle(idx)
    pick = set(idx[: nset - 2]) | {0, 1} if high else set(idx[:nset])
    sel = [1 if k in pick else 0 for k in range(m.nsat)]
    b.b.extend(sel)
    return sel


def st2(b, rng, m, tow, iod, sync):
    """ST2 orbit."""
    head(b, 2, tow, iod, sync)
    for gid, _ in m.sats:
        b.rnd(rng, 51 if gid == GAL else 49)


def st3(b, rng, m, tow, iod, sync):
    """ST3 clock."""
    head(b, 3, tow, iod, sync)
    b.rnd(rng, 15 * m.nsat)


def st4(b, rng, m, tow, iod, sync):
    """ST4 code bias."""
    head(b, 4, tow, iod, sync)
    b.rnd(rng, 11 * sum(n for _, n in m.sats))


def st5(b, rng, m, tow, iod, sync):
    """ST5 phase bias."""
    head(b, 5, tow, iod, sync)
    b.rnd(rng, 17 * sum(n for _, n in m.sats))


def st6(b, rng, m, tow, iod, sync, cb, pb, net, nset=20):
    """ST6 code and phase bias, for network net when it is not 0."""
    head(b, 6, tow, iod, sync)
    b.put(1, cb)
    b.put(1, pb)
    b.put(1, 1 if net else 0)
    sel = [1] * m.nsat
    if net:
        b.put(5, net)
        sel = netmask(b, rng, m, nset, True)
    for k, (_, n) in enumerate(m.sats):
        if sel[k]:
            b.rnd(rng, n * (11 * cb + 17 * pb))


def st7(b, rng, m, tow, iod, sync):
    """ST7 URA."""
    head(b, 7, tow, iod, sync)
    b.rnd(rng, 6 * m.nsat)


def st8(b, rng, m, tow, iod, sync, net, typ, nset):
    """ST8 STEC of nset satellites."""
    head(b, 8, tow, iod, sync)
    b.put(2, typ)
    b.put(5, net)
    sel = netmask(b, rng, m, nset, True)
    b.rnd(rng, sum(sel) * (20, 44, 54, 70)[typ])


def st9(b, rng, m, tow, iod, sync, net, trop, szidx, ngp, nset):
    """ST9 gridded correction of nset satellites at ngp grid points."""
    head(b, 9, tow, iod, sync)
    b.put(2, trop)
    b.put(1, szidx)
    b.put(5, net)
    sel = netmask(b, rng, m, nset, True)
    b.rnd(rng, 6)
    b.put(6, ngp)
    b.rnd(rng, ngp * ((17 if trop else 0) + sum(sel) * (16 if szidx else 7)))


def st10(b, rng, sync, sz):
    """ST10 service information."""
    b.put(12, 4073)
    b.put(4, 10)
    b.put(1, sync)
    b.put(3, 1)
    b.put(2, sz)
    b.rnd(rng, 40 * (sz + 1))


def st11(b, rng, m, tow, iod, sync, orb, clk, net, nset=20):
    """ST11 combined orbit and clock, for network net when it is not 0."""
    head(b, 11, tow, iod, sync)
    b.put(1, orb)
    b.put(1, clk)
    b.put(1, 1 if net else 0)
    sel = [1] * m.nsat
    if net:
        b.put(5, net)
        sel = netmask(b, rng, m, nset, True)
    for k, (gid, _) in enumerate(m.sats):
        if sel[k]:
            b.rnd(rng, orb * ((10 if gid == GAL else 8) + 41) + clk * 15)


def st12(b, rng, m, tow, iod, sync, net, trop_av, stec_av, ngp, nset):
    """ST12 atmospheric correction of nset satellites at ngp grid points."""
    head(b, 12, tow, iod, sync)
    b.put(2, trop_av)
    b.put(2, stec_av)
    b.put(5, net)
    b.put(6, ngp)
    if trop_av:
        b.rnd(rng, 6)
    if trop_av & 1:
        t = rng.randrange(3)
        b.put(2, t)
        b.rnd(rng, (9, 23, 30)[t])
    if trop_av & 2:
        s = rng.getrandbits(1)
        b.put(1, s)
        b.rnd(rng, 4 + (8 if s else 6) * ngp)
    if stec_av:
        sel = netmask(b, rng, m, nset, True)
        for k in range(m.nsat):
            if not sel[k]:
                continue
            b.rnd(rng, 6)
            if stec_av & 1:
                t = rng.randrange(4)
                b.put(2, t)
                b.rnd(rng, (14, 38, 48, 64)[t])
            if stec_av & 2:
                s = rng.randrange(4)
                b.put(2, s)
                b.rnd(rng, ngp * (4, 4, 5, 7)[s])


def frames(bits, ctl):
    """Control byte ctl and the five L6 frames (PRN 194, facility 1) of one subframe."""
    assert len(bits) <= SF_BITS, len(bits)
    bits = bits + [0] * (SF_BITS - len(bits))
    out = bytearray([ctl])
    for f in range(5):
        d = bits[1695 * f : 1695 * (f + 1)]
        fb = [0] * 2000
        hdr = (0x1ACFFC1D << 16) | (194 << 8) | 0xA8 | (1 if f == 0 else 0)
        for k in range(48):
            fb[k] = (hdr >> (47 - k)) & 1
        fb[49 : 49 + 1695] = d
        for k in range(250):
            v = 0
            for j in range(8):
                v = (v << 1) | fb[8 * k + j]
            out.append(v)
    return bytes(out)


def main():
    """Write the seeds to the directory given as the argument."""
    out = Path(sys.argv[1])
    out.mkdir(parents=True, exist_ok=True)
    rng = random.Random(545)
    tow, iod = 345600, 5

    m40 = Mask([(0, range(0, 20), [0, 8], None), (GAL, range(0, 20), [1, 4], None)])
    m64 = Mask([(0, range(0, 32), [0], None), (GAL, range(0, 32), [1], None)])
    cells = [rng.randrange(1, 8) for _ in range(23)]
    m33 = Mask([(0, range(4, 27), [0, 6, 11], cells), (4, range(0, 10), [0, 4, 8], None)])
    m16 = Mask([(0, range(0, 2), range(0, 14), None), (GAL, range(0, 2), range(0, 12), None)])

    def build(name, m, body, ch=0, net=0):
        b = Bits()
        st1(b, m, tow, iod, 1)
        body(b)
        (out / f"synth_{name}").write_bytes(frames(b.b, ch | net << 1))
        print(f"synth_{name}: {m.nsat} satellites, {len(b)} bits")

    def a40(b):
        st3(b, rng, m40, tow, iod, 1)
        st6(b, rng, m40, tow, iod, 1, 1, 1, 3)
        st7(b, rng, m40, tow, iod, 1)
        st8(b, rng, m40, tow, iod, 1, 3, 2, 20)
        st12(b, rng, m40, tow, iod, 1, 3, 3, 3, 6, 20)
        st10(b, rng, 0, 2)  # last: the decoder reads one block less than ST10 has

    def b40(b):
        st9(b, rng, m40, tow, iod, 1, 5, 1, 0, 5, 24)
        st11(b, rng, m40, tow, iod, 1, 1, 1, 5, 24)
        st4(b, rng, m40, tow, iod, 1)
        st5(b, rng, m40, tow, iod, 0)

    def a64(b):
        st2(b, rng, m64, tow, iod, 1)
        st3(b, rng, m64, tow, iod, 1)
        st6(b, rng, m64, tow, iod, 1, 1, 1, 7, 30)
        st8(b, rng, m64, tow, iod, 1, 7, 0, 32)
        st7(b, rng, m64, tow, iod, 0)

    def b64(b):
        st11(b, rng, m64, tow, iod, 1, 1, 1, 9, 40)
        st12(b, rng, m64, tow, iod, 1, 9, 1, 3, 4, 32)
        st9(b, rng, m64, tow, iod, 0, 9, 1, 1, 2, 32)

    # more satellites in a network mask than CSSR_MAX_LOCAL_SV: the message is dropped with the
    # rest of the subframe, so one seed per subtype
    def c64_st8(b):
        st8(b, rng, m64, tow, iod, 0, 2, 0, 48)

    def c64_st9(b):
        st9(b, rng, m64, tow, iod, 0, 2, 0, 0, 3, 48)

    def c64_st12(b):
        st12(b, rng, m64, tow, iod, 0, 2, 0, 1, 3, 48)

    def a33(b):
        st4(b, rng, m33, tow, iod, 1)
        st5(b, rng, m33, tow, iod, 1)
        st6(b, rng, m33, tow, iod, 1, 0, 1, 12, 17)
        st11(b, rng, m33, tow, iod, 1, 0, 1, 12, 17)
        st12(b, rng, m33, tow, iod, 0, 12, 2, 2, 10, 17)

    def a16(b):  # every signal of the code tables
        st4(b, rng, m16, tow, iod, 1)
        st5(b, rng, m16, tow, iod, 1)
        st6(b, rng, m16, tow, iod, 0, 1, 1, 0)

    build("mask40_st3_6_7_8_12_10", m40, a40)
    build("mask40_st9_11_4_5", m40, b40, ch=1)
    build("mask64_st2_3_6_8_7", m64, a64)
    build("mask64_st11_12_9", m64, b64, ch=1)
    build("mask64_net48_st8", m64, c64_st8)
    build("mask64_net48_st9", m64, c64_st9)
    build("mask64_net48_st12", m64, c64_st12)
    build("mask33_cell_st4_5_6_11_12", m33, a33)
    build("sig14_st4_5_6", m16, a16)

    def e64(b):  # every correction the bank read of network 5 needs
        st2(b, rng, m64, tow, iod, 1)
        st3(b, rng, m64, tow, iod, 1)
        st4(b, rng, m64, tow, iod, 1)
        st5(b, rng, m64, tow, iod, 1)
        st12(b, rng, m64, tow, iod, 0, 5, 3, 3, 2, 22)

    build("mask64_epoch_net5", m64, e64, net=5)


if __name__ == "__main__":
    main()
