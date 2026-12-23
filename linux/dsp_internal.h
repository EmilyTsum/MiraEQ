#ifndef J813_MIRAEQ_DSP_INTERNAL_H
#define J813_MIRAEQ_DSP_INTERNAL_H

#include <math.h>
#include "dsp.h"

#define SWIFT_FLOAT_PI 0x1.921fb4p+1f

static inline float mq_flush_f(float x)
{
    return (!isfinite(x) || fabsf(x) < 1e-25f) ? 0.0f : x;
}

static inline double mq_flush_d(double x)
{
    return (!isfinite(x) || fabs(x) < 1e-30) ? 0.0 : x;
}

static inline double mq_bq_d(const mq_bqd *q, double z[2], double x)
{
    double y = q->b0 * x + z[0];
    z[0] = q->b1 * x - q->a1 * y + z[1];
    z[1] = q->b2 * x - q->a2 * y;
    return y;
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
