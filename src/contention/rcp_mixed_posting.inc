#include "rcp_mixed_posting_layout.h"

enum {
    MPT_ID = 2468, MPT_MAGIC = 0x4d505431, /* MPT1 */
    MPT_FULL = 1, MPT_MI_VI = 2, MPT_MI_VI_REVERSE = 3, MPT_PHASES = 6, MPT_DEFAULT_PHASES = 2,
    MPT_VI = 0, MPT_SP, MPT_RAM, MPT_DMEM, MPT_MI, MPT_DP, MPT_TARGETS,
    MPT_LENGTHS = 5, MPT_ROUTES = 4, MPT_PER_ROUTE = 8,
    MPT_ARMS = MPT_TARGETS * (1 + MPT_LENGTHS) + MPT_ROUTES * MPT_PER_ROUTE,
    MPT_ROWS = PASSES * MPT_PHASES * MPT_ARMS,
    MPT_BAD_RI = 64, MPT_BAD_TAG = 128, MPT_SEED = 0x12caf375, MPT_CANARY = 0x21f8a65d,
    MPT_AI_STATUS_PHASE = 0x0009ffff, MPT_SP_PENDING = 1, MPT_SET_SP_MASK = 2,
    MPT_CAUSE_SHAM = MPT_TARGETS, MPT_CAUSE_SET,
};

struct mpt_work {
    uint32_t phase, address[3], value[2], ri[4], beam[2], stamp[10], readback, complete, tag[3];
};

struct mpt_state {
    uint32_t mi, mask, cause, sp, dp, start, end, current, ai_len, ai, pi, si;
};

struct mpt_row {
    uint32_t visit, cell, phase, first, second, words, split, drain, flags;
    struct mpt_state before, after;
    struct mpt_work work;
    uint32_t ram[3], dmem[3];
};

struct mpt_packet {
    uint32_t magic, version, stride, expected, complete, flags, elapsed, full;
    uint32_t entry, body, issue, read, age, original_dmem[3], restored_dmem[3];
    uint32_t video_saved[14], video_live[14], video_restored[14];
    struct mpt_state initial, restored;
    uint32_t ai_setup[3], ai_restored[3];
    struct mpt_row rows[];
};

#define MPT_LIVE (*(struct mpt_work *)(void *)ACCU_SCRATCH(cop1_zero_live))
#define MPT_REPORT (*(struct mpt_packet *)(void *)ACCU_SCRATCH(probe_packet))
#define MPT_TEXT __attribute__((section(".text.accu64.after_scopes.final.5.mixed_posting")))

extern const uint32_t mpt_image[], mpt_body[], mpt_issue[], mpt_read[], mpt_end[], mpt_stores[], mpt_cause_ops[];
extern const uint32_t mpt_warm_limit[], mpt_cause_sample[], mpt_cause_end[];
static const uint8_t mpt_cause_delay[] = {0, 4, 10, 20};

static const uint32_t mpt_address[MPT_TARGETS] = {
    [MPT_VI] = 0xa4400008, [MPT_SP] = 0xa4040010, [MPT_RAM] = VWT_SINK | 0x20000000,
    [MPT_DMEM] = 0xa4000a00, [MPT_MI] = 0xa430000c, [MPT_DP] = 0xa410000c,
};
static const uint32_t mpt_value[MPT_TARGETS] = {
    [MPT_VI] = 320, [MPT_RAM] = 0x7321ba5d, [MPT_DMEM] = 0xd2638c4b,
    /* Zero has no action bits in SP_STATUS, MI_INTR_MASK or DPC_STATUS. */
};
static const uint8_t mpt_lengths[MPT_LENGTHS] = {4, 5, 6, 8, 16};
static const uint8_t mpt_routes[MPT_ROUTES][2] = {
    {MPT_VI, MPT_SP}, {MPT_SP, MPT_VI}, {MPT_RAM, MPT_VI}, {MPT_VI, MPT_RAM},
};

_Static_assert(sizeof(struct mpt_work) == MPT_WORK_BYTES &&
               offsetof(struct mpt_work, ri) == MPT_RI && offsetof(struct mpt_work, stamp) == MPT_STAMPS &&
               offsetof(struct mpt_work, tag) == MPT_TAGS &&
               sizeof(struct mpt_row) == 264 && offsetof(struct mpt_packet, rows) == 364 &&
               sizeof MPT_REPORT + MPT_ROWS * sizeof(struct mpt_row) <= ACCU_probe_packet_BYTES, "MPT1 trace layout");
_Static_assert(MPT_CODE == ACCU_SCRATCH_BASE + ACCU_cop1_zero_code_OFFSET &&
               sizeof MPT_LIVE <= ACCU_cop1_zero_live_BYTES &&
               (VWT_SINK & 0x1fff) + 16 <= (ACCU_cop1_zero_live_OFFSET & 0x1fff), "MPT1 scratch layout");

static volatile uint32_t *mpt_word(unsigned target)
{
    return (void *)(uintptr_t)mpt_address[target];
}

static struct mpt_row mpt_plan(unsigned cell)
{
    struct mpt_row r = {.cell = cell};
    if (cell < MPT_TARGETS) {
        r.first = r.second = r.drain = cell;
    } else if (cell < MPT_TARGETS * (1 + MPT_LENGTHS)) {
        const unsigned selected = cell - MPT_TARGETS;
        r.first = r.second = r.drain = selected / MPT_LENGTHS;
        r.words = r.split = mpt_lengths[selected % MPT_LENGTHS];
    } else {
        const unsigned selected = cell - MPT_TARGETS * (1 + MPT_LENGTHS);
        r.first = mpt_routes[selected / MPT_PER_ROUTE][0];
        r.second = mpt_routes[selected / MPT_PER_ROUTE][1];
        r.words = selected & 4 ? 16 : 8;
        r.split = selected & 2 ? 5 : 4;
        r.drain = selected & 1 ? r.second : r.first;
    }
    return r;
}

static bool mpt_sets_mask(const struct mpt_row *r)
{
    return (r->drain - MPT_CAUSE_SHAM) & 1u;
}

static void mpt_install(const struct mpt_row *r, unsigned bytes, bool mi_vi)
{
    uint32_t image[ACCU_cop1_zero_code_BYTES / 4];
    const bool cause_read = r->drain >= MPT_CAUSE_SHAM;
    const unsigned delay = cause_read ? mpt_cause_delay[(r->drain - MPT_CAUSE_SHAM) / 2] : 0;
    if (delay)
        bytes = 4 * (mpt_cause_end - mpt_image);
    memcpy(image, mpt_image, bytes);
    uint32_t *const slots = image + (mpt_body - mpt_image) + MPT_SLOTS - r->words;
    for (unsigned i = 0; i < r->words; ++i)
        slots[i] = mpt_stores[mi_vi ? (r->split >> i) & 1u : i >= r->split];
    if (cause_read) {
        if (mpt_sets_mask(r))
            slots[r->words - 1] = mpt_cause_ops[0];
        const unsigned read = mpt_read - mpt_image;
        image[read] = mpt_cause_ops[1];
        if (delay) {
            /* The branch and its delay slot consume two clocks. Enter
             * the resident runway early by the rest of the requested
             * delay, then return to the same closing Count triplet. */
            const unsigned target = mpt_cause_sample - mpt_image - (delay - 2);
            const unsigned warm = mpt_warm_limit - mpt_image;
            image[read] = 0x10000000u | ((target - read - 1) & 0xffffu);
            image[read + 1] = 0;
            image[warm] = (image[warm] & 0xffff0000u) | bytes;
        }
    }
    accu_install_code((void *)MPT_CODE, image, bytes);
}

static void mpt_state(struct mpt_state *s)
{
    const volatile uint32_t *const sp = (void *)mpt_address[MPT_SP];
    const volatile uint32_t *const dp = (void *)0xa4100000;
    const volatile uint32_t *const ai = (void *)0xa4500000;
    s->mi = *pending;
    s->mask = *mask;
    s->cause = cause() & IP2;
    s->sp = *sp;
    s->dp = dp[3];
    s->start = dp[0];
    s->end = dp[1];
    s->current = dp[2];
    s->ai_len = ai[1];
    s->ai = ai[3];
    s->pi = *(volatile uint32_t *)0xa4600010;
    s->si = *(volatile uint32_t *)0xa4800018;
}

static void mpt_ai_setup(uint32_t config[3])
{
    const volatile uint32_t *const ai = (void *)0xa4500000;
    config[0] = ai[2];
    config[1] = ai[4];
    config[2] = ai[5];
}

static void mpt_restore_irq(const struct mpt_packet *p)
{
    const unsigned saved = p->initial.mask;
    if (*mask != saved) {
        uint32_t command = 0;
        for (unsigned source = 0; source < 6; ++source)
            command |= (saved & (1u << source) ? 2u : 1u) << (2 * source);
        *mask = command;
    }
    if ((*pending ^ p->initial.mi) & MPT_SP_PENDING)
        *mpt_word(MPT_SP) = p->initial.mi & MPT_SP_PENDING ? SP_WSTATUS_SET_INTR : SP_WSTATUS_CLEAR_INTR;
    __asm__ volatile("sync" ::: "memory");
}

static void mpt_restore(void)
{
    const struct mpt_packet *const p = &MPT_REPORT;
    volatile uint32_t *const dm = mpt_word(MPT_DMEM);
    for (int i = -1; i <= 1; ++i)
        dm[i] = p->original_dmem[i + 1];
    if (p->full != MPT_FULL)
        mpt_restore_irq(p);
    accu_vi_stop_scanout();
    for (unsigned i = 1; i < 14; ++i)
        if (i != 4 && vi[i] != p->video_saved[i])
            vi[i] = p->video_saved[i];
    vi[0] = p->video_saved[0];
    __asm__ volatile("sync" ::: "memory");
}

static bool mpt_writes(const struct mpt_row *r, unsigned target)
{
    return r->words && (r->first == target || r->second == target);
}

static uint32_t mpt_expected(const struct mpt_row *r, unsigned target)
{
    switch (target) {
    case MPT_SP: return r->before.sp;
    case MPT_MI: return r->before.mask;
    case MPT_DP: return r->before.dp;
    case MPT_VI: return 320;
    default: return mpt_writes(r, target) ? mpt_value[target] : MPT_SEED;
    }
}

static int32_t mpt_issuing(const struct mpt_row *r)
{
    const uint32_t *const c = r->work.stamp;
    return (int32_t)(2 * (c[3] - c[2]) + (c[4] - c[3]) - (c[1] - c[0]));
}

static int32_t mpt_reading(const struct mpt_row *r)
{
    const uint32_t *const c = r->work.stamp;
    return (int32_t)(2 * (c[6] - c[5]) + (c[7] - c[6]) - (c[4] - c[3]));
}

static unsigned mpt_inspect(const struct mpt_row *r)
{
    const struct mpt_work *const w = &r->work;
    const uint32_t *const c = w->stamp;
    const uint32_t half = c[1] - c[0] - 1;
    unsigned flags = 0;
    if (!w->complete || half > 1 || c[2] - c[0] != 4 || (2 * (c[2] % 3) + half) % 6 != r->phase ||
        c[5] - c[3] != 3 || c[8] - c[6] != 3 || c[4] - c[3] - 1 > 1 || c[7] - c[6] - 1 > 1 ||
        c[9] - c[2] > 2048 || mpt_issuing(r) < 17 || mpt_reading(r) <= 0)
        flags |= BAD_SAMPLE;

    const uint32_t age = c[2] - w->ri[1];
    if ((!w->ri[0] && !w->ri[1]) || (w->ri[2] & 0x30000) != 0x30000 || w->ri[1] - w->ri[0] > 128 ||
        age < VWT_AGE || age > VWT_AGE + 96 || w->ri[2] != w->ri[3])
        flags |= MPT_BAD_RI;
    const uint32_t code_tag = ((MPT_CODE & 0x1ffff000) >> 4) | 0x80;
    for (unsigned i = 0; i < 3; ++i)
        if ((w->tag[i] & 0x0fffff80) != code_tag)
            flags |= MPT_BAD_TAG;
    /* AIS1/AIS2 observe idle divider readout in AI_STATUS even with an
       empty FIFO and stable CONTROL. Keep those phase bits raw and
       require the FIFO, other status bits and MI delivery to stay fixed. */
    struct mpt_state settled = r->after;
    settled.ai = (settled.ai & ~MPT_AI_STATUS_PHASE) | (r->before.ai & MPT_AI_STATUS_PHASE);
    const bool cause_read = r->drain >= MPT_CAUSE_SHAM;
    if (cause_read) {
        const bool active = mpt_sets_mask(r);
        if (r->before.mask || r->before.cause || !(r->before.mi & MPT_SP_PENDING) ||
            r->after.mask != (active ? MPT_SP_PENDING : 0) || r->after.cause != (active ? IP2 : 0) ||
            (!active && (w->readback & IP2)))
            flags |= BAD_IRQ;
        settled.mask = r->before.mask;
        settled.cause = r->before.cause;
    }
    if (memcmp(&r->before, &settled, sizeof settled) || r->before.ai_len || r->after.ai_len ||
        ((r->before.ai | r->after.ai) & 0xc0000000))
        flags |= BAD_IRQ;
    if ((!cause_read && w->readback != mpt_expected(r, r->drain)) ||
        r->ram[0] != MPT_CANARY || r->ram[2] != ~MPT_CANARY || r->ram[1] != mpt_expected(r, MPT_RAM) ||
        r->dmem[0] != MPT_CANARY || r->dmem[2] != ~MPT_CANARY || r->dmem[1] != mpt_expected(r, MPT_DMEM) ||
        vi[0] != VWT_PREPARED || vi[2] != 320 || vi[3] != 1023 || vi[9] || vi[10] != EMPTY ||
        w->beam[0] > 524 || w->beam[1] > 524 || ((w->beam[0] | w->beam[1]) & 1))
        flags |= BAD_SAMPLE;
    return flags;
}

static void mpt_visit(struct mpt_row *r, bool mi_vi)
{
    volatile uint32_t *const ram = mpt_word(MPT_RAM), *const dm = mpt_word(MPT_DMEM);
    ram[-1] = dm[-1] = MPT_CANARY;
    ram[0] = dm[0] = MPT_SEED;
    ram[1] = dm[1] = ~MPT_CANARY;
    if (r->drain >= MPT_CAUSE_SHAM) {
        *mask = MI_CLEAR_MASK;
        *mpt_word(MPT_SP) = SP_WSTATUS_SET_INTR;
    }
    __asm__ volatile("sync" ::: "memory");
    mpt_state(&r->before);
    MPT_LIVE = (struct mpt_work){
        .phase = r->phase,
        .address = {mpt_address[mi_vi ? MPT_MI : r->first], mpt_address[mi_vi ? MPT_VI : r->second],
                    r->drain >= MPT_CAUSE_SHAM ? MPT_SET_SP_MASK : mpt_address[r->drain]},
        .value = {mpt_value[mi_vi ? MPT_MI : r->first], mpt_value[mi_vi ? MPT_VI : r->second]},
    };
    ((void (*)(struct mpt_work *))MPT_CODE)(&MPT_LIVE);
    r->work = MPT_LIVE;
    mpt_state(&r->after);

    for (int i = -1; i <= 1; ++i) {
        r->ram[i + 1] = ram[i];
        r->dmem[i + 1] = dm[i];
    }
    r->flags = mpt_inspect(r);
    if (mi_vi && (r->before.mask != (r->drain >= MPT_CAUSE_SHAM ? 0 : MPT_REPORT.initial.mask) ||
                  r->before.mi != (MPT_REPORT.initial.mi | (r->drain >= MPT_CAUSE_SHAM ? MPT_SP_PENDING : 0))))
        r->flags |= BAD_IRQ;
    if (r->drain >= MPT_CAUSE_SHAM)
        mpt_restore_irq(&MPT_REPORT);
}

static bool mpt_match(const struct mpt_row *const arms[], unsigned count)
{
    uint32_t youngest = 0, oldest = UINT32_MAX;
    for (unsigned i = 0; i < count; ++i) {
        const struct mpt_work *const w = &arms[i]->work;
        if (w->phase != arms[0]->phase || w->ri[2] != arms[0]->work.ri[2])
            return false;
        const uint32_t lo = w->stamp[2] - w->ri[1], hi = w->stamp[2] - w->ri[0];
        if (lo > youngest)
            youngest = lo;

        if (hi < oldest)
            oldest = hi;
    }
    return youngest <= oldest;
}

struct mpt_band { uint8_t issue, read_lo, read_hi; };

static struct mpt_band mpt_limits(const struct mpt_row *r)
{
    static const struct mpt_band hom[3][MPT_LENGTHS] = {
        {{0, 27, 27}, {1, 34, 35}, {11, 34, 35}, {30, 34, 35}, {106, 34, 35}},
        {{0, 51, 51}, {1, 64, 65}, {24, 57, 58}, {55, 56, 58}, {179, 57, 58}},
        {{0, 0, 0}, {1, 0, 1}, {3, 0, 1}, {7, 0, 1}, {23, 0, 1}},
    };
    /* Rows follow the schedule's count, split and read endpoint. */
    static const struct mpt_band mixed[2][MPT_PER_ROUTE] = {
        {{55, 32, 34}, {55, 40, 41}, {55, 38, 40}, {55, 46, 47},
         {137, 27, 28}, {137, 34, 35}, {143, 27, 28}, {143, 34, 35}},
        {{30, 66, 66}, {30, 58, 59}, {30, 60, 60}, {30, 52, 53},
         {155, 64, 65}, {155, 57, 58}, {149, 64, 65}, {149, 57, 58}},
    };
    if (r->first == r->second) {
        const unsigned target = r->first == MPT_RAM ? 1 : r->first == MPT_MI ? 2 : 0;
        return hom[target][(r->cell - MPT_TARGETS) % MPT_LENGTHS];
    }

    if (r->first != MPT_RAM && r->second != MPT_RAM)
        return hom[0][r->words == 8 ? 3 : 4];
    return mixed[r->second == MPT_RAM][(r->cell - MPT_TARGETS * (1 + MPT_LENGTHS)) % MPT_PER_ROUTE];
}

/* A posted store may let the CPU proceed before the device has finished. Compare
 * the cost up to the following access with the cost through completion to locate
 * where the CPU actually waits. */
static void mpt_score(struct accu_result *result, struct mpt_packet *p)
{
    static const unsigned dry_read[MPT_TARGETS] = {25, 25, 43, 31, 14, 25};
    const struct mpt_row *cells[PASSES][MPT_PHASES][MPT_ARMS] = {0};
    for (unsigned i = 0; i < p->complete; ++i) {
        const struct mpt_row *const r = &p->rows[i];
        if (r->cell >= MPT_ARMS)
            continue;
        cells[r->visit][r->phase][r->cell] = r;
        accu_timing_check(result, r->work.stamp[9] - r->work.stamp[8], 1, 1);
        if (!r->words) {
            accu_timing_check(result, mpt_issuing(r), 17, 17);
            accu_timing_check(result, mpt_reading(r), dry_read[r->drain], dry_read[r->drain] + 1);
        }
    }

    const unsigned hom = MPT_TARGETS * (1 + MPT_LENGTHS);
    const unsigned step = p->full ? 1 : MPT_PHASES / MPT_DEFAULT_PHASES;
    for (unsigned visit = 0; visit < PASSES; ++visit)
        for (unsigned phase = 0; phase < MPT_PHASES; phase += step) {
            const struct mpt_row *const *const row = cells[visit][phase];
            for (unsigned i = MPT_TARGETS; i < MPT_ARMS; ++i) {
                const struct mpt_row *const r = row[i];
                const struct mpt_row *const arms[] = {r, row[r->drain]};
                if (!mpt_match(arms, 2)) {
                    p->flags |= BAD_FIT;
                    continue;
                }
                const struct mpt_band b = mpt_limits(r);
                accu_timing_check(result, mpt_issuing(r) - mpt_issuing(arms[1]), b.issue, b.issue + !!b.issue);
                accu_timing_check(result, mpt_reading(r) - mpt_reading(arms[1]), b.read_lo, b.read_hi);
                if (i >= hom && i < hom + 2 * MPT_PER_ROUTE) {
                    const unsigned length = r->words == 8 ? 3 : 4;
                    const struct mpt_row *const group[] = {r, row[MPT_TARGETS + MPT_VI * MPT_LENGTHS + length],
                                                           row[MPT_TARGETS + MPT_SP * MPT_LENGTHS + length]};
                    if (!mpt_match(group, 3)) {
                        p->flags |= BAD_FIT;
                        continue;
                    }
                    accu_timing_check(result, mpt_issuing(r) - mpt_issuing(group[1]), 0, 0);
                    accu_timing_check(result, mpt_issuing(r) - mpt_issuing(group[2]), 0, 0);
                }
            }
            /* Four RAM plus four VI writes reverse at equal composition.
               Compare with the same drain address in each direction. */
            for (unsigned read = 0; read < 2; ++read) {
                const struct mpt_row *const arms[] = {row[hom + 2 * MPT_PER_ROUTE + read],
                                                     row[hom + 3 * MPT_PER_ROUTE + 1 - read]};
                if (!mpt_match(arms, 2)) {
                    p->flags |= BAD_FIT;
                    continue;
                }
                const int32_t issue = mpt_issuing(arms[0]) - mpt_issuing(arms[1]);
                const int32_t drain = mpt_reading(arms[0]) - mpt_reading(arms[1]);
                accu_timing_check(result, issue, 25, 26);
                accu_timing_check(result, drain, -26, -25);
                accu_timing_check(result, issue + drain, 0, 0);
            }
        }

    if (p->flags)
        accu_exact(result, p->flags, 0);
}

#include "rcp_mi_vi_posting.inc"

static void mpt_capture(struct accu_result *result)
{
    struct mpt_packet *const p = &MPT_REPORT;
    p->elapsed = TICKS_READ() - p->elapsed;
    const volatile uint32_t *const dm = mpt_word(MPT_DMEM);
    mpt_state(&p->restored);
    mpt_ai_setup(p->ai_restored);
    if (memcmp(p->ai_setup, p->ai_restored, sizeof p->ai_setup))
        p->flags |= BAD_RESTORE;

    for (int i = -1; i <= 1; ++i) {
        p->restored_dmem[i + 1] = dm[i];
        if (p->restored_dmem[i + 1] != p->original_dmem[i + 1])
            p->flags |= BAD_RESTORE;
    }
    for (unsigned i = 0; i < 14; ++i) {
        p->video_restored[i] = vi[i];
        if (i != 4 && p->video_restored[i] != p->video_saved[i])
            p->flags |= BAD_RESTORE;
    }

    if (p->restored.mi != p->initial.mi || p->restored.mask != p->initial.mask || p->restored.cause != p->initial.cause)
        p->flags |= BAD_RESTORE;
    if (result->kind != ACCU_FAULT) {
        accu_exact(result, p->flags, 0);
        if (!p->flags && p->complete == p->expected) {
            if (p->full <= MPT_FULL)
                mpt_score(result, p);
            if (p->full != MPT_FULL && !p->flags)
                miv_score(result, p);
        }
    }
    accu_probe_capture(MPT_ID, p, offsetof(struct mpt_packet, rows) + p->complete * sizeof(struct mpt_row));
}

static void MPT_TEXT mixed_posting(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    C0_WRITE_STATUS(C0_STATUS() & ~INTERRUPT_MASK);
    struct mpt_packet *const p = &MPT_REPORT;
    const unsigned profile = accu_test_argument();
    const bool legacy = profile <= MPT_FULL;
    const unsigned phases = profile ? MPT_PHASES : MPT_DEFAULT_PHASES;
    const unsigned expected = (legacy ? MPT_ARMS : 0) + (profile == MPT_FULL ? 0 :
                              profile ? MIV_CELLS : MIV_COMPACT_CELLS);
    *p = (struct mpt_packet){
        .magic = MPT_MAGIC, .version = profile == MPT_FULL ? 2 : 4, .stride = sizeof(struct mpt_row),
        .elapsed = TICKS_READ(), .expected = PASSES * expected * phases, .full = profile,
        .entry = MPT_CODE, .age = VWT_AGE,
        .body = MPT_CODE + 4 * (mpt_body - mpt_image), .issue = MPT_CODE + 4 * (mpt_issue - mpt_image),
        .read = MPT_CODE + 4 * (mpt_read - mpt_image),
    };
    const unsigned bytes = 4 * (mpt_end - mpt_image);
    if (!quiet() || !(*vrc_refresh & VRC_REFRESH_ENABLE) || bytes > ACCU_cop1_zero_code_BYTES ||
        (profile != MPT_FULL && 4 * (mpt_cause_end - mpt_image) > ACCU_cop1_zero_code_BYTES)) {
        p->flags = BAD_SETUP;

        accu_exact(result, p->flags, 0);
        accu_probe_capture(MPT_ID, p, offsetof(struct mpt_packet, rows));
        return;
    }
    mpt_state(&p->initial);
    mpt_ai_setup(p->ai_setup);
    for (unsigned i = 0; i < 14; ++i)
        p->video_saved[i] = vi[i];
    const volatile uint32_t *const dm = mpt_word(MPT_DMEM);

    for (int i = -1; i <= 1; ++i)
        p->original_dmem[i + 1] = dm[i];
    accu_on_cleanup(mpt_restore);
    accu_after_cleanup(mpt_capture);
    accu_vi_stop_scanout();
    for (unsigned i = 2; i < 14; ++i)
        if (i != 4)
            vi[i] = i == 10 ? EMPTY : vwt_video[i];
    if (!accu_vi_start_scanout(VWT_PREPARED, 0, EMPTY) || *pending != p->initial.mi) {
        p->flags = BAD_SETUP;
        return;
    }

    for (unsigned i = 0; i < 14; ++i)
        p->video_live[i] = vi[i];
    data_cache_hit_writeback_invalidate((void *)(VWT_SINK - 16), 32);
    for (unsigned visit = 0; legacy && visit < PASSES; ++visit)
        for (unsigned i = 0; i < MPT_ARMS; ++i) {
            const struct mpt_row plan = mpt_plan(visit ? MPT_ARMS - 1 - i : i);
            mpt_install(&plan, bytes, false);
            for (unsigned j = 0; j < phases; ++j) {
                struct mpt_row *const r = &p->rows[p->complete++];
                *r = plan;
                r->visit = visit;
                r->phase = (visit ? phases - 1 - j : j) * (MPT_PHASES / phases);
                mpt_visit(r, false);
                p->flags |= r->flags;
            }
        }

    if (profile != MPT_FULL)
        miv_visits(p, bytes, phases);
    if (!quiet() || p->complete != p->expected)
        p->flags |= BAD_SETUP;
}

static const struct accu_parameter_range mpt_ranges[] = {
    {MPT_FULL, MPT_FULL, 1, "Original six-phase posting matrix"},
    {MPT_MI_VI, MPT_MI_VI_REVERSE, 1, "MI and VI mixed posting (reciprocal)"},
};
static const struct accu_parameters mpt_parameters = {
    .ranges = mpt_ranges, .range_count = sizeof mpt_ranges / sizeof *mpt_ranges,
};
const struct accu_test_meta accu_meta_2468 = {.parameters = &mpt_parameters};

#undef MPT_TEXT
