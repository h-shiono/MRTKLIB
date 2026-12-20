/* Stand-in BLAS libraries for the LP64 check of mrtklibBlas.cmake: an LP64
 * and an ILP64 idamax_, OpenBLAS-like libraries with and without
 * USE64BITINT or openblas_set_num_threads, and one without idamax_. */
#include <stdint.h>

#ifdef SHIM_ILP64
typedef int64_t shim_int;
#else
typedef int shim_int;
#endif

#ifdef SHIM_NO_IDAMAX
int shim_placeholder(void) { return 0; }
#else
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

#ifdef SHIM_OPENBLAS
static char shim_config[] = SHIM_OPENBLAS;
char* openblas_get_config(void) { return shim_config; }
#ifndef SHIM_NO_THREADS
void openblas_set_num_threads(int num_threads) { (void)num_threads; }
#endif
#endif
