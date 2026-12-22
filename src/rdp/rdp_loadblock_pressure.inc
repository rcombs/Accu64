#include "memory/memory_map.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdp_loadblock_pressure_layout.h"
#include "rdp_sustained_rsp_layout.h"
#include "rdp_test.h"
#include "rdp_vi.h"
#include "scratch_code.h"
#ifdef ACCU_LCP_PROGRESS
#include "test_policy.h"
#endif

#include <rdk.h>
#include <stddef.h>
#include <string.h>

#ifdef ACCU_LCP_CADENCE
extern const uint32_t accu_lcp_rsp_first[];
#endif

enum {
#if defined(ACCU_LCP_SP_LENGTH)
    TEST_ID = 2426, MAGIC = 0x4c435035, VERSION = 1, SHAPES = 1, ROW_BYTES = 336, /* LCP5 */
#elif defined(ACCU_LCP_SP_PLACEMENT)
    TEST_ID = 2425, MAGIC = 0x4c435034, VERSION = 1, SHAPES = 1, ROW_BYTES = 336, /* LCP4 */
#elif defined(ACCU_LCP_CPU_SPACING)
    TEST_ID = 1549, MAGIC = 0x4c435033, VERSION = 2, SHAPES = 1, ROW_BYTES = 328, /* LCP3 */
#elif defined(ACCU_LCP_CADENCE)
    TEST_ID = 1546, MAGIC = 0x4c435032, VERSION = 1, SHAPES = 1, ROW_BYTES = 316, /* LCP2 */
#else
    TEST_ID = 1540, MAGIC = 0x4c435031, VERSION = 2, SHAPES = 2, ROW_BYTES = 312, /* LCP1 */
#endif
    PAGE = 0x57d000, RESIDENT = 0x57f000, COLOR = 0x580020, DEPTH = 0x590820,
    SCAN_OFFSET = 0x5e800, PRIMER_OFFSET = 0x3d000, COMMAND_OFFSET = 0x87800,
    SCAN_WORDS = 320 * 240 / 2, COLOR_WORDS = 32 * 4 / 2,
    CPU_A = 0x422800, CPU_HOT = 0x422810, CPU_ALIAS = 0x424800,
    H_OPEN = 0x006c02ec, V_WINDOW = 0x002501ff, VI_CONTROL = 0x13016,
    MI_SP = 1, IDLE_DPC = 0x772, TMEM = 7, TMEM_MASK = 0xffffff,
    GUARD = 0x624bd739, BACKGROUND = 0x31513151,
    RESIDENT_WORD = 0x07c107c1, UPLOAD_WORD = 0xf801f801,
    GROUP_WORDS = 26, GROUPS = 4, LIST_WORDS = GROUP_WORDS * GROUPS + 2,
    BAD_SETUP = 1, BAD_PHASE = 2, BAD_DP = 4, BAD_SP = 8, BAD_CPU = 16, BAD_DATA = 32,
};
#ifdef ACCU_LCP_CADENCE
enum { SP_LOCAL, SP_READ, SP_ALTERNATE, SP_DENSE, SP_MODES };
#else
enum { SP_LOCAL, SP_READ, SP_WRITE, SP_MODES };
#endif
enum { QUIET, CURRENT, IRQ, MID_TMEM, SP_START, SP_END,
#ifdef ACCU_LCP_PROGRESS
    EARLY_CPU,
#endif
#ifdef ACCU_LCP_SP_PLACEMENT
    LATE_CPU,
#endif
    OBSERVERS
};
#ifdef ACCU_LCP_CPU_SPACING
enum { CPU_WARM, CPU_FULL, CPU_HALF, CPU_QUARTER, CPU_CLUSTER, CPU_MODES };
enum { SP_TREATMENTS = SP_READ + 1 };
_Static_assert(LCP_LW_PER_BLOCK == 8, "LCP3 executes one complete link cycle per block");
#else
enum { CPU_MODES = 2, SP_TREATMENTS = SP_MODES };
#endif
#if defined(ACCU_LCP_PROGRESS)
enum {
    DONOR_BYTES = LCP_SP_COUNT * SCA_SOURCE_STEP, EARLY_AGE = LCP_SP_AGE + 3000,
    FULL_MATRIX = 1, ACTIVE_CPU_MODES = CPU_FULL + 1, SCAN_CHECK_VISITS = 8,
    SCAN_HASH = 0x73ef1bc5, /* FNV-1a of the generated 320x240 scanout words. */
};
#ifdef ACCU_LCP_SP_LENGTH
enum { LEN_LOCAL, LEN_120, LEN_128, LEN_136, LEN_144, LEN_248, LEN_256, LEN_264, LEN_320, LENGTHS };
static const unsigned sp_lengths[LENGTHS] = {
    [LEN_LOCAL] = 0, [LEN_120] = 120, [LEN_128] = 128, [LEN_136] = 136, [LEN_144] = 144,
    [LEN_248] = 248, [LEN_256] = 256, [LEN_264] = 264, [LEN_320] = SCA_READ_BYTES,
};
enum {
    LENGTH_OBSERVERS = 2,
    COHORT = 2 * ACTIVE_CPU_MODES * LENGTH_OBSERVERS,
    PER_VISIT = LENGTHS * COHORT, ROWS = 2 * PER_VISIT, COMPACT_ROWS = 8,
};
_Static_assert(SCA_READ_BYTES == 320 && (120 | 128 | 136 | 144 | 248 | 256 | 264 | 320) % 8 == 0 &&
    (SCA_SOURCE & 0x7ff) == 0 && 0x800 % SCA_SOURCE_STEP == 0 && SCA_READ_BYTES < SCA_SOURCE_STEP,
    "LCP5 aligned, in-page single rows with one unchanged donor stride");
#else
enum { DONOR_BASE = 0x240000, DONOR_TEXTURE = 0x560000, LATE_AGE = LCP_SP_AGE + 8200 };
static const unsigned donors[] = {SCA_SOURCE, DONOR_BASE, DONOR_TEXTURE};
enum {
    COHORT = 2 * ACTIVE_CPU_MODES * SP_TREATMENTS * OBSERVERS,
    PLACEMENTS = sizeof donors / sizeof *donors, PER_VISIT = PLACEMENTS * COHORT, ROWS = 2 * PER_VISIT,
    COMPACT_ROWS = 2 * PLACEMENTS + 2,
};
#endif
_Static_assert(SCAN_WORDS % SCAN_CHECK_VISITS == 0 && ROWS % SCAN_CHECK_VISITS == 0 &&
    COMPACT_ROWS % SCAN_CHECK_VISITS == 0, "LoadBlock scan guard covers the entire buffer");
extern const uint32_t accu_lcp_cpu_deadline[];
#else
enum { PER_VISIT = SHAPES * 2 * CPU_MODES * SP_TREATMENTS * OBSERVERS, ROWS = 2 * PER_VISIT };
#endif

struct cut { uint32_t lo, value, hi; };

struct clock {
    uint32_t end, first, second, watch, mask, match, delay, stage;
    uint32_t previous, beam, edge_lo, edge_hi;
    uint32_t offer_lo, offer_hi, release_lo, release_hi;
    uint32_t cpu_lo, cpu_hi, blocks, next;
    struct cut last, first_hit;
    uint32_t tags_open[2], tags_close[2];
};

struct row {
    uint32_t visit, bytes, dxt, source, upload, clean, dma, observer, flags;
    uint32_t ri_before, ri_after, vi_before, vi_after;
    uint32_t tmem_before, tmem_at_close, tmem_after, command_hash, source_hash, source_guard;
    uint32_t close_mi, close_dp, close_sp, drain_lo, drain_hi;
    uint32_t dp_start, dp_end, dp_current, dp_status, raw_mi, ack;
    uint32_t sp_status, sp_pc, sp_mem, sp_dram, sp_rd, sp_wr, sp_count, sp_sum, sp_overrun;
    uint32_t sp_hash, sp_guards, scan_hash, resident_copy[2], copied[2], color_guard, depth_guard;
    struct clock clock;
#ifdef ACCU_LCP_CADENCE
    uint32_t sp_reads;
#endif
#ifdef ACCU_LCP_CPU_SPACING
    uint32_t miss_slots, cpu_refills, cpu_period;
#endif
#if defined(ACCU_LCP_SP_LENGTH)
    uint32_t sp_bytes;
#elif defined(ACCU_LCP_SP_PLACEMENT)
    uint32_t donor;
#endif
#ifdef ACCU_LCP_PROGRESS
    uint32_t donor_guard;
#endif
};

struct packet {
    uint32_t magic, version, count, completed, flags, stride, per_visit;
    uint32_t command, command_end, primer, scan, resident, color, depth;
    uint32_t sampler, sampler_bytes, end_offer_pc, cpu_lw_pc, rsp_start, rsp_offer, rsp_break;
    uint32_t cpu_a, cpu_hot, cpu_alias, sp_source, sp_dest, groups, descriptors;
    uint32_t phase, end_age, release_age, sample_step, stop_age, vi[8];
#ifdef ACCU_LCP_PROGRESS
    uint32_t elapsed, early_age;
#endif
#if defined(ACCU_LCP_SP_LENGTH)
    uint32_t ri_latency_before, ri_latency_after;
#elif defined(ACCU_LCP_SP_PLACEMENT)
    uint32_t late_age;
#endif
    struct row rows[ROWS];
};

extern const uint32_t accu_lcp_cpu[], accu_lcp_cpu_end[], accu_lcp_end_offer[], accu_lcp_cpu_lw[];
extern const uint32_t accu_lcp_rsp[], accu_lcp_rsp_offer[], accu_lcp_rsp_break[], accu_lcp_rsp_end[];

static volatile uint32_t *const sp = (void *)0xa4040000;
static volatile uint32_t *const pc = (void *)0xa4080000;
static volatile uint32_t *const dmem = (void *)0xa4000000;
static volatile uint32_t *const imem = (void *)0xa4001000;
static volatile uint32_t *const vi = (void *)0xa4400000;
static volatile const uint32_t *const ri = (void *)0xa4700010;
#ifdef ACCU_LCP_SP_LENGTH
static volatile const uint32_t *const ri_latency = (void *)0xa4700014;
#endif
static volatile const uint32_t *const ai = (void *)0xa4500000;
static volatile const uint32_t *const pi = (void *)0xa4600010;
static volatile const uint32_t *const si = (void *)0xa4800018;

#define REPORT (*(struct packet *)ACCU_SCRATCH(probe_packet))
#define LIVE (*(struct clock *)ACCU_SCRATCH(cache_pressure_live))
#define LIVE_PERIOD (*(uint32_t *)(ACCU_SCRATCH(cache_pressure_live) + LCP_PLAN_PERIOD))
#define CPU ((void *)ACCU_SCRATCH(cache_pressure_code))
#define SCAN ((uint32_t *)(accu_scratch + SCAN_OFFSET))
#define PRIMER ((uint32_t *)(accu_scratch + PRIMER_OFFSET))
#define COMMANDS ((uint32_t *)(accu_scratch + COMMAND_OFFSET))
#define RSP_PC(sym) (SCA_RSP_PC + 4 * ((sym) - accu_lcp_rsp))
#define CPU_PC(sym) ((uintptr_t)CPU + 4 * ((sym) - accu_lcp_cpu))

_Static_assert(sizeof(struct clock) == LCP_CLOCK_BYTES && offsetof(struct clock, stage) == LCP_STAGE &&
    offsetof(struct clock, previous) == LCP_EDGE && offsetof(struct clock, offer_lo) == LCP_OFFER &&
    offsetof(struct clock, release_lo) == LCP_RELEASE && offsetof(struct clock, cpu_lo) == LCP_CPU &&
    offsetof(struct clock, last) == LCP_NEGATIVE && offsetof(struct clock, first_hit) == LCP_POSITIVE &&
    offsetof(struct clock, tags_open) == LCP_OPEN_TAG && offsetof(struct clock, tags_close) == LCP_CLOSE_TAG &&
    sizeof(struct row) == ROW_BYTES &&
#if defined(ACCU_LCP_SP_LENGTH)
    offsetof(struct packet, rows) == 180 &&
#elif defined(ACCU_LCP_SP_PLACEMENT)
    offsetof(struct packet, rows) == 176 &&
#else
    offsetof(struct packet, rows) == 164 &&
#endif
    sizeof REPORT + 64 <= ACCU_probe_packet_BYTES && sizeof LIVE <= ACCU_cache_pressure_live_BYTES,
    "LCP1 sampler ABI and packet size");
_Static_assert((CPU_A & 0x1fff) == (CPU_ALIAS & 0x1fff) && (CPU_A & 0x1fff) != (CPU_HOT & 0x1fff) &&
    ((ACCU_SCRATCH_BASE + ACCU_cache_pressure_live_OFFSET) & 0x1fff) == 0x1000 &&
    PRIMER_OFFSET + 512 < SCAN_OFFSET && SCAN_OFFSET + SCAN_WORDS * 4 < COMMAND_OFFSET &&
    COMMAND_OFFSET + LIST_WORDS * 4 < ACCU_PROBE_PACKET_OFFSET && PAGE + 0x1c0 + 3208 < RESIDENT &&
    RESIDENT + 4096 < COLOR && COLOR + COLOR_WORDS * 4 + 8 < DEPTH &&
    SCA_SOURCE + LCP_SP_COUNT * SCA_SOURCE_STEP < SCA_DEST &&
    SCA_DEST + LCP_SP_COUNT * SCA_DEST_STEP < PAGE, "LCP1 disjoint memory and selected cache conflict");
#ifdef ACCU_LCP_SP_PLACEMENT
_Static_assert((DONOR_BASE & 0x7ff) == (SCA_SOURCE & 0x7ff) &&
    (DONOR_TEXTURE & 0x7ff) == (SCA_SOURCE & 0x7ff) &&
    (SCA_READ_BYTES & 7) == 0 && SCA_READ_BYTES < SCA_SOURCE_STEP &&
    (ACCU_SCRATCH_BASE & 0xffffff) + COMMAND_OFFSET + LIST_WORDS * 4 < DONOR_BASE - 16 &&
    DONOR_BASE + DONOR_BYTES + 16 < (ACCU_SCRATCH_BASE & 0xffffff) + ACCU_PROBE_PACKET_OFFSET &&
    SCA_DEST + LCP_SP_COUNT * SCA_DEST_STEP < DONOR_TEXTURE - 16 &&
    DONOR_TEXTURE + DONOR_BYTES + 16 < PAGE, "LCP4 donor spans and guards");
#endif

static inline uint32_t *cached(unsigned addr)
{
    return (void *)(uintptr_t)(0x80000000 | addr);
}

static inline volatile uint32_t *ram(unsigned addr)
{
    return UncachedAddr(cached(addr));
}

static uint32_t hash_more(uint32_t h, const volatile uint32_t *words, unsigned count)
{
    for (unsigned i = 0; i < count; ++i)
        h = (h ^ words[i]) * 16777619u;
    return h;
}

static uint32_t hash(const volatile uint32_t *words, unsigned count)
{
    return hash_more(2166136261u, words, count);
}

static bool idle(void)
{
    return (sp[4] & 0xd) == 1 && !ai[1] && !(ai[3] & 0xc0000000u) && !((*pi | *si) & 3);
}

static bool configure_video(void)
{
    const uint32_t mode[] = {
        VI_CONTROL, PhysicalAddr(SCAN), 320, 1023, 0, 0x03e52239,
        525, 3093, 0x0c150c15, H_OPEN, V_WINDOW, 0x000e0204, 512, 1024,
    };
    vi[0] = 0;
    for (unsigned i = 1; i < sizeof mode / sizeof *mode; ++i)
        if (i != 4)
            vi[i] = mode[i];
    dma_barrier();
    return accu_vi_start_scanout(mode[0], mode[9], mode[10]);
}

static inline unsigned xy(unsigned x, unsigned y)
{
    return x * 4 << 12 | y * 4;
}

static bool run_untimed(const uint32_t *words, unsigned count)
{
    memcpy(PRIMER, words, count * 4);
    data_cache_hit_writeback(PRIMER, count * 4);
    const uint32_t start = PhysicalAddr(PRIMER);
    dma_barrier();
    dpc[DPC_START] = start;
    dpc[DPC_END] = start + count * 4;
    dma_barrier();

    const bool done = accu_rdp_wait_dp();
    *mi_mode = 0x800;
    dma_barrier();
    return done && dpc[DPC_CURRENT] == start + count * 4 && !(dpc[DPC_STATUS] & IDLE_DPC) &&
        !(*mi_interrupt & MI_DP);
}

static bool prime(void)
{
    /* The full-TMEM RGBA16 LoadTile used before LPO1's narrow primer. */
    static const uint32_t words[] = {
        0xe7000000, 0, 0xef000000, 0, 0xfd10003f, RESIDENT,
        0xf5102000, 0x07000000, 0xe6000000, 0, 0xf4000000, 0x070fc07c,
        0xe9000000, 0,
    };
    return run_untimed(words, sizeof words / sizeof *words);
}

static bool resident_witness(struct row *r)
{
    /* Execute the copy rectangles only after the measured list and DMA drain.
     * TMEM words 0 and 504 are inside and outside both tested uploads. */
    const uint32_t words[] = {
        0xe7000000, 0, 0xff10001f, COLOR, 0xed000000, xy(32, 4),
        0xf5100200, 0, 0xf2000000, xy(3, 0), 0xef200000, 0,
        0xe4000000 | xy(7, 1), xy(4, 1), 0, 0x10000400,
        0xe7000000, 0, 0xf5100200 | 504, 0, 0xf2000000, xy(3, 0), 0xef200000, 0,
        0xe4000000 | xy(15, 1), xy(12, 1), 0, 0x10000400,
        0xe9000000, 0,
    };
    if (!run_untimed(words, sizeof words / sizeof *words))
        return false;

    volatile const uint32_t *const color = ram(COLOR);
    volatile const uint32_t *const depth = ram(DEPTH);
    for (unsigned i = 0; i < 2; ++i) {
        r->copied[i] = color[18 + i];
        r->resident_copy[i] = color[22 + i];
    }
    for (unsigned i = 0; i < COLOR_WORDS; ++i) {
        const uint32_t expected = i == 18 || i == 19 ? (r->upload ? UPLOAD_WORD : RESIDENT_WORD)
            : i == 22 || i == 23 ? RESIDENT_WORD : BACKGROUND;
        r->color_guard |= color[i] ^ expected;
        r->depth_guard |= depth[i] ^ BACKGROUND;
    }
    r->color_guard |= (color[-1] ^ GUARD) | (color[COLOR_WORDS] ^ GUARD);
    r->depth_guard |= (depth[-1] ^ GUARD) | (depth[COLOR_WORDS] ^ GUARD);
    return !r->color_guard && !r->depth_guard;
}

static void stage_list(struct row *r)
{
    const uint64_t combiner = RDPQ_COMBINER_TEX_SHADE;
    /* Use the LPO1 command shape and leave every group slot intact. */
    const uint32_t group[GROUP_WORDS] = {
        0xe7000000, 0, 0xff1000ff, COLOR, 0xfd100000, r->source,
        0xfc000000 | ((combiner >> 32) & 0xffffff), (uint32_t)combiner,
        0xef882c3f, 0x00552078, 0xf5100000, 0x07000000,
        r->upload ? 0xe6000000 : 0, 0,
        r->upload ? 0xf3000000 : 0, r->upload ? 0x07000000 | ((r->bytes / 2 - 1) << 12) | r->dxt : 0,
        0xf5100400, 0x00080200, 0xf2000000, 0x0001c01c,
        0xfc000000 | ((combiner >> 32) & 0xffffff), (uint32_t)combiner,
        0xef882c3f, 0x00552078, 0xef882c3f, 0x00552078,
    };

    for (unsigned i = 0; i < GROUPS; ++i)
        memcpy(COMMANDS + i * GROUP_WORDS, group, sizeof group);
    COMMANDS[LIST_WORDS - 2] = 0xe9000000;
    COMMANDS[LIST_WORDS - 1] = 0;
    data_cache_hit_writeback(COMMANDS, LIST_WORDS * 4);
    dma_barrier();
    r->command_hash = hash(UncachedAddr(COMMANDS), LIST_WORDS);
}

static void fill_backing(unsigned addr, unsigned words, uint32_t value)
{
    data_cache_hit_writeback_invalidate(cached(addr) - 1, (words + 2) * 4);
    volatile uint32_t *const dst = ram(addr);
    dst[-1] = dst[words] = GUARD;
    for (unsigned i = 0; i < words; ++i)
        dst[i] = value;
}

static void seed_link(unsigned addr, unsigned next)
{
    data_cache_hit_writeback_invalidate(cached(addr), 16);
    volatile uint32_t *const dst = ram(addr);
    dst[0] = 0x80000000 | next;
    dst[1] = addr ^ GUARD;
    dst[2] = GUARD;
    dst[3] = ~GUARD;
}

#ifdef ACCU_LCP_CPU_SPACING
_Static_assert(LCP_PLAN_PERIOD + sizeof LIVE_PERIOD <= ACCU_cache_pressure_live_BYTES,
               "LCP3 sampler period scratch");

static unsigned cpu_second_slots(unsigned mode)
{
    /* One bit for each dependent LW. Set bits visit the congruent alias.
     * Warm and full repeat the original two links with distinct residency. */
    static const uint8_t patterns[CPU_MODES] = {
        [CPU_WARM] = 0xaa, [CPU_FULL] = 0xaa, [CPU_HALF] = 0xcc,
        [CPU_QUARTER] = 0xf0, [CPU_CLUSTER] = 0xe2,
    };
    return patterns[mode];
}

static void cpu_links(unsigned mode, uint32_t words[2][4])
{
    const unsigned second = mode == CPU_WARM ? CPU_HOT : CPU_ALIAS;
    const unsigned slots = cpu_second_slots(mode);
    const unsigned count = mode <= CPU_FULL ? 2 : LCP_LW_PER_BLOCK;
    const unsigned bases[] = {CPU_A, second};
    unsigned used[2] = {0};
    unsigned line[LCP_LW_PER_BLOCK], word[LCP_LW_PER_BLOCK];
    for (unsigned i = 0; i < 2; ++i) {
        words[i][0] = 0;
        words[i][1] = bases[i] ^ GUARD;
        words[i][2] = GUARD;
        words[i][3] = ~GUARD;
    }

    for (unsigned i = 0; i < count; ++i) {
        line[i] = slots >> i & 1;
        word[i] = used[line[i]]++;
    }
    for (unsigned i = 0; i < count; ++i) {
        const unsigned next = (i + 1) & (count - 1);
        words[line[i]][word[i]] = 0x80000000 | (bases[line[next]] + 4 * word[next]);
    }
}

static void seed_cpu(unsigned mode)
{
    if (mode <= CPU_FULL) {
        const unsigned second = mode == CPU_WARM ? CPU_HOT : CPU_ALIAS;
        seed_link(CPU_A, second);
        seed_link(second, CPU_A);
        return;
    }
    uint32_t words[2][4];
    cpu_links(mode, words);

    const unsigned bases[] = {CPU_A, CPU_ALIAS};
    for (unsigned i = 0; i < 2; ++i) {
        const unsigned base = bases[i];
        data_cache_hit_writeback_invalidate(cached(base), 16);
        for (unsigned j = 0; j < 4; ++j)
            ram(base)[j] = words[i][j];
    }
}
#endif

static uint32_t sp_word(unsigned group, unsigned word)
{
    return 0x367e194du ^ (group * 0x13579bdfu) ^ (word * 0x01000101u);
}

#ifdef ACCU_LCP_PROGRESS
static void seed_donor(unsigned base)
{
    fill_backing(base, DONOR_BYTES / 4, GUARD);
    for (unsigned i = 0; i < LCP_SP_COUNT; ++i)
        for (unsigned j = 0; j < SCA_READ_BYTES / 4; ++j)
            ram(base + i * SCA_SOURCE_STEP)[j] = sp_word(i, j);
}

static uint32_t donor_guard(unsigned base)
{
    const volatile uint32_t *const data = ram(base);
    uint32_t mismatch = (*ram(base - 4) ^ GUARD) | (data[DONOR_BYTES / 4] ^ GUARD);
    for (unsigned i = 0; i < LCP_SP_COUNT; ++i)
        for (unsigned j = 0; j < SCA_SOURCE_STEP / 4; ++j)
            mismatch |= data[i * (SCA_SOURCE_STEP / 4) + j] ^
                (j < SCA_READ_BYTES / 4 ? sp_word(i, j) : GUARD);
    return mismatch;
}
#endif

static unsigned sp_source(const struct row *r)
{
#ifdef ACCU_LCP_SP_PLACEMENT
    return r->donor;
#else
    (void)r;
    return SCA_SOURCE;
#endif
}

#ifdef ACCU_LCP_CADENCE
static unsigned sp_read_bytes(const struct row *r)
{
#ifdef ACCU_LCP_SP_LENGTH
    return r->sp_bytes ? r->sp_bytes : SCA_READ_BYTES;
#else
    (void)r;
    return SCA_READ_BYTES;
#endif
}
#endif

#ifdef ACCU_LCP_CADENCE
static bool active_slot(unsigned mode, unsigned slot)
{
    return mode == SP_READ || (mode == SP_ALTERNATE && !(slot & 1)) ||
        (mode == SP_DENSE && slot < LCP_SP_COUNT / 2);
}
#endif

static void stage_sp(const struct row *r)
{
    const unsigned mode = r->dma;
    sp[4] = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR |
        SP_WSTATUS_CLEAR_SSTEP | SP_WSTATUS_SET_INTR_BREAK | SP_WSTATUS_CLEAR_SIG0;
    for (unsigned i = 0; i < accu_lcp_rsp_end - accu_lcp_rsp; ++i)
        imem[SCA_RSP_PC / 4 + i] = accu_lcp_rsp[i];
#ifdef ACCU_LCP_CADENCE
    volatile uint32_t *slot = imem + RSP_PC(accu_lcp_rsp_first) / 4;

    for (unsigned i = 0; i < LCP_SP_COUNT; ++i, slot += LCP_SP_SLOT_BYTES / 4) {
        const bool read = active_slot(mode, i);
        slot[2] = read ? 0x40921000u : 0; /* MTC0 s2,RD_LEN. */
        slot[4] = 0x26940000u | read;     /* ADDIU s4,s4,read. */
        slot[5] = 0x26100000u | (read ? SCA_SOURCE_STEP : 0);
    }
    *pc = SCA_RSP_PC;
    dmem[LCP_SP_ARG_DRAM / 4] = sp_source(r);
    dmem[LCP_SP_ARG_LOCAL / 4] = SCA_RSP_READ_LOCAL;
    /* RSP Programmer's Guide, DMA Addressing Bits: length is encoded as
     * bytes minus one. Count and skip stay zero for every incoming row. */
    dmem[LCP_SP_ARG_LEN / 4] = sp_read_bytes(r) - 1;
    dmem[LCP_SP_ARG_STRIDE / 4] = SCA_SOURCE_STEP;
    dmem[LCP_SP_READS / 4] = 0;
#else
    imem[RSP_PC(accu_lcp_rsp_offer) / 4] = mode == SP_LOCAL ? 0 : 0x40921000u | ((mode == SP_WRITE) << 11);
    *pc = SCA_RSP_PC;
    dmem[LCP_SP_ARG_DRAM / 4] = mode == SP_WRITE ? SCA_DEST : sp_source(r);
    dmem[LCP_SP_ARG_LOCAL / 4] = mode == SP_WRITE ? SCA_RSP_WRITE_LOCAL : SCA_RSP_READ_LOCAL;
    dmem[LCP_SP_ARG_LEN / 4] = (mode == SP_WRITE ? SCA_SHORT_BYTES : SCA_READ_BYTES) - 1;
    dmem[LCP_SP_ARG_STRIDE / 4] = mode == SP_WRITE ? SCA_DEST_STEP : SCA_SOURCE_STEP;
#endif
    dmem[LCP_SP_DONE / 4] = dmem[LCP_SP_SUM / 4] = dmem[LCP_SP_OVERRUN / 4] = 0;
    dmem[SCA_RSP_WRITE_LOCAL / 4] = UPLOAD_WORD;
    dmem[SCA_RSP_WRITE_LOCAL / 4 + 1] = RESIDENT_WORD;
    dmem[SCA_RSP_READ_LOCAL / 4 - 1] = dmem[(SCA_RSP_READ_LOCAL + SCA_READ_BYTES) / 4] = GUARD;

    for (unsigned i = 0; i < SCA_READ_BYTES / 4; ++i)
        dmem[SCA_RSP_READ_LOCAL / 4 + i] = sp_word(0, i);
    fill_backing(SCA_DEST, LCP_SP_COUNT * SCA_DEST_STEP / 4, GUARD);
    dma_barrier();
}

static void sp_data(struct row *r)
{
#ifdef ACCU_LCP_CADENCE
    unsigned reads = 0;
    uint32_t expected_sum = 0;
    for (unsigned i = 0; i < LCP_SP_COUNT; ++i) {
        reads += active_slot(r->dma, i);
        expected_sum += sp_word(reads ? reads - 1 : 0, 0);
    }

    const unsigned last = reads ? reads - 1 : 0;
    const bool read = reads != 0, write = false;
    const unsigned bytes = sp_read_bytes(r);
    if (r->sp_reads != reads)
        r->flags |= BAD_SP;
#else
    const bool read = r->dma == SP_READ;
    const bool write = r->dma == SP_WRITE;
    const unsigned last = read ? LCP_SP_COUNT - 1 : 0;

    const unsigned bytes = SCA_READ_BYTES;
    uint32_t expected_sum = 0;
#endif
    volatile const uint32_t *const local = dmem + SCA_RSP_READ_LOCAL / 4;
    r->sp_hash = hash(local, SCA_READ_BYTES / 4);
    r->sp_guards = (local[-1] ^ GUARD) | (local[SCA_READ_BYTES / 4] ^ GUARD);
    for (unsigned i = 0; i < SCA_READ_BYTES / 4; ++i)
        r->sp_guards |= local[i] ^ sp_word(i < bytes / 4 ? last : 0, i);
    for (unsigned i = 0; i < LCP_SP_COUNT; ++i) {
#ifndef ACCU_LCP_CADENCE
        expected_sum += sp_word(read ? i : 0, 0);
#endif
        volatile const uint32_t *const dest = ram(SCA_DEST + i * SCA_DEST_STEP);
        r->sp_guards |= (dest[-1] ^ GUARD) | (dest[0] ^ (write ? UPLOAD_WORD : GUARD)) |
            (dest[1] ^ (write ? RESIDENT_WORD : GUARD));

        for (unsigned word = 2; word < SCA_DEST_STEP / 4; ++word)
            r->sp_guards |= dest[word] ^ GUARD;
    }
    if (r->sp_guards || r->sp_sum != expected_sum)
        r->flags |= BAD_DATA;
    if ((r->sp_status & 0x8f) != 0x83 || r->sp_pc != RSP_PC(accu_lcp_rsp_break) + 4 ||
        r->sp_count != LCP_SP_COUNT)
        r->flags |= BAD_SP;
    if (read &&
            (r->sp_mem != SCA_RSP_READ_LOCAL + bytes || r->sp_rd != 0xff8 ||
                 r->sp_dram != sp_source(r) + last * SCA_SOURCE_STEP + bytes))
        r->flags |= BAD_SP;

    if (write && (r->sp_mem != SCA_RSP_WRITE_LOCAL + SCA_SHORT_BYTES || r->sp_wr != 0xff8 ||
                  r->sp_dram != SCA_DEST + (LCP_SP_COUNT - 1) * SCA_DEST_STEP + SCA_SHORT_BYTES))
        r->flags |= BAD_SP;
}

static struct clock clock_plan(const struct row *r, unsigned end)
{
    struct clock c = {.end = end, .first = 0x80000000 | CPU_A,
        .second = 0x80000000 | (r->clean ? CPU_ALIAS : CPU_HOT), .delay = 0};
    switch (r->observer) {
    case CURRENT:
        c.watch = 0xa4100008;
        c.mask = UINT32_MAX;
        c.match = end;
        break;
    case IRQ:
    case SP_END:
        c.watch = 0xa4300008;
        c.match = c.mask = r->observer == IRQ ? MI_DP : MI_SP;
        break;
    case MID_TMEM:
        c.watch = 0xa410001c;
        c.delay = 1536;
        break;
    case SP_START:
        c.watch = 0xa4040010;
        c.match = c.mask = SP_STATUS_SIG0;
        break;
    default:
        break;
    }
    return c;
}

static bool arm_commands(const struct packet *p)
{
    const uint32_t start = TICKS_READ();
    dpc[DPC_START] = p->command;
    dpc[DPC_END] = p->command;
    dma_barrier();
    while (TICKS_READ() - start < TICKS_FROM_MS(3))
        if (dpc[DPC_CURRENT] == p->command && !(dpc[DPC_STATUS] & (IDLE_DPC & ~0x20)))
            return !(*mi_interrupt & (MI_SP | MI_DP));
    return false;
}

static bool cpu_data(struct row *r)
{
    const struct clock *const c = &r->clock;
    const unsigned second = r->clean ? CPU_ALIAS : CPU_HOT;
    const uint32_t second_tag = ((second >> 4) & 0xffffff00) | 0xc0;
    const uint32_t first_tag = r->clean ? second_tag : ((CPU_A >> 4) & 0xffffff00) | 0xc0;
    volatile const uint32_t *const a = ram(CPU_A);
    volatile const uint32_t *const b = ram(second);
    const bool tags = c->blocks && c->next == c->first &&
        (c->tags_open[0] & 0xffffffc0) == first_tag && (c->tags_close[0] & 0xffffffc0) == first_tag &&
        (c->tags_open[1] & 0xffffffc0) == second_tag && (c->tags_close[1] & 0xffffffc0) == second_tag;
#ifdef ACCU_LCP_CPU_SPACING
    const unsigned slots = cpu_second_slots(r->clean);
    /* Bit zero compares to the preceding block's last slot or the primed
     * alias. No data access in the timed loop uses these indices except LW. */
    r->miss_slots = r->clean ? slots ^ (((slots << 1) | (slots >> 7)) & 0xff) : 0;
    r->cpu_refills = c->blocks * __builtin_popcount(r->miss_slots);
    uint32_t words[2][4];
    cpu_links(r->clean, words);
    for (unsigned i = 0; i < 4; ++i)
        if (a[i] != words[0][i] || b[i] != words[1][i])
            return false;
    return tags;
#else
    return tags && a[0] == c->second && b[0] == c->first && a[1] == (CPU_A ^ GUARD) && b[1] == (second ^ GUARD) &&
        a[2] == GUARD && b[2] == GUARD && a[3] == ~GUARD && b[3] == ~GUARD;
#endif
}

static unsigned stop_age(unsigned observer)
{
#ifdef ACCU_LCP_PROGRESS
    if (observer == EARLY_CPU)
        return EARLY_AGE;
#ifdef ACCU_LCP_SP_PLACEMENT
    if (observer == LATE_CPU)
        return LATE_AGE;
#endif
#else
    (void)observer;
#endif
    return LCP_STOP_AGE;
}

static void capture(struct row *r, const struct packet *p)
{
    if (!idle() || !prime()) {
        r->flags |= BAD_SETUP;
        return;
    }
    fill_backing(r->source, r->bytes / 4, UPLOAD_WORD);
    fill_backing(COLOR, COLOR_WORDS, BACKGROUND);
    fill_backing(DEPTH, COLOR_WORDS, BACKGROUND);
    stage_list(r);
    stage_sp(r);
#ifdef ACCU_LCP_CPU_SPACING
    seed_cpu(r->clean);
#else
    seed_link(CPU_A, r->clean ? CPU_ALIAS : CPU_HOT);
    seed_link(r->clean ? CPU_ALIAS : CPU_HOT, CPU_A);
#endif
    dma_barrier();

    if (!arm_commands(p)) {
        r->flags |= BAD_SETUP;
        return;
    }
    LIVE = clock_plan(r, p->command_end);
#ifdef ACCU_LCP_CPU_SPACING
    r->cpu_period = r->clean > CPU_FULL ? LCP_PACED_PERIOD : 0;
    LIVE_PERIOD = r->cpu_period;
#endif
    r->vi_before = vi[4];
    r->tmem_before = dpc[TMEM];
    r->ri_before = *ri;
    ((void (*)(struct clock *, const void *))(uintptr_t)CPU)(&LIVE, CPU);
    r->clock = LIVE;

    const struct clock *const c = &r->clock;
    if (!c->stage) {
        r->flags |= BAD_PHASE;
        return;
    }
    r->tmem_at_close = dpc[TMEM];
    r->close_mi = *mi_interrupt;
    r->close_dp = dpc[DPC_STATUS];
    r->close_sp = sp[4];
    r->drain_lo = TICKS_READ();

    if ((r->close_mi & (MI_SP | MI_DP)) != (MI_SP | MI_DP) ||
        (r->close_dp & IDLE_DPC) || (r->close_sp & 0xf) != 3) {
        while (TICKS_READ() - r->drain_lo < TICKS_FROM_MS(40)) {
            if ((*mi_interrupt & (MI_SP | MI_DP)) == (MI_SP | MI_DP) &&
                !(dpc[DPC_STATUS] & IDLE_DPC) && (sp[4] & 0xf) == 3)
                break;
        }
    }
    r->drain_hi = TICKS_READ();
    r->tmem_after = dpc[TMEM];
    r->vi_after = vi[4];
    r->dp_start = dpc[DPC_START];
    r->dp_end = dpc[DPC_END];
    r->dp_current = dpc[DPC_CURRENT];
    r->dp_status = dpc[DPC_STATUS];
    r->raw_mi = *mi_interrupt;
    r->sp_status = sp[4];
    r->sp_pc = *pc & 0xffc;
    r->sp_mem = sp[0];
    r->sp_dram = sp[1];
    r->sp_rd = sp[2];
    r->sp_wr = sp[3];
    r->sp_count = dmem[LCP_SP_DONE / 4];
    r->sp_sum = dmem[LCP_SP_SUM / 4];
    r->sp_overrun = dmem[LCP_SP_OVERRUN / 4];
#ifdef ACCU_LCP_CADENCE
    r->sp_reads = dmem[LCP_SP_READS / 4];
#endif
    if ((r->raw_mi & (MI_SP | MI_DP)) == (MI_SP | MI_DP) &&
        !(r->dp_status & IDLE_DPC) && (r->sp_status & 0xf) == 3)
        r->ri_after = *ri;
    sp[4] = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_SIG0;
    *mi_mode = 0x800;
    dma_barrier();
    r->ack = *mi_interrupt;

    if ((c->previous & 0x3fe) != LCP_LINE - 2 || (c->beam & 0x3fe) != LCP_LINE ||
        c->edge_hi - c->edge_lo > 96 || c->offer_lo - c->edge_hi < LCP_END_AGE ||
        c->offer_lo - c->edge_hi > LCP_END_AGE + 16 || c->release_lo - c->edge_hi < LCP_SP_AGE ||
        c->release_lo - c->edge_hi > LCP_SP_AGE + 24 || c->cpu_lo - c->release_hi > 24 ||
        c->cpu_hi - c->edge_hi < stop_age(r->observer) || !(r->ri_before & r->ri_after & 0x20000) ||
        vi[0] != VI_CONTROL || vi[1] != p->scan || vi[9] != H_OPEN || vi[10] != V_WINDOW)
        r->flags |= BAD_PHASE;
    if (r->dp_start != p->command || r->dp_end != p->command_end || r->dp_current != p->command_end ||
        (r->dp_status & IDLE_DPC) || (r->raw_mi & (MI_SP | MI_DP)) != (MI_SP | MI_DP) ||
        (r->ack & (MI_SP | MI_DP)) || (r->observer == MID_TMEM && !c->first_hit.hi))
        r->flags |= BAD_DP;

    if (!cpu_data(r))
        r->flags |= BAD_CPU;
#ifdef ACCU_LCP_SP_LENGTH
    /* The post-return status must still show the resident RSP in flight.
     * These observations follow the last measured CPU load. */
    if (r->observer == EARLY_CPU &&
        ((r->close_mi & MI_SP) || (r->close_sp & 0x83) != SP_STATUS_SIG0))
        r->flags |= BAD_PHASE;
#endif
    sp_data(r);
#ifdef ACCU_LCP_PROGRESS
    r->donor_guard = donor_guard(sp_source(r));
    if (r->donor_guard)
        r->flags |= BAD_DATA;
#endif
    if (r->flags & (BAD_DP | BAD_SP))
        return;

    volatile const uint32_t *const src = ram(r->source);
    r->source_guard = (src[-1] ^ GUARD) | (src[r->bytes / 4] ^ GUARD);
    for (unsigned i = 0; i < r->bytes / 4; ++i)
        r->source_guard |= src[i] ^ UPLOAD_WORD;
    r->source_hash = hash(src, r->bytes / 4);
#ifndef ACCU_LCP_PROGRESS
    r->scan_hash = hash(UncachedAddr(SCAN), SCAN_WORDS);
#endif
    if (r->source_guard ||
        r->command_hash != hash(UncachedAddr(COMMANDS), LIST_WORDS) ||
        !resident_witness(r))
        r->flags |= BAD_DATA;
}

static struct row plan(unsigned visit, unsigned arm)
{
#if defined(ACCU_LCP_SP_LENGTH)
    const unsigned bytes = sp_lengths[arm / COHORT];
    arm %= COHORT;
    return (struct row){.visit = visit, .observer = arm % LENGTH_OBSERVERS ? EARLY_CPU : QUIET,
        .dma = bytes ? SP_READ : SP_LOCAL, .clean = arm / LENGTH_OBSERVERS % ACTIVE_CPU_MODES,
        .upload = arm / (LENGTH_OBSERVERS * ACTIVE_CPU_MODES), .bytes = 2048, .dxt = 256,
        .source = PAGE + 0x1c8, .sp_bytes = bytes};
#elif defined(ACCU_LCP_SP_PLACEMENT)
    const unsigned donor = donors[arm / COHORT];
    arm %= COHORT;
    return (struct row){.visit = visit, .observer = arm % OBSERVERS, .donor = donor,
        .dma = arm / OBSERVERS % SP_TREATMENTS, .clean = arm / (OBSERVERS * SP_TREATMENTS) % ACTIVE_CPU_MODES,
        .upload = arm / (OBSERVERS * SP_TREATMENTS * ACTIVE_CPU_MODES), .bytes = 2048, .dxt = 256,
        .source = PAGE + 0x1c8};
#else
#ifdef ACCU_LCP_CADENCE
    const bool short_shape = true;
#else
    const bool short_shape = arm / (PER_VISIT / 2);
#endif
    return (struct row){.visit = visit, .observer = arm % OBSERVERS,
        .dma = arm / OBSERVERS % SP_TREATMENTS, .clean = arm / (OBSERVERS * SP_TREATMENTS) % CPU_MODES,
        .upload = arm / (OBSERVERS * SP_TREATMENTS * CPU_MODES) % 2,
        .bytes = short_shape ? 2048 : 3200, .dxt = short_shape ? 256 : 103,
        .source = PAGE + (short_shape ? 0x1c8 : 0x1c0)};
#endif
}

struct range { int32_t lo, hi; };

static void intersect(struct range *shared, uint32_t lo, uint32_t hi, const struct clock *c)
{
    const int32_t first = (int32_t)(lo - c->edge_hi);
    const int32_t last = (int32_t)(hi - c->edge_lo);
    if (first > shared->lo)
        shared->lo = first;
    if (last < shared->hi)
        shared->hi = last;
}

static bool matched_phase(const struct packet *p)
{
    for (unsigned visit = 0; visit < p->count / p->per_visit; ++visit) {
        struct range end = {0, INT32_MAX}, release = {0, INT32_MAX};
        for (unsigned i = 0; i < p->per_visit; ++i) {
            const struct clock *const c = &p->rows[visit * p->per_visit + i].clock;
            intersect(&end, c->offer_lo, c->offer_hi, c);
            intersect(&release, c->release_lo, c->release_hi, c);
        }

        if (end.lo > end.hi || release.lo > release.hi)
            return false;
    }
    return true;
}

#ifdef ACCU_LCP_PROGRESS
static void install_sampler(unsigned bytes, unsigned age)
{
    accu_install_code(CPU, accu_lcp_cpu, bytes);
    if (age == LCP_STOP_AGE)
        return;
    /* Change only ADDIU's deadline immediate. The loads, polling and
     * return path retain their addresses. No timed register read is added. */
    uint32_t *const slot = (uint32_t *)CPU + (accu_lcp_cpu_deadline - accu_lcp_cpu);
    *(volatile uint32_t *)UncachedAddr(slot) = (*accu_lcp_cpu_deadline & 0xffff0000) | age;
    dma_barrier();
    inst_cache_hit_invalidate(slot, sizeof *slot);
}

static unsigned compact_arm(unsigned index)
{
#ifdef ACCU_LCP_SP_LENGTH
    /* Run both pressures at the first boundary and the local control.
     * The last two quiet arms are the masked local CPU controls. */
    static const unsigned selected[] = {LEN_LOCAL, LEN_128, LEN_136};
    if (index >= 2 * (sizeof selected / sizeof *selected))
        return (index - 2 * (sizeof selected / sizeof *selected)) * LENGTH_OBSERVERS;
    return selected[index / ACTIVE_CPU_MODES] * COHORT + COHORT / 2 +
        index % ACTIVE_CPU_MODES * LENGTH_OBSERVERS;
#else
    const unsigned full_local = CPU_FULL * SP_TREATMENTS * OBSERVERS;
    const unsigned upload = COHORT / 2;
    if (index == COMPACT_ROWS - 2)
        return full_local;

    if (index == COMPACT_ROWS - 1)
        return upload;
    return index / SP_TREATMENTS * COHORT + upload + full_local + index % SP_TREATMENTS * OBSERVERS;
#endif
}
#endif

#if defined(ACCU_LCP_SP_LENGTH)
static void score(const struct packet *p, struct accu_result *result)
{
    /* NTSC reciprocal pilot: 128→136 added 332–356 warm and 1118–1414
     * joint TMEM ticks. The 256→264 holdout added 250–430 and 1386–1400.
     * Grade those continuation steps. Leave the smaller neighbors and
     * CPU progress cuts as signed measurements. */
    static const struct {
        unsigned lower, upper;
        struct range sp_only, joint;
    } steps[] = {
        {LEN_128, LEN_136, {180, 520}, {700, 1800}},
        {LEN_256, LEN_264, {120, 600}, {900, 1850}},
    };
    const bool full = p->count != p->per_visit;
    for (unsigned visit = 0; visit < p->count / p->per_visit; ++visit) {
        int32_t ticks[LENGTHS][ACTIVE_CPU_MODES][2] = {0};

        for (unsigned i = 0; i < p->per_visit; ++i) {
            const struct row *const r = &p->rows[visit * p->per_visit + i];
            if (r->observer != QUIET)
                continue;
            const uint32_t tmem = (r->tmem_after - r->tmem_before) & TMEM_MASK;
            if (!r->upload)
                accu_timing_check(result, tmem, 0, 0);
            else if (r->clean == CPU_WARM && r->dma == SP_LOCAL)
                accu_timing_check(result, tmem, 3300, 4200);
            for (unsigned length = 0; length < LENGTHS; ++length)
                if (r->sp_bytes == sp_lengths[length]) {
                    ticks[length][r->clean][r->upload] = tmem;
                    break;
                }
        }

        const unsigned count = full ? sizeof steps / sizeof *steps : 1;
        for (unsigned i = 0; i < count; ++i) {
            const int32_t (*before)[2] = ticks[steps[i].lower];
            const int32_t (*after)[2] = ticks[steps[i].upper];
            /* In Default the active masks are omitted. The warm and full
             * local mask controls still grade the zero-TMEM witness. */
            const int32_t warm = (after[CPU_WARM][1] - after[CPU_WARM][0]) -
                                 (before[CPU_WARM][1] - before[CPU_WARM][0]);
            const int32_t refilling = (after[CPU_FULL][1] - after[CPU_FULL][0]) -
                                      (before[CPU_FULL][1] - before[CPU_FULL][0]);
            accu_timing_check(result, warm, steps[i].sp_only.lo, steps[i].sp_only.hi);
            accu_timing_check(result, refilling - warm, steps[i].joint.lo, steps[i].joint.hi);
        }
    }
}
#elif defined(ACCU_LCP_SP_PLACEMENT)
static void score(const struct packet *p, struct accu_result *result)
{
    /* Reciprocal NTSC scout bands, in TMEM ticks and completed CPU loads.
     * The CPU progress cuts and individual device deadlines remain raw. */
    static const struct range placed_upload[PLACEMENTS] = {{4500, 5300}, {3500, 4400}, {3500, 4400}};
    static const struct range placed_joint[PLACEMENTS] = {{3450, 4350}, {2450, 3250}, {2200, 3050}};
    const bool full = p->count != p->per_visit;
    for (unsigned visit = 0; visit < p->count / p->per_visit; ++visit) {
        int32_t ticks[PLACEMENTS][ACTIVE_CPU_MODES][SP_TREATMENTS][2] = {0};
        int32_t refills[PLACEMENTS][SP_TREATMENTS][2] = {0};
        for (unsigned i = 0; i < p->per_visit; ++i) {
            const struct row *const r = &p->rows[visit * p->per_visit + i];
            if (r->observer != QUIET)
                continue;
            const uint32_t tmem = (r->tmem_after - r->tmem_before) & TMEM_MASK;
            if (!r->upload)
                accu_timing_check(result, tmem, 0, 0);
            else if (r->clean == CPU_WARM && r->dma == SP_LOCAL)
                accu_timing_check(result, tmem, 3300, 4200);
            for (unsigned place = 0; place < PLACEMENTS; ++place)
                if (r->donor == donors[place]) {
                    ticks[place][r->clean][r->dma][r->upload] = tmem;
                    if (r->clean == CPU_FULL)
                        refills[place][r->dma][r->upload] = r->cpu_refills;
                    break;
                }
        }

        int32_t upload_delta[PLACEMENTS];
        for (unsigned place = 0; place < PLACEMENTS; ++place) {
            const int32_t (*t)[SP_TREATMENTS][2] = ticks[place];
            const int32_t live_full = t[CPU_FULL][SP_READ][1] - t[CPU_FULL][SP_LOCAL][1];
            const int32_t active_loads = refills[place][SP_READ][1] - refills[place][SP_LOCAL][1];
            upload_delta[place] = live_full;
            accu_timing_check(result, live_full, placed_upload[place].lo, placed_upload[place].hi);
            accu_timing_check(result, active_loads, -72, -24);
            if (full) {
                const int32_t masked_full = t[CPU_FULL][SP_READ][0] - t[CPU_FULL][SP_LOCAL][0];
                const int32_t live_warm = t[CPU_WARM][SP_READ][1] - t[CPU_WARM][SP_LOCAL][1];
                const int32_t masked_warm = t[CPU_WARM][SP_READ][0] - t[CPU_WARM][SP_LOCAL][0];
                const int32_t joint = (live_full - masked_full) - (live_warm - masked_warm);
                const int32_t masked_loads = refills[place][SP_READ][0] - refills[place][SP_LOCAL][0];
                accu_timing_check(result, joint, placed_joint[place].lo, placed_joint[place].hi);
                accu_timing_check(result, masked_loads, -64, -16);
            }
        }

        for (unsigned place = 1; place < PLACEMENTS; ++place)
            accu_timing_check(result, upload_delta[place] - upload_delta[0], -1450, -540);
    }
}
#elif defined(ACCU_LCP_CPU_SPACING)
static void score(const struct packet *p, struct accu_result *result)
{
    /* Keep the masked control and original warm/local upload band. The
     * refill-spacing interaction itself has no calibrated timing band. */
    for (unsigned i = 0; i < p->completed; ++i) {
        const struct row *const r = &p->rows[i];
        if (r->observer != QUIET)
            continue;
        const uint32_t ticks = (r->tmem_after - r->tmem_before) & TMEM_MASK;
        if (!r->upload)
            accu_timing_check(result, ticks, 0, 0);
        else if (r->clean == CPU_WARM && r->dma == SP_LOCAL)
            accu_timing_check(result, ticks, 3300, 4200);
    }
}
#elif defined(ACCU_LCP_CADENCE)
static void score(const struct packet *p, struct accu_result *result)
{
    /* DPC_TMEM ticks from the direct-boot cadence pilot. */
    static const struct range bands[SP_MODES] = {
        [SP_READ] = {3450, 4850},
        [SP_ALTERNATE] = {850, 2050},
        [SP_DENSE] = {1250, 2400},
    };
    int32_t ticks[2][SP_MODES][2][2] = {0};
    for (unsigned i = 0; i < p->completed; ++i) {
        const struct row *const r = &p->rows[i];
        if (r->observer == QUIET)
            ticks[r->visit][r->dma][r->clean][r->upload] =
                (r->tmem_after - r->tmem_before) & TMEM_MASK;
    }

    for (unsigned visit = 0; visit < 2; ++visit) {
        int32_t upload[SP_MODES][2];
        int32_t interaction[SP_MODES];
        for (unsigned dma = 0; dma < SP_MODES; ++dma)
            for (unsigned clean = 0; clean < 2; ++clean) {
                const int32_t *const arm = ticks[visit][dma][clean];
                accu_timing_check(result, arm[0], 0, 0);
                upload[dma][clean] = arm[1] - arm[0];
            }

        accu_timing_check(result, upload[SP_LOCAL][0], 3300, 4200);
        const int32_t cpu = upload[SP_LOCAL][1] - upload[SP_LOCAL][0];
        for (unsigned dma = SP_READ; dma < SP_MODES; ++dma) {
            interaction[dma] = upload[dma][1] - upload[dma][0] - cpu;
            accu_timing_check(result, interaction[dma], bands[dma].lo, bands[dma].hi);
        }
        accu_timing_check(result, upload[SP_DENSE][1] - upload[SP_ALTERNATE][1], 250, 1150);
        accu_timing_check(result, interaction[SP_DENSE] - interaction[SP_ALTERNATE], -150, 800);
    }
}
#else
static void score(const struct packet *p, struct accu_result *result)
{
    /* Direct-console pilot bands, all in DPC_TMEM ticks. Entries are
     * pressure minus the corresponding warm/local upload-minus-NoOp. */
    static const struct range reference[2] = {{5200, 6200}, {3300, 4200}};
    static const struct range bands[2][2][SP_MODES] = {
        {{{0, 0}, {1100, 2300}, {0, 520}}, {{1450, 2550}, {6300, 8300}, {1700, 2850}}},
        {{{0, 0}, {650, 1450}, {0, 400}}, {{850, 1700}, {5350, 7000}, {1000, 1950}}},
    };
    int32_t counts[2][2][2][SP_MODES][2] = {0};
    for (unsigned i = 0; i < p->completed; ++i) {
        const struct row *const r = &p->rows[i];
        if (r->observer == QUIET)
            counts[r->visit][r->bytes == 2048][r->clean][r->dma][r->upload] =
                (r->tmem_after - r->tmem_before) & TMEM_MASK;
    }

    for (unsigned visit = 0; visit < 2; ++visit)
        for (unsigned shape = 0; shape < 2; ++shape) {
            const int32_t *const control = counts[visit][shape][0][SP_LOCAL];
            const int32_t base = control[1] - control[0];
            accu_timing_check(result, base, reference[shape].lo, reference[shape].hi);
            for (unsigned clean = 0; clean < 2; ++clean)
                for (unsigned dma = 0; dma < SP_MODES; ++dma) {
                    const int32_t *const arm = counts[visit][shape][clean][dma];
                    const struct range range = bands[shape][clean][dma];
                    accu_timing_check(result, arm[0], 0, 0);
                    accu_timing_check(result, arm[1] - arm[0] - base, range.lo, range.hi);
                }
        }
}
#endif

/* The CPU and SP can compete with texture uploads for RAM. Keep the observations
 * of the competing work with the load timing to distinguish contention from a
 * missed overlap. */
static void loadblock_pressure(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    const uint32_t status = C0_STATUS();

    C0_WRITE_STATUS(status & ~1u);
#ifdef ACCU_LCP_PROGRESS
    const uint32_t begin = TICKS_READ();
    const bool full = accu_test_argument() == FULL_MATRIX;
    const unsigned total = full ? ROWS : COMPACT_ROWS;
    const unsigned per_visit = full ? PER_VISIT : COMPACT_ROWS;
#else
    const unsigned total = ROWS, per_visit = PER_VISIT;
#endif
    struct packet *const p = &REPORT;
    *p = (struct packet){.magic = MAGIC, .version = VERSION, .count = total, .stride = sizeof(struct row),
        .per_visit = per_visit, .command = PhysicalAddr(COMMANDS), .command_end = PhysicalAddr(COMMANDS) + LIST_WORDS * 4,
        .primer = PhysicalAddr(PRIMER), .scan = PhysicalAddr(SCAN), .resident = RESIDENT, .color = COLOR, .depth = DEPTH,
        .sampler = (uintptr_t)CPU, .sampler_bytes = 4 * (accu_lcp_cpu_end - accu_lcp_cpu),
        .end_offer_pc = CPU_PC(accu_lcp_end_offer), .cpu_lw_pc = CPU_PC(accu_lcp_cpu_lw), .rsp_start = SCA_RSP_PC,
        .rsp_offer = RSP_PC(accu_lcp_rsp_offer), .rsp_break = RSP_PC(accu_lcp_rsp_break),
        .cpu_a = CPU_A, .cpu_hot = CPU_HOT, .cpu_alias = CPU_ALIAS, .sp_source = SCA_SOURCE, .sp_dest = SCA_DEST,
        .groups = GROUPS, .descriptors = LCP_SP_COUNT, .phase = LCP_LINE, .end_age = LCP_END_AGE,
        .release_age = LCP_SP_AGE, .sample_step = LCP_SAMPLE_STEP, .stop_age = LCP_STOP_AGE,
#ifdef ACCU_LCP_PROGRESS
        .early_age = EARLY_AGE,
#endif
#ifdef ACCU_LCP_SP_PLACEMENT
        .late_age = LATE_AGE,
#endif
    };
#ifdef ACCU_LCP_CADENCE
    if (RSP_PC(accu_lcp_rsp_offer) != RSP_PC(accu_lcp_rsp_first) + 8 ||
        RSP_PC(accu_lcp_rsp_break) != RSP_PC(accu_lcp_rsp_first) + LCP_SP_COUNT * LCP_SP_SLOT_BYTES + 16) {
        p->flags = BAD_SETUP;
        goto done;
    }
#endif
    if (p->sampler_bytes > ACCU_cache_pressure_code_BYTES || RSP_PC(accu_lcp_rsp_end) > 4096 || !idle()) {
        p->flags = BAD_SETUP;
        goto done;
    }

    for (unsigned i = 0; i < SCAN_WORDS; ++i)
        SCAN[i] = 0x39cf39cf ^ ((i & 15) << 17);
    data_cache_hit_writeback(SCAN, SCAN_WORDS * 4);
#ifdef ACCU_LCP_PROGRESS
    uint32_t scan_hash = 2166136261u;
#else
    const uint32_t scan_hash = hash(UncachedAddr(SCAN), SCAN_WORDS);
#endif
    fill_backing(RESIDENT, 4096 / 4, RESIDENT_WORD);
#if defined(ACCU_LCP_SP_LENGTH)
    seed_donor(SCA_SOURCE);
    p->ri_latency_before = *ri_latency;
#elif defined(ACCU_LCP_SP_PLACEMENT)
    for (unsigned i = 0; i < sizeof donors / sizeof *donors; ++i)
        seed_donor(donors[i]);
#else
    for (unsigned i = 0; i < LCP_SP_COUNT; ++i) {
        const unsigned start = SCA_SOURCE + i * SCA_SOURCE_STEP;
        fill_backing(start, SCA_READ_BYTES / 4, 0);

        for (unsigned j = 0; j < SCA_READ_BYTES / 4; ++j)
            ram(start)[j] = sp_word(i, j);
    }
#endif
    if (!configure_video()) {
        p->flags = BAD_SETUP;
        goto done;
    }
    const unsigned regs[] = {0, 1, 2, 6, 9, 10, 12, 13};

    for (unsigned i = 0; i < sizeof regs / sizeof *regs; ++i)
        p->vi[i] = vi[regs[i]];
    accu_install_code(CPU, accu_lcp_cpu, p->sampler_bytes);
#ifdef ACCU_LCP_PROGRESS
    unsigned installed_age = LCP_STOP_AGE;
#endif
    for (unsigned i = 0; i < total; ++i) {
        const unsigned visit = i / per_visit, index = i % per_visit;
        struct row *const r = &p->rows[p->completed++];

        const unsigned arm = visit ? per_visit - 1 - index : index;
#ifdef ACCU_LCP_PROGRESS
        *r = plan(visit, full ? arm : compact_arm(arm));
        const unsigned age = stop_age(r->observer);
        if (age != installed_age) {
            install_sampler(p->sampler_bytes, age);
            installed_age = age;
        }
#else
        *r = plan(visit, arm);
#endif
        capture(r, p);
#ifdef ACCU_LCP_PROGRESS
        /* Verify the whole immutable scanout array over eight consecutive
         * visits so hashing does not skip the next field. */
        const unsigned slice = i % SCAN_CHECK_VISITS, words = SCAN_WORDS / SCAN_CHECK_VISITS;
        scan_hash = hash_more(scan_hash, UncachedAddr(SCAN + slice * words), words);
        if (slice == SCAN_CHECK_VISITS - 1) {
            for (unsigned j = i - slice; j <= i; ++j)
                p->rows[j].scan_hash = scan_hash;
            if (scan_hash != SCAN_HASH)
                r->flags |= BAD_DATA;
            scan_hash = 2166136261u;
        }
#else
        if (r->scan_hash != scan_hash)
            r->flags |= BAD_DATA;
#endif
        p->flags |= r->flags;

        if (r->flags & (BAD_SETUP | BAD_DP | BAD_SP) || !r->clock.stage)
            break;
    }
    if (!p->flags && p->completed == p->count && !matched_phase(p))
        p->flags |= BAD_PHASE;
#ifdef ACCU_LCP_SP_LENGTH
    /* Sample RI only outside the launch and completion paths. */
    p->ri_latency_after = *ri_latency;
    if (p->ri_latency_before != p->ri_latency_after)
        p->flags |= BAD_SETUP;
#endif
done:
#ifdef ACCU_LCP_PROGRESS
    p->elapsed = TICKS_READ() - begin;
#endif
    C0_WRITE_STATUS(status);

    accu_probe_capture(TEST_ID, p, offsetof(struct packet, rows) + p->completed * sizeof(struct row));
    accu_exact(result, p->flags, 0);
    if (!p->flags) {
        accu_exact(result, p->completed, p->count);
        if (p->completed == p->count)
            score(p, result);
    }
}

#if defined(ACCU_LCP_SP_LENGTH)
static const struct accu_parameter_range ranges[] = {
    {FULL_MATRIX, FULL_MATRIX, 1, "Reciprocal DMA length sweep with early CPU progress"},
};
static const struct accu_parameters parameters = {.ranges = ranges, .range_count = 1};
const struct accu_test_meta accu_meta_2426 = {.parameters = &parameters};

ACCU_TEST_TABLE(accu_rdp_loadblock_sp_length_tests) = {
    ACCU_EXPANSION_TEST(TEST_ID, "rdp.loadblock-sp-length-steps", loadblock_pressure,
                        .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_2426),
    {0},
};
#elif defined(ACCU_LCP_SP_PLACEMENT)
static const struct accu_parameter_range ranges[] = {
    {FULL_MATRIX, FULL_MATRIX, 1, "Reciprocal donor placement and independent CPU progress"},
};
static const struct accu_parameters parameters = {.ranges = ranges, .range_count = 1};
const struct accu_test_meta accu_meta_2425 = {.parameters = &parameters};

ACCU_TEST_TABLE(accu_rdp_loadblock_sp_placement_tests) = {
    ACCU_EXPANSION_TEST(TEST_ID, "rdp.loadblock-sp-bank-placement", loadblock_pressure,
                        .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_2425),
    {0},
};
#elif defined(ACCU_LCP_CPU_SPACING)
ACCU_TEST_TABLE(accu_rdp_loadblock_cpu_spacing_tests) = {
    ACCU_ON_DEMAND(TEST_ID, "rdp.loadblock-cpu-spacing", loadblock_pressure,
                   .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI),
    {0},
};
#elif defined(ACCU_LCP_CADENCE)
ACCU_TEST_TABLE(accu_rdp_loadblock_joint_cadence_tests) = {
    ACCU_ON_DEMAND(TEST_ID, "rdp.loadblock-joint-cadence", loadblock_pressure,
                   .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI),
    {0},
};
#else
ACCU_TEST_TABLE(accu_rdp_loadblock_pressure_tests) = {
    ACCU_ON_DEMAND(TEST_ID, "rdp.loadblock-cpu-sp-pressure", loadblock_pressure,
                   .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI),
    {0},
};
#endif
