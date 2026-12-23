#include "dsp_internal.h"

/* Slots in mq_state.xo_z: each crossover band uses two cascaded biquads. */
enum {
    MQ_XO_LP1_A = 0, MQ_XO_LP1_B,
    MQ_XO_HP1_A, MQ_XO_HP1_B,
    MQ_XO_LP2_A, MQ_XO_LP2_B,
    MQ_XO_HP2_A, MQ_XO_HP2_B,
    MQ_XO_AP2,
    MQ_XO_SLOTS
};
_Static_assert(MQ_XO_SLOTS == 9, "xo_z slot count mismatch");

void mq_derive_limiter(mq_config *c, float rate, const mq_params *e)
{
    double attack = mq_finite_clamped_d(e->limiter_attack, 0.003, 0.001, 0.03);
    double release = mq_finite_clamped_d(e->limiter_release, 0.024, 0.001, 0.06);
    int la = (int)lround(attack * rate);
    c->lookahead = la < 1 ? 1 : la > MQ_MAX_LOOKAHEAD ? MQ_MAX_LOOKAHEAD : la;
    c->release_coef = exp(-1.0 / (release * rate));
    c->ceiling = (isfinite(e->limiter_ceiling) && e->limiter_ceiling >= 0.01f)
        ? fminf(e->limiter_ceiling, 1.0f) : 1.0f;

    c->harmonics_after_eq = e->harmonics_after_eq != 0;
    c->mb_enabled = e->mb_enabled != 0;
    double f1 = mq_finite_clamped_d(e->mb_xover[0], 200.0, 40.0, 1000.0);
    double f2 = mq_finite_clamped_d(e->mb_xover[1], 3000.0, 1000.0, 12000.0);
    f2 = fmax(fmin(f2, rate * 0.45), f1 * 2.0);
    c->xo_lp1 = mq_eq_band(MQ_LP, rate, f1, 0.0, 1.0);
    c->xo_hp1 = mq_eq_band(MQ_HP, rate, f1, 0.0, 1.0);
    c->xo_lp2 = mq_eq_band(MQ_LP, rate, f2, 0.0, 1.0);
    c->xo_hp2 = mq_eq_band(MQ_HP, rate, f2, 0.0, 1.0);
    c->xo_ap2 = mq_allpass_band(rate, f2);
    for (int b = 0; b < MQ_MB_BANDS; b++) {
        float thr = mq_finite_clamped(e->mb_threshold[b], 0.0f, -40.0f, 0.0f);
        double rel = mq_finite_clamped_d(e->mb_release[b], 0.1, 0.005, 0.5);
        c->mb_threshold[b] = powf(10.0f, thr / 20.0f);
        c->mb_release_coef[b] = exp(-1.0 / (rel * rate));
    }
}

void mq_lim_reset(mq_lim *l, int lookahead)
{
    l->dq_head = 0;
    l->dq_len = 0;
    for (int i = 0; i <= MQ_MAX_LOOKAHEAD; i++)
        l->box[i] = 1.0;
    l->box_sum = (double)lookahead;
    l->env = 1.0;
}

float mq_lim_step(mq_lim *l, int L, int slot, double release_coef, float ceiling, float peak, int64_t n)
{
    if (!isfinite(peak) || peak < 0.0f)
        peak = 0.0f;
    float need = peak > ceiling ? ceiling / peak : 1.0f;
    while (l->dq_len > 0) {
        int last = (l->dq_head + l->dq_len - 1) & MQ_DQ_MASK;
        if (l->req[last] >= need)
            l->dq_len--;
        else
            break;
    }
    int tail = (l->dq_head + l->dq_len) & MQ_DQ_MASK;
    l->req[tail] = need;
    l->req_at[tail] = n;
    l->dq_len++;
    while (l->dq_len > 0 && l->req_at[l->dq_head] < n - L) {
        l->dq_head = (l->dq_head + 1) & MQ_DQ_MASK;
        l->dq_len--;
    }
    double wmin = l->dq_len > 0 ? l->req[l->dq_head] : 1.0;
    double released = 1.0 - (1.0 - l->env) * release_coef;
    l->env = wmin < released ? wmin : released;
    if (!isfinite(l->env) || l->env < 0.0)
        l->env = 0.0;
    else if (l->env > 1.0)
        l->env = 1.0;

    double prev_box = l->box[slot];
    l->box[slot] = l->env;
    if (slot == 0) {
        double sum = 0.0;
        for (int i = 0; i < L; i++)
            sum += l->box[i];
        l->box_sum = sum;
    } else {
        l->box_sum += l->env - prev_box;
    }
    float g = (float)(l->box_sum / L);
    if (!isfinite(g) || g < 0.0f)
        return 0.0f;
    return g > 1.0f ? 1.0f : g;
}

static double xo_4th(const mq_bqd *q, double za[2], double zb[2], double x)
{
    return mq_bq_d(q, zb, mq_bq_d(q, za, x));
}

void mq_multiband_frame(mq_state *s, float *frame, int slot)
{
    const mq_config *c = &s->cfg;
    const int ch = s->channels, L = c->lookahead;
    if (!c->mb_enabled) {
        for (int k = 0; k < ch; k++) {
            float d = s->mb_delay[slot][0][k];
            s->mb_delay[slot][0][k] = frame[k];
            frame[k] = d;
        }
        return;
    }

    float band[MQ_MB_BANDS][MQ_MAX_CHANNELS];
    float peak[MQ_MB_BANDS] = { 0 };
    for (int k = 0; k < ch; k++) {
        double x = frame[k];
        double low = xo_4th(&c->xo_lp1, s->xo_z[MQ_XO_LP1_A][k], s->xo_z[MQ_XO_LP1_B][k], x);
        double rest = xo_4th(&c->xo_hp1, s->xo_z[MQ_XO_HP1_A][k], s->xo_z[MQ_XO_HP1_B][k], x);
        double mid = xo_4th(&c->xo_lp2, s->xo_z[MQ_XO_LP2_A][k], s->xo_z[MQ_XO_LP2_B][k], rest);
        double high = xo_4th(&c->xo_hp2, s->xo_z[MQ_XO_HP2_A][k], s->xo_z[MQ_XO_HP2_B][k], rest);
        low = mq_bq_d(&c->xo_ap2, s->xo_z[MQ_XO_AP2][k], low);
        band[0][k] = (float)low;
        band[1][k] = (float)mid;
        band[2][k] = (float)high;
        for (int b = 0; b < MQ_MB_BANDS; b++) {
            float a = fabsf(band[b][k]);
            if (a > peak[b])
                peak[b] = a;
        }
    }

    float g[MQ_MB_BANDS];
    for (int b = 0; b < MQ_MB_BANDS; b++) {
        g[b] = mq_lim_step(&s->mb_lim[b], L, slot, c->mb_release_coef[b], c->mb_threshold[b], peak[b], s->n);
        if (g[b] < s->mb_gain_min[b])
            s->mb_gain_min[b] = g[b];
    }

    for (int k = 0; k < ch; k++) {
        double y = 0.0;
        for (int b = 0; b < MQ_MB_BANDS; b++) {
            y += (double)g[b] * s->mb_delay[slot][b][k];
            s->mb_delay[slot][b][k] = band[b][k];
        }
        frame[k] = (float)y;
    }
}

void mq_flush_xo_state(mq_state *s)
{
    for (int i = 0; i < MQ_XO_SLOTS; i++)
        for (int k = 0; k < s->channels; k++) {
            s->xo_z[i][k][0] = mq_flush_d(s->xo_z[i][k][0]);
            s->xo_z[i][k][1] = mq_flush_d(s->xo_z[i][k][1]);
        }
}
