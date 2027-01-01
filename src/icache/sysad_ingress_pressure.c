#include "accu64.h"
#include "cpu/count_phase.h"
#include "fault.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdram_fixtures.h"
#include "refresh.h"
#include "scratch_code.h"
#include "sysad_ingress_pressure_grade.h"
#include "test_policy.h"

#include <rdk.h>

enum {
    ALU_ID = 4098, MI_ID = 4099, RAM_ID = 4100,
    MAGIC = 0x53495031, /* SIP1 */
    PHASES = 6, STORES = 5, FORWARD = 1, REVERSE = 2,
    DMA_DEST = 0x400, DMA_MAX = 320, RI_CONFIG = 0x007e3634, RI_BANK = 0x10000,
    MI_WORD = 0x02020102, MARKER = 0x351d,
    HALT = 1, DMA_FLAGS = 0x0c,
    BAD_SETUP = 1, BAD_OPEN = 2, BAD_CACHE = 4, BAD_RETURN = 8,
    BAD_POST = 16, BAD_DMA = 32, BAD_RAM = 64, BAD_IRQ = 128,
};
enum { KSEG1 = 0xa0000000u, PHYS_MASK = 0x1fffffffu };
#define DMA_SOURCE (ACCU_SCRATCH_BASE + ACCU_memory_dma_OFFSET + 16u)

static const struct schedule {
    uint16_t bytes, lead;
    uint8_t stride;
    bool compact;
} schedules[] = {
    [QUIET] = {0, 0, 1, true},
    [SHORT_FIRST] = {64, 0, 1, true},
    [SHORT_LIVE] = {64, 16, 1, false},
    [SHORT_EDGE] = {64, 40, 1, false},
    [SHORT_SETTLED] = {64, 72, 1, false},
    [LONG_FIRST] = {320, 0, 1, true},
    [LONG_MIDDLE] = {320, 32, 1, false},
    [LONG_LATE] = {320, 64, 1, false},
    [LONG_EDGE] = {320, 104, 1, false},
    [LONG_SETTLED] = {320, SIP_LEAD, 1, true},
    [SPACED_QUIET] = {0, 0, SIP_GAP, false},
    [SPACED_LIVE] = {320, 0, SIP_GAP, false},
};
enum { SCHEDULES = sizeof schedules / sizeof schedules[0],
       MAX_ROWS = SCHEDULES * PHASES * (1 + (1 + 2 * STORES) * 3) };

struct live {
    uint32_t origin, phase, runway, length;
    uint32_t bank[4], offer[2], stamp[6], value, drain, bad_tags, peer_addr, peer_data;
    uint32_t prime_lo, prime_hi, prime_word;
    uint32_t launch, release_lo, release_hi;
    uint32_t source_prime_word;
};

struct row {
    uint8_t schedule, width, depth, cut, requested_phase, phase;
    uint16_t flags;
    uint32_t bank[4], offer[2], stamp[6], clocks, value, drain;
    uint32_t post_status, mem_end, dram_end, bad_posts, bad_dma, bad_ram;
    uint32_t bad_tags, mem_before, dram_before;
};

struct packet {
    uint32_t magic, version, stride, id, profile, origin, count, expected, flags, elapsed;
    uint32_t code, first_pc, source, local, post_addr, ram_addr, pending_before, pending_after;
    struct row rows[MAX_ROWS];
};

#define LIVE (*(struct live *)ACCU_SCRATCH(cop1_zero_live))
#define PACKET (*(struct packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(SIP_CODE == ACCU_SCRATCH_BASE + ACCU_grant_release_code_OFFSET &&
               sizeof LIVE <= ACCU_cop1_zero_live_BYTES &&
               sizeof PACKET + 64 <= ACCU_probe_packet_BYTES &&
               offsetof(struct live, bank) == SIP_BANK &&
               offsetof(struct live, offer) == SIP_OFFER &&
               offsetof(struct live, stamp) == SIP_STAMP &&
               offsetof(struct live, bad_tags) == SIP_TAGS &&
               sizeof(struct row) == 104 && offsetof(struct packet, rows) == 72,
               "SIP1 scratch and wire layout");
_Static_assert(DMA_DEST + DMA_MAX + 8 < (SIP_DMEM & 0xfff) - 8 &&
               DMA_MAX + 32 <= ACCU_memory_dma_BYTES &&
               (SIP_RAM & PHYS_MASK) != (DMA_SOURCE & PHYS_MASK),
               "DMA, posted stores and RAM successor must be disjoint");

static volatile uint32_t *const sp = (void *)0xa4040000u;
static volatile uint32_t *const ri = (void *)0xa4700010u;
static volatile uint32_t *const mi = (void *)0xa4300008u;

extern const uint32_t accu_sip_start[], accu_sip_end[], accu_sip_offer[], accu_sip_open[];
extern const uint32_t accu_sip_first[], accu_sip_close[], accu_sip_ops[];
extern const uint32_t accu_sip_drain[], accu_sip_spill[];
extern const uint32_t accu_sig_gate_setup[], accu_sip_ram_prime_gate[];

static unsigned pc(const uint32_t *word)
{
    return SIP_CODE + 4 * (word - accu_sip_start);
}

static volatile uint32_t *words(unsigned address)
{
    return (volatile uint32_t *)address;
}

static uint32_t seed(unsigned i)
{
    return 0xc4a62217u ^ (i * 0x62173du);
}

/* VR4300 UM §§4.9, 12.6.3–4 and 12.7.1–2 distinguish receiver
 * acceptance, CPU-side write slots and a read response. The cuts here
 * measure instruction progress and a later read, without probing EOK. */
static void install_cut(uint32_t *image, uint32_t *next, unsigned bytes)
{
    memcpy(next, accu_sip_close, 7 * sizeof *next);
    next[7] = 0x08000000u | ((pc(accu_sip_spill) >> 2) & 0x03ffffffu);
    next[8] = 0;
    accu_install_code((void *)SIP_CODE, image, bytes);
}

static void install(const struct schedule *schedule, unsigned width, unsigned depth,
                    enum sink sink, enum cut cut, unsigned bytes)
{
    uint32_t image[ACCU_grant_release_code_BYTES / 4];
    memcpy(image, accu_sip_start, bytes);
    if (!schedule->bytes)
        image[accu_sip_offer - accu_sip_start] = 0;
    uint32_t *next = image + (accu_sip_first - accu_sip_start);
    for (unsigned i = 0; i < depth; ++i)
        next[i * schedule->stride] = accu_sip_ops[width == 8] | (i * 8u);
    if (depth)
        next += 1 + (depth - 1) * schedule->stride;
    if (cut != PREFIX) {
        memcpy(next, accu_sip_ops + 2 + 2 * sink, 8);
        next += 2;
    }
    if (cut == DRAIN) {
        if (sink == RAM) {
            uint32_t *const gate = image + (accu_sig_gate_setup - accu_sip_start);
            gate[0] = 0x08000000u | ((pc(accu_sip_ram_prime_gate) >> 2) & 0x03ffffffu);
            gate[1] = 0;
        }
        memcpy(next, accu_sip_drain, 12);
        next += 3;
    }
    install_cut(image, next, bytes);
}

static void seed_memory_span(unsigned capacity)
{
    void *const dma = (void *)(DMA_SOURCE - 16);
    data_cache_hit_writeback_invalidate(dma, (capacity + 32 + 15) & ~15u);
    volatile uint32_t *const source = words(KSEG1 | ((DMA_SOURCE - 16) & PHYS_MASK));
    for (unsigned i = 0; i < (capacity + 32) / 4; ++i)
        source[i] = seed(0x200 + i);

    data_cache_hit_writeback_invalidate((void *)((SIP_RAM & 0xdfffffffu) - 16), 32);
    for (unsigned i = 0; i < 8; ++i)
        words(SIP_RAM - 16)[i] = seed(0x400 + i);
}

static void seed_memory(void)
{
    seed_memory_span(DMA_MAX);
}

static void prepare_visit(void)
{
    for (unsigned i = 0; i < 14; ++i)
        words(SIP_DMEM - 8)[i] = seed(i);
    for (unsigned i = 0; i < (DMA_MAX + 16) / 4; ++i)
        words(0xa4000000u + DMA_DEST - 8)[i] = seed(0x100 + i);
    *words(SIP_RAM) = seed(0x404);
    sp[0] = DMA_DEST;
    sp[1] = DMA_SOURCE & PHYS_MASK;
    __asm__ volatile("sync" ::: "memory");
    (void)sp[4];
}

static unsigned verify_dma_offset(unsigned local, unsigned bytes, unsigned capacity, unsigned offset)
{
    unsigned flags = 0;
    const volatile uint32_t *const source = words(KSEG1 | ((DMA_SOURCE - 16) & PHYS_MASK));
    for (unsigned i = 0; i < (capacity + 32) / 4; ++i)
        if (source[i] != seed(0x200 + i))
            flags |= 1;
    for (unsigned i = 0; i < (capacity + 16) / 4; ++i) {
        const uint32_t expect = i >= 2 && i < 2 + bytes / 4 ? seed(0x202 + i + offset / 4) : seed(0x100 + i);
        if (words(0xa4000000u + local - 8)[i] != expect)
            flags |= 2u << (i < 2 ? 0 : i >= 2 + bytes / 4 ? 2 : 1);
    }
    return flags;
}

static unsigned verify_dma_span(unsigned local, unsigned bytes, unsigned capacity)
{
    return verify_dma_offset(local, bytes, capacity, 0);
}

static unsigned verify_dma(unsigned local, unsigned bytes)
{
    return verify_dma_span(local, bytes, DMA_MAX);
}

static void verify_memory(struct row *r, unsigned depth, unsigned bytes, bool ram_written)
{
    /* The halted SP window accepts the upper word of an aligned SD
       (SWR1). Space both widths on the same eight-byte targets and
       verify the preserved low lanes as well as the matching payload. */
    for (unsigned i = 0; i < 14; ++i) {
        const bool target = i >= 2 && i < 2 + depth * 2 && !(i & 1);
        const uint32_t got = words(SIP_DMEM - 8)[i];
        if (target && got == seed(i))
            r->bad_posts |= 1u << i;
        else if (got != (target ? SIP_WORD : seed(i)))
            r->bad_posts |= 1u << (16 + i);
    }
    r->bad_dma = verify_dma(DMA_DEST, bytes);
    for (unsigned i = 0; i < 8; ++i)
        if (words(SIP_RAM - 16)[i] != (i == 4 && ram_written ? SIP_WORD : seed(0x400 + i)))
            r->bad_ram |= 1u << i;
}

static void visit(struct packet *p, unsigned s, unsigned width, unsigned depth, enum sink sink,
                  enum cut cut, unsigned phase)
{
    const struct schedule *const schedule = &schedules[s];
    prepare_visit();
    const uint32_t mem_before = sp[0], dram_before = sp[1];
    LIVE = (struct live){.origin = p->origin, .phase = phase,
        .runway = pc(accu_sip_open) - 4 * schedule->lead,
        .length = schedule->bytes ? schedule->bytes - 1u : 0u};
    ((void (*)(struct live *))SIP_CODE)(&LIVE);

    struct row *const r = &p->rows[p->count++];
    *r = (struct row){.schedule = s, .width = width, .depth = depth, .cut = cut,
        .requested_phase = phase, .value = LIVE.value, .drain = LIVE.drain,
        .bad_tags = LIVE.bad_tags, .mem_before = mem_before, .dram_before = dram_before};
    memcpy(r->bank, LIVE.bank, sizeof r->bank);
    memcpy(r->offer, LIVE.offer, sizeof r->offer);
    memcpy(r->stamp, LIVE.stamp, sizeof r->stamp);
    const uint32_t start = TICKS_READ();
    while ((sp[4] & DMA_FLAGS) && TICKS_READ() - start < TICKS_FROM_MS(2)) {}
    r->post_status = sp[4];
    r->mem_end = sp[0];
    r->dram_end = sp[1];
    if (!(r->post_status & DMA_FLAGS))
        r->bank[3] = *ri;

    const uint32_t *const t = r->stamp, *const b = r->bank;
    if (!accu_count_phase_cycles(t, &r->clocks) ||
        b[1] - b[0] > 96 || b[2] != (RI_CONFIG | RI_BANK) || b[3] != b[2] ||
        r->offer[0] - b[1] < SIP_RI_AGE || r->offer[1] - r->offer[0] != 2 ||
        t[0] - r->offer[1] > 160 || t[5] - b[0] > 800)
        r->flags |= BAD_OPEN;
    else
        r->phase = accu_count_phase_elapsed(t[2], p->origin, t[1] - t[0] - 1);
    const unsigned expected_phase = (phase + schedule->lead + 2) % PHASES;
    if (r->phase != expected_phase)
        r->flags |= BAD_OPEN;
    if (LIVE.bad_tags)
        r->flags |= BAD_CACHE;
    if ((cut == BUSY_OPEN && ((r->value & (HALT | 8)) != HALT ||
                              (!schedule->bytes && (r->value & 4)))) ||
        (cut != BUSY_OPEN && r->value != (cut == PREFIX ? 0 : sink == MI ? MI_WORD : MARKER)) ||
        r->drain != (cut == DRAIN ? MI_WORD : 0))
        r->flags |= BAD_RETURN;
    if (!(r->post_status & DMA_FLAGS))
        verify_memory(r, depth, schedule->bytes, sink == RAM && (cut == NEXT || cut == DRAIN));
    const uint32_t mem_end = schedule->bytes ? DMA_DEST + schedule->bytes : r->mem_before;
    const uint32_t dram_end = schedule->bytes ? (DMA_SOURCE & PHYS_MASK) + schedule->bytes : r->dram_before;
    if (r->bad_posts >> 16)
        r->flags |= BAD_POST;
    if (r->bad_dma || (r->post_status & (HALT | DMA_FLAGS)) != HALT ||
        r->mem_end != mem_end || r->dram_end != dram_end)
        r->flags |= BAD_DMA;
    if (r->bad_ram ||
        (sink == RAM && cut == DRAIN &&
         (LIVE.prime_word != seed(0x680) || LIVE.prime_hi - LIVE.prime_lo > 40 ||
          r->offer[0] - LIVE.prime_hi > 80 || LIVE.prime_lo - b[1] < SIP_RI_AGE)))
        r->flags |= BAD_RAM;
    p->flags |= r->flags;
}

static unsigned ordered(unsigned i, unsigned n, bool reverse)
{
    return reverse ? n - 1 - i : i;
}

static void run(struct accu_result *result, unsigned profile, enum sink sink)
{
    struct packet *const p = &PACKET;
    const unsigned id = ALU_ID + sink;
    const unsigned bytes = 4 * (accu_sip_end - accu_sip_start);
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    C0_WRITE_STATUS(C0_STATUS() & ~0xff01u);
    memset(p, 0, offsetof(struct packet, rows));
    p->magic = MAGIC;
    p->version = 3;
    p->stride = sizeof p->rows[0];
    p->id = id;
    p->profile = profile;
    p->elapsed = TICKS_READ();
    p->code = SIP_CODE;
    p->first_pc = pc(accu_sip_first);
    p->source = DMA_SOURCE & PHYS_MASK;
    p->local = DMA_DEST;
    p->post_addr = SIP_DMEM;
    p->ram_addr = SIP_RAM;
    const unsigned busy = accu_refresh_devices_busy();
    if (bytes > ACCU_grant_release_code_BYTES || !accu_guard_rcp_origin(&p->origin) ||
        (*ri & ~RI_BANK) != RI_CONFIG || busy ||
        !accu_probe_claim_sp_video(result) || !accu_probe_quiet_ntsc_video()) {
        p->flags = BAD_SETUP;
    } else {
        const bool reverse = profile == REVERSE;
        p->pending_before = *mi;
        seed_memory();
        if (sink == RAM) {
            data_cache_hit_writeback_invalidate((void *)(SIG_PRIME & 0xdfffffffu), 16);
            *words(SIG_PRIME) = seed(0x680);
        }
        for (unsigned i = 0; i < SCHEDULES; ++i) {
            const unsigned s = ordered(i, SCHEDULES, reverse);
            if (!profile && !schedules[s].compact)
                continue;
            for (unsigned j = 0; j <= 2 * STORES; ++j) {
                const unsigned form = ordered(j, 2 * STORES + 1, reverse);
                const unsigned depth = form ? 1 + (form - 1) % STORES : 0;
                const unsigned width = form > STORES ? 8 : 4;
                if (!profile && depth == 1)
                    continue;
                const unsigned cuts = form ? 3 : 4;
                for (unsigned k = 0; k < cuts; ++k) {
                    const enum cut cut = ordered(k, cuts, reverse);
                    const enum sink observer = cut == BUSY_OPEN ? STATUS : sink;
                    install(&schedules[s], width, depth, observer, cut, bytes);
                    const unsigned phases = profile ? PHASES : PHASES / 2;
                    for (unsigned f = 0; f < phases; ++f) {
                        const unsigned phase = ordered(f, phases, reverse);
                        p->expected++;
                        visit(p, s, width, depth, observer, cut, phase);
                        if (p->rows[p->count - 1].post_status & DMA_FLAGS)
                            goto finished;
                    }
                }
            }
        }
finished:
        p->pending_after = *mi;
        if (p->pending_after != p->pending_before || accu_refresh_devices_busy())
            p->flags |= BAD_IRQ;
    }
    p->elapsed = TICKS_READ() - p->elapsed;
    if (result->kind != ACCU_FAULT) {
        /* Accumulate behavior before timing. accu_exact replaces the
           result and must run only once for the whole matrix. */
        for (unsigned i = 0; i < p->count; ++i) {
            struct row *const r = &p->rows[i];
            const struct sip_post_score post = sip_score_posts(r->schedule, r->depth);
            const unsigned lost = r->bad_posts & 0xffffu;
            if ((lost & post.required) != post.required || (lost & ~post.allowed))
                r->flags |= BAD_POST;
            const struct sip_score score = sip_score_visit(sink, r->schedule, r->width,
                                                            r->depth, r->cut, r->phase);
            if (score.busy >= 0 && !!(r->value & 4) != score.busy)
                r->flags |= BAD_RETURN;
            p->flags |= r->flags;
        }
        accu_exact(result, p->flags, 0);
        if (!p->flags)
            for (unsigned i = 0; i < p->count; ++i) {
                const struct row *const r = &p->rows[i];
                const struct sip_score score = sip_score_visit(sink, r->schedule, r->width,
                                                                r->depth, r->cut, r->phase);
                if (score.low)
                    accu_timing_check(result, r->clocks, score.low, score.high);
            }
    }
    accu_probe_capture(id, p, offsetof(struct packet, rows) + p->count * sizeof p->rows[0]);
}

static void test_alu(struct accu_result *r) { run(r, accu_test_argument(), ALU); }
static void test_mi(struct accu_result *r) { run(r, accu_test_argument(), MI); }
static void test_ram(struct accu_result *r) { run(r, accu_test_argument(), RAM); }

#include "sysad_sp_post_survivor.inc"
#include "sysad_sp_post_peer.inc"
#include "sysad_sp_post_lanes.inc"
#include "sysad_sp_post_reverse_dma.inc"
#include "sysad_sp_post_interleaved.inc"
#include "sysad_sp_post_witness.inc"
#include "sysad_sp_packet_boundary.inc"
#include "sysad_sp_gap_source.inc"
#include "sysad_sp_packet_two.inc"
#include "sysad_sp_gap_return.inc"
#include "sysad_sp_gap_row_release.inc"
#include "sysad_sp_staged_return.inc"
#include "sysad_sp_gap_last_beat.inc"
#include "sysad_sp_gap_short_turn.inc"
#include "sysad_sp_continuation_return.inc"
#include "sysad_sp_gap_restart.inc"
#include "sysad_sp_issue_floor.inc"
#include "sysad_sp_latch_release.inc"
#include "sysad_sp_latch_reciprocal.inc"

static const struct accu_parameter_range ranges[] = {
    {FORWARD, REVERSE, 1, "Full stalled ingress and reciprocal order"},
};
static const struct accu_parameters parameters = {.ranges = ranges, .range_count = 1};
const struct accu_test_meta accu_meta_4098 = {.parameters = &parameters};
const struct accu_test_meta accu_meta_4099 = {.parameters = &parameters};
const struct accu_test_meta accu_meta_4100 = {.parameters = &parameters};
ACCU_TEST_TABLE(accu_sysad_ingress_tests) = {
    {ALU_ID, "cpu.stalled-dmem-post-to-alu (CPU clocks)", test_alu,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_RCP_PHASE_ENTRY, .meta = &accu_meta_4098},
    {MI_ID, "cpu.stalled-dmem-post-to-mi (CPU clocks)", test_mi,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_RCP_PHASE_ENTRY, .meta = &accu_meta_4099},
    {RAM_ID, "cpu.stalled-dmem-post-to-ram (CPU clocks)", test_ram,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_RCP_PHASE_ENTRY, .meta = &accu_meta_4100},
    {SDP_TEST_ID, "cpu.sp-dma-post-survivor", test_sp_post_survivor,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_RCP_PHASE_ENTRY, .meta = &accu_meta_4103},
    {SPP_TEST_ID, "cpu.sp-dma-post-peer-isolation", test_sp_post_peer,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_RCP_PHASE_ENTRY, .meta = &accu_meta_4104},
    {SPLN_TEST_ID, "cpu.sp-dma-post-lanes", test_sp_post_lanes,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_RCP_PHASE_ENTRY, .meta = &accu_meta_4105},
    {SDR_ID, "cpu.sp-posts-across-bidirectional-dma", sdr_run,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_RCP_PHASE_ENTRY, .meta = &accu_meta_4106},
    {SIG_TEST_ID, "cpu.sp-post-interleaved-grant", test_sp_post_interleaved,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_RCP_PHASE_ENTRY, .meta = &accu_meta_4107},
    {AOW_TEST_ID, "sp.dma-busy-during-posted-stores", test_sp_post_witness,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_RCP_PHASE_ENTRY, .meta = &accu_meta_4109},
    {SBB_ID, "cpu.sp-post-packet-boundary", test_sp_packet_boundary,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_RCP_PHASE_ENTRY, .meta = &accu_meta_4110},
    {GSW_ID, "sp.dma-gap-source-witness", test_sp_gap_source,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_RCP_PHASE_ENTRY, .meta = &accu_meta_4111},
    {P2W_ID, "sp.dma-packet-two-source-witness", test_sp_packet_two,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_RCP_PHASE_ENTRY, .meta = &accu_meta_4112},
    {GRT_ID, "cpu.sp-gap-third-slot-return (CPU clocks)", test_sp_gap_return,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_RCP_PHASE_ENTRY, .meta = &accu_meta_4113},
    {GRR_ID, "cpu.sp-gap-row-release (CPU clocks)", test_sp_gap_row_release,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_RCP_PHASE_ENTRY, .meta = &accu_meta_4115},
    {SRT_ID, "cpu.sp-gap-staged-return (CPU clocks)", test_sp_staged_return,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_RCP_PHASE_ENTRY, .meta = &accu_meta_4114},
    {GLB_ID, "cpu.sp-gap-queued-successor (CPU clocks)", test_sp_gap_last_beat,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_RCP_PHASE_ENTRY, .meta = &accu_meta_4116},
    {STT_ID, "cpu.sp-gap-short-packet-return (CPU clocks)", test_sp_gap_short_turn,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_RCP_PHASE_ENTRY, .meta = &accu_meta_4117},
    {CRW_ID, "cpu.sp-gap-continuation-read-window (CPU clocks)", test_sp_continuation_return,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_RCP_PHASE_ENTRY, .meta = &accu_meta_4119},
    {SRE_ID, "cpu.sp-gap-successor-restart (CPU clocks)", test_sp_gap_restart,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_RCP_PHASE_ENTRY, .meta = &accu_meta_4120},
    {SIF_ID, "cpu.sp-gap-issue-floor (CPU clocks)", test_sp_issue_floor,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_RCP_PHASE_ENTRY, .meta = &accu_meta_4118},
    {IFL_ID, "sp.cpu-input-latch-release", test_sp_latch_release,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_RCP_PHASE_ENTRY, .meta = &accu_meta_4122},
    {IFX_ID, "sp.cpu-input-latch-dma-bank", test_sp_latch_reciprocal,
     .flags = ACCU_TEST_RCP_PHASE_ENTRY | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_4127},
    {0},
};
