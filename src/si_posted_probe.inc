#include "si_posted_probe.h"

#define PIF_LATE(name) __attribute__((noinline, section(".text.accu64.after_scopes.si_posted_probe." #name)))
#define PIF_TABLE __attribute__((section(".rodata.accu64.after_scopes.si_posted_probe")))

enum {
    PIF_IDLE_NO_UPLOAD, PIF_IDLE_UPLOAD,
    PIF_MI_FIRST, PIF_STATUS_FIRST, PIF_MI_ONLY, PIF_STATUS_ONLY, PIF_STATUS_TRAIN,
    PIF_EDGE_MODES = PIF_STATUS_TRAIN - PIF_MI_FIRST + 1,
    PIF_EDGE_DRAIN = 2176,
};

static const uint32_t pif_read_delays[] PIF_TABLE = {0, 128, 512, 1152, 4096};
static const uint32_t pif_edge_delays[] PIF_TABLE = {848, 896, 944, 1000, 1056, 1152, 1216, 1280, 1344};
enum {
    PIF_READ_ARMS = 2 * (sizeof pif_read_delays / sizeof *pif_read_delays),
    PIF_EDGE_ARMS = PIF_EDGE_MODES * (sizeof pif_edge_delays / sizeof *pif_edge_delays),
    PIF_PROBE_ARMS = PIF_READ_ARMS + PIF_EDGE_ARMS,
    PIF_PROBE_TRIALS = 2 * PIF_PROBE_ARMS,
};

struct pif_cut { uint32_t lo, value, hi; };
struct pif_probe_access {
    uint32_t offer[2], ack[2];
    struct owner_sample before;
    struct pif_cut first, second;
};
struct pif_probe_trial {
    uint32_t mode, delay, failed, upload[2];
    struct pif_probe_access access;
    struct owner_sample initial, settled;
    struct owner_operation drain;
    uint32_t words[2], late_irqs;
};
struct pif_probe_packet {
    uint32_t magic, version, ready, completed, failed, tv;
    struct pif_probe_trial trial[PIF_PROBE_TRIALS];
};

_Static_assert(offsetof(struct pif_probe_access, offer) == PIF_PROBE_OFFER &&
               offsetof(struct pif_probe_access, ack) == PIF_PROBE_ACK &&
               offsetof(struct pif_probe_access, before) == PIF_PROBE_BEFORE &&
               offsetof(struct pif_probe_access, first) == PIF_PROBE_FIRST &&
               offsetof(struct pif_probe_access, second) == PIF_PROBE_SECOND &&
               sizeof(struct pif_probe_access) == PIF_PROBE_ACCESS_BYTES &&
               sizeof(struct pif_probe_trial) == 224 &&
               sizeof(struct pif_probe_packet) <= ACCU_probe_packet_BYTES,
               "Direct PIF scope packet and leaf recording layout");

extern bool accu_si_posted_history_access(volatile struct pif_probe_access *, bool, uint32_t);
extern void accu_si_posted_edge_access(volatile struct pif_probe_access *, volatile const uint32_t *,
                                       volatile const uint32_t *, uint32_t);

static PIF_LATE(wait) void pif_probe_wait(uint32_t start, uint32_t delay)
{
    while (count_now() - start < delay)
        ;
}

static PIF_LATE(establish) bool pif_probe_establish(uint32_t upload[2])
{
    volatile uint32_t *const packet = uncached_scratch()->packet;
    for (unsigned i = 0; i < WORDS; ++i)
        packet[i] = i == 1 ? SI_POSTED_GUARD : packet_word(i);
    upload[0] = count_now();
    const bool ok = upload_packet();
    upload[1] = count_now();
    return ok;
}

static PIF_LATE(idle) bool pif_probe_idle(volatile const struct owner_sample *s)
{
    return !(s->status & (SI_BUSY | SI_INTERRUPT)) && !(s->mi & MI_SI);
}

static PIF_LATE(finish) void pif_probe_finish(volatile struct pif_probe_trial *r, uint32_t first)
{
    const uint32_t start = count_now();
    do {
        r->settled = owner_sample(0);
        if (r->settled.mi & MI_SI) {
            ++r->late_irqs;
            acknowledge();
        }
    } while (r->settled.hi - start < QUIET_COUNT);
    if (r->late_irqs || !pif_probe_idle(&r->settled))
        r->failed |= OWNER_TAIL;
    if (r->settled.status & SI_BUSY)
        return;
    r->words[0] = pif_ram[0];
    r->words[1] = pif_ram[1];
    if (r->words[0] != first || r->words[1] != SI_POSTED_GUARD)
        r->failed |= OWNER_WORDS;
    for (unsigned i = 2; i < WORDS; ++i)
        if (pif_ram[i] != packet_word(i))
            r->failed |= OWNER_WORDS;
}

static PIF_LATE(history) void pif_probe_history(volatile struct pif_probe_trial *r, uint32_t upload[2])
{
    const bool write = r->mode == PIF_IDLE_UPLOAD;
    pif_probe_wait(upload[1], QUIET_COUNT);
    r->initial = owner_sample(0);
    if (!pif_probe_idle(&r->initial)) {
        r->failed = OWNER_SETUP;
        return;
    }
    if (write) {
        si[SI_DRAM] = physical(uncached_scratch()->packet);
        fence();
    }
    disable_interrupts();
    const bool ok = accu_si_posted_history_access(&r->access, write, r->delay);
    enable_interrupts();
    volatile const struct pif_probe_access *const a = &r->access;
    if (write) {
        upload[0] = a->offer[0];
        upload[1] = a->offer[1];
    }
    r->upload[0] = upload[0];
    r->upload[1] = upload[1];
    if (!ok || !pif_probe_idle(&a->before)) {
        r->failed = OWNER_WR64B;
        return;
    }
    const uint32_t age = a->first.lo - a->ack[1];
    if ((!accu_timing_at_most(a->offer[1] - a->offer[0], 128) || !accu_timing_at_most(a->ack[1] - a->ack[0], 128) ||
         !accu_timing_at_most(a->before.hi - a->before.lo, 128) || !accu_timing_at_least(age, r->delay) ||
         !accu_timing_at_most(age - r->delay, 128) || !accu_timing_at_most(a->first.hi - a->first.lo, WINDOW_COUNT)))
        r->failed |= OWNER_TIMING;
    if (a->first.value != packet_word(0))
        r->failed |= OWNER_WORDS;
    pif_probe_finish(r, packet_word(0));
}

static PIF_LATE(edge) void pif_probe_edge(volatile struct pif_probe_trial *r, uint32_t upload[2])
{
    if (!pif_probe_establish(upload)) {
        r->failed = OWNER_SETUP;
        return;
    }
    r->upload[0] = upload[0];
    r->upload[1] = upload[1];
    r->initial = owner_sample(0);
    if (!pif_probe_idle(&r->initial)) {
        r->failed = OWNER_SETUP;
        return;
    }

    const unsigned mode = r->mode;
    const bool mi_first = mode == PIF_MI_FIRST || mode == PIF_MI_ONLY;
    const bool paired = mode != PIF_MI_ONLY && mode != PIF_STATUS_ONLY;
    volatile const uint32_t *const status = si + SI_STATUS;
    volatile const uint32_t *const first = mi_first ? mi_irq : status;
    volatile const uint32_t *const second = paired ? (mi_first ? status : mi_irq) : NULL;
    const bool train = mode == PIF_STATUS_TRAIN;
    disable_interrupts();
    accu_si_posted_edge_access(&r->access, first, second, r->delay | (train ? PIF_PROBE_TRAIN : 0));
    enable_interrupts();

    volatile const struct pif_probe_access *const a = &r->access;
    const uint32_t age = a->first.lo - a->offer[1];
    if ((!accu_timing_at_most(a->offer[1] - a->offer[0], 128) || !accu_timing_at_least(age, r->delay) ||
         !accu_timing_at_most(age - r->delay, 64) || !accu_timing_at_most(a->first.hi - a->first.lo, 128) ||
         !accu_timing_at_most(a->second.lo - a->first.hi, 8) ||
         !accu_timing_at_most(a->second.hi - a->second.lo, 128) ||
         (train && (!accu_timing_at_most(a->before.lo - a->offer[1], (r->delay - PIF_PROBE_TRAIN_LEAD) - 1) ||
                    !accu_timing_at_most(a->before.hi - a->before.lo, 128) ||
                    !accu_timing_at_most(a->first.lo - a->before.hi, 256)))))
        r->failed |= OWNER_TIMING;

    /* Begin ordinary owner polling only after every one-shot aperture.
       Its first settled sample is still kept independently from the ACK. */
    pif_probe_wait(a->offer[1], PIF_EDGE_DRAIN);
    struct owner_operation drain = {.hi = a->offer[1] - a->offer[0]};
    const bool done = owner_wait(&drain, a->offer[0]);
    r->drain = drain;
    if (!done) {
        r->failed |= OWNER_DIRECT;
        return;
    }
    pif_probe_finish(r, SI_POSTED_TAG);
}

static PIF_LATE(probe) void si_posted_probe(struct accu_result *result)
{
    if (!claim_si(result))
        return;
    volatile struct pif_probe_packet *const p = UncachedAddr(ACCU_SCRATCH(probe_packet));
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(probe_packet), sizeof(*p));
    memset((void *)p, 0, sizeof(*p));
    p->magic = 0x53495052; /* SIPR */
    p->version = 2;
    p->tv = get_tv_type();
    uint32_t upload[2] = {0, 0};
    for (unsigned i = 0; i < PIF_PROBE_TRIALS; ++i) {
        const unsigned arm = i < PIF_PROBE_ARMS ? i : PIF_PROBE_TRIALS - 1 - i;
        volatile struct pif_probe_trial *const r = &p->trial[i];
        if (arm < PIF_READ_ARMS) {
            r->mode = arm % 2;
            r->delay = pif_read_delays[arm / 2];
            if ((i == 0 || i == PIF_PROBE_TRIALS - PIF_READ_ARMS) &&
                !pif_probe_establish(upload)) {
                r->failed = OWNER_SETUP;
            } else {
                pif_probe_history(r, upload);
            }
        } else {
            const unsigned edge = arm - PIF_READ_ARMS;
            r->mode = PIF_MI_FIRST + edge % PIF_EDGE_MODES;
            r->delay = pif_edge_delays[edge / PIF_EDGE_MODES];
            pif_probe_edge(r, upload);
        }
        p->failed |= r->failed;
        ++p->completed;
        if (r->failed & (OWNER_SETUP | OWNER_WR64B | OWNER_DIRECT | OWNER_TAIL))
            break;
    }

    volatile const uint32_t *const saved = uncached_scratch()->saved;
    if (!wait_idle() || !accu_si_restore_idle_packet(saved)) {
        p->failed |= OWNER_WR64B;
    } else {
        for (unsigned i = 0; i < WORDS; ++i)
            if (pif_ram[i] != saved[i])
                p->failed |= OWNER_WR64B;
        if (!(p->failed & OWNER_WR64B))
            changed_packet = false;
    }
    fence();
    p->ready = 1;
    fence();
    accu_probe_capture(SI_COMPLETION_OWNER, ACCU_SCRATCH(probe_packet), sizeof(*p));
    accu_exact_scored(result, p->failed, OWNER_TIMING);
}

static PIF_LATE(dispatch) void si_posted_scope(struct accu_result *result)
{
    if (accu_memory_map_argument() == ACCU_SI_POSTED_PROBE_SCOPE)
        si_posted_probe(result);
    else
        si_posted_read(result);
}

#undef PIF_TABLE
#undef PIF_LATE
