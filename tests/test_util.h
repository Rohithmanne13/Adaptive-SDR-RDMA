/**
 * @file test_util.h
 * @brief Minimal dependency-free test harness.
 *
 *   TEST(name) { CHECK(cond); CHECK_EQ(a, b); CHECK_NEAR(x, y, tol); }
 *   int main(void) { RUN(name); ...; return test_summary("suite"); }
 *
 * Every CHECK failure prints file:line and the expression; a test binary
 * exits non-zero if any check failed, so `make test` reports it.
 */
#ifndef TEST_UTIL_H
#define TEST_UTIL_H

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_checks = 0, g_failed = 0, g_tests = 0, g_tests_failed = 0, g_cur_fail = 0;

#define CHECK(c) do { g_checks++; if (!(c)) { g_failed++; g_cur_fail++; \
    fprintf(stderr, "  CHECK FAILED %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)
#define CHECK_EQ(a, b) do { long long _a = (long long)(a), _b = (long long)(b); g_checks++; if (_a != _b) { \
    g_failed++; g_cur_fail++; fprintf(stderr, "  CHECK_EQ FAILED %s:%d: %s == %s (%lld vs %lld)\n", \
    __FILE__, __LINE__, #a, #b, _a, _b); } } while (0)
#define CHECK_NEAR(a, b, tol) do { double _a = (a), _b = (b); g_checks++; if (!(fabs(_a - _b) <= (tol))) { \
    g_failed++; g_cur_fail++; fprintf(stderr, "  CHECK_NEAR FAILED %s:%d: %s ~ %s (%.9g vs %.9g, tol %.3g)\n", \
    __FILE__, __LINE__, #a, #b, _a, _b, (double)(tol)); } } while (0)

#define TEST(name) static void name(void)
#define RUN(name) do { g_tests++; g_cur_fail = 0; name(); if (g_cur_fail) { g_tests_failed++; \
    printf("  [FAIL] %s\n", #name); } else printf("  [ OK ] %s\n", #name); } while (0)

static int test_summary(const char *suite)
{
    printf("%s: %d tests, %d failed, %d checks, %d failed checks\n",
           suite, g_tests, g_tests_failed, g_checks, g_failed);
    return g_failed ? 1 : 0;
}

#endif
