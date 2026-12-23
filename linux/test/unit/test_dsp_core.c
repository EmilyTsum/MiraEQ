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

static void test_params_mapping(void)
{
    float ctl[MQC_NUM_INPUTS];
    memcpy(ctl, mq_port_defaults, sizeof ctl);
    ctl[MQC_LOUDNESS] = 73.0f;
    ctl[MQC_HARMONICS] = 12.0f;
    ctl[MQC_HARMONICS_CUTOFF] = 120.0f;
    ctl[MQC_HARMONICS_SPEAKER] = 160.0f;
    ctl[MQC_FOCUS] = 65.0f;
    ctl[MQC_FOCUS_THRESHOLD] = -22.0f;
    ctl[MQC_FOCUS_HIGHCUT] = 9.0f;
    ctl[MQC_GUARD] = 52.0f;
    ctl[MQC_GUARD_THRESHOLD] = -25.0f;
    ctl[MQC_GUARD_CUTOFF] = 140.0f;
    ctl[MQC_GUARD_RATIO] = 6.0f;
    ctl[MQC_GUARD_MAXREDUCTION] = 7.0f;
    ctl[MQC_PREAMP] = -3.5f;
    ctl[MQC_LIMITER_ATTACK] = 12.0f;
    ctl[MQC_LIMITER_RELEASE] = 45.0f;
    ctl[MQC_LIMITER_CEILING] = -3.0f;
    ctl[MQC_HARMONICS_AFTER_EQ] = 1.0f;
    ctl[MQC_MB_ENABLED] = 1.0f;
    ctl[MQC_MB_XOVER_LOW] = 120.0f;
    ctl[MQC_MB_XOVER_HIGH] = 4500.0f;
    ctl[MQC_MB_LOW_THRESHOLD] = -6.0f;
    ctl[MQC_MB_MID_THRESHOLD] = -12.0f;
    ctl[MQC_MB_HIGH_THRESHOLD] = -20.0f;
    ctl[MQC_MB_LOW_RELEASE] = 80.0f;
    ctl[MQC_MB_MID_RELEASE] = 30.0f;
    ctl[MQC_MB_HIGH_RELEASE] = 90.0f;
    for (int b = 0; b < MQ_MAX_BANDS; b++) {
        ctl[MQC_EQ1_TYPE + 4 * b] = (float)(b % 5 + 1);
        ctl[MQC_EQ1_TYPE + 4 * b + 1] = 80.0f + 170.0f * (float)b;
        ctl[MQC_EQ1_TYPE + 4 * b + 2] = -4.0f + (float)b;
        ctl[MQC_EQ1_TYPE + 4 * b + 3] = 0.7f + 0.1f * (float)b;
    }

    mq_params p;
    mq_params_from_controls(&p, ctl);
    ASSERT_NEAR(p.loudness, 73.0f, 1e-6);
    ASSERT_NEAR(p.harmonics_amount, 12.0f, 1e-6);
    ASSERT_NEAR(p.harmonics_cutoff, 120.0f, 1e-6);
    ASSERT_NEAR(p.harmonics_speaker_cutoff, 160.0f, 1e-6);
    ASSERT_NEAR(p.focus_amount, 65.0f, 1e-6);
    ASSERT_NEAR(p.focus_threshold, -22.0f, 1e-6);
    ASSERT_NEAR(p.focus_highcut, 9.0f, 1e-6);
    ASSERT_NEAR(p.guard_amount, 52.0f, 1e-6);
    ASSERT_NEAR(p.guard_threshold, -25.0f, 1e-6);
    ASSERT_NEAR(p.guard_cutoff, 140.0f, 1e-6);
    ASSERT_NEAR(p.guard_ratio, 6.0f, 1e-6);
    ASSERT_NEAR(p.guard_maxreduction, 7.0f, 1e-6);
    ASSERT_NEAR(p.preamp, -3.5f, 1e-6);
    ASSERT_NEAR(p.limiter_attack, 0.012f, 1e-7);
    ASSERT_NEAR(p.limiter_release, 0.045f, 1e-7);
    ASSERT_NEAR(p.limiter_ceiling, powf(10.0f, -3.0f / 20.0f), 1e-6);
    ASSERT_EQ(p.harmonics_after_eq, 1);
    ASSERT_EQ(p.mb_enabled, 1);
    ASSERT_NEAR(p.mb_xover[0], 120.0f, 1e-6);
    ASSERT_NEAR(p.mb_xover[1], 4500.0f, 1e-6);
    ASSERT_NEAR(p.mb_threshold[0], -6.0f, 1e-6);
    ASSERT_NEAR(p.mb_threshold[1], -12.0f, 1e-6);
    ASSERT_NEAR(p.mb_threshold[2], -20.0f, 1e-6);
    ASSERT_NEAR(p.mb_release[0], 0.08f, 1e-7);
    ASSERT_NEAR(p.mb_release[1], 0.03f, 1e-7);
    ASSERT_NEAR(p.mb_release[2], 0.09f, 1e-7);
    for (int b = 0; b < MQ_MAX_BANDS; b++) {
        ASSERT_EQ(p.band_type[b], b % 5 + 1);
        ASSERT_NEAR(p.band_freq[b], 80.0f + 170.0f * (float)b, 1e-5);
        ASSERT_NEAR(p.band_gain[b], -4.0f + (float)b, 1e-6);
        ASSERT_NEAR(p.band_bw[b], 0.7f + 0.1f * (float)b, 1e-6);
    }

    /* Crossing frequencies that collide are separated by the control parser. */
    memcpy(ctl, mq_port_defaults, sizeof ctl);
    ctl[MQC_MB_XOVER_LOW] = 1000.0f;
    ctl[MQC_MB_XOVER_HIGH] = 1000.0f;
    mq_params_from_controls(&p, ctl);
    ASSERT_NEAR(p.mb_xover[0], 1000.0f, 1e-6);
    ASSERT_NEAR(p.mb_xover[1], 1001.0f, 1e-6);
}

static void test_configure_lookahead_and_multiband(void)
{
    float ctl[MQC_NUM_INPUTS];
    memcpy(ctl, mq_port_defaults, sizeof ctl);
    mq_params p;
    mq_params_from_controls(&p, ctl);
    mq_state *s = calloc(1, sizeof *s);
    ASSERT_TRUE(s != NULL);
    ASSERT_EQ(mq_init(s, 2, 48000.0f, &p), 0);
    ASSERT_EQ(mq_latency(s), 288);

    const int N = 2048;
    float in0[N], in1[N], out0[N], out1[N];
    const float *in_p[2] = { in0, in1 };
    float *out_p[2] = { out0, out1 };
    for (int f = 0; f < N; f++) {
        in0[f] = 0.45f * sinf(2.0f * 3.1415926f * 110.0f * (float)f / 48000.0f);
        in1[f] = 0.35f * sinf(2.0f * 3.1415926f * 170.0f * (float)f / 48000.0f);
    }

    mq_process_ex(s, in_p, out_p, 1024, 0.9f, 1);
    for (int f = 0; f < 1024; f++) {
        ASSERT_TRUE(isfinite(out0[f]) && isfinite(out1[f]));
        ASSERT_TRUE(fabsf(out0[f]) <= 1.0001f && fabsf(out1[f]) <= 1.0001f);
    }

    /* Growing lookahead reallocates delay history and updates reported latency. */
    ctl[MQC_LIMITER_ATTACK] = 20.0f;
    mq_params_from_controls(&p, ctl);
    mq_configure(s, &p);
    ASSERT_EQ(mq_latency(s), 1920);
    mq_process_ex(s, in_p, out_p, N, 0.9f, 1);
    for (int f = 0; f < N; f++) {
        ASSERT_TRUE(isfinite(out0[f]) && isfinite(out1[f]));
        ASSERT_TRUE(fabsf(out0[f]) <= 1.0001f && fabsf(out1[f]) <= 1.0001f);
    }

    /* Toggling multiband keeps the existing lookahead buffers usable. */
    ctl[MQC_MB_ENABLED] = 0.0f;
    mq_params_from_controls(&p, ctl);
    mq_configure(s, &p);
    ASSERT_EQ(mq_latency(s), 1920);
    mq_process_ex(s, in_p, out_p, 1024, 0.9f, 1);
    for (int f = 0; f < 1024; f++)
        ASSERT_TRUE(isfinite(out0[f]) && isfinite(out1[f]));

    ctl[MQC_MB_ENABLED] = 1.0f;
    mq_params_from_controls(&p, ctl);
    mq_configure(s, &p);
    mq_process_ex(s, in_p, out_p, 1024, 0.9f, 1);
    for (int f = 0; f < 1024; f++)
        ASSERT_TRUE(isfinite(out0[f]) && isfinite(out1[f]));

    /* Shrinking lookahead clears both the new and the previous delay span. */
    ctl[MQC_LIMITER_ATTACK] = 3.0f;
    mq_params_from_controls(&p, ctl);
    mq_configure(s, &p);
    ASSERT_EQ(mq_latency(s), 288);
    mq_process_ex(s, in_p, out_p, 512, 0.9f, 1);
    for (int f = 0; f < 512; f++) {
        ASSERT_TRUE(isfinite(out0[f]) && isfinite(out1[f]));
        ASSERT_TRUE(fabsf(out0[f]) <= 1.0001f && fabsf(out1[f]) <= 1.0001f);
    }
    free(s);
}

static void test_custom_block_sanitizes_inputs(void)
{
    float ctl[MQC_NUM_INPUTS];
    memcpy(ctl, mq_rich_defaults, sizeof ctl);
    mq_params p;
    mq_params_from_controls(&p, ctl);
    mq_state *s = calloc(1, sizeof *s);
    ASSERT_TRUE(s != NULL);
    ASSERT_EQ(mq_init(s, 2, 48000.0f, &p), 0);

    const int frames = 256, ch = 2;
    float clean[512], a[512], b[512], b_ref[512], c[512], d[512];
    for (int f = 0; f < frames; f++)
        for (int k = 0; k < ch; k++)
            clean[f * ch + k] = (k == 0 ? 1.0f : -0.7f)
                * 0.15f * sinf(0.07f * (float)f);

    memcpy(a, clean, sizeof clean);
    mq_reset(s);
    mq_custom_block(s, a, frames, 0.75f);
    for (int i = 0; i < 512; i++)
        ASSERT_TRUE(isfinite(a[i]));

    memcpy(b, clean, sizeof clean);
    memcpy(b_ref, clean, sizeof clean);
    b[11] = NAN;
    b[200] = INFINITY;
    b[333] = -INFINITY;
    b_ref[11] = 0.0f;
    b_ref[200] = 0.0f;
    b_ref[333] = 0.0f;
    mq_reset(s);
    mq_custom_block(s, b, frames, 0.75f);
    mq_reset(s);
    mq_custom_block(s, b_ref, frames, 0.75f);
    for (int i = 0; i < 512; i++)
        ASSERT_NEAR(b[i], b_ref[i], 0.0);

    memcpy(c, clean, sizeof clean);
    mq_reset(s);
    mq_custom_block(s, c, frames, NAN);
    memcpy(d, clean, sizeof clean);
    mq_reset(s);
    mq_custom_block(s, d, frames, 0.60f);
    for (int i = 0; i < 512; i++)
        ASSERT_NEAR(c[i], d[i], 0.0);
    free(s);
}

static void test_harmonics_after_eq_and_multiband_paths(void)
{
    float ctl[MQC_NUM_INPUTS];
    memcpy(ctl, mq_port_defaults, sizeof ctl);
    ctl[MQC_HARMONICS] = 15.0f;
    ctl[MQC_HARMONICS_AFTER_EQ] = 1.0f;
    ctl[MQC_MB_ENABLED] = 1.0f;
    mq_params p;
    mq_params_from_controls(&p, ctl);
    mq_state *s = calloc(1, sizeof *s);
    ASSERT_TRUE(s != NULL);
    ASSERT_EQ(mq_init(s, 2, 48000.0f, &p), 0);

    const int N = 1024;
    float in0[N], in1[N], after0[N], after1[N], before0[N], before1[N];
    const float *in_p[2] = { in0, in1 };
    float *after_p[2] = { after0, after1 };
    float *before_p[2] = { before0, before1 };
    for (int f = 0; f < N; f++) {
        in0[f] = 0.4f * sinf(2.0f * 3.1415926f * 120.0f * (float)f / 48000.0f);
        in1[f] = in0[f];
    }

    mq_process_ex(s, in_p, after_p, N, 0.9f, 1);
    float max_after = 0.0f;
    for (int f = 0; f < N; f++) {
        ASSERT_TRUE(isfinite(after0[f]) && isfinite(after1[f]));
        ASSERT_TRUE(fabsf(after0[f]) <= 1.0001f && fabsf(after1[f]) <= 1.0001f);
        if (fabsf(after0[f]) > max_after)
            max_after = fabsf(after0[f]);
    }
    ASSERT_TRUE(max_after > 0.01f);

    ctl[MQC_HARMONICS_AFTER_EQ] = 0.0f;
    mq_params_from_controls(&p, ctl);
    mq_configure(s, &p);
    mq_reset(s);
    mq_process_ex(s, in_p, before_p, N, 0.9f, 1);
    float max_delta = 0.0f;
    for (int f = 0; f < N; f++) {
        ASSERT_TRUE(isfinite(before0[f]) && isfinite(before1[f]));
        float delta = fabsf(after0[f] - before0[f]);
        if (delta > max_delta)
            max_delta = delta;
    }
    ASSERT_TRUE(max_delta > 1e-6f);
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
    RUN_TEST(test_params_mapping);
    RUN_TEST(test_configure_lookahead_and_multiband);
    RUN_TEST(test_custom_block_sanitizes_inputs);
    RUN_TEST(test_harmonics_after_eq_and_multiband_paths);
    printf("Running Controls & LV2 unit tests:\n");
    run_controls_lv2_tests();
    if (mq_test_failures > 0) {
        fprintf(stderr, "TOTAL FAILURES: %d\n", mq_test_failures);
        return 1;
    }
    printf("All C unit tests passed.\n");
    return 0;
}
