#include "run_options.h"
#include <assert.h>
#include <stddef.h>

void accu_run_form_bounds(const struct accu_run_form *form, unsigned field, uint32_t *min, uint32_t *max)
{
    const struct accu_run_field *f = &form->schema->fields[field];
    *min = f->min; *max = f->max;
    for (unsigned i = 0; i < f->limit_count; ++i) {
        const struct accu_run_limit *limit = &f->limits[i];
        if (form->values[limit->field] == limit->value) {
            *min = limit->min; *max = limit->max;
            break;
        }
    }
}

static void normalize(struct accu_run_form *form)
{
    for (unsigned i = 0; i < form->schema->field_count; ++i) {
        if (form->schema->fields[i].choice_count)
            continue;
        uint32_t min, max;
        accu_run_form_bounds(form, i, &min, &max);
        if (form->values[i] < min) form->values[i] = min;
        if (form->values[i] > max) form->values[i] = max;
    }
}

void accu_run_form_init(struct accu_run_form *form, const struct accu_run_schema *schema)
{
    assert(schema->field_count <= ACCU_RUN_FIELDS && schema->profile_count);
    *form = (struct accu_run_form){.schema=schema};
    for (unsigned i = 0; i < schema->field_count; ++i)
        form->values[i] = schema->fields[i].initial;
    normalize(form);
}

void accu_run_form_profile(struct accu_run_form *form, int direction)
{
    unsigned count = form->schema->profile_count;
    form->profile = (form->profile + count + direction % (int)count) % count;
    normalize(form);
}

void accu_run_form_change(struct accu_run_form *form, unsigned field, int delta)
{
    const struct accu_run_field *f = &form->schema->fields[field];
    if (f->choice_count) {
        unsigned index = 0;
        while (index + 1 < f->choice_count && f->choices[index].value != form->values[field])
            ++index;
        index = (index + f->choice_count + delta % (int)f->choice_count) % f->choice_count;
        form->values[field] = f->choices[index].value;
    } else {
        uint32_t min, max;
        accu_run_form_bounds(form, field, &min, &max);
        int64_t value = (int64_t)form->values[field] + delta;
        form->values[field] = value < min ? min : value > max ? max : value;
    }
    normalize(form);
}

uint32_t accu_run_form_encode(const struct accu_run_form *form)
{
    const struct accu_run_profile *profile = &form->schema->profiles[form->profile];
    uint32_t value = profile->base;
    for (unsigned i = 0; i < form->schema->field_count; ++i)
        if (profile->fields & (1u << i))
            value |= form->values[i] << form->schema->fields[i].shift;
    return value;
}

const char *accu_run_form_choice(const struct accu_run_form *form, unsigned field)
{
    const struct accu_run_field *f = &form->schema->fields[field];
    for (unsigned i = 0; i < f->choice_count; ++i)
        if (f->choices[i].value == form->values[field])
            return f->choices[i].label;
    return NULL;
}
