/* Observe RAM publication separately from the dependent LW return.
   All visits reuse SMD1's tagged Game Pak page, primed destination
   and fixed one-shot sampler. Only the terminal length, launch
   residue and observer change. */
enum {
    PSR_ID = 4138, PSR_MAGIC = 0x50535231, /* PSR1 */
    PSR_REVERSE = 16, PSR_FIRST = -9, PSR_LAST = 38,
    PSR_CAUSE_FIRST = 16, PSR_CAUSE_LAST = 56, PSR_OTHER_TAG = 0x6b38c1e5,
    PSR_BAD_WORD = 64, PSR_BAD_RAM = 128, PSR_BAD_VI = 256, PSR_BAD_CAUSE = 512,
};
enum { PSR_HEAD, PSR_TAIL, PSR_PRIME, PSR_OTHER, PSR_VI, PSR_DRY, PSR_CAUSE };
static const uint8_t psr_residues[] = {0, 2};
/* Cuts and close offsets are CPU clocks from the predicted terminal
   boundary. The close floor is separate from word visibility and from
   the Cause edge sampled in a visit without a bus read. */
static const struct psr_geometry {
    uint8_t bytes;
    uint8_t close[LEN(psr_residues)], cause[LEN(psr_residues)];
} psr_cases[] = {
    {  8, {47, 47}, {25, 24}},
    { 16, {47, 47}, {26, 26}},
    { 24, {47, 47}, {28, 27}},
    { 32, {47, 47}, {29, 29}},
    { 40, {47, 47}, {31, 30}},
    { 48, {49, 48}, {32, 32}},
    { 56, {50, 50}, {34, 33}},
    { 64, {52, 51}, {35, 35}},
    {128, {64, 63}, {47, 47}},
};
static const struct psr_arm { uint8_t port; bool active; } psr_arms[] = {
    {PSR_HEAD, true}, {PSR_TAIL, true}, {PSR_PRIME, true}, {PSR_OTHER, true},
    {PSR_VI, true}, {PSR_DRY, true}, {PSR_PRIME, false}, {PSR_OTHER, false}, {PSR_VI, false},
};
enum { PSR_CELLS = PSR_LAST - PSR_FIRST + 1, PSR_CAUSE_CELLS = PSR_CAUSE_LAST - PSR_CAUSE_FIRST + 1,
       PSR_VISITS = PSR_CELLS * LEN(psr_arms) + PSR_CAUSE_CELLS };

enum { PSR_BEFORE, PSR_AT, PSR_AFTER, PSR_PRE_VI, PSR_IDLE, PSR_CAUSE_PRE, PSR_CAUSE_AT };
static const struct psr_compact { struct psr_arm arm; uint8_t position; } psr_compact[] = {
    {{PSR_HEAD, true}, PSR_BEFORE}, {{PSR_HEAD, true}, PSR_AT},
    {{PSR_TAIL, true}, PSR_BEFORE}, {{PSR_TAIL, true}, PSR_AT},
    {{PSR_PRIME, true}, PSR_AT}, {{PSR_PRIME, true}, PSR_AFTER},
    {{PSR_OTHER, true}, PSR_BEFORE}, {{PSR_OTHER, true}, PSR_AT},
    {{PSR_VI, true}, PSR_PRE_VI}, {{PSR_VI, true}, PSR_AT}, {{PSR_VI, false}, PSR_AT},
    {{PSR_PRIME, true}, PSR_IDLE}, {{PSR_PRIME, false}, PSR_IDLE},
    {{PSR_OTHER, true}, PSR_IDLE}, {{PSR_OTHER, false}, PSR_IDLE},
    {{PSR_DRY, true}, PSR_AT}, {{PSR_CAUSE, true}, PSR_CAUSE_PRE}, {{PSR_CAUSE, true}, PSR_CAUSE_AT},
};
_Static_assert(PSR_VISITS * LEN(psr_residues) <= SMD_ROWS &&
               LEN(psr_compact) * LEN(psr_residues) * LEN(psr_cases) <= SMD_ROWS,
               "PSR1 expanded and compact schedules fit the SMD1 packet");

static unsigned psr_center(unsigned bytes)
{
    /* SMD1's three lengths give the serial fill slope on this ROM page
       and PI Domain 1 configuration (N64 Programming Manual §27.1). */
    return 268 + (bytes / 8 - 1) * 138;
}

static unsigned psr_cut(unsigned phase)
{
    return phase == 0;
}

static unsigned psr_grade_row(const struct smd_packet *p, const struct pds_row *row, uint32_t tail)
{
    static const uint8_t ram_idle[] = {36, 36, 35};
    static const uint8_t vi_stretch[][9] = {{3, 3, 3, 3, 3, 5, 3, 3, 2}, {3, 3, 3, 3, 4, 4, 3, 1, 1}};
    const struct pbp_row *const r = &row->base;
    const struct psr_geometry *const work = &psr_cases[r->visit];
    const unsigned port = r->observer, response = pds_read_response(row);
    const uint32_t value = r->clock.base.base.tapped;
    const unsigned phase = row->launch_residue / 2;
    const unsigned read_phase = (pds_read_phase(row, p->started) + p->origin) % 3;
    const int offset = (int)pds2_opening(row) - (int)psr_center(work->bytes);
    if (port == PSR_DRY)
        return value == 0 && response == 3 ? 0 : BAD_PHASE;
    if (port == PSR_CAUSE)
        return response == 4 && !!(value & IP2) == (offset >= work->cause[phase]) ? 0 : PSR_BAD_CAUSE;
    if (port == PSR_VI) {
        const unsigned stretch = row->active && offset >= -4 && offset <= 4 ? vi_stretch[phase][offset + 4] : 0;
        return value == p->vi_value && response == pds_pi_clocks[read_phase] + stretch ? 0 : PSR_BAD_VI;
    }

    const bool visible = row->active && offset >= (int)psr_cut(phase);
    uint32_t expected = port == PSR_OTHER ? PSR_OTHER_TAG : SENTINEL_WORD;
    if (visible && port <= PSR_TAIL)
        expected = port == PSR_HEAD ? p->ref_first : tail;
    const int idle = ram_idle[read_phase];
    const int held = (int)work->close[phase] - offset;
    const unsigned duration = visible && held > idle ? held : idle;
    return (value != expected ? PSR_BAD_WORD : 0) | (response != duration ? PSR_BAD_RAM : 0);
}

static unsigned psr_address(unsigned port, unsigned bytes)
{
    switch (port) {
        case PSR_HEAD: return PBP_DEST | 0xa0000000u;
        case PSR_TAIL: return (PBP_DEST + bytes - 4) | 0xa0000000u;
        case PSR_PRIME: return PBP_PRIME | 0xa0000000u;
        case PSR_OTHER: return PhysicalAddr(DEST) | 0xa0000000u;
        case PSR_VI: return (uintptr_t)&vi[3];
        default: return 0;
    }
}

static bool psr_visit(struct smd_packet *p, unsigned group, unsigned residue, unsigned opening,
                      unsigned port, bool active, unsigned irq_age, uint32_t hash)
{
    const unsigned bytes = psr_cases[group].bytes;
    struct pds_row *const row = &p->rows[p->header.complete++];
    *row = (struct pds_row){.base = {.visit = group, .bytes = bytes, .age = pbp_ages[0], .observer = port},
                            .pad = opening - 13, .active = active, .launch_residue = residue};
    const unsigned instruction = port == PSR_DRY ? PDS_DRY : port == PSR_CAUSE ? PDS_CAUSE : PDS_MI;
    row->base.flags = smd_visit_phase(p, row, instruction, psr_address(port, bytes), psr_address(PSR_OTHER, 0),
                                      residue, irq_age, hash);
    if (row->base.clock.cause_close != PSR_OTHER_TAG)
        row->base.flags |= BAD_SETUP;
    p->header.flags |= row->base.flags;
    return !(row->base.flags & (BAD_SETUP | BAD_IRQ | BAD_ACK));
}

static int psr_compact_offset(const struct psr_geometry *work, unsigned phase, unsigned position)
{
    const int cut = psr_cut(phase);
    switch (position) {
        case PSR_BEFORE: return cut - 1;
        case PSR_AT: return cut;
        case PSR_AFTER: return work->close[phase] - 37; /* Last clock above both same-page idle times. */
        case PSR_PRE_VI: return -4;
        case PSR_IDLE: return work->close[phase] - 33;
        case PSR_CAUSE_PRE: return work->cause[phase] - 1;
        default: return work->cause[phase];
    }
}

static void psr_run(struct smd_packet *p, unsigned group, bool compact, bool reverse)
{
    const struct psr_geometry *const work = &psr_cases[group];
    const unsigned bytes = work->bytes;
    const int center = psr_center(bytes);
    const unsigned irq_age = (center - 116) / 2;
    const uint32_t hash = pds2_reference(bytes);
    const unsigned first = p->header.complete;
    const unsigned per_phase = compact ? LEN(psr_compact) : PSR_VISITS;
    const unsigned count = per_phase * LEN(psr_residues);
    p->header.expected += count;
    for (unsigned i = 0; i < count; ++i) {
        const unsigned index = reverse ? count - 1 - i : i;
        const unsigned phase = index / per_phase, visit = index % per_phase;
        struct psr_arm arm;
        int offset;
        if (compact) {
            arm = psr_compact[visit].arm;
            offset = psr_compact_offset(work, phase, psr_compact[visit].position);
        } else if (visit >= PSR_CELLS * LEN(psr_arms)) {
            arm = (struct psr_arm){PSR_CAUSE, true};
            offset = PSR_CAUSE_FIRST + visit - PSR_CELLS * LEN(psr_arms);
        } else {
            arm = psr_arms[visit % LEN(psr_arms)];
            offset = PSR_FIRST + (int)(visit / LEN(psr_arms));
        }
        if (!psr_visit(p, group, psr_residues[phase], center + offset, arm.port, arm.active, irq_age, hash))
            return;
    }

    /* Require a common refresh window for the two launch residues and
       each matched observer, with the parked visits included. */
    int32_t lo = 0, hi = INT32_MAX;
    const uint32_t ri_state = p->rows[first].base.clock.base.base.ri_before;
    for (unsigned i = first; i < p->header.complete; ++i) {
        const struct pbp_row *const r = &p->rows[i].base;
        const struct band age = pbp_opening(r);
        if (age.lo > lo)
            lo = age.lo;
        if (age.hi < hi)
            hi = age.hi;
        if (r->clock.base.base.ri_before != ri_state)
            p->header.flags |= BAD_PHASE;
    }
    if (lo > hi)
        p->header.flags |= BAD_PHASE;
    if (p->header.flags & BAD_PHASE)
        return;

    const uint32_t tail = pbp_reference[bytes / 4 - 1];
    for (unsigned i = first; i < p->header.complete; ++i) {
        struct pds_row *const row = &p->rows[i];
        row->base.flags |= psr_grade_row(p, row, tail);
        p->header.flags |= row->base.flags;
    }
}

static void psr_capture(struct accu_result *result)
{
    (void)result;
    struct smd_packet *const p = &SMD_PACKET;
    p->header.elapsed = TICKS_READ() - p->started;
    accu_probe_capture(PSR_ID, p, offsetof(struct smd_packet, rows) + p->header.complete * sizeof(*p->rows));
}

static void psr_test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    if (!accu_probe_claim_sp_video(result))
        return;

    struct smd_packet *const p = &SMD_PACKET;
    const unsigned profile = accu_test_argument();
    const bool reverse = (profile & PSR_REVERSE) != 0;
    const unsigned selection = profile - (reverse ? PSR_REVERSE : 0);
    const bool ready = smd_setup(p, profile, PSR_MAGIC);
    accu_after_cleanup(psr_capture);
    if (!ready || selection > LEN(psr_cases) || pds_ref_end - pds_dispatch > (PDS_CODE_LIMIT - PCS_CODE_BYTES) / 4) {
        p->header.flags |= BAD_SETUP;
    } else {
        /* The second RAM observer lives in base RAM, away from the PI
           destination in expansion RAM. Seed it outside the worker. */
        data_cache_hit_writeback_invalidate(DEST, 16);
        volatile uint32_t *const other = (void *)(uintptr_t)psr_address(PSR_OTHER, 0);
        *other = PSR_OTHER_TAG;
        dma_barrier();
        if (selection) {
            psr_run(p, selection - 1, false, reverse);
        } else {
            for (unsigned i = 0; i < LEN(psr_cases); ++i)
                psr_run(p, reverse ? LEN(psr_cases) - 1 - i : i, true, reverse);
        }
        if (*other != PSR_OTHER_TAG)
            p->header.flags |= BAD_DATA;
        pbd_final_checks(&p->header);
    }
    if (p->header.complete != p->header.expected)
        p->header.flags |= BAD_SETUP;
    accu_exact(result, p->header.flags, 0);
}

static const struct accu_parameter_range psr_ranges[] = {
    {1, 9, 1, "8 to 64 bytes in octbyte steps, then the 128-byte control"},
    {0x10, 0x10, 1, "Compact schedule in reverse order"},
    {0x11, 0x19, 1, "Reverse visits for the same nine transfer lengths"},
};
static const struct accu_parameters psr_parameters = {
    .ranges = psr_ranges, .range_count = LEN(psr_ranges),
};
const struct accu_test_meta accu_meta_4138 = {.parameters = &psr_parameters};
