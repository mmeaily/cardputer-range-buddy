// Tiny stand-in for the Unity test framework subset used in test/test_core, so the core
// tests can be built with any host compiler (e.g. MSVC via tools/host_test.cmd).
#pragma once
#include <math.h>
#include <stdio.h>

static int unity_failures = 0;
static int unity_tests = 0;
static int unity_cur_failed = 0;

#define UNITY_FAIL_AT(msg)                                                    \
    do {                                                                      \
        printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, msg);                \
        unity_cur_failed = 1;                                                 \
        return;                                                               \
    } while (0)

#define TEST_ASSERT_TRUE(c) do { if (!(c)) UNITY_FAIL_AT(#c); } while (0)
#define TEST_ASSERT_EQUAL(e, a)                                               \
    do { if ((long long)(e) != (long long)(a)) {                              \
        printf("  expected %lld got %lld\n", (long long)(e), (long long)(a)); \
        UNITY_FAIL_AT(#a); } } while (0)
#define TEST_ASSERT_FLOAT_WITHIN(d, e, a)                                     \
    do { if (fabs((double)(e) - (double)(a)) > (double)(d)) {                 \
        printf("  expected %g +/- %g got %g\n", (double)(e), (double)(d), (double)(a)); \
        UNITY_FAIL_AT(#a); } } while (0)

#define UNITY_BEGIN() (unity_failures = 0, unity_tests = 0)
#define RUN_TEST(fn)                                                          \
    do {                                                                      \
        unity_cur_failed = 0;                                                 \
        ++unity_tests;                                                        \
        setUp();                                                              \
        fn();                                                                 \
        tearDown();                                                           \
        printf("%s: %s\n", #fn, unity_cur_failed ? "FAIL" : "PASS");          \
        unity_failures += unity_cur_failed;                                   \
    } while (0)
#define UNITY_END()                                                           \
    (printf("-----\n%d Tests %d Failures\n%s\n", unity_tests, unity_failures, \
            unity_failures ? "FAIL" : "OK"), unity_failures)
