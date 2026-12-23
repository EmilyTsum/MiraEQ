/* Offline renderer: interleaved float32 on stdin -> stdout, through the same engine as the plugin. */
#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "controls.h"

static int usage(const char *argv0, int code)
{
    FILE *out = code == 0 ? stdout : stderr;
    fprintf(out,
        "usage: %s [--rich] [--set NAME=VALUE]... [--custom-only] [--volume V] [--rate HZ]\n"
        "          [--channels N] [--dump-config] [--list-controls] [--quiet] [--help]\n",
        argv0);
    return code;
}

static int parse_float_arg(const char *s, float *out)
{
    if (!s || *s == '\0')
        return -1;
    errno = 0;
    char *end = NULL;
    float v = strtof(s, &end);
    if (end == s || *end != '\0' || errno == ERANGE || !isfinite(v))
        return -1;
    *out = v;
    return 0;
}

static int parse_int_arg(const char *s, int *out, int lo, int hi)
{
    if (!s || *s == '\0')
        return -1;
    errno = 0;
    char *end = NULL;
    long v = strtol(s, &end, 10);
    if (end == s || *end != '\0' || errno == ERANGE || v < lo || v > hi)
        return -1;
    *out = (int)v;
    return 0;
}

static void dump_config(const mq_params *p)
{
    static const char *names[] = { "off", "PK", "HP", "LP", "LSC", "HSC" };
    printf("loudness %g\n", p->loudness);
    printf("harmonics %g cutoff %g speaker %g\n", p->harmonics_amount, p->harmonics_cutoff, p->harmonics_speaker_cutoff);
    printf("focus %g threshold %g highcut %g\n", p->focus_amount, p->focus_threshold, p->focus_highcut);
    printf("guard %g threshold %g cutoff %g ratio %g maxreduction %g\n", p->guard_amount, p->guard_threshold,
           p->guard_cutoff, p->guard_ratio, p->guard_maxreduction);
    printf("preamp %g\n", p->preamp);
    for (int b = 0; b < MQ_MAX_BANDS; b++)
        if (p->band_type[b] > MQ_OFF && p->band_type[b] <= MQ_HSC)
            printf("band %s %g %g %g on\n", names[p->band_type[b]], p->band_freq[b], p->band_gain[b], p->band_bw[b]);
    printf("j813 harmonics_after_eq %d\n", p->harmonics_after_eq);
    printf("j813 multiband %s crossover %g %g threshold %g %g %g release_ms %g %g %g\n",
           p->mb_enabled ? "on" : "off", p->mb_xover[0], p->mb_xover[1],
           p->mb_threshold[0], p->mb_threshold[1], p->mb_threshold[2],
           p->mb_release[0] * 1000, p->mb_release[1] * 1000, p->mb_release[2] * 1000);
}

int main(int argc, char **argv)
{
    int custom_only = 0, channels = 2, dump = 0, quiet = 0;
    float rate = 48000.0f;
    float controls[MQC_NUM_INPUTS];
    memcpy(controls, mq_port_defaults, sizeof controls);

    /* Pass 1: base profile (--rich) and help/list-controls */
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-h") || !strcmp(argv[i], "--help"))
            return usage(argv[0], 0);
        if (!strcmp(argv[i], "--list-controls")) {
            for (int c = 0; c < MQC_NUM_INPUTS; c++)
                printf("%s\t[%g, %g]\tdefault=%g\n",
                       mq_control_descs[c].symbol,
                       mq_control_descs[c].min_val,
                       mq_control_descs[c].max_val,
                       mq_control_descs[c].default_val);
            return 0;
        }
        if (!strcmp(argv[i], "--rich"))
            memcpy(controls, mq_rich_defaults, sizeof controls);
    }

    /* Pass 2: flags and --set overrides */
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i], *next = i + 1 < argc ? argv[i + 1] : NULL;
        if (!strcmp(a, "--rich")) {
            continue;
        } else if (!strcmp(a, "--set")) {
            if (!next) {
                fprintf(stderr, "%s: --set requires NAME=VALUE\n", argv[0]);
                return 2;
            }
            int idx = -1;
            float val = 0.0f;
            if (mq_control_parse_assignment(next, &idx, &val) != 0) {
                fprintf(stderr, "%s: invalid control assignment in --set %s\n", argv[0], next);
                return 2;
            }
            controls[idx] = val;
            i++;
        } else if (!strcmp(a, "--custom-only")) {
            custom_only = 1;
        } else if (!strcmp(a, "--volume")) {
            float v = 0.0f;
            if (!next || parse_float_arg(next, &v) != 0) {
                fprintf(stderr, "%s: invalid --volume\n", argv[0]);
                return 2;
            }
            controls[MQC_VOLUME] = mq_control_sanitize(MQC_VOLUME, v, mq_port_defaults[MQC_VOLUME]);
            i++;
        } else if (!strcmp(a, "--rate")) {
            if (!next || parse_float_arg(next, &rate) != 0 || rate < 8000.0f || rate > 768000.0f) {
                fprintf(stderr, "%s: invalid --rate (8000..768000)\n", argv[0]);
                return 2;
            }
            i++;
        } else if (!strcmp(a, "--channels")) {
            if (!next || parse_int_arg(next, &channels, 1, MQ_MAX_CHANNELS) != 0) {
                fprintf(stderr, "%s: invalid --channels (1..%d)\n", argv[0], MQ_MAX_CHANNELS);
                return 2;
            }
            i++;
        } else if (!strcmp(a, "--dump-config")) {
            dump = 1;
        } else if (!strcmp(a, "--quiet") || !strcmp(a, "-q")) {
            quiet = 1;
        } else {
            fprintf(stderr, "%s: unknown option %s\n", argv[0], a);
            return usage(argv[0], 2);
        }
    }

    mq_params p;
    mq_params_from_controls(&p, controls);
    if (dump) {
        dump_config(&p);
        return 0;
    }

    mq_state *s = calloc(1, sizeof *s);
    if (!s) {
        fprintf(stderr, "%s: out of memory\n", argv[0]);
        return 1;
    }
    if (mq_init(s, channels, rate, &p) != 0) {
        fprintf(stderr, "%s: mq_init failed (channels=%d, rate=%g)\n", argv[0], channels, rate);
        free(s);
        return 2;
    }

    float volume = controls[MQC_VOLUME];
    int enabled = controls[MQC_ENABLED] >= 0.5f;

    float buf[MQ_BLOCK * MQ_MAX_CHANNELS];
    float planar[MQ_MAX_CHANNELS][MQ_BLOCK];
    const float *in[MQ_MAX_CHANNELS];
    float *out[MQ_MAX_CHANNELS];
    for (int k = 0; k < channels; k++)
        in[k] = out[k] = planar[k];

    size_t n;
    while ((n = fread(buf, sizeof(float) * (size_t)channels, MQ_BLOCK, stdin)) > 0) {
        if (custom_only) {
            if (enabled)
                mq_custom_block(s, buf, (int)n, volume);
        } else {
            for (size_t f = 0; f < n; f++)
                for (int k = 0; k < channels; k++)
                    planar[k][f] = buf[f * (size_t)channels + (size_t)k];
            mq_process_ex(s, in, out, (int)n, volume, enabled);
            for (size_t f = 0; f < n; f++)
                for (int k = 0; k < channels; k++)
                    buf[f * (size_t)channels + (size_t)k] = planar[k][f];
        }
        if (fwrite(buf, sizeof(float) * (size_t)channels, n, stdout) != n) {
            perror("fwrite");
            free(s);
            return 1;
        }
    }
    if (ferror(stdin)) {
        perror("fread");
        free(s);
        return 1;
    }
    if (fflush(stdout) != 0 || ferror(stdout)) {
        perror("fflush");
        free(s);
        return 1;
    }

    if (!quiet) {
        if (custom_only) {
            fprintf(stderr, "custom-only (%zu-channel, rate %g)\n", (size_t)channels, rate);
        } else {
            fprintf(stderr, "latency %d frames, min limiter gain %.4f", mq_latency(s), s->limiter_gain_min);
            if (s->cfg.mb_enabled)
                fprintf(stderr, ", multiband min gains %.4f %.4f %.4f",
                        s->mb_gain_min[0], s->mb_gain_min[1], s->mb_gain_min[2]);
            fprintf(stderr, "\n");
        }
    }
    free(s);
    return 0;
}
