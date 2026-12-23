/* Swift-parity MiraEQ stages: compiled with -ffp-contract=off -fno-fast-math. */
#include "dsp_internal.h"

static float fminf_(float a, float b) { return b < a ? b : a; }
static float fmaxf_(float a, float b) { return b > a ? b : a; }

static float finite_clamped(float v, float def, float lo, float hi)
{
    return fminf_(fmaxf_(isfinite(v) ? v : def, lo), hi);
}

static float linear_gain(float reduction_db) { return powf(10, -fmaxf_(reduction_db, 0) / 20); }

static float smoothstep_(float e0, float e1, float x)
{
    float t = fminf_(fmaxf_((x - e0) / fmaxf_(e1 - e0, 0.0001f), 0), 1);
    return t * t * (3 - 2 * t);
}

void mq_derive_miraeq(mq_config *c, float rate, const mq_params *e)
{
    c->bh_amount = finite_clamped(e->harmonics_amount, 0, 0, 20);
    c->bh_cutoff = finite_clamped(e->harmonics_cutoff, 135, 50, 260);
    float cutoff = finite_clamped(e->harmonics_speaker_cutoff, 135, 40, 260);
    c->bh_speaker_cutoff = cutoff;
    c->bh_lowpass = mq_lowpass_biquad(rate, cutoff, 0.707f);
    c->bh_bandpass = mq_bandpass_biquad(rate, fminf_(fmaxf_(cutoff * 2.828f, 90), rate * 0.42f), 1.414f);
    c->bh_dc_pole = expf(-2 * SWIFT_FLOAT_PI * 20 / rate);
    c->bh_env_attack = 1 - expf(-1 / (rate * 0.005f));
    c->bh_env_release = 1 - expf(-1 / (rate * 0.080f));

    c->bf_amount = finite_clamped(e->focus_amount, 0, 0, 100);
    c->bf_threshold_db = finite_clamped(e->focus_threshold, -18, -40, -6);
    c->bf_max_highcut_db = finite_clamped(e->focus_highcut, 7, 1, 12);
    c->bf_max_highcut_gain = linear_gain(c->bf_amount / 100 * fminf_(fmaxf_(c->bf_max_highcut_db, 1), 12));
    c->bf_alpha = mq_one_pole_alpha(2650 - c->bf_amount / 100 * 950, rate, 0.02f, 0.45f);

    c->leg_amount = finite_clamped(e->guard_amount, 0, 0, 80);
    c->leg_threshold_db = finite_clamped(e->guard_threshold, -18, -36, -6);
    c->leg_threshold_linear = linear_gain(-fminf_(fmaxf_(c->leg_threshold_db, -36), -6));
    c->leg_cutoff = finite_clamped(e->guard_cutoff, 180, 90, 260);
    c->leg_ratio = finite_clamped(e->guard_ratio, 4, 1.5f, 12);
    c->leg_max_reduction_db = finite_clamped(e->guard_maxreduction, 5, 1, 10);
    c->leg_max_reduction_gain = linear_gain(fminf_(fmaxf_(c->leg_max_reduction_db, 1), 10));
    c->leg_alpha = mq_one_pole_alpha(fminf_(fmaxf_(c->leg_cutoff, 90), 260), rate, 0.003f, 0.12f);

    c->loud_amount = finite_clamped(e->loudness, 0, 0, 100);
    c->loud_alpha = mq_one_pole_alpha(180, rate, 0.003f, 0.12f);
}

static void apply_loudness(mq_state *s, float *x, int frames, int channels, float volume)
{
    const mq_config *c = &s->cfg;
    if (!(frames > 0 && channels > 0 && c->loud_amount > 0.0001f))
        return;
    float depth = 1 - smoothstep_(0.25f, 0.85f, volume);
    float boost = fminf_(fmaxf_(c->loud_amount / 100, 0), 1) * depth;
    if (!(boost > 0.0001f))
        return;
    float alpha = c->loud_alpha;
    for (int f = 0; f < frames; f++)
        for (int ch = 0; ch < channels; ch++) {
            int i = f * channels + ch;
            float input = x[i];
            float low = s->loud_lp[ch] + alpha * (input - s->loud_lp[ch]);
            s->loud_lp[ch] = low;
            x[i] = input + low * boost;
        }
}

void mq_apply_harmonics(mq_state *s, float *x, int frames, int channels)
{
    const mq_config *c = &s->cfg;
    if (!(c->bh_amount > 0.0001f))
        return;
    float amount = fminf_(fmaxf_(c->bh_amount / 100, 0), 1);
    float amount_gain = amount * 0.90f;
    mq_bqf lp = c->bh_lowpass, bp = c->bh_bandpass;
    float dc_pole = c->bh_dc_pole, attack = c->bh_env_attack, release = c->bh_env_release;
    for (int f = 0; f < frames; f++)
        for (int ch = 0; ch < channels; ch++) {
            int i = f * channels + ch;
            float input = x[i];
            float low_stage1 = lp.b0 * input + s->bh_lp1[ch];
            s->bh_lp1[ch] = lp.b1 * input - lp.a1 * low_stage1 + s->bh_lp2[ch];
            s->bh_lp2[ch] = lp.b2 * input - lp.a2 * low_stage1;

            float low = lp.b0 * low_stage1 + s->bh_lps2_1[ch];
            s->bh_lps2_1[ch] = lp.b1 * low_stage1 - lp.a1 * low + s->bh_lps2_2[ch];
            s->bh_lps2_2[ch] = lp.b2 * low_stage1 - lp.a2 * low;

            float detector = fabsf(low);
            float envelope = s->bh_env[ch];
            float smoothing = detector > envelope ? attack : release;
            envelope += (detector - envelope) * smoothing;
            s->bh_env[ch] = envelope;

            float normalized = fminf_(fmaxf_(low / fmaxf_(envelope, 0.000001f), -1), 1);
            float n2 = normalized * normalized;
            float n3 = n2 * normalized;
            float second = 2 * n2;
            float third = 4 * n3 - 3 * normalized;
            float generated = (second + 0.5f * third) * envelope;

            float dc_blocked = generated - s->bh_dc_in[ch] + dc_pole * s->bh_dc_out[ch];
            s->bh_dc_in[ch] = generated;
            s->bh_dc_out[ch] = dc_blocked;

            float harmonic = bp.b0 * dc_blocked + s->bh_bp1[ch];
            s->bh_bp1[ch] = bp.b1 * dc_blocked - bp.a1 * harmonic + s->bh_bp2[ch];
            s->bh_bp2[ch] = bp.b2 * dc_blocked - bp.a2 * harmonic;

            x[i] = input + harmonic * amount_gain;
        }
}

static void apply_bass_focus(mq_state *s, float *x, int frames, int channels, float volume)
{
    const mq_config *c = &s->cfg;
    if (!(frames > 0 && channels > 0 && c->bf_amount > 0.0001f)) {
        s->bf_envelope *= 0.98f;
        s->bf_current_high_gain += (1 - s->bf_current_high_gain) * 0.16f;
        return;
    }
    float target = smoothstep_(0.58f, 0.92f, volume);
    float smoothing = target > s->bf_envelope ? 0.16f : 0.025f;
    s->bf_envelope += (target - s->bf_envelope) * smoothing;

    float target_high = 1 + (c->bf_max_highcut_gain - 1) * s->bf_envelope;
    float gain_smoothing = target_high < s->bf_current_high_gain ? 0.16f : 0.025f;
    s->bf_current_high_gain += (target_high - s->bf_current_high_gain) * gain_smoothing;
    float high_gain = fminf_(fmaxf_(s->bf_current_high_gain, c->bf_max_highcut_gain), 1);
    float alpha = c->bf_alpha;
    for (int f = 0; f < frames; f++)
        for (int ch = 0; ch < channels; ch++) {
            int i = f * channels + ch;
            float input = x[i];
            float low = s->bf_lp[ch] + alpha * (input - s->bf_lp[ch]);
            s->bf_lp[ch] = low;
            x[i] = low + (input - low) * high_gain;
        }
}

static void apply_low_end_guard(mq_state *s, float *x, int frames, int channels, float volume)
{
    const mq_config *c = &s->cfg;
    if (!(frames > 0 && channels > 0 && c->leg_amount > 0.0001f)) {
        s->leg_current_low_gain += (1 - s->leg_current_low_gain) * 0.06f;
        return;
    }
    float activation = smoothstep_(0.86f, 1.0f, volume);
    float amount = fminf_(fmaxf_(c->leg_amount / 100, 0), 1) * activation;
    if (!(amount > 0.0001f)) {
        s->leg_current_low_gain += (1 - s->leg_current_low_gain) * 0.08f;
        return;
    }
    float alpha = c->leg_alpha;
    float low_gain = fminf_(fmaxf_(s->leg_current_low_gain, c->leg_max_reduction_gain), 1);
    float low_peak = 0;
    for (int f = 0; f < frames; f++)
        for (int ch = 0; ch < channels; ch++) {
            int i = f * channels + ch;
            float input = x[i];
            float low = s->leg_lp[ch] + alpha * (input - s->leg_lp[ch]);
            s->leg_lp[ch] = low;
            low_peak = fmaxf_(low_peak, fabsf(low));
            x[i] = (input - low) + low * low_gain;
        }
    float threshold = fmaxf_(c->leg_threshold_linear, 0.000001f);
    float ratio = fminf_(fmaxf_(c->leg_ratio, 1.5f), 12);
    float over = fmaxf_((low_peak - threshold) / threshold, 0);
    float compression = fmaxf_(0, 1 - 1 / ratio);
    float target = fmaxf_(1 / (1 + over * compression * amount), c->leg_max_reduction_gain);
    float smoothing = target < s->leg_current_low_gain ? 0.32f : 0.055f;
    s->leg_current_low_gain += (target - s->leg_current_low_gain) * smoothing;
}

void mq_flush_miraeq_state(mq_state *s)
{
    for (int ch = 0; ch < s->channels; ch++) {
        s->loud_lp[ch] = mq_flush_f(s->loud_lp[ch]);
        s->bh_lp1[ch] = mq_flush_f(s->bh_lp1[ch]);
        s->bh_lp2[ch] = mq_flush_f(s->bh_lp2[ch]);
        s->bh_lps2_1[ch] = mq_flush_f(s->bh_lps2_1[ch]);
        s->bh_lps2_2[ch] = mq_flush_f(s->bh_lps2_2[ch]);
        s->bh_bp1[ch] = mq_flush_f(s->bh_bp1[ch]);
        s->bh_bp2[ch] = mq_flush_f(s->bh_bp2[ch]);
        s->bh_dc_in[ch] = mq_flush_f(s->bh_dc_in[ch]);
        s->bh_dc_out[ch] = mq_flush_f(s->bh_dc_out[ch]);
        s->bh_env[ch] = mq_flush_f(s->bh_env[ch]);
        s->bf_lp[ch] = mq_flush_f(s->bf_lp[ch]);
        s->leg_lp[ch] = mq_flush_f(s->leg_lp[ch]);
    }
}

void mq_custom_block_internal(mq_state *s, float *x, int frames, float volume, int with_harmonics)
{
    int ch = s->channels;
    for (int i = 0; i < frames * ch; i++)
        if (!isfinite(x[i]))
            x[i] = 0.0f;
    volume = isfinite(volume) ? fminf_(fmaxf_(volume, 0), 1) : 0.60f;
    apply_loudness(s, x, frames, ch, volume);
    if (with_harmonics)
        mq_apply_harmonics(s, x, frames, ch);
    apply_bass_focus(s, x, frames, ch, volume);
    apply_low_end_guard(s, x, frames, ch, volume);
}

void mq_custom_block(mq_state *s, float *x, int frames, float volume)
{
    mq_custom_block_internal(s, x, frames, volume, 1);
}
