#define DCF_CODE __attribute__((noipa))

enum {
    DCF_MAGIC = 0x44434631, /* DCF1 */
    DCF_FORWARD = 5, DCF_REVERSE = 6, DCF_BASE_AGE = 48,
    DCF_BANK = 0x10000, DCF_BAD_BANK = 0x100, DCF_MI_VI = 8,
    DCF_LIVE_OFFSET = 0x1800,
};
static const struct {
    uint16_t lines, early_close[2], quiet_clocks;
    uint8_t beam_advance[2];
} dcf_prefixes[] = {
    {  2, {  245,   245}, 123, { 0,  0}},
    {  8, {  668,   668}, 546, { 0,  0}},
    { 16, {    0,     0},   0, { 0,  0}},
    { 32, { 2360,  2649},   0, { 0,  0}},
    {496, {35622, 40512},   0, {10, 12}},
    {504, {36308, 41181},   0, {12, 12}},
    {508, {36590, 41498},   0, {12, 12}},
    {512, {36872, 41906},   0, {12, 14}},
};
/* CPU clocks from the first high Cause sample to the first store. The
   denser group straddles the early train's retirement frontier. */
static const uint8_t dcf_ages[] = {
    44, DCF_BASE_AGE, 52, 56, 60, 64, 72, 80, 88, 96, 104, 112, 116, 120,
    121, 124, 125, 128, 129, 132, 140, 152,
    156, 160, 164, 168, 172, 176, 184, 192,
};
enum {
    DCF_PREFIXES = sizeof dcf_prefixes / sizeof *dcf_prefixes,
    DCF_AGES = sizeof dcf_ages / sizeof *dcf_ages,
    DCF_ROWS = 4 * DCF_AGES * DCF_PREFIXES,
};
static volatile uint32_t *const dcf_mi_mask = (void *)0xa430000cu;
extern const uint32_t dcf_image[], dcf_loop[], dcf_pad_end[];
extern bool accu_rdp_entry_phase(uint32_t *origin);

struct dcf_ri {
    uint32_t lo, hi, word;
};
struct dcf_clock {
    uint32_t origin, jump;
    uint32_t open[2], close[2], edge_check, clear_cause, rise_cause;
    uint32_t polls_left, arm_beam;
    struct dcf_ri before, after;
    uint32_t untouched;
};
struct dcf_live {
    struct dws_sample sample;
    struct dcf_clock clock;
};
struct dcf_row {
    struct dws_row store;
    uint32_t pad, clocks, edge_half, open_half, phase;
    struct dcf_ri bank;
    uint32_t old_bank;
    struct dcf_clock clock;
};
struct dcf_report {
    uint32_t magic, version, complete, expected, flags, stride, parameter;
    uint32_t target, victim, scan, code, first_pc, dpc_origin, refresh, scan_hash;
    uint32_t vi[VI_REGS];
    struct dcf_row rows[DCF_ROWS];
};

_Static_assert(sizeof(struct dcf_live) == DCF_WORK_BYTES &&
               offsetof(struct dcf_live, clock.jump) == DCF_JUMP &&
               offsetof(struct dcf_live, clock.open) == DCF_OPEN_1 &&
               offsetof(struct dcf_live, clock.close) == DCF_CLOSE_2 &&
               offsetof(struct dcf_live, clock.edge_check) == DCF_EDGE_CHECK &&
               offsetof(struct dcf_live, clock.before) == DCF_RI_BEFORE &&
               offsetof(struct dcf_live, clock.after) == DCF_RI_AFTER &&
               offsetof(struct dcf_live, clock.untouched) == DCF_UNTOUCHED &&
               offsetof(struct dcf_report, rows) == 116 && sizeof(struct dcf_row) == 256 &&
               2 * DCF_IMAGE_BYTES <= DCF_LIVE_OFFSET &&
               DCF_LIVE_OFFSET + sizeof(struct dcf_live) <= ACCU_cache_probe_arena_BYTES &&
               sizeof(struct dcf_report) <= ACCU_probe_packet_BYTES - 64,
               "DCF1 fixed image, trace and wire layouts");

static DCF_CODE bool dcf_bank_edge(struct dcf_row *r, uint32_t refresh)
{
    /* Establish the direction and interval of an independent BANK edge
       before the timed worker, leaving production VI timing intact. */
    uint32_t lo = TICKS_READ(), word = *wvs_ri;
    const uint32_t start = lo;
    do {
        const uint32_t next = TICKS_READ();
        if (next - lo < 48)
            continue;
        const uint32_t current = *wvs_ri;
        const uint32_t hi = TICKS_READ();
        if ((current ^ word) & DCF_BANK) {
            r->bank = (struct dcf_ri){lo, hi, current};
            r->old_bank = word;
            return (current ^ word) == DCF_BANK && !((current ^ refresh) & ~(uint32_t)DCF_BANK) && hi - lo <= 128;
        }
        lo = next;
        word = current;
    } while (TICKS_READ() - start < 12000);
    r->bank = (struct dcf_ri){start, lo, word};
    return false;
}

static DCF_CODE void dcf_data(struct dcf_row *r, uint32_t *target, uint32_t *victim)
{
    struct dws_row *const store = &r->store;
    const unsigned words = 4 * store->sample.lines, owned = 4 * DCF_LINES;
    const volatile uint32_t *const backing = UncachedAddr(victim);
    store->evicted_first = backing[3];
    store->evicted_last = store->sample.word;
    store->eviction_errors = dws_words(backing, -GUARDS, words, words, 1, false) +
                             (store->evicted_last != DWS_VICTIM_VALUE) +
                             (r->clock.untouched != wvs_seed(1, words + 3));
    if (words < owned)
        data_cache_hit_writeback_invalidate(victim + words, (owned - words) * sizeof *victim);
    store->eviction_errors += dws_words(backing, words, owned + GUARDS, owned, 1, false);
    data_cache_hit_writeback_invalidate(target, words * sizeof *target);
    store->data_errors = dws_words(UncachedAddr(target), -GUARDS, owned + GUARDS, words, 0, store->dense) +
                         (store->sample.prime != wvs_seed(0, 1));
    if (store->eviction_errors)
        store->flags |= DWS_EVICTION_ERROR;
    if (store->data_errors)
        store->flags |= BAD_DATA;
}

static DCF_CODE void dcf_stamps(struct dcf_row *r, uint32_t origin, uint32_t refresh)
{
    const struct dcf_clock *const clock = &r->clock;
    const struct dws_sample *const s = &r->store.sample;
    const uint32_t stamps[] = {clock->open[0], clock->open[1], s->open,
                               s->close, clock->close[0], clock->close[1]};
    r->edge_half = clock->edge_check - s->edge_hi - 1;
    r->open_half = clock->open[1] - clock->open[0] - 1;
    /* The high Cause read precedes its Count by five clocks. The first
       store is one clock after the final opening stamp. The poll is
       aligned one clock after DPC phase 5 and repeats every six clocks. */
    const unsigned edge_phase = (2 * ((s->edge_hi - origin) % 3) + r->edge_half) % 6;
    r->phase = (2 * ((s->open - origin) % 3) + r->open_half + 1) % 6;
    const uint32_t elapsed = 2 * (s->open - s->edge_hi) + r->open_half - r->edge_half;
    if (r->edge_half > 1 || r->open_half > 1 || edge_phase != 5 || elapsed != 16 + r->pad ||
        r->phase != (22 + r->pad) % 6 ||
        s->edge_hi - s->edge_lo != 3 || (clock->clear_cause & 0x400) || !(clock->rise_cause & 0x400) ||
        clock->polls_left >= DCF_POLL_LIMIT - 1 || clock->arm_beam >= DCF_ANCHOR ||
        !accu_count_phase_cycles(stamps, &r->clocks) || r->clocks >= 250000 ||
        s->sync - s->close > 256 || s->end_hi - s->end_lo > 128 || s->ordered - s->sync > 512 ||
        s->end_beam < DCF_ANCHOR || s->end_beam >= 511)
        r->store.flags |= BAD_EDGE;
    if (clock->before.hi - clock->before.lo > 128 || clock->after.hi - clock->after.lo > 128 ||
        ((clock->before.word ^ refresh) & ~(uint32_t)DCF_BANK) ||
        ((clock->after.word ^ refresh) & ~(uint32_t)DCF_BANK))
        r->store.flags |= DCF_BAD_BANK;
    if (s->pre_errors || s->post_errors)
        r->store.flags |= DWS_TAG_ERROR;
}

static DCF_CODE void dcf_measure(struct dcf_report *p, struct dcf_row *r, unsigned lines)
{
    uint32_t *const code = (void *)p->code;
    uint32_t *const image = code + DCF_IMAGE_BYTES / sizeof *code;
    uint32_t *const target = &regions[0].words[DWS_TARGET_OFFSET / 4];
    uint32_t *const victim = &regions[0].words[DWS_VICTIM_OFFSET / 4];
    volatile struct dcf_live *const live = UncachedAddr((uint8_t *)code + DCF_LIVE_OFFSET);
    const unsigned words = 4 * DCF_LINES;

    if (r->pad > DCF_PAD_CLOCKS) {
        r->store.flags |= BAD_EDGE;
        return;
    }
    memcpy(image, dcf_image, DCF_IMAGE_BYTES);
    if (!r->store.dense)
        dws_sparse_slots(image + (dcf_loop - dcf_image));
    accu_install_code(code, image, DCF_IMAGE_BYTES);
    dws_seed(target, words, 0);
    dws_seed(victim, words, 1);
    *live = (struct dcf_live){
        .sample = {.lines = lines, .age = (22 + r->pad) / 2, .anchor = DCF_ANCHOR,
                   .witness = (uintptr_t)UncachedAddr(victim + 4 * lines - 1)},
        .clock = {.origin = p->dpc_origin,
                  .jump = (uintptr_t)code + 4 * (dcf_pad_end - dcf_image - r->pad)},
    };

    if (!wait_line(144)) {
        r->store.flags |= BAD_VIDEO;
        return;
    }
    if (!dcf_bank_edge(r, p->refresh)) {
        r->store.flags |= DCF_BAD_BANK;
        return;
    }
    if (!wait_line(160)) {
        r->store.flags |= BAD_VIDEO;
        return;
    }
    vi[4] = 0;
    fence();
    struct devices before, after;
    sample_devices(&before);
    r->store.mi_before = before.mi;
    r->store.h_start = vi[9];
    if (!quiet(&before) || ai[2] || (before.mi & DCF_MI_VI) || *dcf_mi_mask != DCF_MI_VI) {
        r->store.flags |= BAD_DEVICE;
        return;
    }

    const unsigned failed = ((dws_run)code)(target, victim, &live->sample);
    r->clock = live->clock;
    r->store.sample = live->sample;
    if (failed) {
        r->store.flags |= BAD_EDGE;
        return;
    }
    sample_devices(&after);
    r->store.mi_after = after.mi;
    r->store.ri_before = r->clock.before.word;
    r->store.ri_after = r->clock.after.word;
    if (!quiet(&after) || ai[2] || before.start != after.start || before.end != after.end ||
        before.current != after.current || (before.mi | DCF_MI_VI) != after.mi)
        r->store.flags |= BAD_DEVICE;
    if (r->store.h_start != gate[r->store.visible] || vi[9] != r->store.h_start || vi[1] != p->scan ||
        vi[0] != VI_CONTROL || vi[2] != 320 || vi[3] != DCF_ANCHOR ||
        vi[10] != 0x002501ff || vi[12] != 512 || vi[13] != 1024)
        r->store.flags |= BAD_VIDEO;
    dcf_stamps(r, p->dpc_origin, p->refresh);
    dcf_data(r, target, victim);
}

static DCF_CODE void dcf_score(struct accu_result *result, const struct dcf_report *p)
{
    for (unsigned i = 0; i < p->complete; ++i) {
        const struct dcf_row *const r = &p->rows[i];
        unsigned cut = (i / 2) % DCF_PREFIXES;
        if (p->parameter == DCF_REVERSE)
            cut = DCF_PREFIXES - 1 - cut;
        const unsigned visible = r->store.visible;
        const unsigned age = 22 + r->pad;
        const unsigned beam = DCF_ANCHOR + dcf_prefixes[cut].beam_advance[visible];
        accu_timing_check(result, r->store.sample.end_beam, beam, beam);

        /* The two densities share a service close after allowing the
           dense final line's three extra cache-hit clocks (VR4300 UM
           §§4.6.7, 12.5.3). Each visit's six-clock VI aperture must
           admit the same calibrated close for its prefix and window. */
        const int ref = dcf_prefixes[cut].early_close[visible];
        const int dense_tail = 3 * r->store.dense;
        if (age <= 120 && ref) {
            const int close = (int)(age + r->clocks) - dense_tail;
            accu_timing_check(result, close - ref, -6, 0);
        }

        /* Beyond the early hold the short cut closes on the normal
           phase-dependent return. Its eighth line still precedes the
           first measured scanout-dependent service. */
        const int quiet = dcf_prefixes[cut].quiet_clocks;
        if (age >= 124 && quiet) {
            const int clocks = quiet + (r->phase % 3 == 1) + dense_tail;
            accu_timing_check(result, r->clocks, clocks, clocks);
        }

        /* The 16-line scanout control pays an additional service slot
           after the crossover. Qualify both flanks. At +164 the dense
           arm can land on either side inside the Cause aperture. */
        if (dcf_prefixes[cut].lines == 16 && age >= 152 && age <= 176 && age != 164) {
            const int baseline = 1110 + (r->phase % 3 == 1) + dense_tail;
            const int excess = (int)r->clocks - baseline;
            if (!visible)
                accu_timing_check(result, excess, 0, 0);
            else if (age >= 168)
                accu_timing_check(result, excess, 123, 135);
            else
                accu_timing_check(result, excess, 42, 54);
        }
    }
}

static DCF_CODE void dcf_test(struct accu_result *result, unsigned parameter)
{
    struct dcf_report *const p = UncachedAddr(ACCU_SCRATCH(probe_packet));
    uint32_t *const code = (void *)ACCU_SCRATCH(cache_probe_arena);
    uint32_t *const screen = &regions[0].words[SCREEN_OFFSET / 4];
    const uint32_t mask = *dcf_mi_mask;
    const bool reverse = parameter == DCF_REVERSE;
    *p = (struct dcf_report){
        .magic = DCF_MAGIC, .version = 3, .expected = DCF_ROWS, .stride = sizeof(struct dcf_row),
        .parameter = parameter, .target = PhysicalAddr(&regions[0].words[DWS_TARGET_OFFSET / 4]),
        .victim = PhysicalAddr(&regions[0].words[DWS_VICTIM_OFFSET / 4]), .scan = PhysicalAddr(screen),
        .code = (uintptr_t)code, .first_pc = (uintptr_t)code + 4 * (dcf_loop - dcf_image),
        .refresh = *wvs_ri,
    };
    uint32_t setup[VI_REGS], origin;
    if (!(p->refresh & WVS_REFRESH_ENABLED) || !drain_empty_ai() || !accu_probe_quiet_ntsc_video() ||
        !accu_rdp_entry_phase(&origin) || !configure_vi_at(setup, p->scan)) {
        p->flags |= BAD_DEVICE;
        goto finish;
    }
    p->dpc_origin = origin;
    p->scan_hash = dws_fill_scanout(screen);
    vi[3] = DCF_ANCHOR;
    vi[4] = 0;
    *dcf_mi_mask = 0x595;
    fence();
    for (unsigned i = 0; i < VI_REGS; ++i)
        p->vi[i] = vi[i];
    for (unsigned mode = 0; mode < 2; ++mode) {
        const unsigned visible = mode ^ reverse;
        if (!dws_window(visible)) {
            p->flags |= BAD_VIDEO;
            break;
        }
        for (unsigned slot = 0; slot < DCF_AGES; ++slot) {
            const unsigned cell = reverse ? DCF_AGES - 1 - slot : slot;
            for (unsigned j = 0; j < DCF_PREFIXES; ++j) {
                const unsigned prefix = reverse ? DCF_PREFIXES - 1 - j : j;
                for (unsigned arm = 0; arm < 2; ++arm) {
                    struct dcf_row *const r = &p->rows[p->complete++];
                    *r = (struct dcf_row){
                        .store = {.visible = visible, .dense = arm ^ reverse, .phase = cell},
                        .pad = dcf_ages[cell] - 22,
                    };
                    dcf_measure(p, r, dcf_prefixes[prefix].lines);
                    p->flags |= r->store.flags;
                    if (r->store.flags & (BAD_DEVICE | BAD_VIDEO | BAD_EDGE | DCF_BAD_BANK))
                        goto finish;
                }
            }
        }
    }
    if (dws_scanout_hash(screen) != p->scan_hash)
        p->flags |= BAD_DATA;
finish:
    vi[4] = 0;
    uint32_t restore = 0;
    for (unsigned bit = 0; bit < 6; ++bit)
        restore |= ((mask & (1u << bit)) ? 2u : 1u) << (2 * bit);
    *dcf_mi_mask = restore;
    fence();
    if (p->complete != p->expected)
        p->flags |= BAD_EDGE;
    accu_exact(result, p->flags, 0);
    if (!p->flags)
        dcf_score(result, p);
    accu_probe_capture(DWS_ID, p, offsetof(struct dcf_report, rows) + p->complete * sizeof(p->rows[0]));
}
