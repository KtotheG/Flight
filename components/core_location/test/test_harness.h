/* Minimal C test harness: counts every assertion and test case, prints a summary. */
#ifndef TEST_HARNESS_H
#define TEST_HARNESS_H
#include <stdio.h>
#include <stdlib.h>

static unsigned th_checks, th_failed, th_tests;
#define CHECK(cond) do { th_checks++; if (!(cond)) { th_failed++; \
    printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)
#define CHECK_NEAR(a, b, tol) do { double th_a = (a), th_b = (b); th_checks++; \
    if (!(th_a - th_b <= (tol) && th_b - th_a <= (tol))) { th_failed++; \
    printf("  FAIL %s:%d: %s=%.6f expected %.6f +-%g\n", __FILE__, __LINE__, #a, th_a, th_b, (double)(tol)); } } while (0)
#define RUN(fn) do { unsigned th_before = th_failed; th_tests++; fn(); \
    printf("[%s] %s\n", th_failed == th_before ? " OK " : "FAIL", #fn); } while (0)
#define TEST_SUMMARY(name) do { printf("%s: %u tests, %u checks, %u failed\n", name, th_tests, th_checks, th_failed); \
    return th_failed ? 1 : 0; } while (0)
#endif
