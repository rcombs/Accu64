#include "test_policy.h"
#include "probe_capture.h"
#include "rdp/rdp_test.h"
#include "refresh_contention.h"
#include "refresh_word_layout.h"
#include "refresh.h"
#include "rdram_fixtures.h"
#include "scratch_code.h"

#include <inttypes.h>
#include <limits.h>
#include <rdk.h>

#define ARRAY_COUNT(array) (sizeof(array) / sizeof *(array))

enum {
    HOT,
    UNCACHED,
    SP_READ,
    SP_WRITE,
    RDP_FILL,
    WORDS = ACCU_REFRESH_MEMORY_BYTES / sizeof(uint32_t),
    RI_ENABLE = 1u << 17,
    RI_BANK = 1u << 16,
    TAG = 0x651ac237,
    FILL = 0x39cf39cf,
    DPC_ACTIVE = 0x740,
    /* Start about one fast refresh interval later than the ungated load
       probe, after even the uncached ring warmup has finished. */
    UNCACHED_LAUNCH_AGE = 2528,
    UNCACHED_PHASE_STEP = 3,
    UNCACHED_LAUNCH_SLOP = 8,
};
enum {
    HOT_ID = REFRESH_CONTENTION_FIRST + 5,
    HOT_MAGIC = 0x52484331, /* RHC1 */
    HOT_FULL = 256, HOT_RING_BYTES = 1024,
    HOT_LEGACY = 0, HOT_CACHED = 1,
};
static const uint8_t cpu_phases[] = {0, 2, 8, 11, 12, 15};
static const uint16_t hot_prefixes[] = {
    1, 2, 4, 24, 28, 30, 31, 32, 33, 34, 35, 36, 37, 38, 39, 40, 41, 42, 43, 44, 64, 128, HOT_FULL,
};
enum {
    HOT_SCOPE_ROWS = sizeof cpu_phases * ARRAY_COUNT(hot_prefixes) * 4,
    HOT_COMPACT_ROWS = sizeof cpu_phases * 6,
};

struct hot_visit {
    struct refresh_hot_sample timing;
    uint32_t offset, automatic, observer, edge_lo, edge_hi, clocks, flags;
};
struct hot_report {
    uint32_t magic, version, profile, count, stride, cohort, origin, origin_valid;
    uint32_t ring, code, turn_pc, port_pc, vi[7];
    struct hot_visit rows[HOT_SCOPE_ROWS];
};
enum {
    ACCU_hot_report_OFFSET = ACCU_probe_packet_OFFSET, ACCU_hot_report_BYTES = sizeof(struct hot_report),
    ACCU_hot_code_OFFSET = ACCU_refresh_device_code_OFFSET, ACCU_hot_code_BYTES = REFRESH_HOT_CODE_BYTES,
};
#define HOT_REPORT ((struct hot_report *)UncachedAddr(ACCU_SCRATCH(hot_report)))
ACCU_SCRATCH_CHECK(hot_report, sizeof(struct hot_report), 16);
ACCU_SCRATCH_CHECK(hot_code, REFRESH_HOT_CODE_BYTES, 32);
ACCU_SCRATCH_BEFORE(hot_report, refresh_memory);
ACCU_SCRATCH_BEFORE(refresh_memory, hot_code);
ACCU_SCRATCH_BEFORE(hot_code, refresh_commands);
_Static_assert(offsetof(struct refresh_hot_sample, open) == REFRESH_HOT_OPEN &&
               offsetof(struct refresh_hot_sample, close) == REFRESH_HOT_CLOSE &&
               offsetof(struct refresh_hot_sample, post) == REFRESH_HOT_POST &&
               offsetof(struct refresh_hot_sample, pointer) == REFRESH_HOT_POINTER &&
               sizeof(struct hot_visit) == 76 && offsetof(struct hot_report, rows) == 76,
               "RHC1 assembly and packet layout");
#define accu_refresh_memory ACCU_SCRATCH_ARRAY(refresh_memory, uint32_t)
ACCU_SCRATCH_CHECK(refresh_memory, (WORDS) * sizeof(uint32_t), ACCU_REFRESH_MEMORY_ALIGN);
static uint32_t sp_backup[1024] __attribute__((section(".gnu.linkonce.b.accu64_refresh_backup")));
#define commands ACCU_SCRATCH_ARRAY(refresh_commands, uint32_t)
ACCU_SCRATCH_CHECK(refresh_commands, (12) * sizeof(uint32_t), 8);
static volatile uint32_t *const vi = (void *)0xa4400000u;
static volatile uint32_t *const sp = (void *)0xa4040000u;
static volatile uint32_t *const dmem = (void *)0xa4000000u;
static volatile uint32_t *const dp = (void *)0xa4100000u;
static volatile uint32_t *const mi = (void *)0xa4300000u;
static volatile uint32_t *const ri = (void *)0xa4700010u;
static uint32_t saved_vi, saved_sp_mem, saved_sp_dram, saved_dp_flags, saved_dp_mask;
static unsigned owner;
static bool workspace_needs_drain;
static bool batch;
static struct {
    bool valid, ready, packed;
    unsigned count;
    uint32_t cohort;
    struct accu_result metrics[6];
    union {
        struct refresh_contention_sample samples[REFRESH_CONTENTION_SAMPLES];
        uint32_t hot_words[sizeof(struct refresh_contention_sample) * REFRESH_CONTENTION_SAMPLES / 4];
    };
} traces[REFRESH_CONTENTION_GROUPS] __attribute__((section(".gnu.linkonce.b.accu64_refresh_traces")));
_Static_assert(offsetof(struct hot_report, rows) + HOT_COMPACT_ROWS * sizeof(struct hot_visit) <=
                   sizeof traces[HOT].hot_words, "RHC1 fits the existing Default trace storage");
static uint32_t cohort;
extern void accu_refresh_load(uintptr_t, uint32_t target, struct refresh_contention_sample *);
extern const uint32_t accu_refresh_hot_image[], accu_refresh_hot_end[];
extern const uint32_t accu_refresh_hot_turn[], accu_refresh_hot_port[];
extern const uint32_t accu_refresh_sp_dma_image[], accu_refresh_sp_dma_image_end[];
extern const uint32_t accu_refresh_rdp_fill_image[], accu_refresh_rdp_fill_image_end[];
ACCU_SCRATCH_CHECK(refresh_device_code, REFRESH_DEVICE_BYTES, 32);
ACCU_SCRATCH_BEFORE(refresh_memory, refresh_device_code);
ACCU_SCRATCH_BEFORE(refresh_device_code, refresh_commands);
_Static_assert(ACCU_SCRATCH_BASE + ACCU_refresh_device_code_OFFSET == REFRESH_DEVICE_CODE,
               "Fixed SP DMA sampler address");
_Static_assert(offsetof(struct refresh_contention_sample, start) == REFRESH_SAMPLE_START &&
                   offsetof(struct refresh_contention_sample, lower) == REFRESH_SAMPLE_LOWER &&
                   offsetof(struct refresh_contention_sample, upper) == REFRESH_SAMPLE_UPPER &&
                   offsetof(struct refresh_contention_sample, before) == REFRESH_SAMPLE_BEFORE &&
                   offsetof(struct refresh_contention_sample, value) == REFRESH_SAMPLE_VALUE,
               "Refresh sample layout");

static uintptr_t phys(const void *p)
{
    return (uintptr_t)p & 0x1fffffffu;
}

static void sync_cpu(void)
{
    __asm__ volatile("sync" ::: "memory");
}

static uint32_t flags(uint32_t v)
{
    uint32_t f = 0;

    for (unsigned i = 0; i < 3; ++i)
        f |= (v & (1u << i) ? 2u : 1u) << (2 * i);
    return f;
}

static bool drain(unsigned group)
{
    uint32_t start = TICKS_READ();
    while ((uint32_t)(TICKS_READ() - start) < TICKS_FROM_MS(10)) {
        if (group == RDP_FILL ? !(dp[3] & DPC_ACTIVE) : !(sp[5] | sp[6]))
            return true;
    }
    return false;
}

static void restore(void)
{
    bool idle = owner < SP_READ || drain(owner);
    workspace_needs_drain = !idle;

    if (idle && (owner == SP_READ || owner == SP_WRITE)) {
        for (unsigned i = 0; i < 1024; ++i)
            dmem[i] = sp_backup[i];
        sp[0] = saved_sp_mem;
        sp[1] = saved_sp_dram;
    }
    if (idle && owner == RDP_FILL) {
        mi[0] = 0x800;
        dp[3] = flags(saved_dp_flags);
        mi[3] = saved_dp_mask ? 0x800 : 0x400;
    }
    *vi = saved_vi;
    sync_cpu();
}

bool accu_refresh_contention_workspace_available(void)
{
    /* A failed drain can leave DMA in the shared RSP workspace. */
    if (workspace_needs_drain && drain(owner))
        workspace_needs_drain = false;
    return !workspace_needs_drain;
}

void accu_refresh_contention_batch(bool enabled)
{
    batch = enabled;
    for (unsigned i = 0; i < REFRESH_CONTENTION_GROUPS; ++i)
        traces[i].valid = false;
}

static bool claim(struct accu_result *r, unsigned group)
{
    if ((sp[4] & 0xdu) != 1 || sp[5] || sp[6] || (dp[3] & DPC_ACTIVE) ||
        (group == RDP_FILL && (mi[2] & 0x20))) {
        accu_skip(r, 1);
        return false;
    }
    uint32_t sr;
    __asm__ volatile("mfc0 %0,$12" : "=r"(sr));
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" ::"r"(sr & ~1u) : "memory");
    saved_vi = *vi;
    saved_sp_mem = sp[0];
    saved_sp_dram = sp[1];
    saved_dp_flags = dp[3] & 7;
    saved_dp_mask = mi[3] & 0x20;
    owner = group;

    if (group == SP_READ || group == SP_WRITE)
        for (unsigned i = 0; i < 1024; ++i)
            sp_backup[i] = dmem[i];
    accu_on_cleanup(restore);
    *vi = 0;
    if (group == RDP_FILL) {
        mi[3] = 0x400;
        dp[3] = flags(0);
    }

    if (!accu_refresh_begin(r))
        return false;
    data_cache_hit_writeback_invalidate(accu_refresh_memory, sizeof accu_refresh_memory);
    if (group == RDP_FILL) {
        const uint32_t list[] = {
            0xff1001ff, phys(accu_refresh_memory), 0xed000000, 0x00800100, 0xef300000, 0,
            0xf7000000, FILL,         0xf67fc0fc, 0,          0xe9000000, 0,
        }; /* RGBA16, 512x64, fill cycle, then FullSync. */
        for (unsigned i = 0; i < 12; ++i)
            commands[i] = list[i];
        data_cache_hit_writeback(commands, sizeof commands);
    }
    return true;
}

static void prepare(unsigned group)
{
    volatile uint32_t *ram = UncachedAddr(accu_refresh_memory);
    if (group < SP_READ) {
        data_cache_hit_writeback_invalidate(accu_refresh_memory, 1024);
        uintptr_t alias = (uintptr_t)(group == HOT ? accu_refresh_memory : (void *)ram);
        for (unsigned i = 0; i < 64; ++i)
            ram[4 * i] = alias + ((i + 1) % 64) * 16;
    } else if (group == SP_READ) {
        for (unsigned i = 0; i < WORDS; ++i)
            ram[i] = TAG ^ i;
        dmem[0] = dmem[1023] = 0;
    } else if (group == SP_WRITE) {
        for (unsigned i = 0; i < 1024; ++i)
            dmem[i] = TAG ^ i;

        for (unsigned i = 0; i < WORDS; ++i)
            ram[i] = ~(TAG ^ (i % 1024));
    } else {
        for (unsigned i = 0; i < WORDS; ++i)
            ram[i] = ~FILL;
    }
    if (group == SP_READ || group == SP_WRITE) {
        sp[0] = 0;
        sp[1] = phys(accu_refresh_memory);
    }

    if (group == RDP_FILL)
        dp[0] = phys(commands);
    sync_cpu();
}

static void hot_capture(void)
{
    struct hot_report *const p = HOT_REPORT;
    if (batch && traces[HOT].packed) {
        const uint32_t *const words = traces[HOT].hot_words;
        accu_probe_capture(HOT_ID, words, offsetof(struct hot_report, rows) + words[3] * sizeof p->rows[0]);
        return;
    }
    accu_probe_capture(HOT_ID, p, offsetof(struct hot_report, rows) + p->count * sizeof p->rows[0]);
}

static void hot_pack(void)
{
    /* Keep the cold Default cohort across shuffled sibling dispatches,
       using the same storage that previously held its text samples. */
    const struct hot_report *const p = HOT_REPORT;
    memcpy(traces[HOT].hot_words, p, offsetof(struct hot_report, rows) + p->count * sizeof p->rows[0]);
    traces[HOT].packed = true;
}

static void hot_report_begin(unsigned profile)
{
    struct hot_report *const p = HOT_REPORT;
    memset(p, 0, offsetof(struct hot_report, rows));
    p->magic = HOT_MAGIC;
    p->version = 2;
    p->profile = profile;
    p->stride = sizeof p->rows[0];
    p->cohort = cohort;
    p->ring = (uintptr_t)accu_refresh_memory;
    p->code = (uintptr_t)ACCU_SCRATCH(hot_code);
    p->turn_pc = p->code + 4 * (accu_refresh_hot_turn - accu_refresh_hot_image);
    p->port_pc = p->code + 4 * (accu_refresh_hot_port - accu_refresh_hot_image);
}

static void hot_install(void)
{
    struct hot_report *const p = HOT_REPORT;
    uint32_t origin = 0;
    p->origin_valid = accu_rdp_entry_phase(&origin);
    p->origin = origin;
    const uint32_t registers[] = {0, 4, 6, 7, 8, 9, 10};
    for (unsigned i = 0; i < ARRAY_COUNT(registers); ++i)
        p->vi[i] = vi[registers[i]];
    accu_install_code(ACCU_SCRATCH(hot_code), accu_refresh_hot_image,
                      (accu_refresh_hot_end - accu_refresh_hot_image) * sizeof *accu_refresh_hot_image);
}

static void hot_sample_view(struct refresh_contention_sample *s, const struct hot_visit *v)
{
    const struct refresh_hot_sample *const t = &v->timing;
    *s = (struct refresh_contention_sample){
        .phase = v->offset, .automatic = v->automatic, .edge_lo = v->edge_lo, .edge_hi = v->edge_hi,
        .start = t->open[1], .lower = t->close[0] - t->open[1], .upper = t->close[0] - t->open[1],
        .before = t->first, .after = t->last, .edges = t->changes, .value = t->pointer,
    };
}

static struct hot_visit *sample_hot(struct refresh_contention_sample *s, unsigned observer, unsigned trips,
                                    int target_phase)
{
    struct hot_report *const p = HOT_REPORT;
    struct hot_visit *const visit = &p->rows[p->count++];
    *visit = (struct hot_visit){.timing.trips = trips, .offset = s->phase,
                               .automatic = s->automatic, .observer = observer,
                               .edge_lo = s->edge_lo, .edge_hi = s->edge_hi};
    const uintptr_t ring = (uintptr_t)accu_refresh_memory;
    const uintptr_t base = observer == HOT_LEGACY ? (uintptr_t)ri - 16 : ring - 16;
    void (*const measure)(uintptr_t, unsigned, struct refresh_hot_sample *, uintptr_t) =
        (void *)ACCU_SCRATCH(hot_code);
    const bool gated = target_phase >= 0 && p->origin_valid;
    unsigned schedule = s->phase;
    if (gated) {
        /* The first stamp precedes the opening by three clocks. Subtract
           the saved origin inside the gate so an intervening Count wrap
           cannot rotate the phase. */
        schedule |= (1 + (target_phase + 3) % 6) << 8;
    }
    visit->timing.post[0] = p->origin;
    measure(ring, schedule, &visit->timing, base);
    const struct refresh_hot_sample *const t = &visit->timing;
    const uint32_t opening = t->open[1] - t->open[0], closing = t->close[1] - t->close[0];
    hot_sample_view(s, visit);
    if (opening < 1 || opening > 2 || closing < 1 || closing > 2 ||
        t->post[1] - t->post[0] > 64 || !s->upper || s->upper > TICKS_FROM_MS(2))
        visit->flags |= 1;
    else
        visit->clocks = 2 * s->upper + opening + closing - 3;
    if (t->pointer != ring + (trips * 8 * 16) % HOT_RING_BYTES)
        visit->flags |= 2;
    if (!!(t->post[2] & RI_ENABLE) != s->automatic)
        visit->flags |= 4;
    if (observer == HOT_CACHED) {
        if (t->first != ring + 16 || t->last != ring + 16 || t->changes)
            visit->flags |= 8;
        /* VR4300 User's Manual §4.6.5. The eight LWs take eight
           issue slots and seven load-use stalls. The observer LW has
           one stall before SRL. Its eight following slots and the
           two fixed bookends yield 25 clocks per turn plus eight. */
        if (visit->clocks != 25 * trips + 8)
            visit->flags |= 16;
    } else if (((t->first ^ t->post[2]) & ~RI_BANK) || ((t->last ^ t->post[2]) & ~RI_BANK) ||
               !!((t->first ^ t->last) & RI_BANK) != (t->changes & 1) ||
               (!s->automatic && t->changes) || (s->automatic && trips == HOT_FULL && !t->changes)) {
        visit->flags |= 8;
    }
    if (gated && 2 * ((t->open[1] - p->origin) % 3) + 2 - opening != (unsigned)target_phase)
        visit->flags |= 32;
    return visit;
}

static bool hot_visit_window(struct accu_result *r, unsigned observer, unsigned trips, unsigned phase,
                             unsigned automatic, int target_phase)
{
    prepare(HOT);
    struct accu_refresh_edge edge;
    if (!accu_refresh_window(r, automatic, &edge))
        return false;
    struct refresh_contention_sample s = {.phase = phase, .automatic = automatic,
                                          .edge_lo = edge.lower, .edge_hi = edge.upper};
    sample_hot(&s, observer, trips, target_phase);
    if (!accu_refresh_resume(r))
        return false;
    volatile const uint32_t *const ring = UncachedAddr(accu_refresh_memory);
    for (unsigned i = 0; i < HOT_RING_BYTES / 16; ++i) {
        if (ring[4 * i] != (uintptr_t)accu_refresh_memory + ((i + 1) % 64) * 16) {
            accu_exact(r, (HOT_REPORT->count << 8) | 64, 0);
            return false;
        }
    }
    return true;
}

static bool hot_check_visits(struct accu_result *r, unsigned first)
{
    const struct hot_report *const p = HOT_REPORT;
    for (unsigned i = first; i < p->count; ++i) {
        if (p->rows[i].flags) {
            accu_exact(r, ((i + 1) << 8) | p->rows[i].flags, 0);
            return false;
        }
    }
    return true;
}

static void hot_scope(struct accu_result *r, unsigned profile)
{
    ++cohort;
    hot_report_begin(profile);
    if (!claim(r, HOT))
        return;
    hot_install();
    for (unsigned n = 0; n < HOT_SCOPE_ROWS; ++n) {
        const unsigned cell = profile == 2 ? HOT_SCOPE_ROWS - 1 - n : n;
        const unsigned observer = cell / 2 % 2;
        const unsigned trips = hot_prefixes[cell / (4 * sizeof cpu_phases)];
        const unsigned phase = cell / 4 % sizeof cpu_phases;
        if (!hot_visit_window(r, observer, trips, cpu_phases[phase], (cell ^ (cell / 4)) & 1, phase))
            return;
    }
    accu_refresh_cleanup(r);
    if (r->kind != ACCU_DIFFERENT && hot_check_visits(r, 0))
        accu_exact(r, HOT_REPORT->count, HOT_SCOPE_ROWS);
}

/* Complete and verify one unscored writer before the paired trials. */
static void prime_sample(unsigned group, struct refresh_contention_sample *s)
{
    s->start = TICKS_READ();
    s->before = *ri;
    if (group == RDP_FILL)
        dp[1] = phys(commands) + sizeof commands;
    else
        sp[3] = 65535; /* 16 wrapping 4 KiB rows. */
    sync_cpu();
    do {
        uint32_t lo = TICKS_READ();
        bool busy = group == RDP_FILL ? !(mi[2] & 0x20) : (sp[5] | sp[6]) != 0;
        s->upper = TICKS_READ() - s->start;
        if (!busy)
            break;
        s->lower = lo - s->start;
        while ((uint32_t)(TICKS_READ() - lo) < 192) {
        }
    } while (s->upper < TICKS_FROM_MS(2));
    s->after = *ri;
    s->upper = TICKS_READ() - s->start;
    /* Parity is a lower bound on transitions, not an event counter. */
    s->edges = !!((s->before ^ s->after) & RI_BANK);
    s->value = group == RDP_FILL ? dp[2] : sp[1];
}

static __attribute__((noinline)) bool sample_device(struct refresh_contention_sample *s, unsigned group)
{
    const uint32_t age = 1024 + s->phase * 64;
    bool (*const sample)(struct refresh_contention_sample *, uint32_t, unsigned) =
        (void *)ACCU_SCRATCH(refresh_device_code);
    const unsigned argument = group == RDP_FILL ? phys(commands) + sizeof commands :
                              group == SP_READ ? 8 : 12;
    s->before = *ri;
    if (!sample(s, s->edge_hi + age, argument))
        return false;
    s->after = *ri;
    s->edges = !!((s->before ^ s->after) & RI_BANK);
    s->value = group == RDP_FILL ? dp[2] : sp[1];
    return s->lower && s->upper - s->lower < 96 && s->start - s->edge_hi - age < 16;
}

static uint32_t verify(unsigned group, const struct refresh_contention_sample *s)
{
    volatile uint32_t *ram = UncachedAddr(accu_refresh_memory);
    uint32_t failed = 0;
    if (group < SP_READ) {
        uintptr_t alias = (uintptr_t)(group == HOT ? accu_refresh_memory : (void *)ram);
        if (s->value != alias)
            failed |= 1;
        for (unsigned i = 0; i < 64; ++i)
            if (ram[4 * i] != alias + ((i + 1) % 64) * 16)
                failed |= 2;
    } else if (group == SP_READ) {
        if (sp[0] != 0 || sp[1] != phys(accu_refresh_memory) + sizeof accu_refresh_memory)
            failed |= 4;

        for (unsigned i = 0; i < 1024; ++i)
            if (dmem[i] != (TAG ^ (WORDS - 1024 + i)))
                failed |= 8;
    } else if (group == SP_WRITE) {
        if (sp[0] != 0 || sp[1] != phys(accu_refresh_memory) + sizeof accu_refresh_memory)
            failed |= 4;
        for (unsigned i = 0; i < WORDS; ++i)
            if (ram[i] != (TAG ^ (i % 1024)))
                failed |= 8;
    } else {
        if (dp[2] != phys(commands) + sizeof commands || !(mi[2] & 0x20))
            failed |= 16;

        for (unsigned i = 0; i < WORDS; ++i)
            if (ram[i] != FILL)
                failed |= 32;
        mi[0] = 0x800;
    }
    if (!s->upper || s->upper >= TICKS_FROM_MS(2))
        failed |= 64;
    if (((s->before & RI_ENABLE) != 0) != s->automatic ||
        ((s->after & RI_ENABLE) != 0) != s->automatic)
        failed |= 128;

    if (group < SP_READ && s->automatic && !s->edges)
        failed |= 256;
    return failed;
}

/* The first write can inherit device state from another test. Complete
 * and validate an enabled write before comparing steady-state refresh pairs. */
static bool prime_writer(struct accu_result *r, unsigned group)
{
    struct refresh_contention_sample sample = {.automatic = true};
    prepare(group);
    prime_sample(group, &sample);
    const uint32_t failed = drain(group) ? verify(group, &sample) : 512;
    if (failed)
        accu_exact(r, failed, 0);
    return !failed;
}

static void remember(unsigned group, const struct accu_result *r)
{
    if (batch) {
        if (group == HOT)
            hot_pack();
        for (unsigned i = 0; i < 6; ++i)
            traces[group].metrics[i] = *r;
        traces[group].valid = true;
    }
}
/* Enabled-minus-disabled Count, measured using identical observers. */
static void report_metric(struct accu_result *r, unsigned group, unsigned metric, uint32_t value)
{
    static const int16_t bounds[REFRESH_CONTENTION_GROUPS][2][2] = {
        {{-5, 1}, {-1, 6}},
        {{1240, 1325}, {1300, 1380}},
        {{235, 320}, {290, 370}},
        {{240, 315}, {295, 375}},
        {{475, 525}, {525, 575}},
    };

    if (metric >= 4 && get_tv_type() == TV_NTSC && get_memory_size() == 0x800000) {
        accu_exact(r, 0, 0);
        const int16_t *band = bounds[group][metric - 4];
        accu_timing_check(r, (int32_t)value, band[0], band[1]);
    } else {
        accu_observe(r, value);
    }
}

/* Run the interval-based grade after collection. The paired timing
   driver need not carry extra state across the launch and poll. */
/* The poll brackets completion. First require overlapping launch ages
 * relative to the refresh edge. The smallest possible refresh penalty is
 * the earliest on completion minus the latest off completion. If that is
 * zero or negative, this pair cannot establish a slowdown. */
static __attribute__((noinline)) void grade_device_delta(unsigned group)
{
    const struct refresh_contention_sample *const samples = traces[group].samples;
    int32_t lo[2] = {INT32_MAX, INT32_MIN};
    int32_t hi[2] = {INT32_MAX, INT32_MIN};
    for (unsigned i = 0; i < traces[group].count; i += 2) {
        const struct refresh_contention_sample *const off = &samples[i + samples[i].automatic];
        const struct refresh_contention_sample *const on = &samples[i + !samples[i].automatic];
        if (off->start - off->edge_hi > on->start - on->edge_lo ||
            on->start - on->edge_hi > off->start - off->edge_lo) {
            accu_exact(&traces[group].metrics[4], 2048, 0);
            accu_exact(&traces[group].metrics[5], 2048, 0);
            return;
        }

        const int32_t lower = (int32_t)on->lower - (int32_t)off->upper;
        const int32_t upper = (int32_t)on->upper - (int32_t)off->lower;
        if (lower < lo[0])
            lo[0] = lower;
        if (lower > lo[1])
            lo[1] = lower;
        if (upper < hi[0])
            hi[0] = upper;
        if (upper > hi[1])
            hi[1] = upper;
    }

    for (unsigned i = 0; i < 2; ++i) {
        struct accu_result *const r = &traces[group].metrics[4 + i];
        /* Require every pair to resolve a positive refresh cost. */
        if (lo[0] <= 0) {
            accu_exact(r, 1024, 0);
            continue;
        }
        const int32_t center = (r->lower + r->upper) / 2;
        const int32_t feasible = center < lo[i] ? lo[i] : center > hi[i] ? hi[i] : center;
        r->value = (uint32_t)feasible;
    }
}

/* Vary refresh activity for the same memory workload. Keep both endpoints of the
 * timing range so occasional collisions remain visible alongside the uncontended
 * cost. */
static void contention_case(struct accu_result *r, unsigned group, unsigned metric)
{
    if (batch && traces[group].valid) {
        *r = traces[group].metrics[metric];
        return;
    }
    traces[group].ready = true;
    traces[group].packed = false;
    traces[group].count = 0;
    traces[group].cohort = ++cohort;
    if (group == HOT)
        hot_report_begin(0);

    const bool writer = group == SP_WRITE || group == RDP_FILL;
    const bool device = group >= SP_READ;
    if (!claim(r, group) || (writer && !prime_writer(r, group))) {
        remember(group, r);
        return;
    }
    if (device) {
        const uint32_t *image = group == RDP_FILL ? accu_refresh_rdp_fill_image : accu_refresh_sp_dma_image;
        const uint32_t *end = group == RDP_FILL ? accu_refresh_rdp_fill_image_end : accu_refresh_sp_dma_image_end;
        accu_install_code(ACCU_SCRATCH(refresh_device_code), image, (end - image) * sizeof(*image));
    } else if (group == HOT) {
        hot_install();
    }

    int32_t lo[3] = {INT32_MAX, INT32_MAX, INT32_MAX}, hi[3] = {INT32_MIN, INT32_MIN, INT32_MIN};
    /* Keep the short and long refresh-cost regimes from the paired sweep. */
    static const uint8_t sp_read_phases[] = {0, 5};
    static const uint8_t sp_write_phases[] = {0, 13};
    static const uint8_t rdp_phases[] = {2, 8};
    const uint8_t *selected = cpu_phases;
    unsigned short_count = sizeof cpu_phases;
    switch (group) {
    case SP_READ:
        selected = sp_read_phases;
        short_count = sizeof sp_read_phases;
        break;
    case SP_WRITE:
        selected = sp_write_phases;
        short_count = sizeof sp_write_phases;
        break;
    case RDP_FILL:
        selected = rdp_phases;
        short_count = sizeof rdp_phases;
        break;
    }

    const unsigned count = batch ? short_count : REFRESH_CONTENTION_PHASES;
    for (unsigned i = 0; i < count; ++i) {
        const unsigned phase = batch ? selected[i] : i;
        for (unsigned order = 0; order < 2; ++order) {
            uint32_t elapsed[2];
            for (unsigned visit = 0; visit < 2; ++visit) {
                unsigned automatic = visit ^ order;
                prepare(group);
                struct refresh_contention_sample *s = &traces[group].samples[traces[group].count++];
                *s = (struct refresh_contention_sample){.phase = phase, .automatic = automatic};
                if (device) {
                    const uint8_t *const code = ACCU_SCRATCH(refresh_device_code);
                    for (unsigned offset = 0; offset < REFRESH_DEVICE_BYTES; offset += 32)
                        __asm__ volatile("cache 0x14,0(%0)" :: "r"(code + offset) : "memory");
                }
                struct accu_refresh_edge edge;
                const bool window = (device || group == UNCACHED)
                    ? accu_refresh_rising_window(r, automatic, &edge)
                    : accu_refresh_window(r, automatic, &edge);
                if (!window) {
                    remember(group, r);
                    return;
                }
                s->edge_lo = edge.lower;
                s->edge_hi = edge.upper;
                bool sampled = true;
                if (group == HOT) {
                    sampled = !sample_hot(s, HOT_LEGACY, HOT_FULL, -1)->flags;
                } else if (group == UNCACHED) {
                    const uint32_t target = edge.upper + UNCACHED_LAUNCH_AGE + UNCACHED_PHASE_STEP * phase;
                    accu_refresh_load((uintptr_t)UncachedAddr(accu_refresh_memory), target, s);
                    sampled = s->start - target <= UNCACHED_LAUNCH_SLOP;
                } else {
                    sampled = sample_device(s, group);
                }
                if (!accu_refresh_resume(r)) {
                    remember(group, r);
                    return;
                }
                if (group >= SP_READ && !drain(group)) {
                    accu_exact(r, 512, 0);
                    remember(group, r);
                    return;
                }
                uint32_t failed = sampled ? verify(group, s) : 2048;
                if (failed) {
                    accu_exact(r, failed | phase << 16 | automatic << 24, 0);
                    remember(group, r);
                    return;
                }
                elapsed[automatic] = s->upper;
            }
            int32_t v[] = {elapsed[0], elapsed[1], (int32_t)elapsed[1] - (int32_t)elapsed[0]};
            for (unsigned i = 0; i < 3; ++i) {
                if (v[i] < lo[i])
                    lo[i] = v[i];
                if (v[i] > hi[i])
                    hi[i] = v[i];
            }
        }
    }
    if (group == HOT && batch) {
        for (unsigned i = 0; i < sizeof cpu_phases; ++i) {
            for (unsigned visit = 0; visit < 2; ++visit) {
                if (!hot_visit_window(r, HOT_CACHED, HOT_FULL, cpu_phases[i], (i ^ visit) & 1, i)) {
                    remember(group, r);
                    return;
                }
            }
        }
        if (!hot_check_visits(r, traces[HOT].count)) {
            remember(group, r);
            return;
        }
        hot_pack();
    }
    accu_refresh_cleanup(r);

    if (r->kind == ACCU_DIFFERENT) {
        remember(group, r);
        return;
    }
    uint32_t values[] = {lo[0], hi[0], lo[1], hi[1], lo[2], hi[2]};
    for (unsigned i = 0; i < 6; ++i)
        report_metric(&traces[group].metrics[i], group, i, values[i]);
    if (device && traces[group].metrics[4].kind == ACCU_TIMING_MATCH)
        grade_device_delta(group);
    traces[group].valid = batch;
    *r = traces[group].metrics[metric];
}

#define GROUPS(X)                                                                                  \
    X(1200, 0, "cached-load")                                                                      \
    X(1206, 1, "uncached-load") X(1212, 2, "sp-read") X(1218, 3, "sp-write")                       \
        X(1224, 4, "rdp-fill")
#define DEFINE(id, g, label)                                                                       \
    static void refresh_##id##_0(struct accu_result *r)                                            \
    {                                                                                              \
        contention_case(r, g, 0);                                                                  \
    }                                                                                              \
    static void refresh_##id##_1(struct accu_result *r)                                            \
    {                                                                                              \
        contention_case(r, g, 1);                                                                  \
    }                                                                                              \
    static void refresh_##id##_2(struct accu_result *r)                                            \
    {                                                                                              \
        contention_case(r, g, 2);                                                                  \
    }                                                                                              \
    static void refresh_##id##_3(struct accu_result *r)                                            \
    {                                                                                              \
        contention_case(r, g, 3);                                                                  \
    }                                                                                              \
    static void refresh_##id##_4(struct accu_result *r)                                            \
    {                                                                                              \
        contention_case(r, g, 4);                                                                  \
    }                                                                                              \
    static void refresh_##id##_5(struct accu_result *r)                                            \
    {                                                                                              \
        if (g == HOT && accu_test_argument())                                                      \
            hot_scope(r, accu_test_argument());                                                   \
        else                                                                                      \
            contention_case(r, g, 5);                                                              \
        if (g == HOT)                                                                             \
            hot_capture();                                                                        \
    }
GROUPS(DEFINE)
#undef DEFINE

extern void accu_refresh_word_handoff(struct accu_result *, unsigned);
static void refresh_1211(struct accu_result *r)
{
    const unsigned parameter = accu_test_argument();
    if (parameter)
        accu_refresh_word_handoff(r, parameter);
    else
        refresh_1206_5(r);
}

static const struct accu_parameter_range uncached_ranges[] = {
    {RWR_FORWARD, RWR_REVERSE, 1, "Cold uncached word handoff, reciprocal sweep"},
    {RWR_CONTROL_FORWARD, RWR_CONTROL_REVERSE, 1, "Cold uncached word address controls"},
};
static const struct accu_parameters uncached_parameters = {
    .ranges = uncached_ranges, .range_count = sizeof uncached_ranges / sizeof *uncached_ranges,
};
const struct accu_test_meta accu_meta_1211 = {.parameters = &uncached_parameters};
#define ROWS(id, g, label)                                                                         \
    ACCU_OBSERVATION(id, "refresh." label ".off.min", refresh_##id##_0, .emit = accu_refresh_contention_report),                           \
        ACCU_OBSERVATION(id + 1, "refresh." label ".off.max", refresh_##id##_1, .emit = accu_refresh_contention_report),                   \
        ACCU_OBSERVATION(id + 2, "refresh." label ".on.min", refresh_##id##_2, .emit = accu_refresh_contention_report),                    \
        ACCU_OBSERVATION(id + 3, "refresh." label ".on.max", refresh_##id##_3, .emit = accu_refresh_contention_report),                    \
        ACCU_OBSERVATION(id + 4, "refresh." label ".delta.min", refresh_##id##_4, .emit = accu_refresh_contention_report),                 \
        ACCU_OBSERVATION(id + 5, "refresh." label ".delta.max", refresh_##id##_5, .emit = accu_refresh_contention_report),
void accu_refresh_contention_report(unsigned, const struct accu_result *, struct text_chunk *, accu_text_line);

const struct accu_test_service service_1200 = {
    .order = 12, .batch = accu_refresh_contention_batch, .available = accu_refresh_contention_workspace_available
};

const struct accu_test_meta accu_meta_1200 = {
    .service = &service_1200
};

static const struct accu_parameter_range hot_ranges[] = {
    {0, 0, 1, "Legacy full RI observer cohort"},
    {1, 2, 1, "Full and prefix resident-observer crossover, reciprocal"},
};
static const struct accu_parameters hot_parameters = {
    .ranges = hot_ranges, .range_count = ARRAY_COUNT(hot_ranges),
};
const struct accu_test_meta accu_meta_1205 = {.parameters = &hot_parameters};

ACCU_TEST_TABLE(accu_refresh_contention_tests) = {
    {1200, "refresh." "cached-load" ".off.min", refresh_1200_0, 1, .emit = accu_refresh_contention_report, .flags = ACCU_TEST_QUIET, .meta = &accu_meta_1200},
    {1200 + 1, "refresh." "cached-load" ".off.max", refresh_1200_1, 1, .emit = accu_refresh_contention_report, .flags = ACCU_TEST_QUIET},
    {1200 + 2, "refresh." "cached-load" ".on.min", refresh_1200_2, 1, .emit = accu_refresh_contention_report, .flags = ACCU_TEST_QUIET},
    {1200 + 3, "refresh." "cached-load" ".on.max", refresh_1200_3, 1, .emit = accu_refresh_contention_report, .flags = ACCU_TEST_QUIET},
    {1200 + 4, "refresh." "cached-load" ".delta.min", refresh_1200_4, .emit = accu_refresh_contention_report, .flags = ACCU_TEST_QUIET},
    {HOT_ID, "refresh." "cached-load" ".delta.max", refresh_1200_5, .emit = accu_refresh_contention_report, .flags = ACCU_TEST_QUIET, .meta = &accu_meta_1205},
    {1206, "refresh." "uncached-load" ".off.min", refresh_1206_0, 1, .emit = accu_refresh_contention_report, .flags = ACCU_TEST_QUIET},
    {1206 + 1, "refresh." "uncached-load" ".off.max", refresh_1206_1, 1, .emit = accu_refresh_contention_report, .flags = ACCU_TEST_QUIET},
    {1206 + 2, "refresh." "uncached-load" ".on.min", refresh_1206_2, 1, .emit = accu_refresh_contention_report, .flags = ACCU_TEST_QUIET},
    {1206 + 3, "refresh." "uncached-load" ".on.max", refresh_1206_3, 1, .emit = accu_refresh_contention_report, .flags = ACCU_TEST_QUIET},
    {1206 + 4, "refresh." "uncached-load" ".delta.min", refresh_1206_4, .emit = accu_refresh_contention_report, .flags = ACCU_TEST_QUIET},
    {RWR_ID, "refresh." "uncached-load" ".delta.max", refresh_1211, .emit = accu_refresh_contention_report, .flags = ACCU_TEST_QUIET, .meta = &accu_meta_1211},
    {1212, "refresh." "sp-read" ".off.min", refresh_1212_0, 1, .emit = accu_refresh_contention_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {1212 + 1, "refresh." "sp-read" ".off.max", refresh_1212_1, 1, .emit = accu_refresh_contention_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {1212 + 2, "refresh." "sp-read" ".on.min", refresh_1212_2, 1, .emit = accu_refresh_contention_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {1212 + 3, "refresh." "sp-read" ".on.max", refresh_1212_3, 1, .emit = accu_refresh_contention_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {1212 + 4, "refresh." "sp-read" ".delta.min", refresh_1212_4, .emit = accu_refresh_contention_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {1212 + 5, "refresh." "sp-read" ".delta.max", refresh_1212_5, .emit = accu_refresh_contention_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {1218, "refresh." "sp-write" ".off.min", refresh_1218_0, 1, .emit = accu_refresh_contention_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {1218 + 1, "refresh." "sp-write" ".off.max", refresh_1218_1, 1, .emit = accu_refresh_contention_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {1218 + 2, "refresh." "sp-write" ".on.min", refresh_1218_2, 1, .emit = accu_refresh_contention_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {1218 + 3, "refresh." "sp-write" ".on.max", refresh_1218_3, 1, .emit = accu_refresh_contention_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {1218 + 4, "refresh." "sp-write" ".delta.min", refresh_1218_4, .emit = accu_refresh_contention_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {1218 + 5, "refresh." "sp-write" ".delta.max", refresh_1218_5, .emit = accu_refresh_contention_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {1224, "refresh." "rdp-fill" ".off.min", refresh_1224_0, 1, .emit = accu_refresh_contention_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {1224 + 1, "refresh." "rdp-fill" ".off.max", refresh_1224_1, 1, .emit = accu_refresh_contention_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {1224 + 2, "refresh." "rdp-fill" ".on.min", refresh_1224_2, 1, .emit = accu_refresh_contention_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {1224 + 3, "refresh." "rdp-fill" ".on.max", refresh_1224_3, 1, .emit = accu_refresh_contention_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {1224 + 4, "refresh." "rdp-fill" ".delta.min", refresh_1224_4, .emit = accu_refresh_contention_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {1224 + 5, "refresh." "rdp-fill" ".delta.max", refresh_1224_5, .emit = accu_refresh_contention_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {0},
};
#undef ROWS

void accu_refresh_contention_emit(unsigned id, struct text_chunk *chunk, refresh_text_line line)
{
    unsigned offset = id - REFRESH_CONTENTION_FIRST;
    if (offset >= REFRESH_CONTENTION_GROUPS * 6 || offset % 6)
        return;
    unsigned g = offset / 6;
    if (!traces[g].ready)
        return;
    for (unsigned n = 0; n < traces[g].count; ++n) {
        struct refresh_contention_sample unpacked;
        const struct refresh_contention_sample *s = &traces[g].samples[n];
        if (g == HOT && traces[g].packed) {
            struct hot_visit row;
            const uint8_t *const bytes = (const void *)traces[g].hot_words;
            memcpy(&row, bytes + offsetof(struct hot_report, rows) + n * sizeof row, sizeof row);
            hot_sample_view(&unpacked, &row);
            s = &unpacked;
        }
        line(chunk,
             "ACCU64/1 REFRESH %u %" PRIu32 " %u %" PRIu32 " %" PRIu32 " %" PRIu32 " %" PRIu32
             " %" PRIu32 " %" PRIu32 " %" PRIu32 " %" PRIu32 " %08" PRIx32 " %08" PRIx32
             " %08" PRIx32 "\n",
             id, traces[g].cohort, n, s->phase, s->automatic, s->edge_lo, s->edge_hi, s->start,
             s->lower, s->upper, s->edges, s->before, s->after, s->value);
    }
}

void accu_refresh_contention_report(unsigned id, const struct accu_result *r, struct text_chunk *chunk, accu_text_line line)
{
    if (r->kind == ACCU_SKIPPED && r->value == ACCU_SKIP_FAST_MODE)
        return;
    /* A failing delta row needs the same paired observations as its
       cohort's first row. Keep the REFRESH trace's existing cohort ID. */
    if (r->kind == ACCU_TIMING_MATCH &&
        ((int32_t)r->value < (int32_t)r->lower || (int32_t)r->value > (int32_t)r->upper))
        id -= (id - REFRESH_CONTENTION_FIRST) % 6;
    accu_refresh_contention_emit(id, chunk, line);
}
