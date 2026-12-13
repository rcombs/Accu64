#define DR_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.11.rdram_dpc_ready")))
#define DR_DATA __attribute__((section(".rodata.accu64.after_scopes.final.11.rdram_dpc_ready")))

enum { DR_MAGIC = 0x44535632, DR_FIRST_GATE = 176, DR_LAST_GATE = 208, DR_GATE_STEP = 4 };
enum { DR_SCHEDULES = (DR_LAST_GATE - DR_FIRST_GATE) / DR_GATE_STEP + 1 };
static const uint8_t dr_delays[] DR_DATA = {34, 36, 38};
static const uint16_t dr_outer[] DR_DATA = {120, 276};
static const struct { uint8_t delay, gate; } dr_taps[] DR_DATA = {
    {34, 192}, {36, 184}, {36, 192}, {36, 200}, {38, 192},
};
static const uint8_t dr_tag_slots[] DR_DATA = {4, 12, 20, 28, 36, 44, 52};
static const uint8_t dr_register_slots[] DR_DATA = {20, 28, 36};
static const uint8_t dr_markers[] DR_DATA = {180, 196, 210, 224};
static const int8_t dr_stores[] DR_DATA = {-4, 0, 6, 16};

enum {
    DR_DELAYS = sizeof dr_delays,
    DR_OUTER = sizeof dr_outer / sizeof *dr_outer,
    DR_TAPS = sizeof dr_taps / sizeof *dr_taps,
    DR_MARKERS = sizeof dr_markers,
    DR_LOCAL = sizeof dr_tag_slots + 2 * sizeof dr_register_slots,
    DR_STORES = sizeof dr_stores,
    DR_ROWS = VISITS * 2 * (
        DR_DELAYS * DR_SCHEDULES * 2 * 3 + DR_OUTER * 2 * 4 +
        DR_TAPS * 2 * (DR_MARKERS + DR_LOCAL) + DR_OUTER * 2 +
        3 * (2 * 2 * (DR_STORES + 2) + 2 * (DR_STORES + 1))),
};

struct dr_row {
    struct dip_key key;
    uint8_t kind, clients, direction, reserved;
    uint32_t flags, epoch;
    struct stamp release, start, end, tap, dpc_done, sp_done, demand, beam;
    uint32_t ri_before, ri_after;
    uint32_t tap_value, local_value, sp_status, sp_dram, sp_len, tag_hi;
    uint32_t dp_current, dp_status, mi, ack;
    uint32_t witness, backing;
};

struct dr_report {
    uint32_t magic, version, count, completed, flags, stride, owner, line, h, v, control;
    uint32_t code, rsp_offer, rsp_tap, cpu_tap, cpu_start, cpu_end, cpu_demand, color_image;
    struct dr_row rows[DR_ROWS];
};

/* Use the existing DSV1 visitor and the first row of its mailbox as
   staging. Keep the accumulated trace out of that workspace. */
enum { DR_STAGE_BYTES = (offsetof(struct ds_report, rows) + sizeof(struct ds_row) + 31) & ~31u };
#define dr (*(struct dr_report *)((uint8_t *)ACCU_SCRATCH(probe_packet) + DR_STAGE_BYTES))
_Static_assert(sizeof(struct dr_row) == 144 && DR_STAGE_BYTES + sizeof dr <= ACCU_probe_packet_BYTES,
               "DSV2 timed scratch and report must fit the probe mailbox");

static DR_CODE void dr_visit(struct dip_key key, unsigned kind, unsigned clients, unsigned direction)
{
    ds.completed = 0;
    memset(&ds.rows[0], 0, sizeof ds.rows[0]);
    ds_visit(key, kind, clients, direction);
    const struct ds_row *const sampled = &ds.rows[0];
    const struct cross_row *const r = &sampled->cross;
    const bool tagged = kind <= DS_STORE_SHAM;
    const bool source_store = kind == DS_LITERAL && dip_write(key.observer);
    dr.rows[dr.completed++] = (struct dr_row){
        .key = r->key, .kind = kind, .clients = clients, .direction = direction,
        .flags = r->flags, .epoch = r->epoch, .release = r->release, .start = r->start, .end = r->end,
        .tap = kind == DS_LATE ? sampled->late_write : r->tap,
        .dpc_done = r->dpc_done, .sp_done = r->sp_done, .demand = r->demand, .beam = r->beam,
        .ri_before = r->ri_before, .ri_after = r->ri_after,
        .tap_value = r->tap_value, .local_value = r->local_value,
        .sp_status = r->sp_status, .sp_dram = r->sp_dram, .sp_len = r->sp_len, .tag_hi = r->tag_hi,
        .dp_current = r->dp_current, .dp_status = r->dp_status, .mi = r->mi, .ack = r->ack,
        .witness = tagged ? sampled->color : source_store ? r->source_word : r->tag_lo,
        .backing = tagged ? sampled->backing : source_store ? r->sham_word : r->dp_end,
    };
    dr.flags |= ds.flags;
}

static DR_CODE void dr_page(struct dip_key key, bool outer)
{
    const unsigned clients = outer ? 4 : 3;
    key.observer = DIP_CPU_TAG; /* DIP2 register-only CPU slot. */
    key.cut = key.gate;
    for (unsigned p = 0; p < 2 && !dr.flags; ++p) {
        key.probe = ordered(p, 2, key.visit);
        for (unsigned c = 0; c < clients && !dr.flags; ++c)
            dr_visit(key, DS_PAGE, ordered(c, clients, key.visit), 0);
    }
}

static DR_CODE void dr_apertures(struct dip_key key, bool outer)
{
    const unsigned taps = outer ? 1 : DR_MARKERS + DR_LOCAL;
    for (unsigned c = 0; c < 2 && !dr.flags; ++c) {
        const unsigned clients = ordered(c, 2, key.visit) ? DS_SP_ONLY : DS_BOTH;
        for (unsigned i = 0; i < taps && !dr.flags; ++i) {
            const unsigned j = ordered(i, taps, key.visit);
            if (outer) {
                key.observer = DIP_CPU_STATUS;
                key.cut = key.gate == dr_outer[0] ? 176 : 250;
            } else if (j < DR_MARKERS) {
                key.observer = DIP_CPU_STATUS;
                key.cut = dr_markers[j] + 2 * ((int)key.delay - DS_DELAY);
            } else if (j < DR_MARKERS + sizeof dr_tag_slots) {
                key.observer = DIP_LOCAL_TAG;
                key.cut = dr_tag_slots[j - DR_MARKERS];
            } else {
                const unsigned tap = j - DR_MARKERS - sizeof dr_tag_slots;
                key.observer = DIP_LOCAL_BUSY + tap / sizeof dr_register_slots;
                key.cut = dr_register_slots[tap % sizeof dr_register_slots];
            }
            dr_visit(key, DS_LITERAL, clients, 0);
        }
    }
}

static DR_CODE void dr_tagged(struct dip_key key)
{
    for (unsigned c = 0; c < 2 && !dr.flags; ++c) {
        const unsigned clients = ordered(c, 2, key.visit);
        for (unsigned d = 0; d < 2 && !dr.flags; ++d) {
            const unsigned direction = ordered(d, 2, key.visit);
            for (unsigned i = 0; i < DR_STORES + 2 && !dr.flags; ++i) {
                const unsigned j = ordered(i, DR_STORES + 2, key.visit);
                const unsigned kind = j < DR_STORES ? DS_COMMAND : j == DR_STORES ? DS_STORE_SHAM : DS_LATE;
                key.observer = kind == DS_LATE ? DIP_CPU_TAG : DIP_SHAM;
                key.cut = key.gate + (j < DR_STORES ? dr_stores[j] : 0);
                dr_visit(key, kind, clients, direction);
            }
        }
    }
    for (unsigned c = 0; c < 2 && !dr.flags; ++c) {
        const unsigned clients = ordered(c, 2, key.visit) ? DS_SP_ONLY : DS_BOTH;
        for (unsigned i = 0; i < DR_STORES + 1 && !dr.flags; ++i) {
            const unsigned j = ordered(i, DR_STORES + 1, key.visit);
            key.observer = j < DR_STORES ? DIP_SOURCE : DIP_SHAM;
            key.cut = key.gate + (j < DR_STORES ? dr_stores[j] : 0);
            dr_visit(key, DS_LITERAL, clients, 0);
        }
    }
}

static DR_CODE void dr_matrix(unsigned visit, unsigned swap)
{
    struct dip_key key = {.visit = visit, .swap = swap, .probe = swap};
    for (unsigned d = 0; d < DR_DELAYS && !dr.flags; ++d) {
        key.delay = dr_delays[ordered(d, DR_DELAYS, visit)];
        for (unsigned g = 0; g < DR_SCHEDULES && !dr.flags; ++g) {
            key.gate = DR_FIRST_GATE + DR_GATE_STEP * ordered(g, DR_SCHEDULES, visit);
            dr_page(key, false);
        }
    }
    key.delay = DS_DELAY;
    for (unsigned g = 0; g < DR_OUTER && !dr.flags; ++g) {
        key.gate = dr_outer[ordered(g, DR_OUTER, visit)];
        dr_page(key, true);
        dr_apertures(key, true);
    }
    for (unsigned i = 0; i < DR_TAPS && !dr.flags; ++i) {
        const unsigned j = ordered(i, DR_TAPS, visit);
        key.delay = dr_taps[j].delay;
        key.gate = dr_taps[j].gate;
        dr_apertures(key, false);
        if (key.delay == DS_DELAY && !dr.flags)
            dr_tagged(key);
    }
}

DR_CODE void accu_rdram_dpc_ready(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    prepare_video();
    memset(&dr, 0, sizeof dr);
    dr.magic = DR_MAGIC;
    dr.version = 1;
    dr.count = DR_ROWS;
    dr.stride = sizeof(struct dr_row);
    dr.owner = INC_OLD_LIST;
    dr.line = LINE;
    dr.h = vi[9];
    dr.v = vi[10];
    dr.control = ds.control = vi[0];
    dr.code = (uintptr_t)ACCU_SCRATCH(grant_inc_code);
    dr.rsp_offer = 4 * (accu_first_rsp_offer - accu_first_rsp);
    dr.rsp_tap = 4 * (accu_first_rsp_read - accu_first_rsp);
    const uintptr_t extra = dr.code + 4 * (accu_row_inc_end - accu_row_cpu);
    dr.cpu_tap = extra + 4 * (accu_cross_access - accu_cross_extra);
    dr.cpu_start = extra + 4 * (accu_cross_start - accu_cross_extra);
    dr.cpu_end = extra + 4 * (accu_cross_end - accu_cross_extra);
    dr.cpu_demand = dr.code + 4 * (accu_row_cpu_load - accu_row_cpu);
    dr.color_image = COMMAND_COLOR_IMAGE;
    ds.flags = 0;
    if (!cross_install() || REG(0xa4500004u) || REG(0xa450000cu) & 0xc0000000u ||
        ((REG(0xa4600010u) | REG(0xa4800018u)) & 3) || *mi & (MI_SP | MI_DP)) {
        dr.flags = BAD_SETUP;
    } else {
        C0_WRITE_STATUS(C0_STATUS() & ~1u);
        dp[3] = 0x15;
        seed_row_history(ARENA, 0);
        seed_row_history(RHG_NEAR, 1);
        REG(0xa0000000u | RHG_CLEAN_PRIME) = PRIME;
        REG(0xa0000000u | DIP_PRIMER) = PRIME;
        REG(0xa0000000u | (DIP_PRIMER + 4)) = OLD;
        for (unsigned i = 0; i < (unsigned)(accu_first_rsp_end - accu_first_rsp); ++i)
            imem[i] = accu_first_rsp[i];
        fence();
        struct row settle;
        if (!align_beam(&settle))
            dr.flags |= BAD_BEAM;
        for (unsigned v = 0; v < VISITS && !dr.flags; ++v)
            for (unsigned s = 0; s < 2 && !dr.flags; ++s)
                dr_matrix(v, ordered(s, 2, v));
    }
    if (dr.completed != dr.count)
        dr.flags |= BAD_SETUP;
    const uint32_t flags = dr.flags;
    void *const packet = ACCU_SCRATCH(probe_packet);
    memmove(packet, &dr, sizeof dr);
    data_cache_hit_writeback(packet, sizeof dr);
    accu_probe_capture(ACCU_RDP_MAPPED_SP_PHASE, packet, sizeof dr);
    accu_exact(result, flags, 0);
}
