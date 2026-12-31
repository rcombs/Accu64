#include "pif_word_chain_layout.h"

#define PCH_TEXT __attribute__((noipa, section(".text.accu64.after_scopes.final.184.pif_word_chain")))

enum {
    PCH_ID = 4087, PCH_MAGIC = 0x50434831, /* PCH1 */
    PCH_PHASES = 6, PCH_ROUTES = 3, PCH_POSITIONS = 2,
    PCH_CELLS = 1 + PCH_ROUTES * PCH_POSITIONS * PCH_WORDS,
    PCH_ROWS = PCH_PHASES * PCH_CELLS,
    PCH_GUARD_A = 0x71d35bc0, PCH_GUARD_B = 0xef9264a7,
};
enum { PCH_FIRST, PCH_LAST, PCH_ALTERNATE };

struct pch_trace {
    uint32_t pre_status, pre_mi, quiet;
    uint32_t anchor_open[3], anchor_close[3], anchor_value;
    uint32_t open[3], close[3];
    uint32_t value[PCH_WORDS], used[PCH_WORDS];
    uint32_t post_status, post_mi, post_count, done;
};
struct pch_work {
    uint32_t lower[4];
    struct pch_trace trace;
    uint32_t upper[4];
};
struct pch_row {
    uint32_t phase, route, count, early, flags;
    struct accu_refresh_edge edge;
    uint32_t ri_before, ri_after;
    struct pch_trace trace;
};
struct pch_packet {
    uint32_t magic, version, profile, expected, count, flags, stride;
    uint32_t code, first_pc, close_pc, elapsed;
    uint32_t status_before, mi_before, status_after, mi_after;
    uint32_t ram_before, ram_after, ri;
    struct pch_row rows[PCH_ROWS];
};

#define PCH_WORK (*(struct pch_work *)(void *)ACCU_SCRATCH(cop1_zero_live))
#define PCH_PACKET (*(struct pch_packet *)(void *)ACCU_SCRATCH(probe_packet))
extern const uint32_t pch_image[], pch_end[], pch_entry[], pch_pairs[], pch_close[], pch_gate[], pch_open[], pch_ops[];
typedef void pch_runner(struct pch_trace *, uint32_t, uint32_t, unsigned);

_Static_assert(offsetof(struct pch_trace, anchor_open) == PRR_ANCHOR_OPEN &&
               offsetof(struct pch_trace, anchor_close) == PRR_ANCHOR_CLOSE &&
               offsetof(struct pch_trace, open) == PRR_OPEN && offsetof(struct pch_trace, value) == PCH_VALUES &&
               offsetof(struct pch_trace, used) == PCH_USES && offsetof(struct pch_trace, done) == PCH_DONE &&
               sizeof(struct pch_trace) == PCH_TRACE_BYTES && sizeof PCH_WORK <= ACCU_cop1_zero_live_BYTES &&
               sizeof(struct pch_row) == 148 && offsetof(struct pch_packet, rows) == 72 &&
               sizeof PCH_PACKET <= ACCU_probe_packet_BYTES, "PCH1 register ledger and packet layout");

PCH_TEXT static struct pch_row pch_visit(unsigned index)
{
    struct pch_row row = {.phase = index / PCH_CELLS};
    const unsigned cell = index % PCH_CELLS;
    if (cell) {
        row.route = (cell - 1) % PCH_ROUTES;
        row.count = 1 + (cell - 1) / PCH_ROUTES % PCH_WORDS;
        row.early = (cell - 1) / (PCH_ROUTES * PCH_WORDS);
    }
    return row;
}

PCH_TEXT static void pch_install(const struct pch_row *row, size_t bytes)
{
    uint32_t image[PRR_CODE_BYTES / sizeof(uint32_t)];
    memcpy(image, pch_image, bytes);
    /* Both branch paths reach the same opening triplet. Skipping its
       runway NOP and adding one two-clock gap iteration gives +1 CPU
       clock relative to the settled PIF RAM close. */
    const size_t gate = pch_gate - pch_image;
    if (row->phase & 1)
        image[gate] = (image[gate] & 0xffff0000u) | (uint16_t)(pch_open - pch_gate - 1);
    uint32_t *slot = image + (pch_pairs - pch_image);
    const unsigned extra_after = row->early ? 1 : row->count;
    for (unsigned pair = 0; pair < PCH_WORDS; ++pair) {
        if (pair == extra_after)
            *slot++ = pch_ops[4 * PCH_WORDS];
        const unsigned address = row->route == PCH_ALTERNATE ? pair & 1 : 0;
        const unsigned op = pair < row->count ? address : 2;
        *slot++ = pch_ops[4 * pair + op];
        *slot++ = pch_ops[4 * pair + 3];
    }
    if (extra_after == PCH_WORDS)
        *slot = pch_ops[4 * PCH_WORDS];
    accu_install_code(ACCU_SCRATCH(si_stream_code), image, bytes);
}

PCH_TEXT static unsigned pch_check(const struct pch_packet *p, const struct pch_row *row)
{
    const struct pch_trace *const t = &row->trace;
    if (!prr_idle(t->pre_status, t->pre_mi))
        return PRR_SETUP;
    unsigned flags = 0;
    if (!prr_idle(t->post_status, t->post_mi) || t->pre_mi != p->mi_before || t->post_mi != p->mi_before ||
        (((p->status_before ^ t->pre_status) | (p->status_before ^ t->post_status)) & PRR_SI_ERROR))
        flags |= PRR_STATE;
    if (((p->ri ^ row->ri_before) | (p->ri ^ row->ri_after)) & ~PRR_RI_BANK)
        flags |= PRR_REFRESH;
    if (t->done != 1 || t->anchor_open[2] - t->quiet < PRR_QUIET ||
        t->anchor_open[2] - t->quiet > PRR_QUIET + 12 ||
        !prr_taps(t->anchor_open) || !prr_taps(t->anchor_close) || !prr_taps(t->open) || !prr_taps(t->close) ||
        prr_clocks(t->anchor_open, 2, t->anchor_close, 0) < PRR_PIF_MIN ||
        t->anchor_close[0] - t->anchor_open[2] > 4096 ||
        t->close[0] - t->open[2] > 8192 || t->post_count - t->close[2] > 512 ||
        prr_clocks(t->anchor_close, 0, t->open, 2) != 2 * PRR_BASE_GAP + (int)row->phase ||
        prr_clocks(p->rows[0].trace.anchor_close, 0, t->anchor_close, 0) % PRR_PIF_CLOCKS ||
        !prr_clear_of_line(&row->edge, t->anchor_open) || !prr_clear_of_line(&row->edge, t->anchor_close) ||
        !prr_clear_of_line(&row->edge, t->open) || !prr_clear_of_line(&row->edge, t->close))
        flags |= PRR_STAMPS;
    if (t->anchor_value != p->ram_before)
        flags |= PRR_VALUE;
    for (unsigned i = 0; i < PCH_WORDS; ++i)
        if (t->value[i] || t->used[i])
            flags |= PRR_VALUE;
    return flags;
}

PCH_TEXT static int pch_tail(const struct pch_row *row)
{
    return 2 * (PCH_WORDS - row->count) + (!row->early || row->count == 1);
}

PCH_TEXT static int pch_expected_clocks(const struct pch_row *row)
{
    if (!row->count)
        return 10;
    /* The first response is on the same reference edge at all six
       openings. The packed outer span gains 352 clocks per LW/use.
       Moving the ALU inside the chain shifts the second response by
       six clocks and leaves subsequent response increments intact. */
    const int response = 360 - row->phase + 354 * (row->count - 1) + 6 * (row->early && row->count > 1);
    return response + pch_tail(row);
}

PCH_TEXT static struct pch_row *pch_at(struct pch_packet *p, unsigned index)
{
    return &p->rows[p->profile == ACCU_RECIPROCAL_REVERSE ? p->expected - 1 - index : index];
}

PCH_TEXT static void pch_grade(struct pch_packet *p)
{
    for (unsigned index = 0; index < p->count; ++index) {
        struct pch_row *const row = pch_at(p, index);
        const struct pch_trace *const t = &row->trace;
        const int measured = prr_clocks(t->open, 2, t->close, 0);
        const int expected = pch_expected_clocks(row);
        bool ok = accu_timing_in_range(measured, expected, expected);
        if (row->count) {
            const struct pch_row *const prior = pch_at(p, row->count > 1 ? index - PCH_ROUTES
                                                                      : row->phase * PCH_CELLS);
            const int previous = prr_clocks(prior->trace.open, 2, prior->trace.close, 0);
            const int step = expected - pch_expected_clocks(prior);
            ok &= accu_timing_in_range(measured - previous, step, step);

            const int absolute_close = prr_clocks(t->anchor_close, 0, t->close, 0);
            const int absolute_expected = 2 * PRR_BASE_GAP + row->phase + expected;
            const int phase = (absolute_close - pch_tail(row)) % PRR_PIF_CLOCKS;
            const int wanted = (absolute_expected - pch_tail(row)) % PRR_PIF_CLOCKS;
            ok &= accu_timing_in_range(phase, wanted, wanted);
        }
        if (!ok) {
            row->flags |= PRR_TIMING;
            p->flags |= PRR_TIMING;
        }
    }
}

PCH_TEXT static void pch_capture(struct accu_result *result)
{
    struct pch_packet *const p = &PCH_PACKET;
    if (result->kind == ACCU_FAULT)
        p->flags |= PRR_SETUP;
    p->elapsed = C0_COUNT() - p->elapsed;
    accu_probe_capture(PCH_ID, p, offsetof(struct pch_packet, rows) + p->count * sizeof *p->rows);
}

PCH_TEXT static void pch_test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    struct pch_packet *const p = &PCH_PACKET;
    const size_t bytes = sizeof(uint32_t) * (pch_end - pch_image);
    const unsigned profile = accu_test_argument();
    const volatile uint32_t *const status = (void *)PRR_STATUS;
    const volatile uint32_t *const mi = (void *)PRR_MI_INTR;
    const volatile uint32_t *const ram = (void *)PRR_PIF_RAM;
    const volatile uint32_t *const ri = (void *)PRR_RI;
    memset(p, 0, offsetof(struct pch_packet, rows));
    p->magic = PCH_MAGIC;
    p->version = 1;
    p->profile = profile;
    p->expected = PCH_ROWS;
    p->stride = sizeof *p->rows;
    p->code = PRR_CODE;
    p->first_pc = PRR_CODE + 4 * (pch_pairs - pch_image);
    p->close_pc = PRR_CODE + 4 * (pch_close - pch_image);
    p->elapsed = C0_COUNT();
    accu_after_cleanup(pch_capture);
    accu_probe_save_video();
    accu_on_cleanup(accu_probe_restore_video);
    if (bytes > PRR_CODE_BYTES || !accu_probe_quiet_ntsc_video() ||
        !accu_vi_start_scanout(0x13016, 0, 0x03ff0000)) {
        p->flags = PRR_SETUP;
        goto finish;
    }
    p->ri = *ri;
    p->status_before = *status;
    p->mi_before = *mi;
    if (!prr_idle(p->status_before, p->mi_before) || !(p->ri & PRR_RI_ENABLE)) {
        p->flags = PRR_SETUP;
        goto finish;
    }
    p->ram_before = *ram;

    pch_runner *const run = (void *)(PRR_CODE + 4 * (pch_entry - pch_image));
    const bool reverse = profile == ACCU_RECIPROCAL_REVERSE;
    for (unsigned i = 0; i < p->expected; ++i) {
        struct pch_row *const row = &p->rows[p->count++];
        *row = pch_visit(reverse ? p->expected - 1 - i : i);
        PCH_WORK.trace = (struct pch_trace){0};
        for (unsigned word = 0; word < 4; ++word) {
            PCH_WORK.lower[word] = PCH_GUARD_A ^ word;
            PCH_WORK.upper[word] = PCH_GUARD_B ^ word;
        }
        pch_install(row, bytes);
        if (!prr_wait_line(&row->edge)) {
            p->flags |= PRR_SETUP;
            goto finish;
        }
        const uint32_t address = row->route == PCH_LAST ? PRR_ROM_LAST : PRR_ROM_FIRST;
        row->ri_before = *ri;
        run(&PCH_WORK.trace, address, PRR_ROM_LAST,
            PRR_BASE_GAP + row->phase / 2 - PRR_GAP_OVERHEAD - !(row->phase & 1));
        row->ri_after = *ri;
        row->trace = PCH_WORK.trace;
        row->flags = pch_check(p, row);
        for (unsigned word = 0; word < 4; ++word)
            if (PCH_WORK.lower[word] != (PCH_GUARD_A ^ word) || PCH_WORK.upper[word] != (PCH_GUARD_B ^ word))
                row->flags |= PRR_VALUE;
        p->flags |= row->flags;
        if (p->flags & (PRR_SETUP | PRR_STATE | PRR_REFRESH))
            goto finish;
    }
    p->ram_after = *ram;
    p->status_after = *status;
    p->mi_after = *mi;
    if (!prr_idle(p->status_after, p->mi_after) || p->mi_before != p->mi_after ||
        ((p->status_before ^ p->status_after) & PRR_SI_ERROR))
        p->flags |= PRR_STATE;
    if (p->ram_after != p->ram_before)
        p->flags |= PRR_VALUE;
finish:
    if (!(p->flags & ~PRR_VALUE))
        pch_grade(p);
    accu_exact_scored(result, p->flags, PRR_TIMING);
}

ACCU_TEST_TABLE(accu_pif_word_chain_tests) = {
    {PCH_ID, "si.pif-locked-word-chain (CPU clocks)", pch_test,
     .flags = ACCU_TEST_QUIET, .meta = &accu_meta_reciprocal_scope},
    {0},
};
