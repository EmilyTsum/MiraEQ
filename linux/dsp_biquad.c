#include "dsp_internal.h"

static float fminf_s(float a, float b) { return b < a ? b : a; }
static float fmaxf_s(float a, float b) { return b > a ? b : a; }

mq_bqf mq_lowpass_biquad(float rate, float cutoff, float q)
{
    float c = fminf_s(fmaxf_s(cutoff, 20.0f), rate * 0.45f);
    float omega = 2.0f * SWIFT_FLOAT_PI * c / rate;
    float sn = sinf(omega), cs = cosf(omega);
    float alpha = sn / (2.0f * fmaxf_s(q, 0.1f));
    float a0 = 1.0f + alpha;
    return (mq_bqf){
        ((1.0f - cs) * 0.5f) / a0,
        (1.0f - cs) / a0,
        ((1.0f - cs) * 0.5f) / a0,
        (-2.0f * cs) / a0,
        (1.0f - alpha) / a0
    };
}

mq_bqf mq_bandpass_biquad(float rate, float center, float q)
{
    float c = fminf_s(fmaxf_s(center, 40.0f), rate * 0.45f);
    float omega = 2.0f * SWIFT_FLOAT_PI * c / rate;
    float sn = sinf(omega), cs = cosf(omega);
    float alpha = sn / (2.0f * fmaxf_s(q, 0.1f));
    float a0 = 1.0f + alpha;
    return (mq_bqf){ alpha / a0, 0.0f, -alpha / a0, (-2.0f * cs) / a0, (1.0f - alpha) / a0 };
}

float mq_one_pole_alpha(float cutoff, float rate, float lo, float hi)
{
    float w = 2.0f * SWIFT_FLOAT_PI * cutoff;
    return fminf_s(fmaxf_s(w / (w + rate), lo), hi);
}

mq_bqd mq_eq_band(int type, double rate, double f, double gain, double bw)
{
    const double pi = 3.14159265358979323846;
    f = fmin(fmax(f, 20.0), fmin(20000.0, rate * 0.45));
    bw = fmin(fmax(bw, 0.05), 5.0);
    gain = fmin(fmax(gain, -96.0), 24.0);
    double w0 = 2.0 * pi * f / rate, cs = cos(w0), sn = sin(w0);
    double A = pow(10.0, gain / 40.0);
    double sinh_arg = fmin(log(2.0) * 0.5 * bw * w0 / fmax(sn, 1e-6), 12.0);
    double alpha_bw = sn * sinh(sinh_arg);
    double alpha_q = sn / (2.0 * sqrt(0.5));
    double b0 = 1.0, b1 = 0.0, b2 = 0.0, a0 = 1.0, a1 = 0.0, a2 = 0.0;
    switch (type) {
    case MQ_PK:
        b0 = 1.0 + alpha_bw * A; b1 = -2.0 * cs; b2 = 1.0 - alpha_bw * A;
        a0 = 1.0 + alpha_bw / A; a1 = -2.0 * cs; a2 = 1.0 - alpha_bw / A;
        break;
    case MQ_HP:
        b0 = (1.0 + cs) * 0.5; b1 = -(1.0 + cs); b2 = (1.0 + cs) * 0.5;
        a0 = 1.0 + alpha_q; a1 = -2.0 * cs; a2 = 1.0 - alpha_q;
        break;
    case MQ_LP:
        b0 = (1.0 - cs) * 0.5; b1 = 1.0 - cs; b2 = (1.0 - cs) * 0.5;
        a0 = 1.0 + alpha_q; a1 = -2.0 * cs; a2 = 1.0 - alpha_q;
        break;
    case MQ_LSC:
    case MQ_HSC: {
        double al = sn * 0.5 * sqrt(2.0), sq = 2.0 * sqrt(A) * al;
        if (type == MQ_LSC) {
            b0 = A * ((A + 1.0) - (A - 1.0) * cs + sq);
            b1 = 2.0 * A * ((A - 1.0) - (A + 1.0) * cs);
            b2 = A * ((A + 1.0) - (A - 1.0) * cs - sq);
            a0 = (A + 1.0) + (A - 1.0) * cs + sq;
            a1 = -2.0 * ((A - 1.0) + (A + 1.0) * cs);
            a2 = (A + 1.0) + (A - 1.0) * cs - sq;
        } else {
            b0 = A * ((A + 1.0) + (A - 1.0) * cs + sq);
            b1 = -2.0 * A * ((A - 1.0) + (A + 1.0) * cs);
            b2 = A * ((A + 1.0) + (A - 1.0) * cs - sq);
            a0 = (A + 1.0) - (A - 1.0) * cs + sq;
            a1 = 2.0 * ((A - 1.0) - (A + 1.0) * cs);
            a2 = (A + 1.0) - (A - 1.0) * cs - sq;
        }
        break;
    }
    default:
        break;
    }
    return (mq_bqd){ b0 / a0, b1 / a0, b2 / a0, a1 / a0, a2 / a0 };
}

mq_bqd mq_allpass_band(double rate, double f)
{
    const double pi = 3.14159265358979323846;
    f = fmin(fmax(f, 20.0), rate * 0.45);
    double w0 = 2.0 * pi * f / rate, cs = cos(w0), alpha = sin(w0) / (2.0 * sqrt(0.5)), a0 = 1.0 + alpha;
    return (mq_bqd){ (1.0 - alpha) / a0, -2.0 * cs / a0, (1.0 + alpha) / a0, -2.0 * cs / a0, (1.0 - alpha) / a0 };
}
