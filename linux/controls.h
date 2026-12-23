/* The plugin's control values (one float per control, enum mq_control order from ports.h) as engine
 * settings. Shared by the LV2 plugin and the offline renderer so both read controls the same way. */
#ifndef J813_MIRAEQ_CONTROLS_H
#define J813_MIRAEQ_CONTROLS_H

#include <errno.h>
#include <math.h>
#include <stdlib.h>

#include "dsp.h"
#include "ports.h"

/* Sanitize a control value against its schema bounds and type flags. */
float mq_control_sanitize(int idx, float value, float fallback);

/* Toggle controls use the same 0/1 threshold everywhere. */
static inline int mq_control_is_enabled(float value) { return value >= 0.5f; }

/* Parse one finite float token (no trailing text). Returns 0 on success, -1 on error. */
static inline int mq_parse_float(const char *text, float *out)
{
    if (!text || *text == '\0' || !out)
        return -1;
    errno = 0;
    char *end = NULL;
    float v = strtof(text, &end);
    if (end == text || *end != '\0' || errno == ERANGE || !isfinite(v))
        return -1;
    *out = v;
    return 0;
}

/* v: MQC_NUM_INPUTS values, e.g. mq_port_defaults or mq_rich_defaults. */
void mq_params_from_controls(mq_params *p, const float *v);

/* Index of the control called `name` (its LV2 symbol), or -1. */
int mq_control_index(const char *name);

/* Parse "NAME=VALUE" into validated index and sanitized value. Returns 0 on success, -1 on error. */
int mq_control_parse_assignment(const char *arg, int *out_idx, float *out_val);

#endif
