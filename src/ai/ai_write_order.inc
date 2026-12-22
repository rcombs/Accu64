#define AWO_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.123.ai_write_order")))
#define AWO_DATA __attribute__((section(".rodata.accu64.after_scopes.final.123.ai_write_order")))

enum { AWO_PRESET, AWO_EARLY, AWO_LATE };
enum { AWO_MAGIC = 0x41574f31, AWO_BITRATE = 6 }; /* AWO1 */
enum { AWO_BAD_WRITE_ORDER = 1u << 10 };

struct awo_arm {
    struct afd_arm afd;
    uint32_t rate, first_delay;
    struct afd_bracket late;
    struct divider_pair aperture[AWO_APERTURE_COUNT];
};
struct awo_packet {
    uint32_t magic, version, ready, flags, complete, variant, code, source;
    uint32_t boot_count, boot_status, boot_len, boot_mi, boot_metadata, cpu_status;
    uint32_t vi[14];
    struct afd_state entry;
    struct awo_arm arm;
};
static const struct {
    unsigned rate, mode, first_delay;
} awo_plan[] AWO_DATA = {
    {1520, AWO_PRESET, 0},
    {1520, AWO_EARLY, 0},
    {1520, AWO_LATE, 0},
    {1520, AWO_PRESET, AWO_SHIFTED_AGE},
    {1008, AWO_PRESET, 0},
    {1008, AWO_LATE, 0},
};

ACCU_SCRATCH_CHECK(ai_write_order_code, AWO_CODE_BYTES, 32);
ACCU_SCRATCH_BEFORE(ai_write_order_code, probe_packet);
_Static_assert(sizeof awo_plan / sizeof *awo_plan == ACCU_AI_WRITE_ORDER_LAST - ACCU_AI_WRITE_ORDER + 1 &&
               sizeof(struct afd_arm) == AFD_ARM_BYTES &&
               offsetof(struct afd_arm, seed) == 24 &&
               offsetof(struct awo_arm, rate) == AWO_RATE &&
               offsetof(struct awo_arm, first_delay) == AWO_FIRST_DELAY &&
               offsetof(struct awo_arm, late) == AWO_LATE_BIT &&
               offsetof(struct awo_arm, aperture) == AWO_APERTURES &&
               offsetof(struct awo_packet, arm) == offsetof(struct afd_packet, arm) &&
               sizeof(struct awo_packet) <= ACCU_probe_packet_BYTES, "AWO1 packet layout");

extern const uint32_t accu_ai_write_order_program[];

static bool awo_slot(const struct afd_bracket *slot, uint32_t gate)
{
    const int32_t delay = slot->lo - gate;
    return delay >= -8 && delay <= 32 && slot->hi - slot->lo <= 48;
}

static unsigned awo_check(const struct awo_arm *trial)
{
    const struct afd_arm *const a = &trial->afd;
    const unsigned ages[] = {trial->first_delay, 140, 300, 445};
    const unsigned period = trial->rate + 2; /* AIS2 countdown in NTSC divider ticks. */
    unsigned flags = 0;
    if (!awo_slot(&a->dac, a->start_at) || !awo_slot(&a->seed, a->dac.lo + AWO_PRESET_AGE) ||
        !awo_slot(&a->bit, a->dac.lo + AWO_EARLY_AGE) ||
        !awo_slot(&trial->late, a->dac.lo + AWO_LATE_AGE) ||
        a->offer.lo - a->offer_at > 128 || a->offer.hi - a->offer.lo > 48 ||
        a->beam_before != a->beam_after || a->beam_before != 54)
        flags |= AFD_BAD_PHASE;
    for (unsigned i = 0; i < AWO_APERTURE_COUNT; ++i) {
        const struct divider_pair *const peek = &trial->aperture[i];
        if (peek->lo - a->dac.lo - ages[i] > 48 || peek->hi - peek->lo > 96)
            flags |= AFD_BAD_PHASE;
    }
    if ((int32_t)(trial->aperture[0].hi - a->bit.lo) > 0)
        flags |= AFD_BAD_PHASE;
    if ((a->pairs[0].status | a->pairs[0].confirmed) & 0xffff)
        flags |= AFD_BAD_ENTRY;

    const struct afd_bracket *const writes[] = {&a->seed, &a->bit, &trial->late};
    const struct afd_bracket *const bit = writes[a->mode];
    for (unsigned i = 0; i < AWO_APERTURE_COUNT; ++i) {
        const struct divider_pair *const pair = &trial->aperture[i];
        const bool before_bit = (int32_t)(pair->hi - bit->lo) <= 0;
        const bool after_bit = (int32_t)(pair->lo - bit->hi) >= 0;
        const bool running = ((pair->status | pair->confirmed) & 0xffff) != 0;
        if (!before_bit && !after_bit)
            flags |= AFD_BAD_PHASE;
        else if (running != after_bit)
            flags |= AWO_BAD_WRITE_ORDER;
    }

    if (!a->open_len.value || a->open_len.value > AFD_PCM_BYTES || (a->open_len.value & 7) ||
        !divider_empty(&a->drain.sample) ||
        ((a->counter.status | a->counter.confirmed) & (AI_BUSY | AI_FULL)) ||
        ((a->before_ack.sample.status | a->before_ack.sample.confirmed) & AI_FULL) ||
        !(a->before_ack.sample.confirmed & AI_BUSY))
        flags |= AFD_BAD_FIFO;
    if (!(a->before_ack.sample.mi & MI_AI) || ((a->after_ack.value | a->drain.sample.mi) & MI_AI))
        flags |= AFD_BAD_IRQ;

    for (unsigned i = 0; i < 2; ++i) {
        const struct afd_cut *const cut = &a->cut[i];
        const unsigned want = AFD_PCM_BYTES - 24 - 8 * i;
        if (cut->old.value != want + 8 || cut->next.value != want ||
            cut->next.hi - cut->old.lo > 128 || (int32_t)(cut->old.lo - a->offer.hi) < 0)
            flags |= AFD_BAD_LEN;
    }
    /* Two stereo frames per eight-byte length step. Count runs at half
       PClock (VR4300 User's Manual §6.3.3), and AIS2 measures two
       countdown wraps per frame at the programmed NTSC rate. */
    const int cadence = (uint64_t)period * 4 * DIVIDER_COUNT_HZ / DIVIDER_TICK_HZ;
    const int32_t spacing_lo = a->cut[1].old.lo - a->cut[0].next.hi;
    const int32_t spacing_hi = a->cut[1].next.hi - a->cut[0].old.lo;
    if (spacing_lo > cadence + 48 || spacing_hi < cadence - 48)
        flags |= AFD_BAD_CADENCE;

    /* Score the settled rate. Keep the fine origin and STATUS bit
       transitions as observations at their actual read apertures. */
    const struct divider_pair *const begin = &a->pairs[AFD_PRE_PAIRS + 8];
    const struct divider_pair *const end = &a->pairs[AFD_PRE_PAIRS + AFD_POST_PAIRS - 1];
    unsigned wraps = 0, previous = begin->status & 0xffff;
    for (const struct divider_pair *p = begin; p <= end; ++p) {
        const unsigned now = p->confirmed & 0xffff;
        if (now >= period || ((p->status | p->confirmed) & (AI_BUSY | AI_FULL)))
            flags |= AFD_BAD_CLOCK;
        wraps += now > previous && now - previous > period / 2;
        previous = now;
    }
    const int ticks = (int)(begin->status & 0xffff) - (int)(end->confirmed & 0xffff) + (int)(wraps * period);
    if (wraps < 4 || ticks < 0 ||
        !divider_clock_fits(ticks, end->middle - begin->middle - 1, end->hi - begin->lo + 1))
        flags |= AFD_BAD_CLOCK;
    return flags;
}

static AWO_CODE unsigned awo_measure(struct awo_arm *trial)
{
    struct afd_arm *const a = &trial->afd;
    volatile uint32_t *const write = (void *)0xa4500000u;
    if (!afd_anchor(&a->anchor))
        return AFD_BAD_PHASE;
    a->start_at = a->anchor.hi + AFD_AGE;
    a->offer_at = a->anchor.hi + AFD_OFFER_AGE;
    ((void (*)(struct afd_arm *))ACCU_SCRATCH(ai_write_order_code))(a);
    a->before_ack = afd_state();
    afd_store(&write[AI_STATUS], 0, &a->ack);
    a->after_ack.lo = TICKS_READ();
    a->after_ack.value = *mi;
    a->after_ack.hi = TICKS_READ();
    do {
        a->drain = afd_state();
        if (divider_empty(&a->drain.sample))
            return awo_check(trial);
    } while (a->drain.hi - a->offer.hi < 90000);
    return awo_check(trial) | AFD_BAD_FIFO;
}

static AWO_CODE void ai_write_order_scope(struct accu_result *r, unsigned variant)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(r, ACCU_SKIP_TARGETED);
        return;
    }
    enum {
#define BOOT_WORD(slot, name, operation, address) awo_boot_##name = slot,
#include "boot/boot_fields.inc"
#undef BOOT_WORD
    };
    struct awo_packet *const report = (void *)ACCU_SCRATCH(probe_packet);
    struct awo_arm *const arm = &report->arm;
    const volatile uint32_t *const boot = UncachedAddr(accu_boot_entry_words);
    volatile uint32_t *const vi = (void *)0xa4400000u;
    uint32_t *const pcm = (void *)(ACCU_SCRATCH(ai_pcm) + AFD_PCM_OFFSET);
    const unsigned pcm_words = AFD_PCM_BYTES / 4;
    boot_trace = NULL;
    memset(report, 0, sizeof *report);
    report->magic = AWO_MAGIC;
    report->version = 1;
    report->variant = variant;
    report->code = (uintptr_t)ACCU_SCRATCH(ai_write_order_code);
    report->source = PhysicalAddr(pcm);
    report->boot_count = boot[awo_boot_count_begin];
    report->boot_status = boot[awo_boot_ai_status];
    report->boot_len = boot[awo_boot_ai_len];
    report->boot_mi = boot[awo_boot_mi_intr];
    report->boot_metadata = boot[awo_boot_flags_metadata];
    uint32_t sr;
    __asm__ volatile("mfc0 %0,$12" : "=r"(sr));
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(sr & ~1u) : "memory");
    __asm__ volatile("mfc0 %0,$12" : "=r"(report->cpu_status));
    report->entry = afd_state();

    if (!divider_empty(&report->entry.sample) || report->entry.sample.mi & MI_AI) {
        report->flags = AFD_BAD_ENTRY;
    } else {
        accu_probe_save_video();
        accu_on_cleanup(afd_cleanup);
        /* Same progressive NTSC geometry and silent PCM as AFD1. */
        const uint32_t mode[14] = {
            0x13016, 0, 320, 2, 0, 0x03e52239, 525, 3093, 0x0c150c15,
            0, 0x03ff0000, 0x000e0204, 512, 1024,
        };
        vi[0] = 0;
        for (unsigned i = 1; i < 14; ++i)
            vi[i] = mode[i];
        vi[0] = mode[0];
        __asm__ volatile("sync" ::: "memory");
        for (unsigned i = 0; i < 14; ++i)
            report->vi[i] = vi[i];
        pcm[-1] = AFD_GUARD;
        memset(pcm, 0, AFD_PCM_BYTES);
        pcm[pcm_words] = ~AFD_GUARD;
        data_cache_hit_writeback(pcm - 1, AFD_PCM_BYTES + 8);
        accu_install_code(ACCU_SCRATCH(ai_write_order_code), accu_ai_write_order_program, AWO_CODE_BYTES);

        arm->afd.mode = awo_plan[variant].mode;
        arm->afd.bitrate = AWO_BITRATE;
        arm->afd.address = report->source;
        arm->rate = awo_plan[variant].rate;
        arm->first_delay = awo_plan[variant].first_delay;
        arm->afd.flags = awo_measure(arm);
        report->flags = arm->afd.flags;
        report->complete = arm->afd.drain.hi != 0;
        const volatile uint32_t *const raw = UncachedAddr(pcm);
        if (raw[-1] != AFD_GUARD || raw[pcm_words] != (uint32_t)~AFD_GUARD)
            report->flags |= AFD_BAD_PCM;
        for (unsigned i = 0; i < pcm_words; ++i)
            if (raw[i])
                report->flags |= AFD_BAD_PCM;
    }
    report->ready = 1;
    data_cache_hit_writeback(report, sizeof *report);
    accu_probe_capture(AI_BOOT_SETUP_ID, report, sizeof *report);
    accu_exact_scored(r, report->flags,
                     AFD_BAD_CLOCK | AFD_BAD_LEN | AFD_BAD_CADENCE | AWO_BAD_WRITE_ORDER);
}
