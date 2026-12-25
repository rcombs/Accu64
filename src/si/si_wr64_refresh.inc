/* Active WR64B samples and source-tag races occupy separate visits.
   Both are scheduled after the same dependent PIF guard read. */
#define WRF_TEXT __attribute__((noipa, section(".text.accu64.after_scopes.final.4.si_wr64_refresh")))
#define WRF_DATA __attribute__((section(".rodata.accu64.after_scopes.final.4.si_wr64_refresh")))
#define WRF_RI UINT32_C(0xa4700010)
#define WRF_VI UINT32_C(0xa4400000)

enum {
    WRF_MAGIC = 0x57524631, WRF_RETURN_MAGIC = 0x57525231, /* WRF1, WRR1 */
    WRF_BANK = 0x10000, WRF_ENABLE = 0x20000, WRF_PERIOD = 2979, WRF_LINES = 4,
    WRF_GUARD_ALLOW = 1016, WRF_SERIAL_AGE = 8400,
    WRF_STATUS = 0, WRF_SHAM, WRF_TAG, WRF_SEEDED, WRF_CURSOR, WRF_DENSE_TAG,
    WRF_RETURN_STATUS, WRF_RETURN_SHAM, WRF_RETURN_CLOCK, WRF_RETURN_CURSOR, WRF_RETURN_SHAM_CLOCK,
    WRF_HISTORY_KIND,
    WRC_VI = 32, WRC_VI_SHAM, WRC_POST_CLOCK, WRC_POST_SI, WRC_POST_VI,
    WRB_CLOCK = 40, WRB_STATUS, WRB_CURSOR, WRB_SHAM_CLOCK, WRB_SHAM_STATUS, WRB_WITNESS,
    WRF_TAG_WORD = 1, WRF_GUARDS = 4,
    WRF_SETUP_BAD = 1, WRF_OPEN_BAD = 2, WRF_STATE_BAD = 4, WRF_WORD_BAD = 8,
    WRF_RESTORE_BAD = 16, WRF_TIMING_BAD = 32,
    WRF_QUIET_OFFSET = 384,
    WRF_SWS_GAP = 3, WRF_SETTLED_GAP = 147,
    WRC_WIDTH = 320,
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
#define WRF_RETURN_PAIR(gap) \
    {gap, WRF_RETURN_CLOCK}, {gap, WRF_RETURN_STATUS}, {gap, WRF_RETURN_SHAM_CLOCK}, {gap, WRF_RETURN_SHAM}
static const struct wrf_probe wrf_return_probes[] WRF_DATA = {
    WRF_RETURN_PAIR(0), {0, WRF_RETURN_CURSOR}, WRF_RETURN_PAIR(WRF_SWS_GAP),
    WRF_RETURN_PAIR(6), WRF_RETURN_PAIR(9), WRF_RETURN_PAIR(12), {12, WRF_RETURN_CURSOR},
    WRF_RETURN_PAIR(27), WRF_RETURN_PAIR(28), WRF_RETURN_PAIR(29), WRF_RETURN_PAIR(30),
    WRF_RETURN_PAIR(31), WRF_RETURN_PAIR(32), {32, WRF_RETURN_CURSOR},
    WRF_RETURN_PAIR(33), WRF_RETURN_PAIR(34), WRF_RETURN_PAIR(35), WRF_RETURN_PAIR(36),
    WRF_RETURN_PAIR(WRF_SETTLED_GAP), {WRF_SETTLED_GAP, WRF_RETURN_CURSOR},
};
static const struct wrf_probe wrf_return_compact_probes[] WRF_DATA = {
    WRF_RETURN_PAIR(0), WRF_RETURN_PAIR(35),
};
#define WRC_VISITS(age) WRF_RETURN_PAIR((age) - 1), { (age) - 1, WRC_VI }, { (age) - 1, WRC_VI_SHAM }
#define WRC_POST_VISITS(age) WRC_VISITS(age), { (age) - 1, WRC_POST_CLOCK }, \
    { (age) - 1, WRC_POST_SI }, { (age) - 1, WRC_POST_VI }
static const struct wrf_probe wrc_probes[] WRF_DATA = {
    WRC_POST_VISITS(1), WRC_VISITS(2), WRC_VISITS(3), WRC_VISITS(4), WRC_VISITS(5),
    WRC_VISITS(6), WRC_POST_VISITS(7), WRC_VISITS(8), WRC_VISITS(9), WRC_POST_VISITS(10),
    WRC_VISITS(11), WRC_VISITS(12), WRC_POST_VISITS(13), WRC_VISITS(14), WRC_VISITS(15),
    WRC_VISITS(16), WRC_VISITS(17), WRC_VISITS(18), WRC_POST_VISITS(19), WRC_VISITS(20),
    WRC_VISITS(21), WRC_VISITS(22), WRC_VISITS(23), WRC_VISITS(24), WRC_VISITS(25),
    WRC_VISITS(26), WRC_VISITS(27), WRC_POST_VISITS(28),
};
static const struct wrf_probe wrc_compact_probes[] WRF_DATA = {
    WRF_RETURN_PAIR(0),
    {10, WRF_RETURN_STATUS}, {10, WRF_RETURN_SHAM}, {10, WRC_VI}, {10, WRC_VI_SHAM},
    {35, WRF_RETURN_STATUS}, {35, WRF_RETURN_SHAM},
};
#undef WRC_VISITS
#undef WRC_POST_VISITS
#undef WRF_RETURN_PAIR
enum {
    WRF_ROWS = 4 * (sizeof wrf_offsets / sizeof *wrf_offsets) * (sizeof wrf_probes / sizeof *wrf_probes),
    WRF_RETURN_ROWS = 12 * (sizeof wrf_return_probes / sizeof *wrf_return_probes),
};
_Static_assert(WRF_RETURN_ROWS <= WRF_ROWS, "WRR1 packet capacity");
_Static_assert(3 * (sizeof wrc_probes / sizeof *wrc_probes) <= WRF_ROWS, "WRC1 packet capacity");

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
extern const uint32_t wrf_return_status[], wrf_return_cursor[], wrf_return_clock[], wrf_return_end[];
extern const uint32_t wrf_return_sync[], wrf_return_sync_end[];
extern const uint32_t wrc_return_vi[], wrc_post_address[];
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
    const uint32_t target = next < 0 ? 0 : (ri & ~WRF_BANK) | (next ? WRF_BANK : 0);
    const uint32_t config_mask = ~WRF_BANK;
    struct wrf_read old, read;
    uint32_t start, temporary, valid;

    /* The post-ACK edge can be the first one after an I-cache conflict
       with the readback path. Fill the complete poll and hold both RI
       samples in registers through the decision. As in rising_edge(),
       leave 32 CPU clocks of bus idle time between successive polls. */
    __asm__ volatile(
        ".set push\n\t.set noreorder\n\t"
        "la %[temporary],1f\n\t"
        "la %[valid],8f\n"
        "0: cache 0x14,0(%[temporary])\n\t"
        "addiu %[temporary],%[temporary],32\n\t"
        "bne %[temporary],%[valid],0b\n\t"
        " nop\n\t"
        "b 1f\n\t"
        " nop\n\t"
        ".balign 32\n"
        "1: mfc0 %[start],$9\n\t"
        "move %[old_lo],$zero\n\t"
        "move %[old_hi],$zero\n\t"
        "move %[old_value],$zero\n"
        "2: mfc0 %[lo],$9\n\t"
        "lw %[value],0(%[ri_reg])\n\t"
        "mfc0 %[hi],$9\n\t"
        "xor %[temporary],%[value],%[ri]\n\t"
        "and %[temporary],%[temporary],%[mask]\n\t"
        "bnez %[temporary],7f\n\t"
        " nop\n\t"
        "beqz %[old_value],4f\n\t"
        " nop\n\t"
        "beq %[old_value],%[value],4f\n\t"
        " nop\n\t"
        "beqz %[target],6f\n\t"
        " nop\n\t"
        "beq %[target],%[value],6f\n\t"
        " nop\n"
        "4: subu %[temporary],%[hi],%[start]\n\t"
        "sltiu %[temporary],%[temporary],16000\n\t"
        "beqz %[temporary],7f\n\t"
        " nop\n\t"
        "move %[old_lo],%[lo]\n\t"
        "move %[old_hi],%[hi]\n\t"
        "move %[old_value],%[value]\n\t"
        ".rept 32\n\t nop\n\t .endr\n\t"
        "b 2b\n\t"
        " nop\n"
        "6: subu %[temporary],%[hi],%[old_lo]\n\t"
        "b 8f\n\t"
        " sltiu %[valid],%[temporary],97\n"
        "7: move %[valid],$zero\n\t"
        ".balign 32\n"
        "8: .set pop"
        : [old_lo] "=&r"(old.lo), [old_hi] "=&r"(old.hi), [old_value] "=&r"(old.value),
          [lo] "=&r"(read.lo), [hi] "=&r"(read.hi), [value] "=&r"(read.value),
          [start] "=&r"(start), [temporary] "=&r"(temporary), [valid] "=&r"(valid)
        : [ri_reg] "r"(reg), [ri] "r"(ri), [mask] "r"(config_mask), [target] "r"(target)
        : "memory");
    out->old = old;
    out->next = read;
    return valid;
}

static inline void wrf_prime_observer(uint32_t ri)
{
    /* Let one refresh edge pass before the caller's measured brackets. */
    struct wrf_edge warm;
    wrf_edge(&warm, -1, ri);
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

static inline bool wrf_sham(unsigned kind)
{
    return kind == WRF_SHAM || kind == WRF_RETURN_SHAM || kind == WRF_RETURN_SHAM_CLOCK ||
           kind == WRC_VI_SHAM || kind == WRB_SHAM_CLOCK || kind == WRB_SHAM_STATUS ||
           kind == WRB_WITNESS;
}

static inline bool wrc_post(unsigned kind)
{
    return kind >= WRC_POST_CLOCK && kind <= WRC_POST_VI;
}

static inline bool wrc_vi(unsigned kind)
{
    return kind == WRC_VI || kind == WRC_VI_SHAM || kind == WRC_POST_VI;
}

static inline bool wrf_clock(unsigned kind)
{
    return kind == WRF_RETURN_CLOCK || kind == WRF_RETURN_SHAM_CLOCK;
}

static WRF_TEXT void wrf_patch(volatile const struct wrf_row *r, struct wrf_patch *previous, bool contention)
{
    static const uint32_t nop[] WRF_DATA = {0};
    uint32_t *const offer = (uint32_t *)WRF_CODE + (wrf_offer - wrf_image);
    if (previous->start)
        accu_install_code(previous->start, wrf_image + (previous->start - (uint32_t *)WRF_CODE),
                          previous->bytes);

    if (r->kind >= WRF_RETURN_STATUS) {
        /* Change only the fixed offer and the observation in the runway.
           The first instruction after SW is the immediate case's LW. */
        const uint32_t *const image = wrf_clock(r->kind) || r->kind == WRC_POST_CLOCK ?
                                      wrf_return_clock : wrc_vi(r->kind) ? wrc_return_vi :
                                      r->kind == WRF_RETURN_CURSOR ? wrf_return_cursor : wrf_return_status;
        const size_t size = (wrf_return_end - wrf_return_status) * 4;
        uint32_t *const observation = offer + 1 + r->tap;
        *previous = (struct wrf_patch){observation, size};
        if (!contention && r->tap == WRF_SWS_GAP) {
            const size_t prefix = (wrf_return_sync_end - wrf_return_sync) * 4;
            accu_install_code(offer + 1, wrf_return_sync, prefix);
            *previous = (struct wrf_patch){offer + 1, prefix + size};
        }
        accu_install_code(observation, image, size);
    } else if (r->kind == WRF_DENSE_TAG) {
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
    accu_install_code(offer, wrf_sham(r->kind) ? nop : wrc_post(r->kind) ? wrc_post_address : wrf_offer, 4);
}

static WRF_TEXT unsigned wrf_visit(volatile struct wrf_row *r, volatile struct si_scratch *work,
                                  uint32_t ri, uint32_t origin, struct wrf_patch *previous,
                                  int shift, bool contention)
{
    volatile uint32_t *const source = work->left + WRF_GUARDS;
    volatile struct wrf_trace *const run = &r->trace;
    const bool single = r->kind >= WRF_RETURN_STATUS;
    const bool post = wrc_post(r->kind);
    const bool active = !wrf_sham(r->kind) && !post;
    const bool dense = r->kind == WRF_DENSE_TAG;
    const bool store = r->kind == WRF_TAG || dense;
    const uint32_t old = wrf_word(WRF_TAG_WORD);
    const uint32_t replacement = old ^ 0x11aa22bbu;

    /* Patch the observation and the launch only outside the warmed path.
       Sweep taps in the padding, with the same PC in each matched pair. */
    if (r->kind < WRF_HISTORY_KIND || contention)
        wrf_patch(r, previous, contention);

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

    const unsigned half = r->phase & 1;
    const unsigned delay = WRF_SERIAL_AGE * 2 + shift + half * SIR_PERIOD_COUNT;
    run->age = delay;
    run->goal_half = half;
    volatile const uint32_t *const width = (void *)(WRF_VI + 8);
    const uint32_t posted_address = physical(source) + 8;
    if (r->kind < WRB_CLOCK) {
        run->mark_address = wrc_vi(r->kind) ? (uintptr_t)width : (uintptr_t)(source + WRF_TAG_WORD);
        run->mark_value = post ? posted_address : replacement;
    }
    run->active = active;
    const uint32_t staged = count_now();
    /* Warm the observer and bracket the antecedent BANK edge during
       SI's settle interval. The launch uses a fresh BANK bracket
       after the full dwell. */
    wrf_prime_observer(ri);
    while (count_now() - staged < PWC_REST - WRF_PERIOD) {}
    if (!wrf_edge(&r->prior, -1, ri))
        return WRF_SETUP_BAD;
    while (count_now() - staged < PWC_REST) {}
    if (!wrf_edge(&r->before, r->bank, ri))
        return WRF_SETUP_BAD;
    const uint32_t reference = r->before.old.lo + (r->before.next.hi - r->before.old.lo) / 2;
    uint32_t goal = reference + WRF_PERIOD * WRF_LINES + r->offset - delay / 2 - WRF_GUARD_ALLOW;
    if (single) {
        /* Match the physical phase at the PIF guard across independent
           visits. The fixed dependent guard-to-offer age then matches
           the CPU/RCP phase at WR64B, including across Count rollover. */
        const unsigned residue = (goal - origin) % 3;
        goal += (r->phase / 2 + 3 - residue) % 3;
    }
    run->goal = goal;

    if (((wrf_runner *)WRF_CODE)(run) || !wait_idle())
        return WRF_OPEN_BAD;
    r->terminal = sample_si_bus(run->offer[0]);
    acknowledge();
    r->ack = sample_si_bus(run->offer[0]);
    unsigned flags = 0;
    const int32_t projection = (int32_t)(run->offer[0] - reference) - WRF_PERIOD * WRF_LINES - r->offset;
    const int sample_open = dense ? 7 - WRF_DENSE_BEFORE : r->tap + 3;
    const bool bad_sample = single ?
        !wrf_triplet(run->sample) :
        wrf_half(run->sample) > 1 || wrf_since(run->sample, run->offer) != sample_open;
    const unsigned gates =
        (!wrf_triplet(run->guard_open) || !wrf_triplet(run->reference) || !wrf_triplet(run->offer)) |
        (run->guard_open[0] != goal || wrf_half(run->guard_open) != half) << 1 |
        (wrf_since(run->offer, run->reference) + 7 != (int)run->age) << 2 |
        bad_sample << 3 |
        (!single && run->sample[2] - run->sample[1] > 128) << 4 |
        (projection < -160 || projection > 160) << 5;
    if (gates)
        flags |= WRF_OPEN_BAD | gates << 8;
    if (dense && run->sample[2] - run->offer[0] != (7 + WRF_DENSE_AFTER + wrf_half(run->offer)) / 2)
        flags |= WRF_OPEN_BAD;
    const uint32_t preserved = r->pre_status & SI_ERROR;
    if ((r->terminal.status & (SI_BUSY | SI_ERROR | SI_INTERRUPT)) !=
             (preserved | (active ? SI_INTERRUPT : 0)) ||
        (r->terminal.mi & MI_SI) != (active ? MI_SI : 0) ||
        r->terminal.cursor != (post ? posted_address : physical(source) + (active ? 56 : 0)) ||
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
        } else if (!single && !store && (run->value & (SI_BUSY | SI_ERROR | SI_INTERRUPT | 0x400u)) !=
                                 (preserved | 0x401u)) {
            flags |= WRF_STATE_BAD;
        }
    } else if (run->irq_lo || run->irq_hi || run->mi ||
               (!single && (run->value & (SI_BUSY | SI_ERROR | SI_INTERRUPT | 0x7f0u)) != preserved)) {
        flags |= WRF_STATE_BAD;
    }

    if (run->guard != SI_POSTED_GUARD)
        flags |= WRF_WORD_BAD;
    if (wrc_vi(r->kind) && (run->value != WRC_WIDTH || *width != WRC_WIDTH))
        flags |= WRF_STATE_BAD;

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
    /* Close the BANK bracket after the readback and ACK, before
       checking the returned words and sentinels in memory. */
    if (!wrf_edge(&r->after, -1, ri))
        flags |= WRF_SETUP_BAD;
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
        const int32_t base = 2328 + (r->phase & 1) * (SIR_PERIOD_COUNT / 2);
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

static inline unsigned wrf_return_phase(volatile const struct wrf_trace *t, uint32_t origin)
{
    return 2 * ((t->reference[0] - origin) % 3) + wrf_half(t->reference);
}

/* The quiet SI load takes 25 clocks in one residue and 24 in the
   other two. Use only store-free visits to identify that residue.
   Compact observes two residues and qualifies only a seen slow read.
   A DPC-relative label can change while this local phase stays fixed. */
enum { WRF_UNQUALIFIED = 3 };

static WRF_TEXT unsigned wrf_quiet_phase(volatile const struct wrf_row *group, unsigned probes)
{
    unsigned residues[2] = {0};
    for (unsigned i = 0; i < probes; ++i) {
        volatile const struct wrf_row *const row = &group[i];
        if ((row->kind != WRF_RETURN_SHAM && row->kind != WRB_SHAM_STATUS) || row->flags)
            continue;
        const int gap = row->tap + 1;
        const int elapsed = wrf_since(row->trace.sample, row->trace.offer) - 7 - gap;
        if (elapsed < 24 || elapsed > 25)
            return WRF_UNQUALIFIED;
        residues[elapsed - 24] |= 1u << (gap % 3);
    }
    for (unsigned phase = 0; phase < WRF_UNQUALIFIED; ++phase) {
        const unsigned slow = 1u << phase;
        if (residues[1] == slow && residues[0] && !(residues[0] & slow))
            return phase;
    }
    return WRF_UNQUALIFIED;
}

static WRF_TEXT unsigned wrf_grade_return(volatile const struct wrf_row *r,
                                          volatile const struct wrf_row *group, unsigned probes,
                                          uint32_t origin, unsigned quiet_phase, unsigned shift)
{
    const volatile struct wrf_trace *const t = &r->trace;
    const int stamp = wrf_since(t->sample, t->offer) - 7;
    /* PIF handshaking can add whole RCP phase periods. Require the
       physical phase at the return that anchors the offer, rather
       than requiring those waits to take the same total time. */
    const unsigned phase = wrf_return_phase(t, origin);
    const int gap = r->tap + 1;
    if (wrf_clock(r->kind)) {
        /* Even the original SWS1 fence fits in one CPU slot here. Its
           load still sees the posted store in the return path. */
        return stamp != gap ? WRF_TIMING_BAD : 0;
    }

    /* A Count probe in the LW slot would disturb the launch-to-LW gap.
       Take its opening from the matched single-instruction clock visit.
       The load visit measures its own close immediately after the OR. */
    const unsigned kind = t->active ? WRF_RETURN_CLOCK : WRF_RETURN_SHAM_CLOCK;
    volatile const struct wrf_row *clock = NULL, *sham = NULL, *sham_clock = NULL;
    for (unsigned i = 0; i < probes; ++i) {
        volatile const struct wrf_row *const peer = &group[i];
        if (peer->tap != r->tap)
            continue;
        if (peer->kind == kind)
            clock = peer;
        if (peer->kind == WRF_RETURN_SHAM)
            sham = peer;
        if (peer->kind == WRF_RETURN_SHAM_CLOCK)
            sham_clock = peer;
    }
    if (!clock || !sham || !sham_clock)
        return WRF_OPEN_BAD;
    if (wrf_return_phase(&clock->trace, origin) != phase ||
        wrf_return_phase(&sham->trace, origin) != phase ||
        wrf_return_phase(&sham_clock->trace, origin) != phase)
        return WRF_OPEN_BAD;
    const int opening = wrf_since(clock->trace.sample, clock->trace.offer) - 7;
    const int sham_open = wrf_since(sham_clock->trace.sample, sham_clock->trace.offer) - 7;
    if (opening != gap || sham_open != gap)
        return WRF_OPEN_BAD;
    const int elapsed = stamp - opening;
    const int idle = wrf_since(sham->trace.sample, sham->trace.offer) - 7 - sham_open;
    if (idle < 24 || idle > 25)
        return WRF_TIMING_BAD;

    const uint32_t sticky = r->pre_status & SI_ERROR;
    const uint32_t status = t->value & ~SI_ERROR;
    if (r->kind == WRF_RETURN_CURSOR) {
        const uint32_t source = (t->mark_address & 0x1fffffffu) - 4 * WRF_TAG_WORD;
        if (t->value != source + (gap <= 13 ? 0 : 8))
            return WRF_STATE_BAD;
    } else if ((t->value & SI_ERROR) != sticky) {
        return WRF_STATE_BAD;
    } else if (!t->active) {
        if (status & (SI_BUSY | SI_INTERRUPT | 0x7f0u))
            return WRF_STATE_BAD;
    } else {
        uint32_t expected = 0;
        bool late_latch = false;
        if (gap <= 29)
            expected = 0x561;
        else if (gap == WRF_SETTLED_GAP + 1)
            expected = 0x691;
        else if (!shift && gap >= 36)
            expected = 0x681;
        else if (quiet_phase != WRF_UNQUALIFIED) {
            static const uint8_t first[3][2] WRF_DATA = {{30, 32}, {30, 31}, {31, 32}};
            const uint8_t *const edge = first[quiet_phase];
            expected = gap < edge[0] ? 0x561 : gap < edge[1] ? 0x661 : 0x671;
            if (gap >= 33) {
                /* The PCH 8 edge also depends on the PIF-to-offer
                   schedule. Zero keeps both late states observable;
                   38 denotes 0x671 throughout the sampled window. */
                static const uint8_t late[3][3] WRF_DATA = {{0, 34, 34}, {0, 33, 0}, {38, 0, 0}};
                const unsigned first_68 = late[shift][quiet_phase];
                late_latch = !first_68;
                expected = first_68 ? (gap < first_68 ? 0x671 : 0x681) : 0;
            }
        }
        if (expected ? status != expected : late_latch ? (status != 0x671 && status != 0x681) :
                       (status != 0x561 && status != 0x661 && status != 0x671 && status != 0x681))
            return WRF_STATE_BAD;
    }
    if (t->active) {
        static const uint8_t extra[2][14] WRF_DATA = {
            {[1] = 9, [4] = 6, [7] = 3, [10] = 3, [13] = 3},
            {[1] = 7, [4] = 4, [7] = 3, [10] = 4, [13] = 1},
        };
        const int penalty = elapsed - idle;
        if (gap >= 28 ? penalty != 0 :
            quiet_phase != WRF_UNQUALIFIED ? penalty != extra[quiet_phase == 1][gap] :
            penalty < (gap == 1) || penalty > 12)
            return WRF_TIMING_BAD;
    }
    return 0;
}

#include "si_wr64_history.inc"
#include "si_wr64_contention.inc"
#include "si_wr64_latch.inc"
#include "si_wr64_first_beat.inc"

static WRF_TEXT unsigned wrf_sweep(unsigned profile, bool capture, uint32_t *default_origin)
{
    const bool history = profile >= WRF_HISTORY_FORWARD && profile <= WRF_HISTORY_COMPACT;
    const bool contention = profile >= WRC_FORWARD && profile <= WRC_COMPACT;
    const bool latch = profile >= WRF_LATCH_FORWARD && profile <= WRF_LATCH_COMPACT;
    const bool first_beat = profile >= WRB_FORWARD && profile <= WRB_COMPACT;
    const bool modified = profile >= WRM_FORWARD;
    const bool single = !history && !latch && !first_beat && !modified && profile >= WRF_RETURN_FORWARD;
    const bool compact = !profile || profile == WRF_COMPACT || profile == WRF_RETURN_COMPACT || profile == WRC_COMPACT;
    const bool shifted = profile == WRF_PHASE_FORWARD || profile == WRF_PHASE_REVERSE || contention;
    const bool reverse = profile == WRF_REVERSE || profile == WRF_RETURN_REVERSE ||
                         profile == WRF_PHASE_REVERSE || profile == WRC_REVERSE;
    const unsigned offsets = single ? 1 : compact ? sizeof wrf_compact_offsets / sizeof *wrf_compact_offsets :
                                      sizeof wrf_offsets / sizeof *wrf_offsets;
    const int16_t *const ages = compact ? wrf_compact_offsets : wrf_offsets;
    const struct wrf_probe *schedule;
    unsigned probes;
    if (contention) {
        schedule = compact ? wrc_compact_probes : wrc_probes;
        probes = compact ? sizeof wrc_compact_probes / sizeof *wrc_compact_probes :
                           sizeof wrc_probes / sizeof *wrc_probes;
    } else if (single) {
        schedule = compact ? wrf_return_compact_probes : wrf_return_probes;
        probes = compact ? sizeof wrf_return_compact_probes / sizeof *wrf_return_compact_probes :
                           sizeof wrf_return_probes / sizeof *wrf_return_probes;
    } else {
        schedule = compact ? wrf_compact_probes : wrf_probes;
        probes = compact ? sizeof wrf_compact_probes / sizeof *wrf_compact_probes :
                           sizeof wrf_probes / sizeof *wrf_probes;
    }
    const unsigned count = modified ? wrm_rows(profile) : history ? WRH_MAX_ROWS :
                           latch ? wrl_rows(profile) : first_beat ? wrb_rows(profile) :
                           offsets * probes * (compact ? (single ? 1 : 2) : contention ? 3 : single ? 12 : 4);
    const uint32_t start = count_now();
    const size_t bytes = 4 * (wrf_end - wrf_image);
    volatile struct wrf_report *const p = UncachedAddr(&WRF_REPORT);
    volatile struct si_scratch *const work = uncached_scratch();
    accu_probe_clear_buffers(&WRF_REPORT, offsetof(struct wrf_report, row) + count * sizeof p->row[0]);
    volatile uint32_t *const vi = (void *)WRF_VI;
    volatile const uint32_t *const ri = (void *)WRF_RI;
    p->magic = modified ? WRM_MAGIC : first_beat ? WRB_MAGIC : latch ? WRL_MAGIC :
               contention ? WRC_MAGIC : history ? WRH_MAGIC :
               single ? WRF_RETURN_MAGIC : WRF_MAGIC;
    p->version = latch || first_beat || modified ? 1 : single ? 3 : 2;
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
        bytes > ACCU_grant_release_code_BYTES || accu_refresh_devices_busy()) {
        p->flags = WRF_SETUP_BAD;
        goto done;
    }
    if (contention) {
        /* Witness a known VI register value while scanout is stopped.
           The SI cleanup restores the saved video registers. */
        vi[2] = WRC_WIDTH;
        fence();
    }
    if (contention && vi[2] != WRC_WIDTH) {
        p->flags = WRF_SETUP_BAD;
        goto done;
    }
    if (contention && default_origin) {
        /* The preceding Default WRF1 sweep calibrated this quiet
           fixture. Count free-runs and neither SI sweep changes DPC. */
        origin = *default_origin;
    } else if (!accu_rdp_entry_phase(&origin)) {
        p->flags = WRF_SETUP_BAD;
        goto done;
    } else if (default_origin) {
        *default_origin = origin;
    }
    p->origin = origin;
    accu_install_code(WRF_CODE, wrf_image, bytes);
    if (history) {
        wrh_collect(p, work);
        goto restore;
    }
    if (latch) {
        wrl_collect(p, work);
        goto restore;
    }
    if (first_beat) {
        wrb_collect(p, work);
        goto restore;
    }
    if (modified) {
        wrm_collect(p, work);
        goto restore;
    }
    struct wrf_patch previous = {0};
    for (unsigned i = 0; i < count; ++i) {
        const unsigned slot = reverse ? count - 1 - i : i;
        const unsigned group = slot / (offsets * probes);
        const struct wrf_probe sample = schedule[slot % probes];
        volatile struct wrf_row *const r = &p->row[p->count++];
        r->bank = contention ? reverse : group & 1;
        r->phase = contention ? 2 * group : compact ? group : group >> 1;
        r->offset = ages[slot / probes % offsets];
        r->tap = sample.tap;
        r->kind = sample.kind;
        /* The low guard-phase bit already selects a serial age. Move
           the offer by 0, 1 or 2 CPU clocks within each of those ages. */
        r->flags = wrf_visit(r, work, p->ri, origin, &previous, shifted ? r->phase / 2 : 0, contention);
        p->flags |= r->flags;
        if (r->flags & (WRF_SETUP_BAD | WRF_OPEN_BAD | WRF_STATE_BAD))
            break;
    }
restore:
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
    if (p->count != p->expected || ((p->ri ^ p->ri_after) & ~WRF_BANK))
        p->flags |= WRF_SETUP_BAD;
    for (unsigned i = 0; i < p->count; ++i) {
        volatile struct wrf_row *const row = &p->row[i];
        if (!latch && !first_beat && !modified && !row->flags)
            row->flags = wrf_grade(row);
        p->flags |= row->flags;
    }
    if (single && p->count == count) {
        unsigned quiet_phases = 0;
        for (unsigned i = 0; i < p->count; i += probes) {
            volatile struct wrf_row *const group = &p->row[i];
            const unsigned quiet_phase = wrf_quiet_phase(group, probes);
            const unsigned shift = shifted ? group->phase / 2 : 0;
            if (contention) {
                quiet_phases |= 1u << quiet_phase;
                wrc_grade(p, group, probes, quiet_phase);
                continue;
            }
            for (unsigned j = 0; j < probes; ++j) {
                volatile struct wrf_row *const row = &group[j];
                if (!row->flags)
                    row->flags = wrf_grade_return(row, group, probes, origin, quiet_phase, shift);
                p->flags |= row->flags;
            }
        }
        if (contention && !compact && quiet_phases != 7)
            p->flags |= WRF_OPEN_BAD;
    }
    p->elapsed = count_now() - start;
    if (capture || p->flags)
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
    accu_exact(result, wrf_sweep(profile, true, NULL), 0);
}
