/*------------------------------------------------------------------------------
 * sim_gmf.c : Global Mapping Function for the `mrtk sim` observation simulator
 *
 * SPDX-License-Identifier: LicenseRef-IERS-Conventions
 *
 * description : The hydrostatic and wet Global Mapping Function (GMF) of [1].
 *
 *               This file is a derived work of the subroutine GMF of the IERS
 *               Conventions software collection (gmf.f, 2009 August 12), which
 *               was written by J. Boehm and B. E. Stetzler. It is not IERS
 *               Conventions software, and it has been neither distributed by
 *               nor endorsed by the IERS Conventions Center. The licence of the
 *               original is reproduced at the end of this file.
 *
 *               What was taken from the original: the coefficients, the
 *               Legendre functions, the constants and the formulas.
 *               What differs from it:
 *               - translated from Fortran 77 to C, under other names;
 *               - split in two functions: sim_gmf_init() sums the spherical
 *                 harmonics, which depend on the place only, and sim_gmf()
 *                 evaluates the mapping functions for a time and an elevation;
 *               - the argument is the elevation instead of the zenith distance;
 *               - the height is the ellipsoidal height, where the original asks
 *                 for the height above mean sea level (sim-truth.md section 2).
 *
 * references  : [1] J. Boehm, A. Niell, P. Tregoning and H. Schuh, Global
 *                   Mapping Function (GMF): A new empirical mapping function
 *                   based on numerical weather model data, Geophys. Res. Lett.,
 *                   33, L07304, 2006, doi:10.1029/2005GL025546
 *               [2] G. Petit and B. Luzum (eds.), IERS Conventions (2010), IERS
 *                   Technical Note No. 36, 2010
 *               [3] A. E. Niell, Global mapping functions for the atmosphere
 *                   delay at radio wavelengths, J. Geophys. Res., 101(B2), 1996
 *
 *-----------------------------------------------------------------------------*/
#include <math.h>

#include "mrtklib/mrtk_const.h"
#include "sim.h"

#define DEGREE 9 /* degree and order of the spherical harmonics */
#define NCOEF 55 /* (DEGREE + 1) (DEGREE + 2) / 2 */

/* coefficients a of the continued fractions (1E-5): cosine (a..) and sine (b..)
   terms of the hydrostatic (.h) and wet (.w) mean and annual amplitude, by
   degree and then by order */
/* clang-format off */
static const double ah_mean[NCOEF] = {
    1.2517E+02, 8.503E-01, 6.936E-02, -6.760E+00, 1.771E-01, 1.130E-02,
    5.963E-01, 1.808E-02, 2.801E-03, -1.414E-03, -1.212E+00, 9.300E-02,
    3.683E-03, 1.095E-03, 4.671E-05, 3.959E-01, -3.867E-02, 5.413E-03,
    -5.289E-04, 3.229E-04, 2.067E-05, 3.000E-01, 2.031E-02, 5.900E-03,
    4.573E-04, -7.619E-05, 2.327E-06, 3.845E-06, 1.182E-01, 1.158E-02,
    5.445E-03, 6.219E-05, 4.204E-06, -2.093E-06, 1.540E-07, -4.280E-08,
    -4.751E-01, -3.490E-02, 1.758E-03, 4.019E-04, -2.799E-06, -1.287E-06,
    5.468E-07, 7.580E-08, -6.300E-09, -1.160E-01, 8.301E-03, 8.771E-04,
    9.955E-05, -1.718E-06, -2.012E-06, 1.170E-08, 1.790E-08, -1.300E-09,
    1.000E-10,
};
static const double bh_mean[NCOEF] = {
    0.000E+00, 0.000E+00, 3.249E-02, 0.000E+00, 3.324E-02, 1.850E-02,
    0.000E+00, -1.115E-01, 2.519E-02, 4.923E-03, 0.000E+00, 2.737E-02,
    1.595E-02, -7.332E-04, 1.933E-04, 0.000E+00, -4.796E-02, 6.381E-03,
    -1.599E-04, -3.685E-04, 1.815E-05, 0.000E+00, 7.033E-02, 2.426E-03,
    -1.111E-03, -1.357E-04, -7.828E-06, 2.547E-06, 0.000E+00, 5.779E-03,
    3.133E-03, -5.312E-04, -2.028E-05, 2.323E-07, -9.100E-08, -1.650E-08,
    0.000E+00, 3.688E-02, -8.638E-04, -8.514E-05, -2.828E-05, 5.403E-07,
    4.390E-07, 1.350E-08, 1.800E-09, 0.000E+00, -2.736E-02, -2.977E-04,
    8.113E-05, 2.329E-07, 8.451E-07, 4.490E-08, -8.100E-09, -1.500E-09,
    2.000E-10,
};
static const double ah_amp[NCOEF] = {
    -2.738E-01, -2.837E+00, 1.298E-02, -3.588E-01, 2.413E-02, 3.427E-02,
    -7.624E-01, 7.272E-02, 2.160E-02, -3.385E-03, 4.424E-01, 3.722E-02,
    2.195E-02, -1.503E-03, 2.426E-04, 3.013E-01, 5.762E-02, 1.019E-02,
    -4.476E-04, 6.790E-05, 3.227E-05, 3.123E-01, -3.535E-02, 4.840E-03,
    3.025E-06, -4.363E-05, 2.854E-07, -1.286E-06, -6.725E-01, -3.730E-02,
    8.964E-04, 1.399E-04, -3.990E-06, 7.431E-06, -2.796E-07, -1.601E-07,
    4.068E-02, -1.352E-02, 7.282E-04, 9.594E-05, 2.070E-06, -9.620E-08,
    -2.742E-07, -6.370E-08, -6.300E-09, 8.625E-02, -5.971E-03, 4.705E-04,
    2.335E-05, 4.226E-06, 2.475E-07, -8.850E-08, -3.600E-08, -2.900E-09,
    0.000E+00,
};
static const double bh_amp[NCOEF] = {
    0.000E+00, 0.000E+00, -1.136E-01, 0.000E+00, -1.868E-01, -1.399E-02,
    0.000E+00, -1.043E-01, 1.175E-02, -2.240E-03, 0.000E+00, -3.222E-02,
    1.333E-02, -2.647E-03, -2.316E-05, 0.000E+00, 5.339E-02, 1.107E-02,
    -3.116E-03, -1.079E-04, -1.299E-05, 0.000E+00, 4.861E-03, 8.891E-03,
    -6.448E-04, -1.279E-05, 6.358E-06, -1.417E-07, 0.000E+00, 3.041E-02,
    1.150E-03, -8.743E-04, -2.781E-05, 6.367E-07, -1.140E-08, -4.200E-08,
    0.000E+00, -2.982E-02, -3.000E-03, 1.394E-05, -3.290E-05, -1.705E-07,
    7.440E-08, 2.720E-08, -6.600E-09, 0.000E+00, 1.236E-02, -9.981E-04,
    -3.792E-05, -1.355E-05, 1.162E-06, -1.789E-07, 1.470E-08, -2.400E-09,
    -4.000E-10,
};
static const double aw_mean[NCOEF] = {
    5.640E+01, 1.555E+00, -1.011E+00, -3.975E+00, 3.171E-02, 1.065E-01,
    6.175E-01, 1.376E-01, 4.229E-02, 3.028E-03, 1.688E+00, -1.692E-01,
    5.478E-02, 2.473E-02, 6.059E-04, 2.278E+00, 6.614E-03, -3.505E-04,
    -6.697E-03, 8.402E-04, 7.033E-04, -3.236E+00, 2.184E-01, -4.611E-02,
    -1.613E-02, -1.604E-03, 5.420E-05, 7.922E-05, -2.711E-01, -4.406E-01,
    -3.376E-02, -2.801E-03, -4.090E-04, -2.056E-05, 6.894E-06, 2.317E-06,
    1.941E+00, -2.562E-01, 1.598E-02, 5.449E-03, 3.544E-04, 1.148E-05,
    7.503E-06, -5.667E-07, -3.660E-08, 8.683E-01, -5.931E-02, -1.864E-03,
    -1.277E-04, 2.029E-04, 1.269E-05, 1.629E-06, 9.660E-08, -1.015E-07,
    -5.000E-10,
};
static const double bw_mean[NCOEF] = {
    0.000E+00, 0.000E+00, 2.592E-01, 0.000E+00, 2.974E-02, -5.471E-01,
    0.000E+00, -5.926E-01, -1.030E-01, -1.567E-02, 0.000E+00, 1.710E-01,
    9.025E-02, 2.689E-02, 2.243E-03, 0.000E+00, 3.439E-01, 2.402E-02,
    5.410E-03, 1.601E-03, 9.669E-05, 0.000E+00, 9.502E-02, -3.063E-02,
    -1.055E-03, -1.067E-04, -1.130E-04, 2.124E-05, 0.000E+00, -3.129E-01,
    8.463E-03, 2.253E-04, 7.413E-05, -9.376E-05, -1.606E-06, 2.060E-06,
    0.000E+00, 2.739E-01, 1.167E-03, -2.246E-05, -1.287E-04, -2.438E-05,
    -7.561E-07, 1.158E-06, 4.950E-08, 0.000E+00, -1.344E-01, 5.342E-03,
    3.775E-04, -6.756E-05, -1.686E-06, -1.184E-06, 2.768E-07, 2.730E-08,
    5.700E-09,
};
static const double aw_amp[NCOEF] = {
    1.023E-01, -2.695E+00, 3.417E-01, -1.405E-01, 3.175E-01, 2.116E-01,
    3.536E+00, -1.505E-01, -1.660E-02, 2.967E-02, 3.819E-01, -1.695E-01,
    -7.444E-02, 7.409E-03, -6.262E-03, -1.836E+00, -1.759E-02, -6.256E-02,
    -2.371E-03, 7.947E-04, 1.501E-04, -8.603E-01, -1.360E-01, -3.629E-02,
    -3.706E-03, -2.976E-04, 1.857E-05, 3.021E-05, 2.248E+00, -1.178E-01,
    1.255E-02, 1.134E-03, -2.161E-04, -5.817E-06, 8.836E-07, -1.769E-07,
    7.313E-01, -1.188E-01, 1.145E-02, 1.011E-03, 1.083E-04, 2.570E-06,
    -2.140E-06, -5.710E-08, 2.000E-08, -1.632E+00, -6.948E-03, -3.893E-03,
    8.592E-04, 7.577E-05, 4.539E-06, -3.852E-07, -2.213E-07, -1.370E-08,
    5.800E-09,
};
static const double bw_amp[NCOEF] = {
    0.000E+00, 0.000E+00, -8.865E-02, 0.000E+00, -4.309E-01, 6.340E-02,
    0.000E+00, 1.162E-01, 6.176E-02, -4.234E-03, 0.000E+00, 2.530E-01,
    4.017E-02, -6.204E-03, 4.977E-03, 0.000E+00, -1.737E-01, -5.638E-03,
    1.488E-04, 4.857E-04, -1.809E-04, 0.000E+00, -1.514E-01, -1.685E-02,
    5.333E-03, -7.611E-05, 2.394E-05, 8.195E-06, 0.000E+00, 9.326E-02,
    -1.275E-02, -3.071E-04, 5.374E-05, -3.391E-05, -7.436E-06, 6.747E-07,
    0.000E+00, -8.637E-02, -3.807E-03, -6.833E-04, -3.861E-05, -2.268E-05,
    1.454E-06, 3.860E-07, -1.068E-07, 0.000E+00, -2.658E-02, -1.947E-03,
    7.131E-04, -3.506E-05, 1.885E-07, 5.792E-07, 3.990E-08, 2.000E-08,
    -5.700E-09,
};
/* clang-format on */

/* Legendre functions P(n,m) of sin(lat), not normalized ------------------------*/
static void legendre(double t, double p[DEGREE + 1][DEGREE + 1]) {
    double fac[2 * DEGREE + 2], sum;
    int n, m, k;

    fac[0] = 1.0;
    for (n = 1; n < 2 * DEGREE + 2; n++) {
        fac[n] = fac[n - 1] * n;
    }
    for (n = 0; n <= DEGREE; n++) {
        for (m = 0; m <= n; m++) {
            sum = 0.0;
            for (k = 0; k <= (n - m) / 2; k++) {
                sum += (k % 2 ? -1.0 : 1.0) * fac[2 * n - 2 * k] / fac[k] / fac[n - k] / fac[n - m - 2 * k] *
                       pow(t, n - m - 2 * k);
            }
            p[n][m] = pow(0.5, n) * sqrt(pow(1.0 - t * t, m)) * sum;
        }
    }
}
/* continued fraction, 1 at the zenith --------------------------------------------*/
static double fraction(double sine, double a, double b, double c) {
    return (1.0 + a / (1.0 + b / (1.0 + c))) / (sine + a / (sine + b / (sine + c)));
}
void sim_gmf_init(const double* pos, sim_gmf_t* gmf) {
    double p[DEGREE + 1][DEGREE + 1], cosm, sinm;
    int n, m, i = 0;

    gmf->lat = pos[0];
    gmf->hgt = pos[2];
    gmf->ahm = gmf->aha = gmf->awm = gmf->awa = 0.0;

    legendre(sin(pos[0]), p);
    for (n = 0; n <= DEGREE; n++) {
        for (m = 0; m <= n; m++, i++) {
            cosm = p[n][m] * cos(m * pos[1]);
            sinm = p[n][m] * sin(m * pos[1]);
            gmf->ahm += (ah_mean[i] * cosm + bh_mean[i] * sinm) * 1E-5;
            gmf->aha += (ah_amp[i] * cosm + bh_amp[i] * sinm) * 1E-5;
            gmf->awm += (aw_mean[i] * cosm + bw_mean[i] * sinm) * 1E-5;
            gmf->awa += (aw_amp[i] * cosm + bw_amp[i] * sinm) * 1E-5;
        }
    }
}
double sim_gmf(const sim_gmf_t* gmf, double mjd, double el, double* mapw) {
    double sine = sin(el);
    int south = gmf->lat < 0.0;
    double phase, annual, ch, maph;

    /* the reference day is 28 January 1980, as in [3] */
    phase = 2.0 * PI * (mjd - 44239.0 + 1.0 - 28.0) / 365.25;
    annual = cos(phase);

    ch = 0.062 + ((cos(phase + (south ? PI : 0.0)) + 1.0) * (south ? 0.007 : 0.005) / 2.0 + (south ? 0.002 : 0.001)) *
                     (1.0 - cos(gmf->lat));
    maph = fraction(sine, gmf->ahm + gmf->aha * annual, 0.0029, ch);

    /* height correction of [3] */
    maph += (1.0 / sine - fraction(sine, 2.53E-5, 5.49E-3, 1.14E-3)) * gmf->hgt / 1E3;

    *mapw = fraction(sine, gmf->awm + gmf->awa * annual, 0.00146, 0.04391);
    return maph;
}

/* clang-format off */
/*------------------------------------------------------------------------------
 * Licence of the original software, reproduced from gmf.f.
 *
 *  Copyright (C) 2008
 *  IERS Conventions Center
 *
 *  ==================================
 *  IERS Conventions Software License
 *  ==================================
 *
 *  NOTICE TO USER:
 *
 *  BY USING THIS SOFTWARE YOU ACCEPT THE FOLLOWING TERMS AND CONDITIONS
 *  WHICH APPLY TO ITS USE.
 *
 *  1. The Software is provided by the IERS Conventions Center ("the
 *     Center").
 *
 *  2. Permission is granted to anyone to use the Software for any
 *     purpose, including commercial applications, free of charge,
 *     subject to the conditions and restrictions listed below.
 *
 *  3. You (the user) may adapt the Software and its algorithms for your
 *     own purposes and you may distribute the resulting "derived work"
 *     to others, provided that the derived work complies with the
 *     following requirements:
 *
 *     a) Your work shall be clearly identified so that it cannot be
 *        mistaken for IERS Conventions software and that it has been
 *        neither distributed by nor endorsed by the Center.
 *
 *     b) Your work (including source code) must contain descriptions of
 *        how the derived work is based upon and/or differs from the
 *        original Software.
 *
 *     c) The name(s) of all modified routine(s) that you distribute
 *        shall be changed.
 *
 *     d) The origin of the IERS Conventions components of your derived
 *        work must not be misrepresented; you must not claim that you
 *        wrote the original Software.
 *
 *     e) The source code must be included for all routine(s) that you
 *        distribute.  This notice must be reproduced intact in any
 *        source distribution.
 *
 *  4. In any published work produced by the user and which includes
 *     results achieved by using the Software, you shall acknowledge
 *     that the Software was used in obtaining those results.
 *
 *  5. The Software is provided to the user "as is" and the Center makes
 *     no warranty as to its use or performance.   The Center does not
 *     and cannot warrant the performance or results which the user may
 *     obtain by using the Software.  The Center makes no warranties,
 *     express or implied, as to non-infringement of third party rights,
 *     merchantability, or fitness for any particular purpose.  In no
 *     event will the Center be liable to the user for any consequential,
 *     incidental, or special damages, including any lost profits or lost
 *     savings, even if a Center representative has been advised of such
 *     damages, or for any claim by any third party.
 *
 *  Correspondence concerning IERS Conventions software should be
 *  addressed as follows:
 *
 *                     Gerard Petit
 *     Internet email: gpetit[at]bipm.org
 *     Postal address: IERS Conventions Center
 *                     Time, frequency and gravimetry section, BIPM
 *                     Pavillon de Breteuil
 *                     92312 Sevres  FRANCE
 *
 *     or
 *
 *                     Brian Luzum
 *     Internet email: brian.luzum[at]usno.navy.mil
 *     Postal address: IERS Conventions Center
 *                     Earth Orientation Department
 *                     3450 Massachusetts Ave, NW
 *                     Washington, DC 20392
 *-----------------------------------------------------------------------------*/
/* clang-format on */
