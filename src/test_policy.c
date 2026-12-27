#include "test_policy.h"
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const struct accu_parameter_range reciprocal_range = {
    ACCU_RECIPROCAL_FORWARD, ACCU_RECIPROCAL_COMPACT, 1, "Forward, reverse, compact",
};
static const struct accu_parameters reciprocal_parameters = {
    .ranges = &reciprocal_range, .range_count = 1,
};
const struct accu_test_meta accu_meta_reciprocal_scope = {.parameters = &reciprocal_parameters};

uint32_t accu_test_selected_argument;
#define argument accu_test_selected_argument

uint32_t accu_test_argument(void) { return argument; }

const struct accu_test *accu_test_find(unsigned id)
{
    for (const struct accu_test *const *p = accu_test_registry; *p; ++p)
        if ((*p)->id == id) return *p;
    return NULL;
}

bool accu_test_enabled(const struct accu_test *test)
{
    const struct accu_test_meta *m = test->meta;
    return !m || !m->catalog || (m->catalog_modes & (1u << accu_catalog_value(m->catalog)));
}

void accu_test_enable(const struct accu_test *test)
{
    if (accu_test_enabled(test)) return;
    const struct accu_test_meta *m = test->meta;
    for (unsigned i = 0; i <= m->catalog->max; ++i)
        if (m->catalog_modes & (1u << i)) { accu_catalog_set(m->catalog, i); return; }
}

const struct accu_catalog_setting *accu_catalog_setting(unsigned index)
{
    for (const struct accu_test *const *p = accu_test_registry; *p; ++p) {
        const struct accu_catalog_setting *s = (*p)->meta ? (*p)->meta->catalog : NULL;
        if (!s) continue;
        bool seen = false;
        for (const struct accu_test *const *q = accu_test_registry; q < p; ++q)
            if ((*q)->meta && (*q)->meta->catalog == s) { seen = true; break; }
        if (!seen && !index--) return s;
    }
    return NULL;
}

static const struct accu_parameters *parameters(const struct accu_test *test)
{
    return test && test->meta ? test->meta->parameters : NULL;
}

static bool accepts(const struct accu_parameters *p, uint32_t value)
{
    if (!p || (p->filter && !p->filter(value))) return false;
    for (unsigned i = 0; i < p->range_count; ++i) {
        const struct accu_parameter_range *r = p->ranges + i;
        if (value >= r->first && value <= r->last && !((value - r->first) % r->step)) return true;
    }
    for (unsigned i = 0; i < p->value_count; ++i)
        if (p->values[i] == value) return true;
    return false;
}

bool accu_test_select(const struct accu_test *test, uint32_t value)
{
    const struct accu_parameters *p = parameters(test);
    if (value && !(p && p->select ? p->select(value) : accepts(p, value))) return false;
    if (!value && p && p->select) p->select(0);
    argument = value;
    return true;
}

static void set_alias(const struct accu_parameter_alias *a, uint32_t value)
{
    if (a->bytes == 1) { uint8_t v = value; memcpy(a->state, &v, sizeof v); }
    else if (a->bytes == 2) { uint16_t v = value; memcpy(a->state, &v, sizeof v); }
    else memcpy(a->state, &value, sizeof value);
}

uint32_t accu_catalog_value(const struct accu_catalog_setting *setting)
{
    uint32_t value;
    memcpy(&value, setting->value, sizeof value);
    return value;
}

void accu_catalog_set(const struct accu_catalog_setting *setting, uint32_t value)
{
    memcpy(setting->value, &value, sizeof value);
}

void accu_test_reset_parameters(const struct accu_test *test)
{
    const struct accu_parameters *p = parameters(test);
    if (p) for (unsigned i = 0; i < p->alias_count; ++i) set_alias(p->aliases + i, 0);
    accu_test_select(test, 0);
}

bool accu_test_configure(const struct accu_test *test, const char *text)
{
    accu_test_reset_parameters(test);
    if (!*text) return true;
    const struct accu_parameters *p = parameters(test);
    if (p) for (unsigned i = 0; i < p->alias_count; ++i)
        if (!strcmp(text, p->aliases[i].name)) { set_alias(p->aliases + i, p->aliases[i].value); return true; }
    if (!strncmp(text, "0x", 2)) text += 2;
    if (strspn(text, "0123456789abcdefABCDEF") != 8 || text[8]) return false;
    uint32_t value = strtoul(text, NULL, 16);
    return value && accu_test_select(test, value);
}

bool accu_test_option(const struct accu_test *test, unsigned index, char *value, size_t bytes, const char **label)
{
    const struct accu_parameters *p = parameters(test);
    if (!p) return false;
    if (index < p->alias_count) {
        *label = p->aliases[index].name;
        snprintf(value, bytes, "%s", *label);
        return true;
    }
    index -= p->alias_count;
    for (unsigned i = 0; i < p->range_count; ++i) {
        const struct accu_parameter_range *r = p->ranges + i;
        for (uint32_t n = r->first; n <= r->last;) {
            if ((!p->filter || p->filter(n)) && !index--) {
                *label = r->label;
                snprintf(value, bytes, "%08" PRIx32, n);
                return true;
            }
            if (r->last - n < r->step) break;
            n += r->step;
        }
    }
    if (index >= p->value_count) return false;
    *label = "Memory address";
    snprintf(value, bytes, "%08" PRIx32, p->values[index]);
    return true;
}

void accu_test_init_stack(void *storage)
{
    uint8_t *next = storage;
    for (const struct accu_test *const *p = accu_test_registry; *p; ++p) {
        const struct accu_test_meta *m = (*p)->meta;
        if (!m || !m->stack_bytes) continue;
        bool seen = false;
        for (const struct accu_test *const *q = accu_test_registry; q < p; ++q)
            if ((*q)->meta == m) { seen = true; break; }
        if (!seen) { m->stack_init(next); next += m->stack_bytes; }
    }
}

bool accu_test_workspaces_available(void)
{
    const struct accu_test_service *const *p = accu_test_services;
    while (*p) ++p;
    while (p != accu_test_services) {
        --p;
        if ((*p)->available && !(*p)->available()) return false;
    }
    return true;
}

#define SERVICE_PHASE(name, member) \
    void name(void) { \
        for (const struct accu_test_service *const *p = accu_test_services; *p; ++p) \
            if ((*p)->member) (*p)->member(); \
    }
SERVICE_PHASE(accu_services_early, early)
SERVICE_PHASE(accu_services_after_rows, after_rows)
SERVICE_PHASE(accu_services_after_usb_init, after_usb_init)
SERVICE_PHASE(accu_services_before_park, before_park)
SERVICE_PHASE(accu_services_reset, reset)
SERVICE_PHASE(accu_services_fault, fault)
#undef SERVICE_PHASE

void accu_services_boot_scope(uint32_t id, uint32_t parameter)
{
    for (const struct accu_test_service *const *p = accu_test_services; *p; ++p)
        if ((*p)->boot_scope) (*p)->boot_scope(id, parameter);
}

void accu_services_batch(bool batch)
{
    for (const struct accu_test_service *const *p = accu_test_services; *p; ++p)
        if ((*p)->batch) (*p)->batch(batch);
}

void accu_services_cleanup(struct accu_result *result)
{
    for (const struct accu_test_service *const *p = accu_test_services; *p; ++p)
        if ((*p)->cleanup) (*p)->cleanup(result);
}
