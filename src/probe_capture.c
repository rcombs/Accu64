#include "probe_capture.h"
#include "test_policy.h"

#include <stdlib.h>

static struct accu_raw_capture last;
static bool current;

void accu_probe_clear(void)
{
    last.id = 0;
    current = false;
}

void accu_probe_begin(void)
{
    current = false;
}

void accu_probe_capture(unsigned id, const void *data, size_t bytes)
{
    last = (struct accu_raw_capture){id, data, bytes};
    current = true;
}

const void *accu_probe_data(unsigned id, size_t *bytes)
{
    const struct accu_test *test = accu_test_find(id);
    if (test && test->meta && test->meta->capture)
        return test->meta->capture(id, bytes);
    if (!id || id != last.id)
        return NULL;
    *bytes = last.bytes;
    return last.data;
}

struct accu_raw_capture accu_probe_current(const struct accu_test *test)
{
    if (test->meta && test->meta->capture) {
        struct accu_raw_capture result = {.id = test->id};
        result.data = test->meta->capture(test->id, &result.bytes);
        if (result.data && result.bytes)
            return result;
    }
    return current ? last : (struct accu_raw_capture){0};
}

/* Keep the first failing payload per row for this boot. The working capture
 * can live in shared scratch, so saving its pointer would lose the evidence. */
static struct accu_failure_trace *first_failure;
static struct accu_failure_trace **next_failure = &first_failure;
static size_t failure_bytes;

const struct accu_failure_trace *accu_failure_first(void)
{
    return first_failure;
}

const struct accu_failure_trace *accu_failure_find(unsigned id)
{
    for (const struct accu_failure_trace *trace = first_failure; trace; trace = trace->next)
        if (trace->id == id)
            return trace;
    return NULL;
}

struct accu_failure_trace *accu_failure_reserve(unsigned id, size_t bytes, size_t budget)
{
    if (bytes > budget || sizeof(struct accu_failure_trace) > budget - bytes ||
        failure_bytes > budget - bytes - sizeof(struct accu_failure_trace) || accu_failure_find(id))
        return NULL;
    const size_t allocation = sizeof(struct accu_failure_trace) + bytes;
    struct accu_failure_trace *trace = malloc(allocation);
    if (!trace)
        return NULL;
    *trace = (struct accu_failure_trace){.id = id, .bytes = bytes};
    *next_failure = trace;
    next_failure = &trace->next;
    failure_bytes += allocation;
    return trace;
}
