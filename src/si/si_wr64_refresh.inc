/* Active WR64B samples and source-tag races occupy separate visits.
   Both are scheduled after the same dependent PIF guard read. */
#define WRF_TEXT __attribute__((noipa, section(".text.accu64.after_scopes.final.4.si_wr64_refresh")))
#define WRF_DATA __attribute__((section(".rodata.accu64.after_scopes.final.4.si_wr64_refresh")))
#define WRF_RI UINT32_C(0xa4700010)
#define WRF_VI UINT32_C(0xa4400000)

enum {
    WRF_MAGIC = 0x57524631, /* WRF1 */
    WRF_BANK = 0x10000, WRF_ENABLE = 0x20000, WRF_PERIOD = 2979, WRF_LINES = 4,
    WRF_GUARD_ALLOW = 1016, WRF_SERIAL_AGE = 8400,
    WRF_STATUS = 0, WRF_SHAM, WRF_TAG, WRF_SEEDED, WRF_CURSOR, WRF_DENSE_TAG,
    WRF_TAG_WORD = 1, WRF_GUARDS = 4,
    WRF_SETUP_BAD = 1, WRF_OPEN_BAD = 2, WRF_STATE_BAD = 4, WRF_WORD_BAD = 8,
    WRF_RESTORE_BAD = 16, WRF_TIMING_BAD = 32,
    WRF_QUIET_OFFSET = 384,
};

struct wrf_probe { int16_t tap; uint16_t kind; };
static const int16_t wrf_offsets[] WRF_DATA = {-384, -42, -20, -4, 8, 24, 54, 384};
static const int16_t wrf_compact_offsets[] WRF_DATA = {-384, 24};
static const struct wrf_probe wrf_probes[] WRF_DATA = {
    {6, WRF_STATUS}, {12, WRF_STATUS}, {20, WRF_STATUS}, {28, WRF_STATUS}, {36, WRF_STATUS},
    {46, WRF_STATUS}, {56, WRF_STATUS}, {68, WRF_STATUS}, {92, WRF_STATUS}, {148, WRF_STATUS},
    {-48, WRF_TAG}, {-30, WRF_TAG}, {-18, WRF_TAG}, {-12, WRF_TAG}, {-10, WRF_TAG},
    {6, WRF_TAG}, {10, WRF_TAG}, {16, WRF_TAG}, {26, WRF_TAG}, {56, WRF_TAG},
    {36, WRF_SHAM}, {36, WRF_SEEDED},
    {12, WRF_CURSOR}, {30, WRF_CURSOR}, {48, WRF_CURSOR}, {66, WRF_CURSOR}, {102, WRF_CURSOR},
    {-6, WRF_DENSE_TAG}, {-3, WRF_DENSE_TAG}, {-2, WRF_DENSE_TAG}, {1, WRF_DENSE_TAG}, {3, WRF_DENSE_TAG},
};
static const struct wrf_probe wrf_compact_probes[] WRF_DATA = {
    {6, WRF_STATUS}, {36, WRF_STATUS}, {148, WRF_STATUS},
    {-30, WRF_TAG}, {56, WRF_TAG}, {36, WRF_SHAM}, {48, WRF_CURSOR},
};
enum {
    WRF_ROWS = 4 * (sizeof wrf_offsets / sizeof *wrf_offsets) * (sizeof wrf_probes / sizeof *wrf_probes),
};

struct wrf_read { uint32_t lo, hi, value; };
struct wrf_edge { struct wrf_read old, next; };
struct wrf_trace {
    uint32_t goal, goal_half, age, mark_address, mark_value, active;
    uint32_t guard_open[3], reference[3], offer[3], sample[3];
    uint32_t value, guard, irq_lo, irq_hi, mi;
};
struct wrf_patch { uint32_t *start; size_t bytes; };
struct wrf_row {
    int32_t offset, tap;
    uint32_t phase, bank, kind, flags, seen, pre_status;
    struct wrf_edge before, after;
    struct wrf_trace trace;
    struct si_bus_sample terminal, ack;
    struct wrf_edge prior;
    uint32_t read_cursor, read_status, read_mi, read_ack;
};
struct wrf_report {
    uint32_t magic, version, profile, count, expected, flags, stride, elapsed;
    uint32_t code, offer_pc, source, origin, ri, ri_after, video, horizontal, vertical, window;
    struct wrf_row row[WRF_ROWS];
};

#define WRF_CODE ACCU_SCRATCH(grant_release_code)
#define WRF_REPORT (*(struct wrf_report *)ACCU_SCRATCH(probe_packet))
extern const uint32_t wrf_image[], wrf_runway[], wrf_offer[], wrf_end[];
extern const uint32_t wrf_status[], wrf_mark[], wrf_probe_end[], wrf_cursor[];
extern const uint32_t wrf_dense_template[];
typedef unsigned wrf_runner(volatile struct wrf_trace *);

_Static_assert(sizeof(struct wrf_trace) == WRF_TRACE_BYTES &&
               offsetof(struct wrf_trace, guard_open) == WRF_GUARD_OPEN &&
               offsetof(struct wrf_trace, reference) == WRF_REFERENCE &&
               offsetof(struct wrf_trace, offer) == WRF_OFFER &&
               offsetof(struct wrf_trace, sample) == WRF_SAMPLE &&
               offsetof(struct wrf_trace, irq_hi) == WRF_IRQ_HI &&
               sizeof(struct wrf_row) == 252 && sizeof(WRF_REPORT) <= ACCU_probe_packet_BYTES,
               "WRF1 sampler ABI and packet capacity");
ACCU_SCRATCH_BEFORE(grant_release_code, probe_packet);

static WRF_TEXT bool wrf_edge(volatile struct wrf_edge *out, int next, uint32_t ri)
{
    volatile const uint32_t *const reg = (void *)WRF_RI;
    struct wrf_read old = {0};
    const uint32_t start = count_now();
    struct wrf_read read;
    do {
        read.lo = count_now();
        read.value = *reg;
        read.hi = count_now();
        if ((read.value ^ ri) & ~WRF_BANK) {
            out->old = old;
            out->next = read;
            return false;
        }
        const int bank = !!(read.value & WRF_BANK);
        if (old.value && ((read.value ^ old.value) & WRF_BANK) && (next < 0 || next == bank)) {
            out->old = old;
            out->next = read;
            return read.hi - old.lo <= 96;
        }
        old = read;
        /* Leave the RI bus idle between observations so a pending
           refresh can run. This stays outside the timed worker. */
        __asm__ volatile(".rept 32\n\tnop\n\t.endr" ::: "memory");
    } while (old.hi - start < 16000);
    out->next = read;
    return false;
}

static inline unsigned wrf_half(const volatile uint32_t taps[3])
{
    return taps[1] - taps[0] - 1;
}

static inline int wrf_since(const volatile uint32_t taps[3], const volatile uint32_t base[3])
{
    return 2 * (int32_t)(taps[0] - base[0]) + (int)wrf_half(taps) - (int)wrf_half(base);
}

static inline bool wrf_triplet(const volatile uint32_t taps[3])
{
    return wrf_half(taps) <= 1 && taps[2] - taps[0] == 3;
}

static uint32_t wrf_word(unsigned word)
{
    return sww_word(0, word);
}

static WRF_TEXT void wrf_patch(volatile const struct wrf_row *r, struct wrf_patch *previous)
{
    static const uint32_t nop[] WRF_DATA = {0};
    uint32_t *const offer = (uint32_t *)WRF_CODE + (wrf_offer - wrf_image);
    if (previous->start)
        accu_install_code(previous->start, wrf_image + (previous->start - (uint32_t *)WRF_CODE),
                          previous->bytes);

    if (r->kind == WRF_DENSE_TAG) {
        /* This window covers the fixed WR64B triplet too. Preserve the
           triplet and offer PC, using spare slots for the marker and
           two opening taps and one close that bracket the whole window. */
        uint32_t code[WRF_DENSE_BEFORE + WRF_DENSE_AFTER + 1];
        for (unsigned i = 0; i < sizeof code / sizeof *code; ++i)
            code[i] = wrf_dense_template[i];
        code[0] = wrf_mark[0];
        code[3] = wrf_mark[3];
        code[WRF_DENSE_BEFORE + r->tap] = wrf_mark[4];
        code[WRF_DENSE_BEFORE + WRF_DENSE_AFTER] = wrf_mark[6];
        *previous = (struct wrf_patch){offer - WRF_DENSE_BEFORE, sizeof code};
        accu_install_code(previous->start, code, previous->bytes);
    } else {
        const uint32_t *const image = r->kind == WRF_TAG ? wrf_mark :
                                     r->kind == WRF_CURSOR ? wrf_cursor : wrf_status;
        *previous = (struct wrf_patch){offer + r->tap - WRF_MARK_SLOT, 4 * (wrf_probe_end - wrf_status)};
        accu_install_code(previous->start, image, previous->bytes);
    }
    accu_install_code(offer, r->kind == WRF_SHAM ? nop : wrf_offer, 4);
}

static WRF_TEXT unsigned wrf_visit(volatile struct wrf_row *r, volatile struct si_scratch *work,
                                  uint32_t ri, struct wrf_patch *previous)
{
    volatile uint32_t *const source = work->left + WRF_GUARDS;
    volatile struct wrf_trace *const run = &r->trace;
    const bool active = r->kind != WRF_SHAM;
    const bool dense = r->kind == WRF_DENSE_TAG;
    const bool store = r->kind == WRF_TAG || dense;
    const uint32_t old = wrf_word(WRF_TAG_WORD);
    const uint32_t replacement = old ^ 0x11aa22bbu;

    /* Patch the observation and the launch only outside the warmed path.
       Sweep taps in the padding, with the same PC in each matched pair. */
    wrf_patch(r, previous);

    for (unsigned i = 0; i < WORDS + 2 * WRF_GUARDS; ++i)
        work->left[i] = burst_sentinel(i);
    for (unsigned i = 0; i < WORDS; ++i) {
        source[i] = wrf_word(i);
        work->packet[i] = i == WRF_TAG_WORD ? SI_POSTED_GUARD : packet_word(i);
    }
    if (r->kind == WRF_SEEDED)
        source[WRF_TAG_WORD] = replacement;
    if (!upload_packet())
        return WRF_SETUP_BAD;

    si[SI_DRAM] = physical(source);
    fence();
    r->pre_status = si[SI_STATUS];
    if ((r->pre_status & (SI_BUSY | SI_INTERRUPT)) || (*mi_irq & MI_SI) ||
        si[SI_DRAM] != physical(source))
        return WRF_SETUP_BAD;

    const unsigned delay = WRF_SERIAL_AGE * 2 + r->phase * SIR_PERIOD_COUNT;
    run->age = delay;
    run->goal_half = r->phase;
    run->mark_address = (uintptr_t)(source + WRF_TAG_WORD);
    run->mark_value = replacement;
    run->active = active;
    const uint32_t staged = count_now();
    while (count_now() - staged < PWC_REST) {}
    if (!wrf_edge(&r->prior, -1, ri) || !wrf_edge(&r->before, r->bank, ri))
        return WRF_SETUP_BAD;
    const uint32_t reference = r->before.old.lo + (r->before.next.hi - r->before.old.lo) / 2;
    run->goal = reference + WRF_PERIOD * WRF_LINES + r->offset - delay / 2 - WRF_GUARD_ALLOW;

    if (((wrf_runner *)WRF_CODE)(run) || !wait_idle())
        return WRF_OPEN_BAD;
    r->terminal = sample_si_bus(run->offer[0]);
    acknowledge();
    r->ack = sample_si_bus(run->offer[0]);
    unsigned flags = 0;
    const int32_t projection = (int32_t)(run->offer[0] - reference) - WRF_PERIOD * WRF_LINES - r->offset;
    const int sample_open = dense ? 7 - WRF_DENSE_BEFORE : r->tap + 3;
    const unsigned gates =
        (!wrf_triplet(run->guard_open) || !wrf_triplet(run->reference) || !wrf_triplet(run->offer)) |
        (run->guard_open[0] != run->goal || wrf_half(run->guard_open) != run->goal_half) << 1 |
        (wrf_since(run->offer, run->reference) + 7 != (int)run->age) << 2 |
        (wrf_half(run->sample) > 1 || wrf_since(run->sample, run->offer) != sample_open) << 3 |
        (run->sample[2] - run->sample[1] > 128) << 4 |
        (projection < -160 || projection > 160) << 5;
    if (gates)
        flags |= WRF_OPEN_BAD | gates << 8;
    if (dense && run->sample[2] - run->offer[0] != (7 + WRF_DENSE_AFTER + wrf_half(run->offer)) / 2)
        flags |= WRF_OPEN_BAD;
    const uint32_t preserved = r->pre_status & SI_ERROR;
    if ((r->terminal.status & (SI_BUSY | SI_ERROR | SI_INTERRUPT)) !=
             (preserved | (active ? SI_INTERRUPT : 0)) ||
        (r->terminal.mi & MI_SI) != (active ? MI_SI : 0) ||
        r->terminal.cursor != physical(source) + (active ? 56 : 0) ||
        (r->ack.status & (SI_BUSY | SI_ERROR | SI_INTERRUPT)) != preserved ||
        (r->ack.mi & MI_SI) || r->ack.cursor != r->terminal.cursor)
        flags |= WRF_STATE_BAD;
    if (active) {
        if (!(run->mi & MI_SI) || !run->irq_lo || !run->irq_hi || run->irq_hi - run->irq_lo > 48 ||
            run->irq_hi - run->offer[0] > 4096)
            flags |= WRF_STATE_BAD;
        if (r->kind == WRF_CURSOR) {
            const uint32_t step = run->value - physical(source);
            if (step > 56 || (step & 7))
                flags |= WRF_STATE_BAD;
        } else if (!store && (run->value & (SI_BUSY | SI_ERROR | SI_INTERRUPT | 0x400u)) !=
                                 (preserved | 0x401u)) {
            flags |= WRF_STATE_BAD;
        }
    } else if (run->irq_lo || run->irq_hi || run->mi ||
               (run->value & (SI_BUSY | SI_ERROR | SI_INTERRUPT | 0x7f0u)) != preserved) {
        flags |= WRF_STATE_BAD;
    }

    if (run->guard != SI_POSTED_GUARD)
        flags |= WRF_WORD_BAD;

    /* The destination witness follows WR64B retirement and ACK. Read
       the entire idle PIF packet before preparing the next visit. */
    volatile uint32_t *const readback = work->right + WRF_GUARDS;
    for (unsigned i = 0; i < WORDS + 2 * WRF_GUARDS; ++i)
        work->right[i] = burst_sentinel(i + ZONE_WORDS);
    fence();
    start_dma(SI_READ, physical(readback), true);
    if (!wait_completion())
        return flags | WRF_STATE_BAD;
    r->read_status = si[SI_STATUS];
    r->read_mi = *mi_irq;
    r->read_cursor = si[SI_DRAM];
    acknowledge();
    r->read_ack = si[SI_STATUS];
    if ((r->read_status & (SI_BUSY | SI_ERROR | SI_INTERRUPT)) != (preserved | SI_INTERRUPT) ||
        !(r->read_mi & MI_SI) || r->read_cursor != physical(readback) + 56 ||
        (r->read_ack & (SI_BUSY | SI_ERROR | SI_INTERRUPT)) != preserved || (*mi_irq & MI_SI))
        flags |= WRF_STATE_BAD;
    r->seen = readback[WRF_TAG_WORD];

    for (unsigned i = 0; i < WORDS; ++i) {
        const uint32_t original = wrf_word(i);
        const bool changed = i == WRF_TAG_WORD && (store || r->kind == WRF_SEEDED);
        const uint32_t upload = active ? original : work->packet[i];
        const uint32_t got = readback[i];
        if (source[i] != (changed ? replacement : original) ||
            (r->kind == WRF_SEEDED && changed && got != replacement) ||
            ((r->kind != WRF_SEEDED || !changed) && got != upload &&
              (!store || !changed || got != replacement)))
            flags |= WRF_WORD_BAD;
    }
    for (unsigned i = 0; i < WRF_GUARDS; ++i)
        if (work->left[i] != burst_sentinel(i) ||
            source[WORDS + i] != burst_sentinel(WRF_GUARDS + WORDS + i) ||
            work->right[i] != burst_sentinel(ZONE_WORDS + i) ||
            readback[WORDS + i] != burst_sentinel(ZONE_WORDS + WRF_GUARDS + WORDS + i))
            flags |= WRF_WORD_BAD;
    if (!wrf_edge(&r->after, -1, ri))
        flags |= WRF_SETUP_BAD;
    return flags;
}

static WRF_TEXT unsigned wrf_grade(volatile struct wrf_row *r)
{
    const volatile struct wrf_trace *const t = &r->trace;
    const bool quiet = r->offset == -WRF_QUIET_OFFSET || r->offset == WRF_QUIET_OFFSET;
    if (r->kind == WRF_STATUS) {
        const unsigned state = (t->value >> 4) & 15;
        if (state < 6 || state > 9)
            return WRF_TIMING_BAD;
        if (quiet) {
            const uint32_t status = t->value & ~SI_ERROR;
            if ((r->tap <= 28 && status != 0x561) ||
                (r->tap >= 148 && status != 0x691) ||
                (r->tap == 36 && status != 0x681) ||
                (r->tap == 46 && status != 0x671 && status != 0x681))
                return WRF_TIMING_BAD;
        }
    }
    if (quiet && r->kind == WRF_TAG &&
        ((r->tap <= -30 && r->seen != t->mark_value) ||
         (r->tap >= 56 && r->seen != wrf_word(WRF_TAG_WORD))))
        return WRF_TIMING_BAD;
    if (r->kind == WRF_DENSE_TAG &&
        r->seen != (r->tap < 0 ? t->mark_value : wrf_word(WRF_TAG_WORD)))
        return WRF_TIMING_BAD;
    if (quiet && r->kind == WRF_CURSOR) {
        const uint32_t source = t->mark_address & 0x1fffffffu;
        const uint32_t expected = source - WRF_TAG_WORD * 4 + (r->tap <= 30 ? 0 : 8);
        if (t->value != expected)
            return WRF_TIMING_BAD;
    }

    if (t->active) {
        /* Compare each retained bracket with the 48-Count serial
           lattice. A later lattice edge retains its own outcome. */
        const int32_t first = t->irq_lo - t->offer[0];
        const int32_t last = t->irq_hi - t->offer[0];
        const int32_t base = 2328 + r->phase * (SIR_PERIOD_COUNT / 2);
        bool matches = false;
        for (int step = -1; step <= 4; ++step) {
            const int32_t edge = base + step * (int32_t)SIR_PERIOD_COUNT;
            matches |= first <= edge + 3 && last >= edge - 3;
        }
        if (!matches)
            return WRF_TIMING_BAD;
    }
    return 0;
}

static WRF_TEXT unsigned wrf_sweep(unsigned profile)
{
    const bool compact = !profile || profile == WRF_COMPACT;
    const unsigned offsets = compact ? sizeof wrf_compact_offsets / sizeof *wrf_compact_offsets :
                                      sizeof wrf_offsets / sizeof *wrf_offsets;
    const unsigned probes = compact ? sizeof wrf_compact_probes / sizeof *wrf_compact_probes :
                                     sizeof wrf_probes / sizeof *wrf_probes;
    const int16_t *const ages = compact ? wrf_compact_offsets : wrf_offsets;
    const struct wrf_probe *const schedule = compact ? wrf_compact_probes : wrf_probes;
    const unsigned count = offsets * probes * (compact ? 2 : 4);
    const uint32_t start = count_now();
    const size_t bytes = 4 * (wrf_end - wrf_image);
    volatile struct wrf_report *const p = UncachedAddr(&WRF_REPORT);
    volatile struct si_scratch *const work = uncached_scratch();
    accu_probe_clear_buffers(&WRF_REPORT, offsetof(struct wrf_report, row) + count * sizeof p->row[0]);
    volatile const uint32_t *const vi = (void *)WRF_VI;
    volatile const uint32_t *const ri = (void *)WRF_RI;
    p->magic = WRF_MAGIC;
    p->version = 2;
    p->profile = profile;
    p->expected = count;
    p->stride = sizeof(struct wrf_row);
    p->code = (uintptr_t)WRF_CODE;
    p->offer_pc = p->code + 4 * (wrf_offer - wrf_image);
    p->source = physical(work->left + WRF_GUARDS);
    p->ri = *ri;
    p->video = vi[0];
    p->horizontal = vi[7];
    p->vertical = vi[6];
    p->window = vi[10];

    uint32_t origin;
    if (p->video || !(p->ri & WRF_ENABLE) || p->horizontal != REFRESH_NTSC_TOTAL ||
        p->vertical != 525 || vi[9] || p->window != 0x03ff0000u ||
        bytes > ACCU_grant_release_code_BYTES || accu_refresh_devices_busy() ||
        !accu_rdp_entry_phase(&origin)) {
        p->flags = WRF_SETUP_BAD;
        goto done;
    }
    p->origin = origin;
    accu_install_code(WRF_CODE, wrf_image, bytes);
    struct wrf_patch previous = {0};
    for (unsigned i = 0; i < count; ++i) {
        const unsigned slot = profile == WRF_REVERSE ? count - 1 - i : i;
        const unsigned group = slot / (offsets * probes);
        const struct wrf_probe sample = schedule[slot % probes];
        volatile struct wrf_row *const r = &p->row[p->count++];
        r->bank = group & 1;
        r->phase = compact ? group : group >> 1;
        r->offset = ages[slot / probes % offsets];
        r->tap = sample.tap;
        r->kind = sample.kind;
        r->flags = wrf_visit(r, work, p->ri, &previous);
        p->flags |= r->flags;
        if (r->flags & (WRF_SETUP_BAD | WRF_OPEN_BAD | WRF_STATE_BAD))
            break;
    }
    if (!wait_idle() || !accu_si_restore_idle_packet(work->saved)) {
        p->flags |= WRF_RESTORE_BAD;
    } else {
        changed_packet = false;
        for (unsigned i = 0; i < WORDS; ++i)
            if (pif_ram[i] != work->saved[i])
                p->flags |= WRF_RESTORE_BAD;
    }

done:
    p->ri_after = *ri;
    if (p->count != count || ((p->ri ^ p->ri_after) & ~WRF_BANK))
        p->flags |= WRF_SETUP_BAD;
    for (unsigned i = 0; i < p->count; ++i) {
        volatile struct wrf_row *const row = &p->row[i];
        if (!row->flags)
            row->flags = wrf_grade(row);
        p->flags |= row->flags;
    }
    p->elapsed = count_now() - start;
    if (profile || p->flags)
        accu_probe_capture(SI_COMPLETION_OWNER, (const void *)p,
                           offsetof(struct wrf_report, row) + p->count * p->stride);
    return p->flags;
}

static WRF_TEXT void wrf_scope(struct accu_result *result, unsigned profile)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    accu_probe_save_video();
    if (!claim_si_at(result, uncached_scratch(), release_si_and_restore_video))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    if (!accu_probe_quiet_ntsc_video()) {
        accu_exact(result, WRF_SETUP_BAD, 0);
        return;
    }
    accu_exact(result, wrf_sweep(profile), 0);
}
