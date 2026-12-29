/* Keep the SRF1 fill setup and phase gate while changing only the
   producer PC and the register fields of the fixed successor. */
enum {
    HAZARD_FORWARD = 9, HAZARD_REVERSE = 10,
    HAZARD_MAGIC = 0x53524831, /* SRH1 */
    HAZARD_ROWS = 32 * 3 * PHASES,
};
enum { H_READ, H_STORE_DATA, H_STORE_BASE, H_WORKLOADS };
enum { H_ALU, H_HIT, H_MISS, H_STATES };
enum { H_SOLO, H_INDEPENDENT, H_DEPENDENT, H_WAW, H_NO_STORE, H_ARMS };

static const uint8_t hazard_gaps[] = {0, 1, 3};
static const uint32_t hazard_operand[] = {MI_VERSION_ADDR, SRW_PATTERN, DMEM};

struct hazard_row {
    uint32_t workload, gap, state, arm, phase, flags;
    uint32_t bank[4], stamp[6], words[2], seeds[2], bad_tags;
    struct data_witness data;
    uint32_t settled[6];
};
struct hazard_packet {
    uint32_t magic, version, stride, expected, count, flags, profile, origin;
    uint32_t code, issue, early, late, elapsed, pending_before, pending_after, sp_status;
    uint32_t saved_dmem[6], saved_vi[14];
    struct hazard_row rows[HAZARD_ROWS];
};

#define HAZARD_PACKET (*(struct hazard_packet *)ACCU_SCRATCH(probe_packet))

_Static_assert(sizeof HAZARD_PACKET + 64 <= ACCU_probe_packet_BYTES &&
               sizeof(struct hazard_row) == 120 && offsetof(struct hazard_packet, rows) == 144,
               "SRH1 scope packet layout");

extern const uint32_t accu_srh_read_base[], accu_srh_read_waw[], accu_srh_use_waw[];
extern const uint32_t accu_srh_store_data[], accu_srh_store_base[];

static bool hazard_arm(unsigned workload, unsigned state, unsigned arm)
{
    if (arm == H_WAW)
        return workload == H_READ && state != H_ALU;
    if (arm == H_NO_STORE)
        return workload != H_READ;
    return arm != H_DEPENDENT || state != H_ALU;
}

static bool hazard_writes(unsigned workload, unsigned arm)
{
    return workload != H_READ && (arm == H_INDEPENDENT || arm == H_DEPENDENT);
}

static void hazard_install(unsigned workload, unsigned gap, unsigned state, unsigned arm, unsigned bytes)
{
    enum { OP_STORE, OP_FIRST_SHAM, OP_FIRST_READ, OP_WITNESS_SHAM, OP_WITNESS_READ, OP_CONSUME };
    uint32_t image[ACCU_cop1_zero_code_BYTES / 4];
    memcpy(image, fill_sampler.image, bytes);
    uint32_t *const issue = image + (fill_sampler.store - fill_sampler.image);
    uint32_t *const late = image + (fill_sampler.late - fill_sampler.image);
    issue[-1 - (int)gap] = accu_srw_ops[state == H_ALU ? OP_FIRST_SHAM : OP_FIRST_READ];
    if (arm == H_SOLO) {
        *late = accu_srw_ops[OP_WITNESS_SHAM];
    } else if (workload == H_READ) {
        /* VR4300 UM §§4.6.5–7. The WAW case uses the
           independent base and overwrites the producer destination. */
        *issue = arm == H_DEPENDENT ? *accu_srh_read_base :
                 arm == H_WAW ? *accu_srh_read_waw : accu_srw_ops[OP_WITNESS_READ];
        issue[1] = arm == H_WAW ? *accu_srh_use_waw : accu_srw_ops[OP_CONSUME];
    } else {
        if (hazard_writes(workload, arm))
            *issue = arm == H_INDEPENDENT ? accu_srw_ops[OP_STORE] :
                     workload == H_STORE_DATA ? *accu_srh_store_data : *accu_srh_store_base;
        late[0] = accu_srw_ops[OP_WITNESS_READ];
        late[1] = accu_srw_ops[OP_CONSUME];
    }
    accu_install_code(CODE, image, bytes);
}

static int hazard_clocks(const struct hazard_row *r)
{
    return (int)(2 * (r->stamp[3] - r->stamp[0]) + half(r->stamp + 3) - half(r->stamp));
}

static unsigned hazard_inspect(const struct hazard_packet *p, const struct hazard_row *r)
{
    unsigned flags = srw_aperture(p->origin, r->phase, r->stamp, r->bank) ? 0 : BAD_OPEN;
    if (r->bad_tags || !demand_tag(r->data.tag_before, r->state == H_HIT) ||
        !demand_tag(r->data.tag_after, r->state != H_ALU))
        flags |= BAD_CACHE;

    const bool waw = r->arm == H_WAW;
    const uint32_t first = waw ? VERSION_WORD :
                           r->state == H_ALU ? 0 : hazard_operand[r->workload];
    const uint32_t last = waw ? MI_VERSION_ADDR : r->arm == H_SOLO ? 0 : VERSION_WORD;
    const uint32_t high = (first & 0x80000000u) ? UINT32_MAX : 0;
    if (r->words[0] != first || r->words[1] != last || r->data.first_high != high ||
        r->seeds[0] != PEER_SEED || r->seeds[1] != RAM_SEED)
        flags |= BAD_WORD;
    for (unsigned i = 0; i < 6; ++i) {
        const uint32_t expected = i == 2 && hazard_writes(r->workload, r->arm) ? SRW_PATTERN : initial_word(i);
        if (r->settled[i] != expected)
            flags |= BAD_WORD;
    }
    return flags;
}

static void hazard_visit(struct hazard_packet *p, unsigned workload, unsigned gap, unsigned state,
                         unsigned arm, unsigned phase)
{
    volatile uint32_t *const words = word(DMEM) - 2;
    for (unsigned i = 0; i < 6; ++i)
        words[i] = initial_word(i);
    LIVE = (struct live){.origin = p->origin, .phase = phase, .sink = DMEM, .first = SRF_LINE,
        .prime = {PEER, RAM + 16}, .cache_hit = state == H_HIT};
    ((void (*)(struct live *))CODE)(&LIVE);

    struct hazard_row *const r = &p->rows[p->count++];
    *r = (struct hazard_row){.workload = workload, .gap = gap, .state = state, .arm = arm,
        .phase = phase, .data = LIVE.victim.data};
    memcpy(r->bank, LIVE.bank, sizeof r->bank);
    memcpy(r->stamp, LIVE.stamp, sizeof r->stamp);
    memcpy(r->words, LIVE.words, sizeof r->words);
    memcpy(r->seeds, LIVE.seeds, sizeof r->seeds);
    r->bad_tags = srw_bad_code_tags();
    for (unsigned i = 0; i < 6; ++i)
        r->settled[i] = words[i];
    r->flags = hazard_inspect(p, r);
    p->flags |= r->flags;
}

static void hazard_sweep(struct hazard_packet *p, unsigned bytes)
{
    const bool reverse = p->profile == HAZARD_REVERSE;
    volatile uint32_t *const line = word(SRF_LINE | 0x20000000u);
    for (unsigned w = 0; w < H_WORKLOADS; ++w) {
        const unsigned workload = ordered(w, H_WORKLOADS, reverse);
        line[0] = hazard_operand[workload];
        for (unsigned g = 0; g < sizeof hazard_gaps; ++g)
            for (unsigned s = 0; s < H_STATES; ++s)
                for (unsigned a = 0; a < H_ARMS; ++a) {
                    const unsigned gap = hazard_gaps[ordered(g, sizeof hazard_gaps, reverse)];
                    const unsigned state = ordered(s, H_STATES, reverse);
                    const unsigned arm = ordered(a, H_ARMS, reverse);
                    if (!hazard_arm(workload, state, arm))
                        continue;
                    hazard_install(workload, gap, state, arm, bytes);
                    for (unsigned f = 0; f < PHASES; ++f)
                        hazard_visit(p, workload, gap, state, arm, ordered(f, PHASES, reverse));
                }
        if (line[0] != hazard_operand[workload] || line[-1] != BEFORE_GUARD || line[4] != AFTER_GUARD)
            p->flags |= BAD_WORD;
        for (unsigned i = 1; i < 4; ++i)
            if (line[i] != line_data[i])
                p->flags |= BAD_WORD;
    }
}

static unsigned hazard_delay(const struct hazard_row *r)
{
    const unsigned limit = r->workload == H_READ ? 2 : hazard_writes(r->workload, r->arm) ? 3 : 0;
    const unsigned port = r->state == H_MISS && r->gap < limit ? limit - r->gap : 0;
    const unsigned bubble = !r->gap && (r->arm == H_DEPENDENT || r->arm == H_WAW);
    return port > bubble ? port : bubble;
}

static int hazard_expected(const struct hazard_row *r, unsigned wait)
{
    const unsigned first_slot = SRW_STORE_SLOT - r->gap - 1;
    const unsigned producer = r->state == H_MISS ? read_penalty(FILL_FIRST, (r->phase + first_slot) % 3) : 0;
    if (r->arm == H_SOLO)
        return SRW_ALU_CLOCKS + producer;
    const unsigned witness_slot = SRW_STORE_SLOT + (r->workload == H_READ ? 0 : 1 + SRW_DRAIN_GAP);
    const unsigned witness_phase = (r->phase + witness_slot + producer + wait) % 3;
    return SRW_ALU_CLOCKS + producer + wait + 1 + mi_penalty(witness_phase);
}

static bool hazard_match(const struct hazard_row *a, const struct hazard_row *b, int offset)
{
    const int skew = (int)half(b->stamp) - (int)half(a->stamp) + offset;
    const int low = (int)(2 * (b->stamp[0] - b->bank[1])) + skew - 1;
    const int high = (int)(2 * (b->stamp[0] - b->bank[0])) + skew;
    return a->bank[2] == b->bank[2] && low <= (int)(2 * (a->stamp[0] - a->bank[0])) &&
           high >= (int)(2 * (a->stamp[0] - a->bank[1])) - 1;
}

static void hazard_score(struct accu_result *result, struct hazard_packet *p)
{
    unsigned i = 0;
    while (i < p->count) {
        const unsigned begin = i;
        const struct hazard_row *const first = &p->rows[i];
        const struct hazard_row *cells[H_STATES][H_ARMS][PHASES] = {0};
        do {
            const struct hazard_row *const r = &p->rows[i++];
            const unsigned wait = hazard_delay(r);
            const int expected = hazard_expected(r, wait);
            accu_timing_check(result, hazard_clocks(r), expected, expected);
            cells[r->state][r->arm][r->phase] = r;
        } while (i < p->count && p->rows[i].workload == first->workload && p->rows[i].gap == first->gap);

        for (unsigned j = begin; j < i; ++j) {
            const struct hazard_row *const r = &p->rows[j];
            if (r->state == H_ALU || r->arm == H_SOLO)
                continue;
            const struct hazard_row *const isolated = cells[r->state][H_SOLO][r->phase];
            const struct hazard_row *const sham = cells[H_ALU][H_SOLO][r->phase];
            const int elapsed = hazard_clocks(isolated) - hazard_clocks(sham);
            if (elapsed < 0 || !hazard_match(sham, isolated, 0)) {
                p->flags |= BAD_MATCH;
                continue;
            }

            /* Use the measured first-LW duration to reindex the
               ALU control. The extra port wait and the adjacent
               operand interlock overlap on original hardware. */
            const int offset = elapsed + (int)hazard_delay(r);
            const unsigned arm = r->arm == H_NO_STORE ? H_NO_STORE : H_INDEPENDENT;
            const struct hazard_row *const control = cells[H_ALU][arm][(r->phase + offset) % PHASES];
            if (!hazard_match(control, r, offset)) {
                p->flags |= BAD_MATCH;
                continue;
            }
            accu_timing_check(result, hazard_clocks(r) - hazard_clocks(control) - offset, 0, 0);
        }
    }
    if (p->flags)
        accu_exact(result, p->flags, 0);
}

static void hazard_restore(void)
{
    for (unsigned i = 0; i < 6; ++i)
        (word(DMEM) - 2)[i] = HAZARD_PACKET.saved_dmem[i];
    accu_probe_restore_video();
}

static void hazard_finish(struct accu_result *result)
{
    struct hazard_packet *const p = &HAZARD_PACKET;
    p->elapsed = TICKS_READ() - p->elapsed;
    for (unsigned i = 0; i < 6; ++i)
        if ((word(DMEM) - 2)[i] != p->saved_dmem[i])
            p->flags |= BAD_RESTORE;
    for (unsigned i = 0; i < 14; ++i)
        if (i != 4 && vi[i] != p->saved_vi[i])
            p->flags |= BAD_RESTORE;
    if (p->count != p->expected)
        p->flags |= BAD_SETUP;
    if (result->kind != ACCU_FAULT) {
        accu_exact(result, p->flags, 0);
        if (!p->flags)
            hazard_score(result, p);
    }
    accu_probe_capture(ID, p, offsetof(struct hazard_packet, rows) + p->count * sizeof(struct hazard_row));
}

static void hazard_test(struct accu_result *result, unsigned profile)
{
    struct hazard_packet *const p = &HAZARD_PACKET;
    const unsigned bytes = 4 * (fill_sampler.end - fill_sampler.image);
    *p = (struct hazard_packet){.magic = HAZARD_MAGIC, .version = 1, .stride = sizeof(struct hazard_row),
        .expected = HAZARD_ROWS, .profile = profile, .elapsed = TICKS_READ(), .code = SRW_CODE,
        .issue = SRW_CODE + 4 * (fill_sampler.store - fill_sampler.image),
        .early = SRW_CODE + 4 * (fill_sampler.early - fill_sampler.image),
        .late = SRW_CODE + 4 * (fill_sampler.late - fill_sampler.image)};
    if (bytes > ACCU_cop1_zero_code_BYTES || !accu_guard_rcp_origin(&p->origin) ||
        (*ri & ~RI_BANK) != RI_NTSC_REFRESH || accu_refresh_devices_busy()) {
        p->flags = BAD_SETUP;
        accu_exact(result, p->flags, 0);
        accu_probe_capture(ID, p, offsetof(struct hazard_packet, rows));
        return;
    }
    for (unsigned i = 0; i < 14; ++i)
        p->saved_vi[i] = vi[i];
    for (unsigned i = 0; i < 6; ++i)
        p->saved_dmem[i] = (word(DMEM) - 2)[i];
    accu_probe_save_video();
    accu_on_cleanup(hazard_restore);
    accu_after_cleanup(hazard_finish);
    if (!accu_probe_quiet_ntsc_video()) {
        p->flags = BAD_SETUP;
        return;
    }
    p->pending_before = *mi_pending;
    p->sp_status = *word(SP_STATUS_ADDR);
    data_cache_hit_writeback_invalidate((void *)((RAM & 0x9fffffffu) - 16), 64);
    data_cache_hit_writeback_invalidate((void *)((PEER & 0x9fffffffu) - 16), 32);
    data_cache_hit_writeback_invalidate((void *)(SRF_LINE - 16), 48);
    *word(RAM + 16) = RAM_SEED;
    *word(PEER) = PEER_SEED;
    volatile uint32_t *const line = word(SRF_LINE | 0x20000000u);
    line[-1] = BEFORE_GUARD;
    for (unsigned i = 1; i < 4; ++i)
        line[i] = line_data[i];
    line[4] = AFTER_GUARD;
    hazard_sweep(p, bytes);
    p->pending_after = *mi_pending;
    if (accu_refresh_devices_busy() || p->pending_after != p->pending_before ||
        *word(SP_STATUS_ADDR) != p->sp_status || vi[0])
        p->flags |= BAD_SETUP;
}
