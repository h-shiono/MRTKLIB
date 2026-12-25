// matrix_check.cpp : the matrix operations of MRTKLIB from a C++17 program
//
// Copyright (C) 2026, MRTKLIB Contributors, All rights reserved.
// SPDX-License-Identifier: BSD-2-Clause
//
// Calls solve(), matinv() and matmul() on small systems with exact answers,
// so that whichever backend the library was built with (internal LU,
// Accelerate, OpenBLAS, LAPACK + BLAS) is run and checked, not only linked.
// Matrices are column-major (mrtk_mat.h).
//
//   A = [4 1; 1 3], b = [1; 2]  ->  x = A\b = [1/11; 7/11],
//                                   inv(A) = [3 -1; -1 4] / 11
//   C = [2 1; 0 3], d = [5; 6]  ->  C\d = [1.5; 2]: not symmetric, so a
//                                   row-major reading would give [3; 1/3]
//
// The tolerance, 1e-12, is a few thousand ulps for these well-conditioned
// systems (condition numbers 2.6 and 2.3): any backend meets it, and a
// wrong layout, argument or integer interface does not come near it.
#include <mrtklib/rtklib.h>

#include <cmath>
#include <cstdio>

namespace {

int fails = 0;

void expect(const char* what, const double* got, const double* want, int n) {
    for (int i = 0; i < n; i++) {
        if (!std::isfinite(got[i]) || std::fabs(got[i] - want[i]) > 1e-12) {
            std::printf("FAIL: %s[%d] = %.17g, want %.17g\n", what, i, got[i], want[i]);
            fails++;
            return;
        }
    }
    std::printf("ok: %s\n", what);
}

}  // namespace

int main() {
    const double A[4] = {4.0, 1.0, 1.0, 3.0};
    const double b[2] = {1.0, 2.0};
    const double x_want[2] = {1.0 / 11.0, 7.0 / 11.0};
    const double inv_want[4] = {3.0 / 11.0, -1.0 / 11.0, -1.0 / 11.0, 4.0 / 11.0};

    double x[2] = {0.0, 0.0};
    if (solve("N", A, b, 2, 1, x) != 0) {
        std::printf("FAIL: solve(A, b) returned an error\n");
        fails++;
    }
    expect("solve(A, b)", x, x_want, 2);

    double Ainv[4] = {A[0], A[1], A[2], A[3]};
    if (matinv(Ainv, 2) != 0) {
        std::printf("FAIL: matinv(A) returned an error\n");
        fails++;
    }
    expect("matinv(A)", Ainv, inv_want, 4);

    double Ax[2] = {0.0, 0.0};
    matmul("NN", 2, 1, 2, 1.0, A, x_want, 0.0, Ax);
    expect("matmul(A, x)", Ax, b, 2);

    const double C[4] = {2.0, 0.0, 1.0, 3.0};
    const double d[2] = {5.0, 6.0};
    const double y_want[2] = {1.5, 2.0};
    double y[2] = {0.0, 0.0};
    if (solve("N", C, d, 2, 1, y) != 0) {
        std::printf("FAIL: solve(C, d) returned an error\n");
        fails++;
    }
    expect("solve(C, d)", y, y_want, 2);

    if (fails) {
        std::printf("%d matrix check(s) failed\n", fails);
        return 1;
    }
    std::printf("PASS: matrix operations\n");
    return 0;
}
