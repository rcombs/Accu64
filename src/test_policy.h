#ifndef ACCU64_TEST_POLICY_H
#define ACCU64_TEST_POLICY_H

#include "accu64.h"

struct accu_parameter_range { uint32_t first, last, step; const char *label; };
struct accu_parameter_alias { const char *name; void *state; uint32_t value; unsigned bytes; };
struct accu_parameters {
    const struct accu_parameter_range *ranges;
    unsigned range_count;
    const uint32_t *values;
    unsigned value_count;
    const struct accu_parameter_alias *aliases;
    unsigned alias_count;
    bool (*filter)(uint32_t);
    bool (*select)(uint32_t); /* Optional custom validation/state; zero resets. */
};

enum accu_reciprocal_profile {
    ACCU_RECIPROCAL_FORWARD = 1,
    ACCU_RECIPROCAL_REVERSE,
    ACCU_RECIPROCAL_COMPACT,
};
extern const struct accu_test_meta accu_meta_reciprocal_scope;

struct accu_catalog_setting {
    const char *name, *command;
    void *value;
    unsigned max;
};

/* Services are collected from test descriptors by the build, deduplicated
 * and ordered without a second hand-maintained registration list. */
struct accu_test_service {
    unsigned order;
    void (*early)(void), (*after_rows)(void), (*before_park)(void);
    void (*reset)(void), (*batch)(bool);
    bool (*available)(void);
    void (*fault)(void), (*cleanup)(struct accu_result *);
    void (*after_usb_init)(void);
    /* Runs at ELF entry on a selected cold boot, before BSS and the SDK. */
    void (*boot_scope)(uint32_t id, uint32_t parameter);
};

enum accu_detail_format { ACCU_DETAIL_DECIMAL, ACCU_DETAIL_HEX_TEXT, ACCU_DETAIL_HEX_CHAR, ACCU_DETAIL_SIGNED_MILLI };
struct accu_detail { const char *label; enum accu_detail_format format; };

/* Ordering overrides name an object and/or section prefix. A rule with
 * neither is an alignment boundary before the indicated ordering rank. */
struct accu_link_placement {
    const char *object, *section;
    unsigned rank, alignment;
    const char *end_symbol, *start_symbol;
};

struct accu_prefill_contract {
    const char *object, *body, *span;
    const char *const *forbidden;
    unsigned forbidden_count, alignment, capacity;
};

enum accu_trace_kind { ACCU_TRACE_RETAINED, ACCU_TRACE_PARAMETER, ACCU_TRACE_VISITS };
struct accu_trace_action {
    const char *name, *label;
    enum accu_trace_kind kind;
    bool in_view;
    uint32_t parameter;
    const uint32_t *visits;
    unsigned visit_count;
    void (*select)(unsigned);
    void (*emit)(unsigned, unsigned, struct text_chunk *, accu_text_line);
    const char *result_tag;
    void *buffer;
    size_t capacity;
};

struct accu_test_meta {
    uint32_t stack_bytes; /* Build reads this first word. */
    void (*stack_init)(void *);
    const struct accu_test_service *service; /* Build reads this pointer. */
    const struct accu_parameters *parameters;
    const struct accu_catalog_setting *catalog;
    uint32_t catalog_modes;
    void (*begin)(unsigned);
    const void *(*capture)(unsigned, size_t *);
    const struct accu_detail *detail;
    const struct accu_trace_action *trace;
    void (*before_park)(void);
    const struct accu_link_placement *placements;
    unsigned placement_count;
    const struct accu_prefill_contract *prefills;
    unsigned prefill_count;
};

/* tools/test_metadata.py reads the target layout from compiled objects. */
#if UINTPTR_MAX == UINT32_MAX
_Static_assert(sizeof(struct accu_test_meta) == 60 &&
               offsetof(struct accu_test_meta, service) == 8 &&
               offsetof(struct accu_test_meta, parameters) == 12 &&
               offsetof(struct accu_test_meta, before_park) == 40 &&
               offsetof(struct accu_test_meta, placements) == 44 &&
               offsetof(struct accu_test_meta, prefills) == 52,
               "Test metadata export layout");
_Static_assert(sizeof(struct accu_parameters) == 32 &&
               sizeof(struct accu_parameter_range) == 16 &&
               sizeof(struct accu_parameter_alias) == 16 &&
               sizeof(struct accu_link_placement) == 24 &&
               sizeof(struct accu_prefill_contract) == 28,
               "Test policy export layout");
#endif

extern uint32_t accu_test_selected_argument;
extern const struct accu_test *const accu_test_registry[];
extern const struct accu_test_service *const accu_test_services[];
const struct accu_test *accu_test_find(unsigned);
bool accu_test_enabled(const struct accu_test *);
void accu_test_enable(const struct accu_test *);
const struct accu_catalog_setting *accu_catalog_setting(unsigned);
uint32_t accu_catalog_value(const struct accu_catalog_setting *);
void accu_catalog_set(const struct accu_catalog_setting *, uint32_t);
bool accu_test_select(const struct accu_test *, uint32_t);
bool accu_test_configure(const struct accu_test *, const char *);
void accu_test_reset_parameters(const struct accu_test *);
bool accu_test_option(const struct accu_test *, unsigned, char *, size_t, const char **);
void accu_test_init_stack(void *);
bool accu_test_workspaces_available(void);

void accu_services_early(void);
void accu_services_boot_scope(uint32_t id, uint32_t parameter);
void accu_services_after_rows(void);
void accu_services_after_usb_init(void);
void accu_services_before_park(void);
void accu_services_reset(void);
void accu_services_fault(void);
void accu_services_batch(bool);
void accu_services_cleanup(struct accu_result *);

#endif
