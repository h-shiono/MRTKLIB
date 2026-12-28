/* Stand-in BLAS/LAPACK libraries for the LP64 check of mrtklibBlas.cmake: an
 * LP64 and an ILP64 idamax_ and dgetrf_, OpenBLAS-like libraries with and
 * without USE64BITINT or openblas_set_num_threads, libraries without
 * idamax_ or without dgetrf_, and a LAPACK alone whose dgetrf_ is ILP64
 * where the BLAS beside it is LP64. */
#include <stdint.h>

#ifdef SHIM_ILP64
typedef int64_t shim_int;
#else
typedef int shim_int;
#endif

#if defined(SHIM_ILP64) || defined(SHIM_LAPACK_ILP64)
typedef int64_t shim_lapack_int;
#else
typedef int shim_lapack_int;
#endif

int shim_placeholder(void) { return 0; }

#ifndef SHIM_NO_IDAMAX
shim_int idamax_(const shim_int* n, const double* x, const shim_int* incx) {
    shim_int i, best = 0;
    double max = -1.0;
    if (*n <= 0 || *incx <= 0) return 0;
    for (i = 0; i < *n; i++) {
        double v = x[i * *incx];
        if (v < 0.0) v = -v;
        if (v > max) {
            max = v;
            best = i + 1;
        }
    }
    return best;
}
#endif

#ifndef SHIM_NO_DGETRF
#ifdef __ELF__
/* As a reference LAPACK does, report an invalid argument through xerbla_,
 * here the one the test program defines (ELF resolves it there). */
void xerbla_(const char* name, const shim_lapack_int* info, int len);
#endif
/* Only the argument checks of dgetrf_ and the factorization of a 2x2 matrix
 * with partial pivoting: what the test program calls. */
void dgetrf_(const shim_lapack_int* m, const shim_lapack_int* n, double* a, const shim_lapack_int* lda,
             shim_lapack_int* ipiv, shim_lapack_int* info) {
    *info = 0;
    if (*m < 0) {
        *info = -1;
    } else if (*n < 0) {
        *info = -2;
    } else if (*lda < (*m > 1 ? *m : 1)) {
        *info = -4;
    }
    if (*info != 0) {
#ifdef __ELF__
        shim_lapack_int arg = -*info;
        xerbla_("DGETRF", &arg, 6);
#endif
        return;
    }
    if (*m == 2 && *n == 2) {
        double a0 = a[0] < 0.0 ? -a[0] : a[0];
        double a1 = a[1] < 0.0 ? -a[1] : a[1];
        shim_lapack_int p = a1 > a0 ? 1 : 0;
        if (p) {
            double t = a[0];
            a[0] = a[1];
            a[1] = t;
            t = a[*lda];
            a[*lda] = a[*lda + 1];
            a[*lda + 1] = t;
        }
        ipiv[0] = p + 1;
        ipiv[1] = 2;
        a[1] /= a[0];
        a[*lda + 1] -= a[1] * a[*lda];
    }
}
#endif

#ifdef SHIM_OPENBLAS
static char shim_config[] = SHIM_OPENBLAS;
char* openblas_get_config(void) { return shim_config; }
#ifndef SHIM_NO_THREADS
void openblas_set_num_threads(int num_threads) { (void)num_threads; }
#endif
#endif
