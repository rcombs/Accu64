#include "eret.h"

#include <libdragon.h>

enum { ERET_ID = 16, IE = 1, EXL = 2, ERL = 4 };
enum {
    BAD_ENTRY_STATUS = 1, BAD_TARGET = 2, BAD_RETURN_STATUS = 4,
    BAD_FOLLOWING = 8, BAD_RESERVATION = 16, BAD_MEMORY = 32,
    BAD_RESTORE = 64,
};
static const uint8_t levels[] = {0, EXL, ERL, ERL | EXL};
static const uint32_t initial = 0x682e9bc1, replacement = 0xa548137d, guard = 0xcd3106ea;

struct eret_window {
    uint32_t before, after, target, following, linked_word, sc;
};
_Static_assert(sizeof(struct eret_window) == 6 * sizeof(uint32_t) &&
               offsetof(struct eret_window, sc) == 5 * sizeof(uint32_t),
               "ERET assembly output layout");

struct eret_sample {
    struct eret_window window;
    uint32_t entry, restored, word, guard, failed;
};
static struct eret_sample samples[sizeof levels]
    __attribute__((section(".gnu.linkonce.b.accu64_eret_samples")));
static volatile uint32_t words[4]
    __attribute__((aligned(16), section(".gnu.linkonce.b.accu64_eret_words")));
static unsigned done;

extern void accu_eret_probe(struct eret_window *, volatile uint32_t *, unsigned, uint32_t);
extern const char accu_eret_epc_target[], accu_eret_error_target[];

static void eret_return(struct accu_result *result)
{
    uint32_t failed = 0;
    done = 0;
    for (unsigned i = 0; i < sizeof levels; ++i) {
        struct eret_sample *s = &samples[i];
        const unsigned level = levels[i];
        const unsigned cleared = level & ERL ? ERL : level & EXL;
        const uint32_t target = (uintptr_t)(level & ERL ? accu_eret_error_target : accu_eret_epc_target);

        words[0] = initial;
        words[1] = guard;
        s->entry = C0_STATUS();
        accu_eret_probe(&s->window, words, level, replacement);
        s->restored = C0_STATUS();
        s->word = words[0];
        s->guard = words[1];

        const uint32_t expected_before = (s->entry & ~(uint32_t)(IE | EXL | ERL)) | level;
        const struct eret_window *w = &s->window;
        uint32_t bad = 0;
        if (w->before != expected_before)
            bad |= BAD_ENTRY_STATUS;
        if (w->target != target)
            bad |= BAD_TARGET;
        if (w->after != (expected_before & ~cleared))
            bad |= BAD_RETURN_STATUS;
        if (w->following)
            bad |= BAD_FOLLOWING;
        if (w->linked_word != initial || w->sc != (level == 0))
            bad |= BAD_RESERVATION;
        if (s->word != (level ? initial : replacement) || s->guard != guard)
            bad |= BAD_MEMORY;
        if (s->restored != s->entry)
            bad |= BAD_RESTORE;
        s->failed = bad;
        failed |= bad << (8 * i);
        ++done;
    }
    accu_exact(result, failed, 0);
}

const struct accu_test accu_eret_tests[] = {
    ACCU_ON_DEMAND(ERET_ID, "ERET EPC and ErrorEPC return", eret_return),
    {0},
};

__attribute__((cold)) void accu_eret_emit(unsigned id, struct text_chunk *chunk,
                                         void (*emit)(struct text_chunk *, const char *, ...))
{
    if (id != ERET_ID)
        return;
    for (unsigned i = 0; i < done; ++i) {
        const struct eret_sample *s = &samples[i];
        const struct eret_window *w = &s->window;
        emit(chunk, "ACCU64/1 ERET %u %u %x %08x %08x %08x %08x %08x %08x %u %08x %u %08x %08x %08x %02x\n",
             id, i, levels[i], s->entry, w->before, w->after, s->restored,
             (uint32_t)(uintptr_t)accu_eret_epc_target, (uint32_t)(uintptr_t)accu_eret_error_target,
             w->following, w->target, w->sc, w->linked_word, s->word, s->guard, s->failed);
    }
}
