#define FIXTURE_BUFFER(name) ACCU_PROBE_BUFFER(name)
#define FIXTURE_CLEAR(name) ACCU_PROBE_CLEAR_BUFFERS(name)

#include "probe_devices.h"
#include "probe_capture.h"
#include "rdram_fixtures.h"

#include <rdk.h>
#include <stdint.h>

#include "../../tests/rdp_dma_start/layout.h"

enum { MAGIC = 0x44535431, VI_CONTROL = 0x13016, ANCHOR = 118, PRIOR_LEAD = 3,
       RELEASE_DELAY = 800, EARLY_COUNT = 6200, EARLY_SAMPLES = 96, REPEATS = 3, ARMS = 4, LIMIT = 0x200000,
       WIDTH = 128, HEIGHT = 64, VI_REGS = 14 };
enum { PRE, FIRST, DMEM_OFFER, DMEM_BUSY, DMEM_CLEAR, DMEM_CPU_CLEAR,
       IMEM_OFFER, IMEM_BUSY, IMEM_CLEAR, IMEM_CPU_CLEAR, NEW_START,
       END8, CURRENT8, END48, CURRENT48, END144, CURRENT144,
       OLD_DP, RAW_SP, NEW_DP, EVENTS };
enum { BAD_CLAIM = 1, BAD_BEAM = 2, BAD_OLD = 4, BAD_EVENTS = 8,
       BAD_PAYLOAD = 16, BAD_TERMINAL = 32, BAD_LOG = 64 };

static volatile uint32_t *const sp = (void *)0xa4040000u, *const pc = (void *)0xa4080000u;
static volatile uint32_t *const dmem = (void *)0xa4000000u, *const imem = (void *)0xa4001000u;
static volatile uint32_t *const dp = (void *)0xa4100000u;
static volatile uint32_t *const vi = (void *)0xa4400000u, *const ai = (void *)0xa4500000u;
static volatile const uint32_t *const mi = (void *)0xa4300008u;
static volatile uint32_t *const mi_mode = (void *)0xa4300000u;
static volatile const uint32_t *const pi_status = (void *)0xa4600010u, *const si_status = (void *)0xa4800018u;
static const uint32_t dp_busy = 0x740, mi_dp = 0x20, mi_sp = 1;
static const uint32_t frame_guard = 0x2486dcac, guard_local = 0x47e184c7;
static const uint32_t rgba_red = 0xf801f801;
static const unsigned offsets[] = {8, 48, 144};

extern const uint32_t bootstrap[], bootstrap_end[], producer[], producer_end[];

#ifdef RDP_START_RELOCATED
static struct {
    uint8_t gap[0x40000];
    _Alignas(4096) uint32_t dmem_source[DMEM_BYTES / 4], imem_source[IMEM_LONG / 4];
    _Alignas(64) uint32_t prior[12], commands[144 / 4];
    _Alignas(64) uint32_t frame[WIDTH * HEIGHT / 2 + 32];
} relocated FIXTURE_BUFFER(PROBE_WORKSPACE);
#define dmem_source relocated.dmem_source
#define imem_source relocated.imem_source
#define prior relocated.prior
#define commands relocated.commands
#define frame relocated.frame
#else
static _Alignas(4096) uint32_t dmem_source[DMEM_BYTES / 4] FIXTURE_BUFFER(PROBE_WORKSPACE);
static _Alignas(4096) uint32_t imem_source[IMEM_LONG / 4] FIXTURE_BUFFER(PROBE_WORKSPACE);
static _Alignas(64) uint32_t prior[12] FIXTURE_BUFFER(PROBE_WORKSPACE);
static _Alignas(64) uint32_t commands[144 / 4] FIXTURE_BUFFER(PROBE_WORKSPACE);
static _Alignas(64) uint32_t frame[WIDTH * HEIGHT / 2 + 32] FIXTURE_BUFFER(PROBE_WORKSPACE);
#endif

struct state {
    uint32_t lo, hi, sp_before, sp_after, mem, dram, len, start, end, current, dp, mi;
};

static struct state early[EARLY_SAMPLES] FIXTURE_BUFFER(PROBE_WORKSPACE);

struct event {
    uint32_t previous;
    struct state s;
};

struct trial {
    uint32_t mode, length, failed, beam_before, beam_after, anchor_lo, anchor_hi,
             submit_lo, submit_hi, release_lo, release_hi, old_ack, final_ack,
             mark, sum, bad_dmem, bad_imem, bad_frame, final_pc, final_mem, final_dram, final_len;
    struct event event[EVENTS];
};

struct rdp_dma_start_report {
    uint32_t magic, version, ready, failed, completed, tv, dmem_bus, imem_bus, old_bus, new_bus,
             entry_ai, entry_sp, entry_dp, entry_mi, entry_pi, entry_si;
    uint32_t vi[VI_REGS];
    struct trial trial[REPEATS][ARMS];
};
#define report (*(struct rdp_dma_start_report *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof report <= ACCU_probe_packet_BYTES, "Probe packet scratch capacity");
_Static_assert(sizeof(struct state) == 48 && sizeof(struct trial) == 1128, "Trace layout");
_Static_assert(sizeof report == 13656, "USB report layout");

static uint32_t bus(const void *p)
{
    return PhysicalAddr(p);
}

static void sync_bus(void)
{
    __asm__ volatile("sync" ::: "memory");
}

static bool wait_empty_ai(void)
{
    const uint32_t start = TICKS_READ();
    while (ai[1] || (ai[3] & 0xc0000000u))
        if (TICKS_READ() - start >= LIMIT)
            return false;
    return true;
}

static bool wait_beam(unsigned line, uint32_t *lo, uint32_t *hi)
{
    const uint32_t start = TICKS_READ();
    uint32_t previous = start;
    bool saw_previous = false;
    do {
        const uint32_t before = TICKS_READ();
        const unsigned beam = vi[4] & 0x3fe;
        if (beam == line - 2)
            saw_previous = true;

        if (saw_previous && beam == line) {
            *lo = previous;
            *hi = TICKS_READ();
            return true;
        }
        previous = before;
    } while (previous - start < LIMIT);
    return false;
}

static void configure_vi(void)
{
    const uint32_t mode[VI_REGS] = {
        VI_CONTROL, 0, WIDTH, 2, 0, 0x03e52239, 525, 3093, 0x0c150c15,
        0, 0x002501ff, 0x000e0204, 512, 1024,
    };
    vi[0] = 0;
    for (unsigned i = 1; i < VI_REGS; ++i)
        if (i != 4)
            vi[i] = mode[i];
    vi[4] = 0;
    vi[0] = mode[0];
    sync_bus();

    for (unsigned i = 0; i < VI_REGS; ++i)
        report.vi[i] = vi[i];
}

static void prepare(void)
{
    for (unsigned i = 0; i < DMEM_BYTES / 4; ++i)
        dmem_source[i] = 0x51846345u + 0x317bc93du * i;
    for (unsigned i = 0; i < IMEM_LONG / 4; ++i)
        imem_source[i] = 0x36800000u | ((17u * i) & 0xffff);
    for (unsigned i = 0; i < producer_end - producer; ++i)
        imem_source[i] = producer[i];

    /* RGBA16 fill into a private buffer with guard space on both sides. */
    prior[0] = 0xff100000u | (WIDTH - 1);
    prior[1] = bus(frame + 16);
    prior[2] = 0xed000000;
    prior[3] = (WIDTH * 4 << 12) | HEIGHT * 4;
    prior[4] = 0xef300000;
    prior[6] = 0xf7000000;
    prior[7] = rgba_red;
    prior[8] = 0xf6000000u | ((WIDTH - 1) * 4 << 12) | (HEIGHT - 1) * 4;
    prior[10] = 0xe9000000;
    commands[0] = 0xe7000000;
    commands[144 / 4 - 2] = 0xe9000000;

    data_cache_hit_writeback(dmem_source, sizeof dmem_source);
    data_cache_hit_writeback(imem_source, sizeof imem_source);
    data_cache_hit_writeback(prior, sizeof prior);
    data_cache_hit_writeback(commands, sizeof commands);
}

static void stage(uint32_t length)
{
    volatile uint32_t *const f = UncachedAddr(frame);
    for (unsigned i = 0; i < sizeof frame / sizeof *frame; ++i)
        f[i] = (i < 16 || i >= 16 + WIDTH * HEIGHT / 2) ? frame_guard : 0;
    for (unsigned i = 0; i < DMEM_BYTES / 4; ++i)
        dmem[i] = ~dmem_source[i];
    dmem[INPUT_DMEM / 4] = bus(dmem_source);
    dmem[INPUT_IMEM / 4] = bus(imem_source);
    dmem[INPUT_LEN / 4] = length - 1;
    dmem[INPUT_START / 4] = bus(commands);

    for (unsigned i = 0; i < 3; ++i)
        dmem[INPUT_ENDS / 4 + i] = bus(commands) + offsets[i];
    dmem[OUTPUT_MARK / 4] = 0;
    dmem[OUTPUT_SUM / 4] = 0;
    dmem[OUTPUT_SUM / 4 + 1] = guard_local;
    for (unsigned i = 0; i < 32; ++i)
        imem[i] = bootstrap[i];
    for (unsigned i = 32; i < 1024; ++i)
        imem[i] = 0x0000000d; /* Resident BREAK also guards the short tail. */
    sp[0] = 0x900;
    sp[1] = 0x100;
    *pc = 0;
    sp[4] = SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR |
            SP_WSTATUS_CLEAR_SSTEP | SP_WSTATUS_SET_INTR_BREAK |
            SP_WSTATUS_CLEAR_SIG0 | SP_WSTATUS_CLEAR_SIG1 |
            SP_WSTATUS_CLEAR_SIG2 | SP_WSTATUS_CLEAR_SIG3;
    sync_bus();
}

static inline void sample_into(struct state *s, uint32_t origin)
{
    s->lo = TICKS_READ() - origin;
    s->sp_before = sp[4];
    s->mem = sp[0];
    s->dram = sp[1];
    s->len = sp[2];
    s->sp_after = sp[4];
    s->start = dp[0];
    s->end = dp[1];
    s->current = dp[2];
    s->dp = dp[3];
    s->mi = *mi;
    s->hi = TICKS_READ() - origin;
}

static struct state sample(uint32_t origin)
{
    struct state s;
    sample_into(&s, origin);
    return s;
}

static void record(struct trial *r, unsigned event, const struct state *s, uint32_t previous)
{
    if (!r->event[event].s.hi)
        r->event[event] = (struct event){previous, *s};
}

static void dma_events(struct trial *r, const struct state *s, uint32_t previous,
                       unsigned event, unsigned signal, unsigned base, unsigned len, bool imem_bank)
{
    const bool bank = ((s->mem & 0x1000) != 0) == imem_bank;
    const bool cursor = bank && s->dram >= base && s->dram <= base + len;
    const bool busy = (s->sp_before & s->sp_after & SP_STATUS_DMA_BUSY) != 0;
    if ((s->sp_after & signal) || (busy && cursor))
        record(r, event, s, previous);
    if (busy && cursor)
        record(r, event + 1, s, previous);

    if (s->sp_after & (signal << 1))
        record(r, event + 2, s, previous);
    if ((s->sp_after & (signal << 1)) && !(s->sp_after & SP_STATUS_DMA_BUSY) &&
        cursor && s->dram == base + len)
        record(r, event + 3, s, previous);
}

static void milestones(struct trial *r, const struct state *s, uint32_t previous)
{
    record(r, FIRST, s, previous);
    dma_events(r, s, previous, DMEM_OFFER, SP_STATUS_SIG0, bus(dmem_source), DMEM_BYTES, false);
    dma_events(r, s, previous, IMEM_OFFER, SP_STATUS_SIG2, bus(imem_source), r->length, true);
    if (s->start == bus(commands))
        record(r, NEW_START, s, previous);
    for (unsigned i = 0; i < 3; ++i) {
        if (s->end >= bus(commands) + offsets[i] && s->end <= bus(commands) + offsets[2])
            record(r, END8 + 2 * i, s, previous);

        if (s->current >= bus(commands) + offsets[i] && s->current <= bus(commands) + offsets[2])
            record(r, CURRENT8 + 2 * i, s, previous);
    }
    if (s->mi & mi_sp)
        record(r, RAW_SP, s, previous);
}

static void ack_old_dp(struct trial *r)
{
    *mi_mode = 0x800;
    sync_bus();
    r->old_ack = *mi;
}

static bool observe(struct trial *r, uint32_t origin, bool active)
{
    unsigned used = 0, old_irq = EARLY_SAMPLES;
    bool old_pending = active;

    /* Keep the same MMIO sequence while the two short reads and first
     * offers run. Decode milestones after this bounded collection. */
    do {
        struct state *const s = &early[used];
        sample_into(s, origin);
        if (old_pending && (s->mi & mi_dp)) {
            ack_old_dp(r);
            old_pending = false;
            old_irq = used;
        }
        ++used;

        if (s->hi - r->release_lo >= EARLY_COUNT)
            break;
    } while (used < EARLY_SAMPLES);

    uint32_t previous = r->release_lo;
    for (unsigned i = 0; i < used; ++i) {
        const struct state *const s = &early[i];
        milestones(r, s, previous);
        if (i == old_irq)
            record(r, OLD_DP, s, previous);
        else if ((s->mi & mi_dp) && (!active || i > old_irq))
            record(r, NEW_DP, s, previous);
        previous = s->lo;
    }
    do {
        const struct state s = sample(origin);
        milestones(r, &s, previous);

        if (s.mi & mi_dp) {
            if (old_pending) {
                record(r, OLD_DP, &s, previous);
                ack_old_dp(r);
                old_pending = false;
            } else {
                record(r, NEW_DP, &s, previous);
            }
        }
#ifdef RDP_START_NO_SUCCESSOR
        if (r->event[RAW_SP].s.hi && !old_pending)
            return true;
#else
        if (r->event[RAW_SP].s.hi && r->event[NEW_DP].s.hi && r->event[CURRENT144].s.hi)
            return true;
#endif
        previous = s.lo;
    } while (previous < LIMIT);
    return false;
}

static bool submit_prior(struct trial *r, uint32_t origin)
{
    if ((dp[3] & dp_busy) || (*mi & mi_dp))
        return false;
    dp[0] = bus(prior);
    r->submit_lo = TICKS_READ() - origin;
    dp[1] = bus(prior) + sizeof prior;
    sync_bus();
    r->submit_hi = TICKS_READ() - origin;
    return true;
}

static bool drain_prior(struct trial *r)
{
    const uint32_t start = TICKS_READ();
    while (!(*mi & mi_dp))
        if (TICKS_READ() - start >= LIMIT)
            return false;
    *mi_mode = 0x800;
    sync_bus();
    r->old_ack = *mi;
    return !(r->old_ack & mi_dp);
}

/* Check the relocated command data independently of the DP registers. A plausible
 * final cursor cannot identify which bytes were consumed. */
static void verify_data(struct trial *r)
{
    r->mark = dmem[OUTPUT_MARK / 4];
    r->sum = dmem[OUTPUT_SUM / 4];
    r->bad_dmem += dmem[OUTPUT_SUM / 4 + 1] != guard_local;
    r->bad_dmem += dmem[INPUT_LEN / 4] != r->length - 1;
    r->bad_dmem += dmem[INPUT_START / 4] != bus(commands);
    for (unsigned i = 0; i < DMEM_BYTES / 4; ++i)
        r->bad_dmem += dmem[i] != dmem_source[i];

    for (unsigned i = 0; i < 32; ++i)
        r->bad_imem += imem[i] != bootstrap[i];
    for (unsigned i = 0; i < 1024 - 32; ++i)
        r->bad_imem += imem[32 + i] != (i < r->length / 4 ? imem_source[i] : 0x0000000d);

    volatile const uint32_t *const f = UncachedAddr(frame);
    for (unsigned i = 0; i < 16; ++i) {
        r->bad_frame += f[i] != frame_guard;
        r->bad_frame += f[16 + WIDTH * HEIGHT / 2 + i] != frame_guard;
    }
    r->bad_frame += f[16 + 3 * WIDTH / 2 + 4] != rgba_red;
    r->bad_frame += f[16 + 60 * WIDTH / 2 + 60] != rgba_red;
    const uint32_t sum = WORK_ITERS * (dmem_source[0] + dmem_source[2] + dmem_source[4]);
    if (r->mark != PRODUCER_MARK || r->sum != sum || r->bad_dmem || r->bad_imem || r->bad_frame)
        r->failed |= BAD_PAYLOAD;
}

static void measure(struct trial *r, unsigned mode)
{
    const bool active = mode & 1;
    r->mode = mode;
    r->length = mode & 2 ? IMEM_LONG : IMEM_SHORT;
    stage(r->length);

    const uint32_t origin = TICKS_READ();
    uint32_t lo, hi;
    if (!wait_beam(ANCHOR - PRIOR_LEAD * 2, &lo, &hi)) {
        r->failed = BAD_BEAM;
        return;
    }
    if (!active && (!submit_prior(r, origin) || !drain_prior(r))) {
        r->failed = BAD_OLD;
        return;
    }

    if (!wait_beam(ANCHOR, &lo, &hi)) {
        r->failed = BAD_BEAM;
        return;
    }
    r->anchor_lo = lo - origin;
    r->anchor_hi = hi - origin;
    if (active && !submit_prior(r, origin)) {
        r->failed = BAD_OLD;
        return;
    }

    const struct state before = sample(origin);
    record(r, PRE, &before, r->anchor_lo);
    r->beam_before = vi[4];
    while (TICKS_READ() - hi < RELEASE_DELAY) {}
    r->release_lo = TICKS_READ() - origin;
    sp[4] = SP_WSTATUS_CLEAR_HALT;
    sync_bus();
    r->release_hi = TICKS_READ() - origin;

    if (!observe(r, origin, active)) {
        r->failed |= BAD_EVENTS;
        return;
    }
#ifdef RDP_START_NO_SUCCESSOR
    /* Observe a complete producer/BREAK and a quiet tail with no END offer. */
    const uint32_t hold = TICKS_READ();
    while (TICKS_READ() - hold < 2048) {}
#endif
    r->beam_after = vi[4];
    const struct state last = sample(origin);
    r->final_pc = *pc;
    r->final_mem = last.mem;
    r->final_dram = last.dram;
    r->final_len = last.len;
    sp[4] = SP_WSTATUS_CLEAR_INTR;
    *mi_mode = 0x800;
    sync_bus();
    r->final_ack = *mi;

    const bool had_old_dp = r->event[OLD_DP].s.hi != 0;
    if ((r->beam_before & 0x3fe) != ANCHOR)
        r->failed |= BAD_BEAM;
    if (before.start != bus(prior) || before.end != bus(prior) + sizeof prior ||
        !!(before.dp & dp_busy) != active || (before.mi & mi_dp) ||
        had_old_dp != active || (r->old_ack & mi_dp))
        r->failed |= BAD_OLD;
    if (!r->event[DMEM_OFFER].s.hi || !r->event[DMEM_CLEAR].s.hi ||
#ifdef RDP_START_NO_SUCCESSOR
        !r->event[IMEM_OFFER].s.hi || !r->event[IMEM_CLEAR].s.hi)
        r->failed |= BAD_EVENTS;

    if (r->event[NEW_START].s.hi || r->event[NEW_DP].s.hi ||
        last.start != bus(prior) || (last.mi & mi_dp))
        r->failed |= BAD_EVENTS;
#else
        !r->event[IMEM_OFFER].s.hi || !r->event[IMEM_CLEAR].s.hi || !r->event[NEW_START].s.hi)
        r->failed |= BAD_EVENTS;
    for (unsigned i = 0; i < 3; ++i) {
        if (r->event[END8 + 2 * i].s.end != bus(commands) + offsets[i] ||
            r->event[CURRENT8 + 2 * i].s.current != bus(commands) + offsets[i])
            r->failed |= BAD_EVENTS;
    }
#endif
    if ((last.sp_after & 0x4f) != 0x43 || (last.dp & dp_busy) ||
#ifdef RDP_START_NO_SUCCESSOR
        last.end != bus(prior) + sizeof prior || last.current != last.end ||
#else
        last.end != bus(commands) + offsets[2] || last.current != last.end ||
#endif
        r->final_pc != 0x80 + (producer_end - producer - 1) * 4 ||
        r->final_mem != (0x1000u | ((IMEM_LOCAL + r->length) & 0xfffu)) ||
        r->final_dram != bus(imem_source) + r->length || (r->final_ack & (mi_sp | mi_dp)))
        r->failed |= BAD_TERMINAL;
    verify_data(r);
}

static void test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    FIXTURE_CLEAR(PROBE_WORKSPACE);

    memset(&report, 0, sizeof report);
    report.magic = MAGIC;
#ifdef RDP_START_NO_SUCCESSOR
    report.version = 2;
#else
    report.version = 1;
#endif
    report.tv = get_tv_type();
    report.dmem_bus = bus(dmem_source);
    report.imem_bus = bus(imem_source);
    report.old_bus = bus(prior);
    report.new_bus = bus(commands);
    report.entry_ai = ai[3];
    report.entry_sp = sp[4];
    report.entry_dp = dp[3];
    report.entry_mi = *mi;
    report.entry_pi = *pi_status;
    report.entry_si = *si_status;

    if (report.tv != TV_NTSC || bootstrap_end - bootstrap != 32 ||
        producer_end - producer > IMEM_SHORT / 4 ||
        (report.entry_sp & 0xd) != 1 || (report.entry_dp & dp_busy) ||
        report.entry_mi & (mi_dp | mi_sp) || report.entry_pi & 3 || report.entry_si & 3 ||
        ai[1] || (report.entry_ai & 0x80000000u)) {
        report.failed = BAD_CLAIM;
    } else {
        C0_WRITE_STATUS(C0_STATUS() & ~1u);
        uint32_t saved[VI_REGS];

        for (unsigned i = 0; i < VI_REGS; ++i)
            saved[i] = vi[i];
        ai[2] = 1;
        if (!wait_empty_ai()) {
            report.failed = BAD_CLAIM;
        } else {
            ai[3] = 0;
            ai[2] = 0;
            dp[3] = 0x15; /* Clear XBUS, freeze and flush. */
            configure_vi();
            prepare();
            for (unsigned repeat = 0; repeat < REPEATS; ++repeat) {
                for (unsigned i = 0; i < ARMS; ++i) {
                    const unsigned mode = (repeat & 1) ? ARMS - 1 - i : i;
                    struct trial *const r = &report.trial[repeat][mode];
                    measure(r, mode);
                    ++report.completed;
                    report.failed |= r->failed;
                    if (r->failed && (!(sp[4] & SP_STATUS_HALTED) || (dp[3] & dp_busy))) {
                        report.failed |= BAD_LOG;
                        goto restore;
                    }
                }
            }
        }
restore:
        sp[4] = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_INTR;
        *mi_mode = 0x800;
        vi[0] = 0;

        for (unsigned i = 1; i < VI_REGS; ++i)
            if (i != 4)
                vi[i] = saved[i];
        vi[0] = saved[0];
        sync_bus();
    }
    data_cache_hit_writeback(&report, sizeof report);
    report.ready = 1;
    data_cache_hit_writeback(&report, 16);

    data_cache_hit_writeback(&report, sizeof report);
    accu_probe_capture(PROBE_ID, &report, sizeof report);
    accu_exact(result, report.failed, 0);
}
