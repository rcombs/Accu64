#include "test_policy.h"
#define PROBE_ID ACCU_PI_SERIAL
#define PROBE_WORKSPACE pi_serial
#define FIXTURE_BUFFER(name) ACCU_PROBE_BUFFER(name)
#define FIXTURE_CLEAR(name) ACCU_PROBE_CLEAR_BUFFERS(name)

#include "probe_devices.h"
#include "ai/ai_setup.h"
#include "probe_capture.h"
#include "probe_timing.h"
#include "rdram_fixtures.h"
#include "scratch_code.h"
#include "pi_serial_observer_layout.h"
#include "fault.h"

#include <rdk.h>

enum {
    MAGIC = 0x50495331, REPEATS = 3, ALIGNMENTS = 3, VIDEO_MODES = 2, OBSERVERS = 2,
    BLOCKS = 3, MAX_BYTES = 4096, ASSET_BYTES = 16384, PAGE_BYTES = 512,
    DEST_WORDS = MAX_BYTES / 2, GUARD_WORDS = 256, SENTINEL = 0x2d7e,
    LINE = 192, FIRST = 24000, STEP = 120000, ISSUE_PHASE_DELAY = 24, LIMIT = 100000,
    WIDTH = 320, HEIGHT = 240, VI_REGS = 14,
    VI_CONTROL = 0x13016, VI_VISIBLE = 0x006c02ec,
    VI_BLANK_VERTICAL = 0x03ff0000, VI_VISIBLE_VERTICAL = 0x002501ff,
    DMA_BUSY = 1, IO_BUSY = 2, PI_ERROR = 4, PI_IRQ = 8, PI_ACK = 2,
    MI_PI = 0x10, CAUSE_IP2 = 0x400,
    BAD_SETUP = 1, BAD_BEAM = 2, BAD_ISSUE = 4, BAD_IRQ = 8,
    BAD_DELIVERY = 16, BAD_DATA = 32, BAD_LATE_IRQ = 64, BAD_RAW_TIMING = 128,
};
enum pi_serial_profile {
    PI_SERIAL_DEFAULT, PI_SERIAL_PHASE, PI_SERIAL_AUDIO, PI_SERIAL_CAUSE,
    PI_SERIAL_LENGTHS, PI_SERIAL_DELIVERY, PI_SERIAL_DELIVERY_REFRESH, PI_SERIAL_DELIVERY_REFRESH_REVERSE,
    PI_SERIAL_PREFIX_LADDER, PI_SERIAL_PREFIX_LADDER_REVERSE,
};
static enum pi_serial_profile accu_pi_serial_profile;

enum { REG_DRAM, REG_CART, REG_RD_LEN, REG_WR_LEN, REG_STATUS, DOM1_LAT, DOM1_PWD, DOM1_PGS, DOM1_RLS };
enum { RAW_THEN_ENABLE, DELIVERY_ENABLED };

static const uint32_t domain[] = {0x40, 0x12, 0x07, 0x03};
/* Domain 1 page-aligned, a halfword into a page, then halfway through a page. */
static const uint32_t offsets[ALIGNMENTS] = {0, 2, PAGE_BYTES / 2};
static const uint32_t lengths[BLOCKS] = {4096, 4096, 2528};
static volatile uint32_t *const vi = (void *)0xa4400000u;
static volatile uint32_t *const pi = (void *)0xa4600000u;
static volatile uint32_t *const mi_mask = (void *)0xa430000cu;
static volatile const uint32_t *const mi = (void *)0xa4300008u;
static volatile uint32_t *const ai = (void *)0xa4500000u;
static volatile const uint32_t *const sp_status = (void *)0xa4040010u;
static volatile const uint32_t *const dp_status = (void *)0xa410000cu;
static volatile const uint32_t *const si_status = (void *)0xa4800018u;

static _Alignas(512) uint16_t destination[DEST_WORDS + 2 * GUARD_WORDS] FIXTURE_BUFFER(PROBE_WORKSPACE);
static _Alignas(128) uint16_t scanout[WIDTH * HEIGHT] FIXTURE_BUFFER(PROBE_WORKSPACE);

struct bracket { uint32_t lo, hi; };
struct serial_observation {
    uint32_t beam;
    struct bracket issue;
    uint32_t busy;
    struct bracket irq;
    uint32_t mi, status, cause;
};
_Static_assert(sizeof(struct serial_observation) == PI_SERIAL_OBS_RECORD_BYTES &&
               offsetof(struct serial_observation, beam) == PI_SERIAL_OBS_BEAM &&
               offsetof(struct serial_observation, issue) == PI_SERIAL_OBS_ISSUE &&
               offsetof(struct serial_observation, busy) == PI_SERIAL_OBS_BUSY &&
               offsetof(struct serial_observation, irq) == PI_SERIAL_OBS_IRQ &&
               offsetof(struct serial_observation, mi) == PI_SERIAL_OBS_MI &&
               offsetof(struct serial_observation, status) == PI_SERIAL_OBS_STATUS &&
               offsetof(struct serial_observation, cause) == PI_SERIAL_OBS_CAUSE &&
               PI_SERIAL_OBSERVER_BYTES <= ACCU_pi_grant_code_BYTES &&
               PI_SERIAL_OBS_RECORD_BYTES <= ACCU_pi_grant_live_BYTES, "PI serial observer layout");
ACCU_SCRATCH_BEFORE(pi_grant_code, pi_grant_live);
extern const uint32_t accu_pi_serial_observer[PI_SERIAL_OBSERVER_BYTES / 4];
struct transfer {
    uint32_t failed, bytes, cart, beam, target;
    struct bracket issue, raw;
    uint32_t unmask_request, callback, posted, receive, callbacks;
    uint32_t start_status, start_mi, busy_status, raw_status, raw_mi, raw_cause;
    uint32_t callback_status, callback_mi, finish_status, finish_mi, finish_cause;
    uint32_t terminal_dram, terminal_cart, mismatches, guard_errors, data_hash;
};
struct trial {
    uint32_t failed, video, alignment, observer, setup_beam, launch_beam;
    uint32_t timing[4], sp, ai_len, ai_status, dp, si;
    struct transfer blocks[BLOCKS];
};
struct pi_serial_report {
    uint32_t magic, version, ready, failed, tv, completed, unexpected, source, source_base, dest, scanout;
    uint32_t launch_line, first, step, vi[VI_REGS];
    struct trial trials[REPEATS][VIDEO_MODES][ALIGNMENTS][OBSERVERS];
};
#define report (*(struct pi_serial_report *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof report <= ACCU_probe_packet_BYTES, "Probe packet scratch capacity");

_Static_assert(sizeof(struct transfer) == 120, "Transfer wire layout");
_Static_assert(sizeof(struct trial) == 420, "Trial wire layout");
_Static_assert(sizeof report == 15232, "Report wire layout");

static uint32_t masked_sr;
static uint32_t epoch;
static volatile struct transfer *volatile active;
static volatile uint32_t unexpected;
static struct {
    uint32_t mask, domain[4], ai_rate, ai_control, dram, cart, ai_bits;
    uint32_t vector[2];
    bool registered, vector_installed, ai_owned;
} saved;

static uint32_t cpu_status(void)
{
    uint32_t value;
    __asm__ volatile("mfc0 %0,$12" : "=r"(value));
    return value;
}

static uint32_t cpu_cause(void)
{
    uint32_t value;
    __asm__ volatile("mfc0 %0,$13" : "=r"(value));
    return value;
}

static void set_cpu_status(uint32_t value)
{
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(value) : "memory");
}

static void sync_bus(void)
{
    __asm__ volatile("sync" ::: "memory");
}

static uint32_t elapsed(void)
{
    return TICKS_READ() - epoch;
}

static void on_pi(void)
{
    const uint32_t entry = elapsed();
    volatile struct transfer *const block = active;
    if (!block) {
        ++unexpected;
        return;
    }
    ++block->callbacks;

    if (block->callbacks == 1) {
        /* The SDK has acknowledged PI before calling this callback. */
        block->callback = entry;
        block->callback_status = pi[REG_STATUS];
        block->callback_mi = *mi;
        block->posted = elapsed();
    }
}

static void enable_delivery(struct transfer *block)
{
    /* Timestamp the request immediately before Status. The first callback
     * may run before this enable instruction sequence has returned. */
    block->unmask_request = elapsed();
    set_cpu_status(masked_sr | 1);
}

static bool wait_line(unsigned target)
{
    const uint32_t begin = TICKS_READ();
    do {
        if ((vi[4] & 0x3fe) == target)
            return true;
    } while (TICKS_READ() - begin < TICKS_FROM_MS(40));
    return false;
}

static bool wait_pi_idle(void)
{
    const uint32_t begin = TICKS_READ();
    do {
        if (!(pi[REG_STATUS] & (DMA_BUSY | IO_BUSY)))
            return true;
    } while (TICKS_READ() - begin < TICKS_FROM_MS(25));
    return false;
}

static bool quiet_ai(void)
{
    if (ai[1] || (ai[3] & 0x80000000u))
        return false;
    /* Drain an inherited disabled zero-length descriptor if present. */
    if (ai[3] & 0x40000000u) {
        ai[4] = 0x5f0;
        ai[2] = 1;
        const uint32_t begin = TICKS_READ();
        while ((ai[3] & 0xc0000000u) && TICKS_READ() - begin < TICKS_FROM_MS(10)) {}
    }
    ai[2] = 0;
    sync_bus();
    return !ai[1] && !(ai[3] & 0xc0000000u);
}

static void phase_write_vector(uint32_t head, uint32_t slot);

static bool finish_owned_audio(void)
{
    if (!saved.ai_owned)
        return true;
    const uint32_t begin = TICKS_READ();
    do {
        if (!ai[1] && !(ai[3] & 0xc0000000u)) {
            ai[2] = 0;
            ai[3] = 0;
            sync_bus();
            saved.ai_owned = false;
            return !(*mi & 4);
        }
    } while (TICKS_READ() - begin < TICKS_FROM_MS(30));
    return false;
}


static void restore(void)
{
    set_cpu_status(masked_sr);
    active = NULL;
    if (saved.vector_installed) {
        phase_write_vector(saved.vector[0], saved.vector[1]);
        saved.vector_installed = false;
    }
    if (saved.registered) {
        unregister_PI_handler(on_pi);
        saved.registered = false;

        if (!wait_pi_idle())
            pi[REG_STATUS] = 1; /* Abort only this fixture's DMA on timeout. */
        pi[REG_STATUS] = PI_ACK;
        pi[REG_DRAM] = saved.dram;
        pi[REG_CART] = saved.cart;
    }
    for (unsigned i = 0; i < 4; ++i)
        pi[DOM1_LAT + i] = saved.domain[i];
    (void)finish_owned_audio();
    if (accu_pi_serial_profile == PI_SERIAL_AUDIO || accu_pi_serial_profile == PI_SERIAL_CAUSE)
        ai[5] = saved.ai_bits;
    ai[4] = saved.ai_rate;
    ai[2] = saved.ai_control;
    accu_probe_restore_video();

    uint32_t mask = 0;
    for (unsigned i = 0; i < 6; ++i)
        mask |= (saved.mask & (1u << i) ? 2u : 1u) << (2 * i);
    *mi_mask = mask;
    sync_bus();
}

static bool configure_video(uint32_t *snapshot)
{
    const uint32_t mode[VI_REGS] = {
        VI_CONTROL, PhysicalAddr(scanout), WIDTH, 1023, 0, 0x03e52239,
        525, 3093, 0x0c150c15, 0, 0x03ff0000, 0x000e0204, 512, 1024,
    };
    if ((vi[0] & 3) && vi[9] && !wait_line(2))
        return false;
    vi[0] = 0;

    for (unsigned i = 1; i < VI_REGS; ++i)
        if (i != 4)
            vi[i] = mode[i];
    vi[0] = VI_CONTROL;
    sync_bus();
    if (!wait_line(2) || !wait_line(0))
        return false;
    vi[10] = 0x002501ff;
    sync_bus();

    for (unsigned i = 0; i < VI_REGS; ++i)
        snapshot[i] = vi[i];
    return true;
}

extern bool accu_pi_line_epoch(unsigned line, uint32_t limit, uint32_t *stamp);

static bool settle_video(struct trial *t)
{
    if (!wait_line(522))
        return false;
    t->setup_beam = vi[4];
    vi[9] = 0;
    vi[10] = VI_BLANK_VERTICAL;
    sync_bus();
    if (!wait_line(0) || !wait_line(522))
        return false;
    vi[10] = VI_VISIBLE_VERTICAL;
    vi[9] = t->video ? VI_VISIBLE : 0;
    sync_bus();

    if (!wait_line(LINE - 2) || !accu_pi_line_epoch(LINE, TICKS_FROM_MS(40), &epoch))
        return false;
    /* The final VI sample and epoch precede any cached store or return.
     * A wait_line() caller can reload an evicted return address before a
     * subsequent Count read, shifting every DMA relative to scanout. */
    t->launch_beam = vi[4];
    return (t->launch_beam & 0x3fe) == LINE && vi[9] == (t->video ? VI_VISIBLE : 0);
}

static void verify_buffer(struct transfer *block, const uint16_t *buffer)
{
    const unsigned source_word = (block->cart - report.source) / 2;
    uint32_t hash = 2166136261u;
    for (unsigned i = 0; i < block->bytes / 2; ++i) {
        const unsigned at = source_word + i;
        const uint16_t expected = at * 0x9e37u ^ (at >> 3) ^ 0x4567u;
        const uint16_t observed = buffer[GUARD_WORDS + i];
        block->mismatches += expected != observed;
        hash = (hash ^ observed) * 16777619u;
    }
    block->data_hash = hash;

    for (unsigned i = 0; i < GUARD_WORDS; ++i)
        block->guard_errors += buffer[i] != SENTINEL;
    for (unsigned i = GUARD_WORDS + block->bytes / 2; i < sizeof destination / sizeof *destination; ++i)
        block->guard_errors += buffer[i] != SENTINEL;
    if (block->mismatches || block->guard_errors)
        block->failed |= BAD_DATA;
}

static void verify_data(struct transfer *block)
{
    verify_buffer(block, destination);
}

static void prepare_buffer(uint16_t *buffer)
{
    for (unsigned i = 0; i < sizeof destination / sizeof *destination; ++i)
        buffer[i] = SENTINEL;
    data_cache_hit_writeback_invalidate(buffer, sizeof destination);
}

extern uint32_t accu_pi_raw_irq(const volatile uint32_t *pending_reg, uint32_t last_clear,
                                uint32_t last_count, struct bracket *stamp);

static void watch_raw(struct transfer *block)
{
    const uint32_t start = epoch;
    const uint32_t issue = start + block->issue.lo;
    struct bracket stamp;
    const uint32_t pending = accu_pi_raw_irq(mi, issue, issue + LIMIT - 1, &stamp);
    if (!pending) {
        block->failed |= BAD_IRQ;
        return;
    }
    block->raw = (struct bracket){stamp.lo - start, stamp.hi - start};
    block->raw_mi = pending;
    block->raw_status = pi[REG_STATUS];
    block->raw_cause = cpu_cause();

    if ((block->raw_status & 15) != PI_IRQ)
        block->failed |= BAD_IRQ;
}

static bool transfer(struct transfer *block, bool gated)
{
    if (!wait_pi_idle())
        goto bad_setup;
    block->start_status = pi[REG_STATUS];
    block->start_mi = *mi;
    if ((block->start_status & 15) || (block->start_mi & MI_PI))
        goto bad_setup;
    pi[REG_DRAM] = report.dest;
    pi[REG_CART] = block->cart;
    sync_bus();
    active = block;

    if (!gated)
        enable_delivery(block);

    struct serial_observation *const live = (void *)ACCU_SCRATCH(pi_grant_live);
    *live = (struct serial_observation){0};
    typedef bool (*observe)(uint32_t, uint32_t, struct serial_observation *, uint32_t);
    const observe sample = (observe)ACCU_SCRATCH(pi_grant_code);
    const uint32_t start = epoch;
    if (!sample(start + block->target + ISSUE_PHASE_DELAY, block->bytes - 1, live, gated ? LIMIT : 0)) {
        set_cpu_status(masked_sr);
        active = NULL;
        block->failed |= BAD_ISSUE;
        return false;
    }
    block->beam = live->beam;
    block->issue = (struct bracket){live->issue.lo - start, live->issue.hi - start};
    block->busy_status = live->busy;

    if ((block->busy_status & 15) != DMA_BUSY || block->issue.hi > block->target + 256)
        block->failed |= BAD_ISSUE;

    if (gated) {
        if (live->mi & MI_PI)
            block->raw = (struct bracket){live->irq.lo - start, live->irq.hi - start};
        block->raw_mi = live->mi;
        block->raw_status = live->status;
        block->raw_cause = live->cause;
        if ((block->raw_status & 15) != PI_IRQ)
            block->failed |= BAD_IRQ;
        enable_delivery(block);
    }

    const volatile struct transfer *const token = block;
    do {
        if (token->posted) {
            block->receive = elapsed();
            break;
        }
    } while (elapsed() - block->issue.lo < LIMIT);
    set_cpu_status(masked_sr);
    active = NULL;
    block->finish_status = pi[REG_STATUS];
    block->finish_mi = *mi;
    block->finish_cause = cpu_cause();
    block->terminal_dram = pi[REG_DRAM];
    block->terminal_cart = pi[REG_CART];

    if (!block->receive || block->callbacks != 1 || (block->callback_status & 15) ||
        (block->callback_mi & MI_PI) || (block->finish_status & 15) ||
        (block->finish_mi & MI_PI) || (block->finish_cause & CAUSE_IP2))
        block->failed |= BAD_DELIVERY;
    if (!block->receive || (block->finish_status & (DMA_BUSY | IO_BUSY)))
        return false;
    verify_data(block);
    return true;

bad_setup:
    block->failed |= BAD_SETUP;
    return false;
}

static bool measure(struct trial *t, unsigned visible, unsigned align, unsigned observer)
{
    t->video = visible;
    t->alignment = offsets[align];
    t->observer = observer;
    for (unsigned i = 0; i < 4; ++i)
        t->timing[i] = pi[DOM1_LAT + i];
    t->sp = *sp_status;
    t->ai_len = ai[1];
    t->ai_status = ai[3];
    t->dp = *dp_status;
    t->si = *si_status;

    if ((t->sp & 0xd) != 1 || t->ai_len || (t->ai_status & 0xc0000000u) ||
        (t->dp & 0x742) || (t->si & 3) || *mi_mask != MI_PI ||
        memcmp(t->timing, domain, sizeof domain)) {
        t->failed = BAD_SETUP;
        return false;
    }
    prepare_buffer(destination);
    if (!settle_video(t)) {
        t->failed = BAD_BEAM;
        return false;
    }

    uint32_t cart = report.source_base + offsets[align];
    for (unsigned i = 0; i < BLOCKS; ++i) {
        struct transfer *block = &t->blocks[i];
        if (i)
            prepare_buffer(destination);
        block->bytes = lengths[i];
        block->cart = cart;
        block->target = FIRST + i * STEP;
        const bool complete = transfer(block, observer == RAW_THEN_ENABLE);
        t->failed |= block->failed;

        if (!complete)
            return false;
        cart += block->bytes;
    }
    return true;
}

#include "pi_serial_phase.inc"
#include "pi_serial_audio.inc"
#include "pi_serial_cause.inc"
#include "pi_serial_lengths.inc"

/* Check the contents across transfer boundaries. Seeing PI idle after the final
 * command does not prove every earlier command copied its own payload. */
static uint32_t serial_payload(void)
{
    static uint32_t source;
    if (!source) {
        if (dfs_init(DFS_DEFAULT_LOCATION) == DFS_ESUCCESS && dfs_rom_size("/payload.bin") == ASSET_BYTES)
            source = dfs_rom_addr("/payload.bin") & 0x1fffffffu;
        /* The filesystem lookup used our idle PI. Leave its DMA IRQ clear
         * before starting the independently observed transfers. */
        if (wait_pi_idle() && pi[REG_STATUS] & PI_IRQ) {
            pi[REG_STATUS] = PI_ACK;
            sync_bus();
        }
    }
    return source;
}

#include "pi_delivery_train.inc"

static void run(void)
{
    if (!wait_pi_idle() || (pi[REG_STATUS] & (PI_ERROR | PI_IRQ)) || (*mi & MI_PI)) {
        report.failed = BAD_SETUP;
        return;
    }
    const uint32_t source = serial_payload();
    report.source = source;
    if (!source || (source & 1) || (pi[REG_STATUS] & (DMA_BUSY | IO_BUSY | PI_ERROR | PI_IRQ)) || (*mi & MI_PI)) {
        report.failed = BAD_SETUP;
        return;
    }
    report.source_base = (report.source + PAGE_BYTES - 1) & ~(PAGE_BYTES - 1);
    report.dest = PhysicalAddr(destination + GUARD_WORDS);
    report.scanout = PhysicalAddr(scanout);

    for (unsigned i = 0; i < WIDTH * HEIGHT; ++i)
        scanout[i] = (i / WIDTH & 16) ? 0x5295 : 0x318d;
    data_cache_hit_writeback(scanout, sizeof scanout);

    const uint32_t saved_sr = cpu_status();
    masked_sr = (saved_sr & ~0xff01u) | CAUSE_IP2;
    set_cpu_status(masked_sr);
    saved.mask = *mi_mask;
    saved.ai_rate = ai[4];
    saved.ai_control = ai[2];
    if (accu_pi_serial_profile == PI_SERIAL_AUDIO || accu_pi_serial_profile == PI_SERIAL_CAUSE)
        saved.ai_bits = ai[5];
    saved.dram = pi[REG_DRAM];
    saved.cart = pi[REG_CART];

    for (unsigned i = 0; i < 4; ++i)
        saved.domain[i] = pi[DOM1_LAT + i];
    accu_probe_save_video();
    accu_on_cleanup(restore);
    if (!quiet_ai()) {
        report.failed = BAD_SETUP;
        return;
    }

    *mi_mask = 0x555;
    pi[REG_STATUS] = PI_ACK;
    for (unsigned i = 0; i < 4; ++i)
        pi[DOM1_LAT + i] = domain[i];
    register_PI_handler(on_pi);
    saved.registered = true;
    set_PI_interrupt(1);
    sync_bus();
    if (!configure_video(report.vi)) {
        report.failed |= BAD_BEAM;
    } else if (accu_pi_serial_profile == PI_SERIAL_LENGTHS) {
        run_grant();
    } else if (accu_pi_serial_profile == PI_SERIAL_CAUSE) {
        run_cause();
    } else if (accu_pi_serial_profile == PI_SERIAL_AUDIO) {
        run_audio();
    } else if (accu_pi_serial_profile == PI_SERIAL_PHASE) {
        run_phase();
    } else {
        bool complete = true;

        for (unsigned n = 0; n < REPEATS && complete; ++n)
            for (unsigned a = 0; a < ALIGNMENTS && complete; ++a)
                for (unsigned v = 0; v < VIDEO_MODES && complete; ++v)
                    for (unsigned m = 0; m < OBSERVERS && complete; ++m) {
                        const unsigned align = n & 1 ? ALIGNMENTS - 1 - a : a;
                        const unsigned visible = v ^ ((n + a) & 1);
                        const unsigned observer = m ^ (n & 1);
                        struct trial *t = &report.trials[n][visible][align][observer];
                        complete = measure(t, visible, align, observer);
                        report.failed |= t->failed;
                        report.completed += complete;
                    }
    }

    set_cpu_status(masked_sr | 1);
    const uint32_t wait = TICKS_READ();
    while (TICKS_READ() - wait < TICKS_FROM_MS(2)) {}
    set_cpu_status(masked_sr);
    report.unexpected = unexpected;
    if (unexpected || (*mi & MI_PI))
        report.failed |= BAD_LATE_IRQ;
    const unsigned expected = accu_pi_serial_profile == PI_SERIAL_LENGTHS ? GRANT_ROWS :
        accu_pi_serial_profile == PI_SERIAL_CAUSE ? CAUSE_CASES :
        accu_pi_serial_profile == PI_SERIAL_AUDIO ? AUDIO_CASES :
        accu_pi_serial_profile == PI_SERIAL_PHASE ? PHASE_CASES : REPEATS * VIDEO_MODES * ALIGNMENTS * OBSERVERS;

    if (report.completed != expected)
        report.failed |= BAD_SETUP;
}

__attribute__((cold, noinline, section(".text.accu64.after_timing.score_raw_timing")))
static void score_raw_timing(void)
{
    /* The direct SC64 layout holdout brackets the blank aligned first block
     * at 36,454–36,497 Count, with the same issue phase and data guards. */
    static const struct bracket bounds[VIDEO_MODES][ALIGNMENTS][BLOCKS] = {
        {{{36450, 36700}, {36420, 36640}, {22460, 22700}},
         {{36460, 36620}, {36460, 36660}, {22440, 22620}},
         {{36460, 36720}, {36460, 36660}, {22520, 22760}}},
        {{{36540, 36840}, {36540, 36760}, {22560, 22740}},
         {{36720, 36920}, {36600, 36780}, {22560, 22760}},
         {{36600, 36860}, {36600, 36800}, {22620, 22800}}},
    };
    for (unsigned n = 0; n < REPEATS; ++n)
        for (unsigned v = 0; v < VIDEO_MODES; ++v)
            for (unsigned a = 0; a < ALIGNMENTS; ++a) {
                struct trial *const t = &report.trials[n][v][a][RAW_THEN_ENABLE];
                for (unsigned i = 0; i < BLOCKS; ++i) {
                    struct transfer *const b = &t->blocks[i];
                    const struct bracket band = bounds[v][a][i];
                    if (b->raw.lo < b->issue.hi || !accu_timing_at_least((int32_t)(b->raw.lo - b->issue.hi), band.lo) ||
                        !accu_timing_at_most((int32_t)(b->raw.hi - b->issue.lo), band.hi)) {
                        b->failed |= BAD_RAW_TIMING;
                        t->failed |= BAD_RAW_TIMING;
                        report.failed |= BAD_RAW_TIMING;
                    }
                }
            }
}

static void test(struct accu_result *result)
{
    if (accu_pi_serial_profile == PI_SERIAL_DELIVERY) {
        pdt_run(result, true);
        return;
    }
    if (accu_pi_serial_profile == PI_SERIAL_DELIVERY_REFRESH ||
        accu_pi_serial_profile == PI_SERIAL_DELIVERY_REFRESH_REVERSE) {
        pdr_run(result, accu_pi_serial_profile == PI_SERIAL_DELIVERY_REFRESH_REVERSE);
        return;
    }
    if (accu_pi_serial_profile == PI_SERIAL_PREFIX_LADDER ||
        accu_pi_serial_profile == PI_SERIAL_PREFIX_LADDER_REVERSE) {
        pdr_ladder_run(result, false, accu_pi_serial_profile == PI_SERIAL_PREFIX_LADDER_REVERSE);
        return;
    }
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    unexpected = 0;
    FIXTURE_CLEAR(PROBE_WORKSPACE);

    if (accu_pi_serial_profile == PI_SERIAL_DEFAULT || accu_pi_serial_profile == PI_SERIAL_PHASE)
        accu_install_code(ACCU_SCRATCH(pi_grant_code), accu_pi_serial_observer, sizeof accu_pi_serial_observer);
    const size_t bytes = accu_pi_serial_profile == PI_SERIAL_LENGTHS ? sizeof grant_report :
        accu_pi_serial_profile == PI_SERIAL_CAUSE ? sizeof cause_report :
        accu_pi_serial_profile == PI_SERIAL_AUDIO ? sizeof audio_report :
        accu_pi_serial_profile == PI_SERIAL_PHASE ? sizeof phase_report : sizeof report;
    memset(&report, 0, bytes);
    report.magic = MAGIC;
    report.version = accu_pi_serial_profile + 1;
    report.tv = get_tv_type();
    report.launch_line = LINE;
    report.first = FIRST;
    report.step = STEP;
    run();

    if (!report.failed && accu_pi_serial_profile == PI_SERIAL_DEFAULT)
        score_raw_timing();
    if (!report.failed && accu_pi_serial_profile == PI_SERIAL_LENGTHS)
        score_grant();
    report.ready = 1;
    data_cache_hit_writeback(&report, bytes);
    accu_probe_capture(PROBE_ID, &report, bytes);
    accu_exact_scored(result, report.failed, BAD_RAW_TIMING);
}


static const struct accu_parameter_alias aliases_1443[] = {
    {"phase", &accu_pi_serial_profile, 1, sizeof accu_pi_serial_profile},
    {"audio", &accu_pi_serial_profile, 2, sizeof accu_pi_serial_profile},
    {"cause", &accu_pi_serial_profile, PI_SERIAL_CAUSE, sizeof accu_pi_serial_profile},
    {"lengths", &accu_pi_serial_profile, PI_SERIAL_LENGTHS, sizeof accu_pi_serial_profile},
    {"delivery", &accu_pi_serial_profile, PI_SERIAL_DELIVERY, sizeof accu_pi_serial_profile},
    {"delivery-refresh", &accu_pi_serial_profile, PI_SERIAL_DELIVERY_REFRESH, sizeof accu_pi_serial_profile},
    {"delivery-refresh-reverse", &accu_pi_serial_profile, PI_SERIAL_DELIVERY_REFRESH_REVERSE, sizeof accu_pi_serial_profile},
    {"prefix-ladder", &accu_pi_serial_profile, PI_SERIAL_PREFIX_LADDER, sizeof accu_pi_serial_profile},
    {"prefix-ladder-reverse", &accu_pi_serial_profile, PI_SERIAL_PREFIX_LADDER_REVERSE, sizeof accu_pi_serial_profile},
};

static bool select_pi_profile(uint32_t value)
{
    if (!value)
        accu_pi_serial_profile = PI_SERIAL_DEFAULT;
    else if (value >= 0xc0 && value <= PDT_PARAMETER)
        accu_pi_serial_profile = PI_SERIAL_PHASE + (value - 0xc0);
    else if (value == PDR_PARAMETER || value == PDR_REVERSE)
        accu_pi_serial_profile = value == PDR_REVERSE ? PI_SERIAL_DELIVERY_REFRESH_REVERSE : PI_SERIAL_DELIVERY_REFRESH;
    else if (value == PDR_LADDER || value == PDR_LADDER_REVERSE)
        accu_pi_serial_profile = value == PDR_LADDER_REVERSE ? PI_SERIAL_PREFIX_LADDER_REVERSE : PI_SERIAL_PREFIX_LADDER;
    else
        return false;
    return true;
}

static const struct accu_parameters parameters_1443 = {
    .aliases = aliases_1443,
    .alias_count = sizeof aliases_1443 / sizeof *aliases_1443,
    .select = select_pi_profile
};

const struct accu_test_meta accu_meta_1443 = {
    .parameters = &parameters_1443
};

ACCU_TEST_TABLE(accu_pi_serial_tests) = {
    {ACCU_PI_SERIAL, "pi.serial-dma", test, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_1443},
    {PDT_ID, "pi.delivery-service-train (Count)", pdt_default,
     .flags = ACCU_TEST_IDLE_AI_ENTRY | ACCU_TEST_CLEAR_PI},
    {PDV_ID, "pi.delivery-video-origin (Count)", pdv_run,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .expansion = true, .meta = &accu_meta_2451},
    ACCU_EXPANSION_TEST(PDE_COMPACT_ID, "pi.second-buffer-word-visibility (Count)", pde_default,
                        .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI),
    {PDR_LADDER_ID, "pi.refresh-prefix-ladder (Count)", pdr_ladder_default,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI},
    {0},
};
