#include "dsp_internal.h"

void mq_derive_eq(mq_config *c, float rate, const mq_params *e)
{
    c->eq_active_mask = 0;
    for (int i = 0; i < MQ_MAX_BANDS; i++) {
        int bt = e->band_type[i];
        if (bt <= MQ_OFF || bt > MQ_HSC || !isfinite(e->band_freq[i])) {
            c->eq_band_type[i] = MQ_OFF;
            c->eq[i] = (mq_bqd){ 1.0, 0.0, 0.0, 0.0, 0.0 };
            continue;
        }
        c->eq_band_type[i] = bt;
        c->eq_active_mask |= (uint16_t)(1u << i);
        c->eq[i] = mq_eq_band(
            bt, rate, e->band_freq[i],
            isfinite(e->band_gain[i]) ? e->band_gain[i] : 0.0,
            isfinite(e->band_bw[i]) ? e->band_bw[i] : 1.0
        );
    }
    double preamp = isfinite(e->preamp) ? fmin(fmax(e->preamp, -48.0), 24.0) : 0.0;
    c->eq_gain = pow(10.0, preamp / 20.0);
}

void mq_process_eq_block(mq_state *s, float *block, int frames)
{
    const mq_config *c = &s->cfg;
    const int ch = s->channels;
    const double target_gain = c->eq_gain;
    const double start_gain = s->eq_gain_cur;
    const double step = frames > 0 ? (target_gain - start_gain) / frames : 0.0;

    for (int k = 0; k < ch; k++) {
        double g = start_gain;
        for (int f = 0; f < frames; f++) {
            g += step;
            double v = (double)block[f * ch + k] * g;
            for (int b = 0; b < MQ_MAX_BANDS; b++) {
                if (!(c->eq_active_mask & (1u << b)))
                    continue;
                const mq_bqd *q = &c->eq[b];
                double y = q->b0 * v + s->eq_z1[b][k];
                s->eq_z1[b][k] = q->b1 * v - q->a1 * y + s->eq_z2[b][k];
                s->eq_z2[b][k] = q->b2 * v - q->a2 * y;
                v = y;
            }
            block[f * ch + k] = (float)v;
        }
    }
    s->eq_gain_cur = target_gain;
}

void mq_flush_eq_state(mq_state *s)
{
    for (int b = 0; b < MQ_MAX_BANDS; b++) {
        for (int k = 0; k < s->channels; k++) {
            s->eq_z1[b][k] = mq_flush_d(s->eq_z1[b][k]);
            s->eq_z2[b][k] = mq_flush_d(s->eq_z2[b][k]);
        }
    }
}
