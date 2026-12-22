#include "probe_capture.h"
#include "probe_devices.h"
#include "probe_timing.h"
#include "rdram_fixtures.h"
#include "refresh.h"
#include "refresh_hw.h"
#include "scratch_code.h"
#include "sp_register_reply_layout.h"
#include "test_policy.h"

#include <rdk.h>

enum {
    ID = 2538, MAGIC = 0x53525231, /* SRR1 */
    SWEEP = 1, TAIL_SWEEP = 2, SOURCE = 0x540000, LOCAL = 0x300, PRIME = 0x100,
    ROWS = 24, ROW_WIDTH = 128, BYTES = ROWS * ROW_WIDTH, WORDS = BYTES / 4, GUARDS = 4,
    PHASES = 6, STARTS = 2, CADENCES = 2, OBSERVERS = 4, DIRECTIONS = 3,
    FIRST = 64, TAIL = 292, BANK = 1 << 16, ENABLE = 1 << 17, BUSY = SP_STATUS_DMA_BUSY,
    BAD_SETUP = 1, BAD_PHASE = 2, BAD_SAMPLE = 4, BAD_TERMINAL = 8,
    BAD_DATA = 16, BAD_TIMING = 32,
    ACTIVE_GROUP = CADENCES * OBSERVERS * (DIRECTIONS - 1),
    GROUP = CADENCES * OBSERVERS * DIRECTIONS,
    TAIL_CUTS = 9, TAIL_STEP = 4, MAX_TRIALS = 2 * STARTS * TAIL_CUTS * ACTIVE_GROUP,
};
#define SP_ADDR UINT32_C(0xa4040000)
#define MI_INTR UINT32_C(0xa4300008)
enum direction { DRY, INCOMING, OUTGOING };
enum observer { PARKED, STATUS, CURSOR, INTERRUPT };

static const unsigned period[] = {24, 96};
static const unsigned length[] = {9, 3};
static const unsigned start_delay[] = {0, 9};
static const unsigned tail_start[] = {0, 338, 304};

struct stamp {
    uint32_t lo, value, hi;
};
struct trace {
    uint32_t edge[2], ri, opening[3], release[2];
    struct stamp busy, idle, post, tap[SRR_MAX_TAPS], first;
};
struct plan {
    uint32_t origin, phase, offer, length, prime, observer, first, period, count, tail;
};
struct trial {
    uint32_t direction, observer, phase, start, cadence, failed;
    uint32_t mem, dram, rd, wr, status, busy, full, mi, pc, errors;
    uint32_t mem_before, dram_before, mi_before, pc_before;
    uint32_t ram_errors, local_errors, prime_before[2], prime_after[4];
    uint32_t ram_mismatch[2], local_mismatch[2], prime_source[2], tail;
    struct trace clock;
};
struct packet {
    uint32_t magic, version, argument, count, failed, origin, hsync, initial_ri;
    struct trial trials[MAX_TRIALS];
};

static volatile uint32_t *const sp = (void *)SP_ADDR;
static volatile uint32_t *const dmem = (void *)0xa4000000u;
static volatile uint32_t *const pc = (void *)0xa4080000u;
static volatile uint32_t *const mi = (void *)MI_INTR;
static volatile uint32_t *const ri = (void *)0xa4700010u;
static volatile uint32_t *const vi = (void *)0xa4400000u;
extern const uint32_t srr_cpu[], srr_offer[];

enum {
    ACCU_srr_live_OFFSET = ACCU_grant_release_code_OFFSET + SRR_CODE_BYTES,
    ACCU_srr_live_BYTES = 240,
};
#define LIVE ((struct trace *)ACCU_SCRATCH(srr_live))
#define CODE ((uint32_t *)ACCU_SCRATCH(grant_release_code))
#define REPORT (*(struct packet *)ACCU_SCRATCH(probe_packet))

ACCU_SCRATCH_CHECK(srr_live, 240, 16);
_Static_assert(SRR_CODE_BYTES + SRR_TRACE <= ACCU_grant_release_code_BYTES, "Code and trace reservation");
_Static_assert(offsetof(struct plan, tail) == SRR_P_TAIL &&
               offsetof(struct trace, tap) == SRR_TAPS && offsetof(struct trace, post) == SRR_POST &&
               offsetof(struct trace, first) == SRR_FIRST &&
               sizeof(struct trace) == SRR_TRACE, "Sampler layout");
_Static_assert(sizeof(struct trial) == 376 && sizeof(struct packet) <= ACCU_probe_packet_BYTES,
               "Mailbox trial layout");
_Static_assert(LOCAL + BYTES + 4 * GUARDS <= 4096 && PRIME + 8 < LOCAL - 4 * GUARDS,
               "Payload separation from DMEM guards and primer");

static void fence(void)
{
    __asm__ volatile("sync" ::: "memory");
}

static uint32_t ram_pattern(int word)
{
    return 0xd1792ec3u + (uint32_t)word * 0x019424d3u;
}

static uint32_t local_pattern(int word)
{
    return 0x2fc9a7d3u ^ ((uint32_t)word * 0x00620411u);
}

static uint32_t *buffer(void)
{
    return (void *)(0x80000000u | SOURCE);
}

static bool drain(void)
{
    const uint32_t start = TICKS_READ();
    while (sp[4] & (SP_STATUS_DMA_BUSY | SP_STATUS_DMA_FULL))
        if (TICKS_READ() - start >= 200000)
            return false;
    return true;
}

static bool stage(struct trial *r)
{
    /* Prime the same DMEM word and DRAM page before all treatments. */
    sp[4] = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR |
            SP_WSTATUS_CLEAR_SSTEP | SP_WSTATUS_CLEAR_INTR_BREAK;
    *pc = 0x180;

    volatile uint32_t *const ram = buffer();
    volatile uint32_t *const local = dmem + LOCAL / 4;
    /* The signed index includes the leading guards on both buses. */
    for (int word = -(int)GUARDS; word < (int)(WORDS + GUARDS); ++word) {
        ram[word] = ram_pattern(word);
        local[word] = local_pattern(word);
    }
    data_cache_hit_writeback_invalidate(ram - GUARDS, BYTES + 8 * GUARDS);
    dmem[PRIME / 4 - 1] = local_pattern(-GUARDS - 1);
    dmem[PRIME / 4] = 0;
    dmem[PRIME / 4 + 1] = 0;
    dmem[PRIME / 4 + 2] = local_pattern(-GUARDS - 2);
    fence();
    if (dmem[PRIME / 4 + 2] != local_pattern(-GUARDS - 2))
        return false;
    const volatile uint32_t *const uncached = UncachedAddr(ram);
    r->prime_source[0] = uncached[PRIME / 4];
    r->prime_source[1] = uncached[PRIME / 4 + 1];
    sp[0] = PRIME;
    sp[1] = SOURCE + PRIME;
    sp[2] = 7;
    fence();
    if (!drain() || sp[0] != PRIME + 8 || sp[1] != SOURCE + PRIME + 8)
        return false;
    r->prime_before[0] = dmem[PRIME / 4];
    r->prime_before[1] = dmem[PRIME / 4 + 1];
    sp[0] = LOCAL;
    sp[1] = SOURCE;
    fence();

    r->mem_before = sp[0];
    r->dram_before = sp[1];
    r->mi_before = *mi;
    r->pc_before = *pc;
    uint32_t *const instruction = CODE + (srr_offer - srr_cpu);
    *(volatile uint32_t *)UncachedAddr(instruction) = r->direction == DRY ? 0 : *srr_offer;
    fence();
    inst_cache_hit_invalidate(instruction, sizeof *instruction);
    return true;
}

static void verify(struct trial *r)
{
    const volatile uint32_t *const ram = UncachedAddr(buffer());
    const volatile uint32_t *const local = dmem + LOCAL / 4;
    for (int word = -(int)GUARDS; word < (int)(WORDS + GUARDS); ++word) {
        const bool payload = word >= 0 && word < (int)WORDS;
        const uint32_t want_ram = payload && r->direction == OUTGOING ? local_pattern(word) : ram_pattern(word);
        const uint32_t want_local = payload && r->direction == INCOMING ? ram_pattern(word) : local_pattern(word);
        const uint32_t got_ram = ram[word], got_local = local[word];
        if (got_ram != want_ram && r->ram_errors++ == 0) {
            r->ram_mismatch[0] = word;
            r->ram_mismatch[1] = got_ram;
        }
        if (got_local != want_local && r->local_errors++ == 0) {
            r->local_mismatch[0] = word;
            r->local_mismatch[1] = got_local;
        }
    }
    for (unsigned i = 0; i < 4; ++i)
        r->prime_after[i] = dmem[PRIME / 4 - 1 + i];
    r->errors = r->ram_errors + r->local_errors;
    r->errors += r->prime_after[0] != local_pattern(-GUARDS - 1);
    r->errors += r->prime_before[0] != ram_pattern(PRIME / 4);
    r->errors += r->prime_before[1] != ram_pattern(PRIME / 4 + 1);
    r->errors += r->prime_source[0] != ram_pattern(PRIME / 4);
    r->errors += r->prime_source[1] != ram_pattern(PRIME / 4 + 1);
    r->errors += r->prime_after[1] != r->prime_before[0];
    r->errors += r->prime_after[2] != r->prime_before[1];
    r->errors += r->prime_after[3] != local_pattern(-GUARDS - 2);
}

static bool samples(const struct trial *r)
{
    const struct trace *const t = &r->clock;
    const bool active = r->direction != DRY;
    bool valid = true;
    unsigned cursor = active ? SOURCE : r->dram_before;
    const unsigned first = FIRST + start_delay[r->start];
    const unsigned step = period[r->cadence];
    for (unsigned i = 0; i < length[r->cadence]; ++i) {
        const struct stamp *const s = &t->tap[i];
        const unsigned offset = s->lo - t->release[1];
        const unsigned target = first + step * i;
        if (offset < target || offset > target + 7 || s->hi - s->lo > 120 || s->hi == s->lo)
            valid = false;
        switch (r->observer) {
            case PARKED: valid &= s->value == 0; break;
            case STATUS:
                valid &= (s->value & 0x7f) == (active ? SP_STATUS_HALTED | BUSY : SP_STATUS_HALTED);
                break;
            case CURSOR:
                valid &= active ? s->value >= cursor && s->value > SOURCE &&
                                  s->value < SOURCE + BYTES && !(s->value & 7) :
                                  s->value == r->dram_before;
                cursor = s->value;
                break;
            case INTERRUPT: valid &= s->value == r->mi_before; break;
        }
    }
    return valid;
}

static void visit(struct trial *r)
{
    static const uint32_t register_address[] = {0, SP_ADDR + 16, SP_ADDR + 4, MI_INTR};
    if (!stage(r)) {
        r->failed = BAD_SETUP;
        return;
    }

    /* RSP Programmer's Guide pp. 83–85 and 94–97 describes the CPU
       aliases, row descriptor and BUSY. The same single descriptor
       starts either direction and the RSP remains halted. */
    const struct plan plan = {
        .origin = REPORT.origin, .phase = r->phase,
        .offer = SP_ADDR + (r->direction == OUTGOING ? 12 : 8),
        .length = ((ROWS - 1) << 12) | (ROW_WIDTH - 1),
        .prime = 0xa0000000u | (SOURCE + PRIME), .observer = register_address[r->observer],
        .first = FIRST + start_delay[r->start], .period = period[r->cadence],
        .count = length[r->cadence], .tail = r->tail,
    };
    memset(LIVE, 0, sizeof *LIVE);
    typedef void (*sampler)(struct trace *, const struct plan *, const void *);
    ((sampler)CODE)(LIVE, &plan, CODE);
    r->clock = *LIVE;
    if (!drain()) {
        r->failed = BAD_TERMINAL;
        return;
    }
    r->status = sp[4];
    r->mem = sp[0];
    r->dram = sp[1];
    r->rd = sp[2];
    r->wr = sp[3];
    r->busy = sp[6];
    r->full = sp[5];
    r->mi = *mi;
    r->pc = *pc;
    verify(r);

    const struct trace *const t = &r->clock;
    const bool active = r->direction != DRY;
    const unsigned age = t->release[0] - t->edge[1];
    const unsigned half = t->opening[1] - t->opening[0] - 1;
    const unsigned phase = 2 * ((t->opening[2] - REPORT.origin) % 3) + half;
    /* VR4300 User's Manual §6.3.3 measures Count in half PClock.
       The opening reads distinguish the two Count halves. */
    if ((t->ri & (ENABLE | BANK)) != (ENABLE | BANK) || t->ri != t->post.value ||
        t->edge[1] - t->edge[0] > 52 || age < SRR_AGE + 40 || age > SRR_AGE + 72 ||
        t->opening[2] - t->opening[0] != 4 || half > 1 || phase != r->phase ||
        t->release[1] - t->release[0] > 12 || t->post.hi - t->edge[0] >= 2800)
        r->failed |= BAD_PHASE;
    if (!samples(r))
        r->failed |= BAD_SAMPLE;

    const unsigned first_tail = t->first.lo - t->release[1];
    if ((r->status & 0x7f) != SP_STATUS_HALTED || (t->idle.value & 0x7f) != SP_STATUS_HALTED ||
        (t->first.value & (0x7f ^ BUSY)) != SP_STATUS_HALTED ||
        first_tail < r->tail || first_tail > r->tail + 8 ||
        (r->direction == DRY && (t->first.value & BUSY)) ||
        !t->idle.hi || r->busy || r->full || r->mi != r->mi_before || r->pc != r->pc_before ||
        r->mem != (active ? LOCAL + BYTES : r->mem_before) ||
        r->dram != (active ? SOURCE + BYTES : r->dram_before) || r->rd != 0xff8 || r->wr != 0xff8)
        r->failed |= BAD_TERMINAL;
    if (r->errors)
        r->failed |= BAD_DATA;
}

static void fail(struct trial *r, unsigned reason)
{
    r->failed |= reason;
    REPORT.failed |= reason;
}

static bool timing_reply(const struct trial *r)
{
    static const struct signed_window ticks[] = {{1, 3}, {12, 17}, {12, 17}, {7, 10}};
    const struct signed_window want = ticks[r->observer];
    bool pass = true;
    for (unsigned i = 0; i < length[r->cadence]; ++i) {
        const struct stamp *const t = &r->clock.tap[i];
        pass &= accu_timing_in_range(t->hi - t->lo, want.lo, want.hi);
    }
    return pass;
}

static bool same_launch(const struct trial *a, const struct trial *b)
{
    const struct trace *const c = &a->clock, *const d = &b->clock;
    return c->release[0] - c->edge[1] <= d->release[1] - d->edge[0] &&
           d->release[0] - d->edge[1] <= c->release[1] - c->edge[0];
}

static struct trial *ordered_trial(struct trial *rows, unsigned size, unsigned slot)
{
    return &rows[(rows[0].phase + rows[0].start) & 1 ? size - 1 - slot : slot];
}

static struct signed_window completion(const struct trial *r)
{
    const struct trace *const t = &r->clock;
    return (struct signed_window){t->busy.lo - t->release[1], t->idle.hi - t->release[0]};
}

static void score_group(struct trial *rows)
{
    for (unsigned slot = 0; slot < GROUP; ++slot) {
        struct trial *const r = ordered_trial(rows, GROUP, slot);
        if (r->direction == DRY || r->failed)
            continue;

        const struct trial *const parked = ordered_trial(rows, GROUP, slot - r->observer);
        const struct trial *const dry = ordered_trial(rows, GROUP, slot % (OBSERVERS * CADENCES));
        if (!same_launch(r, parked) || !same_launch(r, dry)) {
            fail(r, BAD_PHASE);
            continue;
        }
        /* Bracket the transfer with the common post-train STATUS
           observer. The separate tail sweep resolves finer differences. */
        const struct signed_window end = completion(r), base = completion(parked);
        const int low = r->direction == INCOMING ? 348 : 310;
        const int high = r->direction == INCOMING ? 385 : 356;
        if (!r->clock.busy.hi || !parked->clock.busy.hi ||
            end.hi < end.lo || end.hi - end.lo > 47 ||
            !accu_timing_overlaps(end.lo, end.hi, low, high) ||
            !accu_timing_overlaps(end.lo - base.hi, end.hi - base.lo, -8, 8))
            fail(r, BAD_TIMING);
        for (unsigned i = 0; i < length[r->cadence]; ++i) {
            const struct stamp *const active = &r->clock.tap[i], *const idle = &dry->clock.tap[i];
            const int32_t stretch = (active->hi - active->lo) - (idle->hi - idle->lo);
            if (!accu_timing_in_range(stretch, -2, 4))
                fail(r, BAD_TIMING);
        }
    }
}

static void score_sweep(struct trial *rows)
{
    unsigned first_clear[ACTIVE_GROUP] = {0};
    for (unsigned slot = 0; slot < ACTIVE_GROUP; ++slot) {
        struct trial *const early = ordered_trial(rows, ACTIVE_GROUP, slot);
        bool saw_busy = false;
        for (unsigned cut = 0; cut < TAIL_CUTS; ++cut) {
            struct trial *const r = ordered_trial(rows + cut * ACTIVE_GROUP, ACTIVE_GROUP, slot);
            if (r->clock.first.value & BUSY) {
                saw_busy = true;
                if (first_clear[slot])
                    fail(r, BAD_SAMPLE);
            } else if (!first_clear[slot]) {
                first_clear[slot] = r->tail;
            }
        }
        const unsigned parked = first_clear[slot - early->observer];
        const int low = early->direction == INCOMING ? 346 : 324;
        const int high = early->direction == INCOMING ? 358 : 336;
        if (!saw_busy || !parked || !first_clear[slot])
            fail(early, BAD_SAMPLE);
        else if (!accu_timing_in_range(first_clear[slot], low, high) ||
                 !accu_timing_in_range((int)first_clear[slot] - (int)parked, -4, 4))
            fail(early, BAD_TIMING);
    }
}

static void group(unsigned phase, unsigned start, int cut)
{
    const unsigned count = cut < 0 ? GROUP : ACTIVE_GROUP;
    for (unsigned i = 0; i < count && !(REPORT.failed & BAD_SETUP); ++i) {
        const unsigned ordered = (phase + start) & 1 ? count - 1 - i : i;
        const unsigned slot = ordered + (cut < 0 ? 0 : GROUP - ACTIVE_GROUP);
        const unsigned direction = slot / (OBSERVERS * CADENCES);
        struct trial *const r = &REPORT.trials[REPORT.count++];
        *r = (struct trial){.phase = phase, .start = start, .direction = direction,
            .observer = slot % OBSERVERS, .cadence = slot / OBSERVERS % CADENCES,
            .tail = cut < 0 ? TAIL : tail_start[direction] + cut * TAIL_STEP};
        visit(r);
        REPORT.failed |= r->failed;
        if (!r->failed && !timing_reply(r))
            fail(r, BAD_TIMING);
    }
}

static void run(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    if (!accu_expansion_workspace(SOURCE - 4 * GUARDS, BYTES + 8 * GUARDS)) {
        accu_exact(result, BAD_SETUP, 0);
        return;
    }
    if (!accu_probe_claim_sp_video(result))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);

    memset(&REPORT, 0, offsetof(struct packet, trials));
    REPORT.magic = MAGIC;
    REPORT.version = 3;
    REPORT.argument = accu_test_argument();
    if (!accu_probe_quiet_ntsc_video() || accu_refresh_devices_busy()) {
        REPORT.failed = BAD_SETUP;
        goto done;
    }
    REPORT.hsync = vi[7];
    REPORT.initial_ri = *ri;
    if (vi[0] || vi[9] || REPORT.hsync != REFRESH_NTSC_TOTAL || !(REPORT.initial_ri & ENABLE)) {
        REPORT.failed = BAD_SETUP;
        goto done;
    }
    accu_install_code(CODE, srr_cpu, SRR_CODE_BYTES);
    REPORT.origin = TICKS_READ();
    const unsigned phases = REPORT.argument == SWEEP ? PHASES : 2;
    const unsigned starts = REPORT.argument ? STARTS : 1;
    for (unsigned p = 0; p < phases && !(REPORT.failed & BAD_SETUP); ++p) {
        const unsigned phase = REPORT.argument == SWEEP ? p : 3 * p;
        for (unsigned start = 0; start < starts && !(REPORT.failed & BAD_SETUP); ++start) {
            struct trial *const rows = &REPORT.trials[REPORT.count];
            if (REPORT.argument == TAIL_SWEEP)
                for (int cut = 0; cut < TAIL_CUTS && !(REPORT.failed & BAD_SETUP); ++cut)
                    group(phase, start, cut);
            else
                group(phase, start, -1);
            if (REPORT.failed & BAD_SETUP)
                break;
            if (REPORT.argument == TAIL_SWEEP)
                score_sweep(rows);
            else
                score_group(rows);
        }
    }

done:;
    const size_t bytes = offsetof(struct packet, trials) + REPORT.count * sizeof(struct trial);
    data_cache_hit_writeback(&REPORT, bytes);
    accu_probe_capture(ID, &REPORT, bytes);
    accu_exact_scored(result, REPORT.failed, BAD_TIMING);
}

static const struct accu_parameter_range profiles[] = {
    {SWEEP, SWEEP, 1, "Six release phases and two train openings"},
    {TAIL_SWEEP, TAIL_SWEEP, 1, "First terminal STATUS sweep"},
};
static const struct accu_parameters parameters = {.ranges = profiles, .range_count = 2};
const struct accu_test_meta accu_meta_2538 = {.parameters = &parameters};

ACCU_TEST_TABLE(accu_sp_register_reply_tests) = {
    ACCU_EXPANSION_TEST(ID, "sp.dma-register-reply", run,
                       .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_2538),
    {0},
};
