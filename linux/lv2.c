/* LV2 wrapper around dsp.c for PipeWire's filter-chain. Port layout: ports.h (from gen-lv2.py). */
#include <limits.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include <lv2/core/lv2.h>

#include "controls.h"

_Static_assert(MQ_MAX_CHANNELS >= 12, "MQ_MAX_CHANNELS must support 12ch variant");
_Static_assert(MQC_LATENCY == MQC_NUM_INPUTS, "MQC_LATENCY must follow input controls");

typedef struct {
    int channels;
    const float *in[MQ_MAX_CHANNELS];
    float *out[MQ_MAX_CHANNELS];
    const float *ctl[MQC_NUM_INPUTS];
    float *latency;
    float seen[MQC_NUM_INPUTS];
    mq_state *dsp;
    float rate;
} plugin;

static float ctl(const plugin *p, int i, float fallback)
{
    float raw = p->ctl[i] ? *p->ctl[i] : fallback;
    return mq_control_sanitize(i, raw, fallback);
}

static void read_params(const plugin *p, mq_params *e)
{
    float v[MQC_NUM_INPUTS];
    for (int i = 0; i < MQC_NUM_INPUTS; i++)
        v[i] = p->ctl[i] ? *p->ctl[i] : mq_port_defaults[i];
    mq_params_from_controls(e, v);
}

static int settings_changed(plugin *p)
{
    int changed = 0;
    for (int i = MQC_SETTINGS_FIRST; i < MQC_NUM_INPUTS; i++) {
        float v = p->ctl[i] ? *p->ctl[i] : NAN;
        if (!(v == p->seen[i]) && !(isnan(v) && isnan(p->seen[i]))) {
            p->seen[i] = v;
            changed = 1;
        }
    }
    return changed;
}

static LV2_Handle instantiate(const LV2_Descriptor *d, double rate, const char *path, const LV2_Feature *const *f)
{
    (void)path; (void)f;
    if (!d || !d->URI)
        return NULL;
    int channels = 0;
    if (strcmp(d->URI, MQ_URI_2CH) == 0)
        channels = 2;
    else if (strcmp(d->URI, MQ_URI_12CH) == 0)
        channels = 12;
    else
        return NULL;

    if (!isfinite(rate) || rate < 8000.0 || rate > 768000.0)
        return NULL;

    plugin *p = calloc(1, sizeof *p);
    if (!p)
        return NULL;
    p->channels = channels;
    p->rate = (float)rate;
    p->dsp = calloc(1, sizeof *p->dsp);
    mq_params e;
    mq_params_from_controls(&e, mq_port_defaults);
    if (!p->dsp || mq_init(p->dsp, p->channels, p->rate, &e) != 0) {
        free(p->dsp);
        free(p);
        return NULL;
    }
    for (int i = 0; i < MQC_NUM_INPUTS; i++)
        p->seen[i] = NAN;
    return p;
}

static void connect_port(LV2_Handle h, uint32_t port, void *data)
{
    if (!h)
        return;
    plugin *p = h;
    uint32_t n = (uint32_t)p->channels;
    if (port < n)
        p->in[port] = data;
    else if (port < 2 * n)
        p->out[port - n] = data;
    else if (port - 2 * n == MQC_LATENCY)
        p->latency = data;
    else if (port - 2 * n < MQC_NUM_INPUTS)
        p->ctl[port - 2 * n] = data;
}

static void activate(LV2_Handle h)
{
    if (!h)
        return;
    plugin *p = h;
    mq_reset(p->dsp);
}

static void run(LV2_Handle h, uint32_t frames)
{
    if (!h)
        return;
    plugin *p = h;
    if (settings_changed(p)) {
        mq_params e;
        read_params(p, &e);
        mq_configure(p->dsp, &e);
    }
    if (p->latency)
        *p->latency = (float)mq_latency(p->dsp);
    if (frames == 0)
        return;
    for (int k = 0; k < p->channels; k++)
        if (!p->in[k] || !p->out[k])
            return;

    int enabled = mq_control_is_enabled(ctl(p, MQC_ENABLED, mq_port_defaults[MQC_ENABLED]));
    float volume = ctl(p, MQC_VOLUME, mq_port_defaults[MQC_VOLUME]);

    uint32_t offset = 0;
    while (offset < frames) {
        uint32_t rem = frames - offset;
        int chunk = rem > (uint32_t)INT_MAX ? INT_MAX : (int)rem;
        const float *in_chunk[MQ_MAX_CHANNELS];
        float *out_chunk[MQ_MAX_CHANNELS];
        for (int k = 0; k < p->channels; k++) {
            in_chunk[k] = p->in[k] + offset;
            out_chunk[k] = p->out[k] + offset;
        }
        mq_process_ex(p->dsp, in_chunk, out_chunk, chunk, volume, enabled);
        offset += (uint32_t)chunk;
    }
}

static void cleanup(LV2_Handle h)
{
    if (!h)
        return;
    plugin *p = h;
    free(p->dsp);
    free(p);
}

static const LV2_Descriptor descriptors[] = {
    { MQ_URI_2CH, instantiate, connect_port, activate, run, NULL, cleanup, NULL },
    { MQ_URI_12CH, instantiate, connect_port, activate, run, NULL, cleanup, NULL },
};

LV2_SYMBOL_EXPORT const LV2_Descriptor *lv2_descriptor(uint32_t index)
{
    return index < 2 ? &descriptors[index] : NULL;
}
