#include "test_policy.h"
#include "accu64.h"
#include "contention.h"
#include "device_overlap.h"
#include "probe_capture.h"
#include "rdp/rdp_vi.h"
#include "rdram_fixtures.h"
#include "scratch_code.h"

#include <limits.h>
#include <rdk.h>

enum { DP = 1, AI = 2, SP = 4, PI = 8, SI = 16 };
enum { SP_BYTES = 128 * 1024, PI_BYTES = 32 * 1024, GPU_WORDS = 512 * 512 / 2 };
enum { FILL = 0x39cf39cf, TAG = 0x6d3a52c7 };
struct profile {
    unsigned background, treatment, phases;
    bool anchored, long_window, matched_offers;
};
static const struct profile profiles[] = {
    {0, DP, 16, false, false},
    {0, AI, 16, .matched_offers = true},
    {DP, DP | AI, 16, .matched_offers = true},
    {DP | AI, DP | AI | SP, 16, .matched_offers = true},
    {DP | AI, DP | AI | PI, 128, false, false},
    {DP | AI, DP | AI | SI, 128, false, true},
    {DP, DP | AI, 32, true, false},
    {DP | AI, DP | AI | SP, 32, true, false},
};
enum { PROFILE_COUNT = sizeof profiles / sizeof *profiles, SHORT_PHASES = 8,
       VI_AI_PROFILE = 1, VI_AI_SCOPE_ID = 810, VI_AI_VISITS = 16 * 2 * 2,
       VI_AI_SPAN_MIN = 1040, VI_AI_SPAN_MAX = 1170 };

struct contention_phase {
    uint32_t beam_lo, beam_hi, beam_before, beam_after;
};

struct vi_ai_visit {
    uint32_t coordinate, order, arm, line, delay, failed;
    struct contention_phase phase;
    uint32_t refresh_lo, refresh_hi, gate, open, elapsed, ai_pre, ai_post;
};

struct vi_ai_packet {
    uint32_t magic, version, visits, failure, refresh, ring_address, audio_address, scanout_address;
    struct vi_ai_visit visit[VI_AI_VISITS];
};

_Static_assert(sizeof(struct vi_ai_visit) == 17 * sizeof(uint32_t), "VAP1 visit layout");
_Static_assert(offsetof(struct vi_ai_packet, visit) == 8 * sizeof(uint32_t), "VAP1 header layout");
static struct vi_ai_packet *vi_ai_trace;
/* Sample the original coordinate grids at spread-out beam positions and
 * delays. In the SI grid these indices cover all eight fine delays. */
static const uint8_t short_phases[][SHORT_PHASES] = {
    {0, 1, 18, 37, 64, 91, 110, 127}, /* PI */
    {0, 17, 34, 51, 76, 93, 110, 127}, /* SI */
    {0, 3, 6, 9, 18, 23, 28, 31}, /* refresh-anchored AI */
    {0, 3, 6, 9, 18, 23, 28, 31}, /* refresh-anchored SP */
};
enum { SHORT_PROFILES = sizeof short_phases / sizeof *short_phases,
       SHORT_SI_PROFILE = PROFILE_COUNT + 1,
       COHORTS = PROFILE_COUNT + SHORT_PROFILES };
static bool batch;
/* Keep these private buffers outside the early layout used by the
 * separately qualified cache and paced RDP timings. */
static struct { bool valid; struct accu_result metrics[9]; } cohorts[COHORTS]
    __attribute__((section(".gnu.linkonce.b.accu64_contention_cohorts")));

void accu_contention_batch(bool enabled)
{
    batch = enabled;
    for (unsigned i = 0; i < COHORTS; ++i) cohorts[i].valid = false;
}

#define ring ACCU_SCRATCH_ARRAY(contention_ring, uint32_t)
ACCU_SCRATCH_CHECK(contention_ring, (256) * sizeof(uint32_t), 16);
#define scanout ACCU_SCRATCH_ARRAY(contention_scanout, uint16_t)
ACCU_SCRATCH_CHECK(contention_scanout, (320 * 240) * sizeof(uint16_t), 64);
#define pixels ACCU_SCRATCH_ARRAY(contention_pixels, uint32_t)
ACCU_SCRATCH_CHECK(contention_pixels, (GPU_WORDS) * sizeof(uint32_t), 64);
#define commands ACCU_SCRATCH_ARRAY(contention_commands, uint32_t)
ACCU_SCRATCH_CHECK(contention_commands, (18) * sizeof(uint32_t), 8);
#define audio ACCU_SCRATCH_ARRAY(contention_audio, uint32_t)
ACCU_SCRATCH_CHECK(contention_audio, (256) * sizeof(uint32_t), 8192);
#define sp_source ACCU_SCRATCH_ARRAY(contention_sp, uint32_t)
ACCU_SCRATCH_CHECK(contention_sp, (SP_BYTES / 4) * sizeof(uint32_t), 16);
#define pi_target ACCU_SCRATCH_ARRAY(contention_pi, uint32_t)
ACCU_SCRATCH_CHECK(contention_pi, (PI_BYTES / 4) * sizeof(uint32_t), 16);
#define si_target ACCU_SCRATCH_ARRAY(contention_si, uint32_t)
ACCU_SCRATCH_CHECK(contention_si, (16) * sizeof(uint32_t), 16);
#define pif_words ACCU_SCRATCH_ARRAY(contention_pif, uint32_t)
ACCU_SCRATCH_CHECK(contention_pif, (16) * sizeof(uint32_t), _Alignof(uint32_t));
extern const uint32_t accu_contention_load_matched[], accu_contention_load_matched_end[];
extern const uint32_t accu_contention_load_matched_long[], accu_contention_load_matched_long_end[];
ACCU_SCRATCH_CHECK(contention_matched_code, MIX_MATCHED_BYTES, 32);
ACCU_SCRATCH_CHECK(contention_matched_live, sizeof(struct contention_sample), 16);
_Static_assert(ACCU_SCRATCH_BASE + ACCU_contention_matched_code_OFFSET == MIX_MATCHED_CODE,
               "Fixed mixed-device sampler address");

static uint32_t sp_backup[1024], rom_words[2];
static volatile uint32_t *const vi = (void *)0xa4400000;
static volatile uint32_t *const dp = (void *)0xa4100000;
static volatile uint32_t *const ai = (void *)0xa4500000;
static volatile uint32_t *const sp = (void *)0xa4040000;
static volatile uint32_t *const dmem = (void *)0xa4000000;
static volatile uint32_t *const pi = (void *)0xa4600000;
static volatile uint32_t *const si = (void *)0xa4800000;
static volatile uint32_t *const mi = (void *)0xa4300000;
static uint32_t saved_sr, saved_vi[14], saved_masks, saved_dp_flags;
static uint32_t saved_sp_mem, saved_sp_dram, saved_pi_mem, saved_pi_cart, saved_si_mem;
static bool saved_pi_irq;
static unsigned owned, inflight, command_bytes, audio_bytes, pixel_words;
static unsigned pending_drain;
/* The launch word uses the same D-cache index and offset within its RDRAM
 * page as the former word below the overlay. Its scratch view stays live
 * from before sampler warmup through any fault cleanup. */
#define mix_launched (*(volatile uint32_t *)ACCU_SCRATCH(contention_launched))
ACCU_SCRATCH_CHECK(contention_launched, sizeof(uint32_t), _Alignof(uint32_t));
static bool in_kernel;
static unsigned slot_extra;

static unsigned launched_units(void)
{
    unsigned bits = mix_launched;
    return (bits & 1 ? DP : 0) | (bits & 2 ? AI : 0) | (bits & 4 ? slot_extra : 0);
}

static uint32_t phys(const void *p) { return (uintptr_t)p & 0x1fffffffu; }
static void *uncached(const void *p) { return (void *)(uintptr_t)(phys(p) | 0xa0000000u); }
static void sync_cpu(void) { __asm__ volatile("sync" ::: "memory"); }
static uint32_t flags(uint32_t v)
{
    uint32_t r = 0;
    for (unsigned i = 0; i < 3; ++i) r |= (v & (1u << i) ? 2u : 1u) << (i * 2);
    return r;
}

static unsigned irq_index(unsigned unit)
{
    return unit == DP ? 5 : unit == AI ? 2 : unit == PI ? 4 : 1;
}

static bool drain(unsigned unit)
{
    uint32_t start = TICKS_READ();

    for (unsigned i = 0; i < 1048576; ++i) {
        bool busy = unit == DP ? !(mi[2] & 0x20) : unit == AI ? (ai[3] & 0x40000000u) != 0 :
                    unit == SP ? (sp[5] || sp[6]) : unit == PI ? (pi[4] & 3) != 0 : (si[6] & 3) != 0;
        if (!busy) return true;
        if ((uint32_t)(TICKS_READ() - start) >= TICKS_FROM_MS(100)) break;
    }
    return false;
}

static void acknowledge(unsigned unit)
{
    if (unit == DP) mi[0] = 0x800;

    if (unit == AI) ai[3] = 0;
    if (unit == PI && !saved_pi_irq) pi[4] = 2;
    if (unit == SI) si[6] = 0;
}

static void restore_unit(unsigned unit)
{
    acknowledge(unit);
    if (unit == DP) dp[3] = flags(saved_dp_flags);
    if (unit == AI) ai[2] = 0;
    if (unit == SP) {
        for (unsigned i = 0; i < 1024; ++i) dmem[i] = sp_backup[i];
        sp[0] = saved_sp_mem; sp[1] = saved_sp_dram;
    }

    if (unit == PI) { pi[0] = saved_pi_mem; pi[1] = saved_pi_cart; }
    if (unit == SI) si[0] = saved_si_mem;
    if (unit != SP) {
        unsigned bit = irq_index(unit);
        mi[3] = (saved_masks & (1u << bit) ? 2u : 1u) << (2 * bit);
    }
}

static void restore(void)
{
    if (in_kernel) inflight = launched_units();
    for (unsigned unit = 1; unit <= SI; unit <<= 1) {
        if (!(owned & unit)) continue;
        if ((inflight & unit) && !drain(unit)) {
            /* A late test-owned transfer keeps its scratch view and IRQ mask. */
            if (unit == AI)
                ai[2] = 0;
            else
                pending_drain |= unit;
            continue;
        }
        restore_unit(unit);
    }
    accu_vi_stop_scanout();

    for (unsigned i = 1; i < 14; ++i) if (i != 4) vi[i] = saved_vi[i];
    vi[0] = saved_vi[0];
    sync_cpu();
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(saved_sr) : "memory");
}

bool accu_contention_workspace_available(void)
{
    for (unsigned unit = 1; pending_drain && unit <= SI; unit <<= 1) {
        if ((pending_drain & unit) && drain(unit)) {
            restore_unit(unit);
            pending_drain &= ~unit;
        }
    }
    return !pending_drain;
}

static bool claim(struct accu_result *r, const struct profile *p)
{
    owned = inflight = 0;
    in_kernel = false;
    unsigned used = p->background | p->treatment | DP; /* Prime a clean DP idle witness. */
    if (!(sp[4] & 1) || sp[5] || sp[6] || (dp[3] & 0x740) ||
        (ai[3] & 0xc0000000u) || (pi[4] & 3) || (si[6] & 3) ||
        (mi[2] & 0x20) || ((used & AI) && (mi[2] & 4)) ||
        ((used & PI) && (pi[4] & 4)) || ((used & SI) && (mi[2] & 2))) {
        accu_skip(r, 1);
        return false;
    }
    __asm__ volatile("mfc0 %0,$12" : "=r"(saved_sr));
    for (unsigned i = 0; i < 14; ++i) saved_vi[i] = vi[i];
    saved_masks = mi[3]; saved_dp_flags = dp[3] & 7;
    saved_sp_mem = sp[0]; saved_sp_dram = sp[1];
    saved_pi_mem = pi[0]; saved_pi_cart = pi[1]; saved_si_mem = si[0];
    saved_pi_irq = (pi[4] & 8) || (mi[2] & 0x10);

    if (used & SP) for (unsigned i = 0; i < 1024; ++i) sp_backup[i] = dmem[i];
    accu_on_cleanup(restore);
    uint32_t masked = saved_sr & ~1u;
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(masked) : "memory");
    owned = used;
    for (unsigned unit = 1; unit <= SI; unit <<= 1)
        if ((used & unit) && unit != SP) mi[3] = 1u << (2 * irq_index(unit));
    vi[0] = 0;
    data_cache_hit_writeback_invalidate(ring, sizeof ring);

    volatile uint32_t *nodes = uncached(ring);
    for (unsigned i = 0; i < 64; ++i)
        nodes[i * 4] = (uintptr_t)&nodes[((i + 1) % 64) * 4];
    for (unsigned i = 0; i < 320 * 240; ++i) scanout[i] = 1;
    data_cache_hit_writeback(scanout, sizeof scanout);
    data_cache_hit_writeback_invalidate(pixels, sizeof pixels);
    if (used & SP) {
        data_cache_hit_writeback_invalidate(sp_source, sizeof sp_source);
        volatile uint32_t *ram = uncached(sp_source);

        for (unsigned i = 0; i < SP_BYTES / 4; ++i) ram[i] = TAG;
    }
    if (used & AI) {
        for (unsigned i = 0; i < 256; ++i) audio[i] = 0;
        data_cache_hit_writeback(audio, sizeof audio);
        ai[4] = 1520; ai[5] = 22; ai[2] = 1;
    }
    if (used & PI) {
        data_cache_hit_writeback_invalidate(pi_target, sizeof pi_target);

        volatile const uint32_t *rom = (void *)0xb0000000;
        rom_words[0] = rom[0]; rom_words[1] = rom[PI_BYTES / 4 - 1];
    }
    if (used & SI) {
        data_cache_hit_writeback_invalidate(si_target, sizeof si_target);
        volatile const uint32_t *pif = (void *)0xbfc007c0;
        for (unsigned i = 0; i < 16; ++i) pif_words[i] = pif[i];
        /* RD64B executes the configured channels before copying PIF RAM. */
        if (!accu_si_restore_idle_packet(pif_words)) {
            inflight |= SI;
            accu_exact(r, 1u << 7, 0);
            return false;
        }
    }
    commands[0] = 0xe9000000; commands[1] = 0;
    data_cache_hit_writeback(commands, 8);
    dp[3] = flags(0); dp[0] = phys(commands); sync_cpu();
    inflight |= DP; dp[1] = phys(commands) + 8;

    if (!drain(DP)) { accu_exact(r, 1u << 7, 0); return false; }
    acknowledge(DP); inflight &= ~DP;
    unsigned height = p->long_window ? 512 : 128;
    unsigned fills = p->long_window ? 4 : 1;
    pixel_words = 512 * height / 2; audio_bytes = p->long_window ? 1024 : 128;
    commands[0] = 0xff1001ff; commands[1] = phys(pixels);
    commands[2] = 0xed000000; commands[3] = 0x00800000u | (height * 4);
    commands[4] = 0xef300000; commands[5] = 0;
    commands[6] = 0xf7000000; commands[7] = FILL;

    for (unsigned i = 0; i < fills; ++i) {
        commands[8 + i * 2] = 0xf67fc000u | ((height - 1) * 4);
        commands[9 + i * 2] = 0;
    }
    commands[8 + fills * 2] = 0xe9000000; commands[9 + fills * 2] = 0;
    command_bytes = (10 + fills * 2) * 4;
    data_cache_hit_writeback(commands, command_bytes);
    vi[1] = phys(scanout); vi[2] = 320; vi[3] = 1023;
    vi[5] = 0x03e52239; vi[6] = 0x20d; vi[7] = 0xc15; vi[8] = 0x0c150c15;
    vi[9] = 0x006c02ec; vi[10] = 0x002501ff; vi[11] = 0x000e0204;
    vi[12] = 0x200; vi[13] = 0x400; vi[0] = 0x320e;
    sync_cpu();
    return true;
}

static bool wait_line(unsigned line)
{
    uint32_t start = TICKS_READ();
    for (unsigned i = 0; i < 1048576; ++i) {
        if ((vi[4] & 0x3fe) == line) return true;
        if ((uint32_t)(TICKS_READ() - start) >= TICKS_FROM_MS(40)) break;
    }
    return false;
}

/* Bracket the VI_CURRENT transition before the sampler warms and acquires
 * its independent RI BANK edge. Count runs at half CPU rate (VR4300
 * User's Manual §6.3.3). Poll both lines in the same loop so even a
 * late first observation of the preceding line brackets the edge. */
static bool wait_beam(unsigned line, struct contention_phase *phase)
{
    const uint32_t start = TICKS_READ();
    uint32_t previous = start;
    bool armed = false;
    for (unsigned i = 0; i < 1048576; ++i) {
        const uint32_t before = TICKS_READ();
        const uint32_t current = vi[4];
        const uint32_t after = TICKS_READ();
        if (armed && (current & 0x3fe) == line) {
            phase->beam_lo = previous;
            phase->beam_hi = after;
            phase->beam_before = current;
            return true;
        }
        if ((current & 0x3fe) == line - 2) armed = true;
        previous = before;
        if (after - start >= TICKS_FROM_MS(40)) break;
    }
    return false;
}

/* The profile specifies which devices to start together. Keep the overlap
 * witnesses with the elapsed load time. An apparently fast CPU run can simply
 * mean that a competing transfer ended too early. */
static unsigned sample(const struct profile *p, unsigned active, unsigned delay,
                       unsigned line, bool matched_offers, struct contention_sample *s,
                       struct contention_phase *phase, unsigned bank)
{
    /* The short SI worker takes a beam target in start and the expected
     * enabled BANK bits in edge_fail. It returns the offer stamp in
     * start, the sampled RI word in lock, and the status in edge_fail. */
    *s = (struct contention_sample){.data = (uintptr_t)uncached(ring), .delay = delay,
        .lock = p->anchored || matched_offers, .slot = {{0, 0, 0xa410000c, 0x160},
        {0, 0, 0xa450000c, 0x40000000u}, {0, 0, 0xa4040018, 1}},
        .start = p->long_window && matched_offers ? line + MIX_WARM_HALF_LINES : 0,
        .edge_fail = bank};
    /* Match untimed buffer writes in both arms as well as the measured body. */
    volatile uint32_t *fb = uncached(pixels);
    fb[0] = ~FILL; fb[pixel_words - 1] = ~FILL;
    s->dp_base = phys(commands);
    if (active & DP) { s->slot[0].trigger = 0xa4100004; s->slot[0].value = phys(commands) + command_bytes; }
    if (active & AI || (matched_offers && p->treatment == AI))
        ai[0] = phys(audio);
    if (active & AI) { s->slot[1].trigger = 0xa4500004; s->slot[1].value = audio_bytes; }
    unsigned extra = (p->background | p->treatment) & (SP | PI | SI);
    if (extra == SP) {
        dmem[0] = ~TAG; dmem[1023] = ~TAG;
        sp[0] = 0; sp[1] = phys(sp_source);

        if (active & SP) { s->slot[2].trigger = 0xa4040008; s->slot[2].value = 0x1ffff; }
    } else if (extra == PI) {
        volatile uint32_t *ram = uncached(pi_target);
        ram[0] = ~rom_words[0]; ram[PI_BYTES / 4 - 1] = ~rom_words[1];
        pi[0] = phys(pi_target); pi[1] = 0x10000000;
        s->slot[2].busy_address = 0xa4600010;
        if (active & PI) { s->slot[2].trigger = 0xa460000c; s->slot[2].value = PI_BYTES - 1; }
    } else if (extra == SI) {
        volatile uint32_t *ram = uncached(si_target);

        for (unsigned i = 0; i < 16; ++i) ram[i] = ~pif_words[i];
        si[0] = phys(si_target); s->slot[2].busy_address = 0xa4800018; s->slot[2].mask = 3;
        if (active & SI) { s->slot[2].trigger = 0xa4800004; s->slot[2].value = 0x1fc007c0; }
    }
    sync_cpu();
    if (!(phase ? wait_beam(line, phase) : (wait_line(line - 2) && wait_line(line))))
        return 1;
    const unsigned before_line = phase ? phase->beam_before & 0x3fe : vi[4] & 0x3fe;
    slot_extra = extra;
    mix_launched = 0;
    in_kernel = true;

    if (matched_offers)
        ((void (*)(struct contention_sample *))ACCU_SCRATCH(contention_matched_code))(s);
    else if (p->long_window)
        accu_contention_load_long(s);
    else
        accu_contention_load(s);
    inflight = launched_units();
    in_kernel = false;
    const unsigned beam_after = vi[4];
    const unsigned after_line = beam_after & 0x3fe;
    if (phase) phase->beam_after = beam_after;

    if (s->edge_fail) return 1u << 6;
    unsigned failed = 0, units[3] = {DP, AI, extra};
    for (unsigned i = 0; i < 3; ++i) {
        bool pre = (s->pre[i] & s->slot[i].mask) != 0;
        bool post = (s->post[i] & s->slot[i].mask) != 0;
        bool expected = units[i] && (active & units[i]);
        bool overlap = units[i] == SI ? pre && !post : pre && post;
        if (expected ? !overlap : (pre || post)) failed |= 1u << (i + 1);
    }

    if (before_line < 38 || after_line > 508 || after_line < before_line ||
        vi[0] != 0x320e || vi[1] != phys(scanout) || vi[9] != 0x006c02ec)
        failed |= 1u << 4;
    if (s->final != s->data || !s->elapsed || s->elapsed > TICKS_FROM_MS(10)) failed |= 1u << 5;
    for (unsigned unit = 1; unit <= SI; unit <<= 1) {
        if (!(active & unit)) continue;
        if (!drain(unit)) return failed | (1u << 7);
        acknowledge(unit); inflight &= ~unit;
    }

    if ((active & DP) && (fb[0] != FILL || fb[pixel_words - 1] != FILL)) failed |= 1u << 8;
    if ((active & SP) && (dmem[0] != TAG || dmem[1023] != TAG)) failed |= 1u << 9;
    if (active & PI) {
        volatile const uint32_t *ram = uncached(pi_target);
        if (ram[0] != rom_words[0] || ram[PI_BYTES / 4 - 1] != rom_words[1]) failed |= 1u << 9;
    }
    if (active & SI) {
        volatile const uint32_t *ram = uncached(si_target);
        for (unsigned i = 0; i < 16; ++i) if (ram[i] != pif_words[i]) failed |= 1u << 9;
    }
    return failed;
}

static void remember(unsigned index, const struct accu_result *r)
{
    if (!batch) return;
    for (unsigned i = 0; i < 9; ++i) cohorts[index].metrics[i] = *r;
    cohorts[index].valid = true;
}

static void vi_ai_capture(struct accu_result *r)
{
    (void)r;
    const size_t bytes = offsetof(struct vi_ai_packet, visit) +
                         vi_ai_trace->visits * sizeof vi_ai_trace->visit[0];
    accu_probe_capture(VI_AI_SCOPE_ID, vi_ai_trace, bytes);
}

static void vi_ai_begin(void)
{
    static struct vi_ai_packet layout ACCU_TRACE_LAYOUT;
    vi_ai_trace = accu_trace_work(&layout, sizeof layout);
    vi_ai_trace->magic = 0x56415031; /* VAP1 */
    vi_ai_trace->version = 1;
    vi_ai_trace->refresh = *(volatile const uint32_t *)0xa4700010;
    vi_ai_trace->ring_address = phys(ring);
    vi_ai_trace->audio_address = phys(audio);
    vi_ai_trace->scanout_address = phys(scanout);
    accu_after_cleanup(vi_ai_capture);
}

/* Keep the full diagnostic schedules observable. Their coordinate grids
 * and phase populations differ from the calibrated Default cohorts. */
static void report_metric(struct accu_result *r, unsigned index, unsigned metric, uint32_t value)
{
    static const int16_t bounds[COHORTS][2] = {
        [0] = {570, 760}, [1] = {-32, 96}, [2] = {-72, 64}, [3] = {-245, -70},
        [PROFILE_COUNT] = {-120, 110},
        [PROFILE_COUNT + 2] = {-55, 55}, [PROFILE_COUNT + 3] = {-260, -70},
    };
    const bool calibrated = get_tv_type() == TV_NTSC && get_memory_size() == 0x800000;
    if (calibrated && index == VI_AI_PROFILE && metric < 4) {
        /* Both absolute arms include the longer line-crossing coordinate.
         * Grade their extrema so every retained load train is bounded,
         * without using the observed beam phase as a sharp classifier. */
        accu_exact(r, 0, 0);
        accu_timing_check(r, (int32_t)value, VI_AI_SPAN_MIN, VI_AI_SPAN_MAX);
    } else if (calibrated && index != SHORT_SI_PROFILE && (metric == 4 || metric == 5) &&
               (index < 4 || index >= PROFILE_COUNT)) {
        accu_exact(r, 0, 0);
        accu_timing_check(r, (int32_t)value, bounds[index][0], bounds[index][1]);
    } else {
        /* The short SI gate matches a scanline and BANK parity. The
         * relative refresh age can still differ across the long trains.
         * Every visit must pass its overlap and payload checks. */
        accu_observe(r, value);
    }
}

/* A profile selects which devices compete with the CPU load train in
 * each arm. Run both arm orders at each launch coordinate. The six main
 * rows report the shortest and longest control, treatment and paired
 * difference in Count ticks. The VI/AI profile also grades its absolute
 * ranges. A failed device check invalidates the shared batch results. */
static void contention_case(struct accu_result *r, unsigned index, unsigned metric)
{
    const bool short_run = index >= PROFILE_COUNT;
    const unsigned profile = short_run ? index - SHORT_PROFILES : index;
    const struct profile *p = &profiles[profile];
    /* Keep the long CPU load train for SI and match the refresh-relative
     * offers in its short schedule as in the shorter load profiles. */
    const bool matched_offers = p->matched_offers || (short_run && (p->treatment & SI));
    const bool vi_ai = profile == VI_AI_PROFILE;
    const bool capture = vi_ai && metric == 4 && accu_test_argument() == 1;
    const bool short_si = index == SHORT_SI_PROFILE;
    if (batch && cohorts[index].valid) { *r = cohorts[index].metrics[metric]; return; }
    if (capture) vi_ai_begin();
    if (!claim(r, p)) { remember(index, r); return; }
    if (matched_offers) {
        const uint32_t *image = p->long_window ? accu_contention_load_matched_long : accu_contention_load_matched;
        const uint32_t *end = p->long_window ? accu_contention_load_matched_long_end : accu_contention_load_matched_end;
        accu_install_code(ACCU_SCRATCH(contention_matched_code), image, (end - image) * sizeof(uint32_t));
    }
    int32_t lo[3] = {INT32_MAX, INT32_MAX, INT32_MAX}, hi[3] = {INT32_MIN, INT32_MIN, INT32_MIN};

    uint32_t width = 0, phase_lo = UINT32_MAX, phase_hi = 0;
    const unsigned visits = short_run ? SHORT_PHASES : p->phases;
    for (unsigned visit = 0; visit < visits; ++visit) {
        const unsigned n = short_run ? short_phases[index - PROFILE_COUNT][visit] : visit;
        unsigned delay = p->anchored ? n : p->phases == 16 ?
            (n < 8 ? n : ((n - 8) * 293 + 17) % 2048) :
            (n < 64 ? n : ((n - 64) * 73 + 17) % 2048);
        if (p->long_window) delay = n % 8;
        /* The long-window grid crosses 16 scanlines with eight fine delays:
         * 128 distinct coordinates, rather than repeating the same grid. */
        unsigned line = p->long_window ? 80 + 2 * (n / 8) : 80 + 2 * (n * 128 / p->phases);
        for (unsigned order = 0; order < 2; ++order) {
            struct contention_sample s[2];
            for (unsigned a = 0; a < 2; ++a) {
                unsigned arm = a ^ order;
                struct contention_sample *const live = matched_offers
                    ? (struct contention_sample *)ACCU_SCRATCH(contention_matched_live) : &s[arm];
                struct contention_phase phase = {0};
                const unsigned bank = short_si && a ?
                    (s[order].lock >> MIX_RI_BANK_SHIFT) & MIX_RI_ENABLE_BANK_MASK : 0;
                unsigned failed = sample(p, arm ? p->treatment : p->background, delay, line,
                                         matched_offers, live, vi_ai ? &phase : NULL, bank);
                if (matched_offers)
                    s[arm] = *live;
                if (capture) {
                    vi_ai_trace->visit[vi_ai_trace->visits++] = (struct vi_ai_visit){
                        n, order, arm, line, delay, failed, phase,
                        live->edge_lo, live->edge_hi, live->start, live->load_open, live->elapsed,
                        live->pre[1], live->post[1],
                    };
                }
                if (failed) {
                    const uint32_t failure = failed | arm << 12 | n << 16 | order << 24;
                    if (capture) vi_ai_trace->failure = failure;
                    accu_exact(r, failure, 0);
                    remember(index, r); return;
                }
                if (p->anchored) {
                    uint32_t w = s[arm].edge_hi - s[arm].edge_lo;
                    uint32_t l = s[arm].start - s[arm].edge_hi, h = s[arm].start - s[arm].edge_lo;
                    if (w > width) width = w;
                    if (l < phase_lo) phase_lo = l;
                    if (h > phase_hi) phase_hi = h;
                }
            }
            const unsigned offer_age = short_si ? MIX_SI_OFFER_AGE : MIX_OFFER_AGE;
            if (matched_offers &&
                (s[0].start - s[0].edge_hi > s[1].start - s[1].edge_lo ||
                 s[1].start - s[1].edge_hi > s[0].start - s[0].edge_lo ||
                 s[0].start - s[0].edge_hi - offer_age >= 16 ||
                 s[1].start - s[1].edge_hi - offer_age >= 16)) {
                const uint32_t failure = 1u << 6 | n << 16 | order << 24;
                if (capture) vi_ai_trace->failure = failure;
                accu_exact(r, failure, 0);
                remember(index, r);
                return;
            }
            int32_t v[3] = {s[0].elapsed, s[1].elapsed, (int32_t)s[1].elapsed - (int32_t)s[0].elapsed};
            for (unsigned i = 0; i < 3; ++i) { if (v[i] < lo[i]) lo[i] = v[i]; if (v[i] > hi[i]) hi[i] = v[i]; }
        }
    }

    uint32_t values[] = {lo[0], hi[0], lo[1], hi[1], lo[2], hi[2], width, phase_lo, phase_hi};
    if (batch) {
        for (unsigned i = 0; i < 9; ++i) report_metric(&cohorts[index].metrics[i], index, i, values[i]);
        cohorts[index].valid = true;
    }
    report_metric(r, index, metric, values[metric]);
    if (capture && accu_has_timing(r)) {
        for (unsigned i = 0; i < 4; ++i)
            accu_timing_check(r, (int32_t)values[i], VI_AI_SPAN_MIN, VI_AI_SPAN_MAX);
    }
}

#define CORE_PROFILES(X) \
    X(800, 0, "vi-rdp") X(806, 1, "vi-ai") X(812, 2, "vi-rdp-ai") X(818, 3, "vi-rdp-ai-sp")
#define FULL_PROFILES(X) \
    X(824, 4, "vi-rdp-ai-pi") X(830, 5, "vi-rdp-ai-si") \
    X(836, 6, "vi-rdp-ai-lock") X(842, 7, "vi-rdp-ai-sp-lock")
#define SHORT_PROFILES_TABLE(X) \
    X(860, PROFILE_COUNT, "vi-rdp-ai-pi.short") X(866, SHORT_SI_PROFILE, "vi-rdp-ai-si.short") \
    X(872, PROFILE_COUNT + 2, "vi-rdp-ai-lock.short") X(878, PROFILE_COUNT + 3, "vi-rdp-ai-sp-lock.short")
#define FULL_PHASES(X) \
    X(848, 6, "vi-rdp-ai") X(851, 7, "vi-rdp-ai-sp")
#define SHORT_PHASES_TABLE(X) \
    X(884, PROFILE_COUNT + 2, "vi-rdp-ai.short") X(887, PROFILE_COUNT + 3, "vi-rdp-ai-sp.short")
#define DEFINE(id, index, label) \
    static void mix_##id##_0(struct accu_result *r) { contention_case(r, index, 0); } \
    static void mix_##id##_1(struct accu_result *r) { contention_case(r, index, 1); } \
    static void mix_##id##_2(struct accu_result *r) { contention_case(r, index, 2); } \
    static void mix_##id##_3(struct accu_result *r) { contention_case(r, index, 3); } \
    static void mix_##id##_4(struct accu_result *r) { contention_case(r, index, 4); } \
    static void mix_##id##_5(struct accu_result *r) { contention_case(r, index, 5); }
CORE_PROFILES(DEFINE)
FULL_PROFILES(DEFINE)
SHORT_PROFILES_TABLE(DEFINE)
#undef DEFINE
#define DEFINE(id, index, label) \
    static void mix_##id##_6(struct accu_result *r) { contention_case(r, index, 6); } \
    static void mix_##id##_7(struct accu_result *r) { contention_case(r, index, 7); } \
    static void mix_##id##_8(struct accu_result *r) { contention_case(r, index, 8); }
FULL_PHASES(DEFINE)
SHORT_PHASES_TABLE(DEFINE)
#undef DEFINE
#define MIX_OBSERVATION(id, name, run) ACCU_OBSERVATION(id, name, run)
#define MIX_ON_DEMAND(id, name, run) {id, name, run, .observation = true, .on_demand = true}
#define ROWS(row, id, label) \
    row(id, "mix." label ".control.min", mix_##id##_0), \
    row(id+1, "mix." label ".control.max", mix_##id##_1), \
    row(id+2, "mix." label ".test.min", mix_##id##_2), \
    row(id+3, "mix." label ".test.max", mix_##id##_3), \
    row(id+4, "mix." label ".delta.min", mix_##id##_4), \
    row(id+5, "mix." label ".delta.max", mix_##id##_5),
#define PHASE_ROWS(row, id, label) \
    row(id, "mix." label ".edge-width", mix_##id##_6), \
    row(id+1, "mix." label ".phase.min", mix_##id##_7), \
    row(id+2, "mix." label ".phase.max", mix_##id##_8),
#define OBSERVED(id, index, label) ROWS(MIX_OBSERVATION, id, label)
#define ON_DEMAND(id, index, label) ROWS(MIX_ON_DEMAND, id, label)
#define PHASE_OBSERVED(id, index, label) PHASE_ROWS(MIX_OBSERVATION, id, label)
#define PHASE_ON_DEMAND(id, index, label) PHASE_ROWS(MIX_ON_DEMAND, id, label)
const struct accu_test_service service_800 = {
    .order = 11, .batch = accu_contention_batch, .available = accu_contention_workspace_available
};

const struct accu_test_meta accu_meta_800 = {
    .service = &service_800
};

static const struct accu_parameter_range vi_ai_ranges[] = {{1, 1, 1, "Paired VI and AI timing packet"}};
static const struct accu_parameters vi_ai_parameters = {
    .ranges = vi_ai_ranges, .range_count = 1,
};
const struct accu_test_meta accu_meta_810 = {.parameters = &vi_ai_parameters};

ACCU_TEST_TABLE(accu_contention_tests) = {
    {800, "mix." "vi-rdp" ".control.min", mix_800_0, 1, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW, .meta = &accu_meta_800},
    {800 +1, "mix." "vi-rdp" ".control.max", mix_800_1, 1, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {800 +2, "mix." "vi-rdp" ".test.min", mix_800_2, 1, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {800 +3, "mix." "vi-rdp" ".test.max", mix_800_3, 1, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {800 +4, "mix." "vi-rdp" ".delta.min", mix_800_4, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {800 +5, "mix." "vi-rdp" ".delta.max", mix_800_5, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {806, "mix." "vi-ai" ".control.min", mix_806_0, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {806 +1, "mix." "vi-ai" ".control.max", mix_806_1, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {806 +2, "mix." "vi-ai" ".test.min", mix_806_2, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {806 +3, "mix." "vi-ai" ".test.max", mix_806_3, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {VI_AI_SCOPE_ID, "mix." "vi-ai" ".delta.min", mix_806_4, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW, .meta = &accu_meta_810},
    {806 +5, "mix." "vi-ai" ".delta.max", mix_806_5, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {812, "mix." "vi-rdp-ai" ".control.min", mix_812_0, 1, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {812 +1, "mix." "vi-rdp-ai" ".control.max", mix_812_1, 1, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {812 +2, "mix." "vi-rdp-ai" ".test.min", mix_812_2, 1, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {812 +3, "mix." "vi-rdp-ai" ".test.max", mix_812_3, 1, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {812 +4, "mix." "vi-rdp-ai" ".delta.min", mix_812_4, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {812 +5, "mix." "vi-rdp-ai" ".delta.max", mix_812_5, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {818, "mix." "vi-rdp-ai-sp" ".control.min", mix_818_0, 1, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {818 +1, "mix." "vi-rdp-ai-sp" ".control.max", mix_818_1, 1, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {818 +2, "mix." "vi-rdp-ai-sp" ".test.min", mix_818_2, 1, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {818 +3, "mix." "vi-rdp-ai-sp" ".test.max", mix_818_3, 1, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {818 +4, "mix." "vi-rdp-ai-sp" ".delta.min", mix_818_4, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {818 +5, "mix." "vi-rdp-ai-sp" ".delta.max", mix_818_5, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {824, "mix." "vi-rdp-ai-pi" ".control.min", mix_824_0, .observation = 1, .on_demand = 1, .flags = ACCU_TEST_QUIET},
    {824 +1, "mix." "vi-rdp-ai-pi" ".control.max", mix_824_1, .observation = 1, .on_demand = 1, .flags = ACCU_TEST_QUIET},
    {824 +2, "mix." "vi-rdp-ai-pi" ".test.min", mix_824_2, .observation = 1, .on_demand = 1, .flags = ACCU_TEST_QUIET},
    {824 +3, "mix." "vi-rdp-ai-pi" ".test.max", mix_824_3, .observation = 1, .on_demand = 1, .flags = ACCU_TEST_QUIET},
    {824 +4, "mix." "vi-rdp-ai-pi" ".delta.min", mix_824_4, .observation = 1, .on_demand = 1, .flags = ACCU_TEST_QUIET},
    {824 +5, "mix." "vi-rdp-ai-pi" ".delta.max", mix_824_5, .observation = 1, .on_demand = 1, .flags = ACCU_TEST_QUIET},
    {830, "mix." "vi-rdp-ai-si" ".control.min", mix_830_0, .observation = 1, .on_demand = 1, .flags = ACCU_TEST_QUIET},
    {830 +1, "mix." "vi-rdp-ai-si" ".control.max", mix_830_1, .observation = 1, .on_demand = 1, .flags = ACCU_TEST_QUIET},
    {830 +2, "mix." "vi-rdp-ai-si" ".test.min", mix_830_2, .observation = 1, .on_demand = 1, .flags = ACCU_TEST_QUIET},
    {830 +3, "mix." "vi-rdp-ai-si" ".test.max", mix_830_3, .observation = 1, .on_demand = 1, .flags = ACCU_TEST_QUIET},
    {830 +4, "mix." "vi-rdp-ai-si" ".delta.min", mix_830_4, .observation = 1, .on_demand = 1, .flags = ACCU_TEST_QUIET},
    {830 +5, "mix." "vi-rdp-ai-si" ".delta.max", mix_830_5, .observation = 1, .on_demand = 1, .flags = ACCU_TEST_QUIET},
    {836, "mix." "vi-rdp-ai-lock" ".control.min", mix_836_0, .observation = 1, .on_demand = 1, .flags = ACCU_TEST_QUIET},
    {836 +1, "mix." "vi-rdp-ai-lock" ".control.max", mix_836_1, .observation = 1, .on_demand = 1, .flags = ACCU_TEST_QUIET},
    {836 +2, "mix." "vi-rdp-ai-lock" ".test.min", mix_836_2, .observation = 1, .on_demand = 1, .flags = ACCU_TEST_QUIET},
    {836 +3, "mix." "vi-rdp-ai-lock" ".test.max", mix_836_3, .observation = 1, .on_demand = 1, .flags = ACCU_TEST_QUIET},
    {836 +4, "mix." "vi-rdp-ai-lock" ".delta.min", mix_836_4, .observation = 1, .on_demand = 1, .flags = ACCU_TEST_QUIET},
    {836 +5, "mix." "vi-rdp-ai-lock" ".delta.max", mix_836_5, .observation = 1, .on_demand = 1, .flags = ACCU_TEST_QUIET},
    {842, "mix." "vi-rdp-ai-sp-lock" ".control.min", mix_842_0, .observation = 1, .on_demand = 1, .flags = ACCU_TEST_QUIET},
    {842 +1, "mix." "vi-rdp-ai-sp-lock" ".control.max", mix_842_1, .observation = 1, .on_demand = 1, .flags = ACCU_TEST_QUIET},
    {842 +2, "mix." "vi-rdp-ai-sp-lock" ".test.min", mix_842_2, .observation = 1, .on_demand = 1, .flags = ACCU_TEST_QUIET},
    {842 +3, "mix." "vi-rdp-ai-sp-lock" ".test.max", mix_842_3, .observation = 1, .on_demand = 1, .flags = ACCU_TEST_QUIET},
    {842 +4, "mix." "vi-rdp-ai-sp-lock" ".delta.min", mix_842_4, .observation = 1, .on_demand = 1, .flags = ACCU_TEST_QUIET},
    {842 +5, "mix." "vi-rdp-ai-sp-lock" ".delta.max", mix_842_5, .observation = 1, .on_demand = 1, .flags = ACCU_TEST_QUIET},
    {848, "mix." "vi-rdp-ai" ".edge-width", mix_848_6, .observation = 1, .on_demand = 1, .flags = ACCU_TEST_QUIET},
    {848 +1, "mix." "vi-rdp-ai" ".phase.min", mix_848_7, .observation = 1, .on_demand = 1, .flags = ACCU_TEST_QUIET},
    {848 +2, "mix." "vi-rdp-ai" ".phase.max", mix_848_8, .observation = 1, .on_demand = 1, .flags = ACCU_TEST_QUIET},
    {851, "mix." "vi-rdp-ai-sp" ".edge-width", mix_851_6, .observation = 1, .on_demand = 1, .flags = ACCU_TEST_QUIET},
    {851 +1, "mix." "vi-rdp-ai-sp" ".phase.min", mix_851_7, .observation = 1, .on_demand = 1, .flags = ACCU_TEST_QUIET},
    {851 +2, "mix." "vi-rdp-ai-sp" ".phase.max", mix_851_8, .observation = 1, .on_demand = 1, .flags = ACCU_TEST_QUIET},
    {860, "mix." "vi-rdp-ai-pi.short" ".control.min", mix_860_0, 1, .flags = ACCU_TEST_QUIET},
    {860 +1, "mix." "vi-rdp-ai-pi.short" ".control.max", mix_860_1, 1, .flags = ACCU_TEST_QUIET},
    {860 +2, "mix." "vi-rdp-ai-pi.short" ".test.min", mix_860_2, 1, .flags = ACCU_TEST_QUIET},
    {860 +3, "mix." "vi-rdp-ai-pi.short" ".test.max", mix_860_3, 1, .flags = ACCU_TEST_QUIET},
    {860 +4, "mix." "vi-rdp-ai-pi.short" ".delta.min", mix_860_4, .flags = ACCU_TEST_QUIET},
    {860 +5, "mix." "vi-rdp-ai-pi.short" ".delta.max", mix_860_5, .flags = ACCU_TEST_QUIET},
    {866, "mix." "vi-rdp-ai-si.short" ".control.min", mix_866_0, 1, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {866 +1, "mix." "vi-rdp-ai-si.short" ".control.max", mix_866_1, 1, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {866 +2, "mix." "vi-rdp-ai-si.short" ".test.min", mix_866_2, 1, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {866 +3, "mix." "vi-rdp-ai-si.short" ".test.max", mix_866_3, 1, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {866 +4, "mix." "vi-rdp-ai-si.short" ".delta.min", mix_866_4, 1, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {866 +5, "mix." "vi-rdp-ai-si.short" ".delta.max", mix_866_5, 1, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {872, "mix." "vi-rdp-ai-lock.short" ".control.min", mix_872_0, 1, .flags = ACCU_TEST_QUIET},
    {872 +1, "mix." "vi-rdp-ai-lock.short" ".control.max", mix_872_1, 1, .flags = ACCU_TEST_QUIET},
    {872 +2, "mix." "vi-rdp-ai-lock.short" ".test.min", mix_872_2, 1, .flags = ACCU_TEST_QUIET},
    {872 +3, "mix." "vi-rdp-ai-lock.short" ".test.max", mix_872_3, 1, .flags = ACCU_TEST_QUIET},
    {872 +4, "mix." "vi-rdp-ai-lock.short" ".delta.min", mix_872_4, .flags = ACCU_TEST_QUIET},
    {872 +5, "mix." "vi-rdp-ai-lock.short" ".delta.max", mix_872_5, .flags = ACCU_TEST_QUIET},
    {878, "mix." "vi-rdp-ai-sp-lock.short" ".control.min", mix_878_0, 1, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {878 +1, "mix." "vi-rdp-ai-sp-lock.short" ".control.max", mix_878_1, 1, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {878 +2, "mix." "vi-rdp-ai-sp-lock.short" ".test.min", mix_878_2, 1, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {878 +3, "mix." "vi-rdp-ai-sp-lock.short" ".test.max", mix_878_3, 1, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {878 +4, "mix." "vi-rdp-ai-sp-lock.short" ".delta.min", mix_878_4, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {878 +5, "mix." "vi-rdp-ai-sp-lock.short" ".delta.max", mix_878_5, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {884, "mix." "vi-rdp-ai.short" ".edge-width", mix_884_6, 1, .flags = ACCU_TEST_QUIET},
    {884 +1, "mix." "vi-rdp-ai.short" ".phase.min", mix_884_7, 1, .flags = ACCU_TEST_QUIET},
    {884 +2, "mix." "vi-rdp-ai.short" ".phase.max", mix_884_8, 1, .flags = ACCU_TEST_QUIET},
    {887, "mix." "vi-rdp-ai-sp.short" ".edge-width", mix_887_6, 1, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {887 +1, "mix." "vi-rdp-ai-sp.short" ".phase.min", mix_887_7, 1, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {887 +2, "mix." "vi-rdp-ai-sp.short" ".phase.max", mix_887_8, 1, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {0},
};
