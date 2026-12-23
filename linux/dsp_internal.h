#ifndef J813_MIRAEQ_DSP_INTERNAL_H
#define J813_MIRAEQ_DSP_INTERNAL_H

#include <math.h>
#include "dsp.h"

#define SWIFT_FLOAT_PI 0x1.921fb4p+1f

static inline float mq_minf(float a, float b) { return b < a ? b : a; }
static inline float mq_maxf(float a, float b) { return b > a ? b : a; }
static inline float mq_clampf(float v, float lo, float hi) { return mq_minf(mq_maxf(v, lo), hi); }
static inline float mq_finite_clamped(float v, float def, float lo, float hi)
{
    return mq_clampf(isfinite(v) ? v : def, lo, hi);
}

static inline double mq_mind(double a, double b) { return b < a ? b : a; }
static inline double mq_maxd(double a, double b) { return b > a ? b : a; }
static inline double mq_clampd(double v, double lo, double hi) { return mq_mind(mq_maxd(v, lo), hi); }
static inline double mq_finite_clamped_d(double v, double def, double lo, double hi)
{
    return isfinite(v) ? mq_clampd(v, lo, hi) : def;
}

static inline float mq_sanitize_sample(float x)
{
    return isfinite(x) ? x : 0.0f;
}

static inline float mq_flush_f(float x)
{
    return (!isfinite(x) || fabsf(x) < 1e-25f) ? 0.0f : x;
}

static inline double mq_flush_d(double x)
{
    return (!isfinite(x) || fabs(x) < 1e-30) ? 0.0 : x;
}

static inline float mq_onepole_step(float *state, float input, float alpha)
{
    float y = *state + alpha * (input - *state);
    *state = y;
    return y;
}

static inline float mq_bq_step_f(const mq_bqf *q, float *z1, float *z2, float x)
{
    float y = q->b0 * x + *z1;
    *z1 = q->b1 * x - q->a1 * y + *z2;
    *z2 = q->b2 * x - q->a2 * y;
    return y;
}

static inline double mq_bq_step_d(const mq_bqd *q, double *z1, double *z2, double x)
{
    double y = q->b0 * x + *z1;
    *z1 = q->b1 * x - q->a1 * y + *z2;
    *z2 = q->b2 * x - q->a2 * y;
    return y;
}

static inline double mq_bq_d(const mq_bqd *q, double z[2], double x)
{
    return mq_bq_step_d(q, &z[0], &z[1], x);
}

/* dsp_biquad.c */
mq_bqf mq_lowpass_biquad(float rate, float cutoff, float q);
mq_bqf mq_bandpass_biquad(float rate, float center, float q);
float mq_one_pole_alpha(float cutoff, float rate, float lo, float hi);
mq_bqd mq_eq_band(int type, double rate, double f, double gain, double bw);
mq_bqd mq_allpass_band(double rate, double f);

/* dsp_miraeq.c (compiled with -ffp-contract=off -fno-fast-math for Swift parity) */
void mq_derive_miraeq(mq_config *c, float rate, const mq_params *e);
void mq_apply_harmonics(mq_state *s, float *x, int frames, int channels);
void mq_custom_block_internal(mq_state *s, float *x, int frames, float volume, int with_harmonics);
void mq_flush_miraeq_state(mq_state *s);

/* dsp_eq.c */
void mq_derive_eq(mq_config *c, float rate, const mq_params *e);
void mq_process_eq_block(mq_state *s, float *block, int frames);
void mq_flush_eq_state(mq_state *s);

/* dsp_limiter.c */
void mq_derive_limiter(mq_config *c, float rate, const mq_params *e);
void mq_lim_reset(mq_lim *l, int lookahead);
float mq_lim_step(mq_lim *l, int L, int slot, double release_coef, float ceiling, float peak, int64_t n);
void mq_multiband_frame(mq_state *s, float *frame, int slot);
void mq_flush_xo_state(mq_state *s);

#endif
