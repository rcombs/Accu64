enum {
    SCC_MAGIC = 0x53434331, /* SCC1 */
    SCC_FIRST = -20, SCC_LAST = 3, SCC_SLOTS = SCC_LAST - SCC_FIRST + 1,
    SCC_CONTINUATION_SHIFT = -12,
};
enum { SCC_PARKED, SCC_SHORT, SCC_WIDE, SCC_LENGTHS };
static const uint8_t scc_probes[] = {PSC_DRY_A, PSC_MI, PSC_STATUS, PSC_DPC};
static const int8_t scc_tap_shifts[] = {-18, -16, -15, -14, -13, -12, -11, -10, -9, -7};
static const uint8_t scc_head_slots[] = {33, 34, 35, 36, 37, 38, 39, 40, 41, 42};
static const uint8_t scc_busy_slots[] = {46, 47, 48, 49, 50, 51, 52, 53, 54, 55};
enum {
    SCC_CPU_ARMS = SCC_LENGTHS * PSP_COUNT(scc_probes),
    SCC_CPU_COUNT = SCC_SLOTS * PSP_COUNT(psp_phases) * SCC_CPU_ARMS,
    SCC_HEAD_COUNT = PSP_COUNT(scc_head_slots) * PSP_COUNT(scc_probes),
    SCC_TAP_GROUP = SCC_HEAD_COUNT + PSP_COUNT(scc_busy_slots) * PSP_COUNT(scc_probes),
    SCC_LOCAL_COUNT = PSP_COUNT(scc_tap_shifts) * SCC_TAP_GROUP,
    SCC_FIRST_TAPS = 2 * PSP_COUNT(scc_probes),
    SCC_COUNT = SCC_CPU_COUNT + SCC_LOCAL_COUNT + SCC_FIRST_TAPS,
};

struct scc_report {
    uint32_t magic, version, profile, count, stride, flags, pc, entry, offer_slot, source;
    uint32_t video, h, v, old_word, new_word;
    struct psc_row rows[];
};

_Static_assert(sizeof(struct scc_report) == 60 &&
               sizeof(struct scc_report) + SCC_COUNT * sizeof(struct psc_row) <= ACCU_probe_packet_BYTES &&
               (ACCU_dcr_source_OFFSET & 0x7ff) + PSR_WIDE + 4 <= 0x800 &&
               -SCC_FIRST + 2 <= PSR_RSP_RUNWAY, "SCC1 wire packet, open page and offer runway");

static void scc_row(struct scc_report *p, unsigned shape, unsigned probe, unsigned phase,
                    int shift, unsigned tap, unsigned slot)
{
    typedef unsigned (*sampler)(struct psc_row *, void *);
    uint8_t *const code = ACCU_SCRATCH(dcr_code);
    struct psc_row *const row = &p->rows[p->count++];
    static const uint32_t targets[] = {
        [PSC_STATUS] = 0xa4040010, [PSC_MI] = 0xa4300008, [PSC_DPC] = 0xa4100010,
    };
    *row = (struct psc_row){
        .cpu = {.target = targets[probe], .phase = phase,
                .si_target = (uintptr_t)code + 4 * (accu_psc_pad_end - accu_psc_image - PSC_CPU_PAD)},
        .source_ptr = (uintptr_t)BUFFER, .gate = PSR_GATE, .shape = shape, .active = shape != SCC_PARKED,
        .probe = probe, .tap = tap, .slot = slot, .shift = shift,
    };
    const unsigned length = shape == SCC_WIDE ? PSR_WIDE : PSR_LONG;
    psc_worker(row, length, false, PSP_LOCAL + (shape == SCC_WIDE ? PSR_LONG : 0));
    psc_seed(p->source, PSR_WIDE, false);
    if (((sampler)code)(row, code)) {
        row->flags = PSC_BAD_SETUP;
    } else {
        row->flags = psc_inspect_cpu(row, false, 3) | psc_inspect_data(row, p->source, length, PSR_WIDE, false);
        if (row->tap) {
            row->observed = dmem[PSP_RESULT / 4];
            const uint32_t new_word = shape == SCC_WIDE ? p->new_word : source_word(0);
            if (row->tap == PSC_BUSY ? row->observed > 1 :
                row->observed != p->old_word && row->observed != new_word)
                row->flags |= PSC_BAD_TAP;
        }
    }
    p->flags |= row->flags;
}

static void scc_cpu(struct scc_report *p, bool reverse)
{
    for (unsigned i = 0; i < SCC_CPU_COUNT && !(p->flags & PSC_BAD_SETUP); ++i) {
        const unsigned cell = reverse ? SCC_CPU_COUNT - 1 - i : i;
        const unsigned phase = psp_phases[cell / (SCC_SLOTS * SCC_CPU_ARMS)];
        const unsigned delay = cell / SCC_CPU_ARMS % SCC_SLOTS;
        const int shift = SCC_FIRST + (int)delay;
        const unsigned shape = cell % SCC_LENGTHS;
        const unsigned probe = scc_probes[cell / SCC_LENGTHS % PSP_COUNT(scc_probes)];
        scc_row(p, shape, probe, phase, shift, PSC_NO_TAP, 0);
    }
}

static void scc_taps(struct scc_report *p, bool reverse)
{
    const unsigned count = SCC_COUNT - SCC_CPU_COUNT;
    for (unsigned i = 0; i < count && !(p->flags & PSC_BAD_SETUP); ++i) {
        const unsigned cell = reverse ? count - 1 - i : i;
        if (cell >= SCC_LOCAL_COUNT) {
            const unsigned first = cell - SCC_LOCAL_COUNT;
            scc_row(p, SCC_SHORT, scc_probes[first % PSP_COUNT(scc_probes)], psp_phases[1],
                    3 * (first / PSP_COUNT(scc_probes)), PSC_HEAD, 18);
            continue;
        }
        const unsigned tap = cell % SCC_TAP_GROUP;
        const int shift = scc_tap_shifts[cell / SCC_TAP_GROUP];
        if (tap < SCC_HEAD_COUNT)
            scc_row(p, SCC_WIDE, scc_probes[tap % PSP_COUNT(scc_probes)], psp_phases[1], shift,
                    PSC_HEAD, scc_head_slots[tap / PSP_COUNT(scc_probes)]);
        else
            scc_row(p, SCC_WIDE, scc_probes[tap % PSP_COUNT(scc_probes)], psp_phases[1], shift,
                    PSC_BUSY, scc_busy_slots[(tap - SCC_HEAD_COUNT) / PSP_COUNT(scc_probes)]);
    }
}

static struct psc_row *scc_at(struct scc_report *p, unsigned cell, unsigned base, unsigned count, bool reverse)
{
    return &p->rows[base + (reverse ? count - 1 - cell : cell)];
}

static void scc_cpu_score(struct accu_result *result, struct scc_report *p, bool reverse)
{
    for (unsigned cell = 0; cell < SCC_CPU_COUNT; cell += SCC_LENGTHS) {
        const struct psc_row *const parked = scc_at(p, cell + SCC_PARKED, 0, SCC_CPU_COUNT, reverse);
        struct psc_row *const first = scc_at(p, cell + SCC_SHORT, 0, SCC_CPU_COUNT, reverse);
        struct psc_row *const second = scc_at(p, cell + SCC_WIDE, 0, SCC_CPU_COUNT, reverse);
        if (!psc_matched(first, parked) || !psc_matched(second, parked) || !psc_matched(second, first)) {
            second->flags |= PSC_BAD_MATCH;
            p->flags |= PSC_BAD_MATCH;
            continue;
        }
        /* Use the measured PSC1 reply pattern at the first command
           and the hardware's identical pattern displaced by 12
           nominal worker slots for a 256-byte read. */
        const bool shared = parked->probe == PSC_STATUS || parked->probe == PSC_DPC;
        const int start = shared ? psc_reply_delay(parked->shift) : 0;
        const int continuation = shared ? psc_reply_delay(parked->shift - SCC_CONTINUATION_SHIFT) : 0;
        accu_timing_check(result, (int)first->clocks - (int)parked->clocks, start, start);
        accu_timing_check(result, (int)second->clocks - (int)first->clocks, continuation, continuation);
    }
}

static void scc_tap_score(struct scc_report *p, bool reverse)
{
    const unsigned count = SCC_COUNT - SCC_CPU_COUNT;
    for (unsigned cell = 0; cell < count; cell += PSP_COUNT(scc_probes)) {
        const struct psc_row *const dry = scc_at(p, cell, SCC_CPU_COUNT, count, reverse);
        for (unsigned i = 0; i < PSP_COUNT(scc_probes); ++i) {
            struct psc_row *const row = scc_at(p, cell + i, SCC_CPU_COUNT, count, reverse);
            if (!psc_matched(row, dry))
                row->flags |= PSC_BAD_MATCH;

            uint32_t expected;
            if (row->shape == SCC_SHORT) {
                /* Same-ROM first-command control at the qualified PSC1
                   head cut. The shared register paths still move it. */
                const bool shared = row->probe == PSC_STATUS || row->probe == PSC_DPC;
                expected = shared ? p->old_word : source_word(0);
            } else if (row->tap == PSC_BUSY) {
                expected = row->slot < 50;
            } else {
                expected = row->slot < 36 ? p->old_word : p->new_word;
            }
            if (row->observed != expected)
                row->flags |= PSC_BAD_EDGE;
            p->flags |= row->flags;
        }
    }
}

static void sp_continuation(struct accu_result *result, unsigned profile, bool reverse)
{
    uint8_t *const code = ACCU_SCRATCH(dcr_code);
    struct scc_report *const p = (void *)ACCU_SCRATCH(probe_packet);
    const size_t image_bytes = (accu_psc_image_end - accu_psc_image) * sizeof(uint32_t);
    *p = (struct scc_report){
        .magic = SCC_MAGIC, .version = 3, .profile = profile, .stride = sizeof(struct psc_row),
        .pc = (uintptr_t)code + 4 * (accu_psc_access - accu_psc_image), .entry = RSP_ENTRY,
        .offer_slot = accu_psr_offer - accu_psr_worker, .source = PhysicalAddr(BUFFER),
        .old_word = NEW_TAG, .new_word = source_word(PSR_LONG / 4),
    };
    if (!mbc_quiet_sp(false) || (dpc[DPC_STATUS] & DPC_BUSY) || image_bytes > ACCU_dcr_code_BYTES) {
        p->flags = PSC_BAD_SETUP;
    } else {
        p->video = vi[0];
        p->h = vi[9];
        p->v = vi[10];
        data_cache_hit_writeback_invalidate(ACCU_SCRATCH(dcr_source), ACCU_dcr_source_BYTES);
        *(volatile uint32_t *)0xa430000cu = 0x556;
        accu_install_code(code, accu_psc_image, image_bytes);

        scc_cpu(p, reverse);
        scc_taps(p, reverse);
        if (p->count != SCC_COUNT)
            p->flags |= PSC_BAD_SETUP;
    }
    accu_exact(result, p->flags, 0);
    if (!p->flags) {
        scc_cpu_score(result, p, reverse);
        scc_tap_score(p, reverse);
        if (p->flags)
            accu_exact(result, p->flags, 0);
    }
    const size_t bytes = sizeof *p + p->count * sizeof(struct psc_row);
    data_cache_hit_writeback(p, bytes);
    accu_probe_capture(ID, p, bytes);
}
