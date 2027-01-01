#ifndef ACCU_WORD_CHECKS_H
#define ACCU_WORD_CHECKS_H

#include "cpu/semantic.h"
#include "probe_capture.h"
#include "rdram_fixtures.h"
#include <assert.h>

/* Word-oriented fixtures retain the inputs to each comparison. The upper
 * half of key identifies the visit, the lower half identifies the field.
 * A zero mask retains a diagnostic sample without scoring it. */
struct word_check {
    uint32_t key, actual, expected, mask;
};
struct word_report {
    uint32_t magic, version, id, count;
    struct semantic_log log;
    struct word_check words[16000];
};
_Static_assert(sizeof(struct word_report) <= ACCU_probe_packet_BYTES, "WCK1 packet");
static inline struct word_report *word_begin(unsigned id)
{
    struct word_report *p = (void *)ACCU_SCRATCH(probe_packet);
    p->magic = 0x57434b31;
    p->version = 1;
    p->id = id;
    p->count = 0;
    semantic_reset(&p->log, id);
    return p;
}
static inline void word_mask(struct word_report *p, unsigned arm, unsigned field, uint32_t actual,
                             uint32_t expected, uint32_t mask)
{
    assert(p->count < sizeof p->words / sizeof *p->words);
    p->words[p->count++] = (struct word_check){arm << 16 | field, actual, expected, mask};
}
static inline void word_expect(struct word_report *p, unsigned arm, unsigned field, uint32_t actual,
                               uint32_t expected)
{
    word_mask(p, arm, field, actual, expected, UINT32_MAX);
}
static void word_finish(struct accu_result *r, struct word_report *p)
{
    for (unsigned i = 0; i < p->count; ++i) {
        const struct word_check *w = &p->words[i];
        if (w->mask)
            semantic_check(&p->log, w->key >> 16, w->key & 65535, w->actual & w->mask,
                           w->expected & w->mask);
    }
    semantic_finish(r, &p->log);
    accu_probe_capture(p->id, p, offsetof(struct word_report, words) + p->count * sizeof *p->words);
}
static void word_emit(unsigned id, const struct accu_result *r, struct text_chunk *c,
                      accu_text_line emit)
{
    if (r->kind == ACCU_SKIPPED || r->kind == ACCU_PENDING)
        return;
    size_t bytes = 0;
    const struct word_report *p = accu_probe_data(id, &bytes);
    if (!p) {
        const struct accu_saved_trace *s = accu_saved_trace_latest(id, true);
        if (s) {
            p = (const void *)s->data;
            bytes = s->bytes;
        }
    }
    if (p && bytes >= offsetof(struct word_report, words) && p->magic == 0x57434b31 &&
        p->version == 1 && p->id == id)
        semantic_emit(id, &p->log, c, emit);
}
#endif
