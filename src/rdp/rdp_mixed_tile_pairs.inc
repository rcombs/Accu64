#include "rdp_mixed_tile_pairs_layout.h"

#define PTP2_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.124.mixed_tile_pairs")))
#define PTP2_CONST __attribute__((section(".rodata.accu64.after_scopes.final.124.mixed_tile_pairs_c")))

enum {
    PTP2_PARKED, PTP2_LOCAL, PTP2_MIXED, PTP2_BASE_ARMS,
    PTP2_WARM_PARKED = PTP2_BASE_ARMS, PTP2_CLEAN_PARKED,
    PTP2_WARM_MIXED, PTP2_CLEAN_MIXED, PTP2_MODES,
};
enum {
    PTP2_CURRENT, PTP2_TERMINAL, PTP2_MI, PTP2_CADENCE,
    PTP2_MAGIC = 0x50545032,
    PTP2_GROUPS = 24, PTP2_GROUP_WORDS = 14 + 2 * PTP_TRIANGLE_WORDS,
    PTP2_WORDS = PTP2_GROUPS * PTP2_GROUP_WORDS + 2,
    PTP2_COMMAND = 0x1b0000, PTP2_TEXTURE = 0x1b41c0,
    PTP2_RSP_SOURCE = 0x1c0040, PTP2_RSP_DEST = 0x1c4000, PTP2_DEST_STRIDE = 0x1000,
    PTP2_CODE_ADDRESS = 0x1e0000, PTP2_CODE_BYTES = 0x400,
    PTP2_CPU_DEMAND = 0x1e2000, PTP2_CPU_VICTIM = 0x1e4000, PTP2_LIVE_ADDRESS = 0x1ed200,
    PTP2_RSP_PC = 0x500, PTP2_READ_BYTES = 320, PTP2_WRITE_BYTES = 544,
    PTP2_GUARD = 0x91cc4afe, PTP2_UNWRITTEN = 0x71513903,
};
static const unsigned ptp2_cuts[] PTP2_CONST = {768, 3072, 16000, 32000, 48000, 60000};
/* Both directions are interleaved, including in the short bursts. */
static const int ptp2_lengths[] PTP2_CONST = {
      32, -32, 64, -80,  32, -32, 320, -272,  80, -32,
      32, -32, 64, -80,  32, -32, 320,  -80,  80, -32,
      32, -32, 64, -80,  32, -32, 320, -272,  80, -32,
      32, -32, 64, -80,  32,  32, 320, -544,  80,  64, 32,
};
enum {
    PTP2_CUTS = sizeof ptp2_cuts / sizeof *ptp2_cuts,
    PTP2_DESCS = sizeof ptp2_lengths / sizeof *ptp2_lengths,
    PTP2_OBSERVERS = PTP2_CUTS + 2 + PTP2_ROUNDS,
    PTP2_CPU_OBSERVERS = 4,
    PTP2_BASE_VISITS = PTP2_BASE_ARMS * PTP2_OBSERVERS - PTP2_ROUNDS,
    PTP2_ARMS = PTP2_BASE_VISITS + (PTP2_MODES - PTP2_BASE_ARMS) * PTP2_CPU_OBSERVERS,
    PTP2_VISITS = VISITS * PTP2_ARMS,
};

struct ptp2_tap { uint32_t lo, value, hi; };
struct ptp2_sample {
    uint32_t end, release_value, age, address, mask, value;
    uint32_t beam_before, beam_after, edge_lo, edge_hi;
    uint32_t offer_lo, offer_hi, release_lo, release_hi;
    struct ptp2_tap negative, sample;
    uint32_t beam, cpu_seed, cpu_pointer, cpu_first_lo, cpu_first_hi, cpu_last_lo, cpu_last_hi;
    uint32_t cpu_open_tag, cpu_close_tag;
};
struct ptp2_row {
    uint32_t visit, arm, observer, slot, errors;
    struct ptp2_sample run;
    uint32_t ri_before, ri_after, tmem_before, tmem_after;
    uint32_t final_start, final_end, final_current, dpc_status, raw_mi, ack_mi;
    uint32_t sp_status, sp_address, sp_read_len, sp_write_len;
    uint32_t reads, writes, sum, dma_errors, write_hash;
    uint32_t color_hash, touched, red_tiles, green_tiles, texture_hash, command_hash;
    uint32_t control, origin, width, h_start, v_start, x_scale, y_scale;
    uint32_t ai_len, ai_status, pi_status, si_status;
};
struct ptp2_packet {
    uint32_t magic, version, completed, errors, stride, count;
    uint32_t command, end, texture, color, scan, sp_source, sp_dest, sampler;
    uint32_t groups, group_bytes, texture_bytes, dxt, rounds, descriptors, pace, rsp_pc;
    uint32_t command_hash, texture_hash, scan_hash;
    uint32_t cpu_demand, cpu_victim, cpu_lines, cpu_start, cpu_step;
    struct ptp2_row rows[PTP2_VISITS];
};

#define ptp2_report (*(struct ptp2_packet *)ACCU_SCRATCH(probe_packet))
extern const uint32_t accu_ptp2_cpu[], accu_ptp2_cpu_end[], accu_ptp2_rsp[], accu_ptp2_rsp_end[];

_Static_assert(sizeof(struct ptp2_sample) == PTP2_SAMPLE_BYTES &&
    offsetof(struct ptp2_sample, edge_lo) == PTP2_EDGE + 8 &&
    offsetof(struct ptp2_sample, offer_lo) == PTP2_OFFER &&
    offsetof(struct ptp2_sample, release_lo) == PTP2_RELEASE &&
    offsetof(struct ptp2_sample, negative) == PTP2_LAST &&
    offsetof(struct ptp2_sample, sample) == PTP2_SAMPLE &&
    offsetof(struct ptp2_sample, beam) == PTP2_BEAM &&
    offsetof(struct ptp2_sample, cpu_seed) == PTP2_CPU_SEED &&
    offsetof(struct ptp2_sample, cpu_pointer) == PTP2_CPU_POINTER &&
    offsetof(struct ptp2_sample, cpu_first_lo) == PTP2_CPU_FIRST &&
    offsetof(struct ptp2_sample, cpu_last_lo) == PTP2_CPU_LAST &&
    offsetof(struct ptp2_sample, cpu_open_tag) == PTP2_CPU_OPEN_TAG &&
    offsetof(struct ptp2_sample, cpu_close_tag) == PTP2_CPU_CLOSE_TAG, "PTP2 sampler ABI");
_Static_assert(offsetof(struct ptp2_packet, rows) == 120 &&
    sizeof(struct ptp2_row) == 280 && sizeof ptp2_report < ACCU_probe_packet_BYTES, "PTP2 packet ABI");
_Static_assert(PTP2_GROUP_WORDS * 4 == 376 && PTP2_DESCS == 41 &&
    PTP2_DESCRIPTORS + (PTP2_DESCS + 1) * PTP2_ROUNDS * 8 < PTP2_LOCAL_READ - 4 &&
    PTP2_LOCAL_READ + PTP2_READ_BYTES + 4 < PTP2_LOCAL_WRITE - 4 &&
    PTP2_LOCAL_WRITE + PTP2_WRITE_BYTES + 4 < 4096, "PTP2 packed DMEM layout");
_Static_assert(PTP2_COMMAND + PTP2_WORDS * 4 < PTP2_TEXTURE - 8 &&
    PTP2_TEXTURE + LB_LONG_BYTES + 8 < PTP2_RSP_SOURCE - 4 &&
    PTP2_RSP_SOURCE + PTP2_READ_BYTES + 4 < PTP2_RSP_DEST &&
    PTP2_RSP_DEST + PTP2_ROUNDS * PTP2_DEST_STRIDE < (ACCU_SCRATCH_BASE & 0x1fffffffu) + PRIMER_OFFSET &&
    (ACCU_SCRATCH_BASE & 0x1fffffffu) + PRIMER_OFFSET + FOOTPRINT_FILL_COMMANDS * 8 < PTP2_CODE_ADDRESS &&
    PTP2_CODE_ADDRESS + PTP2_CODE_BYTES <= PTP2_CPU_DEMAND &&
    PTP2_CPU_VICTIM - PTP2_CPU_DEMAND == 8192 &&
    PTP2_CPU_LINES * PTP2_CPU_STRIDE == 4096 &&
    PTP2_CPU_VICTIM + PTP2_CPU_LINES * PTP2_CPU_STRIDE < PTP2_LIVE_ADDRESS &&
    (PTP2_LIVE_ADDRESS & 0x1fff) > PTP2_CPU_LINES * PTP2_CPU_STRIDE &&
    PTP2_LIVE_ADDRESS + PTP2_SAMPLE_BYTES < (ACCU_SCRATCH_BASE & 0x1fffffffu) + SCAN_OFFSET &&
    PTP_COLOR >= ACCU_EXPANSION_FIXTURE_BASE, "PTP2 disjoint RDRAM regions");

static inline uint32_t ptp2_read_word(unsigned i)
{
    return 0xa61f8d31 ^ (i * 0x01002041u);
}

static PTP2_CODE uint32_t ptp2_texture(void)
{
    volatile uint32_t *const tex = sca_ram(PTP2_TEXTURE);
    const unsigned words = LB_LONG_BYTES / 4;
    data_cache_hit_writeback_invalidate(pressure_ram(PTP2_TEXTURE - 16), LB_LONG_BYTES + 32);
    tex[-2] = tex[-1] = tex[words] = tex[words + 1] = LB_SOURCE_GUARD;
    for (unsigned i = 0; i < words; ++i)
        tex[i] = i < 2 ? 0xffffffffu : (i + 1) * 0x13579bdfu;
    return hash(tex, words);
}

static PTP2_CODE uint32_t ptp2_list(void)
{
    uint32_t *const list = pressure_ram(PTP2_COMMAND);
    memset(list, 0, PTP2_WORDS * 4);
    for (unsigned i = 0; i < PTP2_GROUPS; ++i) {
        const unsigned tile = i % PTP_LONG;
        const unsigned x = PTP_X + tile % PTP_COLUMNS * PTP_WIDTH;
        const unsigned y = PTP_Y + tile / PTP_COLUMNS * PTP_ROWS;
        uint32_t *const out = list + i * PTP2_GROUP_WORDS;
        out[0] = 0xfd100000;
        out[1] = PTP2_TEXTURE;
        out[2] = 0xf5100000;
        out[3] = 0x07000000;
        out[4] = 0xe6000000;
        out[6] = 0xf3000000;
        out[7] = 0x07000000 | ((LB_LONG_BYTES / 2 - 1) << 12) | LB_LONG_DXT;
        out[8] = 0xe7000000;
        out[10] = 0xf5100400;
        out[11] = 0x00080200;
        out[12] = 0xf2000000;
        out[13] = 0x0001c01c;
        ptp_triangle(out + 14, x, y, !(i & 1), true);
        ptp_triangle(out + 14 + PTP_TRIANGLE_WORDS, x, y, i & 1, true);
    }
    list[PTP2_WORDS - 2] = 0xe9000000;
    data_cache_hit_writeback_invalidate(list, PTP2_WORDS * 4);
    return hash(UncachedAddr(list), PTP2_WORDS);
}
static PTP2_CODE bool ptp2_prime(uint32_t *primer_hash)
{
    const unsigned height = PTP_HEIGHT;
    const uint32_t extent = (((PTP_PITCH - 1) * 4) << 12) | ((height - 1) * 4);
    const uint64_t combiner = RDPQ_COMBINER_TEX_SHADE;
    const uint32_t commands[] = {
        0xe7000000, 0, 0xed000000, (PTP_PITCH * 4 << 12) | height * 4,
        0xef300000, 0, PTP_RGBA16, PTP_COLOR,
        0xf7000000, BG * 0x10001u, 0xf6000000 | extent, 0,
        0xe7000000, 0, 0xef882c3f, MTE_RENDER_MODE,
        0xfd100000, PTP2_TEXTURE, 0xf5100000, 0x07000000,
        0xe6000000, 0, 0xf3000000, 0x07000000 | ((LB_LONG_BYTES / 2 - 1) << 12) | LB_LONG_DXT,
        0xe7000000, 0, 0xf5100400, 0x00080200, 0xf2000000, 0x0001c01c,
        0xfc000000 | ((combiner >> 32) & 0xffffff), (uint32_t)combiner, 0xe9000000, 0,
    };
    _Static_assert(sizeof commands <= FOOTPRINT_FILL_COMMANDS * 8, "PTP2 primer capacity");
    uint16_t *const color = footprint_surface(PTP_COLOR);
    data_cache_hit_writeback_invalidate(color, (PTP_PITCH * height + 2 * GUARDS) * 2);
    volatile uint16_t *const c = UncachedAddr(color);
    for (unsigned i = 0; i < GUARDS; ++i)
        c[i] = c[GUARDS + PTP_PITCH * height + i] = GUARD;
    memcpy(PRIMER, commands, sizeof commands);
    data_cache_hit_writeback(PRIMER, sizeof commands);
    *primer_hash = hash(UncachedAddr(PRIMER), sizeof commands / 4);
    fence();
    dp[0] = PhysicalAddr(PRIMER);
    dp[1] = PhysicalAddr(PRIMER) + sizeof commands;
    fence();
    if (!accu_rdp_wait_dp())
        return false;
    *mi_mode = 0x800;
    fence();
    return !(*mi & MI_DP) && dp[2] == PhysicalAddr(PRIMER) + sizeof commands &&
           !(dp[3] & (DPC_IDLE_MASK | MTC_TMEM_BUSY)) && c[GUARDS] == BG;
}

/* Reserve guard words on both sides and keep each write in a single 2 KiB row. */
static inline uint32_t ptp2_write_position(uint32_t previous_end, unsigned bytes)
{
    uint32_t address = (previous_end + 8 + 15) & ~15u;
    if ((address & 0x7ff) + bytes + 4 > 0x800)
        address = ((address + 0x7ff) & ~0x7ffu) + 16;
    return address;
}

static bool ptp2_mixed(unsigned arm)
{
    return arm == PTP2_MIXED || arm >= PTP2_WARM_MIXED;
}

static bool ptp2_runs_worker(unsigned arm)
{
    return arm == PTP2_LOCAL || ptp2_mixed(arm);
}

static PTP2_CODE void ptp2_seed_cpu(void)
{
    data_cache_hit_writeback_invalidate(pressure_ram(PTP2_CPU_DEMAND), PTP2_CPU_LINES * PTP2_CPU_STRIDE);
    data_cache_hit_writeback_invalidate(pressure_ram(PTP2_CPU_VICTIM), PTP2_CPU_LINES * PTP2_CPU_STRIDE);
    for (unsigned i = 0; i < PTP2_CPU_LINES; ++i) {
        const uint32_t offset = i * PTP2_CPU_STRIDE;
        const uint32_t next = 0x80000000u | (PTP2_CPU_DEMAND +
            (i + 1) % PTP2_CPU_LINES * PTP2_CPU_STRIDE);
        *sca_ram(PTP2_CPU_DEMAND + offset) = next;
        *sca_ram(PTP2_CPU_VICTIM + offset) = next;
    }
}

static PTP2_CODE bool ptp2_stage(unsigned arm)
{
    volatile uint32_t *const source = sca_ram(PTP2_RSP_SOURCE);
    volatile uint32_t *const local_read = sca_dmem + PTP2_LOCAL_READ / 4;
    volatile uint32_t *const local_write = sca_dmem + PTP2_LOCAL_WRITE / 4;
    volatile uint32_t *const dest = sca_ram(PTP2_RSP_DEST);
    source[-1] = source[PTP2_READ_BYTES / 4] = PTP2_GUARD;
    local_read[-1] = local_read[PTP2_READ_BYTES / 4] = PTP2_GUARD;
    local_write[-1] = local_write[PTP2_WRITE_BYTES / 4] = PTP2_GUARD;
    for (unsigned i = 0; i < PTP2_READ_BYTES / 4; ++i) {
        source[i] = ptp2_read_word(i);
        local_read[i] = ptp2_mixed(arm) ? PTP2_UNWRITTEN : ptp2_read_word(i);
    }
    for (unsigned i = 0; i < PTP2_WRITE_BYTES / 4; ++i)
        local_write[i] = sca_write_word(i);
    for (unsigned i = 0; i < PTP2_ROUNDS * PTP2_DEST_STRIDE / 4; ++i)
        dest[i] = PTP2_UNWRITTEN;
    volatile uint32_t *descriptor = sca_dmem + PTP2_DESCRIPTORS / 4;
    for (unsigned round = 0; round < PTP2_ROUNDS; ++round) {
        const uint32_t base = PTP2_RSP_DEST + round * PTP2_DEST_STRIDE;
        uint32_t end = base;
        for (unsigned i = 0; i < PTP2_DESCS; ++i) {
            const int bytes = ptp2_lengths[i];
            uint32_t address = PTP2_RSP_SOURCE;
            if (bytes < 0) {
                address = ptp2_write_position(end, -bytes);
                end = address - bytes + 4;
                if (end > base + PTP2_DEST_STRIDE)
                    return false;
                volatile uint32_t *const write = sca_ram(address);
                write[-1] = write[-bytes / 4] = PTP2_GUARD;
            }
            *descriptor++ = address;
            *descriptor++ = bytes;
        }
        *descriptor++ = 0;
        *descriptor++ = 0;
    }
    sca_dmem[PTP2_ENABLE / 4] = ptp2_mixed(arm);
    sca_dmem[PTP2_RD_COUNT / 4] = sca_dmem[PTP2_WR_COUNT / 4] = sca_dmem[PTP2_SUM / 4] = 0;
    *sca_pc = PTP2_RSP_PC;
    sca_regs[0] = PTP2_LOCAL_READ;
    sca_regs[1] = PTP2_RSP_SOURCE;
    *sp_status = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_INTR |
        SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_SSTEP | SP_WSTATUS_CLEAR_INTR_BREAK |
        SP_WSTATUS_CLEAR_SIG0 | (SP_WSTATUS_CLEAR_SIG0 << 2) |
        (SP_WSTATUS_CLEAR_SIG0 << 4) | (SP_WSTATUS_CLEAR_SIG0 << 6);
    fence();
    return quiet() && !(*mi & SCA_MI_SP);
}

static PTP2_CODE void ptp2_dma_check(struct ptp2_row *row)
{
    const bool mixed = ptp2_mixed(row->arm);
    const volatile uint32_t *const source = sca_ram(PTP2_RSP_SOURCE);
    const volatile uint32_t *const read = sca_dmem + PTP2_LOCAL_READ / 4;
    const volatile uint32_t *const write = sca_dmem + PTP2_LOCAL_WRITE / 4;
    unsigned bad = source[-1] != PTP2_GUARD || source[PTP2_READ_BYTES / 4] != PTP2_GUARD ||
        read[-1] != PTP2_GUARD || read[PTP2_READ_BYTES / 4] != PTP2_GUARD ||
        write[-1] != PTP2_GUARD || write[PTP2_WRITE_BYTES / 4] != PTP2_GUARD;
    for (unsigned i = 0; i < PTP2_READ_BYTES / 4; ++i)
        bad += read[i] != ptp2_read_word(i) || source[i] != ptp2_read_word(i);
    for (unsigned i = 0; i < PTP2_WRITE_BYTES / 4; ++i)
        bad += write[i] != sca_write_word(i);

    unsigned reads = 0, writes = 0;
    uint32_t sum = 0;
    for (unsigned round = 0; round < PTP2_ROUNDS; ++round) {
        const uint32_t base = PTP2_RSP_DEST + round * PTP2_DEST_STRIDE;
        uint32_t end = base;
        for (unsigned i = 0; i < PTP2_DESCS; ++i) {
            const int bytes = ptp2_lengths[i];
            if (bytes > 0) {
                ++reads;
                sum += ptp2_read_word(bytes / 4 - 1);
                continue;
            }
            const uint32_t address = ptp2_write_position(end, -bytes);
            const volatile uint32_t *const data = sca_ram(address);
            for (; end < address - 4; end += 4)
                bad += *sca_ram(end) != PTP2_UNWRITTEN;
            bad += data[-1] != PTP2_GUARD || data[-bytes / 4] != PTP2_GUARD;
            for (unsigned j = 0; j < -bytes / 4; ++j)
                bad += data[j] != (mixed ? sca_write_word(j) : PTP2_UNWRITTEN);
            end = address - bytes + 4;
            ++writes;
        }
        for (; end < base + PTP2_DEST_STRIDE; end += 4)
            bad += *sca_ram(end) != PTP2_UNWRITTEN;
    }

    const bool ran = ptp2_runs_worker(row->arm);
    row->reads = sca_dmem[PTP2_RD_COUNT / 4];
    row->writes = sca_dmem[PTP2_WR_COUNT / 4];
    row->sum = sca_dmem[PTP2_SUM / 4];
    row->write_hash = hash(sca_ram(PTP2_RSP_DEST), PTP2_ROUNDS * PTP2_DEST_STRIDE / 4);
    row->dma_errors = bad;
    if (bad || row->reads != (ran ? reads : 0) || row->writes != (ran ? writes : 0) ||
        row->sum != (ran ? sum : 0) || !!(row->sp_status & 2) != ran)
        row->errors |= BAD_DMA;
}

static PTP2_CODE void ptp2_trial(struct ptp2_row *row, const struct ptp2_packet *p)
{
    struct ptp2_sample *const run = (void *)(0x80000000u | PTP2_LIVE_ADDRESS);
    *run = (struct ptp2_sample){0};
    const bool cpu = row->arm >= PTP2_BASE_ARMS;
    const bool clean = row->arm == PTP2_CLEAN_PARKED || row->arm == PTP2_CLEAN_MIXED;
    uint32_t primer_hash;
    if (!quiet() || !ptp2_prime(&primer_hash) || !ptp2_stage(row->arm)) {
        row->errors |= BAD_SETUP;
        return;
    }
    run->end = p->end;
    run->release_value = ptp2_runs_worker(row->arm) ? SP_WSTATUS_CLEAR_HALT : SP_WSTATUS_SET_HALT;
    run->age = row->observer == PTP2_CURRENT ? ptp2_cuts[row->slot] : 768;
    run->address = 0xa4100008;
    if (row->observer == PTP2_TERMINAL) {
        run->mask = ~0u;
        run->value = p->end;
    } else if (row->observer == PTP2_MI) {
        run->address = 0xa4300008;
        run->mask = run->value = MI_DP;
    } else if (row->observer == PTP2_CADENCE) {
        run->address = 0xa4040010;
        run->mask = run->value = SP_STATUS_SIG0 << row->slot;
        run->age = 9000 * (row->slot + 1);
    }
    if (cpu) {
        run->cpu_seed = 0x80000000u | (clean ? PTP2_CPU_VICTIM : PTP2_CPU_DEMAND);
        run->cpu_pointer = 0x80000000u | PTP2_CPU_DEMAND;
        if (row->observer != PTP2_CURRENT)
            run->age = 36000;
    }
    row->ri_before = *(volatile uint32_t *)FOOTPRINT_RI;
    row->tmem_before = dp[MTC_TMEM_COUNTER];
    dp[0] = p->command;
    fence();
    ((void (*)(struct ptp2_sample *))(uintptr_t)(PTP2_CODE_ADDRESS | 0x80000000u))(run);
    row->run = *run;
    if (!run->offer_hi) {
        row->errors |= BAD_PHASE;
        return;
    }
    /* Let both engines settle without adding an observer in the measured window. */
    while (TICKS_READ() - run->offer_hi < PTP2_LIMIT) {}
    row->final_start = dp[0];
    row->final_end = dp[1];
    row->final_current = dp[2];
    row->dpc_status = dp[3];
    row->raw_mi = *mi;
    row->tmem_after = dp[MTC_TMEM_COUNTER];
    row->sp_status = *sp;
    row->sp_address = sca_regs[1];
    row->sp_read_len = sca_regs[2];
    row->sp_write_len = sca_regs[3];
    row->ri_after = *(volatile uint32_t *)FOOTPRINT_RI;
    row->control = vi[0];
    row->origin = vi[1];
    row->width = vi[2];
    row->h_start = vi[9];
    row->v_start = vi[10];
    row->x_scale = vi[12];
    row->y_scale = vi[13];
    row->ai_len = ai[1];
    row->ai_status = ai[3];
    row->pi_status = *pi;
    row->si_status = *si;
    *mi_mode = 0x800;
    fence();
    row->ack_mi = *mi;
    if (row->final_start != p->command || row->final_end != p->end || row->final_current != p->end ||
        (row->dpc_status & (DPC_IDLE_MASK | MTC_TMEM_BUSY)) || !quiet())
        row->errors |= BAD_DMA;
    if (!(row->raw_mi & MI_DP) || (row->raw_mi & SCA_MI_SP) ||
        (row->ack_mi & (MI_DP | SCA_MI_SP)))
        row->errors |= BAD_IRQ;
    if ((run->sample.value & run->mask) != run->value ||
        row->control != VI_CONTROL || row->origin != p->scan || row->width != PTP_PITCH ||
        row->h_start != H_OPEN || row->v_start != V_WINDOW || row->x_scale != 512 || row->y_scale != 1024)
        row->errors |= BAD_PHASE;
    if (row->observer == PTP2_CURRENT && (run->sample.value < p->command ||
        run->sample.value > p->end || (run->sample.value & 7)))
        row->errors |= BAD_DMA;
    if (cpu) {
        const uint32_t tag = ((clean ? PTP2_CPU_VICTIM : PTP2_CPU_DEMAND) >> 12) << 8;
        if (run->cpu_pointer != (0x80000000u | PTP2_CPU_DEMAND) ||
            (run->cpu_open_tag & 0xffffff80u) != (tag | 0x80) ||
            (run->cpu_close_tag & 0xffffff80u) != (((PTP2_CPU_DEMAND >> 12) << 8) | 0x80) ||
            !run->cpu_first_hi || !run->cpu_last_hi)
            row->errors |= BAD_DMA;
    }
    if (row->errors & (BAD_DMA | BAD_IRQ))
        return;

    struct ptp_row drawing = {.sample.run = {.arm = PTP_POPULATED, .groups = PTP_LONG}};
    ptp_render(&drawing);
    row->color_hash = drawing.sample.run.color_hash;
    row->touched = drawing.sample.run.color_touched;
    row->red_tiles = drawing.red_tiles;
    row->green_tiles = drawing.green_tiles;
    row->errors |= drawing.sample.run.errors;
    const volatile uint32_t *const tex = sca_ram(PTP2_TEXTURE);
    row->texture_hash = hash(tex, LB_LONG_BYTES / 4);
    row->command_hash = hash(sca_ram(PTP2_COMMAND), PTP2_WORDS);
    if (row->texture_hash != p->texture_hash || row->command_hash != p->command_hash ||
        tex[-2] != LB_SOURCE_GUARD || tex[-1] != LB_SOURCE_GUARD ||
        tex[LB_LONG_BYTES / 4] != LB_SOURCE_GUARD || tex[LB_LONG_BYTES / 4 + 1] != LB_SOURCE_GUARD)
        row->errors |= BAD_RENDER;
    ptp2_dma_check(row);
}

static PTP2_CODE void raster_mixed_tile_pairs(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    const uint32_t status = C0_STATUS();
    C0_WRITE_STATUS(status & ~1u);
    struct ptp2_packet *const p = &ptp2_report;
    *p = (struct ptp2_packet){
        .magic = PTP2_MAGIC, .version = 1, .stride = sizeof(struct ptp2_row), .count = PTP2_VISITS,
        .command = PTP2_COMMAND, .end = PTP2_COMMAND + PTP2_WORDS * 4, .texture = PTP2_TEXTURE,
        .color = PTP_COLOR, .scan = PhysicalAddr(SCAN), .sp_source = PTP2_RSP_SOURCE,
        .sp_dest = PTP2_RSP_DEST, .sampler = PTP2_CODE_ADDRESS | 0x80000000u,
        .groups = PTP2_GROUPS, .group_bytes = PTP2_GROUP_WORDS * 4, .texture_bytes = LB_LONG_BYTES,
        .dxt = LB_LONG_DXT, .rounds = PTP2_ROUNDS, .descriptors = PTP2_DESCS,
        .pace = PTP2_PACE, .rsp_pc = PTP2_RSP_PC,
        .cpu_demand = PTP2_CPU_DEMAND, .cpu_victim = PTP2_CPU_VICTIM, .cpu_lines = PTP2_CPU_LINES,
        .cpu_start = PTP2_CPU_START, .cpu_step = PTP2_CPU_STEP,
    };
    const unsigned cpu_bytes = (accu_ptp2_cpu_end - accu_ptp2_cpu) * 4;
    const unsigned rsp_words = accu_ptp2_rsp_end - accu_ptp2_rsp;
    if (cpu_bytes > PTP2_CODE_BYTES || PTP2_RSP_PC + rsp_words * 4 > 4096) {
        p->errors |= BAD_SETUP;
        goto done;
    }
    narrow_seed();
    p->texture_hash = ptp2_texture();
    p->command_hash = ptp2_list();
    ptp2_seed_cpu();
    data_cache_hit_writeback_invalidate(pressure_ram(PTP2_RSP_SOURCE - 16), PTP2_READ_BYTES + 32);
    data_cache_hit_writeback_invalidate(pressure_ram(PTP2_RSP_DEST), PTP2_ROUNDS * PTP2_DEST_STRIDE);
    p->scan_hash = hash(UncachedAddr(SCAN), SCAN_WORDS);
    if (!texture_scanout_video(p->scan, H_OPEN)) {
        p->errors |= BAD_SETUP;
        goto done;
    }
    accu_install_code(pressure_ram(PTP2_CODE_ADDRESS), accu_ptp2_cpu, cpu_bytes);
    volatile uint32_t *const imem = (void *)(0xa4001000u + PTP2_RSP_PC);
    for (unsigned i = 0; i < rsp_words; ++i)
        imem[i] = accu_ptp2_rsp[i];
    const unsigned parked = PTP2_OBSERVERS - PTP2_ROUNDS;
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned i = 0; i < PTP2_ARMS; ++i) {
            const unsigned index = visit ? PTP2_ARMS - 1 - i : i;
            unsigned slot = index;
            unsigned arm = PTP2_PARKED;
            if (index >= PTP2_BASE_VISITS) {
                slot = PTP2_CUTS - 2 + (index - PTP2_BASE_VISITS) % PTP2_CPU_OBSERVERS;
                arm = PTP2_BASE_ARMS + (index - PTP2_BASE_VISITS) / PTP2_CPU_OBSERVERS;
            } else if (index >= parked) {
                slot = (index - parked) % PTP2_OBSERVERS;
                arm = PTP2_LOCAL + (index - parked) / PTP2_OBSERVERS;
            }
            struct ptp2_row *const row = &p->rows[p->completed++];
            *row = (struct ptp2_row){
                .visit = visit,
                .arm = arm,
                .observer = slot < PTP2_CUTS ? PTP2_CURRENT : slot < PTP2_CUTS + 2 ?
                    PTP2_TERMINAL + slot - PTP2_CUTS : PTP2_CADENCE,
                .slot = slot < PTP2_CUTS + 2 ? slot : slot - PTP2_CUTS - 2,
            };
            ptp2_trial(row, p);
            if (!row->errors && row->color_hash != p->rows[0].color_hash)
                row->errors |= BAD_PAIR;
            p->errors |= row->errors;
            if (row->errors & (BAD_SETUP | BAD_DMA | BAD_IRQ) || !row->run.offer_hi)
                goto done;
        }
    if (hash(UncachedAddr(SCAN), SCAN_WORDS) != p->scan_hash)
        p->errors |= BAD_RENDER;
done:
    C0_WRITE_STATUS(status);
    accu_probe_capture(ACCU_RDP_SECOND_YIELD_PUBLICATION, p,
        offsetof(struct ptp2_packet, rows) + p->completed * sizeof(struct ptp2_row));
    accu_exact(result, p->errors, 0);
}

#undef PTP2_CONST
#undef PTP2_CODE
