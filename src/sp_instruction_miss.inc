#include "sp_instruction_miss_layout.h"

#define SIM_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.129.sp_instruction_miss")))
#define SIM_DATA __attribute__((section(".rodata.accu64.after_scopes.final.129.sp_instruction_miss")))
#define SIE_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.132.sp_instruction_parcel_edge")))
#define SIE_DATA __attribute__((section(".rodata.accu64.after_scopes.final.132.sp_instruction_parcel_edge")))

enum { SIM_DRY, SIM_READ, SIM_WRITE, SIM_TRANSFERS };
enum { SIM_WARM, SIM_I_MISS, SIM_D_MISS, SIM_CURSOR, SIM_BUSY };
enum {
    SIM_MAGIC = 0x53494d31, /* SIM1 */
    SIM_I_TARGET = 0x440000, SIM_I_ALIAS = 0x444000, SIM_TARGET_BYTES = 64,
    SIM_WRITE_BYTES = 176,
    SIM_OPEN_SLACK = 32, SIE_PRIOR_OPEN_SLACK = 96,
    SIE_MAGIC = 0x53494531, /* SIE1 */
    SIE_FIRST = 88, SIE_LAST = 136, SIE_MODES = 2,
    SIE_NEAR = SIM_I_TARGET + 0x100, SIE_FAR = SIE_NEAR + 0x800,
    SIE_WORD = 0x5de239a8,
};
static const uint16_t sim_slots[] SIM_DATA = {
    0, 36, 56, 64, 72, 76, 80, 84, 88, 96, 104, 112, 120, 136, 160, 208,
};
static const uint16_t sim_tap_slots[] SIM_DATA = {36, 56, 64, 72, 88, 104, 120, 160};
static const uint16_t sie_tap_slots[] SIE_DATA = {88, 96, 104, 112, 120, 128, 136};
/* The additional read shifts opening later than the nominal sled alone. */
static const uint16_t sie_prior_slots[] SIE_DATA = {44, 48, 52, 68, 72, 76};
enum {
    SIM_PHASES = sizeof sim_slots / sizeof *sim_slots,
    SIM_TAP_PHASES = sizeof sim_tap_slots / sizeof *sim_tap_slots,
    SIM_DEMANDS = SIM_PHASES * SIM_TRANSFERS * SIM_CURSOR,
    SIM_PER_VISIT = SIM_DEMANDS + SIM_TAP_PHASES * 4,
    SIM_ROWS = VISITS * SIM_PER_VISIT,
    SIE_DEMANDS = (SIE_LAST - SIE_FIRST + 1) * SIM_TRANSFERS * SIE_MODES,
    SIE_TAPS = sizeof sie_tap_slots / sizeof *sie_tap_slots * 4,
    SIE_PRIORS = sizeof sie_prior_slots / sizeof *sie_prior_slots * SIM_TRANSFERS * 2,
    SIE_PER_VISIT = SIE_DEMANDS + SIE_TAPS + SIE_PRIORS,
    SIE_ROWS = VISITS * SIE_PER_VISIT,
};

struct sim_clock {
    uint32_t address, d_seed, entry, i_seed, target;
    uint32_t previous, beam, edge_lo, edge_hi;
    uint32_t release_lo, release_hi;
    uint32_t open_before, open, entered, entered_after, close, close_after, value, cookie;
    uint32_t negative_lo, negative_hi, positive_lo, positive_hi, cause;
    uint32_t i_before, next_before, d_before, i_after, next_after, d_after, saved_lo, saved_hi;
};
struct sim_row {
    uint32_t visit, arm, slots, transfer, mode, flags, ri_before, ri_after;
    uint32_t before_sp, before_mem, before_dram, before_rd, before_wr;
    struct sdc_sp_state after;
    uint32_t dpc[4], pending, ack, mi_lo, mi_hi, busy_polls, dma_hash, guard_errors;
    struct sim_clock clock;
};
struct sie_prior {
    uint32_t address, lo, hi, value;
};
struct sie_row {
    struct sim_row sample;
    struct sie_prior prior;
};
struct sim_packet {
    uint32_t magic, version, count, complete, flags, stride, per_visit;
    uint32_t code, live, release, branch, resume, target, alias, load, data, data_alias;
    uint32_t source, local, read_bytes, write_bytes, primer, sp_start, sp_offer, sp_break;
    uint32_t scan, scan_hash, dpc, line, release_age, vi[7];
    unsigned char rows[];
};

extern const uint32_t accu_sim_cpu[], accu_sim_cpu_end[], accu_sim_release[], accu_sim_sled_end[];
extern const uint32_t accu_sim_branch[], accu_sim_return[], accu_sim_target[], accu_sim_target_end[], accu_sim_load[];
extern const uint32_t accu_sim_prior[], accu_sim_prior_end[];

#define sim_live (*(struct sim_clock *)ACCU_SCRATCH(cache_pressure_live))
#define sim_report (*(struct sim_packet *)ACCU_SCRATCH(probe_packet))
#define sie_live (*(struct sie_prior *)(ACCU_SCRATCH(cache_pressure_live) + SIM_PRIOR))

_Static_assert(sizeof(struct sim_clock) == SIM_SAVED &&
    offsetof(struct sim_clock, previous) == SIM_EDGE && offsetof(struct sim_clock, release_lo) == SIM_RELEASE &&
    offsetof(struct sim_clock, open_before) == SIM_TIMES && offsetof(struct sim_clock, negative_lo) == SIM_IRQ &&
    offsetof(struct sim_clock, i_before) == SIM_TAGS && offsetof(struct sim_clock, saved_lo) == SIM_SAVED_TAGS &&
    SIM_SAVED + 72 <= ACCU_cache_pressure_live_BYTES && SIM_CODE_BYTES <= ACCU_cache_pressure_code_BYTES &&
    sizeof(struct sim_row) == 248 && offsetof(struct sim_packet, rows) == 148 &&
    sizeof(struct sim_packet) + SIM_ROWS * sizeof(struct sim_row) + 64 <= ACCU_probe_packet_BYTES,
    "SIM1 sampler ABI and mailbox shape");
_Static_assert(SIM_PRIOR >= SIM_SAVED + 72 && SIM_PRIOR % 16 == 0 &&
    SIM_PRIOR + sizeof(struct sie_prior) <= ACCU_cache_pressure_live_BYTES &&
    sizeof(struct sie_prior) == 16 && sizeof(struct sie_row) == 264 &&
    sizeof(struct sim_packet) + SIE_ROWS * sizeof(struct sie_row) + 64 <= ACCU_probe_packet_BYTES,
    "SIE1 cached predecessor line and packet capacity");
_Static_assert((SIE_NEAR ^ SIM_I_TARGET) < 0x800 && (SIE_FAR ^ SIE_NEAR) < 0x100000 &&
    SIE_FAR + 16 < SIM_I_ALIAS && SIE_NEAR > SIM_I_TARGET + SIM_TARGET_BYTES + 16 &&
    ((ACCU_SCRATCH_BASE + PRESS_LIVE_OFFSET + SIM_PRIOR) & 0x1ff0) != (SCA_CPU_FIRST & 0x1ff0),
    "SIE1 matched page offsets and separate backing and cache index");
_Static_assert((SIM_I_TARGET & 0x3fff) == (SIM_I_ALIAS & 0x3fff) && (SIM_I_TARGET & 31) == 0 &&
    SCA_CPU_SINK + 32 < SIM_I_TARGET && SIM_I_ALIAS + SIM_TARGET_BYTES + 32 < PCR_PRIME &&
    ((ACCU_SCRATCH_BASE + PRESS_CODE_OFFSET) & 0x3fff) >= SIM_TARGET_BYTES &&
    ((ACCU_SCRATCH_BASE + PRESS_CODE_OFFSET) & 0x3fff) + SIM_CODE_BYTES <= 0x4000 &&
    ((ACCU_SCRATCH_BASE + PRESS_LIVE_OFFSET) & 0x1fff) != (SCA_CPU_FIRST & 0x1fff),
    "SIM1 sampler, data and physical instruction tags are disjoint except for the controlled alias");

static inline uint32_t sim_pc(const uint32_t *pc)
{
    return (uintptr_t)ACCU_SCRATCH(cache_pressure_code) + 4 * (pc - accu_sim_cpu);
}

static SIM_CODE void sim_key(struct sim_row *r, unsigned arm)
{
    r->arm = arm;
    if (arm < SIM_DEMANDS) {
        r->slots = sim_slots[arm / (SIM_TRANSFERS * SIM_CURSOR)];
        r->transfer = arm / SIM_CURSOR % SIM_TRANSFERS;
        r->mode = arm % SIM_CURSOR;
    } else {
        const unsigned tap = arm - SIM_DEMANDS;
        r->slots = sim_tap_slots[tap / 4];
        r->transfer = SIM_READ + tap / 2 % 2;
        r->mode = SIM_CURSOR + tap % 2;
    }
}

static SIE_CODE unsigned sie_key(struct sim_row *r, unsigned arm)
{
    r->arm = arm;
    if (arm < SIE_DEMANDS) {
        r->slots = SIE_FIRST + arm / (SIM_TRANSFERS * SIE_MODES);
        r->transfer = arm / SIE_MODES % SIM_TRANSFERS;
        r->mode = arm % SIE_MODES;
        return 0;
    }
    const unsigned tap = arm - SIE_DEMANDS;
    if (tap < SIE_TAPS) {
        r->slots = sie_tap_slots[tap / 4];
        r->transfer = SIM_READ + tap / 2 % 2;
        r->mode = SIM_CURSOR + tap % 2;
        return 0;
    }
    const unsigned prior = tap - SIE_TAPS;
    r->slots = sie_prior_slots[prior / (2 * SIM_TRANSFERS)];
    r->transfer = prior / 2 % SIM_TRANSFERS;
    r->mode = SIM_I_MISS;
    return prior & 1 ? SIE_FAR : SIE_NEAR;
}

static SIE_CODE void sie_seed(void)
{
    const unsigned addresses[] = {SIE_NEAR, SIE_FAR};
    for (unsigned i = 0; i < sizeof addresses / sizeof *addresses; ++i) {
        data_cache_hit_writeback_invalidate(pressure_ram(addresses[i]), 16);
        volatile uint32_t *const ram = sca_ram(addresses[i]);
        ram[0] = SIE_WORD;
        for (unsigned j = 1; j < 4; ++j)
            ram[j] = SCA_GUARD ^ j;
    }
    fence();
}

static SIE_CODE void sie_install_sampler(bool prior)
{
    void *const code = ACCU_SCRATCH(cache_pressure_code);
    if (!prior) {
        accu_install_code(code, accu_sim_cpu, SIM_CODE_BYTES);
        return;
    }
    uint32_t image[SIM_CODE_BYTES / 4];
    memcpy(image, accu_sim_cpu, sizeof image);
    memcpy(image + (accu_sim_sled_end - accu_sim_cpu) - SIM_PRIOR_WORDS, accu_sim_prior, SIM_PRIOR_WORDS * 4);
    accu_install_code(code, image, sizeof image);
}

static SIM_CODE void sim_install(void)
{
    const uint32_t addresses[] = {SIM_I_TARGET, SIM_I_ALIAS};
    for (unsigned i = 0; i < 2; ++i) {
        uint32_t *const base = pressure_ram(addresses[i]);
        data_cache_hit_writeback_invalidate(base - 4, SIM_TARGET_BYTES + 32);
        volatile uint32_t *const ram = sca_ram(addresses[i]);
        ram[-1] = ram[SIM_TARGET_BYTES / 4] = SCA_GUARD;
        accu_install_code(base, accu_sim_target, SIM_TARGET_BYTES);
    }
    accu_install_code(ACCU_SCRATCH(cache_pressure_code), accu_sim_cpu, SIM_CODE_BYTES);
}

static SIM_CODE bool sim_stage(unsigned transfer)
{
    pcr_seed();
    if (!pcr_stage(transfer == SIM_DRY ? PCR_DRY_WARM : PCR_LIVE_WARM,
                   transfer == SIM_WRITE ? SIM_WRITE_BYTES : PCR_LENGTH))
        return false;
    if (transfer == SIM_WRITE) {
        volatile uint32_t *const imem = (void *)0xa4001000u;
        imem[pcr_sp_pc(accu_pcr_rsp_offer) / 4] = *accu_pcr_rsp_offer ^ (1u << 11);
        for (unsigned i = 0; i < SIM_WRITE_BYTES / 4; ++i)
            sca_dmem[PCR_LOCAL / 4 + i] = sca_write_word(i);
        fence();
    }
    return true;
}

static SIM_CODE void sim_payload(struct sim_row *r)
{
    struct pcr_row witness = {.arm = r->transfer == SIM_READ ? PCR_LIVE_WARM : PCR_DRY_WARM};
    if (r->transfer == SIM_WRITE) {
        const volatile uint32_t *const src = sca_dmem + PCR_LOCAL / 4;
        const volatile uint32_t *const dst = sca_ram(SCA_SOURCE);
        witness.guard_errors = (src[-1] != SCA_GUARD) + (src[PCR_LENGTH / 4] != SCA_GUARD) +
            (dst[-1] != SCA_GUARD) + (dst[PCR_LENGTH / 4] != SCA_GUARD) +
            (sca_dmem[PCR_PRIME_LOCAL / 4] != PCR_PRIME_WORD) +
            (sca_dmem[PCR_PRIME_LOCAL / 4 + 1] != ~PCR_PRIME_WORD);
        for (unsigned i = 0; i < PCR_LENGTH / 4; ++i) {
            const bool written = i < SIM_WRITE_BYTES / 4;
            witness.guard_errors += src[i] != (written ? sca_write_word(i) : PCR_SENTINEL);
            witness.guard_errors += dst[i] != (written ? sca_write_word(i) : sca_source_word(0, i));
        }
        witness.dma_hash = hash(dst, PCR_LENGTH / 4);
        const uint32_t addresses[] = {SCA_CPU_FIRST, SCA_CPU_ALIAS};
        for (unsigned i = 0; i < 2; ++i) {
            const volatile uint32_t *const line = sca_ram(addresses[i]);
            witness.guard_errors += (line[-1] != SCA_GUARD) + (line[4] != SCA_GUARD);
            for (unsigned j = 0; j < 4; ++j)
                witness.guard_errors += line[j] != (PCR_CPU_WORD ^ addresses[i] ^ j);
        }
    } else {
        pcr_payload(&witness, PCR_LENGTH);
    }
    r->dma_hash = witness.dma_hash;
    r->guard_errors = witness.guard_errors;
    const uint32_t addresses[] = {SIM_I_TARGET, SIM_I_ALIAS};
    for (unsigned i = 0; i < 2; ++i) {
        const volatile uint32_t *const ram = sca_ram(addresses[i]);
        r->guard_errors += (ram[-1] != SCA_GUARD) + (ram[SIM_TARGET_BYTES / 4] != SCA_GUARD);
        for (unsigned j = 0; j < SIM_TARGET_BYTES / 4; ++j)
            r->guard_errors += ram[j] != accu_sim_target[j];
    }
    if (r->guard_errors)
        r->flags |= SCA_BAD_PAYLOAD;
}

static inline bool sim_icode_tag(uint32_t raw, uint32_t address)
{
    return (raw & 0xffffffc0u) == (((address >> 4) & 0xffffff00u) | 0x80u);
}

static SIM_CODE void sim_trial(struct sim_row *r, unsigned prior, unsigned open_slack)
{
    if (!quiet() || !pcr_parked() || (*mi & (SCA_MI_SP | MI_DP)) || !sim_stage(r->transfer)) {
        r->flags |= BAD_SETUP;
        return;
    }
    const uint32_t d_seed = r->mode == SIM_D_MISS ? SCA_CPU_ALIAS : SCA_CPU_FIRST;
    const uint32_t i_seed = r->mode == SIM_I_MISS ? SIM_I_ALIAS : SIM_I_TARGET;
    sim_live = (struct sim_clock){
        .address = r->mode == SIM_CURSOR ? 0xa4040004u :
            r->mode == SIM_BUSY ? 0xa4040018u : 0x80000000u | SCA_CPU_FIRST,
        .d_seed = 0x80000000u | d_seed, .entry = sim_pc(accu_sim_sled_end) - 4 * r->slots,
        .i_seed = 0x80000000u | i_seed, .target = 0x80000000u | SIM_I_TARGET,
    };
    if (prior)
        sie_live = (struct sie_prior){.address = 0xa0000000u | prior};
    const struct sdc_sp_state before = sdc_sp();
    r->before_sp = before.status;
    r->before_mem = before.mem;
    r->before_dram = before.dram;
    r->before_rd = before.rd;
    r->before_wr = before.wr;
    r->ri_before = *(const volatile uint32_t *)FOOTPRINT_RI;
    void *const code = ACCU_SCRATCH(cache_pressure_code);
    typedef unsigned (*run_fn)(struct sim_clock *, const void *);
    if (((run_fn)(uintptr_t)code)(&sim_live, code)) {
        r->flags |= BAD_PHASE;
        return;
    }
    r->mi_lo = TICKS_READ();
    r->pending = *mi;
    r->mi_hi = TICKS_READ();
    r->clock = sim_live;
    r->after = sdc_sp();
    r->ri_after = *(const volatile uint32_t *)FOOTPRINT_RI;
    r->busy_polls = sca_dmem[PCR_RSP_POLL_COUNT / 4];
    for (unsigned i = 0; i < 4; ++i)
        r->dpc[i] = dp[i];
    *sp_status = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR;
    fence();
    r->ack = *mi;

    const struct sim_clock *const c = &r->clock;
    const bool live = r->transfer != SIM_DRY, write = r->transfer == SIM_WRITE;
    const unsigned bytes = write ? SIM_WRITE_BYTES : PCR_LENGTH;
    if ((before.status & 15) != 1 || (r->after.status & 15) != 3 ||
        r->after.pc != pcr_sp_pc(accu_pcr_rsp_break) + 4 || r->after.rd != before.rd ||
        r->after.wr != (write ? 0xff8u : before.wr) ||
        (live && (r->after.mem != PCR_LOCAL + bytes || r->after.dram != SCA_SOURCE + bytes)) ||
        (!live && ((r->after.mem != before.mem && r->after.mem != PCR_LOCAL) ||
                   (r->after.dram != before.dram && r->after.dram != SCA_SOURCE))))
        r->flags |= SCA_BAD_SP;
    if ((r->pending & (SCA_MI_SP | MI_DP)) != SCA_MI_SP || (r->ack & (SCA_MI_SP | MI_DP)) ||
        !(c->cause & 0x400) || c->positive_hi - c->release_hi >= PCR_IRQ_LIMIT ||
        (live ? r->busy_polls > 200 : r->busy_polls != 0))
        r->flags |= BAD_IRQ;
    if (!sim_icode_tag(c->i_before, i_seed) || !sim_icode_tag(c->i_after, SIM_I_TARGET) ||
        !sim_icode_tag(c->next_before, SIM_I_TARGET + 32) || !sim_icode_tag(c->next_after, SIM_I_TARGET + 32) ||
        (c->d_before & 0xffffffc0u) != ((d_seed & ~0xfffu) >> 4 | 0xc0u) ||
        (c->d_after & 0xffffffc0u) != ((SCA_CPU_FIRST & ~0xfffu) >> 4 | 0xc0u))
        r->flags |= PRESS_BAD_TAG;
    if (c->cookie != SIM_COOKIE ||
        (r->mode < SIM_CURSOR && c->value != (PCR_CPU_WORD ^ SCA_CPU_FIRST)) ||
        (r->mode == SIM_CURSOR && (c->value & 7 || (c->value != before.dram && c->value - SCA_SOURCE > bytes))) ||
        (r->mode == SIM_BUSY && c->value > 1))
        r->flags |= BAD_DMA;
    if ((c->previous & 0x3fe) != PCR_LINE - 2 || (c->beam & 0x3fe) != PCR_LINE ||
        c->edge_hi - c->edge_lo >= 128 || c->release_lo - c->edge_hi < PCR_RELEASE_AGE ||
        c->release_lo - c->edge_hi >= PCR_RELEASE_AGE + 32 || c->release_hi - c->release_lo >= 64 ||
        c->open - c->release_hi < r->slots / 2 || c->open - c->release_hi > r->slots / 2 + open_slack ||
        c->entered - c->open >= 256 || c->close - c->entered >= 256)
        r->flags |= BAD_PHASE;
    if (!(r->ri_before & r->ri_after & 0x20000) || !pcr_parked() || vi[9] || vi[10] != V_WINDOW || !quiet())
        r->flags |= BAD_SETUP;
    if (!(r->flags & SCA_BAD_SP))
        sim_payload(r);
}

static SIM_CODE void raster_sp_instruction_miss(struct accu_result *result, bool edge_profile)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    const uint32_t status = C0_STATUS();
    C0_WRITE_STATUS(status & ~1u);
    struct sim_packet *const p = &sim_report;
    struct pcr_packet setup = {0};
    *p = (struct sim_packet){
        .magic = edge_profile ? SIE_MAGIC : SIM_MAGIC, .version = 1,
        .count = edge_profile ? SIE_ROWS : SIM_ROWS, .stride = edge_profile ? sizeof(struct sie_row) : sizeof(struct sim_row),
        .per_visit = edge_profile ? SIE_PER_VISIT : SIM_PER_VISIT,
        .code = (uintptr_t)ACCU_SCRATCH(cache_pressure_code), .live = (uintptr_t)&sim_live,
        .release = sim_pc(accu_sim_release), .branch = sim_pc(accu_sim_branch), .resume = sim_pc(accu_sim_return),
        .target = SIM_I_TARGET, .alias = SIM_I_ALIAS,
        .load = SIM_I_TARGET + 4 * (accu_sim_load - accu_sim_target),
        .data = SCA_CPU_FIRST, .data_alias = SCA_CPU_ALIAS,
        .source = SCA_SOURCE, .local = PCR_LOCAL, .read_bytes = PCR_LENGTH, .write_bytes = SIM_WRITE_BYTES,
        .primer = PCR_PRIME, .sp_start = PCR_RSP_START, .sp_offer = pcr_sp_pc(accu_pcr_rsp_offer),
        .sp_break = pcr_sp_pc(accu_pcr_rsp_break), .scan = PRESS_SCAN, .dpc = PRESS_COMMAND,
        .line = PCR_LINE, .release_age = PCR_RELEASE_AGE,
    };
    if (4 * (accu_sim_cpu_end - accu_sim_cpu) != SIM_CODE_BYTES ||
        (edge_profile && accu_sim_prior_end - accu_sim_prior != SIM_PRIOR_WORDS) ||
        4 * (accu_sim_target_end - accu_sim_target) != SIM_TARGET_BYTES ||
        !pcr_prepare(&setup) || !pcr_parked() || *sca_mi_mask != SCA_MI_SP ||
        !texture_scanout_video(PRESS_SCAN, 0)) {
        p->flags |= BAD_SETUP;
        goto done;
    }
    p->scan_hash = setup.scan_hash;
    sim_install();
    if (edge_profile)
        sie_seed();
    const unsigned registers[] = {0, 1, 9, 10, 2, 12, 13};
    for (unsigned i = 0; i < sizeof registers / sizeof *registers; ++i)
        p->vi[i] = vi[registers[i]];
    if (p->vi[0] != VI_CONTROL || p->vi[1] != PRESS_SCAN || p->vi[2] || p->vi[3] != V_WINDOW ||
        p->vi[4] != PRESS_WIDTH || p->vi[5] != 512 || p->vi[6] != 1024) {
        p->flags |= BAD_SETUP;
        goto done;
    }
    bool prior_image = false;
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned i = 0; i < p->per_visit; ++i) {
            struct sim_row *const r = (void *)(p->rows + p->stride * p->complete++);
            *r = (struct sim_row){.visit = visit};
            const unsigned arm = visit ? p->per_visit - 1 - i : i;
            unsigned prior = 0;
            if (edge_profile)
                prior = sie_key(r, arm);
            else
                sim_key(r, arm);
            if (prior_image != !!prior) {
                prior_image = !!prior;
                sie_install_sampler(prior_image);
            }
            sim_trial(r, prior, prior ? SIE_PRIOR_OPEN_SLACK : SIM_OPEN_SLACK);
            if (edge_profile) {
                struct sie_prior *const observed = &((struct sie_row *)r)->prior;
                *observed = prior ? sie_live : (struct sie_prior){0};
                if (prior && !(r->flags & (BAD_SETUP | BAD_PHASE))) {
                    const struct sim_clock *const c = &r->clock;
                    if (observed->hi - observed->lo >= 128 || c->open_before - observed->hi >= 32 ||
                        observed->lo - c->release_hi >= 192 || observed->value != SIE_WORD)
                        r->flags |= BAD_DMA;
                }
            }
            p->flags |= r->flags;
            if (r->flags & (BAD_SETUP | SCA_BAD_SP))
                goto done;
        }
    if (hash(sca_ram(PRESS_SCAN) - 8, PRESS_PIXELS / 2 + 16) != p->scan_hash)
        p->flags |= BAD_RENDER;
    if (edge_profile) {
        const volatile uint32_t *const near = sca_ram(SIE_NEAR);
        const volatile uint32_t *const far = sca_ram(SIE_FAR);
        if (near[0] != SIE_WORD || far[0] != SIE_WORD)
            p->flags |= BAD_DMA;
        for (unsigned i = 1; i < 4; ++i)
            if (near[i] != (SCA_GUARD ^ i) || far[i] != (SCA_GUARD ^ i))
                p->flags |= BAD_DMA;
    }
done:
    C0_WRITE_STATUS(status);
    accu_probe_capture(ACCU_RDP_SECOND_YIELD_PUBLICATION, p,
                       offsetof(struct sim_packet, rows) + p->complete * p->stride);
    accu_exact(result, p->flags, 0);
    if (!p->flags)
        accu_exact(result, p->complete, p->count);
}

#undef sim_report
#undef sim_live
#undef SIM_CODE
#undef SIM_DATA
#undef SIE_CODE
#undef SIE_DATA

#include "uncached_prior_row.inc"
