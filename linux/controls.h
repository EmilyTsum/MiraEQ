/* The plugin's control values (one float per control, enum mq_control order from ports.h) as engine
 * settings. Shared by the LV2 plugin and the offline renderer so both read controls the same way. */
#ifndef J813_MIRAEQ_CONTROLS_H
#define J813_MIRAEQ_CONTROLS_H

#include "dsp.h"
#include "ports.h"

/* Sanitize a control value against its schema bounds and type flags. */
float mq_control_sanitize(int idx, float value, float fallback);

/* v: MQC_NUM_INPUTS values, e.g. mq_port_defaults or mq_rich_defaults. */
void mq_params_from_controls(mq_params *p, const float *v);

/* Index of the control called `name` (its LV2 symbol), or -1. */
int mq_control_index(const char *name);

/* Parse "NAME=VALUE" into validated index and sanitized value. Returns 0 on success, -1 on error. */
int mq_control_parse_assignment(const char *arg, int *out_idx, float *out_val);

#endif
