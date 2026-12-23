#include "dsp_internal.h"
#include <string.h>

static void derive_all(mq_config *c, float sample_rate, const mq_params *e)
{
    float rate = (isfinite(sample_rate) && sample_rate >= 8000.0f && sample_rate <= 768000.0f)
        ? sample_rate : 48000.0f;
    c->rate = rate;
    mq_derive_miraeq(c, rate, e);
    mq_derive_eq(c, rate, e);
    mq_derive_limiter(c, rate, e);
}

void mq_reset(mq_state *s)
{
    int ch = s->channels;
    mq_config cfg = s->cfg;
    memset(s, 0, sizeof *s);
    s->channels = ch;
    s->cfg = cfg;
    s->bf_current_high_gain = 1.0f;
    s->leg_current_low_gain = 1.0f;
    s->eq_gain_cur = cfg.eq_gain;
    s->bypass_mix = 1.0f;
    mq_lim_reset(&s->lim, cfg.lookahead);
    s->limiter_gain_min = 1.0f;
    for (int b = 0; b < MQ_MB_BANDS; b++) {
        mq_lim_reset(&s->mb_lim[b], cfg.lookahead);
        s->mb_gain_min[b] = 1.0f;
    }
}

int mq_latency(const mq_state *s)
{
    return 2 * s->cfg.lookahead;
}

int mq_init(mq_state *s, int channels, float rate, const mq_params *p)
{
    if (!s || !p || channels < 1 || channels > MQ_MAX_CHANNELS)
        return -1;
    if (!isfinite(rate) || rate < 8000.0f || rate > 768000.0f)
        return -1;
    memset(s, 0, sizeof *s);
    s->channels = channels;
    derive_all(&s->cfg, rate, p);
    mq_reset(s);
    return 0;
}

void mq_configure(mq_state *s, const mq_params *p)
{
    int old_lookahead = s->cfg.lookahead;
    int old_mb = s->cfg.mb_enabled;
    int old_types[MQ_MAX_BANDS];
    for (int b = 0; b < MQ_MAX_BANDS; b++)
        old_types[b] = s->cfg.eq_band_type[b];

    derive_all(&s->cfg, s->cfg.rate, p);

    for (int b = 0; b < MQ_MAX_BANDS; b++) {
        if (s->cfg.eq_band_type[b] != old_types[b]) {
            for (int k = 0; k < s->channels; k++) {
                s->eq_z1[b][k] = 0.0;
                s->eq_z2[b][k] = 0.0;
            }
        }
    }

    const int L = s->cfg.lookahead;
    if (L != old_lookahead) {
        int clear_L = L > old_lookahead ? L : old_lookahead;
        for (int i = 0; i < clear_L; i++) {
            for (int k = 0; k < s->channels; k++) {
                s->delay[i][k] = 0.0f;
                for (int b = 0; b < MQ_MB_BANDS; b++)
                    s->mb_delay[i][b][k] = 0.0f;
            }
        }
        int clear_dry = 2 * clear_L;
        for (int i = 0; i < clear_dry; i++)
            for (int k = 0; k < s->channels; k++)
                s->dry_delay[i][k] = 0.0f;
        s->delay_pos = 0;
        s->dry_pos = 0;
        mq_lim_reset(&s->lim, L);
        for (int b = 0; b < MQ_MB_BANDS; b++)
            mq_lim_reset(&s->mb_lim[b], L);
    } else if (s->cfg.mb_enabled != old_mb) {
        for (int i = 0; i < L; i++) {
            for (int k = 0; k < s->channels; k++) {
                if (!s->cfg.mb_enabled)
                    s->mb_delay[i][0][k] += s->mb_delay[i][1][k] + s->mb_delay[i][2][k];
                s->mb_delay[i][1][k] = 0.0f;
                s->mb_delay[i][2][k] = 0.0f;
            }
        }
        memset(s->xo_z, 0, sizeof s->xo_z);
        for (int b = 0; b < MQ_MB_BANDS; b++)
            mq_lim_reset(&s->mb_lim[b], L);
    }
}

void mq_process_ex(mq_state *s, const float *const *in, float *const *out, int frames, float volume, int enabled)
{
    const int ch = s->channels;
    const mq_config *c = &s->cfg;
    const int L = c->lookahead;
    const int dry_len = 2 * L;
    const float target_mix = enabled ? 1.0f : 0.0f;
    const float mix_step = 1.0f / (0.010f * c->rate);

    float block[MQ_BLOCK * MQ_MAX_CHANNELS];
    float dry_block[MQ_BLOCK * MQ_MAX_CHANNELS];

    for (int start = 0; start < frames; start += MQ_BLOCK) {
        int n = frames - start < MQ_BLOCK ? frames - start : MQ_BLOCK;
        for (int f = 0; f < n; f++) {
            for (int k = 0; k < ch; k++) {
                float v = in[k][start + f];
                float clean = isfinite(v) ? v : 0.0f;
                block[f * ch + k] = clean;
                dry_block[f * ch + k] = s->dry_delay[s->dry_pos][k];
                s->dry_delay[s->dry_pos][k] = clean;
            }
            if (++s->dry_pos >= dry_len)
                s->dry_pos = 0;
        }

        int run_wet = (target_mix > 0.0f) || (s->bypass_mix > 0.0f);
        if (run_wet) {
            mq_custom_block_internal(s, block, n, volume, !c->harmonics_after_eq);
            mq_process_eq_block(s, block, n);
            if (c->harmonics_after_eq)
                mq_apply_harmonics(s, block, n, ch);

            for (int f = 0; f < n; f++) {
                int slot = s->delay_pos;
                mq_multiband_frame(s, &block[f * ch], slot);
                float peak = 0.0f;
                for (int k = 0; k < ch; k++) {
                    float a = fabsf(block[f * ch + k]);
                    if (a > peak)
                        peak = a;
                }
                float g = mq_lim_step(&s->lim, L, slot, c->release_coef, c->ceiling, peak, s->n);
                if (g < s->limiter_gain_min)
                    s->limiter_gain_min = g;

                if (s->bypass_mix < target_mix)
                    s->bypass_mix = fminf(s->bypass_mix + mix_step, target_mix);
                else if (s->bypass_mix > target_mix)
                    s->bypass_mix = fmaxf(s->bypass_mix - mix_step, target_mix);
                float mix = s->bypass_mix;

                for (int k = 0; k < ch; k++) {
                    float delayed = s->delay[slot][k];
                    s->delay[slot][k] = block[f * ch + k];
                    float wet = delayed * g;
                    float dry = dry_block[f * ch + k];
                    float y = dry + (wet - dry) * mix;
                    out[k][start + f] = isfinite(y) ? y : 0.0f;
                }
                if (++s->delay_pos >= L)
                    s->delay_pos = 0;
                s->n++;
            }

            mq_flush_miraeq_state(s);
            mq_flush_eq_state(s);
            mq_flush_xo_state(s);
        } else {
            for (int f = 0; f < n; f++) {
                for (int k = 0; k < ch; k++) {
                    float dry = dry_block[f * ch + k];
                    out[k][start + f] = isfinite(dry) ? dry : 0.0f;
                }
            }
            s->n += n;
        }
    }
}

void mq_process(mq_state *s, const float *const *in, float *const *out, int frames, float volume)
{
    mq_process_ex(s, in, out, frames, volume, 1);
}
