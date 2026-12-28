/*------------------------------------------------------------------------------
 * rtklib unit test driver : matrix and vector functions
 *-----------------------------------------------------------------------------*/
#include <assert.h>
#include <stdio.h>

#include "mrtklib/rtklib.h"

void dbout1(double* x, double* y, double* P, double* H, double* R, int n, int m) {
    printf("x=[\n");
    matprint(x, n, 1, 8, 4);
    printf("];\n");
    printf("y=[\n");
    matprint(y, m, 1, 8, 4);
    printf("];\n");
    printf("P=[\n");
    matprint(P, n, n, 8, 4);
    printf("];\n");
    printf("H=[\n");
    matprint(H, m, n, 8, 4);
    printf("];\n");
    printf("R=[\n");
    matprint(R, m, m, 8, 4);
    printf("];\n");
}
void dbout2(double* x, double* P, int n) {
    printf("xu=[\n");
    matprint(x, n, 1, 8, 4);
    printf("];\n");
    printf("Pu=[\n");
    matprint(P, n, n, 8, 4);
    printf("];\n");
    printf("K=P*H'/(H*P*H'+R);\n");

    printf("xd=x+K*y;\n");
    printf("Pd=P-K*H*P\n");
    printf("xu-xd,Pu-Pd\n");
}
/* mat(),imat(),zeros(),eye()  */
void utest1(void) {
    int i, j, n = 100, m = 200, *b;
    double* a;
    a = mat(0, 0);
    assert(a == NULL);
    a = mat(0, 1);
    assert(a == NULL);
    a = mat(1, 0);
    assert(a == NULL);
    a = mat(1, 1);
    assert(a != NULL);
    free(a);
    /*  a=mat(1000000,1000000); assert(a==NULL); */
    a = zeros(0, m);
    assert(a == NULL);
    a = zeros(n, 0);
    assert(a == NULL);
    a = zeros(n, m);
    assert(a != NULL);
    for (i = 0; i < n; i++)
        for (j = 0; j < m; j++) assert(a[i + j * n] == 0.0);
    free(a);
    /*  a=zeros(10000000,1000000); assert(a==NULL); */
    a = eye(0);
    assert(a == NULL);
    a = eye(n);
    assert(a != NULL);
    for (i = 0; i < n; i++)
        for (j = 0; j < n; j++) assert(a[i + j * n] == (i == j ? 1.0 : 0.0));
    free(a);
    /*  a=eye(1000000); assert(a==NULL); */
    b = imat(0, m);
    assert(b == NULL);
    b = imat(n, 0);
    assert(b == NULL);
    b = imat(n, m);
    assert(b != NULL);
    free(b);
    /*
        a=imat(1000000,1000000); assert(a==NULL);
    */
    printf("%s utest1 : OK\n", __FILE__);
}
/* dot() */
void utest2(void) {
    int i;
    double a[] = {1.0, 2.0, 3.0, 4.0, 5.0, 6.0};
    double b[] = {7.0, 8.0, 9.0, 1.4, 1.6, 7.8};
    double c, d;
    for (i = 0, d = 0.0; i < 6; i++) d += a[i] * b[i];
    c = dot(a, b, 0);
    assert(c == 0.0);
    c = dot(a, b, 6);
    assert(fabs(c - d) < 1E-14);
    for (i = 0, d = 0.0; i < 6; i++) d += a[i] * a[i];
    d = sqrt(d);
    c = norm(a, 6);
    assert(fabs(c - d) < 1E-14);
    for (i = 0, d = 0.0; i < 6; i++) d += b[i] * b[i];
    d = sqrt(d);
    c = norm(b, 6);
    assert(fabs(c - d) < 1E-14);

    printf("%s utest2 : OK\n", __FILE__);
}
static double A[] = {0.935469699107605,  0.893649530913534, 0.916904439913408,
                     0.0578913047842686, 0.410270206990945, 0.352868132217};
static double B[] = {0.813166497303758, 0.13889088195695, 0.00986130066092356, 0.202765218560273};
static double AB[] = {0.769505165266963, 0.311129254005026, 0.74616685532878,
                      0.139088009397138, 0.337097725912365, 0.128532174841568};
static double ABT[] = {0.884812390066127,  0.190425990414052, 0.753636546145776,
                       0.0207802134266434, 0.382628153265035, 0.0755951818152924};
static double invB[] = {1.24006142464565, -0.849421938204008, -0.0603092514252338, 4.97312316323555};
/* matmul() */
void utest3(void) {
    int i, j;
    double C[6];
    matmul("TT", 3, 2, 2, 1.0, A, B, 0.0, C);
    for (i = 0; i < 3; i++)
        for (j = 0; j < 2; j++) assert(fabs(C[i + j * 3] - AB[j + i * 2]) < 1E-9);

    matmul("NN", 2, 3, 2, 1.0, B, A, 0.0, C);
    for (i = 0; i < 2; i++)
        for (j = 0; j < 3; j++) assert(fabs(C[i + j * 2] - AB[i + j * 2]) < 1E-9);

    matmul("TN", 3, 2, 2, 1.0, A, B, 0.0, C);
    for (i = 0; i < 3; i++)
        for (j = 0; j < 2; j++) assert(fabs(C[i + j * 3] - ABT[j + i * 2]) < 1E-9);

    matmul("TN", 2, 3, 2, 1.0, B, A, 0.0, C);
    for (i = 0; i < 2; i++)
        for (j = 0; j < 3; j++) assert(fabs(C[i + j * 2] - ABT[i + j * 2]) < 1E-9);

    printf("%s utest3 : OK\n", __FILE__);
}
/* matinv() */
void utest4(void) {
    int i, j;
    double C[4];
    memcpy(C, B, sizeof(double) * 4);
    matinv(B, 2);
    for (i = 0; i < 2; i++)
        for (j = 0; j < 2; j++) assert(fabs(B[i + j * 2] - invB[i + j * 2]) < 1E-9);
    matinv(B, 2);
    for (i = 0; i < 2; i++)
        for (j = 0; j < 2; j++) assert(fabs(B[i + j * 2] - C[i + j * 2]) < 1E-9);

    printf("%s utest4 : OK\n", __FILE__);
}
static double H[] = {0.123, 0.345, 0.567, 0.890, -0.135, 0.791, 1.020, 2.489, 0.111, 0.321, -1.002, 5.678};
static double y[] = {0.3456, 1.5678, 0.1047, 0.1047};
static double xs[] = {1.77586016656388, -0.64484683008484, -0.18684144028875};
static double Qs[] = {1.41343666098904, -0.56122396983116, -0.20536436422033, -0.56122396983117, 0.37710272892140,
                      0.10628198948746, -0.20536436422033, 0.10628198948746,  0.06392702788446};
/* lsq() */
void utest5(void) {
    int i;
    double x[3], Q[9];
    lsq(H, y, 3, 4, x, Q);
    for (i = 0; i < 3; i++) assert(fabs(x[i] - xs[i]) < 1E-9);
    for (i = 0; i < 9; i++) assert(fabs(Q[i] - Qs[i]) < 1E-9);

    printf("%s utest5 : OK\n", __FILE__);
}
/* matcpy() */
void utest6(void) {
    double *a = mat(100, 200), *b = zeros(100, 200), c = 0.0;
    int i, j;
    for (i = 0; i < 100; i++) {
        for (j = 0; j < 200; j++) {
            a[i + j * 100] = (c += 1.0);
        }
    }
    matcpy(b, a, 100, 200);
    for (i = 0, c = 0.0; i < 100; i++) {
        for (j = 0; j < 200; j++) {
            assert(a[i + j * 100] == b[i + j * 100]);
        }
    }
    free(a);
    free(b);
}
/* Failed update must not scatter an uninitialized posterior covariance. */
void utest7(void) {
    const double x0[] = {2.0, 0.0}, P0[] = {4.0, 0.5, 0.5, 9.0};
    const double H0[] = {0.0, 0.0}, H1[] = {1.0, 0.0}, v = 2.0, R0 = 0.0, R1 = 1.0;
    double x[2], P[4];
    int info;

    memcpy(x, x0, sizeof x);
    memcpy(P, P0, sizeof P);
    info = filter(x, P, H0, &v, &R0, 2, 1);
    assert(info != 0);
    assert(memcmp(x, x0, sizeof x) == 0);
    assert(memcmp(P, P0, sizeof P) == 0);

    info = filter(x, P, H1, &v, &R1, 2, 1);
    assert(info == 0);
    assert(fabs(x[0] - 3.6) <= 1E-14);
    assert(fabs(P[0] - 0.8) <= 1E-14);
    assert(x[1] == x0[1]);
    assert(P[1] == P0[1]);
    assert(P[2] == P0[2]);
    assert(P[3] == P0[3]);
    printf("%s utest7 : OK\n", __FILE__);
}
/* Near-noiseless measurement: (I-K*H')*P rounds the variance to 0, Joseph keeps R. */
void utest8(void) {
    double x = 1.0, P = 1.0;
    const double H = 1.0, v = 0.0, R = 1E-20;
    int info;

    info = filter(&x, &P, &H, &v, &R, 1, 1);
    assert(info == 0);
    assert(x == 1.0);
    assert(fabs(P - R) <= 1E-6 * R);
    printf("%s utest8 : OK\n", __FILE__);
}
/* Correlated P, non-diagonal R, 3 active states + 1 inactive (x=0), m=2.
 * Expected values from exact rational arithmetic of P-P*H*(H'*P*H+R)^-1*H'*P. */
void utest9(void) {
    double x[] = {1.0, -2.0, 3.0, 0.0};
    double P[] = {4.0, 1.0, 0.5, 0.3, 1.0, 9.0, -2.0, 0.2, 0.5, -2.0, 16.0, -0.1, 0.3, 0.2, -0.1, 2.0};
    const double H[] = {1.0, 2.0, -1.0, 0.5, 0.0, -1.0, 3.0, -1.0};
    const double v[] = {0.5, -0.75}, R[] = {0.25, 0.1, 0.1, 0.5};
    const double xs[] = {1.0253301979166991, -1.8656594166632992, 2.7949907937287524};
    const double Ps[] = {2.8685378659065406,   -1.6720619457197832, -0.53454760787190592,
                         -1.6720619457197832,  1.1055576451425393,  0.4070487813217864,
                         -0.53454760787190592, 0.4070487813217864,  0.20347361887798504};
    double P0[16];
    int i, j;

    memcpy(P0, P, sizeof P);
    assert(filter(x, P, H, v, R, 4, 2) == 0);
    for (i = 0; i < 3; i++) {
        assert(fabs(x[i] - xs[i]) < 1E-12);
        for (j = 0; j < 3; j++) assert(fabs(P[i + j * 4] - Ps[i + j * 3]) < 1E-12);
    }
    assert(x[3] == 0.0);
    for (i = 0; i < 4; i++) assert(P[i + 3 * 4] == P0[i + 3 * 4] && P[3 + i * 4] == P0[3 + i * 4]);
    printf("%s utest9 : OK\n", __FILE__);
}
static void ref_matmul(const char* tr, int n, int k, int m, double alpha, const double* a, const double* b, double beta,
                       double* c) {
    int i, j, x;
    int f = (tr[0] == 'N' ? 0 : 1) + (tr[1] == 'N' ? 0 : 2);
    for (i = 0; i < n; i++) {
        for (j = 0; j < k; j++) {
            double d = 0.0;
            for (x = 0; x < m; x++) {
                double av = (f & 1) ? a[x + i * m] : a[i + x * n];
                double bv = (f & 2) ? b[j + x * k] : b[x + j * m];
                d += av * bv;
            }
            c[i + j * n] = (beta == 0.0) ? alpha * d : alpha * d + beta * c[i + j * n];
        }
    }
}
static void check_matmul_case(const char* tr, int n, int k, int m, double alpha, double beta) {
    double *a = mat(n, m), *b = mat(m, k), *c = mat(n, k), *ref = mat(n, k);
    int i, sz = n * k;
    assert(a && b && c && ref);
    for (i = 0; i < n * m; i++) a[i] = sin(0.37 * (i + 1) + 0.11);
    for (i = 0; i < m * k; i++) b[i] = cos(0.29 * (i + 1) - 0.17);
    for (i = 0; i < sz; i++) c[i] = ref[i] = sin(0.53 * (i + 1) + 0.23);
    matmul(tr, n, k, m, alpha, a, b, beta, c);
    ref_matmul(tr, n, k, m, alpha, a, b, beta, ref);
    for (i = 0; i < sz; i++) assert(fabs(c[i] - ref[i]) < 1E-12);
    free(a);
    free(b);
    free(c);
    free(ref);
}
/* Blocked matmul across all transpose flags, block remainders, nonzero beta, and TN/TT heap fallback. */
void utest10(void) {
    const char* trs[] = {"NN", "NT", "TN", "TT"};
    const int dims[][3] = {{4, 4, 4}, {5, 7, 6}, {6, 5, 3}, {5, 3, 6}, {33, 5, 35}};
    size_t t, d;
    for (t = 0; t < 4; t++) {
        for (d = 0; d < sizeof(dims) / sizeof(dims[0]); d++) {
            check_matmul_case(trs[t], dims[d][0], dims[d][1], dims[d][2], 1.25, 0.0);
            check_matmul_case(trs[t], dims[d][0], dims[d][1], dims[d][2], -0.75, 0.5);
        }
    }
    printf("%s utest10 : OK\n", __FILE__);
}
static void make_diag_dom(double* a, int n) {
    int i, j;
    for (j = 0; j < n; j++) {
        for (i = 0; i < n; i++) {
            a[i + j * n] = (i == j) ? (double)n + 1.0 : 0.25 * sin(0.31 * (i + 1) + 0.19 * (j + 1));
        }
    }
}
/* Cyclic row-shifted diagonally dominant matrix with zero diagonal entries:
 * forces row swaps in ludcmp_buf() and lubksb_x4() for n >= 5. */
static void make_pivoting_mat(double* a, int n) {
    int i, j;
    for (j = 0; j < n; j++) {
        for (i = 0; i < n; i++) {
            int src = (i + 1) % n;
            if (i == j) {
                a[i + j * n] = 0.0;
            } else if (src == j) {
                a[i + j * n] = (double)n + 1.0;
            } else {
                a[i + j * n] = 0.25 * sin(0.31 * (src + 1) + 0.19 * (j + 1));
            }
        }
    }
}
/* matinv (lubksb_x4), pivoting, solve, lsq, filter, and smoother across block and stack/heap boundaries. */
void utest11(void) {
    const int inv_sizes[] = {4, 5, 32, 35};
    const int piv_sizes[] = {5, 9, 35};
    size_t s;
    for (s = 0; s < sizeof(inv_sizes) / sizeof(inv_sizes[0]); s++) {
        int n = inv_sizes[s], i, j;
        double *a = mat(n, n), *inv = mat(n, n), *prod = mat(n, n);
        assert(a && inv && prod);
        make_diag_dom(a, n);
        matcpy(inv, a, n, n);
        assert(matinv(inv, n) == 0);
        matmul("NN", n, n, n, 1.0, a, inv, 0.0, prod);
        for (j = 0; j < n; j++) {
            for (i = 0; i < n; i++) assert(fabs(prod[i + j * n] - (i == j ? 1.0 : 0.0)) < 1E-12);
        }
        /* Singular error path (stack for n=5, heap for n=35). */
        if (n == 5 || n == 35) {
            for (j = 0; j < n; j++) a[j * n] = 0.0;
            assert(matinv(a, n) != 0);
        }
        free(a);
        free(inv);
        free(prod);
    }
    /* Matrices with zero diagonal force row swaps in ludcmp_buf() and lubksb_x4(). */
    for (s = 0; s < sizeof(piv_sizes) / sizeof(piv_sizes[0]); s++) {
        int n = piv_sizes[s], i, j;
        double *a = mat(n, n), *inv = mat(n, n), *prod = mat(n, n);
        double *b = mat(n, 1), *x = mat(n, 1), *ax = mat(n, 1);
        assert(a && inv && prod && b && x && ax);
        make_pivoting_mat(a, n);
        matcpy(inv, a, n, n);
        assert(matinv(inv, n) == 0);
        matmul("NN", n, n, n, 1.0, a, inv, 0.0, prod);
        for (j = 0; j < n; j++) {
            for (i = 0; i < n; i++) assert(fabs(prod[i + j * n] - (i == j ? 1.0 : 0.0)) < 1E-12);
        }
        for (i = 0; i < n; i++) b[i] = cos(0.37 * (i + 1));
        assert(solve("N", a, b, n, 1, x) == 0);
        matmul("NN", n, 1, n, 1.0, a, x, 0.0, ax);
        for (i = 0; i < n; i++) assert(fabs(ax[i] - b[i]) < 1E-12);
        assert(solve("T", a, b, n, 1, x) == 0);
        matmul("TN", n, 1, n, 1.0, a, x, 0.0, ax);
        for (i = 0; i < n; i++) assert(fabs(ax[i] - b[i]) < 1E-12);
        free(a);
        free(inv);
        free(prod);
        free(b);
        free(x);
        free(ax);
    }
    /* solve() and lsq() past MRTK_MAT_STACK_N (32), plus n=35 filter() and smoother(). */
    {
        const int n = 35, m = 40;
        double *a = mat(n, n), *b = mat(n, 1), *x = mat(n, 1), *ax = mat(n, 1);
        double *al = mat(n, m), *yl = mat(m, 1), *xl = mat(n, 1), *ql = mat(n, n);
        double *aat = mat(n, n), *ay = mat(n, 1), *lhs = mat(n, n);
        double *xf = mat(n, 1), *Pf = zeros(n, n), *H_ = zeros(n, 4), *v_ = mat(4, 1), *R_ = zeros(4, 4);
        double x4[4], P4[16];
        double *xs_ = mat(n, 1), *Qs_ = mat(n, n);
        int i, j;

        assert(a && b && x && ax && al && yl && xl && ql && aat && ay && lhs);
        assert(xf && Pf && H_ && v_ && R_ && xs_ && Qs_);

        make_diag_dom(a, n);
        for (i = 0; i < n; i++) b[i] = sin(0.41 * (i + 1));
        assert(solve("N", a, b, n, 1, x) == 0);
        matmul("NN", n, 1, n, 1.0, a, x, 0.0, ax);
        for (i = 0; i < n; i++) assert(fabs(ax[i] - b[i]) < 1E-12);

        for (j = 0; j < m; j++) {
            for (i = 0; i < n; i++) al[i + j * n] = (i == j ? 2.0 : 0.1 * cos(0.17 * (i + 1) + 0.23 * (j + 1)));
            yl[j] = sin(0.13 * (j + 1));
        }
        assert(lsq(al, yl, n, m, xl, ql) == 0);
        matmul("NT", n, n, m, 1.0, al, al, 0.0, aat);
        matmul("NN", n, 1, m, 1.0, al, yl, 0.0, ay);
        matmul("NN", n, 1, n, 1.0, aat, xl, 0.0, ax);
        for (i = 0; i < n; i++) assert(fabs(ax[i] - ay[i]) < 1E-11);
        matmul("NN", n, n, n, 1.0, ql, aat, 0.0, lhs);
        for (j = 0; j < n; j++) {
            for (i = 0; i < n; i++) assert(fabs(lhs[i + j * n] - (i == j ? 1.0 : 0.0)) < 1E-11);
        }

        /* Embed a 4-state measurement inside n=35 active states in filter(). */
        for (i = 0; i < n; i++) {
            xf[i] = 1.0 + 0.1 * i;
            Pf[i + i * n] = 2.0 + 0.05 * i;
        }
        for (j = 0; j < 4; j++) {
            v_[j] = 0.25 * (j + 1);
            R_[j + j * 4] = 0.5 + 0.1 * j;
            for (i = 0; i < 4; i++) {
                H_[i + j * n] = (i == j ? 1.0 : 0.2);
                P4[i + j * 4] = Pf[i + j * n];
            }
            x4[j] = xf[j];
        }
        {
            double H4[16];
            for (j = 0; j < 4; j++) {
                for (i = 0; i < 4; i++) H4[i + j * 4] = H_[i + j * n];
            }
            assert(filter(x4, P4, H4, v_, R_, 4, 4) == 0);
        }
        assert(filter(xf, Pf, H_, v_, R_, n, 4) == 0);
        for (i = 0; i < 4; i++) {
            assert(fabs(xf[i] - x4[i]) < 1E-12);
            for (j = 0; j < 4; j++) assert(fabs(Pf[i + j * n] - P4[i + j * 4]) < 1E-12);
        }
        for (i = 4; i < n; i++) assert(fabs(xf[i] - (1.0 + 0.1 * i)) < 1E-12);

        /* smoother() with two identical estimates halves covariance. */
        assert(smoother(xf, Pf, xf, Pf, n, xs_, Qs_) == 0);
        for (i = 0; i < n; i++) {
            assert(fabs(xs_[i] - xf[i]) < 1E-11);
            assert(fabs(Qs_[i + i * n] - 0.5 * Pf[i + i * n]) < 1E-11);
        }

        free(a);
        free(b);
        free(x);
        free(ax);
        free(al);
        free(yl);
        free(xl);
        free(ql);
        free(aat);
        free(ay);
        free(lhs);
        free(xf);
        free(Pf);
        free(H_);
        free(v_);
        free(R_);
        free(xs_);
        free(Qs_);
    }
    printf("%s utest11 : OK\n", __FILE__);
}
int main(void) {
    utest1();
    utest2();
    utest3();
    utest4();
    utest5();
    utest6();
    utest7();
    utest8();
    utest9();
    utest10();
    utest11();
    return 0;
}
