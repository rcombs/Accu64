/* Move the prior SW within IVW1's cached, register-only runway. The
 * CACHE, immediate follower, and observation PCs stay fixed. VR4300
 * UM §§4.9, 12.2.3–5 and 12.6 distinguish address and data acceptance
 * from instruction issue and the eventual read response. */
enum {
    PGV_ID = 4108, PGV_MAGIC = 0x50475631, /* PGV1 */
    PGV_DMEM = 1, PGV_VI, PGV_RAM,
    PGV_BUSY_LAST = 16, PGV_RAM_LAST = 24, PGV_SETTLED = 32, PGV_GAPS = PGV_BUSY_LAST + 2,
    PGV_WORD = 0x002468a0, PGV_VI_SEED = 0x00136cb0,
};
static const unsigned pgv_addresses[] = {DMEM, DMEM, 0xa4400004u, RAM};

enum pgv_cut {
    PGV_SHAM_ISSUE, PGV_CLEAN_ISSUE, PGV_DIRTY_ISSUE, PGV_SHAM_MI,
    PGV_CLEAN_MI, PGV_DIRTY_MI, PGV_DIRTY_ALU, PGV_CUTS,
};
static const struct ivw_row pgv_arms[] = {
    [PGV_SHAM_ISSUE] = {.op = IVW_NOP, .tail = IVW_ISSUE},
    [PGV_CLEAN_ISSUE] = {.op = IVW_INDEX, .tail = IVW_ISSUE},
    [PGV_DIRTY_ISSUE] = {.op = IVW_INDEX, .dirty = 1, .tail = IVW_ISSUE},
    [PGV_SHAM_MI] = {.op = IVW_NOP, .tail = IVW_MI},
    [PGV_CLEAN_MI] = {.op = IVW_INDEX, .tail = IVW_MI},
    [PGV_DIRTY_MI] = {.op = IVW_INDEX, .dirty = 1, .tail = IVW_MI},
    [PGV_DIRTY_ALU] = {.op = IVW_INDEX, .dirty = 1, .tail = IVW_ALU},
};
static const enum pgv_cut pgv_ram_edge[] = {PGV_DIRTY_ISSUE, PGV_SHAM_MI, PGV_CLEAN_MI, PGV_DIRTY_MI};
enum {
    PGV_REGULAR = (1 + PGV_RAM * PGV_GAPS) * PGV_CUTS,
    PGV_EDGE_CUTS = sizeof pgv_ram_edge / sizeof pgv_ram_edge[0],
    PGV_GROUPS = PGV_REGULAR + (PGV_RAM_LAST - PGV_BUSY_LAST) * PGV_EDGE_CUTS,
    PGV_ROWS = PGV_GROUPS * PHASES,
};

struct pgv_packet {
    uint32_t magic, version, stride, count, expected, flags, profile, origin;
    uint32_t code, open, issue, elapsed, prepared, pending, sp_status, target[4];
    uint32_t saved_vi[14], saved_ram[IVW_BACK_WORDS], saved_peer;
    uint32_t saved_sp[IVW_SP_WORDS], saved_sink_ram[IVW_SP_WORDS];
    struct ivw_row rows[PGV_ROWS];
};
#define PGV_PACKET (*(struct pgv_packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof PGV_PACKET + 64 <= ACCU_probe_packet_BYTES &&
               offsetof(struct pgv_packet, rows) == 224 &&
               IVW_ISSUE_SLOT - 1 - PGV_SETTLED > 8, "PGV1 packet and warm store runway");

static struct ivw_row pgv_plan(unsigned group, bool own)
{
    if (group >= PGV_REGULAR) {
        const unsigned edge = group - PGV_REGULAR;
        struct ivw_row r = pgv_arms[pgv_ram_edge[edge % PGV_EDGE_CUTS]];
        r.own = own;
        r.post = PGV_RAM;
        r.gap = PGV_BUSY_LAST + 1 + edge / PGV_EDGE_CUTS;
        return r;
    }
    struct ivw_row r = pgv_arms[group % PGV_CUTS];
    const unsigned cohort = group / PGV_CUTS;
    r.own = own;
    if (cohort) {
        r.post = 1 + (cohort - 1) / PGV_GAPS;
        r.gap = (cohort - 1) % PGV_GAPS;
        if (r.gap > PGV_BUSY_LAST)
            r.gap = PGV_SETTLED;
    }
    return r;
}

static bool pgv_compact(const struct ivw_row *r)
{
    if (!r->post)
        return true;
    if (!r->gap)
        return r->tail != IVW_ISSUE || r->dirty;
    if (r->tail != IVW_MI)
        return false;
    if (r->gap == PGV_SETTLED)
        return r->dirty;
    if (r->post != PGV_RAM) {
        if (r->dirty)
            return r->gap == 3 || r->gap == 4;
        return r->post == PGV_DMEM &&
               (r->op == IVW_NOP ? r->gap == 7 || r->gap == 8 : r->gap == 1 || r->gap == 2);
    }
    if (r->dirty)
        return r->gap == 16 || r->gap == 17;
    return r->op == IVW_NOP ? r->gap == 20 || r->gap == 21 : r->gap == 14 || r->gap == 15;
}

static uint32_t pgv_ram_guard(unsigned i)
{
    return ivw_sp_guard(i) ^ 0x40903412u;
}

static uint32_t pgv_expected_word(unsigned posted, unsigned sink, unsigned lane)
{
    if (posted == sink && lane == 2)
        return PGV_WORD;
    if (sink == PGV_VI)
        return PGV_VI_SEED;
    return sink == PGV_RAM ? pgv_ram_guard(lane) : ivw_sp_guard(lane);
}

static void pgv_visit(struct pgv_packet *p, struct ivw_row *r)
{
    volatile uint32_t *const sp_dst = word(DMEM) - 2;
    volatile uint32_t *const ram_dst = word(RAM) - 2;
    for (unsigned i = 0; i < IVW_SP_WORDS; ++i) {
        sp_dst[i] = ivw_sp_guard(i);
        ram_dst[i] = pgv_ram_guard(i);
    }
    vi[1] = PGV_VI_SEED;
    ivw_acquire(p->origin, r);

    /* Read the selected sink and check all three destinations after
       the close. The VI remains stopped even for its own store arm. */
    const uint32_t observed_vi = vi[1];
    if (observed_vi != pgv_expected_word(r->post, PGV_VI, 2))
        r->flags |= BAD_WORD;
    r->sp_word = observed_vi;
    for (unsigned i = 0; i < IVW_SP_WORDS; ++i) {
        const uint32_t sp_got = sp_dst[i], ram_got = ram_dst[i];
        if (sp_got != pgv_expected_word(r->post, PGV_DMEM, i) ||
            ram_got != pgv_expected_word(r->post, PGV_RAM, i))
            r->flags |= BAD_WORD;
        if (i == 2 && r->post == PGV_DMEM)
            r->sp_word = sp_got;
        if (i == 2 && r->post == PGV_RAM)
            r->sp_word = ram_got;
    }
    r->flags |= ivw_functional(false, r);
    p->flags |= r->flags;
}

static void pgv_restore(void)
{
    const struct pgv_packet *const p = &PGV_PACKET;
    volatile uint32_t *const ram = word(SRV_VICTIM_BUS) - IVW_GUARD_WORDS;
    const uint32_t address = SRV_VICTIM;
    __asm__ volatile("cache 0x11,0(%0)" :: "r"(address) : "memory");
    for (unsigned i = 0; i < IVW_BACK_WORDS; ++i)
        ram[i] = p->saved_ram[i];
    *word(SRV_VICTIM_PEER) = p->saved_peer;
    for (unsigned i = 0; i < IVW_SP_WORDS; ++i) {
        (word(DMEM) - 2)[i] = p->saved_sp[i];
        (word(RAM) - 2)[i] = p->saved_sink_ram[i];
    }
    accu_probe_restore_video();
}

static int pgv_expected(const struct ivw_row *r)
{
    struct ivw_row alone = *r;
    alone.post = 0;
    alone.gap = 0;
    const int nominal = ivw_expected(&alone);
    if (!r->post || r->tail != IVW_MI)
        return nominal;

    /* Absolute closes with an adjacent predecessor, by its launch
       residue. Moving it earlier rotates the residue and moves this
       close by the same distance. A later isolated close still wins. */
    static const uint8_t resident[2][3] = {{102, 103, 102}, {116, 116, 115}};
    static const uint8_t dirty[2][2][3] = {
        {{131, 131, 130}, {123, 124, 123}},
        {{144, 145, 144}, {137, 137, 136}},
    };
    const bool ram = r->post == PGV_RAM;
    const unsigned residue = (r->phase + 3 - r->gap % 3) % 3;
    const int adjacent = r->dirty ? dirty[ram][r->own][residue] : resident[ram][residue];
    const int earlier = adjacent - r->gap;
    return earlier > nominal ? earlier : nominal;
}

static unsigned pgv_cut(const struct ivw_row *r)
{
    if (r->tail == IVW_ALU)
        return PGV_DIRTY_ALU;
    const unsigned arm = r->op == IVW_NOP ? 0 : 1 + r->dirty;
    return (r->tail == IVW_MI ? PGV_SHAM_MI : PGV_SHAM_ISSUE) + arm;
}

static void pgv_score(struct accu_result *result, struct pgv_packet *p)
{
    const struct ivw_row *controls[2][PGV_CUTS][PHASES] = {0};
    for (unsigned i = 0; i < p->count; ++i) {
        const struct ivw_row *const r = &p->rows[i];
        if (!r->post)
            controls[r->own][pgv_cut(r)][r->phase] = r;
    }
    for (unsigned i = 0; i < p->count; ++i) {
        const struct ivw_row *const r = &p->rows[i];
        if (r->post) {
            const struct ivw_row *const control = controls[r->own][pgv_cut(r)][r->phase];
            const struct ivw_row *const pair[] = {r, control};
            const int shifts[] = {0, 0};
            if (!control || !ivw_match(pair, shifts, 2))
                p->flags |= BAD_MATCH;
        }
        ivw_check_clock(result, ivw_clocks(r), pgv_expected(r));
    }
    if (p->flags)
        accu_exact(result, p->flags, 0);
}

static void pgv_finish(struct accu_result *result)
{
    struct pgv_packet *const p = &PGV_PACKET;
    p->elapsed = TICKS_READ() - p->elapsed;
    if (p->prepared) {
        for (unsigned i = 0; i < IVW_BACK_WORDS; ++i)
            if ((word(SRV_VICTIM_BUS) - IVW_GUARD_WORDS)[i] != p->saved_ram[i])
                p->flags |= BAD_RESTORE;
        if (*word(SRV_VICTIM_PEER) != p->saved_peer)
            p->flags |= BAD_RESTORE;
        for (unsigned i = 0; i < IVW_SP_WORDS; ++i)
            if ((word(DMEM) - 2)[i] != p->saved_sp[i] || (word(RAM) - 2)[i] != p->saved_sink_ram[i])
                p->flags |= BAD_RESTORE;
        for (unsigned i = 0; i < 14; ++i)
            if (i != 4 && vi[i] != p->saved_vi[i])
                p->flags |= BAD_RESTORE;
    }
    if (p->count != p->expected)
        p->flags |= BAD_SETUP;
    if (result->kind != ACCU_FAULT) {
        accu_exact(result, p->flags, 0);
        if (!p->flags)
            pgv_score(result, p);
    }
    accu_probe_capture(PGV_ID, p, offsetof(struct pgv_packet, rows) + p->count * sizeof p->rows[0]);
}

static void pgv_run(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    if (!accu_expansion_workspace((SRV_VICTIM & 0x1fffffffu) - 16, 48) ||
        !accu_expansion_workspace(SRV_VICTIM_PEER & 0x1fffffffu, 4)) {
        accu_skip(result, ACCU_SKIP_EXPANSION);
        return;
    }
    C0_WRITE_STATUS(C0_STATUS() & ~0xff01u);
    const unsigned profile = accu_test_argument();
    const bool reverse = profile == 2 || profile == 4;
    const unsigned histories = profile ? 1 : 2;
    const unsigned bytes = 4 * (accu_ivw_end - accu_ivw_image);
    struct pgv_packet *const p = &PGV_PACKET;
    memset(p, 0, offsetof(struct pgv_packet, rows));
    p->magic = PGV_MAGIC;
    p->version = 1;
    p->stride = sizeof p->rows[0];
    p->profile = profile;
    p->elapsed = TICKS_READ();
    p->code = IVW_CODE;
    p->open = IVW_CODE + IVW_OPEN_OFF;
    p->issue = IVW_CODE + 4 * (accu_ivw_issue - accu_ivw_image);
    memcpy(p->target, pgv_addresses, sizeof p->target);
    accu_after_cleanup(pgv_finish);
    if (bytes > IVW_CODE_BYTES || !accu_guard_rcp_origin(&p->origin) ||
        (*ri & ~RI_BANK) != RI_NTSC_REFRESH || accu_refresh_devices_busy() ||
        !(*word(SP_STATUS_ADDR) & SP_STATUS_HALTED)) {
        p->flags = BAD_SETUP;
        return;
    }

    for (unsigned i = 0; i < 14; ++i)
        p->saved_vi[i] = vi[i];
    data_cache_hit_writeback_invalidate((void *)(SRV_VICTIM - 16), 48);
    data_cache_hit_writeback_invalidate((void *)(SRV_VICTIM_PEER & 0x9ffffff0u), 16);
    data_cache_hit_writeback_invalidate((void *)((RAM & 0x9fffffffu) - 16), 32);
    for (unsigned i = 0; i < IVW_BACK_WORDS; ++i)
        p->saved_ram[i] = (word(SRV_VICTIM_BUS) - IVW_GUARD_WORDS)[i];
    p->saved_peer = *word(SRV_VICTIM_PEER);
    for (unsigned i = 0; i < IVW_SP_WORDS; ++i) {
        p->saved_sp[i] = (word(DMEM) - 2)[i];
        p->saved_sink_ram[i] = (word(RAM) - 2)[i];
    }
    accu_probe_save_video();
    accu_on_cleanup(pgv_restore);
    p->prepared = 1;
    vi[3] = 0x3ff;
    if (!accu_probe_quiet_ntsc_video()) {
        p->flags = BAD_SETUP;
        return;
    }
    *word(SRV_VICTIM_PEER) = IVW_PEER_SEED;
    p->pending = *mi_pending;
    p->sp_status = *word(SP_STATUS_ADDR);

    for (unsigned h = 0; h < histories; ++h) {
        const bool own = profile ? profile >= 3 : h != 0;
        for (unsigned g = 0; g < PGV_GROUPS; ++g) {
            const struct ivw_row plan = pgv_plan(ordered(g, PGV_GROUPS, reverse), own);
            if (!profile && !pgv_compact(&plan))
                continue;
            const struct ivw_predecessor pre = {
                .address = pgv_addresses[plan.post], .value = PGV_WORD, .gap = plan.gap,
            };
            ivw_install(&plan, bytes, &pre);
            p->expected += PHASES;
            for (unsigned i = 0; i < PHASES; ++i) {
                struct ivw_row *const r = &p->rows[p->count++];
                *r = plan;
                r->phase = ordered(i, PHASES, reverse);
                pgv_visit(p, r);
            }
        }
    }
    if (vi[0] || vi[9] || (*ri & ~RI_BANK) != RI_NTSC_REFRESH ||
        *mi_pending != p->pending || *word(SP_STATUS_ADDR) != p->sp_status ||
        *word(SRV_VICTIM_PEER) != IVW_PEER_SEED)
        p->flags |= BAD_SETUP;
}

const struct accu_test_meta accu_meta_4108 = {.parameters = &ivw_parameters};
