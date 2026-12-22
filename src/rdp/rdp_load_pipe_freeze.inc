#include "rdp_load_pipe_freeze_layout.h"

#define FREEZE_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.10.rdp_load_pipe_freeze")))
#define FREEZE_DATA __attribute__((section(".rodata.accu64.after_scopes.final.10.rdp_load_pipe_freeze")))

enum {
    TFR_MAGIC = 0x54465231, /* TFR1 */
    TFR_VISITS = 2, TFR_MODES = 4, TFR_LISTS = 2,
    TFR_EARLY = 48, TFR_LIVE = 136, TFR_THAW = 432,
    TFR_FIRST_HELD = 176, TFR_LAST_HELD = 336, TFR_LATE_MI = 400,
    TFR_POST_TMEM_AGE = 496, TFR_POST_STATUS_AGE = 528,
    TFR_SET_FREEZE = 0x08, TFR_CLEAR_FREEZE = 0x04, TFR_FROZEN = 0x02,
    TFR_LATE = 32768,
};
enum {
    TFR_PRE_STATUS, TFR_PRE_TMEM, TFR_EARLY_STATUS, TFR_EARLY_TMEM,
    TFR_HELD_STATUS, TFR_HELD_TMEM, TFR_HELD_CURRENT, TFR_POST_STATUS, TFR_POST_TMEM,
    TFR_IRQ, TFR_OBSERVERS,
    TFR_BOUND_STATUS = TFR_OBSERVERS, TFR_BOUND_TMEM, TFR_BOUND_IRQ, TFR_ALL_OBSERVERS,
    TFR_ARMS = (TFR_MODES * TFR_LISTS - 1) * TFR_OBSERVERS,
    TFR_RECIPROCAL = TFR_VISITS * TFR_ARMS, TFR_TOTAL = TFR_RECIPROCAL + 2,
};

struct freeze_plan {
    uint32_t end, set_age, clear_age, sample_age, set_word, clear_word;
    struct short_read clock;
    struct bracket offer, set, clear;
    struct short_read sample;
    struct short_edge irq;
    uint32_t extra_age;
    struct short_read extra;
};
struct freeze_row {
    uint32_t visit, mode, load, observer, flags;
    struct freeze_plan plan;
    struct short_state before, after, late;
    struct fullsync_devices devices_before, devices_after;
    struct bracket ack_ticks;
    uint32_t ack, start, end, beam_before, beam_after;
    uint32_t source, image, block[2], pixels_hash, bad_pixels, bad_guards, bad_source, stalled;
};
struct freeze_report {
    uint32_t magic, stride, total, complete, flags, base, end, code, plan, frame_bus, seed_bus;
    uint32_t vi_control, h_start, v_start;
    struct freeze_row rows[TFR_TOTAL];
};

#define freeze_live (*(struct freeze_plan *)ACCU_SCRATCH(rdp_short_freeze_plan))
#define freeze_packet (*(struct freeze_report *)ACCU_SCRATCH(probe_packet))

ACCU_SCRATCH_CHECK(rdp_short_freeze_plan, 0x70, 16);
ACCU_SCRATCH_BEFORE(rdp_short_tmem_code, rdp_short_freeze_plan);
ACCU_SCRATCH_BEFORE(rdp_short_freeze_plan, probe_packet);
_Static_assert(offsetof(struct freeze_plan, end) == FREEZE_END && offsetof(struct freeze_plan, set_age) == FREEZE_SET_AGE &&
               offsetof(struct freeze_plan, clear_age) == FREEZE_CLEAR_AGE && offsetof(struct freeze_plan, sample_age) == FREEZE_READ_AGE &&
               offsetof(struct freeze_plan, set_word) == FREEZE_SET_WORD && offsetof(struct freeze_plan, clear_word) == FREEZE_CLEAR_WORD &&
               offsetof(struct freeze_plan, clock) == FREEZE_CLOCK && offsetof(struct freeze_plan, offer) == FREEZE_OFFER &&
               offsetof(struct freeze_plan, set) == FREEZE_SET && offsetof(struct freeze_plan, clear) == FREEZE_CLEAR &&
               offsetof(struct freeze_plan, sample) == FREEZE_SAMPLE && offsetof(struct freeze_plan, irq) == FREEZE_IRQ &&
               offsetof(struct freeze_plan, extra_age) == FREEZE_EXTRA_AGE && offsetof(struct freeze_plan, extra) == FREEZE_EXTRA &&
               sizeof(struct freeze_plan) == FREEZE_PLAN_BYTES && sizeof(struct freeze_plan) <= ACCU_rdp_short_freeze_plan_BYTES &&
               sizeof(struct freeze_row) == 328 && offsetof(struct freeze_report, rows) == 56 &&
               sizeof freeze_packet <= ACCU_probe_packet_BYTES, "Short freeze sampler and packet layout");

extern const uint32_t accu_rdp_short_freeze[], accu_rdp_short_freeze_end[];

static const struct freeze_observer {
    uint16_t phase, age;
    uintptr_t address;
} freeze_observers[TFR_ALL_OBSERVERS] FREEZE_DATA = {
    [TFR_PRE_STATUS] = {FREEZE_PRE, 0, 0xa410000c},
    [TFR_PRE_TMEM] = {FREEZE_PRE, 0, 0xa410001c},
    [TFR_EARLY_STATUS] = {FREEZE_HELD, TFR_FIRST_HELD, 0xa410000c},
    [TFR_EARLY_TMEM] = {FREEZE_HELD, TFR_FIRST_HELD, 0xa410001c},
    [TFR_HELD_STATUS] = {FREEZE_HELD, TFR_LAST_HELD, 0xa410000c},
    [TFR_HELD_TMEM] = {FREEZE_HELD, TFR_LAST_HELD, 0xa410001c},
    [TFR_HELD_CURRENT] = {FREEZE_HELD, TFR_LAST_HELD, 0xa4100008},
    /* The +496 control can precede BUSY on the reverse early-thaw visit.
     * Observe STATUS later within the upload. Keep the counter cut. */
    [TFR_POST_STATUS] = {FREEZE_POST, TFR_POST_STATUS_AGE, 0xa410000c},
    [TFR_POST_TMEM] = {FREEZE_POST, TFR_POST_TMEM_AGE, 0xa410001c},
    [TFR_IRQ] = {FREEZE_MI, TFR_LATE_MI, 0xa4300008},
    [TFR_BOUND_STATUS] = {FREEZE_STATUS_PAIR, TFR_LAST_HELD, 0xa410000c},
    [TFR_BOUND_TMEM] = {FREEZE_TMEM_PAIR, TFR_LAST_HELD, 0xa410001c},
    [TFR_BOUND_IRQ] = {FREEZE_MI, TFR_LATE_MI, 0xa4300008},
};

/* Grade only the actual access bracket. Report memory is written after it. */
FREEZE_CODE static void freeze_ack(struct freeze_row *r)
{
    uint32_t open, value, close;
    __asm__ volatile(
        ".set push\n\t"
        ".set noreorder\n\t"
        "mfc0 %0, $9\n\t"
        "sw %3, 0(%4)\n\t"
        "sync\n\t"
        "lw %1, 8(%4)\n\t"
        "mfc0 %2, $9\n\t"
        ".set pop"
        : "=&r"(open), "=&r"(value), "=&r"(close)
        : "r"(0x800u), "r"(mi_mode)
        : "memory");
    r->ack_ticks = (struct bracket){open, close};
    r->ack = value;
}

FREEZE_CODE static bool freeze_trial(struct freeze_row *r)
{
    uint16_t *const source = source_page + PAGE / sizeof(uint16_t);
    struct short_row data = {.bytes = 512, .source = PhysicalAddr(source), .load = r->load};
    if (!short_stage(&data, source)) {
        r->flags = BAD_SETUP;
        return false;
    }
    const struct freeze_observer observer = freeze_observers[r->observer];
    const uint32_t age = r->mode & 2 ? TFR_LIVE : TFR_EARLY;
    const bool freeze = r->mode & 1;
    const bool focused = r->observer >= TFR_OBSERVERS;
    freeze_live = (struct freeze_plan){
        .end = freeze_packet.end, .set_age = age, .clear_age = TFR_THAW,
        .sample_age = observer.phase == FREEZE_PRE ? age - 32 : observer.age,
        .set_word = freeze ? TFR_SET_FREEZE : 0, .clear_word = freeze ? TFR_CLEAR_FREEZE : 0,
        .extra_age = observer.phase == FREEZE_STATUS_PAIR ? age - 32 :
                     observer.phase == FREEZE_TMEM_PAIR ? TFR_FIRST_HELD : 0,
    };

    wait_until(TICKS_READ(), 256);
    r->devices_before = fullsync_devices();
    r->beam_before = vi[4];
    r->before = short_state();
    dp[START] = freeze_packet.base;
    barrier();
    ((void (*)(struct freeze_plan *, const volatile uint32_t *, unsigned))
        ACCU_SCRATCH(rdp_short_tmem_code))(&freeze_live, (const volatile uint32_t *)observer.address, observer.phase);

    const uint32_t epoch = freeze_live.offer.lo;
    wait_until(epoch, SHORT_SETTLE);
    r->after = short_state();
    if (focused) {
        wait_until(epoch, TFR_LATE);
        r->late = short_state();
    }
    freeze_ack(r);
    r->plan = freeze_live;
    r->devices_after = fullsync_devices();
    r->beam_after = vi[4];
    r->start = dp[START];
    r->end = dp[END];
    const struct short_state *const settled = focused ? &r->late : &r->after;
    r->stalled = focused && freeze && r->load && (r->after.status & SHORT_TMEM_BUSY) &&
                 (settled->status & SHORT_TMEM_BUSY) && !(settled->status & TFR_FROZEN) &&
                 !((r->after.mi | settled->mi) & MI_DP);
    if (!fullsync_quiet(&r->devices_before) || !fullsync_quiet(&r->devices_after) ||
        (r->before.mi | r->ack) & MI_DP || r->before.status & (DPC_UNSETTLED | SHORT_TMEM_BUSY) ||
        (!r->stalled && (!(settled->mi & MI_DP) || settled->status & (DPC_UNSETTLED | SHORT_TMEM_BUSY))) ||
        settled->current != freeze_packet.end || r->start != freeze_packet.base || r->end != freeze_packet.end)
        r->flags |= BAD_DP;

    const struct freeze_plan *p = &r->plan;
    if (p->offer.hi - epoch > 64 || p->set.lo - epoch - p->set_age > 24 || p->set.hi - p->set.lo > 64 ||
        p->clear.lo - epoch - p->clear_age > 24 || p->clear.hi - p->clear.lo > 64 ||
        p->sample.lo - epoch - p->sample_age > 24 || p->sample.hi - p->sample.lo > 128 ||
        epoch - p->clock.hi > 32 || p->clock.hi - p->clock.lo > 128 ||
        (observer.phase == FREEZE_PRE && (int32_t)(p->set.lo - p->sample.hi) < 0) ||
        (observer.phase == FREEZE_POST && (int32_t)(p->sample.lo - p->clear.hi) < 0) ||
        ((observer.phase != FREEZE_PRE && observer.phase != FREEZE_POST) &&
         ((int32_t)(p->sample.lo - p->set.hi) < 0 || (int32_t)(p->clear.lo - p->sample.hi) < 0)) ||
        (p->extra_age && (p->extra.lo - epoch - p->extra_age > 24 || p->extra.hi - p->extra.lo > 128 ||
                         (int32_t)((observer.phase == FREEZE_STATUS_PAIR ? p->set.lo : p->sample.lo) -
                                   p->extra.hi) < 0)) ||
        r->after.ticks.lo - epoch < SHORT_SETTLE || (focused && settled->ticks.lo - epoch < TFR_LATE) ||
        (int32_t)(r->ack_ticks.lo - settled->ticks.hi) < 0 ||
        r->ack_ticks.hi - r->ack_ticks.lo > 128 || r->beam_before != r->beam_after ||
        vi[0] || vi[9] || vi[10] != freeze_packet.v_start)
        r->flags |= BAD_PACE;

    if (observer.phase == FREEZE_MI) {
        const struct short_edge *irq = &p->irq;
        if ((irq->before.value & MI_DP) ||
            (r->stalled ? irq->after.hi || irq->before.hi - epoch < FREEZE_POLL_LIMIT :
             !irq->after.hi || !(irq->after.value & MI_DP) || irq->after.hi - epoch >= FREEZE_POLL_LIMIT ||
             irq->after.hi - irq->after.lo > 128))
            r->flags |= BAD_DP;
    }

    const uint32_t tmem = (r->after.tmem - r->before.tmem) & SHORT_MASK;
    if (r->load ? !tmem : tmem)
        r->flags |= BAD_SHORT_COUNTER;
    if (r->flags & BAD_DP) {
        /* Release the device even if the bounded state check failed. */
        dp[STATUS] = TFR_CLEAR_FREEZE;
        barrier();
        return false;
    }
    if (r->stalled) {
        /* COPY would queue behind the stalled owner. Verify backing and the
           untouched framebuffer before publishing the terminal visit. */
        const volatile uint16_t *const backing = UncachedAddr(source);
        const volatile uint16_t *const pixel = UncachedAddr(frame);
        for (unsigned i = 0; i < data.bytes / sizeof *source; ++i)
            data.bad_source += backing[i] != tag(i);
        for (unsigned i = 0; i < GUARD_WORDS; ++i)
            data.bad_source += backing[(int)i - GUARD_WORDS] != GUARD ||
                               backing[data.bytes / sizeof *source + i] != GUARD;
        data.pixels_hash = 2166136261u;
        for (unsigned i = 0; i < FRAME_WIDTH * FRAME_HEIGHT; ++i) {
            const uint16_t value = pixel[i];
            data.bad_guards += value != GUARD;
            data.pixels_hash = (data.pixels_hash ^ value) * 16777619u;
        }
        if (data.bad_guards || data.bad_source)
            data.flags |= BAD_DATA;
    } else if (!short_copy(&data, source)) {
        data.flags |= BAD_DATA;
    }
    r->source = data.source;
    r->image = data.image;
    r->block[0] = data.block[0];
    r->block[1] = data.block[1];
    r->pixels_hash = data.pixels_hash;
    r->bad_pixels = data.bad_pixels;
    r->bad_guards = data.bad_guards;
    r->bad_source = data.bad_source;
    r->flags |= data.flags;
    return true;
}

FREEZE_CODE static const struct freeze_row *freeze_row(unsigned visit, unsigned mode, unsigned load, unsigned obs)
{
    const unsigned key = (mode * TFR_LISTS + load) * TFR_OBSERVERS + obs;
    return &freeze_packet.rows[visit * TFR_ARMS + (visit ? TFR_ARMS - 1 - key : key)];
}

FREEZE_CODE static uint32_t freeze_ticks(const struct freeze_row *r)
{
    return (r->plan.sample.value - r->before.tmem) & SHORT_MASK;
}

FREEZE_CODE static bool freeze_overlap(struct bracket a, struct bracket a_epoch,
                                      struct bracket b, struct bracket b_epoch)
{
    const int32_t a_lo = a.lo - a_epoch.hi, a_hi = a.hi - a_epoch.lo;
    const int32_t b_lo = b.lo - b_epoch.hi, b_hi = b.hi - b_epoch.lo;
    return a_lo <= b_hi && b_lo <= a_hi;
}

FREEZE_CODE static void freeze_score(void)
{
    for (unsigned visit = 0; visit < TFR_VISITS; ++visit)
        for (unsigned mode = 0; mode < TFR_MODES; ++mode)
            for (unsigned load = 0; load < TFR_LISTS - (mode == TFR_MODES - 1); ++load) {
                const struct freeze_row *pre = freeze_row(visit, mode, load, TFR_PRE_STATUS);
                const struct freeze_row *held = freeze_row(visit, mode, load, TFR_HELD_STATUS);
                const struct freeze_row *post = freeze_row(visit, mode, load, TFR_POST_STATUS);
                const bool active = load && (mode & 2);
                const bool early_freeze = mode == 1;
                if (!!(pre->plan.sample.value & SHORT_TMEM_BUSY) != active ||
                    !!(held->plan.sample.value & TFR_FROZEN) != !!(mode & 1) ||
                    (held->plan.sample.value & SHORT_TMEM_BUSY) ||
                    (post->plan.sample.value & TFR_FROZEN) ||
                    !!(post->plan.sample.value & SHORT_TMEM_BUSY) != (load && early_freeze))
                    freeze_packet.flags |= BAD_SHORT_OWNER;
                const struct freeze_row *first_tmem = freeze_row(visit, mode, load, TFR_EARLY_TMEM);
                const struct freeze_row *last_tmem = freeze_row(visit, mode, load, TFR_HELD_TMEM);
                const struct freeze_row *post_tmem = freeze_row(visit, mode, load, TFR_POST_TMEM);
                if (!!freeze_ticks(first_tmem) != (load && !early_freeze) ||
                    !!freeze_ticks(last_tmem) != (load && !early_freeze) || !!freeze_ticks(post_tmem) != load)
                    freeze_packet.flags |= BAD_SHORT_COUNTER;
                const struct freeze_row *irq = freeze_row(visit, mode, load, TFR_IRQ);
                if (!!(irq->plan.sample.value & MI_DP) == early_freeze ||
                    (early_freeze && (int32_t)(irq->plan.irq.before.lo - irq->plan.clear.hi) < 0))
                    freeze_packet.flags |= BAD_REFERENCE;
            }

    const struct freeze_row *const sham = &freeze_packet.rows[TFR_RECIPROCAL];
    const struct freeze_row *const freeze = sham + 1;
    const struct freeze_plan *const a = &sham->plan, *const b = &freeze->plan;
    if (!freeze->stalled || freeze->after.current != freeze_packet.end ||
        !((freeze->late.tmem - freeze->after.tmem) & SHORT_MASK))
        freeze_packet.flags |= BAD_SHORT_OWNER;
    const struct bracket a_clock = {a->clock.lo, a->clock.hi}, b_clock = {b->clock.lo, b->clock.hi};
    /* STATUS checks a held state over the measured bus read. Keep the
       opening comparison for a counter that advances during the hold. */
    const bool status = freeze->observer == TFR_BOUND_STATUS;
    const bool counter = freeze->observer == TFR_BOUND_TMEM;
    const struct bracket a_sample = {a->sample.lo, counter ? a->sample.lo : a->sample.hi};
    const struct bracket b_sample = {b->sample.lo, counter ? b->sample.lo : b->sample.hi};
    if (!freeze_overlap(a->offer, a_clock, b->offer, b_clock) ||
        !freeze_overlap(a->set, a->offer, b->set, b->offer) ||
        !freeze_overlap(a->clear, a->offer, b->clear, b->offer) ||
        !freeze_overlap(a_sample, a->offer, b_sample, b->offer))
        freeze_packet.flags |= BAD_PACE;
    if (status &&
        (!(a->extra.value & SHORT_TMEM_BUSY) || !(b->extra.value & SHORT_TMEM_BUSY) ||
         (a->sample.value & (TFR_FROZEN | SHORT_TMEM_BUSY)) ||
         (b->sample.value & (TFR_FROZEN | SHORT_TMEM_BUSY)) != (TFR_FROZEN | SHORT_TMEM_BUSY)))
        freeze_packet.flags |= BAD_SHORT_OWNER;
    if (freeze->observer == TFR_BOUND_TMEM) {
        const uint32_t sham_gain = (a->sample.value - a->extra.value) & SHORT_MASK;
        const uint32_t freeze_gain = (b->sample.value - b->extra.value) & SHORT_MASK;
        if (!sham_gain || freeze_gain <= sham_gain)
            freeze_packet.flags |= BAD_SHORT_COUNTER;
    }
    if (a->extra_age) {
        const struct bracket a_extra = {a->extra.lo, status ? a->extra.hi : a->extra.lo};
        const struct bracket b_extra = {b->extra.lo, status ? b->extra.hi : b->extra.lo};
        if (!freeze_overlap(a_extra, a->offer, b_extra, b->offer))
            freeze_packet.flags |= BAD_PACE;
    }
}

FREEZE_CODE static void short_freeze(struct accu_result *result, unsigned focus)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_ai_video(result))
        return;
    accu_probe_clear_buffers(auxiliary, SOURCE + sizeof source_page - AUXILIARY);
    memset(&freeze_packet, 0, sizeof freeze_packet);
    freeze_packet.magic = TFR_MAGIC;
    freeze_packet.stride = sizeof(struct freeze_row);
    freeze_packet.total = TFR_TOTAL;
    freeze_packet.base = PhysicalAddr(commands);
    freeze_packet.end = freeze_packet.base + SHORT_BYTES;
    freeze_packet.code = (uintptr_t)ACCU_SCRATCH(rdp_short_tmem_code);
    freeze_packet.plan = (uintptr_t)&freeze_live;
    freeze_packet.seed_bus = PhysicalAddr(short_seed);
    freeze_packet.frame_bus = PhysicalAddr(frame);

    const size_t bytes = (accu_rdp_short_freeze_end - accu_rdp_short_freeze) * sizeof(uint32_t);
    if (bytes > ACCU_rdp_short_tmem_code_BYTES) {
        freeze_packet.flags = BAD_SETUP;
        goto export;
    }
    accu_install_code(ACCU_SCRATCH(rdp_short_tmem_code), accu_rdp_short_freeze, bytes);
    const uint32_t saved_sr = C0_STATUS();
    C0_WRITE_STATUS(saved_sr & ~1u);
    if (!prepare_quiet()) {
        freeze_packet.flags = BAD_SETUP;
    } else {
        freeze_packet.vi_control = vi[0];
        freeze_packet.h_start = vi[9];
        freeze_packet.v_start = vi[10];
        for (unsigned i = 0; i < TFR_TOTAL; ++i) {
            struct freeze_row *const r = &freeze_packet.rows[i];
            if (i < TFR_RECIPROCAL) {
                r->visit = i / TFR_ARMS;
                const unsigned key = r->visit ? TFR_RECIPROCAL - 1 - i : i;
                r->mode = key / (TFR_LISTS * TFR_OBSERVERS);
                r->load = key / TFR_OBSERVERS % TFR_LISTS;
                r->observer = key % TFR_OBSERVERS;
            } else {
                r->visit = TFR_VISITS;
                r->mode = i == TFR_RECIPROCAL ? 2 : 3;
                r->load = 1;
                r->observer = TFR_BOUND_STATUS + focus;
            }
            const bool ran = freeze_trial(r);
            freeze_packet.flags |= r->flags;
            ++freeze_packet.complete;
            if (!ran)
                break;
        }
        if (freeze_packet.complete == TFR_TOTAL)
            freeze_score();
    }
    if (*mi & MI_DP)
        ack_dp();
    C0_WRITE_STATUS(saved_sr);
export:
    data_cache_hit_writeback(&freeze_packet, sizeof freeze_packet);
    accu_probe_capture(PROBE_ID, &freeze_packet, sizeof freeze_packet);
    accu_exact(result, freeze_packet.flags, 0);
}
