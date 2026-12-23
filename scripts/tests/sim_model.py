"""sim_model.py - The models of `mrtk sim`, computed again for its checks.

Written from docs/reference/sim-input.md (builtin models, external series) and
docs/reference/sim-truth.md section 2, not from the sources of the simulator,
so that check_sim_truth.py compares two implementations. Two things are taken
from the sources because no document could replace them: the construction of
the random streams (apps/sim/sim_rng.c) and the coefficients of the Global
Mapping Function, which are read from apps/sim/sim_gmf.c at run time. The
formulas of that function here follow the same IERS software: the licence at the
end of sim_gmf.c applies to them as well.
"""

import bisect
import csv
import hashlib
import math
import re
from datetime import datetime

import numpy as np

RE_WGS84 = 6378137.0
FE_WGS84 = 1.0 / 298.257223563

# Niell (1996): latitudes, average and amplitude of the hydrostatic
# coefficients, wet coefficients, and the height correction
NMF_LAT = [15.0, 30.0, 45.0, 60.0, 75.0]
NMF_AVG = [
    [1.2769934e-3, 1.2683230e-3, 1.2465397e-3, 1.2196049e-3, 1.2045996e-3],
    [2.9153695e-3, 2.9152299e-3, 2.9288445e-3, 2.9022565e-3, 2.9024912e-3],
    [62.610505e-3, 62.837393e-3, 63.721774e-3, 63.824265e-3, 64.258455e-3],
]
NMF_AMP = [
    [0.0, 1.2709626e-5, 2.6523662e-5, 3.4000452e-5, 4.1202191e-5],
    [0.0, 2.1414979e-5, 3.0160779e-5, 7.2562722e-5, 11.723375e-5],
    [0.0, 9.0128400e-5, 4.3497037e-5, 84.795348e-5, 170.37206e-5],
]
NMF_WET = [
    [5.8021897e-4, 5.6794847e-4, 5.8118019e-4, 5.9727542e-4, 6.1641693e-4],
    [1.4275268e-3, 1.5138625e-3, 1.4572752e-3, 1.5007428e-3, 1.7599082e-3],
    [4.3472961e-2, 4.6729510e-2, 4.3908931e-2, 4.4626982e-2, 5.4736038e-2],
]
NMF_HGT = (2.53e-5, 5.49e-3, 1.14e-3)


# --- random streams -------------------------------------------------------------


def stream(seed, comp, station="", sat="", signal="", arc=0):
    """Return the key of a random stream: SHA-256 of the seed and the names."""

    def field(text):
        return bytes([len(text)]) + text.encode()

    msg = field("mrtk sim stream v0") + int(seed).to_bytes(8, "little", signed=True)
    msg += field(comp) + field(station) + field(sat) + field(signal)
    msg += int(arc).to_bytes(8, "little", signed=True)
    digest = hashlib.sha256(msg).digest()
    return int.from_bytes(digest[:8], "little"), int.from_bytes(digest[8:16], "little")


def normal(key, counters, draw):
    """Standard normal numbers of a stream: Threefry-2x64-20 and Box-Muller."""
    mask = (1 << 64) - 1
    ks = [np.uint64(k) for k in (*key, 0x1BD11BDAA9FC1A22 ^ key[0] ^ key[1])]
    x0 = np.asarray(counters, dtype=np.uint64) + ks[0]
    x1 = np.full(len(x0), (draw + key[1]) & mask, dtype=np.uint64)
    for r in range(20):
        rot = np.uint64((16, 42, 12, 31, 16, 32, 24, 21)[r % 8])
        x0 = x0 + x1
        x1 = ((x1 << rot) | (x1 >> (np.uint64(64) - rot))) ^ x0
        if r % 4 == 3:
            j = r // 4 + 1
            x0 = x0 + ks[j % 3]
            x1 = x1 + ks[(j + 1) % 3] + np.uint64(j)
    u0 = (x0 >> np.uint64(11)).astype(float)
    u1 = (x1 >> np.uint64(11)).astype(float)
    return np.sqrt(-2.0 * np.log((u0 + 0.5) / 2.0**53)) * np.cos(2.0 * np.pi * u1 / 2.0**53)


def gauss_markov(key, n, step, par):
    """Two first-order Gauss-Markov processes of deviation 1 (draws 0 and 1), n steps from 0."""
    phi = math.exp(-step / par["tau_s"])
    out = np.empty((2, n))
    for d in range(2):
        w = normal(key, np.arange(n), d) * math.sqrt(1.0 - phi * phi)
        w[0] /= math.sqrt(1.0 - phi * phi)
        x = 0.0
        for k, v in enumerate(w.tolist()):
            x = phi * x + v
            out[d, k] = x
    return out


# --- external series -------------------------------------------------------------


class Series:
    """An external time series with its interpolation (sim-input.md section 2.1)."""

    def __init__(self, path, interp, epochs):
        """Read the file: the columns between `epoch` and the values are the key."""
        self.interp = interp
        self.rec = {}
        with open(path, newline="") as fp:
            rows = csv.reader(fp)
            head = next(rows)
            nkey = sum(c in ("station", "sat", "signal") for c in head)
            for row in rows:
                key = tuple(row[1 : 1 + nkey])
                text = row[0] if "." in row[0] else row[0] + ".000"
                val = np.array([float(v) for v in row[1 + nkey :]])
                self.rec.setdefault(key, []).append((epochs.ms(text), val))

    @staticmethod
    def _gap(t, i):
        """Whether epochs are missing between the records i and i + 1."""
        a = max(0, min(i - 5, len(t) - 11))
        steps = np.diff(t[a : a + 11])
        return t[i + 1] - t[i] > 1.5 * steps.min()

    def eval(self, key, ms):
        """Return the values of a key at an epoch (ms from the period start)."""
        rec = self.rec[key]
        t = [r[0] for r in rec]
        i = bisect.bisect_right(t, ms) - 1
        if i < 0 or ms > t[-1]:
            raise ValueError("no value of {} at {} ms".format(key, ms))
        if t[i] == ms or self.interp == "hold":
            return rec[i][1]
        if self._gap(t, i):
            raise ValueError("{} at {} ms is in a gap".format(key, ms))
        if self.interp == "linear":
            w = (ms - t[i]) / (t[i + 1] - t[i])
            return rec[i][1] * (1.0 - w) + rec[i + 1][1] * w
        # cubic: two records on each side, or the nearest four on this side of a gap or an end
        first = i - 1
        while first < 0 or any(
            first <= j <= i - 1 and self._gap(t, j) for j in range(max(first, 0), i)
        ):
            first += 1
        while first + 3 >= len(t) or any(self._gap(t, j) for j in range(i + 1, first + 3)):
            first -= 1
        # Neville's scheme
        p = [rec[first + j][1].copy() for j in range(4)]
        tn = t[first : first + 4]
        for m in range(1, 4):
            for j in range(4 - m):
                p[j] = ((ms - tn[j + m]) * p[j] + (tn[j] - ms) * p[j + 1]) / (tn[j] - tn[j + m])
        return p[0]


# --- atmosphere --------------------------------------------------------------------


def fraction(sine, a, b, c):
    """Continued fraction of a mapping function, 1 at the zenith."""
    return (1.0 + a / (1.0 + b / (1.0 + c))) / (sine + a / (sine + b / (sine + c)))


class Atmosphere:
    """Troposphere and ionosphere above one station."""

    def __init__(self, start, rr, mapping, gmf_source):
        """Set the period start (ISO 8601), the position (ECEF) and the mapping function."""
        self.start = datetime.fromisoformat(start)
        self.mapping = mapping
        self.gmf_source = gmf_source
        self.zenith = None
        e2 = FE_WGS84 * (2.0 - FE_WGS84)
        p = math.hypot(rr[0], rr[1])
        lat = math.atan2(rr[2], p * (1.0 - e2))
        for _ in range(10):
            nu = RE_WGS84 / math.sqrt(1.0 - e2 * math.sin(lat) ** 2)
            hgt = p * math.cos(lat) + rr[2] * math.sin(lat) - nu * (1.0 - e2 * math.sin(lat) ** 2)
            lat = math.atan2(rr[2], p * (1.0 - e2 * nu / (nu + hgt)))
        self.lat, self.lon, self.hgt = lat, math.atan2(rr[1], rr[0]), hgt
        sp, cp, sl, cl = math.sin(lat), math.cos(lat), math.sin(self.lon), math.cos(self.lon)
        self.enu = np.array([[-sl, cl, 0.0], [-sp * cl, -sp * sl, cp], [cp * cl, cp * sl, sp]])
        if mapping == "GMF":
            self._gmf_coefficients()

    def azel(self, los):
        """Azimuth and elevation (rad) of unit vectors in ECEF."""
        e, n, u = self.enu @ los.T
        return np.arctan2(e, n), np.arcsin(u)

    def saastamoinen(self):
        """Zenith hydrostatic and mean wet delay (m) in the standard atmosphere."""
        h = max(self.hgt, 0.0)
        pres = 1013.25 * (1.0 - 2.2557e-5 * h) ** 5.2568
        temp = 288.16 - 6.5e-3 * h
        vapour = 6.108 * 0.7 * math.exp((17.15 * temp - 4684.0) / (temp - 38.45))
        zhd = 0.0022768 * pres / (1.0 - 0.00266 * math.cos(2.0 * self.lat) - 0.00028 * h / 1e3)
        return zhd, 0.002277 * (1255.0 / temp + 0.05) * vapour

    def _gmf_coefficients(self):
        """Sum the spherical harmonics of the GMF at the station."""
        with open(self.gmf_source, encoding="utf-8") as fp:
            text = fp.read()
        coef = {
            name: [float(v) for v in body.replace("\n", " ").split(",") if v.strip()]
            for name, body in re.findall(
                r"static const double (\w+)\[NCOEF\] = \{(.*?)\};", text, re.S
            )
        }
        t, u = math.sin(self.lat), math.cos(self.lat)
        p = np.zeros((10, 10))
        p[0, 0] = 1.0
        for m in range(1, 10):
            p[m, m] = (2 * m - 1) * u * p[m - 1, m - 1]
        for m in range(9):
            p[m + 1, m] = (2 * m + 1) * t * p[m, m]
            for n in range(m + 2, 10):
                p[n, m] = ((2 * n - 1) * t * p[n - 1, m] - (n + m - 1) * p[n - 2, m]) / (n - m)
        nm = [(n, m) for n in range(10) for m in range(n + 1)]

        def total(kind):
            return 1e-5 * sum(
                p[n, m] * (a * math.cos(m * self.lon) + b * math.sin(m * self.lon))
                for (n, m), a, b in zip(nm, coef["a" + kind], coef["b" + kind], strict=True)
            )

        self.gmf = {k: total(k) for k in ("h_mean", "h_amp", "w_mean", "w_amp")}

    def mapping_functions(self, ms, el):
        """Hydrostatic and wet mapping function at epochs (ms from the period start)."""
        sine = np.sin(el)
        south = self.lat < 0.0
        height = (1.0 / sine - fraction(sine, *NMF_HGT)) * self.hgt / 1e3
        if self.mapping == "GMF":
            # days from 28 January 1980 plus one, as the subroutine counts them
            days = (self.start - datetime(1980, 1, 1)).total_seconds() / 86400.0 + ms / 86400e3
            phase = 2.0 * np.pi * (days + 1.0 - 28.0) / 365.25
            c10, c11 = (0.002, 0.007) if south else (0.001, 0.005)
            season = np.cos(phase + (np.pi if south else 0.0))
            ch = 0.062 + ((season + 1.0) * c11 / 2.0 + c10) * (1.0 - math.cos(self.lat))
            ah = self.gmf["h_mean"] + self.gmf["h_amp"] * np.cos(phase)
            aw = self.gmf["w_mean"] + self.gmf["w_amp"] * np.cos(phase)
            return fraction(sine, ah, 0.0029, ch) + height, fraction(sine, aw, 0.00146, 0.04391)
        doy = (self.start - datetime(self.start.year, 1, 1)).total_seconds() / 86400.0 + 1.0
        year = (doy + ms / 86400e3 - 28.0) / 365.25 + (0.5 if south else 0.0)
        lat = abs(math.degrees(self.lat))
        avg, amp, wet = (
            [np.interp(lat, NMF_LAT, row) for row in tab] for tab in (NMF_AVG, NMF_AMP, NMF_WET)
        )
        abc = [a - b * np.cos(2.0 * np.pi * year) for a, b in zip(avg, amp, strict=True)]
        return fraction(sine, *abc) + height, fraction(sine, *wet)

    def slant(self, ms, az, el, zhd, wet):
        """Slant delay (m) from the ZHD and the rows (zwd, grad_n, grad_e) of the epochs."""
        mh, mw = self.mapping_functions(ms, el)
        grad = (wet[:, 1] * np.cos(az) + wet[:, 2] * np.sin(az)) / np.tan(el)
        return mh * zhd + mw * (wet[:, 0] + grad)

    def stec(self, ms, az, el, par):
        """STEC (TECU) of the builtin single-layer model at epochs (ms from the period start)."""
        sinz = 6378.137 / (6378.137 + 350.0) * np.cos(el)
        psi = np.pi / 2.0 - el - np.arcsin(sinz)
        # the pierce point as a rotation of the station direction by psi towards the azimuth
        up = np.array([math.cos(self.lat), 0.0, math.sin(self.lat)])
        north = np.array([-math.sin(self.lat), 0.0, math.cos(self.lat)])
        east = np.array([0.0, 1.0, 0.0])
        way = np.cos(az)[:, None] * north + np.sin(az)[:, None] * east
        pp = np.cos(psi)[:, None] * up + np.sin(psi)[:, None] * way
        lon = self.lon + np.arctan2(pp[:, 1], pp[:, 0])
        day = self.start.hour + self.start.minute / 60.0
        day += (self.start.second + self.start.microsecond * 1e-6) / 3600.0
        local = day + ms / 3600e3 + np.degrees(lon) / 15.0
        cosine = np.maximum(0.0, np.cos(2.0 * np.pi * (local - 14.0) / 24.0))
        vtec = par["vtec_min_tecu"] + par["vtec_amplitude_tecu"] * cosine
        return vtec / np.sqrt(1.0 - sinz**2)
