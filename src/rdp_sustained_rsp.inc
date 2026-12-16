#include "rdp_sustained_rsp_layout.h"

#define SCA_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.95.sustained_rsp")))

enum { SCA_HOT, SCA_CLEAN, SCA_DIRTY, SCA_CPU_MODES };
enum { SCA_CURSOR, SCA_RAW_DP, SCA_OBSERVERS };
enum {
    SCA_MAGIC = 0x53434131, /* SCA1 */
    SCA_DMA_ARMS = SCA_CPU_MODES * 2 * SCA_OBSERVERS,
    SCA_ARMS = SCA_DMA_ARMS + 1, SCA_VISITS = VISITS * SCA_ARMS,
    SCA_CPU_FIRST = PRESS_CPU + PRESS_D_LINE, SCA_CPU_HOT = SCA_CPU_FIRST + 16,
    SCA_CPU_ALIAS = SCA_CPU_FIRST + PRESS_D_ALIAS, SCA_CPU_SINK = SCA_CPU_FIRST + 512,
    SCA_WRITES = SCA_GROUPS * 4, SCA_DESCRIPTORS = SCA_GROUPS * SCA_DESC_PER_GROUP,
    SCA_GUARD = 0x624bd739, SCA_UNWRITTEN = 0x624bd738, SCA_LOCAL = 0x426acf05,
    SCA_MI_SP = 1, SCA_IDLE_DPC = DPC_IDLE_MASK & ~0x20, SCA_BAD_SP = 1 << 16, SCA_BAD_PAYLOAD = 1 << 17,
};

struct sca_cut { uint32_t lo, value, hi; };

struct sca_clock {
    uint32_t end, first, second, store, observer, stage;
    uint32_t previous, beam, edge_lo, edge_hi;
    uint32_t offer_lo, offer_hi;
    struct sca_cut before_sp;
    uint32_t release_lo, release_hi, sp_last_lo, sp_last_hi, sp_first_lo, sp_first_hi, cause;
    uint32_t iterations, next;
    struct sca_cut current;
    uint32_t dpc_status;
    struct sca_cut dp_last, dp_first;
    uint32_t pre_tags[2], post_tags[2], reserved[2];
};

struct sca_row {
    uint32_t visit, arm, mode, live_dp, dma, observer, errors;
    uint32_t setup, ri_before, ri_after, vi_control, vi_origin, vi_h, vi_v, vi_width, vi_x, vi_y;
    uint32_t command_hash, color_hash, depth_hash, color_touched, depth_touched, surface_guards;
    uint32_t sp_mem_before, sp_dram_before, sp_rd_before, sp_wr_before;
    uint32_t sp_status, sp_pc, sp_mem, sp_dram, sp_rd, sp_wr, sp_done, sp_sum;
    uint32_t output_hash, bad_payload, cpu_backing, settled_mi, start, end, current, dpc_status, ack;
    struct sca_clock clock;
};

struct sca_packet {
    uint32_t magic, version, completed, errors, count, stride;
    uint32_t source, dest, source_step, dest_step, groups, descriptors, command, command_end;
    uint32_t color, depth, scan, texture, code, live, sp_pc, sp_break;
    uint32_t cpu_first, cpu_hot, cpu_alias, cpu_sink, beam, end_age, release_age, scan_hash;
    struct sca_row rows[SCA_VISITS];
};

#define sca_report (*(struct sca_packet *)ACCU_SCRATCH(probe_packet))
#define sca_live (*(struct sca_clock *)ACCU_SCRATCH(cache_pressure_live))

extern const uint32_t accu_sustained_cpu[], accu_sustained_rsp[], accu_sustained_rsp_break[], accu_sustained_rsp_end[];

_Static_assert(SCA_CODE_BYTES <= ACCU_cache_pressure_code_BYTES &&
               SCA_SAMPLE_BYTES <= ACCU_cache_pressure_live_BYTES &&
               ((ACCU_SCRATCH_BASE + PRESS_LIVE_OFFSET) & 0x1fff) == 0x1000 &&
               (SCA_CPU_FIRST & 0x1fff) == 0x800 && (SCA_CPU_ALIAS & 0x1fff) == 0x800 &&
               (SCA_CPU_HOT & 0x1fff) == 0x810 && (SCA_CPU_SINK & 0x1fff) == 0xa00,
               "SCA1 plan, stores and demanded cache indices are controlled");
_Static_assert(SCA_COMMAND == (unsigned)PRESS_COMMAND && SCA_CPU_ALIAS + 16 < SCA_SOURCE - 4 &&
               SCA_SOURCE + SCA_GROUPS * SCA_SOURCE_STEP < SCA_DEST - 4 &&
               SCA_DEST + SCA_WRITES * SCA_DEST_STEP < PRESS_COMMAND &&
               SCA_RSP_WRITE_LOCAL + SCA_LONG_BYTES + 4 < SCA_RSP_READ_LOCAL - 4 &&
               SCA_RSP_READ_LOCAL + SCA_READ_BYTES + 4 < 4096,
               "SCA1 lists, payloads, guards and local areas are disjoint");
_Static_assert(sizeof(struct sca_clock) == SCA_SAMPLE_BYTES &&
               offsetof(struct sca_clock, stage) == SCA_PROGRESS &&
               offsetof(struct sca_clock, previous) == SCA_EDGE &&
               offsetof(struct sca_clock, offer_lo) == SCA_OFFER &&
               offsetof(struct sca_clock, before_sp) == SCA_BEFORE_SP &&
               offsetof(struct sca_clock, release_lo) == SCA_RELEASE &&
               offsetof(struct sca_clock, sp_last_lo) == SCA_SP &&
               offsetof(struct sca_clock, iterations) == SCA_CPU &&
               offsetof(struct sca_clock, current) == SCA_CURRENT &&
               offsetof(struct sca_clock, dp_last) == SCA_DP_LAST &&
               offsetof(struct sca_clock, dp_first) == SCA_DP_FIRST &&
               offsetof(struct sca_clock, pre_tags) == SCA_PRE_TAGS &&
               offsetof(struct sca_clock, post_tags) == SCA_POST_TAGS &&
               offsetof(struct sca_packet, rows) == 120 && sizeof(struct sca_row) == 336 &&
               sizeof sca_report + 64 < ACCU_probe_packet_BYTES,
               "SCA1 raw clock and packet layout");

static volatile uint32_t *const sca_dmem = (void *)0xa4000000u;
static volatile uint32_t *const sca_regs = (void *)0xa4040000u;
static volatile uint32_t *const sca_pc = (void *)0xa4080000u;
static volatile uint32_t *const sca_mi_mask = (void *)0xa430000cu;

static inline volatile uint32_t *sca_ram(uint32_t address)
{
    return UncachedAddr(pressure_ram(address));
}

static inline uint32_t sca_source_word(unsigned group, unsigned word)
{
    return 0x367e194du ^ (group * 0x13579bdfu) ^ (word * 0x01000101u);
}

static inline uint32_t sca_write_word(unsigned word)
{
    return 0xe9c74d93u ^ (word * 0x10204081u);
}

static SCA_CODE void sca_cpu_line(uint32_t address, uint32_t next)
{
    data_cache_hit_writeback_invalidate(pressure_ram(address), 16);
    volatile uint32_t *const ram = sca_ram(address);
    ram[0] = 0x80000000u | next;
    ram[1] = 0;
    ram[2] = SCA_GUARD;
    ram[3] = SCA_GUARD ^ address;
}

static SCA_CODE void sca_seed_dma(void)
{
    for (unsigned i = 0; i < SCA_GROUPS; ++i) {
        volatile uint32_t *const src = sca_ram(SCA_SOURCE + i * SCA_SOURCE_STEP);
        src[-1] = src[SCA_READ_BYTES / 4] = SCA_GUARD;
        for (unsigned word = 0; word < SCA_READ_BYTES / 4; ++word)
            src[word] = sca_source_word(i, word);
    }
    volatile uint32_t *const dest = sca_ram(SCA_DEST);
    dest[-1] = dest[SCA_WRITES * SCA_DEST_STEP / 4] = SCA_GUARD;
    for (unsigned i = 0; i < SCA_WRITES * SCA_DEST_STEP / 4; ++i)
        dest[i] = SCA_UNWRITTEN;

    volatile uint32_t *const local_read = sca_dmem + SCA_RSP_READ_LOCAL / 4;
    volatile uint32_t *const local_write = sca_dmem + SCA_RSP_WRITE_LOCAL / 4;
    local_read[-1] = local_read[SCA_READ_BYTES / 4] = SCA_GUARD;
    local_write[-1] = local_write[SCA_LONG_BYTES / 4] = SCA_GUARD;
    for (unsigned i = 0; i < SCA_READ_BYTES / 4; ++i)
        local_read[i] = SCA_LOCAL ^ i;
    for (unsigned i = 0; i < SCA_LONG_BYTES / 4; ++i)
        local_write[i] = sca_write_word(i);
}

static SCA_CODE unsigned sca_arm_rsp(void)
{
    *sca_pc = SCA_RSP_PC;
    sca_regs[0] = SCA_RSP_READ_LOCAL;
    sca_regs[1] = SCA_SOURCE;
    *sp_status = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_BROKE |
                 SP_WSTATUS_CLEAR_SSTEP | SP_WSTATUS_SET_INTR_BREAK;
    fence();
    return quiet() && !(*mi & 1) ? 0 : BAD_SETUP;
}

static SCA_CODE unsigned sca_stage_rsp(bool enabled)
{
    const unsigned words = accu_sustained_rsp_end - accu_sustained_rsp;
    if (SCA_RSP_PC + words * 4 > 4096)
        return BAD_SETUP;
    volatile uint32_t *const imem = (void *)(uintptr_t)(0xa4001000u + SCA_RSP_PC);
    for (unsigned i = 0; i < words; ++i)
        imem[i] = accu_sustained_rsp[i];

    sca_seed_dma();
    sca_dmem[SCA_RSP_ENABLED / 4] = enabled;
    sca_dmem[SCA_RSP_DONE / 4] = 0;
    sca_dmem[SCA_RSP_SUM / 4] = 0;
    return sca_arm_rsp();
}

static SCA_CODE unsigned sca_check_inputs(bool read, uint32_t observed_sum, unsigned groups)
{
    const volatile uint32_t *const local_read = sca_dmem + SCA_RSP_READ_LOCAL / 4;
    const volatile uint32_t *const local_write = sca_dmem + SCA_RSP_WRITE_LOCAL / 4;
    unsigned bad = local_read[-1] != SCA_GUARD || local_read[SCA_READ_BYTES / 4] != SCA_GUARD ||
                   local_write[-1] != SCA_GUARD || local_write[SCA_LONG_BYTES / 4] != SCA_GUARD;
    uint32_t sum = 0;
    for (unsigned i = 0; i < SCA_GROUPS; ++i) {
        const volatile uint32_t *const src = sca_ram(SCA_SOURCE + i * SCA_SOURCE_STEP);
        bad += src[-1] != SCA_GUARD || src[SCA_READ_BYTES / 4] != SCA_GUARD;
        for (unsigned word = 0; word < SCA_READ_BYTES / 4; ++word)
            bad += src[word] != sca_source_word(i, word);
        if (i < groups)
            sum += read ? sca_source_word(i, 0) : SCA_LOCAL;
    }
    bad += observed_sum != sum;
    for (unsigned word = 0; word < SCA_READ_BYTES / 4; ++word)
        bad += local_read[word] != (read ? sca_source_word(groups - 1, word) : (SCA_LOCAL ^ word));
    for (unsigned word = 0; word < SCA_LONG_BYTES / 4; ++word)
        bad += local_write[word] != sca_write_word(word);

    return bad;
}

static SCA_CODE void sca_payload(struct sca_row *r)
{
    unsigned bad = sca_check_inputs(r->dma, r->sp_sum, SCA_GROUPS);
    const volatile uint32_t *const dest = sca_ram(SCA_DEST);
    bad += dest[-1] != SCA_GUARD || dest[SCA_WRITES * SCA_DEST_STEP / 4] != SCA_GUARD;
    for (unsigned i = 0; i < SCA_WRITES; ++i) {
        const unsigned words = (i & 1 ? SCA_LONG_BYTES : SCA_SHORT_BYTES) / 4;
        const unsigned start = i * SCA_DEST_STEP / 4;
        for (unsigned j = 0; j < SCA_DEST_STEP / 4; ++j)
            bad += dest[start + j] != (r->dma && j < words ? sca_write_word(j) : SCA_UNWRITTEN);
    }
    r->bad_payload = bad;
    r->output_hash = hash(dest, SCA_WRITES * SCA_DEST_STEP / 4);
    if (bad)
        r->errors |= SCA_BAD_PAYLOAD;
}

static SCA_CODE unsigned sca_finish_cpu(const struct sca_clock *s, unsigned mode, uint32_t *backing)
{
    unsigned errors = 0;
    const uint32_t first = s->first & 0x1fffffff, second = s->second & 0x1fffffff, store = s->store & 0x1fffffff;
    const uint32_t t0 = ((first >> 4) & 0xffffff00) | 0xc0;
    const uint32_t t1 = ((second >> 4) & 0xffffff00) | 0xc0;
    const uint32_t pre = mode == SCA_HOT ? t0 : t1;
    if ((s->pre_tags[0] & 0xffffffc0) != pre || (s->pre_tags[1] & 0xffffffc0) != t1 ||
        (s->post_tags[0] & 0xffffffc0) != pre || (s->post_tags[1] & 0xffffffc0) != t1 ||
        !s->iterations || s->next != s->first)
        errors |= PRESS_BAD_TAG;

    data_cache_hit_writeback(pressure_ram(store), 16);
    fence();
    const uint32_t addresses[] = {first, second, SCA_CPU_SINK};
    const uint32_t links[] = {s->second, s->first, 0x80000000u};
    for (unsigned i = 0; i < sizeof addresses / sizeof *addresses; ++i) {
        const volatile uint32_t *const ram = sca_ram(addresses[i]);
        if (ram[0] != links[i] || ram[1] != (store == addresses[i] ? s->iterations : 0) ||
            ram[2] != SCA_GUARD || ram[3] != (SCA_GUARD ^ addresses[i]))
            errors |= PRESS_BAD_BACKING;
    }
    *backing = sca_ram(store)[1];
    return errors;
}

static SCA_CODE void sca_finish_dp(struct sca_row *r, uint32_t expected_end)
{
    const uint32_t start = TICKS_READ();
    const uint32_t expected_mi = SCA_MI_SP | (r->live_dp ? MI_DP : 0);
    while (r->live_dp && TICKS_READ() - start < SCA_LIMIT &&
           (!(*mi & MI_DP) || dp[2] != expected_end)) {}
    r->settled_mi = *mi;
    r->start = dp[0];
    r->end = dp[1];
    r->current = dp[2];
    r->dpc_status = dp[3];
    const struct sca_clock *const s = &r->clock;
    if ((r->settled_mi & (SCA_MI_SP | MI_DP)) != expected_mi || r->start != PRESS_COMMAND ||
        r->end != expected_end || r->current != expected_end || r->dpc_status & (r->live_dp ? DPC_IDLE_MASK : SCA_IDLE_DPC) ||
        s->before_sp.value < PRESS_COMMAND || s->before_sp.value > expected_end ||
        s->current.value < s->before_sp.value || s->current.value > expected_end ||
        (s->before_sp.value | s->current.value) & 7)
        r->errors |= BAD_DMA;
    if (r->live_dp &&
        (s->observer ? !(s->dp_first.value & MI_DP) : s->dp_first.value != expected_end))
        r->errors |= BAD_IRQ;
    *sp_status = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR;
    *mi_mode = 0x800;
    fence();
    r->ack = *mi;
    if (r->ack & (SCA_MI_SP | MI_DP))
        r->errors |= BAD_IRQ;
}

static SCA_CODE void sca_stage_cpu(unsigned mode, uint32_t end, unsigned observer)
{
    const uint32_t second = mode == SCA_HOT ? SCA_CPU_HOT : SCA_CPU_ALIAS;
    const uint32_t store = mode == SCA_DIRTY ? second : SCA_CPU_SINK;
    sca_cpu_line(SCA_CPU_FIRST, second);
    sca_cpu_line(second, SCA_CPU_FIRST);
    sca_cpu_line(SCA_CPU_SINK, 0);
    sca_live = (struct sca_clock){
        .end = end,
        .first = 0x80000000u | SCA_CPU_FIRST, .second = 0x80000000u | second,
        .store = 0x80000000u | store, .observer = observer,
    };
}

static SCA_CODE void sca_trial(struct sca_row *r, const struct sca_packet *p)
{
    if (!quiet() || !texture_scanout_video(PRESS_SCAN, H_OPEN)) {
        r->errors |= BAD_SETUP;
        return;
    }
    r->setup = 1;
    if (!pressure_prime(true)) {
        r->errors |= BAD_SETUP;
        return;
    }
    r->setup = 2;
    r->errors |= sca_stage_rsp(r->dma);
    if (r->errors)
        return;
    r->setup = 3;
    dp[0] = PRESS_COMMAND;
    dp[1] = PRESS_COMMAND;
    fence();
    const uint32_t start = TICKS_READ();
    while ((dp[2] != PRESS_COMMAND || dp[3] & SCA_IDLE_DPC) && TICKS_READ() - start < SCA_LIMIT) {}
    r->start = dp[0];
    r->end = dp[1];
    r->current = dp[2];
    r->dpc_status = dp[3];
    r->settled_mi = *mi;
    if (r->current != PRESS_COMMAND || r->dpc_status & SCA_IDLE_DPC || r->settled_mi & (SCA_MI_SP | MI_DP)) {
        r->errors |= BAD_SETUP;
        return;
    }
    r->setup = 4;
    *sca_mi_mask = 0x556; /* MI.SP only. The IRQ observer reads unmasked MI bits. */
    fence();
    if (*sca_mi_mask != SCA_MI_SP) {
        r->errors |= BAD_SETUP;
        return;
    }

    r->setup = 5;
    r->sp_mem_before = sca_regs[0];
    r->sp_dram_before = sca_regs[1];
    r->sp_rd_before = sca_regs[2];
    r->sp_wr_before = sca_regs[3];
    sca_stage_cpu(r->mode, r->live_dp ? p->command_end : PRESS_COMMAND, r->observer);

    fence();
    r->ri_before = *(volatile const uint32_t *)FOOTPRINT_RI;
    ((void (*)(struct sca_clock *))(uintptr_t)ACCU_SCRATCH(cache_pressure_code))(&sca_live);
    r->clock = sca_live;
    const struct sca_clock *const s = &r->clock;
    r->sp_status = *sp_status;
    r->sp_pc = *sca_pc;
    r->sp_mem = sca_regs[0];
    r->sp_dram = sca_regs[1];
    r->sp_rd = sca_regs[2];
    r->sp_wr = sca_regs[3];
    r->sp_done = sca_dmem[SCA_RSP_DONE / 4];
    r->sp_sum = sca_dmem[SCA_RSP_SUM / 4];
    if ((r->sp_status & 15u) != 3 || r->sp_pc != p->sp_break + 4 || r->sp_done != SCA_DESCRIPTORS ||
        !(s->cause & 0x400) || (r->dma &&
        (r->sp_dram != SCA_DEST + (SCA_WRITES - 1) * SCA_DEST_STEP + SCA_LONG_BYTES ||
         r->sp_mem != SCA_RSP_WRITE_LOCAL + SCA_LONG_BYTES || r->sp_rd != 0xff8 || r->sp_wr != 0xff8)) ||
        (!r->dma && (r->sp_mem != r->sp_mem_before || r->sp_dram != r->sp_dram_before ||
                     r->sp_rd != r->sp_rd_before || r->sp_wr != r->sp_wr_before)))
        r->errors |= SCA_BAD_SP;
    if (s->stage != (r->live_dp ? 7 : 3) || s->previous != SCA_LINE - 2 || s->beam != SCA_LINE ||
        s->edge_hi - s->edge_lo >= 128 ||
        s->offer_lo - s->edge_hi < SCA_END_AGE || s->offer_lo - s->edge_hi >= SCA_END_AGE + 32 ||
        s->offer_hi - s->offer_lo >= 64 || s->release_hi - s->release_lo >= 64 ||
        s->release_lo - s->edge_hi < SCA_SP_AGE || s->release_lo - s->edge_hi >= SCA_SP_AGE + 32 ||
        s->before_sp.lo - s->offer_hi >= SCA_SP_AGE - SCA_END_AGE ||
        s->release_lo - s->before_sp.hi >= SCA_SP_AGE - SCA_PRE_AGE + 32 ||
        s->sp_first_hi - s->release_hi >= SCA_LIMIT || s->sp_first_hi - s->sp_last_lo >= 1024 ||
        s->current.lo - s->sp_first_hi >= 128 || s->current.hi - s->current.lo >= 128)
        r->errors |= BAD_PHASE;

    if (r->errors & SCA_BAD_SP) {
        *sp_status = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_BROKE;
        return;
    }
    sca_finish_dp(r, r->live_dp ? p->command_end : PRESS_COMMAND);

    r->ri_after = *(volatile const uint32_t *)FOOTPRINT_RI;
    r->vi_control = vi[0];
    r->vi_origin = vi[1];
    r->vi_width = vi[2];
    r->vi_h = vi[9];
    r->vi_v = vi[10];
    r->vi_x = vi[12];
    r->vi_y = vi[13];
    if (!(r->ri_before & r->ri_after & 0x20000) || r->vi_control != VI_CONTROL ||
        r->vi_origin != PRESS_SCAN || r->vi_width != PRESS_WIDTH || r->vi_h != H_OPEN ||
        r->vi_v != V_WINDOW || r->vi_x != 512 || r->vi_y != 1024 || !quiet())
        r->errors |= BAD_SETUP;

    r->errors |= sca_finish_cpu(&r->clock, r->mode, &r->cpu_backing);
    sca_payload(r);
    struct pressure_row surface = {.shape = r->live_dp ? PRESS_Z : PRESS_NOP};
    pressure_check_surface(&surface);
    r->errors |= surface.errors;
    r->color_hash = surface.color_hash;
    r->depth_hash = surface.depth_hash;
    r->color_touched = surface.color_touched;
    r->depth_touched = surface.depth_touched;
    r->surface_guards = surface.guards;
    r->command_hash = hash(sca_ram(PRESS_COMMAND), (p->command_end - PRESS_COMMAND) / 4);
    if (r->command_hash != p->rows[0].command_hash)
        r->errors |= BAD_PAIR;
}

static SCA_CODE void sca_check_pairs(struct sca_packet *p)
{
    struct count_window release[VISITS] = {{0, INT32_MAX}, {0, INT32_MAX}};
    for (unsigned i = 0; i < p->completed; ++i) {
        struct sca_row *const r = &p->rows[i];
        const struct sca_row *const baseline = &p->rows[r->live_dp ? SCA_OBSERVERS : 0];
        const struct sca_clock *const s = &r->clock;
        if (r->color_hash != baseline->color_hash || r->depth_hash != baseline->depth_hash ||
            (r->dma && r->output_hash != p->rows[0].output_hash))
            r->errors |= BAD_PAIR;
        struct count_window *const aperture = &release[r->visit];
        const int32_t lo = s->release_lo - s->edge_hi, hi = s->release_hi - s->edge_lo;
        if (lo > aperture->lo)
            aperture->lo = lo;
        if (hi < aperture->hi)
            aperture->hi = hi;
        p->errors |= r->errors;
    }
    for (unsigned visit = 0; visit < VISITS; ++visit)
        if (release[visit].lo > release[visit].hi)
            p->errors |= BAD_PHASE;
}

static SCA_CODE void raster_sustained_rsp(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    const uint32_t status = C0_STATUS();
    C0_WRITE_STATUS(status & ~1u);

    struct pressure_row list = {.shape = PRESS_Z};
    pressure_list(&list);
    struct sca_packet *const p = &sca_report;
    *p = (struct sca_packet){
        .magic = SCA_MAGIC, .version = 1, .count = SCA_VISITS, .stride = sizeof(struct sca_row),
        .source = SCA_SOURCE, .dest = SCA_DEST, .source_step = SCA_SOURCE_STEP, .dest_step = SCA_DEST_STEP,
        .groups = SCA_GROUPS, .descriptors = SCA_DESCRIPTORS,
        .command = PRESS_COMMAND, .command_end = PRESS_COMMAND + list.command_bytes,
        .color = PRESS_COLOR, .depth = PRESS_DEPTH, .scan = PRESS_SCAN, .texture = PRESS_TEXTURE,
        .code = PhysicalAddr(ACCU_SCRATCH(cache_pressure_code)), .live = PhysicalAddr(&sca_live),
        .sp_pc = SCA_RSP_PC, .sp_break = SCA_RSP_PC + 4 * (accu_sustained_rsp_break - accu_sustained_rsp),
        .cpu_first = SCA_CPU_FIRST, .cpu_hot = SCA_CPU_HOT, .cpu_alias = SCA_CPU_ALIAS, .cpu_sink = SCA_CPU_SINK,
        .beam = SCA_LINE, .end_age = SCA_END_AGE, .release_age = SCA_SP_AGE,
    };
    uint32_t *const texture = pressure_ram(PRESS_TEXTURE);
    uint32_t *const scan = pressure_ram(PRESS_SCAN);
    for (unsigned i = 0; i < 16; ++i)
        texture[i] = 0xd687d687;
    for (unsigned i = 0; i < PRESS_PIXELS / 2; ++i)
        scan[i] = 0x39cf39cf;
    data_cache_hit_writeback(texture, 64);
    data_cache_hit_writeback(scan, PRESS_PIXELS * 2);
    p->scan_hash = hash(UncachedAddr(scan), PRESS_PIXELS / 2);
    accu_install_code(ACCU_SCRATCH(cache_pressure_code), accu_sustained_cpu, SCA_CODE_BYTES);

    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned i = 0; i < SCA_ARMS; ++i) {
            const unsigned index = visit ? SCA_ARMS - 1 - i : i;
            struct sca_row *const r = &p->rows[p->completed++];
            r->visit = visit;
            r->arm = index;
            r->dma = index < SCA_DMA_ARMS;
            r->observer = index % SCA_OBSERVERS;
            r->mode = r->dma ? index / (2 * SCA_OBSERVERS) : SCA_HOT;
            r->live_dp = r->dma && index / SCA_OBSERVERS % 2;
            sca_trial(r, p);
            p->errors |= r->errors;
            if (r->errors & (BAD_SETUP | SCA_BAD_SP | BAD_DMA | BAD_IRQ))
                goto done;
        }
    sca_check_pairs(p);
done:
    if (hash(UncachedAddr(scan), PRESS_PIXELS / 2) != p->scan_hash ||
        hash(sca_ram(PRESS_COMMAND), list.command_bytes / 4) != list.command_hash)
        p->errors |= BAD_RENDER;
    C0_WRITE_STATUS(status);
    accu_probe_capture(ACCU_RDP_SECOND_YIELD_PUBLICATION, p,
                       offsetof(struct sca_packet, rows) + p->completed * sizeof(struct sca_row));
    accu_exact(result, p->errors, 0);
}

#undef SCA_CODE
