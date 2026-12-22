#include "memory/memory_map.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdp/rdp_vi.h"
#include "rdram_fixtures.h"
#include "scratch_code.h"
#include "sp_instruction_clock.h"
#include "sp_parcel_refill_layout.h"
#include "sp_two_load_prime_layout.h"

#include <rdk.h>
#include <stddef.h>
#include <string.h>

enum {
    TLP_ID = 1536, TLP_SHORT_ID = 1570, TLP_MAGIC = 0x544c5031, /* TLP1 */
    TARGET = 0x440000, ALIAS = 0x444000, DATA = 0x422800,
    PRIME = 0x440180, SECOND = 0x440100,
    SOURCE = 0x460000, PRIMER = SOURCE - 0x100, PRIMER_LOCAL = 0x100,
    LOCAL_TAP = PCR_LOCAL + 124, SINGLE_BYTES = 128,
    CLOSED_ORIGIN = 0x560000, PARKED_DPC = 0x500000,
    WINDOW = 0x002501ff, PIXEL_CONTROL = 0x13016,
    MI_SP = 1, MI_DP = 0x20, DPC_BUSY = 0x752,
    GUARD = 0x624bd739, SENTINEL = 0x709341c5, PRIMER_WORD = 0xa5d7f163,
    PRIME_WORD = 0x3d82e614, SECOND_WORD = 0x5de239a8,
    DATA_WORD = 0x48c59ea1 ^ DATA,
};
enum { DRY, READ128, READ320, TRANSFERS };
enum { PAIR_LW, PAIR_ORI, LOCAL, CURSOR };
enum { BAD_SETUP = 1, BAD_PHASE = 2, BAD_TAG = 4, BAD_CPU = 8, BAD_SP = 16, BAD_IRQ = 32, BAD_DATA = 64 };

static const uint16_t delays[] = {60, 62, 64, 68, 72, 76, 80, 84, 88, 92,
    94, 96, 98, 100, 102, 104, 106, 108, 112, 116, 120, 124, 128, 136, 144, 152, 160, 168, 176, 184, 190};
static const uint16_t tap_delays[] = {60, 72, 84, 92, 96, 100, 104, 108, 116, 128, 152, 190};
static const uint32_t lengths[] = {0, SINGLE_BYTES, PCR_LENGTH};
enum {
    PAIRS = sizeof delays / sizeof *delays * TRANSFERS * 2,
    PER_VISIT = PAIRS + sizeof tap_delays / sizeof *tap_delays * 4, ROWS = 2 * PER_VISIT,
};

struct sp_state { uint32_t status, pc, mem, dram, rd, wr; };
struct prime_stamp { uint32_t lo, hi, value; };

struct live_sample {
    struct sim_clock clock;
    uint64_t saves[9];
    uint32_t saved_padding[2];
    struct sie_prior second;
    struct prime_stamp prime;
    uint32_t i_first, i_last, i_missing;
};

struct row {
    uint32_t visit, slots, transfer, mode, flags, ri_before, ri_after;
    struct sp_state before, after;
    uint32_t busy_polls, mi_lo, raw_mi, mi_hi, ack, dpc_end, dpc_current, dpc_status, dma_hash, guards;
    struct sim_clock clock;
    struct sie_prior second;
    struct prime_stamp prime;
    uint32_t i_missing;
};

struct packet {
    uint32_t magic, version, count, completed, flags, stride, per_visit;
    uint32_t code, code_bytes, live, i_first, i_last, release, prime_pc, second_pc, branch, resume;
    uint32_t prime, second, target, alias, data, source, local, local_tap, primer;
    uint32_t rsp_start, rsp_offer, rsp_break, line, age, parked, vi[7];
    struct row rows[ROWS];
};

extern const uint32_t accu_tlp_cpu[], accu_tlp_cpu_end[], accu_tlp_release[], accu_tlp_sled_end[];
extern const uint32_t accu_tlp_branch[], accu_tlp_return[], accu_tlp_target[], accu_tlp_target_end[];
extern const uint32_t accu_tlp_after_capture[], accu_tlp_restore[], accu_tlp_spare[];
extern const uint32_t accu_tlp_sled[], accu_tlp_sled_patch_end[], accu_tlp_prime_base[];
extern const uint32_t accu_tlp_prime_lw[], accu_tlp_second_lw[], accu_tlp_ori[];
extern const uint32_t accu_tlp_publish[], accu_tlp_publish_end[], accu_tlp_resume_jump[];
extern const uint32_t accu_tlp_rsp[], accu_tlp_rsp_end[], accu_tlp_rsp_length[], accu_tlp_rsp_offer[], accu_tlp_rsp_break[];

#define tlp_live (*(struct live_sample *)ACCU_SCRATCH(cache_pressure_live))
#define report (*(struct packet *)ACCU_SCRATCH(probe_packet))
#define CPU_PC(symbol) ((uintptr_t)ACCU_SCRATCH(cache_pressure_code) + ((symbol) - accu_tlp_cpu) * 4)
#define SLED_PC(symbol) (CPU_PC(accu_tlp_sled_end) - UPR_SLED_WORDS * 4 + ((symbol) - accu_tlp_sled) * 4)
#define RSP_PC(symbol) (PCR_RSP_START + ((symbol) - accu_tlp_rsp) * 4)

_Static_assert(sizeof(struct sim_clock) == SIM_SAVED &&
    offsetof(struct live_sample, second) == SIM_PRIOR && offsetof(struct live_sample, prime) == UPR_PRIME &&
    offsetof(struct live_sample, i_first) == TLP_I_FIRST && offsetof(struct live_sample, i_last) == TLP_I_LAST &&
    offsetof(struct live_sample, i_missing) == TLP_I_MISSING &&
    sizeof(struct live_sample) <= ACCU_cache_pressure_live_BYTES &&
    sizeof(struct row) == 276 && offsetof(struct packet, rows) == 156 &&
    sizeof report + 64 <= ACCU_probe_packet_BYTES, "TLP1 sampler and packet layout");
_Static_assert((TARGET & 0x3fff) == (ALIAS & 0x3fff) && TARGET % 32 == 0 &&
    ((ACCU_SCRATCH_BASE + ACCU_cache_pressure_code_OFFSET) & 0x3fff) >= 64 &&
    ((ACCU_SCRATCH_BASE + ACCU_cache_pressure_code_OFFSET) & 0x3fff) + SIM_CODE_BYTES <= 0x4000 &&
    SIM_CODE_BYTES <= ACCU_cache_pressure_code_BYTES &&
    ((ACCU_SCRATCH_BASE + ACCU_cache_pressure_live_OFFSET) & 0x1fff) != (DATA & 0x1fff) &&
    (PRIME ^ SECOND) < 2048 && PRIME != SECOND && SOURCE % 2048 == 0 &&
    LOCAL_TAP + 4 == PCR_LOCAL + SINGLE_BYTES && PCR_LOCAL + PCR_LENGTH + 4 < 4096,
    "TLP1 independent CPU footprint and aligned DMA parcel");

#include "sp_parcel_probe.inc"

static inline uint32_t source_word(unsigned word)
{
    return 0x367e194d ^ (word * 0x01000101u);
}

static void seed_line(uint32_t address, uint32_t word)
{
    data_cache_hit_writeback_invalidate(cached(address) - 4, 48);
    volatile uint32_t *const line = ram(address);
    line[-1] = line[4] = GUARD;
    line[0] = word;
    for (unsigned i = 1; i < 4; ++i)
        line[i] = GUARD ^ i;
}

static void seed_memory(void)
{
    seed_line(PRIME, PRIME_WORD);
    seed_line(SECOND, SECOND_WORD);
    seed_line(DATA, DATA_WORD);
    data_cache_hit_writeback_invalidate(cached(SOURCE) - 4, PCR_LENGTH + 32);
    volatile uint32_t *const source = ram(SOURCE);
    source[-1] = source[PCR_LENGTH / 4] = GUARD;
    for (unsigned i = 0; i < PCR_LENGTH / 4; ++i)
        source[i] = source_word(i);

    data_cache_hit_writeback_invalidate(cached(PRIMER), 16);
    ram(PRIMER)[0] = PRIMER_WORD;
    ram(PRIMER)[1] = ~PRIMER_WORD;
    uint32_t *const targets[] = {cached(TARGET), cached(ALIAS)};
    for (unsigned i = 0; i < 2; ++i) {
        data_cache_hit_writeback_invalidate(targets[i] - 4, 96);
        volatile uint32_t *const line = UncachedAddr(targets[i]);
        line[-1] = line[16] = GUARD;
        accu_install_code(targets[i], accu_tlp_target, 64);
    }
    fence();
}

static bool stage_transfer(unsigned bytes)
{
    if (sp[5] | sp[6])
        return false;
    sp[4] = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR |
        SP_WSTATUS_CLEAR_SSTEP | SP_WSTATUS_SET_INTR_BREAK;
    *pc = PCR_RSP_START;
    imem[RSP_PC(accu_tlp_rsp_length) / 4] =
        (*accu_tlp_rsp_length & 0xffff0000) | (bytes ? bytes - 1 : PCR_LENGTH - 1);
    imem[RSP_PC(accu_tlp_rsp_offer) / 4] = bytes ? *accu_tlp_rsp_offer : 0;
    dmem[(PCR_RSP_SAVED + 16) / 4] = SOURCE;
    dmem[PCR_RSP_POLL_COUNT / 4] = UINT32_MAX;

    volatile uint32_t *const local = dmem + PCR_LOCAL / 4;
    local[-1] = local[PCR_LENGTH / 4] = GUARD;
    for (unsigned i = 0; i < PCR_LENGTH / 4; ++i)
        local[i] = SENTINEL;
    dmem[PRIMER_LOCAL / 4] = dmem[PRIMER_LOCAL / 4 + 1] = 0;
    return true;
}

static bool stage(unsigned bytes)
{
    if (!stage_transfer(bytes))
        return false;
    sp[0] = PRIMER_LOCAL;
    sp[1] = PRIMER;
    fence();
    sp[2] = 7;
    fence();

    const uint32_t start = TICKS_READ();
    while ((sp[5] | sp[6]) && TICKS_READ() - start < TICKS_FROM_MS(2)) {}
    return !(sp[5] | sp[6]) && dmem[PRIMER_LOCAL / 4] == PRIMER_WORD &&
        dmem[PRIMER_LOCAL / 4 + 1] == ~PRIMER_WORD && sp[1] == PRIMER + 8;
}

static uint32_t branch_word(unsigned from, unsigned to)
{
    return 0x10000000u | ((to - from - 1) & 0xffffu);
}

static inline __attribute__((always_inline)) void tlp_image(uint32_t *image, unsigned mode)
{
    memcpy(image, accu_tlp_cpu, SIM_CODE_BYTES);
    const unsigned sled = accu_tlp_sled_end - accu_tlp_cpu - UPR_SLED_WORDS;
    memcpy(image + sled, accu_tlp_sled, UPR_SLED_WORDS * 4);
    if (mode != PAIR_LW)
        image[sled + (accu_tlp_second_lw - accu_tlp_sled)] = *accu_tlp_ori;
    if (mode >= LOCAL) {
        const unsigned base = sled + (accu_tlp_prime_base - accu_tlp_sled);

        const unsigned load = sled + (accu_tlp_prime_lw - accu_tlp_sled);
        image[base] = (image[base] & 0xffff0000u) | (mode == LOCAL ? 0xa400 : 0xa404);
        image[load] = (image[load] & 0xffff0000u) | (mode == LOCAL ? LOCAL_TAP : 4);
    }
    const unsigned after = accu_tlp_after_capture - accu_tlp_cpu;
    const unsigned publish = accu_tlp_spare - accu_tlp_cpu;
    const unsigned tail = publish + (accu_tlp_resume_jump - accu_tlp_publish);
    memcpy(image + publish, accu_tlp_publish, (accu_tlp_publish_end - accu_tlp_publish) * 4);
    image[after] = branch_word(after, publish);
    image[tail] = branch_word(tail, accu_tlp_restore - accu_tlp_cpu);
}

static void install(unsigned mode)
{
    uint32_t image[SIM_CODE_BYTES / 4];
    tlp_image(image, mode);
    accu_install_code(ACCU_SCRATCH(cache_pressure_code), image, sizeof image);
}

static void check_payload(struct row *r, unsigned bytes)
{
    const volatile uint32_t *const local = dmem + PCR_LOCAL / 4;
    const volatile uint32_t *const source = ram(SOURCE);
    unsigned bad = (local[-1] != GUARD) + (local[PCR_LENGTH / 4] != GUARD) +
        (source[-1] != GUARD) + (source[PCR_LENGTH / 4] != GUARD) +
        (dmem[PRIMER_LOCAL / 4] != PRIMER_WORD) + (dmem[PRIMER_LOCAL / 4 + 1] != ~PRIMER_WORD);
    uint32_t hash = 2166136261u;
    for (unsigned i = 0; i < PCR_LENGTH / 4; ++i) {
        const uint32_t word = source_word(i), sampled = local[i];
        bad += (source[i] != word) + (sampled != (i < bytes / 4 ? word : SENTINEL));
        hash = (hash ^ sampled) * 16777619u;
    }
    r->dma_hash = hash;

    const uint32_t addresses[] = {PRIME, SECOND, DATA};
    const uint32_t words[] = {PRIME_WORD, SECOND_WORD, DATA_WORD};
    for (unsigned i = 0; i < sizeof addresses / sizeof *addresses; ++i) {
        const volatile uint32_t *const line = ram(addresses[i]);
        bad += (line[-1] != GUARD) + (line[4] != GUARD) + (line[0] != words[i]);
        for (unsigned j = 1; j < 4; ++j)
            bad += line[j] != (GUARD ^ j);
    }
    bad += (ram(TARGET)[-1] != GUARD) + (ram(TARGET)[16] != GUARD) +
           (ram(ALIAS)[-1] != GUARD) + (ram(ALIAS)[16] != GUARD);
    r->guards = bad;

    if (bad)
        r->flags |= BAD_DATA;
}

static inline bool i_tag(uint32_t tag, uint32_t address)
{
    return (tag & 0xffffffc0u) == ((address >> 4 & 0xffffff00u) | 0x80u);
}

static void capture(struct row *r, const struct packet *p)
{
    const unsigned bytes = lengths[r->transfer];
    if (!parked() || (*mi & (MI_SP | MI_DP)) || !other_devices_quiet() || !stage(bytes)) {
        r->flags |= BAD_SETUP;
        return;
    }
    install(r->mode);
    r->before = sp_snapshot();
    r->ri_before = *ri;

    const uint32_t seed = r->mode >= LOCAL ? TARGET : ALIAS;
    tlp_live.clock = (struct sim_clock){
        .address = (uintptr_t)cached(DATA), .d_seed = (uintptr_t)cached(DATA),
        .entry = CPU_PC(accu_tlp_sled_end) - 4 * r->slots,
        .i_seed = (uintptr_t)cached(seed), .target = (uintptr_t)cached(TARGET),
    };
    tlp_live.second = (struct sie_prior){.address = (uintptr_t)ram(SECOND)};
    tlp_live.prime = (struct prime_stamp){0};
    tlp_live.i_first = p->i_first;
    tlp_live.i_last = p->i_last;
    tlp_live.i_missing = UINT32_MAX;

    void *const code = ACCU_SCRATCH(cache_pressure_code);
    typedef unsigned (*sampler)(struct sim_clock *, const void *);
    if (((sampler)(uintptr_t)code)(&tlp_live.clock, code)) {
        r->flags |= BAD_PHASE;
        return;
    }
    r->mi_lo = TICKS_READ();
    r->raw_mi = *mi;
    r->mi_hi = TICKS_READ();
    r->after = sp_snapshot();
    r->ri_after = *ri;
    r->busy_polls = dmem[PCR_RSP_POLL_COUNT / 4];
    r->dpc_end = dp[1];
    r->dpc_current = dp[2];
    r->dpc_status = dp[3];
    sp[4] = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR;
    fence();
    r->ack = *mi;
    r->clock = tlp_live.clock;
    r->second = tlp_live.second;
    r->prime = tlp_live.prime;
    r->i_missing = tlp_live.i_missing;

    const struct sim_clock *const c = &r->clock;
    const unsigned nominal = (r->slots - UPR_SLED_WORDS) / 2;
    const unsigned opening = r->prime.lo - c->release_hi;
    if ((r->before.status & 15) != 1 || (r->after.status & 15) != 3 ||
        r->before.pc != PCR_RSP_START || r->after.pc != RSP_PC(accu_tlp_rsp_break) + 4 ||
        r->after.wr != r->before.wr ||
        (bytes && (r->after.mem != PCR_LOCAL + bytes || r->after.dram != SOURCE + bytes || r->after.rd != 0xff8)) ||
        (!bytes && ((r->after.mem != r->before.mem && r->after.mem != PCR_LOCAL) ||
                    (r->after.dram != r->before.dram && r->after.dram != SOURCE) || r->after.rd != r->before.rd)) ||
        (bytes ? r->busy_polls > 200 : r->busy_polls != 0))
        r->flags |= BAD_SP;

    if ((r->raw_mi & (MI_SP | MI_DP)) != MI_SP || (r->ack & (MI_SP | MI_DP)) ||
        !(c->cause & 0x400) || c->positive_hi - c->release_hi >= PCR_IRQ_LIMIT)
        r->flags |= BAD_IRQ;
    if (r->i_missing || !i_tag(c->i_before, seed) || !i_tag(c->i_after, TARGET) ||
        !i_tag(c->next_before, TARGET + 32) || !i_tag(c->next_after, TARGET + 32) ||
        (c->d_before & 0xffffffc0u) != ((DATA & ~0xfffu) >> 4 | 0xc0u) ||
        (c->d_after & 0xffffffc0u) != ((DATA & ~0xfffu) >> 4 | 0xc0u))
        r->flags |= BAD_TAG;

    uint32_t expected = PRIME_WORD;
    if (r->mode == LOCAL)
        expected = source_word((LOCAL_TAP - PCR_LOCAL) / 4);
    if (r->mode == CURSOR) {
        if (r->prime.value != r->before.dram && (r->prime.value & 7 || r->prime.value - SOURCE > bytes))
            r->flags |= BAD_CPU;
    } else if (r->prime.value != expected && (r->mode != LOCAL || r->prime.value != SENTINEL)) {
        r->flags |= BAD_CPU;
    }

    if (r->second.value != (r->mode == PAIR_LW ? SECOND_WORD : SECOND_WORD & 0xffff) ||
        c->value != DATA_WORD || c->cookie != SIM_COOKIE)
        r->flags |= BAD_CPU;
    if ((c->previous & 0x3fe) != PCR_LINE - 2 || (c->beam & 0x3fe) != PCR_LINE ||
        c->edge_hi - c->edge_lo >= 128 || c->release_lo - c->edge_hi < PCR_RELEASE_AGE ||
        c->release_lo - c->edge_hi >= PCR_RELEASE_AGE + 32 || c->release_hi - c->release_lo >= 64 ||
        opening < nominal || opening >= nominal + 12 ||
        r->prime.hi - r->prime.lo >= 128 || r->second.lo - r->prime.hi >= 32 ||
        r->second.hi - r->second.lo >= 128 || c->open_before - r->second.hi >= 32 ||
        c->entered - c->open >= 256 || c->close - c->entered >= 256)
        r->flags |= BAD_PHASE;

    if (!parked() || vi[9] || vi[10] != WINDOW || !(r->ri_before & r->ri_after & 0x20000))
        r->flags |= BAD_SETUP;
    if (!(r->flags & BAD_SP))
        check_payload(r, bytes);
}

static struct row plan(unsigned visit, unsigned arm)
{
    if (arm < PAIRS)
        return (struct row){.visit = visit, .slots = delays[arm / (TRANSFERS * 2)],
            .transfer = arm / 2 % TRANSFERS, .mode = arm & 1};
    const unsigned tap = arm - PAIRS;
    return (struct row){.visit = visit, .slots = tap_delays[tap / 4],
        .transfer = READ128 + tap / 2 % 2, .mode = LOCAL + (tap & 1)};
}

/* These openings exercise the distinct early, held, and late load paths.
 * Count bands include the Count edge quantization of the installed sampler. */
static const struct {
    uint8_t slot, transfer, mode, polls;
    uint8_t first_min, first_max, second_min, second_max;
} short_arms[] = {
    {60,  READ320, PAIR_LW,  11, 21, 22, 38, 39},
    {108, DRY,     PAIR_LW,   0, 21, 22, 17, 18},
    {108, READ128, PAIR_LW,   5, 38, 39, 17, 18},
    {108, READ320, PAIR_LW,  14, 38, 39, 28, 29},
    {108, READ320, PAIR_ORI, 11, 38, 39,  1,  2},
    {108, READ320, LOCAL,     8, 58, 59,  1,  2},
    {108, READ320, CURSOR,    8, 13, 14,  1,  2},
    {168, READ320, PAIR_LW,   8, 31, 32, 17, 18},
    {190, READ320, PAIR_LW,   8, 21, 22, 17, 18},
};

/* The first load sets up the state encountered by the second. Keep the two
 * timings separate so time spent priming is distinguishable from time spent
 * waiting afterward. */
static void score_short(struct accu_result *result, struct packet *p)
{
    for (unsigned i = 0; i < p->count; ++i) {
        struct row *const r = &p->rows[i];
        if ((r->mode == LOCAL && r->prime.value != source_word((LOCAL_TAP - PCR_LOCAL) / 4)) ||
            (r->mode == CURSOR && r->prime.value != SOURCE + SINGLE_BYTES)) {
            r->flags |= BAD_CPU;
            p->flags |= BAD_CPU;
        }
    }

    accu_exact(result, p->flags, 0);
    if (p->flags)
        return;

    accu_timing_relative();
    for (unsigned i = 0; i < p->count; ++i) {
        const struct row *const r = &p->rows[i];
        (void)accu_timing_in_range(r->prime.hi - r->prime.lo, short_arms[i].first_min, short_arms[i].first_max);
        (void)accu_timing_in_range(r->second.hi - r->second.lo, short_arms[i].second_min, short_arms[i].second_max);
        (void)accu_timing_in_range(r->busy_polls, short_arms[i].polls, short_arms[i].polls);
    }
}

static void two_load_prime_run(struct accu_result *result, bool short_run)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, short_run ? ACCU_SKIP_TV_REGION : ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    const uint32_t status = C0_STATUS();

    C0_WRITE_STATUS(status & ~1u);
    struct packet *const p = &report;
    const unsigned per_visit = short_run ? sizeof short_arms / sizeof *short_arms : PER_VISIT;
    *p = (struct packet){
        .magic = TLP_MAGIC, .version = short_run ? 2 : 1, .count = short_run ? per_visit : ROWS,
        .stride = sizeof(struct row), .per_visit = per_visit,
        .code = CPU_PC(accu_tlp_cpu), .code_bytes = SIM_CODE_BYTES, .live = (uintptr_t)&tlp_live,
        .i_first = CPU_PC(accu_tlp_release) & ~31u, .i_last = (CPU_PC(accu_tlp_return) + 12) & ~31u,
        .release = CPU_PC(accu_tlp_release), .prime_pc = SLED_PC(accu_tlp_prime_lw),
        .second_pc = SLED_PC(accu_tlp_second_lw), .branch = CPU_PC(accu_tlp_branch), .resume = CPU_PC(accu_tlp_return),
        .prime = PRIME, .second = SECOND, .target = TARGET, .alias = ALIAS, .data = DATA,
        .source = SOURCE, .local = PCR_LOCAL, .local_tap = LOCAL_TAP, .primer = PRIMER,
        .rsp_start = PCR_RSP_START, .rsp_offer = RSP_PC(accu_tlp_rsp_offer), .rsp_break = RSP_PC(accu_tlp_rsp_break),
        .line = PCR_LINE, .age = PCR_RELEASE_AGE, .parked = PARKED_DPC,
    };

    if ((accu_tlp_cpu_end - accu_tlp_cpu) * 4 != SIM_CODE_BYTES ||
        accu_tlp_sled_patch_end - accu_tlp_sled != UPR_SLED_WORDS ||
        (accu_tlp_target_end - accu_tlp_target) * 4 != 64 ||
        accu_tlp_publish_end - accu_tlp_publish > accu_tlp_cpu_end - accu_tlp_spare ||
        p->i_last - p->i_first >= 32 * 32 || RSP_PC(accu_tlp_rsp_end) > 4096 || !configure()) {
        p->flags |= BAD_SETUP;
        goto done;
    }
    const unsigned registers[] = {0, 1, 9, 10, 2, 12, 13};

    for (unsigned i = 0; i < sizeof registers / sizeof *registers; ++i)
        p->vi[i] = vi[registers[i]];
    for (unsigned i = 0; i < accu_tlp_rsp_end - accu_tlp_rsp; ++i)
        imem[PCR_RSP_START / 4 + i] = accu_tlp_rsp[i];
    seed_memory();

    for (unsigned i = 0; i < p->count; ++i) {
        const unsigned visit = i / per_visit, ordinal = i % per_visit;
        struct row *const r = &p->rows[p->completed++];
        *r = short_run ? (struct row){.slots = short_arms[i].slot, .transfer = short_arms[i].transfer,
                                    .mode = short_arms[i].mode}
                       : plan(visit, visit ? per_visit - 1 - ordinal : ordinal);
        capture(r, p);
        p->flags |= r->flags;
        if (r->flags & (BAD_SETUP | BAD_SP | BAD_IRQ))
            break;
    }
done:
    C0_WRITE_STATUS(status);

    accu_exact(result, p->flags, 0);
    if (!p->flags) {
        accu_exact(result, p->completed, p->count);
        if (short_run && p->completed == p->count)
            score_short(result, p);
    }
    accu_probe_capture(short_run ? TLP_SHORT_ID : TLP_ID, p,
                       offsetof(struct packet, rows) + p->completed * sizeof(struct row));
}

static void two_load_prime(struct accu_result *result) { two_load_prime_run(result, false); }
static void two_load_prime_short(struct accu_result *result) { two_load_prime_run(result, true); }

#include "sp_page_first_grant.inc"

ACCU_TEST_TABLE(accu_sp_two_load_prime_tests) = {
    ACCU_EXPANSION_TEST(TLP_SHORT_ID, "sp.two-load-publication [ppm]", two_load_prime_short,
                        .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI),
    ACCU_ON_DEMAND(TLP_ID, "sp.two-load-late-prime", two_load_prime,
                   .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI),
    ACCU_ON_DEMAND(PFG_ID, "sp.page-first-grant", page_first_grant,
                   .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI),
    {0},
};
