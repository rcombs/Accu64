#include "probe_devices.h"
#include "probe_capture.h"
#include "rdram_fixtures.h"

#include <rdk.h>
#include <stdint.h>

enum {
    VISIBLE = 2,
#if defined(DMA_VICTIM)
    MAGIC = 0x53435631, VISITS = 2, ARMS = 6, CUTS = 4, CPU_WORDS = 192, LAUNCH_LINE = 68,
#elif defined(DMA_REFILL)
    MAGIC = 0x53435231, VISITS = 4, LAUNCH_LINE = 192, ARMS = 4, CUTS = 4, INVALIDATE = 1, CPU_WORDS = 192,
#elif defined(DMA_CROSSING)
    MAGIC = 0x53534432, VISITS = 4, LAUNCH_LINE = 192, ARMS = 8, CUTS = 8, RELOCATED = 4, CPU_LOW = 0x4b5840, UNCACHED = 1, CPU_WORDS = 64,
#else
    MAGIC = 0x53534431, VISITS = 4, LAUNCH_LINE = 192, ARMS = 4, CUTS = 4, UNCACHED = 1, CPU_WORDS = 64,
#endif
    SOURCE = 0x3d40e8, CPU = 0x535840, SCANOUT = 0x5d8000, PIXELS = 320 * 240,
    ROWS = 256, WIDTH = 4096, STRIDE = WIDTH + 0xff8, SPAN = (ROWS - 1) * STRIDE + WIDTH,
    LOCAL = 0x380, ENTRY = 0x520, LIMIT = 1000000,
    SETUP = 1, BEAM = 2, CPU_DATA = 4, SP_STATE = 8, DP_STATE = 16, GUARD_DATA = 32,
};
#define VIDEO_WORD UINT32_C(0xa529a529)
#define CPU_WORD UINT32_C(0x7491bd35)
#define GUARD UINT32_C(0x96e85b47)

static volatile uint32_t *const sp = (void *)0xa4040000u, *const pc = (void *)0xa4080000u;
static volatile uint32_t *const vi = (void *)0xa4400000u, *const dp = (void *)0xa4100000u;
static volatile uint32_t *const mi = (void *)0xa4300000u;
static volatile const uint32_t *const ai = (void *)0xa4500000u;
static volatile const uint32_t *const si = (void *)0xa4800018u, *const pi = (void *)0xa4600010u;
static volatile const uint32_t *const ri = (void *)0xa4700000u;
static volatile uint32_t *const imem = (void *)0xa4001000u;
static volatile const uint32_t *const dmem = (void *)0xa4000000u;

#ifdef DMA_CROSSING
static const uint32_t targets[4][CUTS] = {
    {32768, 69000, 73000, 77000, 137000, 141000, 145000, 155648},
    {32768, 92000, 96000, 100000, 137000, 141000, 145000, 155648},
    {32768, 82000, 86000, 90000, 174000, 178000, 182000, 196608},
    {32768, 119000, 123000, 127000, 174000, 178000, 182000, 196608},
};
#elif !defined(DMA_REFILL) && !defined(DMA_VICTIM)
static const uint32_t targets[CUTS] = {32768, 106496, 155648, 243712};
#endif
static const uint32_t producer[] = {
    0x34010380, 0x40810000,                 /* SP_MEM_ADDR 0380. */
    0x3c010000u | (SOURCE >> 16), 0x34210000u | (SOURCE & 0xffff), 0x40810800, /* SP_DRAM_ADDR. */
    0x2401fffe, 0x40811000,                 /* 256 rows of 4 KiB, skip 0xFF8. */
    0x40013000, 0x1420fffe, 0, 13,          /* Wait on BUSY, then BREAK. */
};
static _Alignas(16) uint32_t prior_list[] = {0xe9000000, 0};

struct bracket { uint32_t lo, hi; };
struct cursor {
    struct bracket time;
    uint32_t status, dram_before, mem, rd, wr, full, busy, dram_after, status_after;
    uint32_t beam, dpc_status, dpc_end, dpc_current, mi, loads, checksum;
};
#ifdef DMA_VICTIM
#define CAPTURE_VOLATILE volatile
struct burst { uint32_t lo0, dram0, beam0, hi0, lo1, dram1, beam1, hi1, sum; };
#else
#define CAPTURE_VOLATILE
#endif
#ifdef DMA_REFILL
struct burst { uint32_t lo0, dram0, hi0, lo1, dram1, hi1, checksum; };
#endif
struct trial {
    uint32_t hstart, launch_beam, failed, pc, ack, tags[2], wrong;
    struct bracket release;
#ifdef DMA_CROSSING
    uint32_t cpu;
#endif
    struct cursor cuts[CUTS], terminal;
#ifdef DMA_VICTIM
    uint32_t resident, updated;
#endif
#if defined(DMA_REFILL) || defined(DMA_VICTIM)
    struct burst burst;
#endif
};
struct sp_dma_sustained_report {
    uint32_t magic, version, ready, failed, tv, ram, completed, source, span, cpu, scanout, local;
    uint32_t vi_control, dp_end, ri_before, ri_after, prior_mi, prior_ack;
    struct trial trial[VISITS][ARMS];
};
#define report (*(struct sp_dma_sustained_report *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof report <= ACCU_probe_packet_BYTES, "Probe packet scratch capacity");
#ifdef DMA_CROSSING
_Static_assert(sizeof report == 22216, "DMA crossing report");
_Static_assert((CPU_LOW - SOURCE) % STRIDE >= WIDTH + 4 &&
               (CPU_LOW - SOURCE) % STRIDE + CPU_WORDS * 4 + 4 <= STRIDE &&
               (CPU_LOW & 0xfff) == (CPU & 0xfff), "Matched CPU ring in another source gap");
#elif defined(DMA_REFILL)
_Static_assert(sizeof report == 6920, "DMA cache refill report");
#elif defined(DMA_VICTIM)
_Static_assert(sizeof report == 5400, "DMA cache victim report");
#else
_Static_assert(sizeof report == 6472, "Sustained DMA report");
#endif

_Static_assert(CPU >= SOURCE && (CPU - SOURCE) % STRIDE >= WIDTH &&
               (CPU - SOURCE) % STRIDE + CPU_WORDS * 4 + 4 <= STRIDE, "CPU buffer in a source gap");
_Static_assert(SOURCE - 4 >= ACCU_EXPANSION_FIXTURE_BASE && SOURCE + SPAN < SCANOUT - 4 &&
               SCANOUT + PIXELS * 2 + 4 < ACCU_EXPANSION_FIXTURE_END, "Private scanout");

static volatile uint32_t *uncached(uint32_t phys)
{
    return (void *)(uintptr_t)(0xa0000000u | phys);
}

static uint32_t *cached(uint32_t phys)
{
    return (void *)(uintptr_t)(0x80000000u | phys);
}

static void fence(void) { __asm__ volatile("sync" ::: "memory"); }

static uint32_t tag(unsigned word)
{
    return 0x217bceadu ^ (uint32_t)(word * 0x16ca4205u);
}

static bool wait_line(unsigned line)
{
    uint32_t start = TICKS_READ();
    do {
        if ((vi[4] & 0x3feu) == line)
            return true;
    } while (TICKS_READ() - start < TICKS_FROM_MS(40));
    return false;
}

static bool prime_dp(void)
{
    const uint32_t start = PhysicalAddr(prior_list);
    data_cache_hit_writeback(prior_list, sizeof prior_list);
    dp[3] = 0x15;  /* Mapped RDRAM, no freeze or flush. */
    dp[0] = start;
    fence();
    dp[1] = start + sizeof prior_list;
    fence();
    const uint32_t now = TICKS_READ();
    while (!(mi[2] & 0x20u) && TICKS_READ() - now < TICKS_FROM_MS(20)) {}
    report.prior_mi = mi[2];
    report.dp_end = start + sizeof prior_list;
    mi[0] = 0x800;
    fence();
    report.prior_ack = mi[2];
    return (report.prior_mi & 0x20) && !(report.prior_ack & 0x20) &&
           dp[1] == report.dp_end && dp[2] == report.dp_end;
}

#ifdef DMA_CROSSING
static void setup_cpu_ring(uint32_t address)
{
    uint32_t *const cpu = cached(address);
    for (unsigned i = 0; i < CPU_WORDS; ++i)
        cpu[i] = CPU_WORD;
    *cached(address - 4) = cpu[CPU_WORDS] = GUARD;
}
#endif

static void setup(void)
{
    uint32_t *const source = cached(SOURCE);
    uint32_t *const screen = cached(SCANOUT);
    for (unsigned row = 0; row < ROWS; ++row)
        for (unsigned word = 0; word < WIDTH / 4; ++word)
            source[row * STRIDE / 4 + word] = tag(row * WIDTH / 4 + word);
#ifdef DMA_CROSSING
    setup_cpu_ring(CPU);
    setup_cpu_ring(CPU_LOW);
#else
    uint32_t *const cpu = cached(CPU);

    for (unsigned i = 0; i < CPU_WORDS; ++i)
        cpu[i] = CPU_WORD;
    cpu[-1] = cpu[CPU_WORDS] = GUARD;
#endif
    source[-1] = source[SPAN / 4] = GUARD;
    for (unsigned i = 0; i < PIXELS / 2; ++i)
        screen[i] = VIDEO_WORD;
    screen[-1] = screen[PIXELS / 2] = GUARD;
    data_cache_hit_writeback(source - 1, SPAN + 8);
#if defined(DMA_REFILL) || defined(DMA_VICTIM)
    /* Hit Invalidate D is used only after these lines have been made clean. */
    data_cache_hit_writeback_invalidate(cpu - 1, CPU_WORDS * 4 + 8);
#endif
    data_cache_hit_writeback(screen - 1, PIXELS * 2 + 8);
    for (unsigned i = 0; i < sizeof producer / sizeof *producer; ++i)
        imem[ENTRY / 4 + i] = producer[i];
    fence();

    static const uint32_t mode[] = {
        0x13016, SCANOUT, 320, 1023, 0, 0x03e52239, 0x20d, 0xc15, 0x0c150c15,
        0, 0x002501ff, 0x000e0204, 0x200, 0x400,
    };
    vi[0] = 0;
    for (unsigned i = 1; i < sizeof mode / sizeof *mode; ++i)
        if (i != 4)
            vi[i] = mode[i];
    vi[0] = mode[0];
    fence();
    report.vi_control = vi[0];
}

/* The CPU reads the completion registers in sequence. A transition between reads
 * can produce a snapshot that never existed as a stable terminal state. */
static bool coherent_terminal(const CAPTURE_VOLATILE struct cursor *s)
{
    return (s->status & 0xfu) == 3 && (s->status_after & 0xfu) == 3 && !s->busy && !s->full &&
           s->mem == LOCAL && s->dram_before == SOURCE + SPAN && s->dram_after == s->dram_before &&
           s->rd == 0xff800ff8u && s->wr == s->rd;
}

static void snapshot(CAPTURE_VOLATILE struct cursor *s, uint32_t origin, uint32_t loads, uint32_t checksum)
{
    s->time.lo = TICKS_READ() - origin;
    s->status = sp[4];
    s->dram_before = sp[1];
    s->mem = sp[0];
    s->rd = sp[2];
    s->wr = sp[3];
    s->full = sp[5];
    s->busy = sp[6];
    s->dram_after = sp[1];
    s->status_after = sp[4];
    s->beam = vi[4];
    s->dpc_status = dp[3];
    s->dpc_end = dp[1];
    s->dpc_current = dp[2];
    s->mi = mi[2];
    s->time.hi = TICKS_READ() - origin;
    s->loads = loads;
    s->checksum = checksum;
}

static bool dp_idle(const CAPTURE_VOLATILE struct cursor *s)
{
    return !(s->mi & 0x20) && !(s->dpc_status & 0x742) &&
           s->dpc_end == report.dp_end && s->dpc_current == s->dpc_end;
}

#ifdef DMA_VICTIM
#include "../../tests/sp_dma_sustained/victim.inc"
#elif defined(DMA_REFILL)
#include "../../tests/sp_dma_sustained/refill.inc"
#else
static void measure(struct trial *t, unsigned arm)
{
    const uint32_t horizontal = arm & VISIBLE ? 0x006c02ec : 0;
#ifdef DMA_CROSSING
    const uint32_t address = arm & RELOCATED ? CPU_LOW : CPU;

    const uint32_t *const deadlines = targets[arm & (VISIBLE | UNCACHED)];
    t->cpu = address;
#else
    const uint32_t address = CPU;
    const uint32_t *const deadlines = targets;
#endif
    volatile const uint32_t *const read = arm & UNCACHED ? uncached(address) : cached(address);
    for (unsigned i = 0; i < CPU_WORDS; ++i)
        (void)((volatile const uint32_t *)cached(address))[i];

    if (!wait_line(2) || !wait_line(0)) {
        t->failed = BEAM;
        return;
    }
    vi[9] = horizontal;
    fence();
    if (!wait_line(LAUNCH_LINE - 2) || !wait_line(LAUNCH_LINE)) {
        t->failed = BEAM;
        return;
    }
    t->hstart = vi[9];
    t->launch_beam = vi[4];

    *pc = ENTRY;
    fence();
    const uint32_t origin = TICKS_READ();
    sp[4] = SP_WSTATUS_CLEAR_HALT | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR |
            SP_WSTATUS_CLEAR_SSTEP | SP_WSTATUS_SET_INTR_BREAK;
    fence();
    t->release.hi = TICKS_READ() - origin;
    uint32_t count = 0, checksum = 0;
    for (unsigned i = 0; i < CUTS; ++i) {
        const uint32_t earlier = count;

        while (TICKS_READ() - origin < deadlines[i]) {
            checksum ^= read[count & (CPU_WORDS - 1)];
            ++count;
        }
        struct cursor *const s = &t->cuts[i];
        snapshot(s, origin, count, checksum);
        if (count == earlier || checksum != (count & 1 ? CPU_WORD : 0))
            t->failed |= CPU_DATA;
        if (!dp_idle(s))
            t->failed |= DP_STATE;
    }

    while ((sp[4] & 0xfu) != 3 && TICKS_READ() - origin < LIMIT) {
        checksum ^= read[count & (CPU_WORDS - 1)];
        ++count;
    }
    snapshot(&t->terminal, origin, count, checksum);
    t->pc = *pc;
    if (!coherent_terminal(&t->terminal) || t->pc != ENTRY + sizeof producer || !(t->terminal.mi & 1))
        t->failed |= SP_STATE;
    if (!dp_idle(&t->terminal))
        t->failed |= DP_STATE;
    sp[4] = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_INTR;
    fence();
    t->ack = mi[2];

    if (t->ack & 1)
        t->failed |= SP_STATE;
    if (t->failed & SP_STATE)
        return;
    t->tags[0] = dmem[0];
    t->tags[1] = dmem[WIDTH / 4 - 1];
    for (unsigned i = 0; i < WIDTH / 4; ++i)
        t->wrong += dmem[((LOCAL / 4) + i) & (WIDTH / 4 - 1)] != tag((ROWS - 1) * WIDTH / 4 + i);
    volatile const uint32_t *const source = uncached(SOURCE);

    volatile const uint32_t *const cpu = uncached(address);
    volatile const uint32_t *const screen = uncached(SCANOUT);
    if (t->wrong || source[-1] != GUARD || source[SPAN / 4] != GUARD ||
        cpu[-1] != GUARD || cpu[CPU_WORDS] != GUARD ||
        screen[-1] != GUARD || screen[PIXELS / 2] != GUARD)
        t->failed |= GUARD_DATA;
    if ((t->launch_beam & 0x3feu) != LAUNCH_LINE || t->hstart != horizontal)
        t->failed |= BEAM;
}

#endif

static void test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (get_memory_size() != 0x800000u) {
        accu_skip(result, ACCU_SKIP_EXPANSION);
        return;
    }

    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    memset(&report, 0, sizeof report);
    report.magic = MAGIC;
    report.version = 1;
    report.tv = get_tv_type();
    report.ram = get_memory_size();
    report.source = SOURCE;
    report.span = SPAN;
    report.cpu = CPU;
    report.scanout = SCANOUT;
    report.local = LOCAL;

    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    report.ri_before = ri[4];
    if (report.tv != TV_NTSC || report.ram != 8 * 1024 * 1024 ||
        (sp[4] & 0xdu) != 1 ||
        (dp[3] & 0x742u) || (mi[2] & 0x21u) || (ai[2] & 1) || ai[1] ||
        (ai[3] & 0x80000000u) || ((*pi | *si) & 3) || !prime_dp()) {
        report.failed = SETUP;
    } else {
        setup();
#ifdef DMA_VICTIM
        /* Publish trials through KSEG1 so observer stores do not displace the victims. */
        data_cache_hit_writeback_invalidate(report.trial, sizeof report.trial);
#endif
        for (unsigned visit = 0; visit < VISITS && !report.failed; ++visit) {
            for (unsigned i = 0; i < ARMS; ++i) {
                unsigned arm = visit & 1 ? ARMS - 1 - i : i;
#ifdef DMA_VICTIM
                volatile struct trial *const t = (void *)uncached(PhysicalAddr(&report.trial[visit][arm]));
#else
                struct trial *const t = &report.trial[visit][arm];
#endif
#ifdef DMA_REFILL
                measure(t, arm, visit);
#else
                measure(t, arm);
#endif
                ++report.completed;
                report.failed |= t->failed;
                if (t->failed)
                    break;
            }
        }
        vi[0] = 0;
        fence();
    }
    report.ri_after = ri[4];

    data_cache_hit_writeback(&report, sizeof report);
    report.ready = 1;
    data_cache_hit_writeback(&report, 16);
    data_cache_hit_writeback(&report, sizeof report);
    accu_probe_capture(PROBE_ID, &report, sizeof report);
    accu_exact(result, report.failed, 0);
}
