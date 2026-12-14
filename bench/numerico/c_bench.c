/* bench/numerico/c_bench.c - plain C contender.
 * Built by run.py with: gcc -O2 -std=c11 -Wall -Wextra (generic
 * x86-64 baseline: no -march, no -ffast-math; SSE2 only).
 * Usage: c_bench <task> <reps> <warmup> | c_bench probe <task>
 *        | c_bench none 0 0
 * Same protocol and data formulas as nod3_bench.n3 / py_bench.py.
 * Output ownership matches NOD3/numpy semantics: a fresh malloc'd
 * output buffer every rep (previous freed after the timed region).
 * Kernels are the sane textbook loops: ikj matmul with restrict,
 * plain elementwise, libm exp() sigmoid with the same branch
 * formula as the NOD3 pack, naive ij transpose, plain sequential
 * reduction accumulators (no manual lanes/unrolling). */
#define _POSIX_C_SOURCE 199309L
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static double now_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1e3 + t.tv_nsec / 1e6;
}

static void shape(const char *task, int *rows, int *cols) {
    *rows = 1000; *cols = 1000;
    if (!strcmp(task, "matmul_256")) { *rows = 256; *cols = 256; }
    if (!strcmp(task, "matmul_512")) { *rows = 512; *cols = 512; }
    if (!strcmp(task, "transpose_1024")) { *rows = 1024; *cols = 1024; }
    if (!strcmp(task, "sum_4m") || !strcmp(task, "std_4m")) {
        *rows = 2000; *cols = 2000;
    }
}

static double *pattern(size_t n) {
    double *a = (double *)malloc(n * sizeof(double));
    for (size_t i = 0; i < n; ++i) a[i] = (double)(i % 97) / 97.0;
    return a;
}

static void emit(const char *task, const double *times, int reps,
                 const double *checksum, int ncheck) {
    printf("{\"task\":\"%s\",\"times_ms\":[", task);
    for (int i = 0; i < reps; ++i)
        printf("%s%.6f", i ? "," : "", times[i]);
    printf("],\"checksum\":[");
    for (int i = 0; i < ncheck; ++i)
        printf("%s%.17g", i ? "," : "", checksum[i]);
    printf("]}\n");
}

static void checksum3(const double *out, int rows, int cols,
                      double cs[3]) {
    double total = 0, rw = 0, cw = 0;
    for (int i = 0; i < rows; ++i) {
        double rowsum = 0;
        for (int j = 0; j < cols; ++j) rowsum += out[(size_t)i * cols + j];
        total += rowsum;
        rw += ((double)(i % 97) / 97.0) * rowsum;
    }
    for (int j = 0; j < cols; ++j) {
        double colsum = 0;
        for (int i = 0; i < rows; ++i) colsum += out[(size_t)i * cols + j];
        cw += ((double)(j % 97) / 97.0) * colsum;
    }
    cs[0] = total; cs[1] = rw; cs[2] = cw;
}

static int run(const char *task, int reps, int warmup) {
    int rows, cols;
    shape(task, &rows, &cols);
    size_t n = (size_t)rows * (size_t)cols;
    double *a = pattern(n);
    double *b = NULL;
    int is_matmul = !strncmp(task, "matmul", 6);
    if (is_matmul || !strcmp(task, "add_1m") ||
        !strcmp(task, "mul_1m")) {
        b = (double *)malloc(n * sizeof(double));
        for (size_t i = 0; i < n; ++i) b[i] = a[i] * 0.5 + 0.25;
    } else if (!strcmp(task, "add_row_1m")) {
        b = (double *)malloc((size_t)cols * sizeof(double));
        for (int j = 0; j < cols; ++j) b[j] = a[j] * 0.5 + 0.25;
    } else if (!strcmp(task, "sigmoid_1m")) {
        for (size_t i = 0; i < n; ++i) a[i] = a[i] * 4.0 - 2.0;
    }
    int scalar = !strcmp(task, "sum_4m") || !strcmp(task, "std_4m") ||
                 !strcmp(task, "mean_1m");
    double *times = (double *)malloc((size_t)reps * sizeof(double));
    double *out = NULL;
    double value = 0;
    for (int rep = 0; rep < warmup + reps; ++rep) {
        double t0 = now_ms();
        double *fresh = NULL;
        if (is_matmul) {
            int nn = rows;
            fresh = (double *)calloc((size_t)nn * nn, sizeof(double));
            for (int i = 0; i < nn; ++i) {
                double *restrict oi = fresh + (size_t)i * nn;
                const double *restrict ai = a + (size_t)i * nn;
                for (int k = 0; k < nn; ++k) {
                    double aik = ai[k];
                    const double *restrict bk = b + (size_t)k * nn;
                    for (int j = 0; j < nn; ++j) oi[j] += aik * bk[j];
                }
            }
        } else if (!strcmp(task, "add_1m")) {
            fresh = (double *)malloc(n * sizeof(double));
            for (size_t i = 0; i < n; ++i) fresh[i] = a[i] + b[i];
        } else if (!strcmp(task, "mul_1m")) {
            fresh = (double *)malloc(n * sizeof(double));
            for (size_t i = 0; i < n; ++i) fresh[i] = a[i] * b[i];
        } else if (!strcmp(task, "add_row_1m")) {
            fresh = (double *)malloc(n * sizeof(double));
            for (int i = 0; i < rows; ++i)
                for (int j = 0; j < cols; ++j)
                    fresh[(size_t)i * cols + j] =
                        a[(size_t)i * cols + j] + b[j];
        } else if (!strcmp(task, "sigmoid_1m")) {
            fresh = (double *)malloc(n * sizeof(double));
            for (size_t i = 0; i < n; ++i) {
                double x = a[i];
                fresh[i] = x >= 0 ? 1.0 / (1.0 + exp(-x))
                                  : exp(x) / (1.0 + exp(x));
            }
        } else if (!strcmp(task, "transpose_1024")) {
            fresh = (double *)malloc(n * sizeof(double));
            for (int i = 0; i < rows; ++i)
                for (int j = 0; j < cols; ++j)
                    fresh[(size_t)j * rows + i] = a[(size_t)i * cols + j];
        } else if (!strcmp(task, "sum_4m") ||
                   !strcmp(task, "mean_1m")) {
            double s = 0;
            for (size_t i = 0; i < n; ++i) s += a[i];
            value = !strcmp(task, "sum_4m") ? s : s / (double)n;
        } else if (!strcmp(task, "std_4m")) {
            double s = 0;
            for (size_t i = 0; i < n; ++i) s += a[i];
            double m = s / (double)n;
            double v = 0;
            for (size_t i = 0; i < n; ++i) {
                double d = a[i] - m;
                v += d * d;
            }
            value = sqrt(v / (double)n);
        } else {
            fprintf(stderr, "unknown task %s\n", task);
            return 2;
        }
        double t1 = now_ms();
        if (rep >= warmup) times[rep - warmup] = t1 - t0;
        free(out);
        out = fresh;
    }
    if (scalar) {
        emit(task, times, reps, &value, 1);
    } else {
        double cs[3];
        checksum3(out, rows, cols, cs);
        emit(task, times, reps, cs, 3);
    }
    free(out); free(a); free(b); free(times);
    return 0;
}

static double *probe_mat(int r, int c, int which) {
    double *a = (double *)malloc((size_t)r * c * sizeof(double));
    for (int idx = 0; idx < r * c; ++idx)
        a[idx] = which == 0 ? (double)((idx * 37) % 251) / 256.0
                            : (double)((idx * 91 + 13) % 241) / 256.0;
    return a;
}

static int probe(const char *task) {
    char name[64];
    snprintf(name, sizeof(name), "probe_%s", task);
    if (!strcmp(task, "sum") || !strcmp(task, "mean") ||
        !strcmp(task, "std")) {
        double *a = probe_mat(37, 53, 0);
        size_t n = 37 * 53;
        double s = 0;
        for (size_t i = 0; i < n; ++i) s += a[i];
        double v = s;
        if (!strcmp(task, "mean")) v = s / (double)n;
        if (!strcmp(task, "std")) {
            double m = s / (double)n, var = 0;
            for (size_t i = 0; i < n; ++i) {
                double d = a[i] - m;
                var += d * d;
            }
            v = sqrt(var / (double)n);
        }
        emit(name, NULL, 0, &v, 1);
        free(a);
        return 0;
    }
    double *a = probe_mat(37, 53, 0);
    double *out = NULL;
    int orows = 37, ocols = 53;
    if (!strcmp(task, "add") || !strcmp(task, "mul")) {
        double *b = probe_mat(37, 53, 1);
        out = (double *)malloc(37 * 53 * sizeof(double));
        for (int i = 0; i < 37 * 53; ++i)
            out[i] = !strcmp(task, "add") ? a[i] + b[i] : a[i] * b[i];
        free(b);
    } else if (!strcmp(task, "add_row")) {
        double *b = probe_mat(1, 53, 1);
        out = (double *)malloc(37 * 53 * sizeof(double));
        for (int i = 0; i < 37; ++i)
            for (int j = 0; j < 53; ++j)
                out[i * 53 + j] = a[i * 53 + j] + b[j];
        free(b);
    } else if (!strcmp(task, "transpose")) {
        out = (double *)malloc(37 * 53 * sizeof(double));
        for (int i = 0; i < 37; ++i)
            for (int j = 0; j < 53; ++j) out[j * 37 + i] = a[i * 53 + j];
        orows = 53; ocols = 37;
    } else if (!strcmp(task, "sigmoid")) {
        out = (double *)malloc(37 * 53 * sizeof(double));
        for (int i = 0; i < 37 * 53; ++i) {
            double x = a[i];
            out[i] = x >= 0 ? 1.0 / (1.0 + exp(-x))
                            : exp(x) / (1.0 + exp(x));
        }
    } else if (!strcmp(task, "matmul")) {
        double *b = probe_mat(53, 29, 1);
        out = (double *)calloc(37 * 29, sizeof(double));
        for (int i = 0; i < 37; ++i)
            for (int k = 0; k < 53; ++k) {
                double aik = a[i * 53 + k];
                for (int j = 0; j < 29; ++j)
                    out[i * 29 + j] += aik * b[k * 29 + j];
        }
        orows = 37; ocols = 29;
        free(b);
    } else {
        fprintf(stderr, "unknown probe %s\n", task);
        return 2;
    }
    double scale = !strcmp(task, "sigmoid") ? 1.0 : 65536.0;
    double total = 0, rw = 0, cw = 0;
    for (int i = 0; i < orows; ++i) {
        double rs = 0;
        for (int j = 0; j < ocols; ++j) rs += out[(size_t)i * ocols + j];
        total += rs;
        rw += (i + 1) * rs;
    }
    for (int j = 0; j < ocols; ++j) {
        double cs = 0;
        for (int i = 0; i < orows; ++i) cs += out[(size_t)i * ocols + j];
        cw += (j + 1) * cs;
    }
    double cs3[3] = {total * scale, rw * scale, cw * scale};
    emit(name, NULL, 0, cs3, 3);
    free(out); free(a);
    return 0;
}

int main(int argc, char **argv) {
    if (argc < 2) return 2;
    if (!strcmp(argv[1], "none")) {
        emit("none", NULL, 0, NULL, 0);
        return 0;
    }
    if (!strcmp(argv[1], "probe")) return probe(argv[2]);
    return run(argv[1], atoi(argv[2]), atoi(argv[3]));
}
