#include "probe_devices.h"
#include "si_posted_phase.h"

#define PHASE_LATE(name) __attribute__((noinline, section(".text.accu64.after_scopes.final.si_posted_phase." #name)))

enum { PIF_PHASES = 6, PIF_ANCHORS = 3, PIF_GAPS = 7,
       PIF_PHASE_ARMS = CONTROL_PATTERNS * 2 * PIF_GAPS * PIF_PHASES,
       PIF_PHASE_TRIALS = 2 * PIF_PHASE_ARMS };

struct pif_phase_anchor {
    uint32_t early, open, close, next, tag;
};
struct pif_phase_plan {
    volatile const uint32_t *read, *write;
    uint32_t tag, slide_label, gap;
};
struct pif_phase_access {
    struct control_access base;
    uint32_t early, read_next;
    struct pif_phase_anchor anchors[PIF_ANCHORS];
};
struct pif_phase_trial {
    struct control_trial base;
    uint32_t gap, phase_label, early, read_next;
    struct pif_phase_anchor anchors[PIF_ANCHORS];
};
struct pif_phase_packet {
    uint32_t magic, version, ready, completed, failed, tv, saved_control, restored;
    struct pif_phase_trial trials[PIF_PHASE_TRIALS];
};
_Static_assert(offsetof(struct pif_phase_plan, gap) == 16 &&
               offsetof(struct pif_phase_access, early) == PIF_PHASE_EARLY &&
               offsetof(struct pif_phase_access, read_next) == PIF_PHASE_READ_NEXT &&
               offsetof(struct pif_phase_access, anchors) == PIF_PHASE_ANCHORS &&
               sizeof(struct pif_phase_trial) == 292 &&
               sizeof(struct pif_phase_packet) <= ACCU_probe_packet_BYTES &&
               PIF_PHASE_SOURCE >= ACCU_EXPANSION_FIXTURE_BASE &&
               PIF_PHASE_SOURCE + 4 <= ACCU_EXPANSION_FIXTURE_END,
               "PIF phase wire record and reference address");

extern void accu_si_posted_phase_access(struct pif_phase_access *, const struct pif_phase_plan *);

static PHASE_LATE(release) void release_si_phase(void)
{
    release_control_si();
    accu_overlap_ai_restore();
    accu_probe_restore_video();
}

static PHASE_LATE(measure) void pif_phase_trial(volatile struct pif_phase_trial *trial)
{
    volatile struct control_trial *const r = &trial->base;
    volatile uint32_t *const packet = uncached_scratch()->packet;
    const unsigned word = r->pattern == CONTROL_FINAL_ZERO ? CONTROL_WORD : 0;
    const unsigned neighbor = word ? word - 1 : word + 1;
    volatile const uint32_t *const write = pif_ram + word;
    volatile const uint32_t *const read = pif_ram + (r->mode == CONTROL_SAME ? word : neighbor);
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

    struct pif_phase_access sample;
    /* The store is 38 nominal clocks after the basis when no slide executes. */
    const struct pif_phase_plan plan = {read, write, r->tag, (trial->phase_label + 4) % 6, trial->gap};
    disable_interrupts();
    accu_si_posted_phase_access(&sample, &plan);
    enable_interrupts();
    r->access = sample.base;
    trial->early = sample.early;
    trial->read_next = sample.read_next;
    for (unsigned i = 0; i < PIF_ANCHORS; ++i) {
        trial->anchors[i] = sample.anchors[i];
        if (sample.anchors[i].tag != PIF_PHASE_TAG)
            r->failed |= OWNER_WORDS;
    }

    const struct control_access *const a = &sample.base;
    if ((!accu_timing_at_most(a->offer[1] - a->offer[0], 128) || !accu_timing_at_most(a->read[0] - a->offer[1], 64) ||
         !accu_timing_at_most(a->read[1] - a->read[0], WINDOW_COUNT) ||
         !accu_timing_at_most(a->post.lo - a->read[1], 16) || !accu_timing_at_most(a->post.hi - a->post.lo, 128)))
        r->failed |= OWNER_TIMING;

    const bool redirected = r->mode == CONTROL_NEIGHBOR && a->value == r->tag;
    if (a->value != (r->mode == CONTROL_SAME || redirected ? r->tag : control_packet_word(neighbor)))
        r->failed |= OWNER_WORDS;
    if (!drain_control_post(r)) {
        r->failed |= OWNER_DIRECT;
        return;
    }
    control_tail(r, redirected ? neighbor : word);
}

static PHASE_LATE(run) void si_posted_phase(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || !is_memory_expanded()) {
        accu_skip(result, 1);
        return;
    }
    if (!claim_si(result))
        return;
    if (!accu_overlap_ai_claim(result)) {
        release_si();
        return;
    }
    accu_probe_save_video();
    accu_on_cleanup(release_si_phase);
    accu_overlap_ai_start(false);
    if (!accu_probe_quiet_ntsc_video()) {
        accu_skip(result, 2);
        return;
    }

    volatile uint32_t *const reference = (void *)(0xa0000000u | PIF_PHASE_SOURCE);
    data_cache_hit_writeback_invalidate(CachedAddr(reference), 16);
    const uint32_t saved_reference = *reference;
    *reference = PIF_PHASE_TAG;
    volatile struct pif_phase_packet *const p = UncachedAddr(ACCU_SCRATCH(probe_packet));
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(probe_packet), sizeof(*p));
    memset((void *)p, 0, sizeof(*p));
    p->magic = 0x53495052;
    p->version = 4;
    p->tv = get_tv_type();
    p->saved_control = uncached_scratch()->saved[CONTROL_WORD];
    for (unsigned i = 0; i < PIF_PHASE_TRIALS; ++i) {
        static const uint8_t spacings[PIF_GAPS]
            __attribute__((section(".rodata.accu64.after_scopes.final.si_posted_phase"))) = {0, 1, 2, 3, 4, 8, 16};
        const unsigned arm = i < PIF_PHASE_ARMS ? i : PIF_PHASE_TRIALS - 1 - i;
        volatile struct pif_phase_trial *const r = &p->trials[i];
        r->base.pattern = arm / (2 * PIF_GAPS * PIF_PHASES);
        r->base.mode = (arm / (PIF_GAPS * PIF_PHASES)) % 2;
        r->gap = spacings[(arm / PIF_PHASES) % PIF_GAPS];
        r->phase_label = arm % PIF_PHASES;
        pif_phase_trial(r);
        p->failed |= r->base.failed;
        ++p->completed;
        if (r->base.failed & (OWNER_SETUP | OWNER_DIRECT | OWNER_TAIL))
            break;
    }
    *reference = saved_reference;
    if (*reference != saved_reference)
        p->failed |= OWNER_WORDS;
    p->restored = restore_control_packet();
    if (!p->restored)
        p->failed |= OWNER_WR64B;
    fence();
    p->ready = 1;
    fence();
    accu_probe_capture(SI_COMPLETION_OWNER, ACCU_SCRATCH(probe_packet), sizeof(*p));
    accu_exact_scored(result, p->failed, OWNER_TIMING);
}

static PHASE_LATE(dispatch) void si_posted_phase_profiles(struct accu_result *result)
{
    if (accu_memory_map_argument() == ACCU_SI_POSTED_PHASE_SCOPE)
        si_posted_phase(result);
    else
        si_posted_profiles(result);
}

#undef PHASE_LATE
