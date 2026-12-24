#include "pi_delivery_layout.h"

#define PDT_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.128.pi_delivery")))
#define PDT_DATA __attribute__((section(".rodata.accu64.after_scopes.final.128.pi_delivery")))

enum { PDT_HELD, PDT_WARM, PDT_I_CONFLICT, PDT_D_DIRTY, PDT_MODES };
enum {
    PDT_MAGIC = 0x50445431, /* PDT1 */
    PDT_FAIL_TAG = 0x100, PDT_FAIL_RESTORE = 0x200, PDT_FAIL_MATCH = 0x400,
    PDT_GUARD = 16, PDT_TAG_MASK = 0x0fffffc0, PDT_FILL = 0x59cd38a7,
};

struct pdt_block {
    struct bracket issue;
    uint32_t beam_before, beam_after, start_mi, start_pi;
    uint32_t entry, context, epc, cause, entry_sr;
    struct bracket raw;
    uint32_t raw_cause;
    struct bracket recognition;
    uint32_t mi, irq_pi;
    struct bracket ack, clear;
    uint32_t clear_mi, eret, resume, exit_sr, reg_errors;
    uint32_t end_dram, end_cart, end_pi, end_mi, bytes;
};
struct pdt_live {
    uint32_t source, line, pre_beam, beam;
    struct bracket edge;
    uint32_t stop, complete, i_pre[2], d_pre[2], i_post[2], d_post[2], victim_pre[2], victim_post[2];
    uint32_t raw;
    struct bracket tap;
    uint32_t tap_word;
    struct pdt_block blocks[PDT_CHUNKS];
};
struct pdt_arm {
    uint32_t visit, mode, flags, elapsed, payload_errors, guard_errors, victim_errors, data_hash;
    uint32_t sp_before, dp_before, ai_before, si_before, ri_before;
    uint32_t sp_after, dp_after, ai_after, si_after, ri_after;
    struct pdt_live time;
};
struct pdt_fixture {
    uint32_t asset, source, dest, vector, handler, runner, offer, spin, spin_end, resume, frame;
    uint32_t domain[4], vi[VI_REGS];
};
struct pdt_bank_edge { struct bracket time; uint32_t before, after, beam; };
struct pdt_bank_trace { struct pdt_bank_edge fall, rise; struct bracket post; uint32_t word, beam; };
struct pdt_packet {
    uint32_t magic, version, full, expected, complete, flags, stride, elapsed;
    struct pdt_fixture fixture;
    struct accu_result grade;
    struct pdt_arm arms[2 * PDT_MODES];
};
struct pdt_save {
    uint32_t sr, mask, epc, taglo, taghi, dram, cart;
    uint32_t domain[4], vector[3];
    bool armed, vector_installed;
};

#define PDT_WORK (*(struct pdt_live *)PDT_LIVE)
#define pdt_saved (*(struct pdt_save *)(PDT_SAVED | 0x20000000u))

_Static_assert(sizeof(struct pdt_block) == PDT_ROW_BYTES && offsetof(struct pdt_block, entry) == PDT_ENTRY &&
               offsetof(struct pdt_block, bytes) == PDT_BYTES_FIELD &&
               sizeof PDT_WORK == PDT_LIVE_BYTES && offsetof(struct pdt_live, blocks) == PDT_ROWS &&
               offsetof(struct pdt_live, raw) == PDT_RAW && offsetof(struct pdt_live, d_post) == PDT_D_POST &&
               offsetof(struct pdt_live, tap) == PDE_TAP_LO && offsetof(struct pdt_live, tap_word) == PDE_TAP_WORD &&
               sizeof(struct pdt_arm) == 680 && offsetof(struct pdt_packet, arms) == 164 &&
               sizeof(struct pdt_packet) <= ACCU_probe_packet_BYTES && sizeof(struct pdt_save) <= 128,
               "PDT1 assembly and wire layout");
_Static_assert((PDT_HANDLER & 0x3fff) == (PDT_I_ALIAS & 0x3fff) &&
               (PDT_I_SHAM & 0x3fff) == 0x1400 && (PDT_RUNNER & 0x3fff) == 0x2000 &&
               (PDT_FRAME & 0x1fff) == (PDT_D_ALIAS & 0x1fff) &&
               (PDT_FRAME & 0x1fff) == 0x800 && (PDT_D_SHAM & 0x1fff) == 0x1800 &&
               (PDT_LIVE & 0x1fff) == 0x1c00 && PDT_FRAME_BYTES == 16 * 16 &&
               PDT_LIVE_BYTES < 0x400 && PDT_SAVED + 128 <= (PDT_CALL_STACK & ~0x20000000u) - 96 &&
               (PDT_DEST & 0xfff) == 0x800 && PDT_I_SHAM + PDT_H_BYTES < PDT_FRAME &&
               (PDT_DEST | 0x80000000) + PDT_BYTES + PDT_GUARD < ACCU_SCRATCH_BASE + ACCU_PROBE_PACKET_OFFSET &&
               PDT_HANDLER >= ACCU_SCRATCH_BASE && PDT_BYTES + 511 + 384 <= ASSET_BYTES,
               "PDT1 disjoint cache indices and generated data ranges");

extern const uint32_t pdt_handler[], pdt_handler_end[], pdt_runner[], pdt_runner_end[];
extern const uint32_t pdt_offer[], pdt_spin[], pdt_spin_end[], pdt_resume[], pdt_cause_poll[];
extern const uint32_t pdt_offer_beam_after[];
extern const uint32_t pdt_runner_prefill[], pdt_beam_poll[], pdt_open_wait[];
extern const uint32_t pdt_compare_end[], pdt_compare_prefill[], pdt_compare_branch[], pdt_compare_open[];

static inline uint32_t pdt_pc(const uint32_t *label)
{
    return PDT_RUNNER + ((uintptr_t)label - (uintptr_t)pdt_runner);
}

static PDT_CODE void pdt_vector(const uint32_t words[3])
{
    for (unsigned i = 0; i < 3; ++i)
        irq_vector[i] = words[i];
    data_cache_hit_writeback((void *)irq_vector, 12);
    inst_cache_hit_invalidate((void *)irq_vector, 12);
    sync_bus();
}

static PDT_CODE void pdt_restore(void)
{
    if (!pdt_saved.armed)
        return;
    set_cpu_status(pdt_saved.sr & ~0xff01u);
    *mi_mask = 0x555;
    if (pdt_saved.vector_installed)
        pdt_vector(pdt_saved.vector);
    if (!wait_pi_idle())
        pi[REG_STATUS] = 1;
    pi[REG_STATUS] = PI_ACK;
    pi[REG_DRAM] = pdt_saved.dram;
    pi[REG_CART] = pdt_saved.cart;

    for (unsigned i = 0; i < 4; ++i)
        pi[DOM1_LAT + i] = pdt_saved.domain[i];
    accu_probe_restore_video();
    __asm__ volatile("mtc0 %0,$14; mtc0 %1,$28; mtc0 %2,$29; nop; nop; nop"
                     :: "r"(pdt_saved.epc), "r"(pdt_saved.taglo), "r"(pdt_saved.taghi) : "memory");
    uint32_t mask = 0;
    for (unsigned i = 0; i < 6; ++i)
        mask |= (pdt_saved.mask & (1u << i) ? 2u : 1u) << (2 * i);
    *mi_mask = mask;
    sync_bus();
    pdt_saved.armed = false;
    set_cpu_status(pdt_saved.sr);
}

static PDT_CODE bool pdt_begin(struct pdt_fixture *p)
{
    const uint32_t sr = cpu_status();
    if ((sr & 0x40001eu) || (*sp_status & 0xdu) != 1 || (*dp_status & 0x742) ||
        (*si_status & 3) || !wait_pi_idle() || (pi[REG_STATUS] & 15) || (*mi & MI_PI))
        return false;
    pdt_saved = (struct pdt_save){.sr = sr, .mask = *mi_mask, .dram = pi[REG_DRAM],
        .cart = pi[REG_CART]};
    __asm__ volatile("mfc0 %0,$14; mfc0 %1,$28; mfc0 %2,$29"
                     : "=r"(pdt_saved.epc), "=r"(pdt_saved.taglo), "=r"(pdt_saved.taghi));

    for (unsigned i = 0; i < 3; ++i)
        pdt_saved.vector[i] = irq_vector[i];
    for (unsigned i = 0; i < 4; ++i)
        pdt_saved.domain[i] = pi[DOM1_LAT + i];
    set_cpu_status(sr & ~0xff01u);
    accu_probe_save_video();
    pdt_saved.armed = true;
    accu_on_cleanup(pdt_restore);
    /* RDK's synchronous DragonFS reads retire through the PI queue.
       Its manual completion poll consults MI_INTR_MASK even while
       CP0 interrupts are disabled. Enable PI in MI before lookup. */
    *mi_mask = 0x655;
    sync_bus();
    p->asset = serial_payload();
    p->source = ((p->asset + 511u) & ~511u) + 384;
    /* Preserve the free-running AI divider when the FIFO is already empty.
       A boot may leave a disabled zero-length descriptor to retire. */
    const uint32_t audio = ai[3] & 0xc0000000u;
    if (!p->asset || (p->asset & 1) || p->source + PDT_BYTES > p->asset + ASSET_BYTES ||
        ai[1] || (audio & 0x80000000u) || (audio && !accu_ai_finish_empty()) ||
        !configure_video(p->vi))
        return false;
    for (unsigned i = 0; i < 4; ++i) {
        pi[DOM1_LAT + i] = domain[i];
        sync_bus();
        p->domain[i] = pi[DOM1_LAT + i];

        if (p->domain[i] != domain[i])
            return false;
    }
    const uint32_t code[] = {0x401b4800, 0x08000000u | ((PDT_HANDLER >> 2) & 0x03ffffffu), 0};
    pdt_vector(code);
    pdt_saved.vector_installed = true;
    *mi_mask = 0x655; /* PI only. */
    sync_bus();
    return *mi_mask == MI_PI && !(pi[REG_STATUS] & 15) && !(*mi & MI_PI);
}

static inline uint32_t pdt_tag(uint32_t address, uint32_t state)
{
    return ((address & 0x1ffff000u) >> 4) | state;
}

static PDT_CODE void pdt_seed_frame(uint32_t address)
{
    data_cache_hit_writeback_invalidate((void *)(uintptr_t)(address - 16), PDT_FRAME_BYTES + 32);
    volatile uint32_t *const words = (void *)(uintptr_t)((address - 16) | 0x20000000u);
    for (unsigned i = 0; i < PDT_FRAME_BYTES / 4 + 8; ++i)
        words[i] = PDT_FILL;
}

static PDT_CODE void pdt_snapshots(struct pdt_arm *a, bool after)
{
    const uint32_t sp = *sp_status, dp = *dp_status, sound = ai[1] | (ai[3] & 0xc0000000u);
    const uint32_t si = *si_status, ri = *(volatile const uint32_t *)0xa4700010u;
    if (after) {
        a->sp_after = sp;
        a->dp_after = dp;
        a->ai_after = sound;
        a->si_after = si;
        a->ri_after = ri;
    } else {
        a->sp_before = sp;
        a->dp_before = dp;
        a->ai_before = sound;
        a->si_before = si;
        a->ri_before = ri;
    }

    if ((sp & 0xdu) != 1 || (dp & 0x742) || sound || (si & 3) || !(ri & 0x20000) || vi[9])
        a->flags |= BAD_SETUP;
}

static PDT_CODE unsigned pdt_block_flags(const struct pdt_fixture *p, const struct pdt_arm *a, unsigned i,
                                         unsigned bytes, uint32_t earliest, uint32_t latest, unsigned last_beam)
{
    const struct pdt_live *const s = &a->time;
    const struct pdt_block *const b = &s->blocks[i];
    const bool held = a->mode == PDT_HELD;
    const unsigned before = b->beam_before & 0x3fe, after = b->beam_after & 0x3fe;
    unsigned flags = 0;
    if (b->bytes != bytes || b->issue.hi - b->issue.lo > 48 ||
        (!i && (b->issue.lo - s->edge.hi < earliest || b->issue.hi - s->edge.lo > latest ||
                before < s->beam || before > last_beam || after < s->beam || after > last_beam)) ||
        (i && b->issue.lo - s->blocks[i - 1].resume > 2048))
        flags |= BAD_ISSUE;

    if ((b->start_mi & MI_PI) || (b->start_pi & 15) || !(b->mi & MI_PI) ||
        (b->mi & ~MI_PI) != b->start_mi || (b->irq_pi & 15) != PI_IRQ ||
        b->clear_mi != b->start_mi || b->end_mi != b->start_mi || (b->end_pi & 15) ||
        (b->exit_sr & 0xff07u) != (held ? CAUSE_IP2 : CAUSE_IP2 | 1u))
        flags |= BAD_IRQ;
    if (held) {
        if (b->entry || b->eret || !(b->raw_cause & CAUSE_IP2) ||
            b->raw.hi - b->raw.lo > 64 || b->raw.lo - b->issue.hi > PDT_WAIT ||
            b->recognition.lo - b->raw.hi > 128)
            flags |= BAD_DELIVERY;
    } else if (b->raw.lo || b->raw.hi || (b->cause & 0x47cu) != CAUSE_IP2 ||
               (b->entry_sr & 0xff07u) != (CAUSE_IP2 | 3u) ||
               b->epc < p->spin || b->epc >= p->spin_end || b->reg_errors ||
               b->entry - b->issue.hi > PDT_WAIT || b->context - b->entry > 4096 ||
               b->recognition.lo - b->context > 2048 || b->eret - b->clear.hi > 4096 ||
               b->resume - b->eret > 512) {
        flags |= BAD_DELIVERY;
    }

    if (b->recognition.hi - b->recognition.lo > 128 || b->ack.lo - b->recognition.hi > 256 ||
        b->ack.hi - b->ack.lo > 64 || b->clear.lo - b->ack.hi > 256 ||
        b->clear.hi - b->clear.lo > 128 || b->resume - b->clear.hi > 4096)
        flags |= BAD_IRQ;
    if (b->end_cart != p->source + 4096 * i + bytes || b->end_dram != p->dest + 4096 * i + bytes)
        flags |= BAD_DATA;
    return flags;
}

static PDT_CODE bool pdt_bank_reference(struct pdt_bank_trace *bank)
{
    volatile const uint32_t *const ri = (void *)0xa4700010u;
    const uint32_t select = 0x10000, enable = 0x20000;
    /* Start acquisition two lines earlier than the original aperture
       needed for a fall/rise pair. A cold PDE1 visit saw a fall at
       198 and reached the search deadline before the next observed
       rise. The accepted rise still has to precede line 204. */
    if (!wait_line(PIG_LINE - 20))
        return false;
    uint32_t previous_lo = TICKS_READ();
    const uint32_t start = previous_lo;
    uint32_t previous = *ri;
    bool fell = false;
    do {
        const uint32_t lo = TICKS_READ(), word = *ri, hi = TICKS_READ();
        if ((word ^ previous) == select) {
            if (!(word & select)) {
                bank->fall = (struct pdt_bank_edge){{previous_lo, hi}, previous, word, vi[4]};
                fell = true;
            } else if (fell) {
                bank->rise = (struct pdt_bank_edge){{previous_lo, hi}, previous, word, vi[4]};
                return (word & enable) && bank->fall.time.hi - bank->fall.time.lo <= 128 &&
                       bank->rise.time.hi - bank->rise.time.lo <= 128 &&
                       (bank->rise.beam & 0x3fe) < PIG_LINE - 4;
            }
        }
        previous = word;
        previous_lo = lo;
        /* Leave room for refresh between RI commands. The search covers
           six nominal refresh intervals and ends before the VI offer. */
        while (TICKS_READ() - hi < 48) {}
    } while (previous_lo - start < 18000);
    return false;
}

static PDT_CODE void pdt_measure_train(const struct pdt_fixture *p, struct pdt_arm *a, unsigned chunks,
                                      const unsigned lengths[PDT_CHUNKS], bool live_lengths,
                                      struct pdt_bank_trace *bank, uint32_t earliest, uint32_t latest,
                                      unsigned last_beam)
{
    const uint32_t begin = TICKS_READ();
    const bool dirty = a->mode == PDT_D_DIRTY, conflict = a->mode == PDT_I_CONFLICT, held = a->mode == PDT_HELD;
    volatile uint16_t *const dest = (void *)(0xa0000000u | PDT_DEST);
    data_cache_hit_writeback_invalidate((void *)(0x80000000u + PDT_DEST - PDT_GUARD), PDT_BYTES + 2 * PDT_GUARD);
    for (int i = -PDT_GUARD / 2; i < (PDT_BYTES + PDT_GUARD) / 2; ++i)
        dest[i] = SENTINEL;
    pdt_seed_frame(PDT_FRAME);
    pdt_seed_frame(PDT_D_SHAM);
    pdt_seed_frame(PDT_D_ALIAS);

    memset(&PDT_WORK, 0, sizeof PDT_WORK);
    PDT_WORK.source = p->source;
    PDT_WORK.line = PIG_LINE;
    PDT_WORK.raw = held;
    if (live_lengths)
        for (unsigned i = 0; i < chunks; ++i)
            PDT_WORK.blocks[i].bytes = lengths[i];
    const uint32_t instruction = held ? *pdt_cause_poll : 0x0000d025u; /* OR k0, zero, zero */
    accu_install_code((void *)(p->spin + 4), &instruction, sizeof instruction);
    pdt_snapshots(a, false);
    sync_bus();
    if (a->flags)
        return;
    if (bank && !pdt_bank_reference(bank)) {
        a->flags |= BAD_BEAM;
        return;
    }
    const uint32_t sr = (pdt_saved.sr & ~0xff01u) | CAUSE_IP2 | !held;
    typedef void (*runner)(struct pdt_live *, uint32_t, uint32_t, uint32_t);
    ((runner)PDT_RUNNER)(&PDT_WORK, sr, conflict ? PDT_I_ALIAS : PDT_I_SHAM,
                          dirty ? PDT_D_ALIAS : PDT_D_SHAM);
    pdt_snapshots(a, true);
    if (bank) {
        bank->post.lo = TICKS_READ();
        bank->word = *(volatile const uint32_t *)0xa4700010u;
        bank->post.hi = TICKS_READ();
        bank->beam = vi[4];
        if (!(bank->word & 0x20000) || ((bank->word ^ bank->rise.after) & ~0x10000u))
            a->flags |= BAD_SETUP;
    }
    a->time = PDT_WORK;

    const struct pdt_live *const s = &a->time;
    if (s->stop || s->complete != chunks || s->edge.hi - s->edge.lo > 128 ||
        s->beam != PIG_LINE || s->pre_beam != PIG_LINE - 2)
        a->flags |= BAD_BEAM;
    if ((a->ri_before ^ a->ri_after) & ~0x10000u)
        a->flags |= BAD_SETUP;
    if (s->stop || s->complete != chunks)
        return;
    for (unsigned i = 0; i < chunks; ++i)
        a->flags |= pdt_block_flags(p, a, i, lengths[i], earliest, latest, last_beam);

    const unsigned handler_tail = (uintptr_t)pdt_handler_end - (uintptr_t)pdt_handler - 32;
    const uint32_t i_tag = conflict ? PDT_I_ALIAS : PDT_HANDLER, d_tag = dirty ? PDT_D_ALIAS : PDT_FRAME;
    for (unsigned i = 0; i < 2; ++i) {
        a->flags |= ((s->i_pre[i] & PDT_TAG_MASK) != pdt_tag(i_tag + i * handler_tail, 0x80) ||
                     (s->i_post[i] & PDT_TAG_MASK) != pdt_tag(PDT_HANDLER + i * handler_tail, 0x80) ||
                     (s->d_pre[i] & PDT_TAG_MASK) != pdt_tag(d_tag + i * (PDT_FRAME_BYTES - 16), 0xc0) ||
                     (s->d_post[i] & PDT_TAG_MASK) != pdt_tag(PDT_FRAME + i * (PDT_FRAME_BYTES - 16), 0xc0)) ? PDT_FAIL_TAG : 0;
        a->victim_errors += (s->victim_pre[i] != PDT_FILL) +
                            (s->victim_post[i] != (dirty ? PDT_MARK : PDT_FILL));
    }

    const volatile uint32_t *const victim = (void *)(PDT_D_ALIAS | 0x20000000u);
    const volatile uint32_t *const frame = (void *)(PDT_FRAME | 0x20000000u);
    data_cache_hit_writeback((void *)PDT_FRAME, PDT_FRAME_BYTES);
    for (int i = -4; i < PDT_FRAME_BYTES / 4 + 4; ++i) {
        const bool active = i >= 0 && i < PDT_FRAME_BYTES / 4;
        const uint32_t frame_word = active && !held && (i & 3) < 2 ? ((i & 3) ? 0x5200u + i / 4 : 0) : PDT_FILL;
        const uint32_t victim_word = active && dirty && (i & 3) == 2 ? PDT_MARK : PDT_FILL;
        a->victim_errors += (victim[i] != victim_word) + (frame[i] != frame_word);
    }

    const unsigned source_word = (p->source - p->asset) / 2;
    uint32_t hash = 2166136261u;
    for (int i = -PDT_GUARD / 2; i < (PDT_BYTES + PDT_GUARD) / 2; ++i) {
        const uint16_t observed = dest[i];
        const unsigned chunk = (unsigned)i / (4096 / 2);
        const unsigned offset = (unsigned)i % (4096 / 2);
        if (chunk >= chunks || offset >= lengths[chunk] / 2) {
            a->guard_errors += observed != SENTINEL;
        } else {
            const unsigned at = source_word + i;
            const uint16_t expected = at * 0x9e37u ^ (at >> 3) ^ 0x4567u;
            a->payload_errors += observed != expected;
            hash = (hash ^ observed) * 16777619u;
        }
    }
    a->data_hash = hash;

    if (a->payload_errors || a->guard_errors || a->victim_errors)
        a->flags |= BAD_DATA;
    a->elapsed = TICKS_READ() - begin;
}

static PDT_CODE void pdt_measure_prefix(const struct pdt_fixture *p, struct pdt_arm *a,
                                       unsigned first, unsigned third, struct pdt_bank_trace *bank)
{
    const unsigned lengths[PDT_CHUNKS] = {first ? first : 4096, 4096, third, PDT_TAIL};
    pdt_measure_train(p, a, first ? 1 : PDT_CHUNKS, lengths, bank && !first, bank,
                      PDT_OPEN, PDT_OPEN + 192, PIG_LINE);
}

static PDT_CODE void pdt_measure(const struct pdt_fixture *p, struct pdt_arm *a)
{
    pdt_measure_prefix(p, a, 0, 4096, NULL);
}

struct pdt_band { int32_t lo, hi; };

static inline struct pdt_band pdt_subtract(struct bracket later, struct bracket earlier)
{
    return (struct pdt_band){
        (int32_t)(later.lo - earlier.hi), (int32_t)(later.hi - earlier.lo),
    };
}

/* Follow successive deliveries within one transfer. The first arrival includes
 * startup work that does not recur at every service interval. */
static inline struct pdt_band pdt_arrival(const struct pdt_block *b, bool held)
{
    return pdt_subtract(held ? b->raw : (struct bracket){b->entry, b->entry}, b->issue);
}

static PDT_CODE void pdt_grade(struct accu_result *result, struct pdt_packet *p)
{
    for (unsigned i = 0; !p->flags && i < p->complete; ++i) {
        struct pdt_arm *const a = &p->arms[i];
        const unsigned base = a->visit * PDT_MODES;
        const struct pdt_arm *const held = &p->arms[base + (a->visit ? PDT_MODES - 1 - PDT_HELD : PDT_HELD)];
        const struct pdt_band phase = pdt_subtract(a->time.blocks[0].issue, a->time.edge);
        const struct pdt_band reference = pdt_subtract(held->time.blocks[0].issue, held->time.edge);
        if (a->time.beam != held->time.beam || phase.lo > reference.hi || reference.lo > phase.hi) {
            a->flags |= PDT_FAIL_MATCH;
            p->flags |= PDT_FAIL_MATCH;
        }
    }

    accu_exact(result, p->flags, 0);
    if (p->flags)
        return;

    /* The first offer shares the physical beam gate. Later offers retain
       their own Count brackets because handler work shifts the next launch.
       Console calibration and bracket margins are in qualification/memory. */
    static const struct pdt_band first[PDT_MODES] PDT_DATA = {
        [PDT_HELD] = {36557, 36586},
        [PDT_WARM] = {36563, 36583},
        [PDT_I_CONFLICT] = {36564, 36583},
        [PDT_D_DIRTY] = {36563, 36579},
    };
    static const struct pdt_band later[PDT_CHUNKS - 1] PDT_DATA = {
        {36530, 36636}, {36539, 36655}, {10502, 10578},
    };
    for (unsigned i = 0; i < p->complete; ++i) {
        const struct pdt_arm *const a = &p->arms[i];
        const unsigned base = a->visit * PDT_MODES;
        const struct pdt_arm *const h = &p->arms[base + (a->visit ? PDT_MODES - 1 - PDT_HELD : PDT_HELD)];
        const struct pdt_arm *const warm = &p->arms[base + (a->visit ? PDT_MODES - 1 - PDT_WARM : PDT_WARM)];
        const bool held = a->mode == PDT_HELD;

        const struct pdt_band arrival = pdt_arrival(&a->time.blocks[0], held);
        const struct pdt_band raw = pdt_arrival(&h->time.blocks[0], true);
        ACCU_TIMING_WINDOW(pdt_subtract(a->time.blocks[0].issue, a->time.edge), (struct pdt_band){553, 595});
        if (!held)
            accu_timing_overlaps(arrival.lo - raw.hi, arrival.hi - raw.lo, -12, 12);
        for (unsigned b = 0; b < PDT_CHUNKS; ++b) {
            const struct pdt_block *const sample = &a->time.blocks[b];
            const bool cold_i = b == 0 && a->mode == PDT_I_CONFLICT;
            const bool cold_d = b == 0 && a->mode == PDT_D_DIRTY;
            const struct bracket resume = {sample->resume, sample->resume};
            const struct pdt_band io = pdt_arrival(sample, held);
            const struct pdt_band service = pdt_subtract(sample->ack, sample->recognition);
            const struct pdt_band depart = pdt_subtract(resume, sample->ack);
            ACCU_TIMING_WINDOW(io, b ? later[b - 1] : first[a->mode]);
            accu_timing_in_range(sample->recognition.hi - sample->recognition.lo, cold_d ? 10 : 5, cold_d ? 14 : 8);
            accu_timing_overlaps(service.lo, service.hi, cold_i ? 36 : 14, cold_i ? 48 : 28);
            accu_timing_overlaps(depart.lo, depart.hi, held ? 12 : cold_i ? 132 : 24, held ? 16 : cold_i ? 139 : 29);
            if (!held) {
                const uint32_t saved = sample->context - sample->entry;
                accu_timing_in_range(saved, cold_i ? 85 : cold_d ? 548 : 17, cold_i ? 91 : cold_d ? 564 : 19);
                accu_timing_in_range(sample->resume - sample->eret, 2, 3);
                if (cold_i || cold_d) {
                    const struct pdt_block *const control = &warm->time.blocks[0];
                    const int32_t cost = saved - (control->context - control->entry);
                    accu_timing_in_range(cost, cold_i ? 66 : 528, cold_i ? 74 : 548);
                }
            }
            if (b + 1 < PDT_CHUNKS)
                ACCU_TIMING_WINDOW(pdt_subtract(a->time.blocks[b + 1].issue, resume),
                                   (struct pdt_band){held ? 90 : 108, held ? 97 : 116});
        }
    }

    accu_timing_finish(result);
}

static PDT_CODE bool pdt_setup(struct pdt_fixture *f)
{
    f->dest = PDT_DEST;
    f->vector = (uintptr_t)irq_vector;
    f->handler = PDT_HANDLER;
    f->runner = PDT_RUNNER;
    f->offer = pdt_pc(pdt_offer);
    f->spin = pdt_pc(pdt_spin);
    f->spin_end = pdt_pc(pdt_spin_end);
    f->resume = pdt_pc(pdt_resume);
    f->frame = PDT_FRAME;
    pdt_saved.armed = false;

    if (!pdt_begin(f))
        return false;
    const size_t bytes = (uintptr_t)pdt_handler_end - (uintptr_t)pdt_handler;
    const size_t runner_bytes = (uintptr_t)pdt_runner_end - (uintptr_t)pdt_runner;
    if (bytes > PDT_H_BYTES || runner_bytes > PDT_RUN_BYTES)
        return false;
    accu_install_code((void *)PDT_HANDLER, pdt_handler, bytes);
    accu_install_code((void *)PDT_I_ALIAS, pdt_handler, bytes);
    accu_install_code((void *)PDT_I_SHAM, pdt_handler, bytes);
    accu_install_code((void *)PDT_RUNNER, pdt_runner, runner_bytes);
    return true;
}

static PDT_CODE unsigned pdt_finish(void)
{
    unsigned flags = 0;
    const bool armed = pdt_saved.armed;
    if (armed && ((*mi & MI_PI) || (pi[REG_STATUS] & 15)))
        flags |= BAD_LATE_IRQ;
    pdt_restore();
    if (armed) {
        for (unsigned i = 0; i < 3; ++i)
            if (irq_vector[i] != pdt_saved.vector[i])
                flags |= PDT_FAIL_RESTORE;

        for (unsigned i = 0; i < 4; ++i)
            if (pi[DOM1_LAT + i] != pdt_saved.domain[i])
                flags |= PDT_FAIL_RESTORE;
        if (cpu_status() != pdt_saved.sr || *mi_mask != pdt_saved.mask || (pi[REG_STATUS] & 15))
            flags |= PDT_FAIL_RESTORE;
    }
    return flags;
}

static PDT_CODE void pdt_run(struct accu_result *result, bool full)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    const uint32_t begin = TICKS_READ();
    struct pdt_packet *const p = (void *)ACCU_SCRATCH(probe_packet);
    memset(p, 0, sizeof *p);
    p->magic = PDT_MAGIC;
    p->version = 1;
    p->full = full;
    p->expected = full ? 2 * PDT_MODES : PDT_MODES;
    p->stride = sizeof(struct pdt_arm);

    if (!pdt_setup(&p->fixture)) {
        p->flags = BAD_SETUP;
    } else {
        for (unsigned i = 0; i < p->expected; ++i) {
            struct pdt_arm *const a = &p->arms[p->complete++];
            a->visit = i / PDT_MODES;
            a->mode = a->visit ? PDT_MODES - 1 - i % PDT_MODES : i % PDT_MODES;
            pdt_measure(&p->fixture, a);
            p->flags |= a->flags;
            if (a->flags & (BAD_IRQ | BAD_BEAM | BAD_SETUP))
                break;
        }
    }
    p->flags |= pdt_finish();

    if (p->complete != p->expected)
        p->flags |= BAD_SETUP;
    pdt_grade(result, p);
    p->grade = *result;
    p->elapsed = TICKS_READ() - begin;
    const size_t bytes = offsetof(struct pdt_packet, arms) + sizeof(struct pdt_arm) * p->complete;
    data_cache_hit_writeback(p, bytes);
    accu_probe_capture(full ? PROBE_ID : PDT_ID, p, bytes);
}

static PDT_CODE void pdt_default(struct accu_result *result)
{
    pdt_run(result, false);
}

#include "pi_delivery_origin.inc"
#include "pi_delivery_refresh.inc"

#undef PDT_CODE
#undef PDT_DATA
