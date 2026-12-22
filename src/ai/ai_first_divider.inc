#include "ai_first_divider_layout.h"
#include "probe_devices.h"

#define AFD_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.122.ai_first_divider")))
#define AFD_DATA __attribute__((section(".rodata.accu64.after_scopes.final.122.ai_first_divider")))

enum { AFD_FIRST, AFD_SHAM, AFD_SAME, AFD_CHANGED, AFD_ARMS };
enum {
    AFD_MAGIC = 0x41464431, /* AFD1 */
    AFD_AGE = 65536, AFD_LATE = 389, AFD_OFFER_AGE = AFD_AGE + 4 * 2979 + 1480,
    AFD_PREVIOUS_RATE = 1008, AFD_PERIOD = 1522,
    AFD_PCM_OFFSET = 0x100, AFD_GUARD = 0x35ec719a,
    AFD_BAD_ENTRY = 1, AFD_BAD_PHASE = 2, AFD_BAD_FIFO = 4, AFD_BAD_IRQ = 8,
    AFD_BAD_LEN = 16, AFD_BAD_CLOCK = 32, AFD_BAD_PCM = 64,
    AFD_BAD_OPENING = 128, AFD_BAD_CADENCE = 256, AFD_BAD_STEREO_PHASE = 512,
};

struct afd_read { uint32_t lo, value, hi; };
struct afd_bracket { uint32_t lo, hi; };
struct afd_state { uint32_t lo; struct accu_ai_sample sample; uint32_t hi; };
struct afd_cut { struct afd_read old, next, status; };
struct afd_arm {
    uint32_t mode, flags, start_at, offer_at, address, bitrate;
    struct afd_bracket seed, anchor;
    struct afd_bracket dac, bit, enable;
    uint32_t beam_before, beam_after;
    struct divider_pair counter;
    struct afd_bracket offer;
    struct afd_read open_len, open_mi;
    struct afd_cut cut[2];
    struct afd_state before_ack;
    struct afd_bracket ack;
    struct afd_read after_ack;
    struct afd_state drain;
    struct divider_pair pairs[AFD_PRE_PAIRS + AFD_POST_PAIRS];
};
struct afd_packet {
    uint32_t magic, version, ready, flags, complete, variant, code, source;
    uint32_t boot_count, boot_status, boot_len, boot_mi, boot_metadata, cpu_status;
    uint32_t vi[14];
    struct afd_state entry;
    struct afd_arm arm[AFD_ARMS];
};

ACCU_SCRATCH_CHECK(ai_first_code, AFD_CODE_BYTES, 32);
_Static_assert(sizeof(struct afd_read) == 12 && sizeof(struct afd_cut) == AFD_CUT_BYTES &&
               offsetof(struct afd_arm, seed) == 24 &&
               offsetof(struct afd_arm, dac) == AFD_DAC && offsetof(struct afd_arm, bit) == AFD_BIT &&
               offsetof(struct afd_arm, counter) == AFD_COUNTER && offsetof(struct afd_arm, offer) == AFD_OFFER &&
               offsetof(struct afd_arm, cut) == AFD_CUT && offsetof(struct afd_arm, pairs) == AFD_PAIRS &&
               sizeof(struct afd_packet) <= ACCU_probe_packet_BYTES, "AFD1 packet layout");
_Static_assert(AFD_PCM_OFFSET + AFD_PCM_BYTES + 4 <= ACCU_ai_pcm_BYTES &&
               ((ACCU_SCRATCH_BASE + ACCU_ai_pcm_OFFSET + AFD_PCM_OFFSET) & 63) == 0,
               "N64 Programming Manual §8.8, AI DMA buffer alignment");

extern const uint32_t accu_ai_first_divider_program[];
extern volatile uint32_t accu_boot_entry_words[];
static const unsigned afd_bitrates[] AFD_DATA = {22, 6, 15};

static struct afd_state afd_state(void)
{
    struct afd_state state;
    state.lo = TICKS_READ();
    state.sample = accu_ai_sample_status();
    state.hi = TICKS_READ();
    return state;
}

static void afd_store(volatile uint32_t *reg, uint32_t value, struct afd_bracket *window)
{
    const uint32_t lo = TICKS_READ();
    *reg = value;
    __asm__ volatile("sync" ::: "memory");
    window->lo = lo;
    window->hi = TICKS_READ();
}

static void afd_cleanup(void)
{
    accu_ai_cleanup_setup_descriptor();
    accu_probe_restore_video();
}

static bool afd_anchor(struct afd_bracket *edge)
{
    volatile uint32_t *const current = (void *)0xa4400010u;
    const uint32_t start = TICKS_READ();
    uint32_t clear = start;
    *current = 0;
    __asm__ volatile("sync" ::: "memory");
    do {
        const uint32_t before = TICKS_READ();
        if (*mi & 8u) {
            edge->lo = clear;
            edge->hi = TICKS_READ();
            const uint32_t beam = *current;
            *current = 0;
            __asm__ volatile("sync" ::: "memory");
            return (beam & 0x3fe) == 2 && !(*mi & 8u);
        }
        clear = before;
    } while (TICKS_READ() - start < TICKS_FROM_MS(40));
    return false;
}

static bool afd_stereo_phase(const struct afd_arm *arm, const struct afd_cut *cut)
{
    /* Project the second pre-offer STATUS read to its next wrap. Use
     * one common wrap number for both ends of the LEN-edge interval.
     * Keep the two measured BITRATE bands in Count rather than rounding
     * the projection to a single clock or choosing a wrap parity. */
    const unsigned countdown = arm->counter.confirmed & 0xffff;
    const int64_t remaining = (int64_t)countdown * DIVIDER_COUNT_HZ;
    const int64_t period = (int64_t)AFD_PERIOD * DIVIDER_COUNT_HZ;
    const int64_t lo = (int64_t)(uint32_t)(cut->old.lo - arm->counter.hi) * DIVIDER_TICK_HZ - remaining;
    const int64_t hi = (int64_t)(uint32_t)(cut->next.hi - arm->counter.middle) * DIVIDER_TICK_HZ - remaining;
    const int64_t origin = (lo + hi) / (2 * period) * period;
    const bool bitrate15 = arm->bitrate == 15;
    const int64_t band_lo = (int64_t)(bitrate15 ? 465 : 190) * DIVIDER_TICK_HZ;
    const int64_t band_hi = (int64_t)(bitrate15 ? 585 : 280) * DIVIDER_TICK_HZ;
    return countdown < AFD_PERIOD && lo - origin <= band_hi && hi - origin >= band_lo;
}

static unsigned afd_check(const struct afd_arm *arm)
{
    unsigned flags = 0;
    if (arm->dac.lo - arm->start_at > 2048 || arm->dac.hi - arm->dac.lo > 48 ||
        arm->bit.hi - arm->bit.lo > 48 || arm->offer.lo - arm->offer_at > 128 ||
        arm->offer.hi - arm->offer.lo > 48 || arm->beam_before != arm->beam_after ||
        arm->pairs[AFD_PRE_PAIRS].lo - arm->bit.hi > 96)
        flags |= AFD_BAD_PHASE;
    if (arm->open_len.value != AFD_PCM_BYTES || !divider_empty(&arm->drain.sample) ||
        ((arm->counter.status | arm->counter.confirmed) & (AI_BUSY | AI_FULL)) ||
        ((arm->before_ack.sample.status | arm->before_ack.sample.confirmed) & AI_FULL) ||
        !(arm->before_ack.sample.confirmed & AI_BUSY))
        flags |= AFD_BAD_FIFO;
    if (!(arm->before_ack.sample.mi & MI_AI) || ((arm->after_ack.value | arm->drain.sample.mi) & MI_AI))
        flags |= AFD_BAD_IRQ;
    for (unsigned i = 0; i < 2; ++i) {
        const struct afd_cut *const cut = &arm->cut[i];
        const unsigned want = AFD_PCM_BYTES - 24 - 8 * i;
        if (cut->old.value != want + 8 || cut->next.value != want ||
            cut->next.hi - cut->old.lo > 128 || (int32_t)(cut->old.lo - arm->offer.hi) < 0)
            flags |= AFD_BAD_LEN;
        else if (!afd_stereo_phase(arm, cut))
            flags |= AFD_BAD_STEREO_PHASE;
    }
    const int32_t spacing_lo = arm->cut[1].old.lo - arm->cut[0].next.hi;
    const int32_t spacing_hi = arm->cut[1].next.hi - arm->cut[0].old.lo;
    /* Eight LEN bytes represent two stereo frames. The qualified AIS2
     * countdown and #416 clock put two frames near 2,931 Count. */
    if (spacing_lo > 2945 || spacing_hi < 2920)
        flags |= AFD_BAD_CADENCE;

    unsigned wraps = 0, toggles = 0;
    for (unsigned i = AFD_PRE_PAIRS; i < AFD_PRE_PAIRS + AFD_POST_PAIRS; ++i) {
        const struct divider_pair *p = &arm->pairs[i];
        if ((p->status | p->confirmed) & (AI_BUSY | AI_FULL))
            flags |= AFD_BAD_FIFO;
    }
    /* AIS2 establishes the 1,522-tick countdown and the half-period
       wrap at this rate. Check settled wraps separately from the first. */
    const struct divider_pair *const begin = &arm->pairs[AFD_PRE_PAIRS + 8];
    const struct divider_pair *const end = &arm->pairs[AFD_PRE_PAIRS + AFD_POST_PAIRS - 1];
    uint32_t previous = begin->status;
    for (const struct divider_pair *p = begin; p <= end; ++p) {
        const uint32_t status = p->confirmed;
        const unsigned old = previous & 0xffff, now = status & 0xffff;
        if (now >= AFD_PERIOD)
            flags |= AFD_BAD_CLOCK;
        wraps += now > old && now - old > AFD_PERIOD / 2;
        toggles += !!((status ^ previous) & (1u << 19));
        previous = status;
    }
    const int ticks = (int)(begin->status & 0xffff) - (int)(end->confirmed & 0xffff) + wraps * AFD_PERIOD;
    if (wraps < 4 || toggles < 2 || ticks < 0 ||
        !divider_clock_fits(ticks, end->middle - begin->middle - 1, end->hi - begin->lo + 1))
        flags |= AFD_BAD_CLOCK;

    const struct divider_pair *const pre = &arm->pairs[AFD_PRE_PAIRS - 1];
    const struct divider_pair *const post = &arm->pairs[AFD_PRE_PAIRS];
    if (arm->mode == AFD_FIRST) {
        uint32_t last = post->status & 0xffff, last_lo = post->lo;
        bool found = false;
        for (const struct divider_pair *p = post; p <= end && !found; ++p) {
            const uint32_t words[] = {p->status & 0xffff, p->confirmed & 0xffff};
            const uint32_t stamps[] = {p->lo, p->middle, p->hi};
            for (unsigned i = p == post; i < 2 && !found; ++i) {
                if (words[i] > last && words[i] - last > AFD_PERIOD / 2) {
                    found = true;
                    /* This is the first observed half-period wrap, with
                     * both the write and sample apertures included. */
                    if ((int32_t)(last_lo - arm->dac.hi) > 780 ||
                        (int32_t)(stamps[i + 1] - arm->dac.lo) < 710)
                        flags |= AFD_BAD_OPENING;
                }
                last = words[i];
                last_lo = stamps[i];
            }
        }
        if (!found || ((pre->status | pre->confirmed) & 0xffff))
            flags |= AFD_BAD_OPENING;
    } else {
        /* Keep both reload sizes eligible if the rate-change bracket
         * straddles a wrap. The packet retains which one was observed. */
        const unsigned before = pre->confirmed & 0xffff;
        const unsigned after = post->status & 0xffff;
        const unsigned prior_period = arm->mode == AFD_CHANGED ? 1010 : AFD_PERIOD;
        const unsigned earliest = post->lo - pre->hi - 1;
        const unsigned latest = post->middle - pre->middle + 1;
        const unsigned step = (before + AFD_PERIOD - after) % AFD_PERIOD;
        const bool old_reload = prior_period != AFD_PERIOD && after > before && after < prior_period &&
                                divider_clock_fits(before + prior_period - after, earliest, latest);
        if (before >= prior_period || after >= AFD_PERIOD ||
            (!divider_clock_fits(step, earliest, latest) && !old_reload))
            flags |= AFD_BAD_OPENING;
    }
    return flags;
}

static AFD_CODE unsigned afd_measure(struct afd_arm *arm, unsigned variant)
{
    volatile uint32_t *const write = (void *)0xa4500000u;
    const struct accu_ai_sample entry = accu_ai_sample_status();
    if (!divider_empty(&entry) || entry.mi & MI_AI)
        return AFD_BAD_ENTRY;
    if (arm->mode == AFD_CHANGED)
        afd_store(&write[AI_RATE], AFD_PREVIOUS_RATE, &arm->seed);
    if (!afd_anchor(&arm->anchor))
        return AFD_BAD_PHASE;
    arm->start_at = arm->anchor.hi + AFD_AGE + (variant & 1 ? AFD_LATE : 0);
    arm->offer_at = arm->anchor.hi + AFD_OFFER_AGE;
    ((void (*)(struct afd_arm *))ACCU_SCRATCH(ai_first_code))(arm);
    arm->before_ack = afd_state();
    afd_store(&write[AI_STATUS], 0, &arm->ack);
    arm->after_ack.lo = TICKS_READ();
    arm->after_ack.value = *mi;
    arm->after_ack.hi = TICKS_READ();
    do {
        arm->drain = afd_state();
        if (divider_empty(&arm->drain.sample))
            return 0;
    } while (arm->drain.hi - arm->offer.hi < 90000);
    return AFD_BAD_FIFO;
}

static AFD_CODE void ai_first_divider_scope(struct accu_result *r, unsigned variant)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(r, ACCU_SKIP_TARGETED);
        return;
    }
    enum {
#define BOOT_WORD(slot, name, operation, address) afd_boot_##name = slot,
#include "boot/boot_fields.inc"
#undef BOOT_WORD
    };
    struct afd_packet *const report = (void *)ACCU_SCRATCH(probe_packet);
    const volatile uint32_t *const boot = UncachedAddr(accu_boot_entry_words);
    volatile uint32_t *const vi = (void *)0xa4400000u;
    uint32_t *const pcm = (void *)(ACCU_SCRATCH(ai_pcm) + AFD_PCM_OFFSET);
    const unsigned pcm_words = AFD_PCM_BYTES / 4;
    boot_trace = NULL;
    memset(report, 0, sizeof *report);
    report->magic = AFD_MAGIC;
    report->version = 1;
    report->variant = variant;
    report->code = (uintptr_t)ACCU_SCRATCH(ai_first_code);
    report->source = PhysicalAddr(pcm);
    report->boot_count = boot[afd_boot_count_begin];
    report->boot_status = boot[afd_boot_ai_status];
    report->boot_len = boot[afd_boot_ai_len];
    report->boot_mi = boot[afd_boot_mi_intr];
    report->boot_metadata = boot[afd_boot_flags_metadata];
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
        /* Closed progressive NTSC, matching ART1. The compare at half-line
         * two anchors an offer near the center of a later full line. */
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
        accu_install_code(ACCU_SCRATCH(ai_first_code), accu_ai_first_divider_program, AFD_CODE_BYTES);

        for (unsigned i = 0; i < AFD_ARMS; ++i) {
            struct afd_arm *const arm = &report->arm[i];
            arm->mode = i < AFD_SAME ? i : i ^ (variant & 1);
            arm->address = report->source;
            arm->bitrate = afd_bitrates[variant / 2];
            arm->flags = afd_measure(arm, variant);
        }
        for (unsigned i = 0; i < AFD_ARMS; ++i) {
            struct afd_arm *const arm = &report->arm[i];
            if (!arm->flags)
                arm->flags = afd_check(arm);
            report->complete += arm->drain.hi != 0;
            report->flags |= arm->flags;
        }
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
                      AFD_BAD_CLOCK | AFD_BAD_LEN | AFD_BAD_OPENING | AFD_BAD_CADENCE | AFD_BAD_STEREO_PHASE);
}
