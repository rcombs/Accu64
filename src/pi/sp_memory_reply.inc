/* Compare an idle SP local-memory read with register traffic while only PI
   moves payload. All taps use the PDS worker and its fixed load PC. */
enum {
    SMD_ID = 4137, SMD_MAGIC = 0x534d4431, /* SMD1 */
    SMD_ROWS = 1120, SMD_DMEM_ADDR = 0xa4000180u, SMD_IMEM_ADDR = 0xa4001180u,
    SMD_DMEM_TAG = 0x93c14f2au, SMD_IMEM_TAG = 0x6a3e82d5u, SMD_V_INTR = 0x155,
    SMD_REPLY = 64, SMD_PROGRESS = 128, SMD_COMPLETION = 256,
};
enum { SMD_DRY, SMD_DMEM, SMD_IMEM, SMD_SP, SMD_VI, SMD_MI, SMD_FIRST, SMD_LAST, SMD_CAUSE };
static const struct smd_extent {
    uint16_t bytes, center;
    uint8_t ram_reply, first_cause;
    /* The centers are separated by the measured serial fill time.
       At center + 1 the independent RAM visits first return the tag. */
} smd_extents[] = {{8, 268, 46, 25}, {120, 2200, 61, 46}, {128, 2338, 63, 47}};
static const uint32_t smd_addresses[] = {
    [SMD_DMEM] = SMD_DMEM_ADDR, [SMD_IMEM] = SMD_IMEM_ADDR,
    [SMD_SP] = 0xa4040010u, [SMD_VI] = 0xa440000cu, [SMD_MI] = 0xa4300004u,
    [SMD_FIRST] = PBP_DEST | 0xa0000000u,
};
static volatile uint32_t *const smd_dmem = (void *)(uintptr_t)SMD_DMEM_ADDR;
static volatile uint32_t *const smd_imem = (void *)(uintptr_t)SMD_IMEM_ADDR;
struct smd_packet {
    struct pbd_header header;
    uint32_t load_pc, ref_hash, ref_first, mi_version; /* PDS calibration overlay. */
    uint32_t origin, sp_value, vi_value, last[LEN(smd_extents)], started;
    struct pds_row calibration[LEN(pds_reference_pads)];
    struct pds_row rows[SMD_ROWS];
};
#define SMD_PACKET (*(struct smd_packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof SMD_PACKET <= ACCU_probe_packet_BYTES &&
               offsetof(struct smd_packet, origin) == offsetof(struct pds_packet, rows),
               "SMD1 packet and PDS calibration overlay");

static unsigned smd_inspect(struct smd_packet *p, struct pds_row *row, unsigned phase, uint32_t hash)
{
    struct pbp_row *const r = &row->base;
    const struct pbd_clock *const c = &r->clock.base.base;
    if (!pbp_launch_valid_at_phase(r, phase) || !(c->ri_before & RI_ENABLE) ||
        c->tap_lo - r->clock.last_value > 1 || r->clock.cause_open - c->tap_hi > 1 ||
        pds2_opening(row) != row->pad + 13 || c->tap_hi - c->tap_lo > 128)
        r->flags |= BAD_PHASE;

    if (*sp != p->sp_value || vi[3] != p->vi_value || vi[0] || vi[9])
        r->flags |= BAD_SETUP;

    if (row->active) {
        if (!(c->cause & IP2) || c->raw.hi - c->issue_hi > 8192 ||
            (c->raw.lo && c->raw.hi - c->raw.lo > 24))
            r->flags |= BAD_IRQ;
        return pbp_finish_source(r, p->header.source, hash, false);
    }

    r->end_pi = pi[REG_STATUS];
    r->end_mi = *mi;
    r->end_dram = pi[REG_DRAM];
    r->end_cart = pi[REG_CART];
    r->ri_after = *ri;
    if ((r->end_pi & 15) || (r->end_mi & MI_PI) || (c->cause & IP2) ||
        r->end_dram != PBP_DEST || r->end_cart != p->header.source ||
        ((c->ri_before ^ r->ri_after) & ~RI_BANK))
        r->flags |= BAD_IRQ;
    const unsigned span = pbp_buffer_span(r->bytes);
    data_cache_hit_invalidate(pbp_buffer, span);
    for (unsigned i = 0; i < span / 4; ++i)
        r->guards += pbp_buffer[i] != SENTINEL_WORD;
    if (r->guards)
        r->flags |= BAD_DATA;
    return r->flags;
}

static unsigned smd_visit_phase(struct smd_packet *p, struct pds_row *row, unsigned instruction,
                                uint32_t address, uint32_t reference, unsigned residue,
                                unsigned irq_age, uint32_t hash)
{
    uint32_t now = TICKS_READ();
    while (now >= UINT32_MAX - 0x20000u)
        now = TICKS_READ();
    const unsigned phase = (2 * p->origin + residue + 6 - 2 * (now < p->header.elapsed)) % 6;
    struct pbp_row *const r = &row->base;
    if (reference)
        pds_install_ram_reference(instruction, row->active, phase, irq_age, reference);
    else
        pds_install(instruction, row->active, 0, phase, irq_age);
    if (!pbp_prepare_source(r, p->header.source))
        return BAD_SETUP;
    row->beam_before = vi[4];
    PBR_LIVE = (struct pbr_live){.base.base = {
        .base = {.length = r->bytes - 1, .prime = PBP_PRIME | 0xa0000000u,
                 .tap_age = row->pad, .tap_address = address}, .age = r->age}};
    ((void (*)(struct pbr_live *, void *))CODE)(&PBR_LIVE, CODE);
    r->clock = PBR_LIVE.base;
    row->beam_after = vi[4];
    row->completion_gate = irq_age;
    return smd_inspect(p, row, phase, hash);
}

static bool smd_setup(struct smd_packet *p, unsigned profile, uint32_t magic)
{
    struct pds_packet *const cal = &PDS_PACKET;
    if (!pbd_setup(&p->header, TICKS_READ(), profile, magic, 2, sizeof(struct pds_row), 0, 0) ||
        pds_end - pds_dispatch > (PDS_CODE_LIMIT - PCS_CODE_BYTES) / 4)
        return false;

    const uint32_t tagged = p->header.source;
    p->header.source = PBP_SOURCE;
    p->header.dest = PBP_DEST;
    p->header.primes[0] = PBP_PRIME;
    p->header.primes[1] = 0;
    p->header.poll = (uintptr_t)CODE + 4 * PDS_OFFSET(pds_cause);
    p->load_pc = (uintptr_t)CODE + 4 * PDS_OFFSET(pds_read);
    data_cache_hit_writeback_invalidate((void *)(PBP_PRIME | 0x80000000), 16);
    *(volatile uint32_t *)(PBP_PRIME | 0xa0000000) = SENTINEL_WORD;
    p->ref_hash = pds_reference();
    p->ref_first = pbp_reference[0];
    p->mi_version = *(volatile const uint32_t *)smd_addresses[SMD_MI];

    const unsigned origin = pds_calibrate(cal);
    memmove(p->calibration, cal->rows, sizeof p->calibration);
    p->origin = origin;
    p->started = p->header.elapsed;
    p->header.complete = 0;
    p->header.full = profile;
    p->header.source = tagged;
    if (origin == 3)
        return false;

    const unsigned first_halfword = (tagged - p->header.asset) / 2;
    for (unsigned i = 0; i < 128 / 4; ++i) {
        const unsigned index = first_halfword + 2 * i;
        pbp_reference[i] = (uint32_t)payload(index) << 16 | payload(index + 1);
    }
    p->ref_hash = pds2_reference(128);
    p->ref_first = pbp_reference[0];
    for (unsigned i = 0; i < LEN(smd_extents); ++i)
        p->last[i] = pbp_reference[smd_extents[i].bytes / 4 - 1];

    *smd_dmem = SMD_DMEM_TAG;
    *smd_imem = SMD_IMEM_TAG;
    vi[3] = SMD_V_INTR;
    dma_barrier();
    p->sp_value = *sp;
    p->vi_value = vi[3];
    return *smd_dmem == SMD_DMEM_TAG && *smd_imem == SMD_IMEM_TAG && p->vi_value == SMD_V_INTR &&
           p->ref_first != SENTINEL_WORD && p->last[0] != SENTINEL_WORD &&
           p->last[1] != SENTINEL_WORD && p->last[2] != SENTINEL_WORD;
}

static void smd_capture(struct accu_result *result)
{
    (void)result;
    struct smd_packet *const p = &SMD_PACKET;
    p->header.elapsed = TICKS_READ() - p->header.elapsed;
    accu_probe_capture(SMD_ID, p, offsetof(struct smd_packet, rows) + p->header.complete * sizeof(*p->rows));
}

static bool smd_arm(struct smd_packet *p, unsigned group, unsigned opening, unsigned port, bool active,
                    unsigned irq_age, uint32_t hash)
{
    if (p->header.complete >= SMD_ROWS) {
        p->header.flags |= BAD_SETUP;
        return false;
    }
    struct pds_row *const row = &p->rows[p->header.complete++];
    *row = (struct pds_row){.base = {.visit = group, .bytes = smd_extents[group].bytes,
                                    .observer = port, .age = pbp_ages[0]},
                            .pad = opening - 13, .active = active};
    const unsigned instruction = port == SMD_DRY ? PDS_DRY : port == SMD_CAUSE ? PDS_CAUSE : PDS_MI;
    const uint32_t address = port == SMD_LAST ? smd_addresses[SMD_FIRST] + row->base.bytes - 4
                                            : port == SMD_CAUSE ? 0 : smd_addresses[port];
    row->base.flags = smd_visit_phase(p, row, instruction, address, 0, 0, irq_age, hash);
    p->header.flags |= row->base.flags;
    return !(row->base.flags & (BAD_SETUP | BAD_IRQ | BAD_ACK));
}

static unsigned smd_extra(unsigned port, int offset)
{
    /* The two SP memories have a short early collision. The registers
       instead stretch across the five clocks leading into the shared
       late collision. MI_VERSION has a different, local return. */
    static const uint8_t early[] = {3, 3, 2};
    static const uint8_t late[] = {5, 3, 3, 2};
    if (port == SMD_MI)
        return 0;
    if (offset >= 1 && offset <= (int)LEN(late))
        return late[offset - 1];
    if (port == SMD_DMEM || port == SMD_IMEM)
        return offset >= -10 && offset <= -8 ? early[offset + 10] : 0;
    return offset >= -4 && offset <= 0 ? 3 : 0;
}

static unsigned smd_grade_row(const struct smd_packet *p, const struct pds_row *row, unsigned parked)
{
    static const uint8_t memory_clocks[] = {31, 32, 31}, ram_clocks[] = {36, 36, 35};
    const struct pbp_row *const r = &row->base;
    const struct smd_extent *const extent = &smd_extents[r->visit];
    const unsigned port = r->observer, read = pds_read_response(row);
    const unsigned opening = pds2_opening(row);
    const unsigned phase = (pds_read_phase(row, p->started) + p->origin) % 3;
    const int offset = (int)opening - extent->center;
    const struct pbd_clock *const c = &r->clock.base.base;
    if (port == SMD_DRY)
        return read == 3 && c->tapped == 0 ? 0 : SMD_REPLY;
    if (port == SMD_CAUSE) {
        const bool pending = c->tapped & IP2;
        return read == 4 && pending == (offset >= extent->first_cause) ? 0 : SMD_COMPLETION;
    }
    if (port == SMD_FIRST || port == SMD_LAST) {
        const uint32_t tag = port == SMD_FIRST ? p->ref_first : p->last[r->visit];
        /* The first new word and the dependent close are separate
           observations. Once the word is visible, the RAM witness
           returns at the later of the residual drain and its idle path. */
        const int baseline = ram_clocks[phase];
        const int drain = extent->ram_reply + 1 - offset;
        const unsigned wait = offset > 0 && drain > baseline ? drain : baseline;
        return c->tapped == (offset > 0 ? tag : SENTINEL_WORD) && read == wait ? 0 : SMD_PROGRESS;
    }

    const unsigned idle = port == SMD_MI ? pds_mi_clocks[phase] :
                          port <= SMD_IMEM ? memory_clocks[phase] : pds_pi_clocks[phase];
    const uint32_t values[] = {0, SMD_DMEM_TAG, SMD_IMEM_TAG, p->sp_value, p->vi_value, p->mi_version};
    if (c->tapped != values[port])
        return BAD_DATA;
    if (!row->active)
        return read == idle ? 0 : SMD_REPLY;
    return parked == idle && read == parked + smd_extra(port, offset) ? 0 : SMD_REPLY;
}

static void smd_grade_cell(struct smd_packet *p, unsigned start, unsigned arms)
{
    struct pds_row *const rows = &p->rows[start];
    const unsigned opening = pds2_opening(rows);
    const unsigned phase = pds_read_phase(rows, p->started);
    const uint32_t bank = rows->base.clock.base.base.ri_before;
    unsigned parked[SMD_MI + 1] = {0};
    int32_t lo = 0, hi = INT32_MAX;
    for (unsigned i = 0; i < arms; ++i) {
        struct pds_row *const row = &rows[i];
        const struct band age = pbp_opening(&row->base);
        if (age.lo > lo)
            lo = age.lo;
        if (age.hi < hi)
            hi = age.hi;
        if (row->base.clock.base.base.ri_before != bank ||
            pds2_opening(row) != opening || pds_read_phase(row, p->started) != phase)
            p->header.flags |= BAD_PHASE;
        if (!row->active && row->base.observer <= SMD_MI)
            parked[row->base.observer] = pds_read_response(row);
    }
    if (lo > hi)
        p->header.flags |= BAD_PHASE;
    if (p->header.flags & BAD_PHASE)
        return;

    for (unsigned i = 0; i < arms; ++i) {
        struct pds_row *const row = &rows[i];
        const unsigned port = row->base.observer;
        const unsigned reference = port <= SMD_MI ? parked[port] : 0;
        row->base.flags |= smd_grade_row(p, row, reference);
        p->header.flags |= row->base.flags;
    }
}

enum { SMD_ARMS = 14, SMD_DENSE = 55, SMD_IRQ_SAMPLES = 33 };
static const int8_t smd_before[] = {-104, -80, -64, -56, -48, -40, -32};
static const int8_t smd_after[] = {64, 72, 80};
static const int8_t smd_compact[] = {-11, -10, -7, -4, 0, 1, 4, 5};
_Static_assert((LEN(smd_before) + SMD_DENSE + LEN(smd_after)) * SMD_ARMS + SMD_IRQ_SAMPLES <= SMD_ROWS &&
               (LEN(smd_compact) * SMD_ARMS + 4) * LEN(smd_extents) <= SMD_ROWS,
               "SMD1 expanded and compact schedules fit");

static void smd_run_scope(struct smd_packet *p, unsigned group, bool compact, bool reverse)
{
    const struct smd_extent *const extent = &smd_extents[group];
    const unsigned center = extent->center;
    const unsigned slots = compact ? LEN(smd_compact) : LEN(smd_before) + SMD_DENSE + LEN(smd_after);
    /* The short transfer's terminal edge is already in the dense sweep. */
    const unsigned terminal = compact ? 2 : group ? SMD_IRQ_SAMPLES : 0;
    const unsigned count = slots + terminal;
    const uint32_t hash = pds2_reference(extent->bytes);
    const unsigned irq_age = (center - 116) / 2;
    p->header.expected += slots * SMD_ARMS + terminal * (compact ? 2 : 1);

    for (unsigned i = 0; i < count; ++i) {
        const unsigned slot = reverse ? count - i - 1 : i;
        const unsigned start = p->header.complete;
        if (slot < slots) {
            const int offset = compact ? smd_compact[slot] :
                slot < LEN(smd_before) ? smd_before[slot] :
                slot < LEN(smd_before) + SMD_DENSE ? (int)(slot - LEN(smd_before)) - 24 :
                    smd_after[slot - LEN(smd_before) - SMD_DENSE];
            for (unsigned j = 0; j < SMD_ARMS; ++j) {
                const unsigned arm = reverse ? SMD_ARMS - j - 1 : j;
                const unsigned port = arm <= SMD_CAUSE ? arm : SMD_DMEM + arm - SMD_CAUSE - 1;
                if (!smd_arm(p, group, center + offset, port, arm <= SMD_CAUSE, irq_age, hash))
                    return;
            }
        } else {
            /* Independent completion sample, with the endpoint read annulled. */
            const unsigned opening = center + slot - slots + (compact ? extent->first_cause - 1 : 31);
            if (compact && !smd_arm(p, group, opening, SMD_DRY, true, irq_age, hash))
                return;
            if (!smd_arm(p, group, opening, SMD_CAUSE, true, irq_age, hash))
                return;
        }
        smd_grade_cell(p, start, p->header.complete - start);
    }
}

static void smd_test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    if (!accu_probe_claim_sp_video(result))
        return;

    struct smd_packet *const p = &SMD_PACKET;
    const unsigned profile = accu_test_argument();
    const bool ready = smd_setup(p, profile, SMD_MAGIC);
    accu_after_cleanup(smd_capture);
    if (!ready || profile > 6) {
        p->header.flags |= BAD_SETUP;
    } else if (profile) {
        smd_run_scope(p, (profile - 1) / 2, false, !(profile & 1));
    } else {
        for (unsigned group = 0; group < LEN(smd_extents); ++group)
            smd_run_scope(p, group, true, false);
    }
    if (ready)
        pbd_final_checks(&p->header);
    if (p->header.complete != p->header.expected)
        p->header.flags |= BAD_SETUP;
    accu_exact(result, p->header.flags, 0);
}

static const struct accu_parameter_range smd_ranges[] = {
    {1, 2, 1, "One-beat terminal PI drain in both traversal orders"},
    {3, 4, 1, "120-byte terminal PI drain in both traversal orders"},
    {5, 6, 1, "128-byte terminal PI drain in both traversal orders"},
};
static const struct accu_parameters smd_parameters = {
    .ranges = smd_ranges, .range_count = LEN(smd_ranges),
};
const struct accu_test_meta accu_meta_4137 = {.parameters = &smd_parameters};
