#ifndef ACCU64_RUN_OPTIONS_H
#define ACCU64_RUN_OPTIONS_H

#include <stdbool.h>
#include <stdint.h>

enum { ACCU_RUN_FIELDS = 8 };
struct accu_run_choice { const char *label; uint32_t value; };
/* Override a numeric range when another field has the indicated value. */
struct accu_run_limit { unsigned field; uint32_t value, min, max; };
struct accu_run_field {
    const char *label, *unit;
    const struct accu_run_choice *choices;
    unsigned choice_count, shift;
    uint32_t initial, min, max;
    const struct accu_run_limit *limits;
    unsigned limit_count;
};
struct accu_run_profile {
    const char *label, *hint;
    uint32_t base;
    uint8_t fields; /* One bit per enabled field. */
};
struct accu_run_schema {
    const char *title;
    const struct accu_run_field *fields;
    unsigned field_count;
    const struct accu_run_profile *profiles;
    unsigned profile_count;
};
struct accu_run_form {
    const struct accu_run_schema *schema;
    uint32_t values[ACCU_RUN_FIELDS];
    unsigned profile;
};

void accu_run_form_init(struct accu_run_form *, const struct accu_run_schema *);
void accu_run_form_bounds(const struct accu_run_form *, unsigned field, uint32_t *min, uint32_t *max);
void accu_run_form_profile(struct accu_run_form *, int direction);
void accu_run_form_change(struct accu_run_form *, unsigned field, int delta);
uint32_t accu_run_form_encode(const struct accu_run_form *);
const char *accu_run_form_choice(const struct accu_run_form *, unsigned field);

#endif
