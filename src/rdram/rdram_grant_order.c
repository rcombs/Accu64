#include "probe_capture.h"
#include "probe_devices.h"
#include "rdram_fixtures.h"
#include "rdp/rdp_vi.h"
#include "rdram_grant_order.h"
#include "scratch_code.h"

#include <rdk.h>

#define GRANT_CODE __attribute__((noinline, section(".text.accu64.after_scopes.final.3.rdram_grant_order")))
#define FIRST_CODE __attribute__((noinline, section(".text.accu64.after_scopes.final.4.rdram_first_grant")))
#define WORD_CODE __attribute__((noinline, section(".text.accu64.after_scopes.final.5.rdram_command_word")))
#define GRANT_CONST __attribute__((section(".rodata.accu64.after_scopes.final.3.rdram_grant_tables")))
#define REG(address) (*(volatile uint32_t *)(uintptr_t)(address))
#define OLD 0x69784219u
#define PRIME 0x37fd549bu
#define DEMAND 0xab421cd3u
#define DIRTY_WORD 0x3b39ea71u

enum { CPU_SP, DP_SP };
enum { SAME_PAGE, REMOTE_SP, REMOTE_PEER, PLACEMENTS };
enum { BOTH, SP_ONLY, PEER_ONLY, REQUESTS };
enum { UNCACHED, CLEAN, DIRTY };
enum { QUIET, SP_STATUS_TAP, SP_DRAM_TAP, SP_LEN_TAP, PEER_TAP, LOCAL_FIRST, LOCAL_LAST, OWNER_LAST };
enum { BAD_SETUP = 1, BAD_BEAM = 2, BAD_CLOCK = 4, BAD_SP = 8, BAD_DP = 16, BAD_DATA = 32, BAD_ACK = 64 };
enum {
    MAGIC = 0x50474131, VISITS = 2, OWNERS = 2, LINE = 192, CENTER = 94,
    ORDER_BEFORE = 0x100, LOCAL_PEER_DP = 0x400d5000, LOCAL_PEER_END = 0x400e4800, LOCAL_PEER_IRQ = 0x408c2000,
    ARENA = 0x1d0000, REMOTE = 0x5d0000, SCAN = 0x1e0000,
    PRIME_OFFSET = 0x40, DP_OFFSET = 0x100, CPU_OFFSET = 0x280, SP_OFFSET = 0x2c0,
    BLOCK_OFFSET = 0x400, OWNER_OFFSET = 0x800, VICTIM_STEP = 0x2000,
    DP_BYTES = 256, TIMEOUT = 20000,
    MI_SP = 1, MI_DP = 0x20, DPC_BUSY_MASK = 0x740, RI_REFRESH = 0xa4700010u,
    SP_CLEAR_SIGNAL = SP_WSTATUS_CLEAR_SIG0 | SP_WSTATUS_CLEAR_SIG1 | SP_WSTATUS_CLEAR_SIG2,
    SP_SIGNAL = SP_STATUS_SIG0 | SP_STATUS_SIG1 | SP_STATUS_SIG2,
};
static const int8_t skews[] GRANT_CONST = {-36, -12, -8, -4, -2, 0, 2, 4, 8, 12, 36};
static const uint8_t marker_ages[] GRANT_CONST = {52, 72, 78, 82, 86, 90, 94, 102, 116, 128};
static const int8_t paired_skews[] GRANT_CONST = {-28, 0, 28};
static const uint8_t progress_ages[] GRANT_CONST = {110, 142, 196};
static const uint8_t local_delays[] GRANT_CONST = {4, 12, 27};
static const int8_t owner_skews[] GRANT_CONST = {-20, -12, -8, -4, 0, 4, 12};
static const uint8_t owner_delays[] GRANT_CONST = {1, 3, 8};
static const int8_t cache_skews[] GRANT_CONST = {-28, -8, 0, 8, 28};

enum {
    COHORTS = VISITS * PLACEMENTS * OWNERS,
    QUIET_ARMS = sizeof skews * REQUESTS, MARKER_ARMS = sizeof marker_ages,
    CUT_ARMS = sizeof progress_ages * 2 - 1 + 2 + sizeof local_delays * 2 + 2,
    CUT_GROUPS = sizeof paired_skews + 2, ARMS = QUIET_ARMS + MARKER_ARMS + CUT_ARMS * CUT_GROUPS,
    ROWS = COHORTS * ARMS,
    OWNER_ROWS = COHORTS * (sizeof owner_skews * (REQUESTS + sizeof owner_delays * 3 + 1) + MARKER_ARMS + 8),
    CACHE_ROWS = COHORTS * 2 * sizeof cache_skews * (REQUESTS + 2),
    VISIBLE_ROWS = COHORTS * (QUIET_ARMS + MARKER_ARMS + sizeof paired_skews * 4),
};

struct stamp { uint32_t lo, hi; };
struct grant_plan { uint32_t action, target, value, age, tap, tap_age, blocker, prime, victim, dirty; };
struct grant_clock {
    uint32_t epoch;
    struct stamp blocker, release, issue;
    uint32_t peer_value;
    struct stamp tap;
    uint32_t tap_value, prime_value, cause_before, cause_after;
};
struct row {
    uint32_t sequence, failed, visit, placement, blocker, request, observer;
    int32_t skew;
    uint32_t tap_age, local_delay, beam_before, beam_at, ri_before, ri_after;
    struct grant_clock clock;
    struct stamp sp_irq, dp_irq, sp_halt;
    uint32_t mi, ack, sp_status, sp_dram, sp_len, dp_current, dp_status, queue, local, local_peer, local_peer_end, payload_errors;
};
struct grant_report {
    uint32_t magic, version, ready, failed, complete, expected, profile, line;
    uint32_t arena, remote, prime, cpu_offset, sp_offset, dp_offset, blocker, sp_bytes, dp_bytes, blocker_bytes;
    uint32_t code, rsp_offer_pc, rsp_tap_pc, vi_control, vi_origin, vi_h, vi_v, vi_clock, mask, center;
    struct row row[ROWS];
};
#define report (*(struct grant_report *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof(struct grant_plan) == 40 && sizeof(struct grant_clock) == PGO_CLOCK_BYTES &&
               offsetof(struct grant_clock, tap) == PGO_CLOCK_TAP_LO && sizeof(struct row) == 184 &&
               OWNER_ROWS <= ROWS && CACHE_ROWS <= ROWS && VISIBLE_ROWS <= ROWS && sizeof report <= ACCU_probe_packet_BYTES, "Paired-grant packet and assembly layout");
_Static_assert(ARENA + 4096 <= SCAN && BLOCK_OFFSET + PGO_BLOCK_BYTES <= OWNER_OFFSET &&
               OWNER_OFFSET + PGO_OWNER_LONG_BYTES <= 4096 &&
               PGO_SP_BLOCK_DATA + PGO_OWNER_LONG_BYTES < PGO_SP_OWNER_DEST &&
               SCAN + 320 * 240 * sizeof(uint16_t) <= ACCU_SCRATCH_BASE - 0x80000000u + ACCU_grant_order_code_OFFSET &&
               REMOTE >= ACCU_EXPANSION_BASE && REMOTE + 4096 <= ACCU_EXPANSION_FIXTURE_END,
               "Arbiter sources, scanout, scratch runner and report are disjoint");

static volatile uint32_t *const sp = (void *)0xa4040000u, *const dp = (void *)0xa4100000u;
static volatile uint32_t *const vi = (void *)0xa4400000u, *const dmem = (void *)0xa4000000u, *const imem = (void *)0xa4001000u;
static volatile uint32_t *const mi = (void *)0xa4300008u;

extern const uint32_t accu_grant_cpu[], accu_grant_cpu_end[];
extern const uint32_t accu_grant_rsp[], accu_grant_rsp_end[], accu_grant_rsp_offer[], accu_grant_rsp_read[];
extern const uint32_t accu_grant_rsp_before[], accu_grant_rsp_after[];
typedef void (*grant_run_fn)(const struct grant_plan *, struct grant_clock *, const void *, const void *);

static inline uint32_t *cached(uint32_t address)
{
    return (void *)(uintptr_t)(0x80000000u | address);
}

static inline void fence(void)
{
    __asm__ volatile("sync" ::: "memory");
}

static inline uint32_t sp_word(unsigned i)
{
    return 0x67f94100u + i;
}

static inline uint32_t block_word(unsigned i)
{
    return 0x573f1000u + i;
}

static inline unsigned block_bytes(const struct row *r)
{
    return r->blocker == 1 ? PGO_BLOCK_BYTES : r->blocker;
}

static inline unsigned local_destination(void)
{
    return report.version == 4 || report.version >= 7 ? PGO_SP_OWNER_DEST : PGO_SP_DATA;
}

static GRANT_CODE void prepare_source(uint32_t page)
{
    uint32_t *const p = cached(page);
    const unsigned bytes = report.version == 4 || report.version >= 7 ? 4096 : 2048;
    memset(p, 0, bytes);
    p[PRIME_OFFSET / 4] = PRIME;
    p[CPU_OFFSET / 4] = DEMAND;
    p[DP_OFFSET / 4 - 1] = p[(DP_OFFSET + DP_BYTES) / 4] = OLD;
    p[(DP_OFFSET + DP_BYTES - 8) / 4] = 0xe9000000u;
    if (report.version >= 7)
        p[(DP_OFFSET + 8) / 4] = 0xe9000000u;
    for (unsigned i = 0; i < PGO_SP_BYTES / 4; ++i)
        p[SP_OFFSET / 4 + i] = sp_word(i);
    const unsigned block = (report.blocker - ARENA) / 4;
    for (unsigned i = 0; i < report.blocker_bytes / 4; ++i)
        p[block + i] = block_word(i);
    data_cache_hit_writeback_invalidate(p, bytes);
}

static GRANT_CODE bool align_beam(struct row *r)
{
    const uint32_t base = TICKS_READ();
    uint32_t prior = vi[4];
    do {
        const uint32_t now = vi[4];
        if ((prior & 0x3fe) == LINE - 2 && (now & 0x3fe) == LINE) {
            r->beam_before = prior;
            r->beam_at = now;
            return true;
        }
        prior = now;
    } while (TICKS_READ() - base < TICKS_FROM_MS(45));
    return false;
}

static GRANT_CODE void prepare_rsp_data(const struct row *r, uint32_t source,
                                       unsigned bytes, unsigned delay)
{
    const unsigned owner_bytes = block_bytes(r) ? block_bytes(r) : report.blocker_bytes;
    const unsigned dest = local_destination();
    for (unsigned i = 0; i < owner_bytes / 4; ++i)
        dmem[PGO_SP_BLOCK_DATA / 4 + i] = OLD;
    for (unsigned i = 0; i < bytes / 4; ++i)
        dmem[dest / 4 + i] = OLD;
    dmem[PGO_SP_BLOCK_DATA / 4 - 1] = dmem[(PGO_SP_BLOCK_DATA + owner_bytes) / 4] = OLD;
    dmem[dest / 4 - 1] = dmem[(dest + bytes) / 4] = OLD;
    dmem[PGO_SP_DEST / 4] = dest;
    dmem[PGO_SP_RESULT / 4] = dmem[PGO_SP_QUEUE / 4] = dmem[PGO_SP_PEER / 4] = dmem[PGO_SP_PEER_END / 4] = OLD;
    dmem[PGO_SP_SOURCE / 4] = source;
    dmem[PGO_SP_LEN / 4] = bytes - 1;
    dmem[PGO_SP_TAP_DELAY / 4] = delay;
}

static GRANT_CODE void prepare_rsp_release(void)
{
    REG(0xa4080000u) = 0;
    sp[4] = SP_CLEAR_SIGNAL | SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_BROKE;
    sp[0] = PGO_SP_BLOCK_DATA;
    sp[1] = report.blocker;
    fence();
}

static GRANT_CODE void stage_rsp(const struct row *r, uint32_t source, bool active)
{
    const unsigned dest = local_destination();
    const unsigned owner_bytes = block_bytes(r) ? block_bytes(r) : report.blocker_bytes;
    prepare_rsp_data(r, source, PGO_SP_BYTES, r->local_delay ? r->local_delay & 0xff : 4);
    imem[accu_grant_rsp_offer - accu_grant_rsp] = active ? *accu_grant_rsp_offer : 0;
    unsigned local = 0;
    if (r->observer == LOCAL_FIRST)
        local = dest;
    else if (r->observer == LOCAL_LAST)
        local = dest + PGO_SP_BYTES - 4;
    else if (r->observer == OWNER_LAST)
        local = PGO_SP_BLOCK_DATA + owner_bytes - 4;
    imem[accu_grant_rsp_read - accu_grant_rsp] = local ? 0x8c080000u | local : *accu_grant_rsp_read;
    const uint32_t observation = local ? (report.profile == DP_SP ? LOCAL_PEER_DP : LOCAL_PEER_IRQ) : 0;
    const uint32_t end_observer = local && report.profile == DP_SP ? LOCAL_PEER_END : 0;
    const bool before = r->local_delay & ORDER_BEFORE;
    imem[accu_grant_rsp_before - accu_grant_rsp] = before ? observation : 0;
    imem[accu_grant_rsp_before - accu_grant_rsp + 1] = before ? end_observer : 0;
    imem[accu_grant_rsp_after - accu_grant_rsp] = before ? 0 : observation;
    imem[accu_grant_rsp_after - accu_grant_rsp + 1] = before ? 0 : end_observer;
    prepare_rsp_release();
}

static GRANT_CODE uint32_t tap_address(const struct row *r)
{
    switch (r->observer) {
    case SP_STATUS_TAP: return 0xa4040010u;
    case SP_DRAM_TAP: return 0xa4040004u;
    case SP_LEN_TAP: return 0xa4040008u;
    case PEER_TAP: return report.profile == DP_SP ? 0xa4100008u : 0xa4300008u;
    default: return 0;
    }
}

static inline void note_edge(struct stamp *t, uint32_t lo, uint32_t hi, bool asserted)
{
    if (!t->hi) {
        if (asserted)
            t->hi = hi;
        else
            t->lo = lo;
    }
}

static GRANT_CODE void complete(struct row *r, bool active_dp)
{
    r->sp_irq.lo = r->clock.release.lo;
    if (active_dp && !r->dp_irq.lo)
        r->dp_irq.lo = r->clock.issue.lo;
    do {
        const uint32_t lo = TICKS_READ();
        const uint32_t raw = *mi;
        const uint32_t hi = TICKS_READ();
        note_edge(&r->sp_irq, lo, hi, raw & MI_SP);
        if (active_dp)
            note_edge(&r->dp_irq, lo, hi, raw & MI_DP);
        if (r->sp_irq.hi && (!active_dp || r->dp_irq.hi))
            break;
    } while (TICKS_READ() - r->clock.epoch < TIMEOUT);
    r->sp_halt.lo = r->clock.release.lo;
    do {
        const uint32_t lo = TICKS_READ();
        r->sp_status = sp[4];
        const uint32_t hi = TICKS_READ();
        note_edge(&r->sp_halt, lo, hi, r->sp_status & SP_STATUS_HALTED);
    } while (!r->sp_halt.hi && TICKS_READ() - r->clock.epoch < TIMEOUT);
    r->mi = *mi;
    r->sp_dram = sp[1];
    r->sp_len = sp[2];
    r->dp_current = dp[2];
    r->dp_status = dp[3];
    r->ri_after = REG(RI_REFRESH);
    if (!(r->mi & MI_SP) || !r->sp_irq.hi || (r->sp_status &
        (SP_STATUS_HALTED | SP_STATUS_BROKE | SP_STATUS_DMA_BUSY | SP_STATUS_DMA_FULL | SP_SIGNAL)) !=
        (SP_STATUS_HALTED | SP_STATUS_BROKE | SP_SIGNAL))
        r->failed |= BAD_SP;
    if (!!(r->mi & MI_DP) != active_dp || (active_dp && (!r->dp_irq.hi || (r->dp_status & DPC_BUSY_MASK))))
        r->failed |= BAD_DP;
    sp[4] = SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_SET_HALT;
    REG(0xa4300000u) = 0x800;
    fence();
    r->ack = *mi;
    if (r->ack & (MI_SP | MI_DP))
        r->failed |= BAD_ACK;
}

static GRANT_CODE unsigned check_payload(struct row *r, bool active_sp, uint32_t source, uint32_t list)
{
    if (r->sp_status & SP_STATUS_DMA_BUSY)
        return 1;
    r->queue = dmem[PGO_SP_QUEUE / 4];
    r->local = dmem[PGO_SP_RESULT / 4];
    r->local_peer = dmem[PGO_SP_PEER / 4];
    r->local_peer_end = dmem[PGO_SP_PEER_END / 4];
    const unsigned owner_bytes = block_bytes(r) ? block_bytes(r) : report.blocker_bytes;
    const unsigned dest = local_destination();
    unsigned bad = 0;
    for (unsigned i = 0; i < PGO_SP_BYTES / 4; ++i)
        bad += dmem[dest / 4 + i] != (active_sp ? sp_word(i) : OLD);
    for (unsigned i = 0; i < owner_bytes / 4; ++i)
        bad += dmem[PGO_SP_BLOCK_DATA / 4 + i] != (r->blocker ? block_word(i) : OLD);
    bad += dmem[dest / 4 - 1] != OLD || dmem[(dest + PGO_SP_BYTES) / 4] != OLD;
    bad += dmem[PGO_SP_BLOCK_DATA / 4 - 1] != OLD || dmem[(PGO_SP_BLOCK_DATA + owner_bytes) / 4] != OLD;
    if (r->observer == LOCAL_FIRST || r->observer == LOCAL_LAST) {
        const unsigned i = r->observer == LOCAL_FIRST ? 0 : PGO_SP_BYTES / 4 - 1;
        bad += r->local != OLD && (!active_sp || r->local != sp_word(i));
    } else if (r->observer == OWNER_LAST) {
        bad += r->local != OLD && (!r->blocker || r->local != block_word(owner_bytes / 4 - 1));
    } else {
        bad += r->local != 0;
    }
    if (active_sp)
        bad += r->sp_dram != source + PGO_SP_BYTES;
    bad += REG(list | 0xa0000000u) != 0 || REG((list + DP_BYTES - 8) | 0xa0000000u) != 0xe9000000u;
    bad += REG((list - 4) | 0xa0000000u) != OLD || REG((list + DP_BYTES) | 0xa0000000u) != OLD;
    return bad;
}

static inline uint32_t cache_tag(uint32_t address)
{
    return ((address & 0x1ffff000u) >> 4) | 0x80;
}

static GRANT_CODE void run_row(unsigned v, unsigned placement, unsigned blocker, unsigned requests, int skew,
                               unsigned observer, unsigned age, unsigned local_delay, unsigned cache_kind)
{
    struct row *const r = &report.row[report.complete];
    r->sequence = report.complete + 1;
    r->visit = v;
    r->placement = placement;
    r->blocker = blocker;
    r->request = requests | cache_kind << 8;
    r->skew = skew;
    r->observer = observer;
    r->tap_age = age;
    r->local_delay = local_delay;
    const uint32_t source = (placement == REMOTE_SP ? REMOTE : ARENA) + SP_OFFSET;
    const uint32_t peer = placement == REMOTE_PEER ? REMOTE : ARENA;
    const uint32_t list = peer + DP_OFFSET;
    const bool active_sp = requests != PEER_ONLY;
    const bool active_peer = requests != SP_ONLY;
    const bool active_dp = active_peer && report.profile == DP_SP;
    const uint32_t victim = peer + CPU_OFFSET + VICTIM_STEP;
    if (cache_kind) {
        data_cache_hit_writeback_invalidate(cached(victim), 16);
        REG(victim | 0xa0000000u) = OLD;
        fence();
    }
    stage_rsp(r, source, active_sp);
    if (report.profile == DP_SP) {
        dp[0] = list;
        fence();
        dp[1] = list;
        fence();
        const uint32_t start = TICKS_READ();
        while (dp[2] != list && TICKS_READ() - start < TIMEOUT) {}
        if (dp[2] != list || (*mi & MI_DP) || (dp[3] & DPC_BUSY_MASK)) {
            report.failed |= BAD_SETUP;
            r->failed |= BAD_SETUP;
            return;
        }
    }
    const struct grant_plan plan = {
        .action = active_dp ? PGO_END : active_peer ? PGO_LOAD : PGO_SHAM,
        .target = active_dp ? 0xa4100004u : (cache_kind ? 0x80000000u : 0xa0000000u) | (peer + CPU_OFFSET),
        .value = report.profile == DP_SP ? list + DP_BYTES : DEMAND,
        .age = CENTER + skew, .tap = tap_address(r), .tap_age = age,
        .blocker = blocker ? block_bytes(r) - 1 : 0, .prime = 0xa0000000u | (ARENA + PRIME_OFFSET),
        .victim = cache_kind ? 0x80000000u | victim : 0, .dirty = cache_kind == DIRTY ? DIRTY_WORD : 0,
    };
    if (!align_beam(r)) {
        r->failed = BAD_BEAM;
        report.failed |= r->failed;
        return;
    }
    if (!report.vi_h) {
        vi[0] = 0;
        fence();
    }
    r->ri_before = REG(RI_REFRESH);
    if (!!(vi[0] & 3) != !!report.vi_h)
        r->failed |= BAD_BEAM;
    void *const code = ACCU_SCRATCH(grant_order_code);
    ((grant_run_fn)code)(&plan, &r->clock, code, (uint8_t *)code + (accu_grant_cpu_end - accu_grant_cpu) * 4);
    complete(r, active_dp);
    if (active_dp && r->dp_current != list + DP_BYTES)
        r->failed |= BAD_DP;
    if (r->clock.prime_value != (PRIME ^ PGO_CONSUME) ||
        r->clock.peer_value != (active_dp ? plan.value : plan.value ^ PGO_CONSUME) ||
        r->clock.issue.lo - r->clock.release.hi < plan.age || r->clock.issue.hi - r->clock.issue.lo > 256 ||
        (plan.tap && r->clock.tap.lo - r->clock.release.hi < age))
        r->failed |= BAD_CLOCK;
    r->payload_errors = check_payload(r, active_sp, source, list);
    if (cache_kind) {
        const uint32_t before = cache_tag(victim);
        const uint32_t after = active_peer ? cache_tag(peer + CPU_OFFSET) : before;
        r->local_peer_end = REG(victim | 0xa0000000u);
        r->payload_errors += (r->clock.tap.lo & 0xffffff80u) != before ||
                             (r->clock.tap.hi & 0xffffff80u) != after || r->clock.tap_value != OLD;
        if (active_peer)
            r->payload_errors += r->local_peer_end != (cache_kind == DIRTY ? DIRTY_WORD : OLD);
    }
    if (r->payload_errors)
        r->failed |= BAD_DATA;
    report.failed |= r->failed;
    ++report.complete;
    if (!report.vi_h) {
        vi[0] = report.vi_control;
        fence();
    }
}

static inline unsigned ordered(unsigned i, unsigned count, unsigned reverse)
{
    return reverse ? count - 1 - i : i;
}

static GRANT_CODE void run_cohort(unsigned v, unsigned placement, bool blocker)
{
    for (unsigned i = 0; i < sizeof skews && !report.failed; ++i)
        for (unsigned p = 0; p < REQUESTS && !report.failed; ++p)
            run_row(v, placement, blocker, ordered(p, REQUESTS, v), skews[ordered(i, sizeof skews, v)], QUIET, 0, 0, UNCACHED);
    for (unsigned i = 0; i < sizeof marker_ages && !report.failed; ++i)
        run_row(v, placement, blocker, SP_ONLY, -42, SP_STATUS_TAP,
                marker_ages[ordered(i, sizeof marker_ages, v)], 0, UNCACHED);
    for (unsigned i = 0; i < CUT_GROUPS && !report.failed; ++i) {
        const unsigned group = ordered(i, CUT_GROUPS, v);
        const unsigned kind = group < sizeof paired_skews ? BOTH : group - sizeof paired_skews + SP_ONLY;
        const int skew = kind == BOTH ? paired_skews[group] : 0;
        for (unsigned j = 0; j < sizeof progress_ages && !report.failed; ++j) {
            const unsigned age = progress_ages[ordered(j, sizeof progress_ages, v)];
            for (unsigned k = 0; k < 2 && !report.failed; ++k) {
                const unsigned observer = ordered(k, 2, v) ? PEER_TAP : SP_DRAM_TAP;
                if (observer != PEER_TAP || age != progress_ages[sizeof progress_ages - 1])
                    run_row(v, placement, blocker, kind, skew, observer, age, 0, UNCACHED);
            }
        }
        if (!report.failed)
            run_row(v, placement, blocker, kind, skew, SP_STATUS_TAP, 98, 0, UNCACHED);
        if (!report.failed)
            run_row(v, placement, blocker, kind, skew, SP_LEN_TAP, 138, 0, UNCACHED);
        for (unsigned j = 0; j < sizeof local_delays && !report.failed; ++j)
            for (unsigned k = 0; k < 2 && !report.failed; ++k)
                run_row(v, placement, blocker, kind, skew, LOCAL_FIRST, 0,
                        local_delays[ordered(j, sizeof local_delays, v)] | (ordered(k, 2, v) ? ORDER_BEFORE : 0), UNCACHED);
        if (!report.failed)
            run_row(v, placement, blocker, kind, skew, LOCAL_LAST, 0, 27, UNCACHED);
        if (!report.failed)
            run_row(v, placement, blocker, kind, skew, OWNER_LAST, 0, 12 | ORDER_BEFORE, UNCACHED);
    }
}

static GRANT_CODE void run_owner_cohort(unsigned v, unsigned placement, unsigned bytes)
{
    for (unsigned i = 0; i < sizeof owner_skews && !report.failed; ++i) {
        const int skew = owner_skews[ordered(i, sizeof owner_skews, v)];
        for (unsigned p = 0; p < REQUESTS && !report.failed; ++p)
            run_row(v, placement, bytes, ordered(p, REQUESTS, v), skew, QUIET, 0, 0, UNCACHED);
        for (unsigned j = 0; j < sizeof owner_delays && !report.failed; ++j) {
            const unsigned delay = owner_delays[ordered(j, sizeof owner_delays, v)];
            run_row(v, placement, bytes, BOTH, skew, OWNER_LAST, 0, delay | ORDER_BEFORE, UNCACHED);
            for (unsigned k = 0; k < 2 && !report.failed; ++k)
                run_row(v, placement, bytes, BOTH, skew, LOCAL_FIRST, 0,
                        delay | (ordered(k, 2, v) ? ORDER_BEFORE : 0), UNCACHED);
        }
        if (!report.failed)
            run_row(v, placement, bytes, BOTH, skew, SP_DRAM_TAP, 152, 0, UNCACHED);
    }
    for (unsigned i = 0; i < sizeof marker_ages && !report.failed; ++i)
        run_row(v, placement, bytes, SP_ONLY, -42, SP_STATUS_TAP,
                marker_ages[ordered(i, sizeof marker_ages, v)], 0, UNCACHED);
    for (unsigned p = 0; p < REQUESTS && !report.failed; ++p)
        run_row(v, placement, bytes, ordered(p, REQUESTS, v), 28, QUIET, 0, 0, UNCACHED);
    for (unsigned j = 0; j < 3 && !report.failed; ++j) {
        static const uint8_t reverse_delays[] GRANT_CONST = {1, 17, 23};
        run_row(v, placement, bytes, BOTH, 28, OWNER_LAST, 0,
                reverse_delays[ordered(j, 3, v)] | ORDER_BEFORE, UNCACHED);
    }
    for (unsigned j = 0; j < 2 && !report.failed; ++j)
        run_row(v, placement, bytes, BOTH, 28, LOCAL_FIRST, 0, 17 | (ordered(j, 2, v) ? ORDER_BEFORE : 0), UNCACHED);
}

static GRANT_CODE void run_cache_cohort(unsigned v, unsigned placement, unsigned bytes)
{
    for (unsigned kind = 0; kind < 2 && !report.failed; ++kind) {
        const unsigned cache = CLEAN + ordered(kind, 2, v);
        for (unsigned i = 0; i < sizeof cache_skews && !report.failed; ++i) {
            const int skew = cache_skews[ordered(i, sizeof cache_skews, v)];
            for (unsigned p = 0; p < REQUESTS && !report.failed; ++p)
                run_row(v, placement, bytes, ordered(p, REQUESTS, v), skew, QUIET, 0, 0, cache);
            for (unsigned j = 0; j < 2 && !report.failed; ++j)
                run_row(v, placement, bytes, BOTH, skew, LOCAL_FIRST, 0,
                        8 | (ordered(j, 2, v) ? ORDER_BEFORE : 0), cache);
        }
    }
}

static GRANT_CODE void run_visible_cohort(unsigned v, unsigned placement, unsigned bytes)
{
    for (unsigned i = 0; i < sizeof skews && !report.failed; ++i)
        for (unsigned p = 0; p < REQUESTS && !report.failed; ++p)
            run_row(v, placement, bytes, ordered(p, REQUESTS, v), skews[ordered(i, sizeof skews, v)], QUIET, 0, 0, UNCACHED);
    for (unsigned i = 0; i < sizeof marker_ages && !report.failed; ++i)
        run_row(v, placement, bytes, SP_ONLY, -42, SP_STATUS_TAP,
                marker_ages[ordered(i, sizeof marker_ages, v)], 0, UNCACHED);
    for (unsigned i = 0; i < sizeof paired_skews && !report.failed; ++i) {
        const int skew = paired_skews[ordered(i, sizeof paired_skews, v)];
        run_row(v, placement, bytes, BOTH, skew, SP_DRAM_TAP, 142, 0, UNCACHED);
        if (!report.failed)
            run_row(v, placement, bytes, BOTH, skew, PEER_TAP, 142, 0, UNCACHED);
        for (unsigned j = 0; j < 2 && !report.failed; ++j)
            run_row(v, placement, bytes, BOTH, skew, LOCAL_FIRST, 0, 12 | (ordered(j, 2, v) ? ORDER_BEFORE : 0), UNCACHED);
    }
}

static GRANT_CODE void prepare_video(void)
{
    accu_probe_clear_buffers(cached(SCAN), 320 * 240 * sizeof(uint16_t));
    const uint32_t mode[14] = {
        0x13016, SCAN, 320, 1023, 0, 0x03e52239, 525, 3093, 0x0c150c15,
        0, 0x03ff0000, 0x000e0204, 0x200, 0x400,
    };
    accu_vi_stop_scanout();
    for (unsigned i = 1; i < 14; ++i)
        if (i != 4)
            vi[i] = mode[i];
    vi[0] = mode[0];
    fence();
    report.vi_control = vi[0];
    report.vi_origin = vi[1];
    report.vi_h = vi[9];
    report.vi_v = vi[10];
    report.vi_clock = vi[7];
}

enum { FIRST_BYTES = 8, FIRST_FINAL_BYTES = FIRST_BYTES * 2, OWNER_ONLY = 3, FIRST_REFRESH_ENABLED = 0x20000 };
enum { FIRST_CPU_TAG = OWNER_LAST + 1, FIRST_LOCAL_PAIR, FIRST_OWNER_PENDING, FIRST_LAUNCH, FIRST_LAUNCH_SHAM };
enum { FIRST_PEER_BEFORE = 0x10000, FIRST_LOCAL_MASK = 0xffff };
static const uint16_t first_cpu_ages[] GRANT_CONST = {206, 212, 220, 226, 232, 238, 244, 250, 266};
static const uint16_t first_local_slots[] GRANT_CONST = {172, 176, 180, 184, 188, 192, 196, 200, 212};
static const uint16_t first_cross_slots[] GRANT_CONST = {8, 44, 184, 196};
static const uint16_t first_pair_slots[] GRANT_CONST = {172, 180, 188, 192, 196, 204};
static const uint16_t first_status_ages[] GRANT_CONST = {82, 94, 106, 122};
static const uint16_t first_cpu_word_ages[] GRANT_CONST = {168, 220, 262};
enum {
    FIRST_CUTS = sizeof first_cpu_ages / sizeof *first_cpu_ages,
    FIRST_CROSS_CUTS = sizeof first_cross_slots / sizeof *first_cross_slots,
    FIRST_PAIR_CUTS = sizeof first_pair_slots / sizeof *first_pair_slots,
    FIRST_STATUS_CUTS = sizeof first_status_ages / sizeof *first_status_ages,
    FIRST_WORD_CUTS = sizeof first_cpu_word_ages / sizeof *first_cpu_word_ages,
    FIRST_LAUNCH_ROWS = VISITS * 3 * 2 * 8,
    FIRST_ROWS = VISITS * PLACEMENTS * 2 *
        (4 + FIRST_CUTS * 8 + FIRST_CROSS_CUTS + 2 * FIRST_PAIR_CUTS + FIRST_STATUS_CUTS + 2 * FIRST_WORD_CUTS)
        + VISITS * PLACEMENTS * 4,
};
_Static_assert(sizeof first_cpu_ages == sizeof first_local_slots, "First-grant CPU and RSP apertures");
struct first_extension {
    uint32_t current, end, status, mi;
    struct stamp offer;
};
_Static_assert((unsigned)FIRST_ROWS <= (unsigned)ROWS &&
    offsetof(struct grant_report, row) + FIRST_ROWS * (sizeof(struct row) + sizeof(struct first_extension))
        <= ACCU_probe_packet_BYTES, "First-grant trace must fit the scope mailbox");

extern const uint32_t accu_first_cpu[], accu_first_cpu_end[], accu_first_cpu_owner_offer[], accu_first_cpu_tap_base[];
extern const uint32_t accu_first_rsp[], accu_first_rsp_end[], accu_first_rsp_offer[], accu_first_rsp_read[];
extern const uint32_t accu_first_rsp_before[], accu_first_rsp_after[], accu_first_rsp_marker[];
extern const uint32_t accu_first_launch_rsp[], accu_first_launch_rsp_marker[], accu_first_launch_rsp_end[];
extern const uint32_t accu_first_launch_rsp_slots[], accu_first_launch_rsp_result[];

static inline bool first_local(unsigned observer)
{
    return observer == LOCAL_FIRST || observer == OWNER_LAST || observer == FIRST_LOCAL_PAIR ||
           observer == FIRST_OWNER_PENDING;
}

static FIRST_CODE void stage_first_rsp(const struct row *r, uint32_t source, bool active)
{
    const unsigned slots = r->local_delay & FIRST_LOCAL_MASK;
    const unsigned tap_entry = (accu_first_rsp_before - accu_first_rsp - slots) * sizeof(uint32_t);
    const unsigned dest = local_destination();
    prepare_rsp_data(r, source, FIRST_BYTES, tap_entry);
    imem[accu_first_rsp_offer - accu_first_rsp] = active ? *accu_first_rsp_offer : 0;
    const bool local = first_local(r->observer);
    const bool owner = r->observer == OWNER_LAST || r->observer == FIRST_OWNER_PENDING;
    const bool peer = r->observer == FIRST_LOCAL_PAIR || r->observer == FIRST_OWNER_PENDING;
    const unsigned word = owner ? PGO_SP_BLOCK_DATA + PGO_OWNER_LONG_BYTES - 4 : dest;
    imem[accu_first_rsp_read - accu_first_rsp] = local ? 0x8c080000u | word : *accu_first_rsp_read;
    const bool before = peer && (r->local_delay & FIRST_PEER_BEFORE);
    imem[accu_first_rsp_before - accu_first_rsp] = before ? LOCAL_PEER_DP : 0;
    imem[accu_first_rsp_before - accu_first_rsp + 1] = before ? LOCAL_PEER_END : 0;
    imem[accu_first_rsp_after - accu_first_rsp] = peer && !before ? LOCAL_PEER_DP : 0;
    imem[accu_first_rsp_after - accu_first_rsp + 1] = peer && !before ? LOCAL_PEER_END : 0;
    imem[accu_first_rsp_marker - accu_first_rsp] = local ? LOCAL_PEER_IRQ : 0;
    prepare_rsp_release();
}

static FIRST_CODE bool stage_first_launch(const struct row *r, uint32_t source, bool marker)
{
    prepare_rsp_data(r, source, FIRST_BYTES, 0);
    const unsigned pc = (accu_first_launch_rsp_marker - accu_first_launch_rsp) * sizeof(uint32_t);
    imem[pc / 4] = marker ? *accu_first_launch_rsp_marker : 0;
    REG(0xa4080000u) = 0;
    /* Bootstrap the scalar operands before the measured release with BREAK delivery off. */
    sp[4] = SP_WSTATUS_CLEAR_HALT | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR |
            SP_WSTATUS_CLEAR_SSTEP | SP_WSTATUS_CLEAR_INTR_BREAK;
    fence();
    const uint32_t start = TICKS_READ();
    while (!(sp[4] & SP_STATUS_BROKE) && TICKS_READ() - start < TIMEOUT) {}
    if (!(sp[4] & SP_STATUS_BROKE))
        return false;
    prepare_rsp_release();
    REG(0xa4080000u) = pc;
    fence();
    uint32_t *const offer = (uint32_t *)ACCU_SCRATCH(grant_order_code) +
                           (accu_first_cpu_owner_offer - accu_first_cpu);
    const uint32_t instruction = r->blocker ? *accu_first_cpu_owner_offer : 0;
    accu_install_code(offer, &instruction, sizeof instruction);
    return true;
}

static WORD_CODE bool stage_owner_tail(const struct row *r, uint32_t source)
{
    if (!stage_first_launch(r, source, false))
        return false;
    const unsigned first = accu_first_launch_rsp_slots - accu_first_launch_rsp;
    const bool sample = r->observer == OWNER_LAST;
    for (unsigned i = 0; i < PGO_LAUNCH_LOCAL_SLOTS; ++i)
        imem[first + i] = 0;
    if (sample) {
        const unsigned slot = first + r->local_delay;
        imem[slot] = 0x8c080000u | (PGO_SP_BLOCK_DATA + r->blocker - 4);
        imem[slot + 1] = LOCAL_PEER_IRQ;
    }
    const unsigned result = accu_first_launch_rsp_result - accu_first_launch_rsp;
    imem[result] = sample ? (0xac080000u | PGO_SP_RESULT) : *accu_first_launch_rsp_result;
    fence();
    return true;
}

static FIRST_CODE unsigned check_first_payload(struct row *r, bool active, uint32_t source, uint32_t list)
{
    if (r->sp_status & SP_STATUS_DMA_BUSY)
        return 1;
    const unsigned dest = local_destination();
    unsigned bad = 0;
    r->queue = dmem[PGO_SP_QUEUE / 4];
    r->local = dmem[PGO_SP_RESULT / 4];
    r->local_peer = dmem[PGO_SP_PEER / 4];
    r->local_peer_end = dmem[PGO_SP_PEER_END / 4];
    for (unsigned i = 0; i < (r->blocker ? r->blocker : PGO_OWNER_LONG_BYTES) / 4; ++i)
        bad += dmem[PGO_SP_BLOCK_DATA / 4 + i] != (r->blocker ? block_word(i) : OLD);
    for (unsigned i = 0; i < FIRST_BYTES / 4; ++i)
        bad += dmem[dest / 4 + i] != (active ? sp_word(i) : OLD);
    bad += dmem[dest / 4 - 1] != OLD || dmem[(dest + FIRST_BYTES) / 4] != OLD;
    bad += dmem[PGO_SP_BLOCK_DATA / 4 - 1] != OLD ||
           dmem[(PGO_SP_BLOCK_DATA + (r->blocker ? r->blocker : PGO_OWNER_LONG_BYTES)) / 4] != OLD;
    if (first_local(r->observer)) {
        const bool owner = r->observer == OWNER_LAST || r->observer == FIRST_OWNER_PENDING;
        const uint32_t new_word = owner ? block_word(r->blocker / 4 - 1) : sp_word(0);
        bad += r->local != OLD && (!(owner || active) || r->local != new_word);
    } else {
        bad += r->local != 0;
    }
    if (r->observer == FIRST_CPU_TAG)
        bad += r->clock.tap_value != OLD && (!active || r->clock.tap_value != sp_word(0));
    if (active)
        bad += r->sp_dram != source + FIRST_BYTES;
    bad += REG(list | 0xa0000000u) != 0 || REG((list + 4) | 0xa0000000u) != 0 ||
           REG((list + FIRST_BYTES) | 0xa0000000u) != 0xe9000000u ||
           REG((list + FIRST_BYTES + 4) | 0xa0000000u) != 0;
    bad += REG((list - 4) | 0xa0000000u) != OLD || REG((list + DP_BYTES) | 0xa0000000u) != OLD;
    return bad;
}

enum { PORT_OVERLAP = 0x20000, PORT_SHARED_DEST = PGO_SP_BLOCK_DATA + PGO_OWNER_LONG_BYTES - FIRST_BYTES };
enum { PORT_POST = FIRST_LAUNCH_SHAM + 1, PORT_DRY };
struct post_clock {
    struct grant_clock clock;
    struct stamp status;
};
_Static_assert(offsetof(struct post_clock, status) == PGO_CLOCK_BYTES, "Assembly stores the post-read bracket");

extern const uint32_t accu_first_cpu_tap_read[], accu_first_cpu_post_hook[], accu_first_cpu_return_hook[];
extern const uint32_t accu_first_cpu_post[], accu_first_cpu_post_return[], accu_first_cpu_post_end[];

static inline unsigned port_destination(const struct row *r)
{
    return r->local_delay & PORT_OVERLAP ? PORT_SHARED_DEST : PGO_SP_OWNER_DEST;
}

static WORD_CODE void install_port_instruction(const uint32_t *slot, uint32_t instruction)
{
    uint32_t *const code = (void *)ACCU_SCRATCH(grant_order_code);
    accu_install_code(code + (slot - accu_first_cpu), &instruction, sizeof instruction);
}

static inline uint32_t port_branch(const uint32_t *from, const uint32_t *to)
{
    return 0x10000000u | ((to - from - 1) & 0xffff);
}

static WORD_CODE void stage_local_port(struct row *r, uint32_t source)
{
    stage_first_rsp(r, source, true);
    const unsigned dest = port_destination(r);
    dmem[PGO_SP_DEST / 4] = dest;
    if (r->observer == LOCAL_FIRST)
        imem[accu_first_rsp_read - accu_first_rsp] = 0x8c080000u | dest;
    const bool post = r->observer == PORT_POST;
    install_port_instruction(accu_first_cpu_post_hook,
        post ? port_branch(accu_first_cpu_post_hook, accu_first_cpu_post) : *accu_first_cpu_post_hook);
    install_port_instruction(accu_first_cpu_return_hook,
        post ? port_branch(accu_first_cpu_return_hook, accu_first_cpu_post_return) : *accu_first_cpu_return_hook);
    install_port_instruction(accu_first_cpu_tap_read, r->observer == PORT_DRY ? 0x00003825u : *accu_first_cpu_tap_read);
    fence();
}

static WORD_CODE unsigned check_port_payload(struct row *r, uint32_t source)
{
    if (r->sp_status & SP_STATUS_DMA_BUSY)
        return 1;
    const unsigned dest = port_destination(r) / 4;
    const bool overlap = r->local_delay & PORT_OVERLAP;
    const unsigned owner = PGO_SP_BLOCK_DATA / 4;
    const unsigned words = PGO_OWNER_LONG_BYTES / 4;
    r->queue = dmem[PGO_SP_QUEUE / 4];
    r->local = dmem[PGO_SP_RESULT / 4];
    unsigned bad = r->sp_dram != source + FIRST_BYTES;
    for (unsigned i = 0; i < words - (overlap ? 2 : 0); ++i)
        bad += dmem[owner + i] != block_word(i);
    bad += dmem[dest] != sp_word(0) || dmem[dest + 1] != sp_word(1) ||
           dmem[dest + 2] != OLD || dmem[owner - 1] != OLD || dmem[owner + words] != OLD;
    if (!overlap)
        bad += dmem[dest - 1] != OLD;
    if (r->observer == LOCAL_FIRST || r->observer == FIRST_CPU_TAG || r->observer == PORT_POST) {
        const uint32_t data = r->observer == LOCAL_FIRST ? r->local : r->clock.tap_value;
        bad += data != OLD && data != sp_word(0) && (!overlap || data != block_word(words - 2));
    }
    return bad;
}

static FIRST_CODE void run_first_row(unsigned v, unsigned placement, unsigned requests, int skew,
                                     unsigned observer, unsigned age, unsigned delay, unsigned owner_bytes)
{
    if (report.failed)
        return;
    struct row *const r = &report.row[report.complete];
    struct first_extension *const extra =
        (void *)((uint8_t *)report.row + report.expected * sizeof(struct row));
    struct first_extension *const x = &extra[report.complete];
    r->sequence = report.complete + 1;
    r->visit = v;
    r->placement = placement;
    r->blocker = owner_bytes;
    r->request = requests;
    r->skew = skew;
    r->observer = observer;
    r->tap_age = age;
    r->local_delay = delay;
    const uint32_t source = (placement == REMOTE_SP ? REMOTE : ARENA) + SP_OFFSET;
    const uint32_t list = (placement == REMOTE_PEER ? REMOTE : ARENA) + DP_OFFSET;
    const bool active_sp = requests == BOTH || requests == SP_ONLY;
    const bool active_dp = requests == BOTH || requests == PEER_ONLY;
    if (report.version == 8) {
        if (!stage_first_launch(r, source, observer == FIRST_LAUNCH))
            r->failed |= BAD_SP;
    } else if (report.version == 10) {
        if (!stage_owner_tail(r, source))
            r->failed |= BAD_SP;
    } else if (report.version == 11) {
        stage_local_port(r, source);
    } else {
        stage_first_rsp(r, source, active_sp);
    }
    dp[0] = list;
    fence();
    dp[1] = list;
    fence();
    const uint32_t start = TICKS_READ();
    while (dp[2] != list && TICKS_READ() - start < TIMEOUT) {}
    if (dp[2] != list || (*mi & (MI_SP | MI_DP)) || (dp[3] & DPC_BUSY_MASK))
        r->failed |= BAD_SETUP;
    if (!align_beam(r))
        r->failed |= BAD_BEAM;
    if (r->failed) {
        report.failed |= r->failed;
        return;
    }
    vi[0] = 0;
    fence();
    r->ri_before = REG(RI_REFRESH);
    const bool port = report.version == 11;
    const bool post = port && observer == PORT_POST;
    const bool cpu_word = observer == FIRST_CPU_TAG || observer == PORT_POST || observer == PORT_DRY;
    const uint32_t tap = cpu_word ? 0xa4000000u + (port ? port_destination(r) : local_destination()) : tap_address(r);
    const struct grant_plan plan = {
        .action = active_dp ? PGO_END : PGO_SHAM,
        .value = list + FIRST_BYTES, .age = report.version == 8 ? 0 : CENTER + skew,
        .tap = tap, .tap_age = report.version == 8 ? UINT32_MAX : age,
        .blocker = owner_bytes ? owner_bytes - 1 : 0, .prime = 0xa0000000u | (ARENA + PRIME_OFFSET),
    };
    void *const code = ACCU_SCRATCH(grant_order_code);
    struct post_clock captured;
    /* A post-load visit retains the second MMIO bracket in registers
       until the same park closes, then exports it after the normal clock. */
    const uint32_t *const end = port ? accu_first_cpu_post_end : accu_first_cpu_end;
    ((grant_run_fn)code)(&plan, post ? &captured.clock : &r->clock, code,
                       (uint8_t *)code + (end - accu_first_cpu) * 4);
    if (post) {
        r->clock = captured.clock;
        x->offer = captured.status;
    }

    /* The register-only park has closed the short aperture. An IRQ from
       this second store cannot serve as the first-qword witness. */
    x->current = dp[2];
    x->end = dp[1];
    x->status = dp[3];
    x->mi = *mi;
    const uint32_t frontier = list + (active_dp ? FIRST_BYTES : 0);
    if ((x->mi & MI_DP) || x->current != frontier || x->end != frontier)
        r->failed |= BAD_DP;
    if (active_dp) {
        x->offer.lo = TICKS_READ();
        dp[1] = list + FIRST_FINAL_BYTES;
        fence();
        x->offer.hi = TICKS_READ();
        r->dp_irq.lo = x->offer.lo;
    }
    complete(r, active_dp);
    if (active_dp && r->dp_current != list + FIRST_FINAL_BYTES)
        r->failed |= BAD_DP;
    const uint32_t tap_base = report.version == 10 ? r->clock.blocker.hi : r->clock.release.hi;
    if (r->clock.prime_value != (PRIME ^ PGO_CONSUME) || (!post && r->clock.peer_value != plan.value) ||
        r->clock.issue.lo - r->clock.release.hi < plan.age ||
        (tap && r->clock.tap.lo - tap_base < age))
        r->failed |= BAD_CLOCK;
    if (!(r->ri_before & r->ri_after & FIRST_REFRESH_ENABLED) ||
        (post && (!x->offer.hi || (int32_t)(x->offer.lo - r->clock.tap.hi) < 0)) ||
        (port && observer == PORT_DRY && r->clock.tap_value))
        r->failed |= BAD_CLOCK;
    r->payload_errors = port ? check_port_payload(r, source) : check_first_payload(r, active_sp, source, list);
    if (r->payload_errors)
        r->failed |= BAD_DATA;
    vi[0] = report.vi_control;
    fence();
    report.failed |= r->failed;
    ++report.complete;
}

static inline void run_short_row(unsigned v, unsigned place, unsigned request, int skew,
                                 unsigned observer, unsigned age, unsigned delay)
{
    run_first_row(v, place, request, skew, observer, age, delay, PGO_OWNER_LONG_BYTES);
}

static FIRST_CODE void run_first_cohort(unsigned v, unsigned place, unsigned direction)
{
    const int skew = direction ? 28 : -20;
    for (unsigned i = 0; i < 4; ++i) {
        const unsigned req = ordered(i, 4, v);
        run_short_row(v, place, req, skew, QUIET, 0, 0);
        for (unsigned j = 0; j < FIRST_CUTS; ++j) {
            const unsigned k = ordered(j, FIRST_CUTS, v);
            const unsigned age = first_cpu_ages[k], slots = first_local_slots[k];
            if (req == BOTH || req == PEER_ONLY)
                run_short_row(v, place, req, skew, PEER_TAP, age, 0);
            if (req == BOTH || req == SP_ONLY) {
                run_short_row(v, place, req, skew, SP_DRAM_TAP, age, 0);
                run_short_row(v, place, req, skew, LOCAL_FIRST, 0, slots);
            }
            if (req == BOTH || req == OWNER_ONLY)
                run_short_row(v, place, req, skew, OWNER_LAST, 0, slots);
        }
        if (req == BOTH) {
            for (unsigned j = 0; j < FIRST_CROSS_CUTS; ++j) {
                const unsigned slots = first_cross_slots[ordered(j, FIRST_CROSS_CUTS, v)];
                run_short_row(v, place, req, skew, FIRST_OWNER_PENDING, 0, slots | FIRST_PEER_BEFORE);
            }
            for (unsigned j = 0; j < FIRST_PAIR_CUTS; ++j) {
                const unsigned slots = first_pair_slots[ordered(j, FIRST_PAIR_CUTS, v)];
                for (unsigned k = 0; k < 2; ++k)
                    run_short_row(v, place, req, skew, FIRST_LOCAL_PAIR, 0,
                                  slots | (ordered(k, 2, v) ? FIRST_PEER_BEFORE : 0));
            }
        }
        if (req == SP_ONLY) {
            for (unsigned j = 0; j < FIRST_STATUS_CUTS; ++j)
                run_short_row(v, place, req, -42, SP_STATUS_TAP,
                              first_status_ages[ordered(j, FIRST_STATUS_CUTS, v)], 0);
        }
        if (req == BOTH || req == SP_ONLY) {
            for (unsigned j = 0; j < FIRST_WORD_CUTS; ++j)
                run_short_row(v, place, req, skew, FIRST_CPU_TAG,
                              first_cpu_word_ages[ordered(j, FIRST_WORD_CUTS, v)], 0);
        }
    }
}

static FIRST_CODE void run_first_ready_cross(unsigned v, unsigned place)
{
    const int skews[] = {-8, 4};
    for (unsigned i = 0; i < 2; ++i)
        for (unsigned j = 0; j < 2; ++j)
            run_short_row(v, place, BOTH, skews[ordered(i, 2, v)], FIRST_OWNER_PENDING, 0,
                          first_cross_slots[ordered(j, 2, v)] | FIRST_PEER_BEFORE);
}

static FIRST_CODE void run_first_launch_cohort(unsigned v)
{
    for (unsigned i = 0; i < 3 && !report.failed; ++i) {
        const unsigned bytes = ordered(i, 3, v) * PGO_BLOCK_BYTES;
        for (unsigned j = 0; j < 8; ++j)
            for (unsigned k = 0; k < 2; ++k)
                run_first_row(v, SAME_PAGE, OWNER_ONLY, -42, FIRST_LAUNCH + ordered(k, 2, v),
                              0, j, bytes);
    }
}

/* The first qword only selects state. The audit appends its raster and
   FullSync after the read/write window. Neither marker is in that window. */
enum {
    COMMAND_COLOR_IMAGE = SCAN + 0x1000, COMMAND_PRIME = DP_OFFSET + 0xc0,
    COMMAND_FINAL_BYTES = 80, COMMAND_REPEATS = 2,
    COMMAND_OBSERVERS = 4, COMMAND_ORDERS = 3, COMMAND_WORDS = 2,
    COMMAND_ROWS = VISITS * COMMAND_REPEATS * COMMAND_ORDERS * COMMAND_WORDS * REQUESTS * COMMAND_OBSERVERS,
    OWNER_CUTS = 11, OWNER_TAIL_ROWS = VISITS * OWNERS * (2 * OWNER_CUTS + 1),
    COMMAND_BASE_COLOR = 0xf801f801u, COMMAND_FILL_COLOR = 0x07c107c1u,
    COMMAND_NOP_PAYLOAD = 0x003f003fu, COMMAND_AUDIT_COLOR = 0xffff1235u,
    COMMAND_SENTINEL = 0xbdefbdefu,
};
static const uint16_t owner_status_ages[OWNERS][OWNER_CUTS] GRANT_CONST = {
    {98, 112, 118, 124, 130, 136, 142, 148, 154, 166, 184},
    {206, 216, 222, 228, 234, 240, 246, 252, 258, 264, 276},
};
static const uint16_t owner_local_slots[OWNERS][OWNER_CUTS] GRANT_CONST = {
    {112, 124, 136, 144, 152, 160, 168, 176, 192, 208, 232},
    {272, 288, 296, 304, 312, 320, 324, 328, 332, 336, 344},
};
struct command_extension {
    struct first_extension first;
    uint32_t initial[2], writer[2], backing[2], color, reference, guard, guard_next;
};
_Static_assert((unsigned)COMMAND_ROWS <= (unsigned)ROWS && (unsigned)OWNER_TAIL_ROWS <= (unsigned)ROWS &&
               offsetof(struct grant_report, row) + COMMAND_ROWS * (sizeof(struct row) + sizeof(struct command_extension))
               <= ACCU_probe_packet_BYTES, "Command visibility packet fits the mailbox");
_Static_assert(COMMAND_PRIME + 24 <= DP_OFFSET + DP_BYTES && COMMAND_FINAL_BYTES < COMMAND_PRIME - DP_OFFSET &&
               COMMAND_COLOR_IMAGE + 32 < SCAN + 320 * 240 * sizeof(uint16_t), "Command and audit storage");

static WORD_CODE bool prime_command_color(void)
{
    const unsigned prime = ARENA + COMMAND_PRIME;
    volatile uint32_t *const list = (void *)(uintptr_t)(0xa0000000u | prime);
    list[0] = 0xe7000000u;
    list[1] = 0;
    list[2] = 0xf7000000u;
    list[3] = COMMAND_BASE_COLOR;
    list[4] = 0xe9000000u;
    list[5] = 0;
    fence();
    dp[0] = prime;
    fence();
    dp[1] = prime + 24;
    fence();
    const uint32_t start = TICKS_READ();
    while (!(*mi & MI_DP) && TICKS_READ() - start < TIMEOUT) {}
    const bool settled = (*mi & MI_DP) && dp[2] == prime + 24 && !(dp[3] & DPC_BUSY_MASK);
    REG(0xa4300000u) = 0x800;
    fence();
    return settled && !(*mi & MI_DP);
}

static WORD_CODE void stage_command_words(struct command_extension *x, bool swap)
{
    const uint32_t list = ARENA + DP_OFFSET;
    volatile uint32_t *const words = (void *)(uintptr_t)(0xa0000000u | list);
    const uint32_t audit[] = {
        0xe7000000, 0, 0xff100007, COMMAND_COLOR_IMAGE, 0xed000000, 0x00020008,
        0xef300000, 0, 0xf6004000, 0,
        0xe7000000, 0, 0xf7000000, COMMAND_AUDIT_COLOR, 0xf6014000, 0x00010000,
        0xe9000000, 0,
    };
    _Static_assert(sizeof audit + 8 == COMMAND_FINAL_BYTES, "Command audit END");
    x->initial[0] = swap ? 0xf7000000u : 0;
    x->initial[1] = swap ? COMMAND_FILL_COLOR : COMMAND_NOP_PAYLOAD;
    x->writer[0] = swap ? 0 : 0xf7000000u;
    x->writer[1] = swap ? COMMAND_NOP_PAYLOAD : COMMAND_FILL_COLOR;
    words[0] = x->initial[0];
    words[1] = x->initial[1];
    for (unsigned i = 0; i < sizeof audit / sizeof *audit; ++i)
        words[i + 2] = audit[i];
    words[COMMAND_FINAL_BYTES / 4] = OLD;
    volatile uint32_t *const surface = (void *)(uintptr_t)(0xa0000000u | COMMAND_COLOR_IMAGE);
    for (unsigned i = 0; i < 8; ++i)
        surface[i] = COMMAND_SENTINEL;
    const unsigned dest = local_destination() / 4;
    dmem[dest] = x->writer[0];
    dmem[dest + 1] = x->writer[1];
    fence();
}

static WORD_CODE unsigned check_command_payload(struct row *r, struct command_extension *x, bool write, bool draw, bool swap)
{
    if (r->sp_status & SP_STATUS_DMA_BUSY)
        return 1;
    const unsigned dest = local_destination() / 4;
    const uint32_t list = ARENA + DP_OFFSET;
    volatile uint32_t *const words = (void *)(uintptr_t)(0xa0000000u | list);
    const volatile uint32_t *const surface = (void *)(uintptr_t)(0xa0000000u | COMMAND_COLOR_IMAGE);
    r->queue = dmem[PGO_SP_QUEUE / 4];
    r->local = dmem[PGO_SP_RESULT / 4];
    r->local_peer = dmem[PGO_SP_PEER / 4];
    r->local_peer_end = dmem[PGO_SP_PEER_END / 4];
    x->backing[0] = words[0];
    x->backing[1] = words[1];
    x->color = surface[0];
    x->guard = surface[1];
    x->reference = surface[2];
    x->guard_next = surface[4];
    unsigned bad = x->reference != COMMAND_AUDIT_COLOR || x->guard != COMMAND_SENTINEL ||
                   x->guard_next != COMMAND_SENTINEL || surface[3] != COMMAND_SENTINEL;
    if (write && draw)
        bad += x->color != COMMAND_BASE_COLOR && x->color != COMMAND_FILL_COLOR && x->color != COMMAND_NOP_PAYLOAD;
    else
        bad += x->color != (draw && swap ? COMMAND_FILL_COLOR : COMMAND_BASE_COLOR);
    const uint32_t *const expected = write ? x->writer : x->initial;
    bad += x->backing[0] != expected[0] || x->backing[1] != expected[1];
    bad += words[-1] != OLD || words[COMMAND_FINAL_BYTES / 4] != OLD || words[DP_BYTES / 4] != OLD;
    bad += dmem[dest - 1] != OLD || dmem[dest] != x->writer[0] ||
           dmem[dest + 1] != x->writer[1] || dmem[dest + 2] != OLD;
    for (unsigned i = 0; i < PGO_OWNER_LONG_BYTES / 4; ++i)
        bad += dmem[PGO_SP_BLOCK_DATA / 4 + i] != block_word(i);
    bad += dmem[PGO_SP_BLOCK_DATA / 4 - 1] != OLD ||
           dmem[(PGO_SP_BLOCK_DATA + PGO_OWNER_LONG_BYTES) / 4] != OLD;
    if (r->observer == FIRST_OWNER_PENDING)
        bad += r->local != OLD && r->local != block_word(PGO_OWNER_LONG_BYTES / 4 - 1);
    if (write)
        bad += r->sp_dram != list + 8;
    return bad;
}

static WORD_CODE void run_command_row(unsigned v, unsigned req, int skew, bool swap, unsigned repeat,
                                     unsigned observer, unsigned slots)
{
    if (report.failed)
        return;
    struct row *const r = &report.row[report.complete];
    struct command_extension *const extras = (void *)(report.row + report.expected);
    struct command_extension *const x = &extras[report.complete];
    r->sequence = report.complete + 1;
    r->visit = v;
    r->blocker = PGO_OWNER_LONG_BYTES;
    r->request = req;
    r->skew = skew;
    r->observer = observer;
    r->tap_age = repeat;
    r->local_delay = slots | (observer == FIRST_OWNER_PENDING ? FIRST_PEER_BEFORE : 0);
    const bool write = req != PEER_ONLY;
    const bool draw = req != SP_ONLY;
    const uint32_t list = ARENA + DP_OFFSET;
    if (!prime_command_color())
        r->failed |= BAD_SETUP;
    stage_first_rsp(r, list, false);
    if (write)
        imem[accu_first_rsp_offer - accu_first_rsp] = 0x40821800u; /* MTC0 r2, SP_WR_LEN */
    stage_command_words(x, swap);
    dp[0] = list;
    fence();
    dp[1] = list;
    fence();
    const uint32_t start = TICKS_READ();
    while (dp[2] != list && TICKS_READ() - start < TIMEOUT) {}
    if (dp[2] != list || (*mi & (MI_SP | MI_DP)) || (dp[3] & DPC_BUSY_MASK))
        r->failed |= BAD_SETUP;
    if (!align_beam(r))
        r->failed |= BAD_BEAM;
    if (r->failed) {
        report.failed |= r->failed;
        return;
    }
    vi[0] = 0;
    fence();
    r->ri_before = REG(RI_REFRESH);
    const struct grant_plan plan = {
        .action = draw ? PGO_END : PGO_SHAM,
        .value = list + 8, .age = CENTER + skew, .blocker = PGO_OWNER_LONG_BYTES - 1,
        .prime = 0xa0000000u | (ARENA + PRIME_OFFSET),
    };
    void *const code = ACCU_SCRATCH(grant_order_code);
    ((grant_run_fn)code)(&plan, &r->clock, code, (uint8_t *)code + (accu_first_cpu_end - accu_first_cpu) * 4);
    struct first_extension *const a = &x->first;
    a->current = dp[2];
    a->end = dp[1];
    a->status = dp[3];
    a->mi = *mi;
    const uint32_t first_end = list + (draw ? 8 : 0);
    if (a->current != first_end || a->end != first_end || (a->mi & MI_DP))
        r->failed |= BAD_DP;
    a->offer.lo = TICKS_READ();
    if (!draw) {
        /* Audit the SP-only control without submitting the rewritten qword. */
        dp[0] = list + 8;
        fence();
    }
    dp[1] = list + COMMAND_FINAL_BYTES;
    fence();
    a->offer.hi = TICKS_READ();
    r->dp_irq.lo = a->offer.lo;
    complete(r, true);
    if (r->dp_current != list + COMMAND_FINAL_BYTES)
        r->failed |= BAD_DP;
    if (!(r->ri_before & r->ri_after & FIRST_REFRESH_ENABLED) ||
        r->clock.prime_value != (PRIME ^ PGO_CONSUME) || r->clock.peer_value != plan.value ||
        r->clock.issue.lo - r->clock.release.hi < plan.age)
        r->failed |= BAD_CLOCK;
    r->payload_errors = check_command_payload(r, x, write, draw, swap);
    if (r->payload_errors)
        r->failed |= BAD_DATA;
    vi[0] = report.vi_control;
    fence();
    report.failed |= r->failed;
    ++report.complete;
}

static WORD_CODE void run_command_cohort(unsigned v)
{
    const int skews[COMMAND_ORDERS] = {-20, 28, 216};
    const unsigned positions[COMMAND_OBSERVERS] = {0, 8, 44, 188};
    for (unsigned n = 0; n < COMMAND_REPEATS; ++n)
        for (unsigned o = 0; o < COMMAND_ORDERS; ++o)
            for (unsigned swap = 0; swap < COMMAND_WORDS; ++swap)
                for (unsigned req = 0; req < REQUESTS; ++req)
                    for (unsigned obs = 0; obs < COMMAND_OBSERVERS; ++obs) {
                        const unsigned index = ordered(obs, COMMAND_OBSERVERS, v);
                        run_command_row(v, ordered(req, REQUESTS, v), skews[ordered(o, COMMAND_ORDERS, v)],
                                        ordered(swap, COMMAND_WORDS, v), n,
                                        index ? FIRST_OWNER_PENDING : QUIET, positions[index]);
                    }
}

static WORD_CODE void run_owner_tail_cohort(unsigned v)
{
    for (unsigned i = 0; i < OWNERS; ++i) {
        const unsigned mode = ordered(i, OWNERS, v);
        const unsigned bytes = (mode + 1) * PGO_BLOCK_BYTES;
        run_first_row(v, SAME_PAGE, OWNER_ONLY, -42, FIRST_LAUNCH_SHAM, 0, 0, bytes);
        for (unsigned j = 0; j < OWNER_CUTS; ++j) {
            const unsigned k = ordered(j, OWNER_CUTS, v);
            for (unsigned o = 0; o < 2; ++o) {
                const bool local = ordered(o, 2, v);
                run_first_row(v, SAME_PAGE, OWNER_ONLY, -42, local ? OWNER_LAST : SP_STATUS_TAP,
                              local ? 0 : owner_status_ages[mode][k], local ? owner_local_slots[mode][k] : 0, bytes);
            }
        }
    }
}

static const uint16_t port_ages[] GRANT_CONST = {168, 220, 228, 236, 244, 252, 262};
static const uint16_t port_slots[] GRANT_CONST = {80, 144, 168, 176, 184, 188, 192, 196, 204, 218};
enum {
    PORT_AGES = sizeof port_ages / sizeof *port_ages, PORT_SLOTS = sizeof port_slots / sizeof *port_slots,
    PORT_OBSERVERS = 4, PORT_ROWS = VISITS * 2 * (1 + PORT_OBSERVERS * PORT_AGES + PORT_SLOTS),
};
_Static_assert((unsigned)PORT_ROWS <= (unsigned)ROWS, "Local port visits fit the shared packet");

static WORD_CODE void run_port_cohort(unsigned v)
{
    const unsigned taps[PORT_OBSERVERS] = {PORT_DRY, FIRST_CPU_TAG, PORT_POST, SP_STATUS_TAP};
    for (unsigned i = 0; i < 2; ++i) {
        const unsigned flags = ordered(i, 2, v) ? PORT_OVERLAP : 0;
        run_short_row(v, SAME_PAGE, SP_ONLY, -20, QUIET, 0, flags);
        for (unsigned j = 0; j < PORT_AGES; ++j)
            for (unsigned o = 0; o < PORT_OBSERVERS; ++o)
                run_short_row(v, SAME_PAGE, SP_ONLY, -20, taps[ordered(o, PORT_OBSERVERS, v)],
                              port_ages[ordered(j, PORT_AGES, v)], flags);
        for (unsigned j = 0; j < PORT_SLOTS; ++j)
            run_short_row(v, SAME_PAGE, SP_ONLY, -20, LOCAL_FIRST, 0,
                          port_slots[ordered(j, PORT_SLOTS, v)] | flags);
    }
}

GRANT_CODE void accu_rdram_grant_order(struct accu_result *result, unsigned scope)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    memset(&report, 0, sizeof report);
    report.magic = MAGIC;
    const bool owner_scope = scope == ACCU_GRANT_CPU_OWNER || scope == ACCU_GRANT_DP_OWNER;
    const bool cache_scope = scope == ACCU_GRANT_CPU_CACHE;
    const bool visible_scope = scope == ACCU_GRANT_CPU_VISIBLE || scope == ACCU_GRANT_DP_VISIBLE;
    const bool launch_scope = scope == ACCU_GRANT_FIRST_LAUNCH;
    const bool command_scope = scope == ACCU_GRANT_COMMAND_WORD;
    const bool owner_tail_scope = scope == ACCU_GRANT_OWNER_TAIL;
    const bool port_scope = scope == ACCU_GRANT_LOCAL_PORT;
    const bool launch_program = launch_scope || owner_tail_scope;
    const bool first_scope = scope == ACCU_GRANT_FIRST || launch_program || command_scope || port_scope;
    report.version = port_scope ? 11 : owner_tail_scope ? 10 : command_scope ? 9 : launch_scope ? 8 : first_scope ? 7 : visible_scope ? 6 : cache_scope ? 5 : owner_scope ? 4 : 3;
    report.expected = port_scope ? PORT_ROWS : owner_tail_scope ? OWNER_TAIL_ROWS : command_scope ? COMMAND_ROWS : launch_scope ? FIRST_LAUNCH_ROWS : first_scope ? FIRST_ROWS : visible_scope ? VISIBLE_ROWS : cache_scope ? CACHE_ROWS : owner_scope ? OWNER_ROWS : ROWS;
    report.profile = (first_scope || scope == ACCU_GRANT_DP_SP || scope == ACCU_GRANT_DP_OWNER || scope == ACCU_GRANT_DP_VISIBLE) ? DP_SP : CPU_SP;
    report.center = CENTER;
    report.line = LINE;
    report.arena = ARENA;
    report.remote = REMOTE;
    report.prime = ARENA + PRIME_OFFSET;
    report.cpu_offset = CPU_OFFSET;
    report.sp_offset = SP_OFFSET;
    report.dp_offset = DP_OFFSET;
    report.blocker = ARENA + ((owner_scope || first_scope) ? OWNER_OFFSET : BLOCK_OFFSET);
    report.sp_bytes = first_scope ? FIRST_BYTES : PGO_SP_BYTES;
    report.dp_bytes = first_scope ? FIRST_BYTES : DP_BYTES;
    report.blocker_bytes = (owner_scope || first_scope) ? PGO_OWNER_LONG_BYTES : PGO_BLOCK_BYTES;
    report.code = (uint32_t)(uintptr_t)ACCU_SCRATCH(grant_order_code);
    const uint32_t *const rsp_code = launch_program ? accu_first_launch_rsp : first_scope ? accu_first_rsp : accu_grant_rsp;
    const uint32_t *const rsp_end = launch_program ? accu_first_launch_rsp_end : first_scope ? accu_first_rsp_end : accu_grant_rsp_end;
    const uint32_t *const rsp_offer = launch_program ? accu_first_launch_rsp_marker : first_scope ? accu_first_rsp_offer : accu_grant_rsp_offer;
    const uint32_t *const rsp_read = owner_tail_scope ? accu_first_launch_rsp_slots : launch_program ? accu_first_launch_rsp_marker : first_scope ? accu_first_rsp_read : accu_grant_rsp_read;
    const uint32_t *const cpu_code = first_scope ? accu_first_cpu : accu_grant_cpu;
    const uint32_t *const cpu_end = port_scope ? accu_first_cpu_post_end : first_scope ? accu_first_cpu_end : accu_grant_cpu_end;
    report.rsp_offer_pc = (uint32_t)(rsp_offer - rsp_code) * 4;
    report.rsp_tap_pc = (uint32_t)(rsp_read - rsp_code) * 4;
    const size_t code_bytes = (cpu_end - cpu_code) * sizeof(uint32_t);
    if (code_bytes > ACCU_grant_order_code_BYTES || rsp_end - rsp_code > 1024 || REG(0xa4500004u) || (REG(0xa450000cu) & 0xc0000000u) ||
        ((REG(0xa4600010u) | REG(0xa4800018u)) & 3) || (*mi & (MI_SP | MI_DP))) {
        report.failed = BAD_SETUP;
    } else {
        C0_WRITE_STATUS(C0_STATUS() & ~1u);
        mi[1] = 0x556; /* Only SP can reach IP2. CPU exception delivery stays masked. */
        report.mask = mi[1];
        dp[3] = 0x15;
        fence();
        prepare_source(ARENA);
        prepare_source(REMOTE);
        prepare_video();
        struct row settle;
        if (!align_beam(&settle))
            report.failed = BAD_BEAM;
        if (visible_scope) {
            if (!align_beam(&settle))
                report.failed = BAD_BEAM;
            vi[10] = 0x002501ff;
            vi[9] = 0x006c02ec;
            fence();
            report.vi_h = vi[9];
            report.vi_v = vi[10];
        }
        accu_install_code(ACCU_SCRATCH(grant_order_code), cpu_code, code_bytes);
        if (owner_tail_scope) {
            /* Change only the tap wait's register operand, from release to RD_LEN close. */
            const uint32_t op = (*accu_first_cpu_tap_base & ~(31u << 16)) | 18u << 16;
            uint32_t *const code = (void *)ACCU_SCRATCH(grant_order_code);
            accu_install_code(code + (accu_first_cpu_tap_base - accu_first_cpu), &op, sizeof op);
        }
        for (unsigned i = 0; i < (unsigned)(rsp_end - rsp_code); ++i)
            imem[i] = rsp_code[i];
        for (unsigned visit = 0; visit < VISITS && !report.failed; ++visit) {
            if (port_scope) {
                run_port_cohort(visit);
                continue;
            }
            if (command_scope) {
                run_command_cohort(visit);
                continue;
            }
            if (owner_tail_scope) {
                run_owner_tail_cohort(visit);
                continue;
            }
            if (launch_scope) {
                run_first_launch_cohort(visit);
                continue;
            }
            for (unsigned p = 0; p < PLACEMENTS && !report.failed; ++p)
                for (unsigned b = 0; b < OWNERS && !report.failed; ++b) {
                    const unsigned owner = ordered(b, OWNERS, visit);
                    if (first_scope)
                        run_first_cohort(visit, ordered(p, PLACEMENTS, visit), owner);
                    else if (visible_scope)
                        run_visible_cohort(visit, ordered(p, PLACEMENTS, visit), owner ? PGO_BLOCK_BYTES : 0);
                    else if (cache_scope)
                        run_cache_cohort(visit, ordered(p, PLACEMENTS, visit), owner ? PGO_BLOCK_BYTES : 0);
                    else if (owner_scope)
                        run_owner_cohort(visit, ordered(p, PLACEMENTS, visit), owner ? PGO_OWNER_LONG_BYTES : PGO_BLOCK_BYTES);
                    else
                        run_cohort(visit, ordered(p, PLACEMENTS, visit), owner);
                }
            if (first_scope)
                for (unsigned p = 0; p < PLACEMENTS && !report.failed; ++p)
                    run_first_ready_cross(visit, ordered(p, PLACEMENTS, visit));
        }
    }
    if (report.complete != report.expected)
        report.failed |= BAD_SETUP;
    report.ready = 1;
    const size_t extra_bytes = command_scope ? sizeof(struct command_extension) :
                               first_scope ? sizeof(struct first_extension) : 0;
    const size_t packet_bytes = offsetof(struct grant_report, row) + report.expected * (sizeof(struct row) + extra_bytes);
    data_cache_hit_writeback(&report, packet_bytes);
    accu_probe_capture(ACCU_RDP_MAPPED_SP_PHASE, &report, packet_bytes);
    accu_exact(result, report.failed, 0);
}

#define ROW_CODE __attribute__((noinline, section(".text.accu64.after_scopes.final.6.rdram_post_grant")))

enum {
    RHG_MAGIC = 0x52484731, RHG_PAIRS = 2, RHG_MODES = 6, RHG_AGES = 4, RHG_PHASES = 3,
    RHG_ROWS = VISITS * RHG_PAIRS * 2 * 2 * RHG_MODES * RHG_AGES * RHG_PHASES,
    RHG_PENDING_ROWS = VISITS * 2 * 2 * 2 * RHG_AGES * RHG_PHASES,
    RHG_PENDING_TAPS = VISITS * 2 * 2 * 2,
    RHG_LATE_BASE = 240, RHG_BRIDGE_BASE = 220, RHG_LATE_PHASES = 9,
    RHG_LATE_ROWS = VISITS * 2 * 2 * 2 * RHG_AGES * RHG_LATE_PHASES,
    RHG_NEAR = ARENA + OWNER_OFFSET, RHG_CLEAN_PRIME = ARENA + 0x1040,
    RHG_TAG_HIGH = 0xb921af64u, RHG_TAG_LOW = 0x392ed5c8u, RHG_TOUCH = 0xc8b73d00u,
};
static const uint16_t row_ages[RHG_AGES] GRANT_CONST = {0, 304, 340, 404};

struct row_history_plan { uint32_t mode, end, target, prime, age, retouch, checkpoint; };
struct row_history_clock {
    uint32_t epoch, sp_offer, sp_done, dp_offer, dp_done, current, sp_status, dp_status;
    struct stamp demand;
    uint32_t result, prime, timeout, aux_offer, retouch_value, checkpoint;
};
struct row_history_visit {
    uint32_t sequence, failed, visit, pair, swap, probe, mode, age;
    uint32_t sp_source, list, target, retouch, beam_before, beam_at, ri_before, ri_after;
    struct row_history_clock clock;
    uint32_t pre_dp_current, pre_dp_end, pre_dp_status, pre_sp_status, sp_dram, sp_len, mi, ack;
    struct stamp fullsync, dp_irq;
    uint32_t tag_hi, tag_lo, dp_final, errors;
    uint32_t phase, pending_tap, rsp_queue, owner_tail, pending_current, pending_end;
};
struct row_history_packet {
    uint32_t magic, version, ready, failed, complete, count, vi_control, vi_origin, vi_h, vi_v;
    uint32_t line, code, rsp_offer_pc, demand_pc, checkpoint, prime;
    struct row_history_visit rows[RHG_ROWS];
};
#define row_history (*(struct row_history_packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof(struct row_history_plan) == 28 && sizeof(struct row_history_clock) == RHG_CLOCK_BYTES &&
               offsetof(struct row_history_clock, demand) == 32 && sizeof(struct row_history_visit) == 216 &&
               sizeof row_history <= ACCU_probe_packet_BYTES && RHG_LATE_ROWS <= RHG_ROWS &&
               RHG_PENDING_ROWS + RHG_PENDING_TAPS <= RHG_ROWS, "Post-grant observer packet and worker layout");

extern const uint32_t accu_row_cpu[], accu_row_cpu_end[], accu_row_cpu_load[];
extern const uint32_t accu_row_rsp[], accu_row_rsp_end[], accu_row_rsp_offer[];
extern const uint32_t accu_first_rsp_drain[];
typedef void (*row_history_worker)(const struct row_history_plan *, struct row_history_clock *,
                                   const void *, const void *);

static ROW_CODE void seed_row_history(uint32_t page, unsigned number)
{
    volatile uint32_t *const ram = (void *)(uintptr_t)(0xa0000000u | page);
    ram[PRIME_OFFSET / 4] = RHG_TOUCH | number;
    ram[CPU_OFFSET / 4] = DEMAND;
    ram[SP_OFFSET / 4] = RHG_TAG_HIGH | number;
    ram[SP_OFFSET / 4 + 1] = RHG_TAG_LOW | number;
    ram[DP_OFFSET / 4 - 1] = OLD;
    ram[DP_OFFSET / 4] = 0;
    ram[DP_OFFSET / 4 + 1] = 0;
    ram[DP_OFFSET / 4 + 2] = 0xe9000000u;
    ram[DP_OFFSET / 4 + 3] = 0;
    ram[DP_OFFSET / 4 + 4] = OLD;
    fence();
}

static ROW_CODE void stage_pending_row(const struct row_history_visit *r)
{
    const unsigned sample = r->pending_tap;
    const unsigned before = accu_first_rsp_before - accu_first_rsp;
    /* The original offer PC and its 96-slot lead are retained. Jump from
       the post-tap marker slot to the drain loop instead of parking. */
    dmem[PGO_SP_LEN / 4] = 7;
    dmem[PGO_SP_DEST / 4] = PGO_SP_OWNER_DEST;
    dmem[PGO_SP_TAP_DELAY / 4] = (before - sample) * 4;
    for (unsigned i = PGO_SP_BLOCK_DATA / 4 - 1; i <= (PGO_SP_BLOCK_DATA + PGO_OWNER_LONG_BYTES) / 4; ++i)
        dmem[i] = OLD;
    for (unsigned i = PGO_SP_OWNER_DEST / 4 - 1; i <= PGO_SP_OWNER_DEST / 4 + 2; ++i)
        dmem[i] = OLD;
    imem[before] = sample ? LOCAL_PEER_DP : 0;
    imem[before + 1] = sample ? LOCAL_PEER_END : 0;
    imem[accu_first_rsp_read - accu_first_rsp] =
        sample ? (0x8c080000u | (PGO_SP_BLOCK_DATA + PGO_OWNER_LONG_BYTES - 4)) : *accu_first_rsp_read;
    imem[accu_first_rsp_marker - accu_first_rsp] = 0x08000000u | (accu_first_rsp_drain - accu_first_rsp);
    sp[0] = PGO_SP_BLOCK_DATA;
    sp[1] = RHG_NEAR;
}

static ROW_CODE void finish_row_history(struct row_history_visit *r, bool sp_active, bool dp_active,
                                        uint32_t tag_class)
{
    /* These MMIO, backing and guard reads follow the architectural demand close. */
    r->pre_dp_current = dp[2];
    r->pre_dp_end = dp[1];
    r->pre_dp_status = dp[3];
    r->pre_sp_status = sp[4];
    r->sp_dram = sp[1];
    r->sp_len = sp[2];
    r->mi = *mi;
    const uint32_t frontier = r->list + (dp_active ? 8 : 0);
    if ((r->mi & MI_DP) || r->pre_dp_current != frontier || r->pre_dp_end != frontier)
        r->failed |= BAD_DP;
    if (!!(r->mi & MI_SP) != sp_active ||
        (r->pre_sp_status & (SP_STATUS_HALTED | SP_STATUS_DMA_BUSY | SP_STATUS_DMA_FULL)) != SP_STATUS_HALTED)
        r->failed |= BAD_SP;
    if (sp_active && r->sp_dram != r->sp_source + 8)
        r->failed |= BAD_SP;
    if (dp_active && !(r->failed & (BAD_DP | BAD_CLOCK))) {
        r->fullsync.lo = TICKS_READ();
        dp[1] = r->list + 16;
        fence();
        r->fullsync.hi = TICKS_READ();
        do {
            const uint32_t lo = TICKS_READ();
            const uint32_t stat = *mi;
            const uint32_t hi = TICKS_READ();
            note_edge(&r->dp_irq, lo, hi, stat & MI_DP);
        } while (!r->dp_irq.hi && TICKS_READ() - r->fullsync.lo < TIMEOUT);
        if (!r->dp_irq.hi || dp[2] != r->list + 16)
            r->failed |= BAD_DP;
    }
    r->dp_final = dp[2];
    r->ri_after = REG(RI_REFRESH);
    sp[4] = SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_SET_HALT;
    REG(0xa4300000u) = 0x800;
    fence();
    r->ack = *mi;
    if (r->ack & (MI_SP | MI_DP))
        r->failed |= BAD_ACK;
    if (!(r->pre_sp_status & (SP_STATUS_DMA_BUSY | SP_STATUS_DMA_FULL))) {
        const bool pending = r->mode >= RHG_PENDING_DP;
        const unsigned word = (pending ? PGO_SP_OWNER_DEST : PGO_SP_DATA) / 4;
        r->tag_hi = dmem[word];
        r->tag_lo = dmem[word + 1];
        r->errors += r->tag_hi != (sp_active ? RHG_TAG_HIGH | tag_class : OLD) ||
                     r->tag_lo != (sp_active ? RHG_TAG_LOW | tag_class : OLD);
        r->errors += dmem[word - 1] != OLD || dmem[word + 2] != OLD;
        if (pending) {
            r->rsp_queue = dmem[PGO_SP_QUEUE / 4];
            r->owner_tail = dmem[PGO_SP_RESULT / 4];
            r->pending_current = dmem[PGO_SP_PEER / 4];
            r->pending_end = dmem[PGO_SP_PEER_END / 4];
            const volatile uint32_t *const owner = (void *)(uintptr_t)(0xa0000000u | RHG_NEAR);
            for (unsigned i = 0; i < PGO_OWNER_LONG_BYTES / 4; ++i)
                r->errors += dmem[PGO_SP_BLOCK_DATA / 4 + i] != owner[i];
            r->errors += dmem[PGO_SP_BLOCK_DATA / 4 - 1] != OLD ||
                         dmem[(PGO_SP_BLOCK_DATA + PGO_OWNER_LONG_BYTES) / 4] != OLD;
            if (r->pending_tap)
                r->errors += r->owner_tail != OLD && r->owner_tail != block_word(PGO_OWNER_LONG_BYTES / 4 - 1);
        }
    }
    const volatile uint32_t *const list = (void *)(uintptr_t)(0xa0000000u | r->list);
    r->errors += list[-1] != OLD || list[0] != 0 || list[1] != 0 ||
                 list[2] != 0xe9000000u || list[3] != 0 || list[4] != OLD;
    if (r->errors)
        r->failed |= BAD_DATA;
    if (!(r->ri_before & r->ri_after & FIRST_REFRESH_ENABLED))
        r->failed |= BAD_CLOCK;
}

static ROW_CODE void run_row_history(unsigned v, unsigned pair, unsigned swap, unsigned probe,
                                     unsigned mode, unsigned age, unsigned phase, unsigned pending_tap)
{
    if (row_history.failed)
        return;
    struct row_history_visit *const r = &row_history.rows[row_history.complete];
    const uint32_t pages[] = {ARENA, pair ? REMOTE : RHG_NEAR};
    const unsigned page_class[] = {0, pair ? 2 : 1};
    const bool pending = mode >= RHG_PENDING_DP;
    const bool sp_active = pending || mode == RHG_SP_ONLY || mode == RHG_SP_DP || mode == RHG_DP_SP;
    const bool dp_active = pending || mode == RHG_DP_ONLY || mode == RHG_SP_DP || mode == RHG_DP_SP;
    r->sequence = row_history.complete + 1;
    r->visit = v;
    r->pair = pair;
    r->swap = swap;
    r->probe = probe;
    r->mode = mode;
    r->age = age;
    r->phase = phase;
    r->pending_tap = pending_tap;
    r->sp_source = pages[swap] + SP_OFFSET;
    r->list = pages[!swap] + DP_OFFSET;
    r->target = pages[probe] + CPU_OFFSET;
    const bool touch = mode == RHG_CPU_A || mode == RHG_CPU_B;
    const unsigned touch_page = mode == RHG_CPU_B;
    r->retouch = touch ? pages[touch_page] + PRIME_OFFSET : 0;
    sp[4] = SP_WSTATUS_SET_HALT | SP_CLEAR_SIGNAL | SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_BROKE;
    REG(0xa4080000u) = 0;
    dmem[PGO_SP_SOURCE / 4] = r->sp_source;
    for (unsigned i = PGO_SP_DATA / 4 - 1; i <= PGO_SP_DATA / 4 + 2; ++i)
        dmem[i] = OLD;
    if (pending)
        stage_pending_row(r);
    fence();
    dp[0] = r->list;
    fence();
    dp[1] = r->list;
    fence();
    const uint32_t now = TICKS_READ();
    while (dp[2] != r->list && TICKS_READ() - now < TIMEOUT) {}
    if (dp[2] != r->list || (*mi & (MI_SP | MI_DP)) || (dp[3] & DPC_BUSY_MASK))
        r->failed |= BAD_SETUP;
    struct row beam;
    if (!align_beam(&beam))
        r->failed |= BAD_BEAM;
    if (r->failed) {
        row_history.failed |= r->failed;
        return;
    }
    r->beam_before = beam.beam_before;
    r->beam_at = beam.beam_at;
    vi[0] = 0;
    fence();
    r->ri_before = REG(RI_REFRESH);
    const struct row_history_plan plan = {
        .mode = mode, .end = r->list + 8, .target = 0xa0000000u | r->target,
        .prime = 0xa0000000u | RHG_CLEAN_PRIME, .age = age,
        .retouch = 0xa0000000u | r->retouch,
        .checkpoint = (pending ? (mode == RHG_PENDING_DP ? 74 : 122) :
                       row_history.checkpoint + ((mode == RHG_SP_ONLY || mode == RHG_DP_SP) ? 8 : 0)) + phase,
    };
    void *const code = ACCU_SCRATCH(grant_order_code);
    ((row_history_worker)code)(&plan, &r->clock, code, (uint8_t *)code + (accu_row_cpu_end - accu_row_cpu) * 4);
    const struct row_history_clock *const c = &r->clock;
    if (c->timeout || c->prime != (PRIME ^ PGO_CONSUME) || c->result != (DEMAND ^ PGO_CONSUME) ||
        c->demand.lo - c->epoch < age ||
        (sp_active && (int32_t)(c->demand.lo - c->sp_done) < 0) ||
        (dp_active && (int32_t)(c->demand.lo - c->dp_done) < 0) ||
        (mode == RHG_SP_DP && (int32_t)(c->dp_offer - c->sp_done) <= 0) ||
        (mode == RHG_DP_SP && (int32_t)(c->sp_offer - c->dp_done) <= 0) ||
        (touch && (!c->aux_offer || c->retouch_value != ((RHG_TOUCH | page_class[touch_page]) ^ PGO_CONSUME))))
        r->failed |= BAD_CLOCK;
    finish_row_history(r, sp_active, dp_active, page_class[swap]);
    vi[0] = row_history.vi_control;
    fence();
    row_history.failed |= r->failed;
    ++row_history.complete;
}

ROW_CODE void accu_rdram_post_grant_row(struct accu_result *result, unsigned scope)
{
    const bool pending = scope == ACCU_GRANT_ROW_PENDING;
    const bool bridge = scope == ACCU_GRANT_INC_BRIDGE;
    const bool late = scope == ACCU_GRANT_ROW_LATE || bridge;
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    prepare_video();
    const uint32_t video[] = {vi[0], vi[1], vi[9], vi[10]};
    memset(&row_history, 0, sizeof row_history);
    row_history.magic = RHG_MAGIC;
    row_history.version = 2;
    row_history.count = pending ? RHG_PENDING_ROWS + RHG_PENDING_TAPS :
                        bridge ? RHG_LATE_ROWS / RHG_AGES : late ? RHG_LATE_ROWS : RHG_ROWS;
    row_history.vi_control = video[0];
    row_history.vi_origin = video[1];
    row_history.vi_h = video[2];
    row_history.vi_v = video[3];
    row_history.line = LINE;
    row_history.code = (uint32_t)(uintptr_t)ACCU_SCRATCH(grant_order_code);
    row_history.rsp_offer_pc = pending ? (accu_first_rsp_offer - accu_first_rsp) * 4 :
                               (accu_row_rsp_offer - accu_row_rsp) * 4;
    row_history.demand_pc = row_history.code + (accu_row_cpu_load - accu_row_cpu) * 4;
    row_history.checkpoint = bridge ? RHG_BRIDGE_BASE : late ? RHG_LATE_BASE : RHG_CHECKPOINT;
    row_history.prime = RHG_CLEAN_PRIME;
    const size_t bytes = (accu_row_cpu_end - accu_row_cpu) * 4;
    if (bytes > ACCU_grant_order_code_BYTES || REG(0xa4500004u) || (REG(0xa450000cu) & 0xc0000000u) ||
        ((REG(0xa4600010u) | REG(0xa4800018u)) & 3) || (*mi & (MI_SP | MI_DP))) {
        row_history.failed = BAD_SETUP;
    } else {
        C0_WRITE_STATUS(C0_STATUS() & ~1u);
        dp[3] = 0x15;
        fence();
        if (pending) {
            volatile uint32_t *const owner = (void *)(uintptr_t)(0xa0000000u | RHG_NEAR);
            for (unsigned i = 0; i < PGO_OWNER_LONG_BYTES / 4; ++i)
                owner[i] = block_word(i);
        }
        seed_row_history(ARENA, 0);
        seed_row_history(RHG_NEAR, 1);
        seed_row_history(REMOTE, 2);
        REG(0xa0000000u | RHG_CLEAN_PRIME) = PRIME;
        fence();
        struct row settle;
        if (!align_beam(&settle))
            row_history.failed = BAD_BEAM;
        accu_install_code(ACCU_SCRATCH(grant_order_code), accu_row_cpu, bytes);
        const uint32_t *const rsp = pending ? accu_first_rsp : accu_row_rsp;
        const uint32_t *const rsp_end = pending ? accu_first_rsp_end : accu_row_rsp_end;
        for (unsigned i = 0; i < (unsigned)(rsp_end - rsp); ++i)
            imem[i] = rsp[i];
        for (unsigned v = 0; v < VISITS && !row_history.failed; ++v) {
            for (unsigned p = 0; p < (pending || late ? 1u : RHG_PAIRS) && !row_history.failed; ++p)
                for (unsigned s = 0; s < 2 && !row_history.failed; ++s)
                    for (unsigned a = 0; a < (bridge ? 1u : RHG_AGES) && !row_history.failed; ++a)
                        for (unsigned t = 0; t < 2 && !row_history.failed; ++t)
                            for (unsigned f = 0; f < (late ? RHG_LATE_PHASES : RHG_PHASES) && !row_history.failed; ++f)
                                for (unsigned m = 0; m < (pending || late ? 2u : RHG_MODES) && !row_history.failed; ++m)
                                    run_row_history(v, pending || late ? 0 : ordered(p, RHG_PAIRS, v),
                                                    ordered(s, 2, v), ordered(t, 2, v),
                                                    pending ? RHG_PENDING_DP + ordered(m, 2, v) :
                                                    late ? RHG_SP_DP + ordered(m, 2, v) : ordered(m, RHG_MODES, v),
                                                    row_ages[bridge ? 2 : ordered(a, RHG_AGES, v)],
                                                    late ? 4 * ordered(f, RHG_LATE_PHASES, v) : 2 * ordered(f, RHG_PHASES, v),
                                                    0);
            if (pending)
                for (unsigned s = 0; s < 2 && !row_history.failed; ++s)
                    for (unsigned m = 0; m < 2 && !row_history.failed; ++m)
                        for (unsigned j = 0; j < 2 && !row_history.failed; ++j)
                            run_row_history(v, 0, ordered(s, 2, v), 0, RHG_PENDING_DP + ordered(m, 2, v),
                                            row_ages[2], 0, ordered(j, 2, v) ? 44 : 8);
        }
    }
    if (row_history.complete != row_history.count)
        row_history.failed |= BAD_SETUP;
    row_history.ready = 1;
    const size_t packet_bytes = offsetof(struct row_history_packet, rows) + row_history.count * sizeof *row_history.rows;
    data_cache_hit_writeback(&row_history, packet_bytes);
    accu_probe_capture(ACCU_RDP_MAPPED_SP_PHASE, &row_history, packet_bytes);
    accu_exact(result, row_history.failed, 0);
}

#include "rdram_grant_incumbent.inc"

#include "rdram_dpc_publication.inc"

#include "rdram_dpc_crossover.inc"

#include "rdram_dpc_first_service.inc"

#include "rdram_dpc_ready.inc"

#include "rdram_dpc_handoff.inc"

#include "rdram_dpc_aperture.inc"

#include "rdram_sp_eligibility.inc"

#include "rdram_sp_empty_end.inc"

#include "rdram_dpc_launch_crosscheck.inc"

#include "rdram_sp_release_window.inc"
#include "rdram_dpc_start_address.inc"

#include "rdram_command_write.inc"
#include "rdram_dpc_count.inc"

/* Keep shared templates inlined so additional observers do not move
   the qualified overlay when the compiler emits out-of-line copies. */
#define RETIRE_SHARED_INLINE __attribute__((always_inline))
#include "rdram_sp_retirement.inc"
#include "rdram_sp_interlock.inc"
#undef RETIRE_SHARED_INLINE
#include "rdram_sp_irq_publication.inc"
#include "rdram_sp_cause_phase.inc"
#include "rsp/rsp_cpu_yield.inc"
