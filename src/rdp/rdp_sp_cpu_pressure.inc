#include "rdp_sp_cpu_pressure_layout.h"

#define SCP_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.125.sp_cpu_pressure")))

enum {
    SCP_MAGIC = 0x53494331, /* SIC1 */
    SCP_I_FIRST = 0x440000, SCP_I_CONFLICT_BASE = SCP_I_FIRST + 0x4000,
    SCP_I_WARM_BASE = SCP_I_CONFLICT_BASE + 0x200, SCP_I_STEP = 64,
    SCP_I_BYTES = 32, SCP_I_HALF = SCP_STEPS / 2,
    SCP_BASE_ARMS = SCP_MODES * 2 * 2, SCP_ARMS = SCP_BASE_ARMS + SCP_MODES,
    SCP_VISITS = SCP_ARMS * VISITS,
};

struct scp_clock {
    uint32_t mode, tap_age, d_first, d_second, d_mask, d_store, targets[SCP_STEPS], stage;
    uint32_t previous, beam, edge_lo, edge_hi, end_lo, end_hi, release_lo, release_hi;
    uint32_t sp_last_lo, sp_last_hi, sp_first_lo, sp_first_hi, cause;
    uint32_t blocks, i_steps, d_next;
    struct sca_cut tap;
    uint32_t tap_blocks, beam_after;
    uint32_t a_tags[SCP_I_HALF], open_tags[SCP_STEPS], close_tags[SCP_STEPS];
    uint32_t d_open[2], d_close[2];
};

struct scp_row {
    uint32_t visit, arm, mode, horizontal, dma, observe, errors;
    uint32_t ri_before, ri_after, vi_control, vi_origin, vi_width, vi_h, vi_v, vi_x, vi_y;
    uint32_t initial_mem, initial_dram, initial_rd, initial_wr;
    uint32_t sp_status, sp_pc, sp_mem, sp_dram, sp_rd, sp_wr, descriptors, sum, output_hash, bad_payload;
    uint32_t start, end, current, dpc_status, mi, ack, ai_len, ai_status, pi_status, si_status;
    uint32_t d_backing[3], d_settled[3];
    struct scp_clock clock;
};

struct scp_packet {
    uint32_t magic, version, completed, errors, count, stride;
    uint32_t source, dest, source_step, dest_step, sp_pc, sp_break, groups, descriptors;
    uint32_t code, plan, i_first, i_warm, i_conflict, i_step, i_bytes, burst_steps;
    uint32_t d_first, d_hot, d_alias, d_sink, dp_address, vi_origin;
    uint32_t line, end_age, release_age, tap_age, scan_hash;
    struct scp_row rows[SCP_VISITS];
};

#define scp_report (*(struct scp_packet *)ACCU_SCRATCH(probe_packet))
#define scp_live (*(struct scp_clock *)ACCU_SCRATCH(cache_pressure_live))
extern const uint32_t accu_sp_cpu_pressure[], accu_sp_cpu_pressure_end[];

_Static_assert(sizeof(struct scp_clock) == SCP_SAMPLE_BYTES &&
    offsetof(struct scp_clock, stage) == SCP_STAGE &&
    offsetof(struct scp_clock, targets) == SCP_TARGETS &&
    offsetof(struct scp_clock, previous) == SCP_EDGE &&
    offsetof(struct scp_clock, end_lo) == SCP_END &&
    offsetof(struct scp_clock, release_lo) == SCP_RELEASE &&
    offsetof(struct scp_clock, sp_last_lo) == SCP_SP &&
    offsetof(struct scp_clock, blocks) == SCP_WORK &&
    offsetof(struct scp_clock, tap) == SCP_TAP &&
    offsetof(struct scp_clock, beam_after) == SCP_BEAM_AFTER &&
    offsetof(struct scp_clock, a_tags) == SCP_A_TAGS &&
    offsetof(struct scp_clock, open_tags) == SCP_OPEN_TAGS &&
    offsetof(struct scp_clock, close_tags) == SCP_CLOSE_TAGS &&
    offsetof(struct scp_clock, d_open) == SCP_D_OPEN_TAGS &&
    offsetof(struct scp_clock, d_close) == SCP_D_CLOSE_TAGS, "SIC1 assembly ABI");
_Static_assert(sizeof scp_live <= ACCU_cache_pressure_live_BYTES &&
    offsetof(struct scp_packet, rows) == 132 && sizeof(struct scp_row) == 424 &&
    sizeof scp_report <= ACCU_probe_packet_BYTES, "SIC1 raw layout");
_Static_assert((SCP_I_CONFLICT_BASE & 0x3fff) == (SCP_I_FIRST & 0x3fff) &&
    (SCP_I_WARM_BASE & 0x3fff) >= SCP_I_HALF * SCP_I_STEP &&
    (SCP_I_WARM_BASE & 0x3fff) + SCP_I_HALF * SCP_I_STEP <
        ((ACCU_SCRATCH_BASE + PRESS_CODE_OFFSET) & 0x3fff) &&
    (SCA_CPU_SINK + 16) < SCP_I_FIRST &&
    SCP_I_WARM_BASE + SCP_I_HALF * SCP_I_STEP < SCA_SOURCE - 4 &&
    (SCP_I_FIRST >> 20) == ((SCP_I_WARM_BASE + SCP_I_HALF * SCP_I_STEP) >> 20),
    "SIC1 targets use separate backing and controlled I-cache indices");

static inline uint32_t scp_i_address(unsigned target, unsigned mode)
{
    const uint32_t base = target < SCP_I_HALF ? SCP_I_FIRST :
        mode == SCP_I_CONFLICT ? SCP_I_CONFLICT_BASE : SCP_I_WARM_BASE;
    return base + (target % SCP_I_HALF) * SCP_I_STEP;
}

static inline uint32_t scp_jump(unsigned target)
{
    /* $t5–$t7, $s4–$s7, then the shared return continuation in $v1. */
    static const unsigned next[] = {13, 14, 15, 20, 21, 22, 23, 3};
    return (next[target] << 21) | 8;
}

static SCP_CODE void scp_install_targets(void)
{
    for (unsigned mode = SCP_I_WARM; mode <= SCP_I_CONFLICT; ++mode)
        for (unsigned i = 0; i < SCP_STEPS; ++i) {
            const uint32_t body[SCP_I_BYTES / 4] = {0x24e70001, scp_jump(i)};
            accu_install_code(pressure_ram(scp_i_address(i, mode)), body, sizeof body);
        }
}

static SCP_CODE unsigned scp_check_instructions(const struct scp_clock *s)
{
    unsigned flags = 0;
    if (!s->blocks || s->i_steps != s->blocks * SCP_STEPS)
        flags |= PRESS_BAD_BACKING;

    for (unsigned i = 0; i < SCP_STEPS; ++i) {
        const uint32_t address = scp_i_address(i, s->mode);
        const uint32_t effective = s->mode == SCP_I_CONFLICT && i < SCP_I_HALF ?
            scp_i_address(i + SCP_I_HALF, s->mode) : address;
        const uint32_t tag = ((effective >> 4) & 0xffffff00) | 0x80;
        if ((s->open_tags[i] & 0xffffffc0) != tag || (s->close_tags[i] & 0xffffffc0) != tag)
            flags |= PRESS_BAD_TAG;
        if (i < SCP_I_HALF &&
            (s->a_tags[i] & 0xffffffc0) != (((address >> 4) & 0xffffff00) | 0x80))
            flags |= PRESS_BAD_TAG;
        const volatile uint32_t *const body = sca_ram(address);
        if (body[0] != 0x24e70001 || body[1] != scp_jump(i))
            flags |= PRESS_BAD_BACKING;
        for (unsigned j = 2; j < SCP_I_BYTES / 4; ++j)
            if (body[j])
                flags |= PRESS_BAD_BACKING;
    }
    return flags;
}

static SCP_CODE unsigned scp_check_data(struct scp_row *row)
{
    const struct scp_clock *const s = &row->clock;
    const uint32_t first = (s->d_first & 0x1fffffffu), second = s->d_second & 0x1fffffffu;
    const uint32_t t0 = ((first >> 4) & 0xffffff00) | 0x80;
    const uint32_t t1 = ((second >> 4) & 0xffffff00) | 0x80;
    const uint32_t first_tag = row->mode == SCP_D_WARM ? t0 : t1;
    const bool dirty = row->mode == SCP_D_DIRTY;
    unsigned flags = 0;
    if ((s->d_open[0] & 0xffffff80) != first_tag || (s->d_open[1] & 0xffffff80) != t1 ||
        (s->d_close[0] & 0xffffff80) != first_tag || (s->d_close[1] & 0xffffff80) != t1)
        flags |= PRESS_BAD_TAG;
    if (!s->blocks || s->d_next != s->d_first || s->i_steps)
        flags |= PRESS_BAD_BACKING;

    const uint32_t addresses[] = {first, second, SCA_CPU_SINK};
    const uint32_t links[] = {s->d_second, s->d_first, 0x80000000u};
    for (unsigned i = 0; i < 3; ++i)
        row->d_backing[i] = sca_ram(addresses[i])[1];
    /* A was evicted by the last B load. Its backing word must already be
       the value stored by the final block, before the explicit flush. */
    if (dirty && row->d_backing[0] != s->blocks - 1)
        flags |= PRESS_BAD_BACKING;

    for (unsigned i = 0; i < 3; ++i)
        data_cache_hit_writeback(pressure_ram(addresses[i]), 16);
    fence();
    for (unsigned i = 0; i < 3; ++i) {
        const volatile uint32_t *const ram = sca_ram(addresses[i]);
        row->d_settled[i] = ram[1];
        const uint32_t expected = ((i < 2) == dirty) ? s->blocks - 1 : 0;
        if (ram[0] != links[i] || ram[1] != expected ||
            ram[2] != SCA_GUARD || ram[3] != (SCA_GUARD ^ addresses[i]))
            flags |= PRESS_BAD_BACKING;
    }
    return flags;
}

static SCP_CODE void scp_stage_cpu(const struct scp_row *row)
{
    scp_live = (struct scp_clock){
        .mode = row->mode, .tap_age = row->observe ? SCP_TAP_AGE : 0,
    };
    if (row->mode < SCP_D_WARM) {
        for (unsigned i = 0; i < SCP_STEPS; ++i)
            scp_live.targets[i] = 0x80000000u | scp_i_address(i, row->mode);
        return;
    }
    const uint32_t second = row->mode == SCP_D_WARM ? SCA_CPU_HOT : SCA_CPU_ALIAS;
    sca_cpu_line(SCA_CPU_FIRST, second);
    sca_cpu_line(second, SCA_CPU_FIRST);
    sca_cpu_line(SCA_CPU_SINK, 0);
    scp_live.d_first = 0x80000000u | SCA_CPU_FIRST;
    scp_live.d_second = 0x80000000u | second;
    if (row->mode == SCP_D_DIRTY)
        scp_live.d_mask = ~0u;
    else
        scp_live.d_store = 0x80000000u | SCA_CPU_SINK;
}

static SCP_CODE void scp_trial(struct scp_row *r, const struct scp_packet *p)
{
    if (!quiet() || !texture_scanout_video(PRESS_SCAN, r->horizontal) ||
        sca_stage_rsp(r->dma)) {
        r->errors |= BAD_SETUP;
        return;
    }
    dp[0] = SCA_COMMAND;
    dp[1] = SCA_COMMAND;
    fence();
    const uint32_t start = TICKS_READ();
    while ((dp[2] != SCA_COMMAND || dp[3] & SCA_IDLE_DPC) &&
        TICKS_READ() - start < SCA_LIMIT) {}
    if (dp[2] != SCA_COMMAND || (dp[3] & SCA_IDLE_DPC) || (*mi & (MI_DP | SCA_MI_SP))) {
        r->errors |= BAD_SETUP;
        return;
    }
    *sca_mi_mask = 0x556; /* Observe only MI.SP through Cause.IP2. */
    fence();
    if (*sca_mi_mask != SCA_MI_SP) {
        r->errors |= BAD_SETUP;
        return;
    }
    r->initial_mem = sca_regs[0];
    r->initial_dram = sca_regs[1];
    r->initial_rd = sca_regs[2];
    r->initial_wr = sca_regs[3];
    scp_stage_cpu(r);
    r->ri_before = *(volatile const uint32_t *)FOOTPRINT_RI;
    ((void (*)(struct scp_clock *))(uintptr_t)ACCU_SCRATCH(cache_pressure_code))(&scp_live);
    r->clock = scp_live;

    const struct scp_clock *const s = &r->clock;
    r->ri_after = *(volatile const uint32_t *)FOOTPRINT_RI;
    r->mi = *mi;
    r->sp_status = *sp_status;
    r->sp_pc = *sca_pc;
    r->sp_mem = sca_regs[0];
    r->sp_dram = sca_regs[1];
    r->sp_rd = sca_regs[2];
    r->sp_wr = sca_regs[3];
    r->descriptors = sca_dmem[SCA_RSP_DONE / 4];
    r->sum = sca_dmem[SCA_RSP_SUM / 4];
    r->start = dp[0];
    r->end = dp[1];
    r->current = dp[2];
    r->dpc_status = dp[3];
    r->vi_control = vi[0];
    r->vi_origin = vi[1];
    r->vi_width = vi[2];
    r->vi_h = vi[9];
    r->vi_v = vi[10];
    r->vi_x = vi[12];
    r->vi_y = vi[13];
    r->ai_len = ai[1];
    r->ai_status = ai[3];
    r->pi_status = *pi;
    r->si_status = *si;
    *sp_status = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_BROKE;
    fence();
    r->ack = *mi;
    if ((r->sp_status & 15u) != 3 || r->sp_pc != p->sp_break + 4 || r->descriptors != SCA_DESCRIPTORS ||
        !(s->cause & 0x400) || (r->mi & (SCA_MI_SP | MI_DP)) != SCA_MI_SP || (r->ack & (SCA_MI_SP | MI_DP)))
        r->errors |= SCA_BAD_SP;
    if (r->dma ?
        (r->sp_dram != SCA_DEST + (SCA_WRITES - 1) * SCA_DEST_STEP + SCA_LONG_BYTES ||
         r->sp_mem != SCA_RSP_WRITE_LOCAL + SCA_LONG_BYTES || r->sp_rd != 0xff8 || r->sp_wr != 0xff8) :
        (r->sp_mem != r->initial_mem || r->sp_dram != r->initial_dram ||
         r->sp_rd != r->initial_rd || r->sp_wr != r->initial_wr))
        r->errors |= BAD_DMA;
    if (r->start != SCA_COMMAND || r->end != SCA_COMMAND || r->current != SCA_COMMAND ||
        (r->dpc_status & SCA_IDLE_DPC) || !quiet())
        r->errors |= BAD_SETUP;
    if (s->stage != 3 || s->previous != SCA_LINE - 2 || s->beam != SCA_LINE ||
        s->edge_hi - s->edge_lo >= 128 || s->end_hi - s->end_lo >= 64 ||
        s->end_lo - s->edge_hi < SCA_END_AGE || s->end_lo - s->edge_hi >= SCA_END_AGE + 32 ||
        s->release_hi - s->release_lo >= 64 ||
        s->release_lo - s->edge_hi < SCA_SP_AGE || s->release_lo - s->edge_hi >= SCA_SP_AGE + 32 ||
        s->sp_first_hi - s->release_hi >= SCA_LIMIT)
        r->errors |= BAD_PHASE;
    if (s->tap_blocks && (!r->observe || s->tap_blocks >= s->blocks ||
        s->tap.lo - s->release_hi < SCP_TAP_AGE || s->tap.hi - s->tap.lo >= 128))
        r->errors |= BAD_PHASE;
    if (!(r->ri_before & r->ri_after & 0x20000) || r->vi_control != VI_CONTROL ||
        r->vi_origin != PRESS_SCAN || r->vi_width != PRESS_WIDTH || r->vi_h != r->horizontal ||
        r->vi_v != V_WINDOW || r->vi_x != 512 || r->vi_y != 1024)
        r->errors |= BAD_SETUP;
    if (r->errors & (SCA_BAD_SP | BAD_DMA))
        return;

    struct sca_row payload = {.dma = r->dma, .sp_sum = r->sum};
    sca_payload(&payload);
    r->output_hash = payload.output_hash;
    r->bad_payload = payload.bad_payload;
    r->errors |= payload.errors;
    r->errors |= r->mode < SCP_D_WARM ? scp_check_instructions(s) : scp_check_data(r);
}

static SCP_CODE void raster_sp_cpu_pressure(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    const uint32_t status = C0_STATUS();
    C0_WRITE_STATUS(status & ~1u);
    struct scp_packet *const p = &scp_report;
    *p = (struct scp_packet){
        .magic = SCP_MAGIC, .version = 1, .count = SCP_VISITS, .stride = sizeof(struct scp_row),
        .source = SCA_SOURCE, .dest = SCA_DEST, .source_step = SCA_SOURCE_STEP, .dest_step = SCA_DEST_STEP,
        .sp_pc = SCA_RSP_PC, .sp_break = SCA_RSP_PC + 4 * (accu_sustained_rsp_break - accu_sustained_rsp),
        .groups = SCA_GROUPS, .descriptors = SCA_DESCRIPTORS,
        .code = PhysicalAddr(ACCU_SCRATCH(cache_pressure_code)), .plan = PhysicalAddr(&scp_live),
        .i_first = SCP_I_FIRST, .i_warm = SCP_I_WARM_BASE, .i_conflict = SCP_I_CONFLICT_BASE,
        .i_step = SCP_I_STEP, .i_bytes = SCP_I_BYTES, .burst_steps = SCP_STEPS,
        .d_first = SCA_CPU_FIRST, .d_hot = SCA_CPU_HOT, .d_alias = SCA_CPU_ALIAS, .d_sink = SCA_CPU_SINK,
        .dp_address = SCA_COMMAND, .vi_origin = PRESS_SCAN, .line = SCA_LINE,
        .end_age = SCA_END_AGE, .release_age = SCA_SP_AGE, .tap_age = SCP_TAP_AGE,
    };
    const unsigned bytes = (accu_sp_cpu_pressure_end - accu_sp_cpu_pressure) * 4;
    uint32_t *const texture = pressure_ram(PRESS_TEXTURE);
    for (unsigned i = 0; i < 16; ++i)
        texture[i] = 0xd687d687;
    data_cache_hit_writeback(texture, 64);
    if (bytes > ACCU_cache_pressure_code_BYTES || !pressure_prime(true)) {
        p->errors |= BAD_SETUP;
        goto done;
    }
    uint32_t *const scan = pressure_ram(PRESS_SCAN);
    data_cache_hit_writeback_invalidate(scan, PRESS_PIXELS * 2);
    volatile uint32_t *const scan_ram = UncachedAddr(scan);
    for (unsigned i = 0; i < PRESS_PIXELS / 2; ++i)
        scan_ram[i] = 0x39cf39cf;
    p->scan_hash = hash(scan_ram, PRESS_PIXELS / 2);
    data_cache_hit_writeback_invalidate(pressure_ram(SCA_SOURCE - 16), SCA_GROUPS * SCA_SOURCE_STEP + 32);
    data_cache_hit_writeback_invalidate(pressure_ram(SCA_DEST - 16), SCA_WRITES * SCA_DEST_STEP + 32);
    accu_install_code(ACCU_SCRATCH(cache_pressure_code), accu_sp_cpu_pressure, bytes);
    scp_install_targets();

    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned i = 0; i < SCP_ARMS; ++i) {
            const unsigned index = visit ? SCP_ARMS - 1 - i : i;
            const bool tap = index >= SCP_BASE_ARMS;
            struct scp_row *const r = &p->rows[p->completed++];
            *r = (struct scp_row){
                .visit = visit, .arm = index, .mode = index % SCP_MODES,
                .horizontal = !tap && index / SCP_MODES % 2 ? H_OPEN : 0,
                .dma = tap || index / (2 * SCP_MODES) != 0, .observe = tap,
            };
            scp_trial(r, p);
            p->errors |= r->errors;
            if (r->errors & (BAD_SETUP | SCA_BAD_SP | BAD_DMA))
                goto done;
        }
    if (hash(scan_ram, PRESS_PIXELS / 2) != p->scan_hash)
        p->errors |= BAD_RENDER;
done:
    C0_WRITE_STATUS(status);
    accu_probe_capture(ACCU_RDP_SECOND_YIELD_PUBLICATION, p,
        offsetof(struct scp_packet, rows) + p->completed * sizeof(struct scp_row));
    accu_exact(result, p->errors, 0);
}

#undef SCP_CODE
