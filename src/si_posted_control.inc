#include "si_posted_control.h"

#define CONTROL_LATE(name) __attribute__((noinline, section(".text.accu64.after_scopes.tail.si_posted_control." #name)))

enum {
    CONTROL_DATA, CONTROL_DATA_ZERO, CONTROL_FINAL_ZERO, CONTROL_PATTERNS,
    CONTROL_SAME = 0, CONTROL_NEIGHBOR, CONTROL_STATUS, CONTROL_MI, CONTROL_WRITE_ONLY,
    CONTROL_IDLE_SAME, CONTROL_IDLE_NEIGHBOR, CONTROL_SPACED_NEIGHBOR, CONTROL_MODES,
    CONTROL_ARMS = CONTROL_PATTERNS * CONTROL_MODES,
    CONTROL_TRIALS = 2 * CONTROL_ARMS,
    CONTROL_WORD = WORDS - 1,
};
#define CONTROL_ZERO_TAG (SI_POSTED_TAG & ~UINT32_C(0xff))
_Static_assert(!(CONTROL_ZERO_TAG & 0xff), "Control-word scope must offer command byte zero");

struct control_access {
    uint32_t offer[2], read[2], value;
    struct owner_sample post;
};
struct control_trial {
    uint32_t pattern, mode, write_addr, read_addr, tag, failed;
    struct control_access access;
    struct owner_sample initial, settled;
    struct owner_operation write;
    uint32_t words[4], late_irqs;
};
struct control_packet {
    uint32_t magic, version, ready, completed, failed, tv, saved_control, restored;
    struct control_trial trials[CONTROL_TRIALS];
};

_Static_assert(offsetof(struct control_access, offer) == PIF_CONTROL_OFFER &&
               offsetof(struct control_access, read) == PIF_CONTROL_READ &&
               offsetof(struct control_access, value) == PIF_CONTROL_VALUE &&
               offsetof(struct control_access, post) == PIF_CONTROL_POST &&
               sizeof(struct control_access) == PIF_CONTROL_ACCESS_BYTES &&
               sizeof(struct control_trial) == 216 &&
               sizeof(struct control_packet) <= ACCU_probe_packet_BYTES,
               "PIF control scope packet and assembly layout");

extern void accu_si_posted_control_access(volatile struct control_access *, volatile const uint32_t *,
                                          volatile const uint32_t *, uint32_t);
extern void accu_si_posted_control_spaced(volatile struct control_access *, volatile const uint32_t *,
                                          volatile const uint32_t *, uint32_t);

static CONTROL_LATE(restore) bool restore_control_packet(void)
{
    volatile const uint32_t *const saved = uncached_scratch()->saved;
    if ((saved[CONTROL_WORD] & 0xff) || !wait_idle())
        return false;
    acknowledge();
    /* Both the saved packet and all fixtures have command byte zero. */
    if (!write_packet(saved))
        return false;
    for (unsigned i = 0; i < WORDS; ++i)
        if (pif_ram[i] != saved[i])
            return false;
    changed_packet = false;
    return true;
}

static CONTROL_LATE(release) void release_control_si(void)
{
    if (!changed_packet || restore_control_packet())
        release_si();
}

static CONTROL_LATE(word) uint32_t control_packet_word(unsigned i)
{
    return i == 1 || i == WORDS - 2 ? SI_POSTED_GUARD : packet_word(i);
}

static CONTROL_LATE(drain) bool drain_control_post(volatile struct control_trial *r)
{
    const uint32_t origin = r->access.offer[0];
    struct owner_operation op = {.hi = r->access.offer[1] - origin};
    const bool acknowledged = owner_wait(&op, origin);
    r->write = op;
    return acknowledged;
}

static CONTROL_LATE(tail) void control_tail(volatile struct control_trial *r, unsigned written)
{
    const uint32_t begin = count_now();
    do {
        r->settled = owner_sample(0);
        if (r->settled.mi & MI_SI) {
            ++r->late_irqs;
            acknowledge();
        }
    } while (r->settled.hi - begin < QUIET_COUNT);
    if (r->late_irqs || !pif_probe_idle(&r->settled))
        r->failed |= OWNER_TAIL;
    if (r->settled.status & SI_BUSY)
        return;

    for (unsigned i = 0; i < WORDS; ++i) {
        const uint32_t data = pif_ram[i];
        if (i < 2)
            r->words[i] = data;
        if (i >= WORDS - 2)
            r->words[i - (WORDS - 4)] = data;
        if (data != (i == written ? r->tag : control_packet_word(i)))
            r->failed |= OWNER_WORDS;
    }
}

static CONTROL_LATE(measure) void control_trial(volatile struct control_trial *r)
{
    volatile uint32_t *const packet = uncached_scratch()->packet;
    const unsigned word = r->pattern == CONTROL_FINAL_ZERO ? CONTROL_WORD : 0;
    const unsigned neighbor = word ? word - 1 : word + 1;
    const bool stored = r->mode != CONTROL_IDLE_SAME && r->mode != CONTROL_IDLE_NEIGHBOR;
    volatile const uint32_t *const write = stored ? pif_ram + word : NULL;
    volatile const uint32_t *read = NULL;
    switch (r->mode) {
    case CONTROL_SAME:
    case CONTROL_IDLE_SAME:
        read = pif_ram + word;
        break;
    case CONTROL_NEIGHBOR:
    case CONTROL_IDLE_NEIGHBOR:
    case CONTROL_SPACED_NEIGHBOR:
        read = pif_ram + neighbor;
        break;
    case CONTROL_STATUS:
        read = si + SI_STATUS;
        break;
    case CONTROL_MI:
        read = mi_irq;
        break;
    }
    r->write_addr = (uintptr_t)write;
    r->read_addr = (uintptr_t)read;
    r->tag = r->pattern == CONTROL_DATA ? SI_POSTED_TAG : CONTROL_ZERO_TAG;
    for (unsigned i = 0; i < WORDS; ++i)
        packet[i] = control_packet_word(i);
    if (!upload_packet()) {
        r->failed = OWNER_SETUP;
        return;
    }
    r->initial = owner_sample(0);
    if (!pif_probe_idle(&r->initial)) {
        r->failed = OWNER_SETUP;
        return;
    }

    disable_interrupts();
    if (r->mode == CONTROL_SPACED_NEIGHBOR)
        accu_si_posted_control_spaced(&r->access, read, write, r->tag);
    else
        accu_si_posted_control_access(&r->access, read, write, r->tag);
    enable_interrupts();
    volatile const struct control_access *const a = &r->access;
    if ((!accu_timing_at_most(a->offer[1] - a->offer[0], 128) ||
         (read && (!accu_timing_at_most(a->read[0] - a->offer[1], 64) ||
                   !accu_timing_at_most(a->read[1] - a->read[0], WINDOW_COUNT) ||
                   !accu_timing_at_most(a->post.lo - a->read[1], 16))) ||
         !accu_timing_at_most(a->post.hi - a->post.lo, 128)))
        r->failed |= OWNER_TIMING;

    /* An immediate neighbor read can change the destination of a
       still-posted SW. Grade the early value and the complete backing
       packet together. Either observed destination keeps control zero. */
    const bool redirected = r->mode == CONTROL_NEIGHBOR && a->value == r->tag;
    if (r->mode == CONTROL_NEIGHBOR || r->mode == CONTROL_IDLE_NEIGHBOR ||
        r->mode == CONTROL_SPACED_NEIGHBOR) {
        if (a->value != (redirected ? r->tag : control_packet_word(neighbor)))
            r->failed |= OWNER_WORDS;
    } else if (r->mode == CONTROL_SAME || r->mode == CONTROL_IDLE_SAME) {
        if (a->value != (stored ? r->tag : control_packet_word(word)))
            r->failed |= OWNER_WORDS;
    }

    if (stored && !drain_control_post(r)) {
        r->failed |= OWNER_DIRECT;
        return;
    }
    if (!stored && !pif_probe_idle(&a->post))
        r->failed |= OWNER_DIRECT;

    control_tail(r, stored ? (redirected ? neighbor : word) : WORDS);
}

static CONTROL_LATE(run) void si_posted_control(struct accu_result *result)
{
    if (!claim_si(result))
        return;
    accu_on_cleanup(release_control_si);
    volatile struct control_packet *const p = UncachedAddr(ACCU_SCRATCH(probe_packet));
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(probe_packet), sizeof(*p));
    memset((void *)p, 0, sizeof(*p));
    p->magic = 0x53495052;
    p->version = 3;
    p->tv = get_tv_type();
    p->saved_control = uncached_scratch()->saved[CONTROL_WORD];
    for (unsigned i = 0; i < CONTROL_TRIALS; ++i) {
        const unsigned arm = i < CONTROL_ARMS ? i : CONTROL_TRIALS - 1 - i;
        volatile struct control_trial *const r = &p->trials[i];
        r->pattern = arm / CONTROL_MODES;
        r->mode = arm % CONTROL_MODES;
        control_trial(r);
        p->failed |= r->failed;
        ++p->completed;
        if (r->failed & (OWNER_SETUP | OWNER_DIRECT | OWNER_TAIL))
            break;
    }

    p->restored = restore_control_packet();
    if (!p->restored)
        p->failed |= OWNER_WR64B;
    fence();
    p->ready = 1;
    fence();
    accu_probe_capture(SI_COMPLETION_OWNER, ACCU_SCRATCH(probe_packet), sizeof(*p));
    accu_exact_scored(result, p->failed, OWNER_TIMING);
}

static CONTROL_LATE(dispatch) void si_posted_profiles(struct accu_result *result)
{
    if (accu_memory_map_argument() == ACCU_SI_POSTED_CONTROL_SCOPE)
        si_posted_control(result);
    else
        si_posted_scope(result);
}

#undef CONTROL_LATE
