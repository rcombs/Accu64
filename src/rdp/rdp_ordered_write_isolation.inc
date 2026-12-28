/* Keep the mapped NOP fixed. The optional stores edit only a disjoint
 * word or set FREEZE. A register sham occupies each omitted store slot. */
enum {
    DRO_ISO_MAGIC = 0x44524f33, /* DRO3 */
    DRO_ALT_OFFSET = 0x800 + DRO_STORE_OFFSET, DRO_EDIT_SHIFT = 2,
    DRO_ISO_SHORT = 3, DRO_ISO_PAGE_BYTES = 0x800,
};
static const uint16_t dro_iso_routes[] = {
    DRO_NO_EDIT, 0, DRO_ALT_EDIT, DRO_SHIFT_EDIT, DRO_ALT_EDIT | DRO_SHIFT_EDIT,
};
enum { DRO_ISO_EDITS = DRO_ISO_SHORT + sizeof dro_iso_routes / sizeof *dro_iso_routes,
       DRO_ISO_PAIRED = 4 * DRO_ISO_EDITS, DRO_ISO_CASES = DRO_ISO_PAIRED + DRO_ISO_EDITS,
       DRO_ISO_PASS = 2 * DRO_ISO_CASES, DRO_ISO_ROWS = 2 * DRO_ISO_PASS };

struct dro_iso_row {
    struct dro_row cpu;
    uint32_t alt_before[3], alt_after[3];
    uint32_t command_guard_before, command_guard_after, initial_status;
};
struct dro_iso_report {
    uint32_t magic, version, count, expected, stride, flags;
    uint32_t command, code, start_pc, edit_pc, freeze_pc, read_pc, scratch, alternate, shift;
    struct dro_iso_row row[];
};
#define DRO_ISO_REPORT (*(struct dro_iso_report *)ACCU_SCRATCH(probe_packet))
#define DRO_ALT_SCRATCH (SOURCE + DRO_ALT_OFFSET / 4)

_Static_assert(sizeof(struct dro_iso_row) == 340 && sizeof(struct dro_iso_report) == 60 &&
               sizeof(struct dro_iso_report) + DRO_ISO_ROWS * sizeof(struct dro_iso_row) <= ACCU_probe_packet_BYTES &&
               RFC_WORD_PHYS / 0x100000 == (RFC_WORD_PHYS + DRO_ALT_OFFSET + 4) / 0x100000 &&
               RFC_WORD_PHYS + DRO_ALT_OFFSET + 4 <
                   (ACCU_SCRATCH_BASE & 0x1fffffffu) + ACCU_PROBE_PACKET_OFFSET,
               "DRO3 alternate page is in fixture scratch and in the same 1 MiB bank interval");

static void dro_iso_read(uint32_t words[3])
{
    for (unsigned i = 0; i < 3; ++i)
        words[i] = (DRO_ALT_SCRATCH - 1)[i];
}

static void dro_iso_install(const struct dro_row *r, size_t bytes)
{
    uint32_t image[RFC_CODE_BYTES / 4];
    const unsigned route = r->trial.route;
    dro_image(image, route, r->gap, bytes);
    uint32_t *const edit = image + (rfc_rewrite - rfc_cpu) - r->gap;
    uint32_t *const freeze = image + (rfc_freeze - rfc_cpu) - r->gap;
    if (route & DRO_ALT_EDIT)
        *edit = (*edit & 0xffff0000u) | DRO_ALT_OFFSET;
    if (route & DRO_SHIFT_EDIT) {
        edit[DRO_EDIT_SHIFT] = *edit;
        *edit = 0;
    }
    if (route & DRO_NO_EDIT)
        *edit = 0;
    if (route & DRO_NO_FREEZE)
        *freeze = 0;
    accu_install_code((void *)(uintptr_t)RFC_CODE, image, bytes);
}

static bool dro_iso_prepare(struct dro_iso_row *isolation)
{
    struct dro_row *const r = &isolation->cpu;
    struct row *const q = &r->trial;
    if (!dro_prepare(r))
        return false;
    data_cache_hit_writeback_invalidate((void *)(0x80000000u | RFC_WORD_PHYS), DRO_ISO_PAGE_BYTES);
    data_cache_hit_writeback_invalidate((void *)(0x80000000u | (RFC_WORD_PHYS + DRO_ALT_OFFSET - 16)), 32);
    /* The previously drained primer and every command in the containment
       page are NOPs during the visit. Preserve guards in harmless low words. */
    for (unsigned i = 0; i < DRO_ISO_PAGE_BYTES / 4; ++i)
        SOURCE[i] = 0;
    SOURCE[3] = ~GUARD;
    DRO_SCRATCH[-1] = GUARD;
    DRO_SCRATCH[1] = ~GUARD;
    DRO_ALT_SCRATCH[-1] = GUARD;
    DRO_ALT_SCRATCH[0] = 0;
    DRO_ALT_SCRATCH[1] = ~GUARD;
    sync_bus();
    for (unsigned i = 0; i < 4; ++i)
        q->entry[i] = (SOURCE - 1)[i];
    isolation->command_guard_before = SOURCE[3];
    dro_scratch_read(r->scratch_before);
    dro_iso_read(isolation->alt_before);
    return true;
}

static bool dro_iso_open(struct dro_iso_row *isolation)
{
    /* An initial FREEZE makes the timed store/sham pair safe in both
       arms. Independently preserve the original initially idle offer. */
    const bool pre_frozen = isolation->cpu.trial.route & DRO_PRE_FROZEN;
    dpc[DPC_STATUS] = pre_frozen ? 8 : 4;
    sync_bus();
    isolation->initial_status = dpc[DPC_STATUS];
    return (isolation->initial_status & (DPC_BUSY | 7)) == (pre_frozen ? FREEZE : 0);
}

static unsigned dro_iso_finish(struct dro_iso_row *isolation, unsigned phase)
{
    struct dro_row *const r = &isolation->cpu;
    struct row *const q = &r->trial;
    const unsigned route = q->route;
    const uint32_t end = RFC_WORD_PHYS + (route & DRO_EMPTY ? 0 : 8);
    const bool drained = finish_range(q, RFC_WORD_PHYS, end);
    if (!drained) {
        dpc[DPC_STATUS] = 0x20; /* Flush the owned range after recording an escaped cursor. */
        sync_bus();
    }
    dro_scratch_read(r->scratch_after);
    dro_iso_read(isolation->alt_after);
    isolation->command_guard_after = SOURCE[3];
    unsigned flags = dro_check(r, RFC_WORD_PHYS, end, drained, phase);
    if (isolation->alt_before[0] != GUARD || isolation->alt_before[1] ||
        isolation->alt_before[2] != ~GUARD || isolation->alt_after[0] != GUARD ||
        isolation->alt_after[1] != ((route & DRO_ALT_EDIT) ? DRO_NOP_DATA : 0u) ||
        isolation->alt_after[2] != ~GUARD ||
        isolation->command_guard_before != ~GUARD || isolation->command_guard_after != ~GUARD)
        flags |= BAD_SOURCE;
    if (q->w.early.open - q->w.stamp[3] != 2 + r->gap / 2)
        flags |= BAD_CLOCK;
    return flags;
}

static unsigned dro_iso_visit(struct dro_iso_row *r, size_t bytes)
{
    if (!dro_iso_prepare(r))
        return BAD_SETUP;
    dro_iso_install(&r->cpu, bytes);
    struct row *const q = &r->cpu.trial;
    const unsigned phase = (q->phase + r->cpu.gap) % PHASES;
    if (!dro_iso_open(r) || !measure(q, DRO_NOP_DATA, phase))
        return BAD_SETUP;
    return dro_iso_finish(r, phase);
}

static void dro_iso_score(struct accu_result *result, const struct dro_iso_report *p)
{
    for (unsigned i = 0; i < p->count; ++i) {
        const struct dro_row *const r = &p->row[i].cpu;
        const struct row *const q = &r->trial;
        const unsigned route = q->route;
        if (route & DRO_NO_FREEZE) {
            /* The empty sham follows the pre-frozen paired body in
               forward order. Compare at the same gap, edit and BANK. */
            const unsigned cell = q->pass ? DRO_ISO_ROWS - 1 - i : i;
            const unsigned edit = cell % DRO_ISO_CASES - DRO_ISO_PAIRED;
            const unsigned distance = 2 * DRO_ISO_EDITS - 1 - edit;
            const struct work *const other = &p->row[q->pass ? i + distance : i - distance].cpu.trial.w;
            const int sham = (int)(q->w.early.current_close - q->w.stamp[3]);
            const int posted = (int)(other->early.current_close - other->stamp[3]);
            const int expected = r->gap && (route & DRO_NO_EDIT) ? 0 : 5;
            accu_timing_check(result, posted - sham, expected, expected);
            continue;
        }
        if (route & DRO_EMPTY)
            continue;
        const struct work *const other = &p->row[q->pass ? i - 1 : i + 1].cpu.trial.w;
        const int real = (int)(q->w.early.current_close - q->w.stamp[3]);
        const int empty = (int)(other->early.current_close - other->stamp[3]);
        const int empty_expected = route & DRO_NO_EDIT ? (r->gap ? 30 : 25) : 37;
        const int delta_expected = route & DRO_NO_EDIT ? (r->gap ? 0 : 2) :
            (route & DRO_SHIFT_EDIT ? (route & DRO_ALT_EDIT ? 7 : 3) : (route & DRO_ALT_EDIT ? 12 : 9));
        accu_timing_check(result, empty, empty_expected, empty_expected);
        accu_timing_check(result, real - empty, delta_expected, delta_expected);
    }
}

static void dro_ordered_write_isolation(struct accu_result *result)
{
    if (!accu_probe_claim_rdp_video(result))
        return;
    accu_on_cleanup(restore);
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    struct dro_iso_report *const p = &DRO_ISO_REPORT;
    *p = (struct dro_iso_report){.magic = DRO_ISO_MAGIC, .version = 4, .expected = DRO_ISO_ROWS,
        .stride = sizeof(struct dro_iso_row), .command = RFC_WORD_PHYS, .code = RFC_CODE,
        .start_pc = RFC_CODE + 4 * (rfc_start - rfc_cpu),
        .edit_pc = RFC_CODE + 4 * (rfc_rewrite - rfc_cpu),
        .freeze_pc = RFC_CODE + 4 * (rfc_freeze - rfc_cpu),
        .read_pc = RFC_CODE + 4 * (rfc_current - rfc_cpu) + 4,
        .scratch = RFC_WORD_PHYS + DRO_STORE_OFFSET, .alternate = RFC_WORD_PHYS + DRO_ALT_OFFSET,
        .shift = DRO_EDIT_SHIFT};
    const size_t bytes = 4 * (rfc_cpu_end - rfc_cpu);
    if (!accu_probe_quiet_ntsc_video() || bytes > RFC_CODE_BYTES) {
        p->flags = BAD_SETUP;
        goto publish;
    }
    for (unsigned i = 0; i < DRO_ISO_ROWS; ++i) {
        const bool reverse = i >= DRO_ISO_PASS;
        const unsigned cell = reverse ? DRO_ISO_ROWS - 1 - i : i;
        const unsigned arm = cell % DRO_ISO_CASES;
        const bool sham_freeze = arm >= DRO_ISO_PAIRED;
        const unsigned edit = sham_freeze ? arm - DRO_ISO_PAIRED : arm / 2 % DRO_ISO_EDITS;
        const bool long_gap = edit >= DRO_ISO_SHORT;
        const unsigned route = DRO_RI | DRO_DISJOINT | DRO_SAFE_NOP | (sham_freeze || (arm & 1) ? DRO_EMPTY : 0) |
                               dro_iso_routes[long_gap ? edit - DRO_ISO_SHORT : edit] |
                               (arm >= 2 * DRO_ISO_EDITS ? DRO_PRE_FROZEN : 0) |
                               (sham_freeze ? DRO_NO_FREEZE : 0);
        struct dro_iso_row *const r = &p->row[p->count++];
        *r = (struct dro_iso_row){.cpu = {.gap = long_gap ? 32 : 0,
             .trial = {.pass = reverse, .phase = 0, .bank = cell / DRO_ISO_CASES, .route = route}}};
        r->cpu.trial.flags = dro_iso_visit(r, bytes);
        p->flags |= r->cpu.trial.flags;
        if (p->flags & (BAD_SETUP | BAD_DRAIN))
            break;
    }
publish:
    if (p->count != p->expected)
        p->flags |= BAD_SETUP;
    accu_exact(result, p->flags, 0);
    if (!p->flags)
        dro_iso_score(result, p);
    accu_probe_capture(DRO_ID, p, sizeof(*p) + p->count * sizeof(struct dro_iso_row));
}
