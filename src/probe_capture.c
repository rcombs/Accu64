#include "probe_capture.h"
#include "test_policy.h"

#include <assert.h>
#include <string.h>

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

/* Keep failed attempts in execution order until reboot. Working captures can
 * live in shared scratch, so saving their pointers would lose the evidence. */
static struct accu_saved_trace *first_trace, *last_trace, *newest_unrequested;
static unsigned char *work_area, *archive_area;
static size_t work_used, work_capacity, requested_bytes, archive_capacity;

void accu_trace_storage_init(void *work, size_t work_bytes, void *archive, size_t archive_bytes)
{
    work_area = work;
    work_capacity = work_bytes;
    archive_area = archive;
    archive_capacity = archive_bytes & ~((size_t)_Alignof(struct accu_saved_trace) - 1);
}

void accu_trace_work_begin(void)
{
    work_used = 0;
}

void *accu_trace_work(const void *layout, size_t bytes)
{
    /* Round forward to the original 8 KiB D-cache index. */
    const uintptr_t start = (uintptr_t)work_area + work_used;
    const size_t offset = work_used + (((uintptr_t)layout - start) & 0x1fffu);
    assert(offset <= work_capacity && bytes <= work_capacity - offset);
    work_used = offset + bytes;
    memset(work_area + offset, 0, bytes);
    return work_area + offset;
}

const struct accu_saved_trace *accu_saved_trace_first(void)
{
    return first_trace;
}

unsigned accu_saved_trace_count(unsigned id)
{
    unsigned count = 0;
    for (const struct accu_saved_trace *trace = first_trace; trace; trace = trace->next)
        count += trace->id == id;
    return count;
}

const struct accu_saved_trace *accu_saved_trace_find(unsigned id, unsigned occurrence, bool failures_only)
{
    for (const struct accu_saved_trace *trace = first_trace; trace; trace = trace->next)
        if (trace->id == id && (!failures_only || trace->failed) && !occurrence--)
            return trace;
    return NULL;
}

const struct accu_saved_trace *accu_saved_trace_latest(unsigned id, bool raw)
{
    const struct accu_saved_trace *latest = NULL;
    for (const struct accu_saved_trace *trace = first_trace; trace; trace = trace->next)
        if (trace->id == id && !!trace->raw_id == raw)
            latest = trace;
    return latest;
}

static void forget_unrequested(void)
{
    struct accu_saved_trace *trace = newest_unrequested;
    newest_unrequested = trace->older_unrequested;
    if (trace->previous)
        trace->previous->next = trace->next;
    else
        first_trace = trace->next;
    if (trace->next)
        trace->next->previous = trace->previous;
    else
        last_trace = trace->previous;
}

static size_t archive_high(void)
{
    return newest_unrequested ? (size_t)((unsigned char *)newest_unrequested - archive_area) : archive_capacity;
}

struct accu_saved_trace *accu_saved_trace_reserve(unsigned id, size_t bytes, bool requested)
{
    const size_t align = _Alignof(struct accu_saved_trace);
    if (!bytes || bytes > archive_capacity || sizeof(struct accu_saved_trace) > archive_capacity - bytes)
        return NULL;
    const size_t allocation = (sizeof(struct accu_saved_trace) + bytes + align - 1) & ~(align - 1);
    size_t offset;
    if (requested) {
        /* Requested traces grow from the low end. Reclaim newest automatic
         * entries first, while keeping the earliest occurrence available. */
        if (allocation > archive_capacity - requested_bytes)
            return NULL;
        while (allocation > archive_high() - requested_bytes)
            forget_unrequested();
        offset = requested_bytes;
        requested_bytes += allocation;
    } else {
        const size_t high = archive_high();
        if (allocation > high - requested_bytes)
            return NULL;
        offset = high - allocation;
    }
    struct accu_saved_trace *trace = (void *)(archive_area + offset);
    *trace = (struct accu_saved_trace){
        .previous = last_trace, .id = id, .bytes = bytes, .failed = !requested,
        .older_unrequested = requested ? NULL : newest_unrequested,
    };
    if (!requested)
        newest_unrequested = trace;
    if (last_trace)
        last_trace->next = trace;
    else
        first_trace = trace;
    last_trace = trace;
    return trace;
}
