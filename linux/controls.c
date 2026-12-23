#include "controls.h"

#include <errno.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

_Static_assert(MQ_NBANDS_PORTS <= MQ_MAX_BANDS, "EQ ports exceed MQ_MAX_BANDS");
_Static_assert(MQC_EQ1_FREQ == MQC_EQ1_TYPE + 1 &&
               MQC_EQ1_GAIN == MQC_EQ1_TYPE + 2 &&
               MQC_EQ1_BW == MQC_EQ1_TYPE + 3, "EQ field order mismatch");
_Static_assert(MQC_EQ12_BW == MQC_EQ1_TYPE + 4 * MQ_NBANDS_PORTS - 1, "EQ band ports not contiguous");
_Static_assert(MQC_SETTINGS_FIRST == MQC_LOUDNESS, "Runtime/setting split mismatch");

float mq_control_sanitize(int idx, float value, float fallback)
{
    if (idx < 0 || idx >= MQC_NUM_INPUTS)
        return 0.0f;
    const mq_control_desc *d = &mq_control_descs[idx];
    float v = isfinite(value) ? value : (isfinite(fallback) ? fallback : d->default_val);
    if (v < d->min_val)
        v = d->min_val;
    else if (v > d->max_val)
        v = d->max_val;
    if (d->flags & MQC_FLAG_INTEGER)
        v = rintf(v);
    return v;
}

void mq_params_from_controls(mq_params *p, const float *v)
{
    float s[MQC_NUM_INPUTS];
    for (int i = 0; i < MQC_NUM_INPUTS; i++)
        s[i] = mq_control_sanitize(i, v[i], mq_port_defaults[i]);

    memset(p, 0, sizeof *p);
    p->loudness = s[MQC_LOUDNESS];
    p->harmonics_amount = s[MQC_HARMONICS];
    p->harmonics_cutoff = s[MQC_HARMONICS_CUTOFF];
    p->harmonics_speaker_cutoff = s[MQC_HARMONICS_SPEAKER];
    p->focus_amount = s[MQC_FOCUS];
    p->focus_threshold = s[MQC_FOCUS_THRESHOLD];
    p->focus_highcut = s[MQC_FOCUS_HIGHCUT];
    p->guard_amount = s[MQC_GUARD];
    p->guard_threshold = s[MQC_GUARD_THRESHOLD];
    p->guard_cutoff = s[MQC_GUARD_CUTOFF];
    p->guard_ratio = s[MQC_GUARD_RATIO];
    p->guard_maxreduction = s[MQC_GUARD_MAXREDUCTION];
    p->preamp = s[MQC_PREAMP];
    for (int b = 0; b < MQ_NBANDS_PORTS && b < MQ_MAX_BANDS; b++) {
        const float *band = &s[MQC_EQ1_TYPE + 4 * b];
        int bt = (int)lrintf(band[0]);
        if (bt < MQ_OFF)
            bt = MQ_OFF;
        else if (bt > MQ_HSC)
            bt = MQ_HSC;
        p->band_type[b] = bt;
        p->band_freq[b] = band[1];
        p->band_gain[b] = band[2];
        p->band_bw[b] = band[3];
    }
    p->limiter_attack = s[MQC_LIMITER_ATTACK] / 1000.0f;
    p->limiter_release = s[MQC_LIMITER_RELEASE] / 1000.0f;
    p->limiter_ceiling = powf(10.0f, fminf(s[MQC_LIMITER_CEILING], 0.0f) / 20.0f);

    p->harmonics_after_eq = s[MQC_HARMONICS_AFTER_EQ] >= 0.5f;
    p->mb_enabled = s[MQC_MB_ENABLED] >= 0.5f;
    p->mb_xover[0] = s[MQC_MB_XOVER_LOW];
    p->mb_xover[1] = s[MQC_MB_XOVER_HIGH];
    if (p->mb_xover[1] <= p->mb_xover[0])
        p->mb_xover[1] = p->mb_xover[0] + 1.0f;
    p->mb_threshold[0] = s[MQC_MB_LOW_THRESHOLD];
    p->mb_threshold[1] = s[MQC_MB_MID_THRESHOLD];
    p->mb_threshold[2] = s[MQC_MB_HIGH_THRESHOLD];
    p->mb_release[0] = s[MQC_MB_LOW_RELEASE] / 1000.0f;
    p->mb_release[1] = s[MQC_MB_MID_RELEASE] / 1000.0f;
    p->mb_release[2] = s[MQC_MB_HIGH_RELEASE] / 1000.0f;
}

int mq_control_index(const char *name)
{
    if (!name)
        return -1;
    for (int i = 0; i < MQC_NUM_INPUTS; i++)
        if (strcmp(mq_control_names[i], name) == 0)
            return i;
    return -1;
}

int mq_control_parse_assignment(const char *arg, int *out_idx, float *out_val)
{
    if (!arg || !out_idx || !out_val)
        return -1;
    const char *eq = strchr(arg, '=');
    if (!eq || eq == arg)
        return -1;
    size_t len = (size_t)(eq - arg);
    char name[64];
    if (len >= sizeof name)
        return -1;
    memcpy(name, arg, len);
    name[len] = '\0';
    int idx = mq_control_index(name);
    if (idx < 0)
        return -1;
    const char *vstr = eq + 1;
    if (*vstr == '\0')
        return -1;
    errno = 0;
    char *end = NULL;
    float v = strtof(vstr, &end);
    if (end == vstr || *end != '\0' || errno == ERANGE || !isfinite(v))
        return -1;
    *out_idx = idx;
    *out_val = mq_control_sanitize(idx, v, mq_port_defaults[idx]);
    return 0;
}
