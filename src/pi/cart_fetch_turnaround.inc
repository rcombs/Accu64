#include "cart_fetch_turnaround_layout.h"

enum {
    FST_ID = 2511, FST_MAGIC = 0x46535431, /* FST1 */
    FSP_ID = 2514, FSP_MAGIC = 0x46535031, /* FSP1 */
    FPR_MAGIC = 0x46505231, FPR_FORWARD = 2, FPR_REVERSE = 3, /* FPR1 */
    FST_DPC_FORWARD = 2, FST_DPC_REVERSE = 3,
    FSP_DPC_FORWARD = 4, FSP_DPC_REVERSE = 5,
    FPR_GUARDS = 3, FPR_PLACEMENTS = 4, FPR_BODIES = 3, FPR_CELLS = FPR_PLACEMENTS * FPR_BODIES,
    FPR_BAD_TIME = 1u << 15,
    FST_BODY_COUNT = 6, FST_DMEM_ARMS = 10, FST_CELLS = FST_DMEM_ARMS + FST_BODY_COUNT,
    FST_WORDS = FST_SLOTS * 2 + 2 * CPW_GUARDS, FST_ROWS = PASSES * CPW_PHASES * FST_CELLS,
    FST_PI_BUSY_ERROR = 7,
};
enum { FST_DMEM, FST_RDRAM };
enum { FST_NOP1, FST_SW1, FST_SD1, FST_NOP8, FST_SW8, FST_SD8, FST_DELAY, FST_EARLY2, FST_EARLY4, FST_EARLY8 };

struct fst_arm {
    uint8_t body, slots, width;
    int8_t lead;
    uint8_t written; /* Address mask for positional arms. */
};
static const struct fst_arm fst_arms[FST_DMEM_ARMS] = {
    [FST_NOP1] = {FST_NOP1, 1, 0, -1, 0}, [FST_SW1] = {FST_SW1, 1, 4, -1, 0},
    [FST_SD1] = {FST_SD1, 1, 8, -1, 0}, [FST_NOP8] = {FST_NOP8, 8, 0, -1, 0},
    [FST_SW8] = {FST_SW8, 8, 4, -1, 0}, [FST_SD8] = {FST_SD8, 8, 8, -1, 0},
    [FST_DELAY] = {FST_NOP1, 1, 4, 0, 0}, [FST_EARLY2] = {FST_NOP1, 1, 4, 2, 0},
    [FST_EARLY4] = {FST_NOP1, 1, 4, 4, 0}, [FST_EARLY8] = {FST_NOP1, 1, 4, 8, 0},
};

enum {
    FSP_NOP, FSP_SW_ALL, FSP_SD_ALL, FSP_SW_FIRST, FSP_SW_LAST, FSP_SW_ENDS, FSP_SW_LAST2,
    FSP_SD_FIRST, FSP_SD_LAST, FSP_SD_ENDS, FSP_SD_LAST2, FSP_LATE, FSP_CELLS,
    FSP_BODIES = FST_BODY_COUNT + 9,
};
static const struct fst_arm fsp_arms[FSP_CELLS] = {
    [FSP_NOP] = {FST_NOP8, 8, 0, -1, 0},
    [FSP_SW_ALL] = {FST_SW8, 8, 4, -1, 0},
    [FSP_SD_ALL] = {FST_SD8, 8, 8, -1, 0},
    [FSP_SW_FIRST] = {6, 8, 4, -1, 0x80},
    [FSP_SW_LAST] = {7, 8, 4, -1, 0x80},
    [FSP_SW_ENDS] = {8, 8, 4, -1, 0xc0},
    [FSP_SW_LAST2] = {9, 8, 4, -1, 0xc0},
    [FSP_SD_FIRST] = {10, 8, 8, -1, 0x80},
    [FSP_SD_LAST] = {11, 8, 8, -1, 0x80},
    [FSP_SD_ENDS] = {12, 8, 8, -1, 0xc0},
    [FSP_SD_LAST2] = {13, 8, 8, -1, 0xc0},
    [FSP_LATE] = {14, 8, 0, -1, 0},
};
static const uint8_t fpr_bodies[FPR_BODIES] = {FSP_NOP, FSP_SW_FIRST, FSP_SD_FIRST};
static const uintptr_t fpr_addresses[] = {FPR_SINK_ROW, FPR_NEAR_ROW, FPR_OTHER_BANK, FPR_RESET_ROW, FPR_RESET_BANK};

struct fpr_trace {
    uint32_t address, open, close, word, reset, remote, finish;
};
struct fpr_work {
    struct cpw_work caller;
    struct fpr_trace prime;
};
#define FPR_LIVE (*(struct fpr_work *)ACCU_SCRATCH(cop1_zero_live))

struct fst_row {
    uint32_t visit, cell, flags, mi_before, mi_after, pi_before, pi_after;
    struct cpw_work work;
    uint32_t settled[FST_WORDS];
};
struct fst_packet {
    uint32_t magic, version, stride, expected, complete, flags, elapsed, profile;
    uint32_t runner, jump, dmem, ram, rom_offset, rom_stride, body_bytes, age;
    struct accu_cart_identity cart;
    uint32_t qualified, timing[2][8];
    struct mpt_state before, after;
    uint32_t video_saved[14], video_live[14], video_restored[14];
    uint32_t saved[2][FST_WORDS], restored[2][FST_WORDS];
    struct fst_row rows[FST_ROWS];
    struct fpr_trace primes[PASSES * CPW_PHASES * FPR_CELLS];
    uint32_t prime_saved[sizeof fpr_addresses / sizeof *fpr_addresses][FPR_GUARDS];
    uint32_t phase_origin;
};
#define FST_REPORT (*(struct fst_packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof(struct fst_row) == 184 && offsetof(struct fst_packet, rows) == 736 &&
               (unsigned)FSP_CELLS <= FST_CELLS && sizeof FST_REPORT <= ACCU_probe_packet_BYTES, "FST1/FSP1 packet layout");
_Static_assert(!(PSW_RAM & 7) && !(CPW_DMEM & 7) &&
               (CPW_DMEM & 0xfff) + FST_SLOTS * 8 + CPW_GUARDS * 4 <= 0x1000,
               "FST1 aligned guarded store slots");
_Static_assert((PSW_RAM + FST_LAST) / 16 == (PSW_RAM + FST_LAST - 8) / 16,
               "FSP1 uses two aligned slots in the same RDRAM line");
_Static_assert(CPW_BODY_BYTES <= FST_ROM_COPY && FST_ROM_STRIDE % FST_ROM_PAGE == 0,
               "FST1 ROM replicas preserve page alignment across bodies");
_Static_assert(offsetof(struct fpr_work, prime) == FPR_ADDRESS && offsetof(struct fpr_work, prime.finish) == FPR_FINISH &&
               sizeof FPR_LIVE <= ACCU_cop1_zero_live_BYTES && (unsigned)FPR_CELLS <= FST_CELLS,
               "FPR1 shared caller work and raw record layout");
_Static_assert(((PSW_RAM ^ FPR_SINK_ROW) >> 11) == 0 && ((PSW_RAM ^ FPR_NEAR_ROW) >> 20) == 0 &&
               ((PSW_RAM ^ FPR_NEAR_ROW) >> 11) != 0 && ((PSW_RAM ^ FPR_OTHER_BANK) >> 20) != 0 &&
               ((FPR_RESET_ROW ^ FPR_NEAR_ROW) >> 20) == 0 && ((FPR_RESET_ROW ^ FPR_NEAR_ROW) >> 11) != 0 &&
               ((PSW_RAM ^ FPR_RESET_ROW) >> 11) != 0 && ((FPR_RESET_BANK ^ FPR_OTHER_BANK) >> 20) == 0 &&
               ((FPR_RESET_BANK ^ FPR_OTHER_BANK) >> 11) != 0 && FPR_SINK_ROW - 4 > PSW_RAM + FST_WORDS * 4 &&
               FPR_RESET_BANK + 4 < ACCU_SCRATCH_BASE + 0x20000000 + ACCU_PROBE_PACKET_OFFSET,
               "FPR1 distinct guarded primes and reset rows");

extern const uint32_t fst_runner[], fst_runner_end[], fst_jump[], fst_ingress_sw[];
extern const uint32_t fst_blocks[], fst_blocks_end[], fsp_blocks_end[];
extern const uint32_t fst_warm_limit[], fst_before_phase[], fpr_entry[], fpr_prime[], fpr_load[], fpr_sham[], fpr_end[];

static volatile uint32_t *fst_sink(unsigned target)
{
    return (void *)(uintptr_t)(target == FST_DMEM ? CPW_DMEM : PSW_RAM);
}

static void fst_install(const struct fst_arm *arm, unsigned bytes, bool prime, bool sham)
{
    uint32_t image[ACCU_cop1_zero_code_BYTES / 4];
    memcpy(image, fst_runner, bytes);
    /* All variants install at the same PC. Lead zero is the delay slot.
       The other positions count instructions back from JALR. */
    if (arm->lead >= 0)
        image[fst_jump - fst_runner + (arm->lead ? -arm->lead : 1)] = *fst_ingress_sw;
    if (prime) {
        const unsigned warm = fst_warm_limit - fst_runner;
        const unsigned branch = fst_before_phase - fst_runner;
        image[warm] = (image[warm] & 0xffff0000u) | bytes;
        image[branch] = 0x10000000u | ((fpr_prime - fst_before_phase - 1) & 0xffff);
        image[branch + 1] = 0;
        if (sham)
            image[fpr_load - fst_runner] = *fpr_sham;
    }
    accu_install_code((void *)CPW_CODE, image, bytes);
}

static uint32_t fpr_seed(uintptr_t address)
{
    return cpw_seed((address & 0x7fffff) / 4);
}

static void fpr_memory(struct fst_packet *p, bool restore)
{
    for (unsigned i = 0; i < sizeof fpr_addresses / sizeof *fpr_addresses; ++i) {
        volatile uint32_t *const words = (void *)(fpr_addresses[i] - 4);
        if (!restore)
            data_cache_hit_writeback_invalidate(CachedAddr((void *)words), FPR_GUARDS * 4);
        for (unsigned j = 0; j < FPR_GUARDS; ++j) {
            const uint32_t seed = fpr_seed((uintptr_t)&words[j]);
            if (restore) {
                if (words[j] != seed)
                    p->flags |= BAD_SAMPLE;
                words[j] = p->prime_saved[i][j];
                if (words[j] != p->prime_saved[i][j])
                    p->flags |= BAD_RESTORE;
            } else {
                p->prime_saved[i][j] = words[j];
                words[j] = seed;
            }
        }
    }
}

static uint32_t fst_word(const struct fst_arm *arm, unsigned target, unsigned i)
{
    if (i < CPW_GUARDS)
        return cpw_seed(i);
    const unsigned slot = (i - CPW_GUARDS) / 2;
    const unsigned written = arm->written ? arm->written : (0xffu << (FST_SLOTS - arm->slots));
    if (!arm->width || slot >= FST_SLOTS || !(written & (1u << slot)))
        return cpw_seed(i);
    if ((i - CPW_GUARDS) & 1)
        return target == FST_RDRAM && arm->width == 8 ? CPW_VALUE : cpw_seed(i);
    /* PSW1 (#2470) checks that aligned DMEM SD publishes its high word.
       RDRAM records both words. SW uses the same aligned upper address. */
    return arm->width == 8 ? FST_HIGH : CPW_VALUE;
}

static void fst_visit(struct fst_row *r, const struct fst_arm *arm, unsigned target,
                      uintptr_t entry, unsigned phase, uint32_t origin, struct fpr_trace *prime, uintptr_t primer)
{
    volatile uint32_t *const sink = fst_sink(target);
    volatile uint32_t *const guarded = sink - CPW_GUARDS;
    for (unsigned i = 0; i < FST_WORDS; ++i)
        guarded[i] = cpw_seed(i);
    r->mi_before = *pending;
    r->pi_before = *PI_STATUS;
    CPW_LIVE = (struct cpw_work){.target = (uintptr_t)sink, .entry = entry, .phase = phase};
    uintptr_t runner = CPW_CODE;

    if (prime) {
        FPR_LIVE.prime = (struct fpr_trace){.address = primer};
        runner += 4 * (fpr_entry - fst_runner);
    }
    ((void (*)(struct cpw_work *, uint32_t))runner)(&CPW_LIVE, origin);
    r->work = CPW_LIVE;
    if (prime)
        *prime = FPR_LIVE.prime;
    r->mi_after = *pending;
    r->pi_after = *PI_STATUS;

    for (unsigned i = 0; i < FST_WORDS; ++i) {
        r->settled[i] = guarded[i];
        if (r->settled[i] != fst_word(arm, target, i))
            r->flags |= BAD_SAMPLE;
    }

    const struct cpw_work *const w = &r->work;
    const uint32_t *const c = w->count;
    const uint32_t half = c[1] - c[0] - 1;
    const unsigned cookie = arm->body < FST_BODY_COUNT ? arm->body : FST_NOP8;
    if (half > 1 || c[2] - c[0] != 4 || 2 * ((c[2] - origin) % 3) + half != phase ||
        c[6] - c[2] > 4096 || c[3] - c[2] > 1024 || c[4] - c[3] > 2048 ||
        c[5] - c[4] > 1024 || c[7] - c[5] > 256 || c[6] - c[7] > 1024 ||
        w->marker != FST_COOKIE + cookie || w->loaded != fst_word(arm, target, CPW_GUARDS + FST_SLOTS * 2 - 2))
        r->flags |= BAD_SAMPLE;

    const uint32_t age = c[2] - w->ri[1];
    const unsigned due = VWT_AGE + (prime ? FPR_CALL_GATE : 0);
    if ((w->ri[2] & 0x30000) != 0x30000 || w->ri[1] - w->ri[0] > 128 ||
        age < due || age > due + 96)
        r->flags |= MPT_BAD_RI;
    if (prime) {
        if (prime->word != (primer ? fpr_seed(primer) : 0) || prime->reset != fpr_seed(FPR_RESET_ROW) ||
            prime->remote != fpr_seed(FPR_RESET_BANK))
            r->flags |= BAD_SAMPLE;

        if (prime->open - w->ri[1] < VWT_AGE + FPR_LOAD_GATE ||
            prime->open - w->ri[1] > VWT_AGE + FPR_LOAD_GATE + 8 ||
            prime->close - prime->open > 64 || c[2] - prime->close > 128 ||
            prime->finish - c[6] > 128 || prime->finish - w->ri[0] >= 2800 || w->ri[2] != w->ri[3])
            r->flags |= MPT_BAD_RI;
    }
    if (r->mi_before != r->mi_after || r->pi_before != r->pi_after || (r->pi_before & FST_PI_BUSY_ERROR))
        r->flags |= BAD_IRQ;
}

static void fst_restore(void)
{
    struct fst_packet *const p = &FST_REPORT;
    if (p->magic == FPR_MAGIC)
        fpr_memory(p, true);
    for (unsigned target = 0; target < 2; ++target) {
        volatile uint32_t *const dst = fst_sink(target) - CPW_GUARDS;
        for (unsigned i = 0; i < FST_WORDS; ++i)
            dst[i] = p->saved[target][i];
    }
    accu_vi_stop_scanout();

    for (unsigned i = 1; i < 14; ++i)
        if (i != 4 && vi[i] != p->video_saved[i])
            vi[i] = p->video_saved[i];
    vi[0] = p->video_saved[0];
    __asm__ volatile("sync" ::: "memory");
}

enum { FST_ENTRY, FST_ISSUE, FST_ORDERED, FST_CALLER, FST_WINDOWS };

static int32_t fst_span(const struct fst_row *r, unsigned window)
{
    const uint32_t *const c = r->work.count;
    static const uint8_t openings[] = {2, 3, 4, 2};
    static const uint8_t closes[] = {3, 4, 5, 6};
    return (int32_t)(c[closes[window]] - c[openings[window]]);
}

static bool fst_match(const struct fst_row *r, const struct fst_row *base)
{
    return r && base && r->work.phase == base->work.phase && r->work.ri[2] == base->work.ri[2] &&
           r->work.count[2] - r->work.ri[1] <= base->work.count[2] - base->work.ri[0] &&
           base->work.count[2] - base->work.ri[1] <= r->work.count[2] - r->work.ri[0];
}

static void fst_contrast(struct accu_result *result, struct fst_packet *p,
                         const struct fst_row *r, const struct fst_row *base, unsigned window,
                         struct cpw_band bounds)
{
    if (!fst_match(r, base)) {
        p->flags |= BAD_FIT;
        return;
    }

    accu_timing_check(result, fst_span(r, window) - fst_span(base, window), bounds.lo, bounds.hi);
}

static void fst_score(struct accu_result *result, struct fst_packet *p)
{
    /* Standalone SC64 apertures. Count rounds the half-rate timestamps
       independently (§6.3.3). Use the matching visits for signed cuts. */
    static const struct cpw_band absolute[FST_CELLS][FST_WINDOWS] = {
        {{327,328}, {216,216}, {337,338}, {990,991}},
        {{327,328}, {218,218}, {338,339}, {993,994}},
        {{327,328}, {218,218}, {338,339}, {993,994}},
        {{327,328}, {972,972}, {337,338}, {1746,1747}},
        {{327,328}, {984,985}, {338,339}, {1759,1761}},
        {{327,328}, {984,985}, {338,339}, {1759,1761}},
        {{329,330}, {215,216}, {337,338}, {991,993}},
        {{328,330}, {216,216}, {337,338}, {991,993}},
        {{327,329}, {216,216}, {337,338}, {990,992}},
        {{327,328}, {216,216}, {337,338}, {990,991}},
        {{327,328}, {216,216}, {343,344}, {996,997}},
        {{327,328}, {225,225}, {340,341}, {1002,1003}},
        {{327,328}, {225,226}, {340,341}, {1002,1003}},
        {{327,328}, {972,972}, {343,344}, {1752,1753}},
        {{327,328}, {1013,1013}, {340,341}, {1789,1791}},
        {{327,328}, {1023,1023}, {340,341}, {1800,1801}},
    };
    /* Issue and complete caller excess over the matched same-length sham.
       For the ingress cuts the first metric uses caller-to-ROM entry. */
    static const struct cpw_band excess[FST_CELLS][2] = {
        [FST_SW1] = {{2, 2}, {3, 3}}, [FST_SD1] = {{2, 2}, {3, 3}},
        [FST_SW8] = {{12, 13}, {13, 14}}, [FST_SD8] = {{12, 13}, {13, 14}},
        [FST_DELAY] = {{2, 2}, {1, 2}}, [FST_EARLY2] = {{1, 2}, {1, 2}},
        [FST_EARLY4] = {{0, 2}, {0, 2}}, [FST_EARLY8] = {{0, 0}, {0, 0}},
        [FST_DMEM_ARMS + FST_SW1] = {{9, 9}, {6, 6}},
        [FST_DMEM_ARMS + FST_SD1] = {{9, 10}, {6, 6}},
        [FST_DMEM_ARMS + FST_SW8] = {{41, 41}, {37, 38}},
        [FST_DMEM_ARMS + FST_SD8] = {{51, 51}, {48, 48}},
    };

    const struct fst_row *cells[PASSES][CPW_PHASES][FST_CELLS] = {0};
    for (unsigned i = 0; i < p->complete; ++i) {
        const struct fst_row *const r = &p->rows[i];
        cells[r->visit][r->work.phase][r->cell] = r;
    }
    for (unsigned i = 0; i < p->complete; ++i) {
        const struct fst_row *const r = &p->rows[i];
        const unsigned group = r->cell >= FST_DMEM_ARMS ? FST_DMEM_ARMS : 0;
        const unsigned arm = r->cell - group;

        const struct fst_row *const *const cohort = cells[r->visit][r->work.phase];
        const unsigned sham = group + (fst_arms[arm].slots == 8 ? FST_NOP8 : FST_NOP1);
        for (unsigned w = 0; w < FST_WINDOWS; ++w) {
            const struct cpw_band band = absolute[r->cell][w];
            accu_timing_check(result, fst_span(r, w), band.lo, band.hi);
        }
        if (r->cell != sham) {
            const unsigned first = arm >= FST_BODY_COUNT ? FST_ENTRY : FST_ISSUE;
            fst_contrast(result, p, r, cohort[sham], first, excess[r->cell][0]);
            fst_contrast(result, p, r, cohort[sham], FST_CALLER, excess[r->cell][1]);
        }

        if (arm == FST_SD8) {
            const struct cpw_band width_issue = group ? (struct cpw_band){10, 10} : (struct cpw_band){0, 0};
            const struct cpw_band width_caller = group ? (struct cpw_band){10, 11} : (struct cpw_band){0, 0};
            fst_contrast(result, p, r, cohort[group + FST_SW8], FST_ISSUE, width_issue);
            fst_contrast(result, p, r, cohort[group + FST_SW8], FST_CALLER, width_caller);
        }
    }
    if (p->flags)
        accu_exact(result, p->flags, 0);
}

static void fsp_score(struct accu_result *result, struct fst_packet *p)
{
    /* Calibrated on direct SC64 with all six opening phases. Count
       rounds independently at each cut (VR4300 UM §6.3.3). The moved
       MFC0 trades one 108-Count fetch from issue into entry. */
    static const struct cpw_band absolute[FSP_CELLS][FST_WINDOWS] = {
        [FSP_NOP] = {{327,328}, {972,972}, {343,344}, {1752,1753}},
        [FSP_SW_ALL] = {{327,328}, {1013,1013}, {340,341}, {1789,1791}},
        [FSP_SD_ALL] = {{327,328}, {1023,1023}, {340,341}, {1800,1801}},
        [FSP_SW_FIRST] = {{327,328}, {981,981}, {340,341}, {1758,1759}},
        [FSP_SW_LAST] = {{327,328}, {981,981}, {340,341}, {1758,1759}},
        [FSP_SW_ENDS] = {{327,328}, {986,986}, {340,341}, {1762,1764}},
        [FSP_SW_LAST2] = {{327,328}, {986,986}, {340,341}, {1762,1764}},
        [FSP_SD_FIRST] = {{327,328}, {981,982}, {340,341}, {1758,1759}},
        [FSP_SD_LAST] = {{327,328}, {981,982}, {340,341}, {1758,1759}},
        [FSP_SD_ENDS] = {{327,328}, {987,987}, {340,341}, {1764,1765}},
        [FSP_SD_LAST2] = {{327,328}, {987,987}, {340,341}, {1764,1765}},
        [FSP_LATE] = {{435,436}, {864,864}, {343,344}, {1752,1753}},
    };
    static const struct cpw_band excess[FSP_CELLS][FST_WINDOWS] = {
        [FSP_SW_ALL] = {{0,0}, {41,41}, {-4,-2}, {37,38}},
        [FSP_SD_ALL] = {{0,0}, {51,51}, {-4,-2}, {48,48}},
        [FSP_SW_FIRST] = {{0,0}, {9,9}, {-4,-2}, {6,6}},
        [FSP_SW_LAST] = {{0,0}, {9,9}, {-4,-2}, {6,6}},
        [FSP_SW_ENDS] = {{0,0}, {14,14}, {-4,-2}, {10,11}},
        [FSP_SW_LAST2] = {{0,0}, {14,14}, {-4,-2}, {10,11}},
        [FSP_SD_FIRST] = {{0,0}, {9,10}, {-4,-2}, {6,6}},
        [FSP_SD_LAST] = {{0,0}, {9,10}, {-4,-2}, {6,6}},
        [FSP_SD_ENDS] = {{0,0}, {15,15}, {-4,-2}, {12,12}},
        [FSP_SD_LAST2] = {{0,0}, {15,15}, {-4,-2}, {12,12}},
        [FSP_LATE] = {{108,108}, {-108,-108}, {0,0}, {0,0}},
    };
    static const struct {
        unsigned arm, control;

        struct cpw_band limit[FST_WINDOWS];
    } pairs[] = {
        {FSP_SW_LAST, FSP_SW_FIRST, {{0,0}, {0,0}, {0,0}, {0,0}}},
        {FSP_SD_LAST, FSP_SD_FIRST, {{0,0}, {-1,1}, {-1,1}, {0,0}}},
        {FSP_SW_LAST2, FSP_SW_ENDS, {{0,0}, {0,0}, {0,0}, {0,0}}},
        {FSP_SD_LAST2, FSP_SD_ENDS, {{0,0}, {0,0}, {0,0}, {0,0}}},
        {FSP_SW_ENDS, FSP_SW_LAST, {{0,0}, {5,5}, {-1,1}, {4,5}}},
        {FSP_SD_ENDS, FSP_SD_LAST, {{0,0}, {5,6}, {-1,1}, {6,6}}},
        {FSP_SD_ALL, FSP_SW_ALL, {{0,0}, {10,10}, {-1,1}, {10,11}}},
    };

    const struct fst_row *cells[PASSES][CPW_PHASES][FSP_CELLS] = {0};
    for (unsigned i = 0; i < p->complete; ++i) {
        const struct fst_row *const r = &p->rows[i];
        cells[r->visit][r->work.phase][r->cell] = r;
        for (unsigned w = 0; w < FST_WINDOWS; ++w)
            accu_timing_check(result, fst_span(r, w), absolute[r->cell][w].lo, absolute[r->cell][w].hi);
    }
    for (unsigned visit = 0; visit < PASSES; ++visit)
        for (unsigned phase = 0; phase < CPW_PHASES; ++phase) {
            const struct fst_row *const *const cohort = cells[visit][phase];
            for (unsigned a = 1; a < FSP_CELLS; ++a)
                for (unsigned w = 0; w < FST_WINDOWS; ++w)
                    fst_contrast(result, p, cohort[a], cohort[FSP_NOP], w, excess[a][w]);
            for (unsigned i = 0; i < sizeof pairs / sizeof *pairs; ++i)
                for (unsigned w = 0; w < FST_WINDOWS; ++w)
                    fst_contrast(result, p, cohort[pairs[i].arm], cohort[pairs[i].control], w, pairs[i].limit[w]);
        }

    if (p->flags)
        accu_exact(result, p->flags, 0);
}

static void fpr_score(struct accu_result *result, struct fst_packet *p)
{
    /* A cold sink charges the row turn to its first access. Priming it
       makes the NOP body's ordered read and both bodies' first stores
       reach the already-open row. Grade the width-specific remainder. */
    static const struct cpw_band absolute[2][FPR_BODIES][FST_WINDOWS - 1] = {
        {{{972,972}, {343,344}, {1752,1753}}, {{981,981}, {340,341}, {1758,1759}},
         {{981,981}, {340,341}, {1758,1759}}},
        {{{972,972}, {340,341}, {1749,1750}}, {{976,977}, {340,341}, {1753,1755}},
         {{978,978}, {340,341}, {1755,1756}}},
    };
    static const struct cpw_band stores[2][FPR_BODIES - 1][FST_WINDOWS - 1] = {
        {{{9,9}, {-3,-3}, {6,6}}, {{9,9}, {-3,-3}, {6,6}}},
        {{{4,5}, {-1,1}, {4,5}}, {{6,6}, {0,0}, {6,6}}},
    };
    static const struct cpw_band priming[FPR_BODIES][FST_WINDOWS - 1] = {
        {{0,0}, {-3,-3}, {-3,-3}}, {{-5,-4}, {-1,1}, {-5,-4}}, {{-3,-3}, {0,0}, {-3,-3}},
    };

    const struct fst_row *cells[PASSES][CPW_PHASES][FPR_CELLS] = {0};
    for (unsigned i = 0; i < p->complete; ++i) {
        const struct fst_row *const r = &p->rows[i];
        const struct fpr_trace *const prime = &p->primes[i];
        const unsigned placement = r->cell / FPR_BODIES, body = r->cell % FPR_BODIES;
        const bool warm = placement == 1;
        cells[r->visit][r->work.phase][r->cell] = r;
        accu_timing_check(result, fst_span(r, FST_ENTRY), 327, 328);
        accu_timing_check(result, prime->close - prime->open, placement ? 21 : 1, placement ? 22 : 2);

        accu_timing_check(result, r->work.count[2] - prime->open, 92, 101);
        for (unsigned w = FST_ISSUE; w < FST_WINDOWS; ++w) {
            const struct cpw_band range = absolute[warm][body][w - FST_ISSUE];
            accu_timing_check(result, fst_span(r, w), range.lo, range.hi);
        }
    }
    for (unsigned i = 0; i < p->complete; ++i) {
        const struct fst_row *const r = &p->rows[i];
        const unsigned placement = r->cell / FPR_BODIES, body = r->cell % FPR_BODIES;

        const bool warm = placement == 1;
        const struct fst_row *const *const cohort = cells[r->visit][r->work.phase];
        if (body)
            for (unsigned w = FST_ISSUE; w < FST_WINDOWS; ++w)
                fst_contrast(result, p, r, cohort[r->cell - body], w, stores[warm][body - 1][w - FST_ISSUE]);
        if (placement)
            for (unsigned w = FST_ISSUE; w < FST_WINDOWS; ++w)
                fst_contrast(result, p, r, cohort[body], w,
                             warm ? priming[body][w - FST_ISSUE] : (struct cpw_band){0, 0});
    }

    if (p->flags)
        accu_exact(result, p->flags, 0);
    else if (accu_has_timing(result) && accu_outside(result))
        p->flags |= FPR_BAD_TIME;
}

/* Require a same-phase, equal-length idle peer even for carts that only
   export observations. The original timing bands stay cartridge-gated. */
static bool fst_match_shams(const struct fst_packet *p)
{
    const struct fst_row *cells[PASSES][CPW_PHASES][FST_CELLS] = {0};
    for (unsigned i = 0; i < p->complete; ++i) {
        const struct fst_row *r = &p->rows[i];
        cells[r->visit][r->work.phase][r->cell] = r;
    }
    for (unsigned i = 0; i < p->complete; ++i) {
        const struct fst_row *r = &p->rows[i];
        const unsigned group = r->cell >= FST_DMEM_ARMS ? FST_DMEM_ARMS : 0;
        const unsigned arm = r->cell - group;
        const unsigned sham = p->magic == FSP_MAGIC ? FSP_NOP :
                              group + (fst_arms[arm].slots == 8 ? FST_NOP8 : FST_NOP1);
        if (!fst_match(r, cells[r->visit][r->work.phase][sham]))
            return false;
    }
    return true;
}

static void fst_publish(struct fst_packet *p)
{
    unsigned size = offsetof(struct fst_packet, rows) + p->complete * sizeof(struct fst_row);
    if (p->magic == FPR_MAGIC) {
        const unsigned bytes = p->complete * sizeof(struct fpr_trace);
        memmove((uint8_t *)p + size, p->primes, bytes);
        size += bytes;
    }
    if (p->version >= 2) {
        memcpy((uint8_t *)p + size, &p->phase_origin, sizeof p->phase_origin);
        size += sizeof p->phase_origin;
    }
    accu_probe_capture(p->magic == FST_MAGIC ? FST_ID : FSP_ID, p, size);
}

static void fst_capture(struct accu_result *result)
{
    struct fst_packet *const p = &FST_REPORT;
    p->elapsed = TICKS_READ() - p->elapsed;
    mpt_state(&p->after);
    cpw_pi_timing(p->timing[1]);
    if (p->before.pi != p->after.pi || p->before.mi != p->after.mi ||
        p->before.mask != p->after.mask || p->before.cause != p->after.cause ||
        memcmp(p->timing[0], p->timing[1], sizeof p->timing[0]))
        p->flags |= BAD_RESTORE;

    for (unsigned target = 0; target < 2; ++target) {
        const volatile uint32_t *const dst = fst_sink(target) - CPW_GUARDS;
        for (unsigned i = 0; i < FST_WORDS; ++i) {
            p->restored[target][i] = dst[i];
            if (p->restored[target][i] != p->saved[target][i])
                p->flags |= BAD_RESTORE;
        }
    }
    for (unsigned i = 0; i < 14; ++i) {
        p->video_restored[i] = vi[i];

        if (i != 4 && p->video_restored[i] != p->video_saved[i])
            p->flags |= BAD_RESTORE;
    }
    if (p->complete != p->expected)
        p->flags |= BAD_SETUP;
    if (p->version >= 2 && !p->flags && !fst_match_shams(p))
        p->flags |= BAD_FIT;
    if (result->kind != ACCU_FAULT) {
        accu_exact(result, p->flags, 0);
        if (!p->flags && p->qualified) {
            if (p->magic == FPR_MAGIC)
                fpr_score(result, p);
            else if (p->magic == FSP_MAGIC)
                fsp_score(result, p);
            else
                fst_score(result, p);
        }
    }

    fst_publish(p);
}

/* Verify the cartridge instructions used by the turnaround probe. Here the
 * instruction fetch itself is one of the bus transactions under test. */
static bool fst_rom_matches(uintptr_t cart, unsigned bias, unsigned bodies)
{
    for (unsigned block = 0; block < bodies; ++block) {
        const unsigned offset = block * FST_ROM_STRIDE;
        const volatile uint32_t *const rom = (void *)(cart + offset);
        for (unsigned i = 0; i < CPW_BODY_BYTES / 4; ++i)
            if (rom[i] != fst_blocks[(bias + offset) / 4 + i])
                return false;
    }
    return true;
}

static void fst_run(struct accu_result *result, bool positional)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    C0_WRITE_STATUS(C0_STATUS() & ~INTERRUPT_MASK);
    struct fst_packet *const p = &FST_REPORT;
    const unsigned profile = accu_test_argument();

    const bool prime = positional && (profile == FPR_FORWARD || profile == FPR_REVERSE);
    const bool dpc_phase = profile >= (positional ? FSP_DPC_FORWARD : FST_DPC_FORWARD);
    const unsigned bytes = 4 * ((prime ? fpr_end : fst_runner_end) - fst_runner);
    const unsigned cell_count = prime ? FPR_CELLS : positional ? FSP_CELLS : FST_CELLS;
    const unsigned bodies = positional ? FSP_BODIES : FST_BODY_COUNT;
    const uint32_t *const rom_end = positional ? fsp_blocks_end : fst_blocks_end;
    const uint32_t cart = accu_overlay_rom_span(fst_blocks, 4 * (rom_end - fst_blocks));
    *p = (struct fst_packet){
        .magic = prime ? FPR_MAGIC : positional ? FSP_MAGIC : FST_MAGIC, .version = dpc_phase ? 2 : 1,
        .stride = sizeof(struct fst_row),
        .expected = PASSES * CPW_PHASES * cell_count,
        .elapsed = TICKS_READ(), .profile = profile, .cart = *accu_boot_cart_identity(),
        .runner = CPW_CODE, .jump = CPW_CODE + 4 * (fst_jump - fst_runner), .dmem = CPW_DMEM, .ram = PSW_RAM,
        .rom_stride = FST_ROM_STRIDE, .body_bytes = CPW_BODY_BYTES,
        .age = VWT_AGE + (prime ? FPR_CALL_GATE : 0),
    };

    unsigned bias = 0;
    while (bias < FST_ROM_STRIDE && ((cart + bias) & (FST_ROM_PAGE - 1)))
        bias += FST_ROM_COPY;
    p->rom_offset = cart ? cart - CPW_PHYS_ROM + bias : 0;
    const uintptr_t rom = CPW_ROM_BASE + p->rom_offset;
    mpt_state(&p->before);
    /* The completed USB transfer may leave MI.PI pending. Preserve that
       latch with CPU interrupts masked and require PI idle throughout. */
    if (!quiet() || (p->before.pi & FST_PI_BUSY_ERROR) || !(*vrc_refresh & VRC_REFRESH_ENABLE) ||
        !cart || bias == FST_ROM_STRIDE || bytes > ACCU_cop1_zero_code_BYTES ||
        !fst_rom_matches(rom, bias, bodies)) {
        p->flags = BAD_SETUP;
        p->elapsed = TICKS_READ() - p->elapsed;
        accu_exact(result, p->flags, 0);
        fst_publish(p);
        return;
    }
    cpw_pi_timing(p->timing[0]);
    static const uint32_t dom1[] = {0x40, 0x12, 7, 3};
    p->qualified = p->cart.signature == 0x53437632u && p->cart.firmware_version == 0x00020014u &&
                   p->cart.firmware_revision == 2 && !memcmp(p->timing[0], dom1, sizeof dom1);

    data_cache_hit_writeback_invalidate(CachedAddr((void *)(PSW_RAM - CPW_GUARDS * 4)), FST_WORDS * 4);
    for (unsigned i = 0; i < 14; ++i)
        p->video_saved[i] = vi[i];
    for (unsigned target = 0; target < 2; ++target) {
        const volatile uint32_t *const src = fst_sink(target) - CPW_GUARDS;
        for (unsigned i = 0; i < FST_WORDS; ++i)
            p->saved[target][i] = src[i];
    }
    if (prime)
        fpr_memory(p, false);
    accu_on_cleanup(fst_restore);
    accu_after_cleanup(fst_capture);
    accu_vi_stop_scanout();

    for (unsigned i = 2; i < 14; ++i)
        if (i != 4)
            vi[i] = i == 10 ? EMPTY : vwt_video[i];
    if (!accu_vi_start_scanout(VWT_PREPARED, 0, EMPTY) || *pending != p->before.mi) {
        p->flags |= BAD_SETUP;
        return;
    }
    if (prime)
        accu_vi_stop_scanout();

    for (unsigned i = 0; i < 14; ++i)
        p->video_live[i] = vi[i];
    if (dpc_phase && !accu_rdp_entry_phase(&p->phase_origin)) {
        p->flags |= BAD_SETUP;
        return;
    }

    for (unsigned visit = 0; visit < PASSES; ++visit) {
        const bool reverse = visit ^ (profile & 1);
        for (unsigned i = 0; i < cell_count; ++i) {
            const unsigned cell = reverse ? cell_count - 1 - i : i;
            const bool ram = positional || cell >= FST_DMEM_ARMS;
            const unsigned placement = prime ? cell / FPR_BODIES : 0;
            const struct fst_arm *const arm = prime ? &fsp_arms[fpr_bodies[cell % FPR_BODIES]] : positional ? &fsp_arms[cell] :
                &fst_arms[ram ? cell - FST_DMEM_ARMS : cell];
            fst_install(arm, bytes, prime, !placement);
            const uintptr_t entry = rom + FST_ROM_STRIDE * arm->body;
            for (unsigned j = 0; j < CPW_PHASES; ++j) {
                const unsigned phase = reverse ? CPW_PHASES - 1 - j : j;
                const unsigned row = p->complete++;
                struct fst_row *const r = &p->rows[row];
                *r = (struct fst_row){.visit = visit, .cell = cell};
                fst_visit(r, arm, ram, entry, phase, p->phase_origin, prime ? &p->primes[row] : NULL,
                          placement ? fpr_addresses[placement - 1] : 0);
                p->flags |= r->flags;
            }
        }
    }

    if (!quiet())
        p->flags |= BAD_SETUP;
}

static void fst_test(struct accu_result *result)
{
    fst_run(result, false);
}

static void fsp_test(struct accu_result *result)
{
    fst_run(result, true);
}

static const struct accu_parameter_range fst_ranges[] = {
    {1, 1, 1, "Reverse-first reciprocal phase sweep"},
    {FST_DPC_FORWARD, FST_DPC_REVERSE, 1, "DPC-referenced reciprocal phase sweep"},
};
static const struct accu_parameters fst_parameters = {.ranges = fst_ranges, .range_count = sizeof fst_ranges / sizeof *fst_ranges};
static const struct accu_parameter_range fsp_ranges[] = {
    {1, 1, 1, "Reverse-first reciprocal phase sweep"},
    {FPR_FORWARD, FPR_REVERSE, 1, "RAM row primers (forward/reverse first)"},
    {FSP_DPC_FORWARD, FSP_DPC_REVERSE, 1, "DPC-referenced reciprocal phase sweep"},
};
static const struct accu_parameters fsp_parameters = {.ranges = fsp_ranges, .range_count = sizeof fsp_ranges / sizeof *fsp_ranges};
const struct accu_test_meta accu_meta_2511 = {.parameters = &fst_parameters};
const struct accu_test_meta accu_meta_2514 = {.parameters = &fsp_parameters};
