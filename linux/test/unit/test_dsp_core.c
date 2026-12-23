#include "test_harness.h"
#include "../../controls.h"
#include <string.h>

int mq_test_failures = 0;

static void test_init_validation(void)
{
    mq_params p;
    mq_params_from_controls(&p, mq_port_defaults);
    mq_state *s = calloc(1, sizeof *s);
    ASSERT_TRUE(s != NULL);

    ASSERT_EQ(mq_init(NULL, 2, 48000.0f, &p), -1);
    ASSERT_EQ(mq_init(s, 0, 48000.0f, &p), -1);
    ASSERT_EQ(mq_init(s, 13, 48000.0f, &p), -1);
    ASSERT_EQ(mq_init(s, 2, 0.0f, &p), -1);
    ASSERT_EQ(mq_init(s, 2, NAN, &p), -1);
    ASSERT_EQ(mq_init(s, 2, 48000.0f, &p), 0);
    ASSERT_EQ(mq_latency(s), 288);
    free(s);
}

static void test_nan_and_extreme_bounds(void)
{
    mq_params p;
    float ctl[MQC_NUM_INPUTS];
    for (int i = 0; i < MQC_NUM_INPUTS; i++)
        ctl[i] = mq_port_defaults[i];
    ctl[MQC_PREAMP] = 999.0f;
    ctl[MQC_LIMITER_CEILING] = 12.0f;
    ctl[MQC_MB_XOVER_LOW] = 1000.0f;
    ctl[MQC_MB_XOVER_HIGH] = 1000.0f;
    ctl[MQC_EQ1_BW] = 5.0f;
    ctl[MQC_EQ1_FREQ] = 20000.0f;
    mq_params_from_controls(&p, ctl);

    mq_state *s = calloc(1, sizeof *s);
    ASSERT_EQ(mq_init(s, 12, 48000.0f, &p), 0);

    float in_buf[MQ_MAX_CHANNELS][256];
    float out_buf[MQ_MAX_CHANNELS][256];
    const float *in_p[MQ_MAX_CHANNELS];
    float *out_p[MQ_MAX_CHANNELS];
    for (int k = 0; k < 12; k++) {
        in_p[k] = in_buf[k];
        out_p[k] = out_buf[k];
        for (int f = 0; f < 256; f++)
            in_buf[k][f] = (f == 10) ? NAN : (f == 20 ? INFINITY : 0.25f * sinf(0.05f * f));
    }

    mq_process_ex(s, in_p, out_p, 256, NAN, 1);
    for (int k = 0; k < 12; k++) {
        for (int f = 0; f < 256; f++) {
            ASSERT_TRUE(isfinite(out_buf[k][f]));
            ASSERT_TRUE(fabsf(out_buf[k][f]) <= 1.0001f);
        }
    }
    free(s);
}

static void test_bypass_latency_and_reset(void)
{
    mq_params p;
    mq_params_from_controls(&p, mq_port_defaults);
    mq_state *s = calloc(1, sizeof *s);
    ASSERT_EQ(mq_init(s, 2, 48000.0f, &p), 0);

    const int N = 1024;
    float in0[1024], in1[1024], out0[1024], out1[1024];
    for (int f = 0; f < N; f++) {
        in0[f] = 0.2f * sinf(2.0f * 3.1415926f * 440.0f * f / 48000.0f);
        in1[f] = -in0[f];
    }
    const float *in_p[2] = { in0, in1 };
    float *out_p[2] = { out0, out1 };

    /* Bypassed from start: output settles to exact dry delayed by mq_latency(s)=288 */
    mq_process_ex(s, in_p, out_p, N, 0.6f, 0);
    mq_process_ex(s, in_p, out_p, N, 0.6f, 0);
    int lat = mq_latency(s);
    for (int f = lat; f < N; f++) {
        ASSERT_NEAR(out0[f], in0[f - lat], 1e-6);
        ASSERT_NEAR(out1[f], in1[f - lat], 1e-6);
    }

    /* Reset produces identical run */
    mq_reset(s);
    float ref0[1024], ref1[1024];
    float *ref_p[2] = { ref0, ref1 };
    mq_process_ex(s, in_p, ref_p, N, 0.6f, 1);
    mq_reset(s);
    mq_process_ex(s, in_p, out_p, N, 0.6f, 1);
    for (int f = 0; f < N; f++) {
        ASSERT_NEAR(out0[f], ref0[f], 0.0);
        ASSERT_NEAR(out1[f], ref1[f], 0.0);
    }
    free(s);
}

static void test_12ch_channel_isolation_and_inplace(void)
{
    mq_params p;
    mq_params_from_controls(&p, mq_port_defaults);
    mq_state *s = calloc(1, sizeof *s);
    ASSERT_EQ(mq_init(s, 12, 48000.0f, &p), 0);

    float buf[12][512];
    const float *in_p[12];
    float *out_p[12];
    for (int k = 0; k < 12; k++) {
        in_p[k] = buf[k];
        out_p[k] = buf[k]; /* in-place aliasing */
        for (int f = 0; f < 512; f++)
            buf[k][f] = (k == 0) ? 0.1f * sinf(0.1f * f) : 0.0f;
    }

    mq_process_ex(s, in_p, out_p, 512, 0.6f, 1);
    for (int k = 1; k < 12; k++)
        for (int f = 0; f < 512; f++)
            ASSERT_NEAR(buf[k][f], 0.0f, 1e-7);

    free(s);
}

void run_controls_lv2_tests(void);

int main(void)
{
    printf("Running DSP core unit tests:\n");
    RUN_TEST(test_init_validation);
    RUN_TEST(test_nan_and_extreme_bounds);
    RUN_TEST(test_bypass_latency_and_reset);
    RUN_TEST(test_12ch_channel_isolation_and_inplace);
    printf("Running Controls & LV2 unit tests:\n");
    run_controls_lv2_tests();
    if (mq_test_failures > 0) {
        fprintf(stderr, "TOTAL FAILURES: %d\n", mq_test_failures);
        return 1;
    }
    printf("All C unit tests passed.\n");
    return 0;
}
