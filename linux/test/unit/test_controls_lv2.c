#include "test_harness.h"
#include "../../controls.h"
#include <lv2/core/lv2.h>
#include <string.h>

static void test_control_index_and_sanitize(void)
{
    ASSERT_EQ(mq_control_index(NULL), -1);
    ASSERT_EQ(mq_control_index("nonexistent"), -1);
    for (int i = 0; i < MQC_NUM_INPUTS; i++)
        ASSERT_EQ(mq_control_index(mq_control_names[i]), i);

    ASSERT_NEAR(mq_control_sanitize(MQC_VOLUME, -1.0f, 0.6f), 0.0f, 1e-6);
    ASSERT_NEAR(mq_control_sanitize(MQC_VOLUME, 2.0f, 0.6f), 1.0f, 1e-6);
    ASSERT_NEAR(mq_control_sanitize(MQC_VOLUME, NAN, 0.6f), 0.6f, 1e-6);
    ASSERT_NEAR(mq_control_sanitize(MQC_HARMONICS, NAN, NAN),
                mq_control_descs[MQC_HARMONICS].default_val, 1e-6);
    ASSERT_NEAR(mq_control_sanitize(-1, 5.0f, 0.6f), 0.0f, 1e-6);
    ASSERT_NEAR(mq_control_sanitize(MQC_NUM_INPUTS, 5.0f, 0.6f), 0.0f, 1e-6);
    ASSERT_NEAR(mq_control_sanitize(MQC_EQ1_TYPE, 2.6f, 2.0f), 3.0f, 1e-6);
    ASSERT_NEAR(mq_control_sanitize(MQC_EQ1_TYPE, 1.4f, 2.0f), 1.0f, 1e-6);

    ASSERT_EQ(mq_control_is_enabled(0.49f), 0);
    ASSERT_EQ(mq_control_is_enabled(0.5f), 1);
    ASSERT_EQ(mq_control_is_enabled(1.0f), 1);
    ASSERT_EQ(mq_control_is_enabled(-1.0f), 0);

    float parsed = 0.0f;
    ASSERT_EQ(mq_parse_float("-12.5", &parsed), 0);
    ASSERT_NEAR(parsed, -12.5f, 1e-6);
    ASSERT_EQ(mq_parse_float("7", &parsed), 0);
    ASSERT_NEAR(parsed, 7.0f, 1e-6);
    ASSERT_EQ(mq_parse_float(NULL, &parsed), -1);
    ASSERT_EQ(mq_parse_float("", &parsed), -1);
    ASSERT_EQ(mq_parse_float("12x", &parsed), -1);
    ASSERT_EQ(mq_parse_float("nan", &parsed), -1);
    ASSERT_EQ(mq_parse_float("inf", &parsed), -1);
    ASSERT_EQ(mq_parse_float("1e100", &parsed), -1);
    ASSERT_EQ(mq_parse_float("1", NULL), -1);

    int idx = -1;
    float val = 0.0f;
    ASSERT_EQ(mq_control_parse_assignment("harmonics=12", &idx, &val), 0);
    ASSERT_EQ(idx, MQC_HARMONICS);
    ASSERT_NEAR(val, 12.0f, 1e-6);
    ASSERT_EQ(mq_control_parse_assignment("harmonics=abc", &idx, &val), -1);
    ASSERT_EQ(mq_control_parse_assignment("harmonics=nan", &idx, &val), -1);
    ASSERT_EQ(mq_control_parse_assignment("unknown=1", &idx, &val), -1);
    ASSERT_EQ(mq_control_parse_assignment("harmonics=", &idx, &val), -1);
    ASSERT_EQ(mq_control_parse_assignment("harmonics=12x", &idx, &val), -1);
    ASSERT_EQ(mq_control_parse_assignment("=1", &idx, &val), -1);
    ASSERT_EQ(mq_control_parse_assignment("harmonics=999", &idx, &val), 0);
    ASSERT_EQ(idx, MQC_HARMONICS);
    ASSERT_NEAR(val, 20.0f, 1e-6);
    ASSERT_EQ(mq_control_parse_assignment("eq1_type=2.6", &idx, &val), 0);
    ASSERT_EQ(idx, MQC_EQ1_TYPE);
    ASSERT_NEAR(val, 3.0f, 1e-6);
}

static void test_lv2_lifecycle(void)
{
    const LV2_Descriptor *d2 = lv2_descriptor(0);
    const LV2_Descriptor *d12 = lv2_descriptor(1);
    ASSERT_TRUE(d2 != NULL && d12 != NULL);
    ASSERT_TRUE(lv2_descriptor(2) == NULL);
    ASSERT_EQ(strcmp(d2->URI, MQ_URI_2CH), 0);
    ASSERT_EQ(strcmp(d12->URI, MQ_URI_12CH), 0);

    LV2_Descriptor bad = *d2;
    bad.URI = "urn:bad:uri";
    ASSERT_TRUE(d2->instantiate(&bad, 48000.0, "/tmp", NULL) == NULL);
    ASSERT_TRUE(d2->instantiate(d2, 0.0, "/tmp", NULL) == NULL);

    LV2_Handle h = d2->instantiate(d2, 48000.0, "/tmp", NULL);
    ASSERT_TRUE(h != NULL);

    float in0[64] = {0}, in1[64] = {0}, out0[64] = {0}, out1[64] = {0};
    float lat = -1.0f;
    d2->connect_port(h, 0, in0);
    d2->connect_port(h, 1, in1);
    d2->connect_port(h, 2, out0);
    d2->connect_port(h, 3, out1);
    d2->connect_port(h, 4 + MQC_LATENCY, &lat);
    d2->activate(h);
    d2->run(h, 0);
    ASSERT_NEAR(lat, 288.0f, 1e-6);

    for (int f = 0; f < 64; f++)
        in0[f] = 0.1f * sinf(0.1f * f);
    d2->run(h, 64);
    for (int f = 0; f < 64; f++) {
        ASSERT_TRUE(isfinite(out0[f]));
        ASSERT_TRUE(isfinite(out1[f]));
    }
    d2->cleanup(h);
}

static void test_lv2_control_updates(void)
{
    const LV2_Descriptor *d2 = lv2_descriptor(0);
    ASSERT_TRUE(d2 != NULL);
    LV2_Handle h = d2->instantiate(d2, 48000.0, "/tmp", NULL);
    ASSERT_TRUE(h != NULL);

    float controls[MQC_NUM_INPUTS];
    memcpy(controls, mq_port_defaults, sizeof controls);
    float in0[256] = {0}, in1[256] = {0}, out0[256] = {0}, out1[256] = {0};
    float lat = -1.0f;
    d2->connect_port(h, 0, in0);
    d2->connect_port(h, 1, in1);
    d2->connect_port(h, 2, out0);
    d2->connect_port(h, 3, out1);
    for (int i = 0; i < MQC_NUM_INPUTS; i++)
        d2->connect_port(h, 4 + (uint32_t)i, &controls[i]);
    d2->connect_port(h, 4 + MQC_LATENCY, &lat);
    d2->activate(h);

    for (int f = 0; f < 256; f++) {
        in0[f] = 0.3f * sinf(2.0f * 3.1415926f * 100.0f * (float)f / 48000.0f);
        in1[f] = 0.2f * sinf(2.0f * 3.1415926f * 250.0f * (float)f / 48000.0f);
    }
    d2->run(h, 256);
    ASSERT_NEAR(lat, 288.0f, 1e-6);
    for (int f = 0; f < 256; f++) {
        ASSERT_TRUE(isfinite(out0[f]) && isfinite(out1[f]));
        ASSERT_TRUE(fabsf(out0[f]) <= 1.0001f && fabsf(out1[f]) <= 1.0001f);
    }

    controls[MQC_LIMITER_ATTACK] = 20.0f;
    controls[MQC_MB_ENABLED] = 0.0f;
    controls[MQC_HARMONICS_AFTER_EQ] = 0.0f;
    controls[MQC_EQ1_TYPE] = 1.0f;
    controls[MQC_EQ1_GAIN] = 6.0f;
    d2->run(h, 256);
    ASSERT_NEAR(lat, 1920.0f, 1e-6);
    for (int f = 0; f < 256; f++) {
        ASSERT_TRUE(isfinite(out0[f]) && isfinite(out1[f]));
        ASSERT_TRUE(fabsf(out0[f]) <= 1.0001f && fabsf(out1[f]) <= 1.0001f);
    }

    controls[MQC_ENABLED] = 0.0f;
    d2->run(h, 256);
    for (int f = 0; f < 256; f++)
        ASSERT_TRUE(isfinite(out0[f]) && isfinite(out1[f]));
    controls[MQC_ENABLED] = 1.0f;
    d2->run(h, 256);
    for (int f = 0; f < 256; f++)
        ASSERT_TRUE(isfinite(out0[f]) && isfinite(out1[f]));
    d2->cleanup(h);
}

void run_controls_lv2_tests(void)
{
    RUN_TEST(test_control_index_and_sanitize);
    RUN_TEST(test_lv2_lifecycle);
    RUN_TEST(test_lv2_control_updates);
}
