#include "rsp_descriptor_contention_layout.h"

#define SDC_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.108.sp_descriptors")))
#define SDC_DATA __attribute__((section(".rodata.accu64.after_scopes.final.108.sp_descriptors")))

enum {
    SDC_LOCAL, SDC_READ, SDC_WRITE_SHORT, SDC_WRITE_LONG, SDC_WRITE_SPLIT,
    SDC_WRITE_88, SDC_WRITE_128, SDC_WRITE_136, SDC_LOCAL_QUEUED, SDC_WRITE_QUEUED,
    SDC_PROFILES = SDC_WRITE_SPLIT + 1, SDC_DRAIN_PROFILES = SDC_WRITE_QUEUED + 1,
    SDC_MAGIC = 0x53444331, /* SDC1 */
    SDC_DRAIN_MAGIC = 0x53444332, /* SDC2 */
    SDC_CPU_MODES = 2,
    SDC_DRAIN_ROWS = VISITS * 2 * SDC_DRAIN_PROFILES * SDC_CPU_MODES,
};

static const unsigned sdc_sizes[SDC_DRAIN_PROFILES] SDC_DATA = {
    0, SCA_READ_BYTES, SCA_SHORT_BYTES, SCA_LONG_BYTES, SCA_LONG_BYTES,
    SDC_HALF_BYTES, 128, 136, 0, SCA_LONG_BYTES,
};
enum { SDC_COMMAND_GUARD = 0xa5072ef4 };

struct sdc_sp_state {
    uint32_t status, pc, mem, dram, rd, wr;
};
struct sdc_row {
    uint32_t visit, profile, mode, errors, setup, bytes, descriptors;
    uint32_t ri_before, ri_after, vi_control, vi_origin, vi_h, vi_v, vi_width, vi_x, vi_y;
    struct sdc_sp_state before, after;
    uint32_t groups, sum, output_hash, bad_payload, cpu_backing, pending, ack;
    uint32_t dpc_start, dpc_end, dpc_current, dpc_status;
    struct sca_clock clock;
};
struct sdc_drain_row {
    struct sdc_row run;
    uint32_t queued_offer, full_sample, full_count;
};
struct sdc_packet {
    uint32_t magic, version, completed, errors, count, stride;
    uint32_t groups, source, dest, source_step, dest_step, command, scan;
    uint32_t code, live, cpu_first, cpu_hot, cpu_alias, cpu_sink;
    uint32_t sp_pc, first_offer, second_offer, sp_break;
    uint32_t beam, end_age, release_age, scan_hash;
    unsigned char rows[];
};

extern const uint32_t accu_descriptor_rsp[], accu_descriptor_rsp_end[];
extern const uint32_t accu_descriptor_rsp_first[], accu_descriptor_rsp_second[], accu_descriptor_rsp_break[];
extern const uint32_t accu_descriptor_queue[], accu_descriptor_queue_end[];
extern const uint32_t accu_descriptor_queue_offer[], accu_descriptor_queue_full[];
extern const uint32_t accu_descriptor_queue_publish[];
extern const uint32_t accu_descriptor_rsp_count[], accu_descriptor_rsp_group[], accu_descriptor_rsp_poll[];
extern const uint32_t accu_descriptor_rsp_poll_pad[], accu_descriptor_rsp_log[];

_Static_assert(sizeof(struct sdc_sp_state) == 24 && offsetof(struct sdc_packet, rows) == 108 &&
               sizeof(struct sdc_row) == 316 && sizeof(struct sdc_drain_row) == 328 &&
               sizeof(struct sdc_packet) + SDC_DRAIN_ROWS * sizeof(struct sdc_drain_row) + 64
                   <= ACCU_probe_packet_BYTES,
               "SDC1 packet layout");
_Static_assert(SCA_SOURCE % 2048 == 0 && SCA_DEST % 2048 == 0 &&
               2048 % SCA_SOURCE_STEP == 0 && 2048 % SCA_DEST_STEP == 0 &&
               SCA_READ_BYTES <= SCA_SOURCE_STEP && SCA_LONG_BYTES <= SCA_DEST_STEP &&
               SDC_HALF_BYTES % 8 == 0, "Neither transfer nor split crosses a source or destination page");

static inline unsigned sdc_pc(const uint32_t *symbol)
{
    return SCA_RSP_PC + 4 * (symbol - accu_descriptor_rsp);
}

static SDC_CODE struct sdc_sp_state sdc_sp(void)
{
    return (struct sdc_sp_state){*sp_status, *sca_pc, sca_regs[0], sca_regs[1], sca_regs[2], sca_regs[3]};
}

static inline bool sdc_queued(unsigned profile)
{
    return profile == SDC_LOCAL_QUEUED || profile == SDC_WRITE_QUEUED;
}

static inline bool sdc_split(unsigned profile)
{
    return profile == SDC_WRITE_SPLIT || profile == SDC_WRITE_QUEUED;
}

static SDC_CODE unsigned sdc_stage_queue(volatile uint32_t *imem, unsigned first, unsigned second,
                                         bool live, struct sdc_drain_row *extra)
{
    const unsigned start = first + SDC_OFFER_WORD + 1;
    const unsigned stop = second + SDC_OFFER_WORD + 1; /* Keep the final BUSY poll. */
    const unsigned words = accu_descriptor_queue_end - accu_descriptor_queue;
    if (words > stop - start)
        return BAD_SETUP;
    for (unsigned i = start; i < stop; ++i)
        imem[i] = i - start < words ? accu_descriptor_queue[i - start] : 0;

    const unsigned offer = start + (accu_descriptor_queue_offer - accu_descriptor_queue);
    if (!live) {
        imem[offer - 2] = 0;
        imem[offer - 1] = 0;
        imem[offer] = 0;
    }
    /* Use the original checksum register for FULL samples, publishing
       once after the final group. Leave the ordinary DMA runs intact. */
    const unsigned brk = sdc_pc(accu_descriptor_rsp_break) / 4;
    imem[brk - 5] = 0; /* Original scalar accumulation. */
    imem[brk - 1] = *accu_descriptor_queue_publish;
    extra->queued_offer = offer * 4;
    extra->full_sample = 4 * (start + (accu_descriptor_queue_full - accu_descriptor_queue));
    return 0;
}

static SDC_CODE unsigned sdc_stage_rsp(unsigned profile, struct sdc_drain_row *extra, unsigned groups, bool polls)
{
    const unsigned end = sdc_pc(accu_descriptor_rsp_end);
    if (end > 4096)
        return BAD_SETUP;
    volatile uint32_t *const imem = (void *)0xa4001000u;
    for (unsigned pc = SCA_RSP_PC; pc < end; pc += 4)
        imem[pc / 4] = accu_descriptor_rsp[(pc - SCA_RSP_PC) / 4];

    if (groups != SCA_GROUPS)
        imem[sdc_pc(accu_descriptor_rsp_count) / 4] = (*accu_descriptor_rsp_count & 0xffff0000u) | groups;
    if (polls) {
        const unsigned group = sdc_pc(accu_descriptor_rsp_group) / 4;
        imem[group] = accu_descriptor_rsp_log[0];
        imem[group + 1] = accu_descriptor_rsp_log[1];
        imem[sdc_pc(accu_descriptor_rsp_poll) / 4 + 2] = accu_descriptor_rsp_log[2];
        imem[sdc_pc(accu_descriptor_rsp_poll_pad) / 4] = accu_descriptor_rsp_log[3];
        volatile uint32_t *const trace = sca_dmem + SDC_POLL_TRACE / 4;
        trace[-1] = trace[SCA_GROUPS] = SCA_GUARD;
        for (unsigned i = 0; i < SCA_GROUPS; ++i)
            trace[i] = 0;
    }
    const unsigned first = sdc_pc(accu_descriptor_rsp_first) / 4;
    const unsigned second = sdc_pc(accu_descriptor_rsp_second) / 4;
    /* Select RD_LEN in the first slot for reads. NOPs replace all
       three COP0 writes for an inactive slot, leaving its BUSY poll. */
    if (profile == SDC_READ)
        imem[first + SDC_OFFER_WORD] = accu_descriptor_rsp_first[SDC_OFFER_WORD] ^ (1u << 11);
    if (!sdc_sizes[profile])
        for (unsigned i = 0; i <= SDC_OFFER_WORD; ++i)
            imem[first + i] = 0;
    if (profile != SDC_WRITE_SPLIT)
        for (unsigned i = 0; i <= SDC_OFFER_WORD; ++i)
            imem[second + i] = 0;

    if (sdc_queued(profile)) {
        const unsigned errors = sdc_stage_queue(imem, first, second, profile == SDC_WRITE_QUEUED, extra);
        if (errors)
            return errors;
        sca_dmem[SDC_RSP_FULL_COUNT / 4] = 0;
    }
    const bool read = profile == SDC_READ;
    const unsigned length = sdc_split(profile) ? SDC_HALF_BYTES : sdc_sizes[profile];
    sca_seed_dma();
    sca_dmem[SDC_RSP_ADDRESS / 4] = read ? SCA_SOURCE : SCA_DEST;
    sca_dmem[SDC_RSP_STRIDE / 4] = read ? SCA_SOURCE_STEP : SCA_DEST_STEP;
    sca_dmem[SDC_RSP_LOCAL / 4] = read ? SCA_RSP_READ_LOCAL : SCA_RSP_WRITE_LOCAL;
    sca_dmem[SDC_RSP_LENGTH / 4] = length ? length - 1 : 0;
    sca_dmem[SCA_RSP_DONE / 4] = 0;
    sca_dmem[SCA_RSP_SUM / 4] = 0;
    return sca_arm_rsp();
}

static SDC_CODE void sdc_payload(struct sdc_row *r, unsigned groups)
{
    unsigned bad = sca_check_inputs(r->profile == SDC_READ,
                                   sdc_queued(r->profile) ? groups * SCA_LOCAL : r->sum, groups);
    const unsigned write_words = r->profile >= SDC_WRITE_SHORT ? sdc_sizes[r->profile] / 4 : 0;
    const volatile uint32_t *const dest = sca_ram(SCA_DEST);
    bad += dest[-1] != SCA_GUARD || dest[SCA_WRITES * SCA_DEST_STEP / 4] != SCA_GUARD;
    for (unsigned row = 0; row < SCA_WRITES; ++row)
        for (unsigned word = 0; word < SCA_DEST_STEP / 4; ++word)
            bad += dest[row * SCA_DEST_STEP / 4 + word] !=
                   (row < groups && word < write_words ? sca_write_word(word) : SCA_UNWRITTEN);
    r->bad_payload = bad;
    r->output_hash = hash(dest, SCA_WRITES * SCA_DEST_STEP / 4);
    if (bad)
        r->errors |= SCA_BAD_PAYLOAD;
}

static SDC_CODE bool sdc_sp_finished(const struct sdc_row *r, unsigned groups)
{
    const struct sdc_sp_state *const b = &r->before, *const a = &r->after;
    if ((a->status & 15u) != 3 || a->pc != sdc_pc(accu_descriptor_rsp_break) + 4 ||
        r->groups != groups || !(r->clock.cause & 0x400))
        return false;
    if (!sdc_sizes[r->profile])
        return a->dram == b->dram && a->mem == b->mem && a->rd == b->rd && a->wr == b->wr;

    const bool read = r->profile == SDC_READ;
    const uint32_t end = read ? SCA_SOURCE + (groups - 1) * SCA_SOURCE_STEP :
                                SCA_DEST + (groups - 1) * SCA_DEST_STEP;
    return a->dram == end + sdc_sizes[r->profile] &&
           a->mem == (read ? SCA_RSP_READ_LOCAL : SCA_RSP_WRITE_LOCAL) + sdc_sizes[r->profile] &&
           a->rd == 0xff8 && a->wr == 0xff8;
}

static SDC_CODE bool sdc_clock_matches(const struct sca_clock *s)
{
    return s->stage == 3 && s->previous == SCA_LINE - 2 && s->beam == SCA_LINE &&
           s->edge_hi - s->edge_lo < 128 &&
           s->offer_lo - s->edge_hi >= SCA_END_AGE && s->offer_lo - s->edge_hi < SCA_END_AGE + 32 &&
           s->offer_hi - s->offer_lo < 64 && s->release_hi - s->release_lo < 64 &&
           s->release_lo - s->edge_hi >= SCA_SP_AGE && s->release_lo - s->edge_hi < SCA_SP_AGE + 32 &&
           s->before_sp.lo - s->offer_hi < SCA_SP_AGE - SCA_END_AGE &&
           s->release_lo - s->before_sp.hi < SCA_SP_AGE - SCA_PRE_AGE + 32 &&
           s->sp_first_hi - s->release_hi < SCA_LIMIT && s->sp_first_hi - s->sp_last_lo < 1024 &&
           s->current.lo - s->sp_first_hi < 128 && s->current.hi - s->current.lo < 128;
}

static SDC_CODE void sdc_trial(struct sdc_row *r, unsigned horizontal, struct sdc_drain_row *extra,
                               unsigned groups, unsigned observer, bool polls)
{
    if (!quiet() || !texture_scanout_video(PRESS_SCAN, horizontal)) {
        r->errors |= BAD_SETUP;
        return;
    }
    r->setup = 1;
    r->errors |= sdc_stage_rsp(r->profile, extra, groups, polls);
    if (r->errors)
        return;
    r->setup = 2;

    dp[0] = PRESS_COMMAND;
    dp[1] = PRESS_COMMAND;
    fence();
    const uint32_t start = TICKS_READ();
    while ((dp[2] != PRESS_COMMAND || dp[3] & SCA_IDLE_DPC) && TICKS_READ() - start < SCA_LIMIT) {}
    if (dp[2] != PRESS_COMMAND || dp[3] & SCA_IDLE_DPC || *mi & (SCA_MI_SP | MI_DP)) {
        r->errors |= BAD_SETUP;
        return;
    }
    *sca_mi_mask = 0x556; /* MI.SP only. The shared claim restores all six sources. */
    fence();
    if (*sca_mi_mask != SCA_MI_SP) {
        r->errors |= BAD_SETUP;
        return;
    }
    r->setup = 3;
    r->before = sdc_sp();
    sca_stage_cpu(r->mode, PRESS_COMMAND, observer);
    fence();
    r->ri_before = *(volatile const uint32_t *)FOOTPRINT_RI;
    ((void (*)(struct sca_clock *))(uintptr_t)ACCU_SCRATCH(cache_pressure_code))(&sca_live);
    r->clock = sca_live;
    r->after = sdc_sp();
    r->groups = sca_dmem[SCA_RSP_DONE / 4];
    r->sum = sca_dmem[SCA_RSP_SUM / 4];
    if (sdc_queued(r->profile)) {
        extra->full_count = sca_dmem[SDC_RSP_FULL_COUNT / 4];
        if (extra->full_count > SCA_GROUPS || (r->profile == SDC_LOCAL_QUEUED && extra->full_count))
            r->errors |= SCA_BAD_PAYLOAD;
    }
    r->pending = *mi;
    r->dpc_start = dp[0];
    r->dpc_end = dp[1];
    r->dpc_current = dp[2];
    r->dpc_status = dp[3];
    if (!sdc_sp_finished(r, groups))
        r->errors |= SCA_BAD_SP;
    if (!sdc_clock_matches(&r->clock))
        r->errors |= BAD_PHASE;
    if (r->dpc_start != PRESS_COMMAND || r->dpc_end != PRESS_COMMAND ||
        r->dpc_current != PRESS_COMMAND || r->dpc_status & SCA_IDLE_DPC ||
        r->clock.before_sp.value != PRESS_COMMAND || r->clock.current.value != PRESS_COMMAND ||
        r->clock.dpc_status & SCA_IDLE_DPC)
        r->errors |= BAD_DMA;
    if ((r->pending & (SCA_MI_SP | MI_DP)) != SCA_MI_SP)
        r->errors |= BAD_IRQ;
    *sp_status = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR;
    fence();
    r->ack = *mi;
    if (r->ack & (SCA_MI_SP | MI_DP))
        r->errors |= BAD_IRQ;
    if (r->errors & SCA_BAD_SP)
        return;

    r->ri_after = *(volatile const uint32_t *)FOOTPRINT_RI;
    r->vi_control = vi[0];
    r->vi_origin = vi[1];
    r->vi_width = vi[2];
    r->vi_h = vi[9];
    r->vi_v = vi[10];
    r->vi_x = vi[12];
    r->vi_y = vi[13];
    if (!(r->ri_before & r->ri_after & 0x20000) || r->vi_control != VI_CONTROL ||
        r->vi_origin != PRESS_SCAN || r->vi_width != PRESS_WIDTH || r->vi_h != horizontal ||
        r->vi_v != V_WINDOW || r->vi_x != 512 || r->vi_y != 1024 || !quiet())
        r->errors |= BAD_SETUP;
    r->errors |= sca_finish_cpu(&r->clock, r->mode, &r->cpu_backing);
    sdc_payload(r, groups);
}

static SDC_CODE void sdc_packet_init(struct sdc_packet *p, unsigned magic, unsigned count, unsigned stride)
{
    *p = (struct sdc_packet){
        .magic = magic, .version = 1, .count = count, .stride = stride,
        .groups = SCA_GROUPS, .source = SCA_SOURCE, .dest = SCA_DEST,
        .source_step = SCA_SOURCE_STEP, .dest_step = SCA_DEST_STEP, .command = PRESS_COMMAND, .scan = PRESS_SCAN,
        .code = PhysicalAddr(ACCU_SCRATCH(cache_pressure_code)), .live = PhysicalAddr(&sca_live),
        .cpu_first = SCA_CPU_FIRST, .cpu_hot = SCA_CPU_HOT, .cpu_alias = SCA_CPU_ALIAS, .cpu_sink = SCA_CPU_SINK,
        .sp_pc = SCA_RSP_PC, .first_offer = sdc_pc(accu_descriptor_rsp_first) + 4 * SDC_OFFER_WORD,
        .second_offer = sdc_pc(accu_descriptor_rsp_second) + 4 * SDC_OFFER_WORD, .sp_break = sdc_pc(accu_descriptor_rsp_break),
        .beam = SCA_LINE, .end_age = SCA_END_AGE, .release_age = SCA_SP_AGE,
    };
}

static SDC_CODE void sdc_prepare_surfaces(struct sdc_packet *p)
{
    uint32_t *const scan = pressure_ram(PRESS_SCAN);
    for (unsigned i = 0; i < PRESS_PIXELS / 2; ++i)
        scan[i] = 0x39cf39cf;
    data_cache_hit_writeback(scan, PRESS_PIXELS * 2);
    p->scan_hash = hash(UncachedAddr(scan), PRESS_PIXELS / 2);
    data_cache_hit_writeback_invalidate(pressure_ram(PRESS_COMMAND), 16);
    sca_ram(PRESS_COMMAND)[0] = SDC_COMMAND_GUARD;
    sca_ram(PRESS_COMMAND)[1] = ~SDC_COMMAND_GUARD;
    fence();
}

static SDC_CODE void sdc_check_surfaces(struct sdc_packet *p)
{
    if (hash(sca_ram(PRESS_SCAN), PRESS_PIXELS / 2) != p->scan_hash ||
        sca_ram(PRESS_COMMAND)[0] != SDC_COMMAND_GUARD || sca_ram(PRESS_COMMAND)[1] != ~SDC_COMMAND_GUARD)
        p->errors |= BAD_RENDER;
}

static SDC_CODE void raster_sp_descriptors(struct accu_result *result, bool drain)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);

    struct sdc_packet *const p = (void *)ACCU_SCRATCH(probe_packet);
    const unsigned profiles = drain ? SDC_DRAIN_PROFILES : SDC_PROFILES;
    const unsigned per_beam = profiles * SDC_CPU_MODES;
    const unsigned arms = per_beam * (drain ? 2 : 1);
    sdc_packet_init(p, drain ? SDC_DRAIN_MAGIC : SDC_MAGIC, VISITS * arms,
                    drain ? sizeof(struct sdc_drain_row) : sizeof(struct sdc_row));
    sdc_prepare_surfaces(p);
    accu_install_code(ACCU_SCRATCH(cache_pressure_code), accu_sustained_cpu, SCA_CODE_BYTES);

    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned i = 0; i < arms; ++i) {
            const unsigned index = visit ? arms - 1 - i : i;
            const unsigned horizontal = !drain || index >= per_beam ? H_OPEN : 0;
            const unsigned profile = index % per_beam / SDC_CPU_MODES;
            void *const row = &p->rows[p->stride * p->completed++];
            struct sdc_drain_row *const extra = drain ? row : NULL;
            struct sdc_row *const r = row;
            if (extra)
                *extra = (struct sdc_drain_row){0};
            *r = (struct sdc_row){
                .visit = visit, .profile = profile, .mode = index % SDC_CPU_MODES,
                .bytes = sdc_sizes[profile] * SCA_GROUPS,
                .descriptors = sdc_sizes[profile] ? SCA_GROUPS * (1 + sdc_split(profile)) : 0,
            };
            sdc_trial(r, horizontal, extra, SCA_GROUPS, SCA_CURSOR, false);
            p->errors |= r->errors;
            if (r->errors & (BAD_SETUP | SCA_BAD_SP | BAD_DMA | BAD_IRQ))
                goto done;
        }
done:
    sdc_check_surfaces(p);
    accu_probe_capture(ACCU_RDP_SECOND_YIELD_PUBLICATION, p,
                       offsetof(struct sdc_packet, rows) + p->completed * p->stride);
    accu_exact(result, p->errors, 0);
}

#undef SDC_DATA
#undef SDC_CODE
