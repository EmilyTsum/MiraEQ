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

    int idx = -1;
    float val = 0.0f;
    ASSERT_EQ(mq_control_parse_assignment("harmonics=12", &idx, &val), 0);
    ASSERT_EQ(idx, MQC_HARMONICS);
    ASSERT_NEAR(val, 12.0f, 1e-6);
    ASSERT_EQ(mq_control_parse_assignment("harmonics=abc", &idx, &val), -1);
    ASSERT_EQ(mq_control_parse_assignment("harmonics=nan", &idx, &val), -1);
    ASSERT_EQ(mq_control_parse_assignment("unknown=1", &idx, &val), -1);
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

void run_controls_lv2_tests(void)
{
    RUN_TEST(test_control_index_and_sanitize);
    RUN_TEST(test_lv2_lifecycle);
}
