/* MiraEQ speaker engine for Linux: modular C implementation of MiraEQ's DSP chain.
 *
 *   Loudness -> [Bass Harmonics] -> Bass Focus -> Low End Guard -> 12-band EQ
 *            -> [Bass Harmonics (if harmonics_after_eq)] -> 3-band LR4 Multiband Limiter -> Peak Limiter
 *
 * Latency is always 2 * lookahead frames (multiband delay + peak limiter delay), active or bypassed.
 */
#ifndef J813_MIRAEQ_DSP_H
#define J813_MIRAEQ_DSP_H

#include <stdint.h>

#define MQ_MAX_CHANNELS 12
#define MQ_MAX_BANDS 12
#define MQ_BLOCK 128
#define MQ_MAX_LOOKAHEAD 4096
#define MQ_DQ_CAP 8192
#define MQ_DQ_MASK (MQ_DQ_CAP - 1)
#define MQ_MB_BANDS 3

enum mq_band_type { MQ_OFF = 0, MQ_PK = 1, MQ_HP = 2, MQ_LP = 3, MQ_LSC = 4, MQ_HSC = 5 };

typedef struct {
    float loudness;
    float harmonics_amount;
    float harmonics_cutoff;
    float harmonics_speaker_cutoff;
    float focus_amount;
    float focus_threshold;
    float focus_highcut;
    float guard_amount;
    float guard_threshold;
    float guard_cutoff;
    float guard_ratio;
    float guard_maxreduction;
    float preamp;
    int band_type[MQ_MAX_BANDS];
    float band_freq[MQ_MAX_BANDS];
    float band_gain[MQ_MAX_BANDS];
    float band_bw[MQ_MAX_BANDS];
    float limiter_attack;
    float limiter_release;
    float limiter_ceiling;
    int harmonics_after_eq;
    int mb_enabled;
    float mb_xover[MQ_MB_BANDS - 1];
    float mb_threshold[MQ_MB_BANDS];
    float mb_release[MQ_MB_BANDS];
} mq_params;

typedef struct { float b0, b1, b2, a1, a2; } mq_bqf;
typedef struct { double b0, b1, b2, a1, a2; } mq_bqd;

typedef struct {
    float rate;
    float bh_amount, bh_cutoff, bh_speaker_cutoff;
    mq_bqf bh_lowpass, bh_bandpass;
    float bh_dc_pole, bh_env_attack, bh_env_release;
    float bf_amount, bf_threshold_db, bf_max_highcut_db, bf_max_highcut_gain, bf_alpha;
    float leg_amount, leg_threshold_db, leg_threshold_linear, leg_cutoff, leg_ratio;
    float leg_max_reduction_db, leg_max_reduction_gain, leg_alpha;
    float loud_amount, loud_alpha;
    /* EQ: fixed-slot array indexed 0..MQ_MAX_BANDS-1 (no compaction) */
    uint16_t eq_active_mask;
    int eq_band_type[MQ_MAX_BANDS];
    mq_bqd eq[MQ_MAX_BANDS];
    double eq_gain;
    /* limiter */
    int lookahead;
    double release_coef;
    float ceiling;
    /* j813 additions */
    int harmonics_after_eq;
    int mb_enabled;
    mq_bqd xo_lp1, xo_hp1, xo_lp2, xo_hp2, xo_ap2;
    float mb_threshold[MQ_MB_BANDS];
    double mb_release_coef[MQ_MB_BANDS];
} mq_config;

typedef struct {
    float req[MQ_DQ_CAP];
    int64_t req_at[MQ_DQ_CAP];
    int dq_head, dq_len;
    double box[MQ_MAX_LOOKAHEAD + 1];
    double box_sum;
    double env;
} mq_lim;

typedef struct {
    int channels;
    mq_config cfg;
    /* MiraEQ stages */
    float loud_lp[MQ_MAX_CHANNELS];
    float bh_lp1[MQ_MAX_CHANNELS], bh_lp2[MQ_MAX_CHANNELS];
    float bh_lps2_1[MQ_MAX_CHANNELS], bh_lps2_2[MQ_MAX_CHANNELS];
    float bh_bp1[MQ_MAX_CHANNELS], bh_bp2[MQ_MAX_CHANNELS];
    float bh_dc_in[MQ_MAX_CHANNELS], bh_dc_out[MQ_MAX_CHANNELS], bh_env[MQ_MAX_CHANNELS];
    float bf_lp[MQ_MAX_CHANNELS];
    float leg_lp[MQ_MAX_CHANNELS];
    float bf_envelope, bf_current_high_gain;
    float leg_current_low_gain;
    /* EQ state */
    double eq_z1[MQ_MAX_BANDS][MQ_MAX_CHANNELS], eq_z2[MQ_MAX_BANDS][MQ_MAX_CHANNELS];
    double eq_gain_cur;
    /* Multiband limiter */
    double xo_z[9][MQ_MAX_CHANNELS][2];
    float mb_delay[MQ_MAX_LOOKAHEAD + 1][MQ_MB_BANDS][MQ_MAX_CHANNELS];
    mq_lim mb_lim[MQ_MB_BANDS];
    /* Peak limiter */
    float delay[MQ_MAX_LOOKAHEAD + 1][MQ_MAX_CHANNELS];
    mq_lim lim;
    /* Latency-matched bypass dry delay (2 * MQ_MAX_LOOKAHEAD) */
    float dry_delay[2 * MQ_MAX_LOOKAHEAD + 1][MQ_MAX_CHANNELS];
    int dry_pos;
    float bypass_mix;
    int delay_pos;
    int64_t n;
    float limiter_gain_min;
    float mb_gain_min[MQ_MB_BANDS];
} mq_state;

int mq_init(mq_state *s, int channels, float rate, const mq_params *p);
void mq_configure(mq_state *s, const mq_params *p);
void mq_reset(mq_state *s);
int mq_latency(const mq_state *s);

void mq_process(mq_state *s, const float *const *in, float *const *out, int frames, float volume);
void mq_process_ex(mq_state *s, const float *const *in, float *const *out, int frames, float volume, int enabled);
void mq_custom_block(mq_state *s, float *interleaved, int frames, float volume);

#endif
