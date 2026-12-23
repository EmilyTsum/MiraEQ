#ifndef J813_TEST_HARNESS_H
#define J813_TEST_HARNESS_H

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

extern int mq_test_failures;

#define ASSERT_TRUE(cond) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        mq_test_failures++; \
        return; \
    } \
} while (0)

#define ASSERT_EQ(a, b) do { \
    long long _a = (long long)(a), _b = (long long)(b); \
    if (_a != _b) { \
        fprintf(stderr, "FAIL %s:%d: %s (%lld) != %s (%lld)\n", __FILE__, __LINE__, #a, _a, #b, _b); \
        mq_test_failures++; \
        return; \
    } \
} while (0)

#define ASSERT_NEAR(a, b, tol) do { \
    double _a = (double)(a), _b = (double)(b), _t = (double)(tol); \
    if (!isfinite(_a) || !isfinite(_b) || fabs(_a - _b) > _t) { \
        fprintf(stderr, "FAIL %s:%d: |%g - %g| > %g\n", __FILE__, __LINE__, _a, _b, _t); \
        mq_test_failures++; \
        return; \
    } \
} while (0)

#define RUN_TEST(fn) do { \
    int _before = mq_test_failures; \
    fn(); \
    if (mq_test_failures == _before) printf("  PASS %s\n", #fn); \
} while (0)

#endif
void run_controls_lv2_tests(void);
