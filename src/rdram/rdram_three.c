#include "fault.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdp/rdp_test.h"
#include "rdram_fixtures.h"
#include "rdram_grant_order.h"
#include "rdram_three_layout.h"
#include "scratch_code.h"
#include "test_policy.h"

#include <rdk.h>

enum {
    ID = 4036, MAGIC = 0x52544331, /* RTC1 */
    PAGE_A = 0x1d0000, PAGE_B = 0x1d0800, OWNER_PAGE = 0x1d1000, THIRD_PAGE = 0x1d4800,
    OWNER_LIST = OWNER_PAGE + 0x80, OWNER_BYTES = 896, TRAIN_BYTES = 4096,
    PRIME = 0x1d3040, AUDIT = 0x1d3608, CPU_WORD = 0x280, SP_WORD = 0x2c0, DPC_WORD = 0x100,
    LINE = 192, BEAM_MODE = 0x13016, RI_ENABLE = 0x20000, RI_BANK = 0x10000,
    GUARD = 0x69784219, PRIME_TAG = 0x37fd549b, CPU_TAG = 0xab421c00,
    SP_HIGH = 0xb921af64, SP_LOW = 0x392ed5c8,
    TLS_IDLE = 0x740, MI_SP = 1, LIMIT = 24000,
    BAD_SETUP = 1, BAD_PHASE = 2, BAD_WORD = 4, BAD_SP = 8, BAD_DP = 16, BAD_TIMING = 32,
    BAD_READINESS = 64, BAD_TRAIN = 128,
};
enum { PARKED, MAPPED, PREFIX, TRAIN };
enum { CPU = 1, SP = 2, DP = 4 };
enum { DONOR, SP_DATA, DPC_CURSOR, SP_BUSY_TAP };
enum { SP_PAGE, DP_PAGE, CPU_PAGE };
struct window { uint16_t gate, cpu_age; };
static const struct window windows[] = {{198, 209}, {218, 229}};
static const uint16_t local_cuts[] = {1, 4, 8, 12, 16, 24, 48, 80, 112, 160, 224};
static const uint16_t triad_cuts[] = {4, 16, 36, 60};
#define COUNT(a) (sizeof (a) / sizeof *(a))
enum {
    ROWS = 2 * 2 * 2 * 2 * (8 * 3 + 2 * COUNT(triad_cuts) * 3) +
           2 * 2 * 2 * (COUNT(local_cuts) * 3 + 1) + 2 * 2 * 2 * COUNT(local_cuts),
};
#define CODE ACCU_SCRATCH_ARRAY(grant_inc_code, uint32_t)

struct span { uint32_t lo, hi; };
struct plan {
    uint32_t cpu, age, owner, start, end, gate, origin, phase, prime, probe;
};
struct clock {
    uint32_t open[3];
    struct span owner, release, offer, demand;
    uint32_t word;
    struct span rsp;
    uint32_t rsp_valid;
    struct span sp_done, dp_done, probe;
    uint32_t probe_word, prime_word;
};
struct cell {
    uint32_t owner, window, swap, placement, mask, observer, slots, probe;
};
struct row {
    struct cell key;
    uint32_t cpu, source, list, probe, end;
    struct span beam;
    uint32_t ri_before, ri_after;
    struct clock time;
    uint32_t pre_end, pre_status, post_status, offer_status, value, tap_status, tap_end, peer;
    uint32_t sp_cursor, sp_status, dpc_cursor, dpc_status, pending, ack, flags;
};
struct packet {
    uint32_t magic, version, stride, profile, count, flags;
    uint32_t line, h, v, vi_status, dpc_origin, phase;
    uint32_t code, opening, owner_pc, release_pc, follower_pc, extend_pc, demand_pc, probe_pc;
    uint32_t rsp_offer, rsp_tap, original_end, train_end, elapsed;
    struct row rows[ROWS];
};
#define PACKET (*(struct packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof(struct clock) == 92 && offsetof(struct plan, probe) == RTC_PROBE &&
               sizeof PACKET <= ACCU_probe_packet_BYTES, "RTC1 worker and packet layout");

extern const uint32_t accu_rtc_cpu[], accu_rtc_cpu_end[], accu_rtc_open[], accu_rtc_owner_start[];
extern const uint32_t accu_rtc_release[], accu_rtc_follower[], accu_rtc_extend[], accu_rtc_demand[], accu_rtc_probe[];
extern const uint32_t accu_rtc_rsp[], accu_rtc_rsp_end[], accu_rtc_rsp_offer[], accu_rtc_rsp_before[];
extern const uint32_t accu_rtc_rsp_read[], accu_rtc_rsp_marker[], accu_rtc_rsp_drain[];

static volatile uint32_t *const sp = (void *)0xa4040000u;
static volatile uint32_t *const dp = (void *)0xa4100000u;
static volatile uint32_t *const vi = (void *)0xa4400000u;
static volatile uint32_t *const dmem = (void *)0xa4000000u;
static volatile uint32_t *const imem = (void *)0xa4001000u;
static volatile const uint32_t *const mi = (void *)0xa4300008u;
static volatile uint32_t *const mask = (void *)0xa430000cu;
static volatile uint32_t *const mode = (void *)0xa4300000u;
static volatile const uint32_t *const ri = (void *)0xa4700010u;
static volatile uint32_t *const sp_pc = (void *)0xa4080000u;

static volatile uint32_t *ram(uint32_t physical)
{
    return (void *)(uintptr_t)(0xa0000000u | physical);
}

static uint32_t tag(uint32_t addr)
{
    return CPU_TAG | ((addr >> 11) & 0xff);
}

static bool sustained(const struct cell *key)
{
    return key->owner >= PREFIX;
}

static uint32_t rsp_cop0(unsigned target, unsigned reg)
{
    return 0x40000000u | target << 16 | reg << 11;
}

static uint32_t rsp_load_word(unsigned target, unsigned address)
{
    return 0x8c000000u | target << 16 | address;
}

static uint32_t rsp_save(unsigned target, unsigned address)
{
    return 0xac000000u | target << 16 | address;
}

static void stage_rsp(const struct row *r)
{
    const unsigned offer = accu_rtc_rsp_offer - accu_rtc_rsp;
    const unsigned sample = accu_rtc_rsp_before - accu_rtc_rsp;
    const unsigned mark = accu_rtc_rsp_marker - accu_rtc_rsp;
    const unsigned delay = sustained(&r->key) ? (r->key.window ? 76 : 24) : 40;
    sp[4] = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_BROKE |
            SP_WSTATUS_CLEAR_SSTEP | SP_WSTATUS_CLEAR_SIG0 | SP_WSTATUS_CLEAR_SIG1 | SP_WSTATUS_CLEAR_SIG2;
    *sp_pc = 0;
    dmem[RTC_DELAY / 4] = delay;
    dmem[PGO_SP_SOURCE / 4] = r->source;
    dmem[PGO_SP_LEN / 4] = 7;
    dmem[PGO_SP_DEST / 4] = PGO_SP_OWNER_DEST;
    dmem[PGO_SP_TAP_DELAY / 4] = (sample - r->key.slots) * 4;
    for (int i = -1; i < 3; ++i)
        dmem[PGO_SP_OWNER_DEST / 4 + i] = GUARD;

    /* The INC2 loop, readiness snapshots, offer and local read occupy
       the original IMEM slots. Only the one observer instruction varies. */
    imem[11] = rsp_load_word(17, RTC_DELAY);
    imem[12] = 0x2631ffff;
    imem[13] = 0x1620fffe;
    imem[14] = 0;
    imem[offer - 5] = rsp_cop0(19, 11);
    imem[offer - 4] = rsp_cop0(15, 9);
    imem[offer] = r->key.mask & SP ? *accu_rtc_rsp_offer : 0;
    imem[offer + 4] = rsp_cop0(20, 11);
    const uint32_t sample_ops[] = {0x00004025, rsp_load_word(8, PGO_SP_OWNER_DEST), rsp_cop0(8, 10), rsp_cop0(8, 4)};
    imem[accu_rtc_rsp_read - accu_rtc_rsp] = sample_ops[r->key.observer];
    imem[sample + 3] = rsp_cop0(16, 4);
    imem[sample + 4] = rsp_cop0(17, 9);
    /* The secondary witness always follows the primary at a fixed
       instruction distance. A donor keeps both data sites dry. */
    imem[mark] = r->key.observer == DPC_CURSOR ? rsp_load_word(18, PGO_SP_OWNER_DEST) :
                 r->key.observer == SP_DATA ? rsp_cop0(18, 10) : 0x00009025;
    imem[mark + 1] = 0x408c2000;            /* MTC0 t4, SP_STATUS SET_INTR. */
    imem[mark + 2] = rsp_save(15, RTC_LOCAL_END_BEFORE);
    imem[mark + 3] = rsp_save(19, RTC_LOCAL_STATUS_BEFORE);
    imem[mark + 4] = rsp_save(20, RTC_LOCAL_STATUS_AFTER);
    imem[mark + 5] = rsp_save(16, RTC_LOCAL_TAP_STATUS);
    imem[mark + 6] = rsp_save(17, RTC_LOCAL_TAP_END);
    imem[mark + 7] = rsp_save(18, RTC_LOCAL_PEER);
    imem[mark + 8] = 0x08000000u | (accu_rtc_rsp_drain - accu_rtc_rsp);
    imem[mark + 9] = 0;
}

static void prepare_pages(void)
{
    static const unsigned pages[] = {PAGE_A, PAGE_B, OWNER_PAGE, THIRD_PAGE};
    for (unsigned i = 0; i < COUNT(pages); ++i) {
        const unsigned p = pages[i];
        data_cache_hit_writeback_invalidate((void *)(uintptr_t)(0x80000000u | p), 0x400);
        *ram(p + CPU_WORD) = tag(p + CPU_WORD);
    }
    data_cache_hit_writeback_invalidate((void *)(uintptr_t)(0x80000000u | (OWNER_LIST - 32)), TRAIN_BYTES + 64);
    ram(OWNER_LIST)[-1] = ram(OWNER_LIST)[TRAIN_BYTES / 4] = GUARD;
    for (unsigned i = 0; i < TRAIN_BYTES / 4; ++i)
        ram(OWNER_LIST)[i] = 0;                  /* Continuous mapped NOP parcels. */
    *ram(OWNER_PAGE + 0x40) = tag(OWNER_PAGE + 0x40);
    *ram(PRIME) = PRIME_TAG;
    ram(AUDIT)[-1] = ram(AUDIT)[2] = GUARD;
    ram(AUDIT)[0] = 0xe9000000;
    ram(AUDIT)[1] = 0;
    for (unsigned i = 0; i < 2; ++i) {
        const unsigned page = pages[i];
        ram(page + SP_WORD)[-1] = ram(page + SP_WORD)[2] = GUARD;
        ram(page + SP_WORD)[0] = SP_HIGH ^ i;
        ram(page + SP_WORD)[1] = SP_LOW ^ i;
        ram(page + DPC_WORD)[-1] = ram(page + DPC_WORD)[2] = GUARD;
        ram(page + DPC_WORD)[0] = ram(page + DPC_WORD)[1] = 0;
    }
    dma_barrier();
}

static bool wait_current(uint32_t wanted)
{
    const uint32_t start = TICKS_READ();
    do {
        if (dp[2] == wanted && !(dp[3] & TLS_IDLE))
            return true;
    } while (TICKS_READ() - start < LIMIT);
    return false;
}

static bool align_line(struct row *r)
{
    uint32_t prior = vi[4];
    uint32_t lo = TICKS_READ();
    const uint32_t start = lo;
    const uint32_t limit = TICKS_FROM_MS(45);
    do {
        const uint32_t stamp = TICKS_READ();
        const uint32_t current = vi[4];
        if ((prior & 0x3fe) == LINE - 2 && (current & 0x3fe) == LINE) {
            r->beam = (struct span){lo, TICKS_READ()};
            vi[0] = 0;
            dma_barrier();
            return true;
        }
        prior = current;
        lo = stamp;
    } while (lo - start < limit);
    return false;
}

static void observe_end(struct row *r, uint32_t sp_before)
{
    const uint32_t now = TICKS_READ();
    while (!(sp[4] & SP_STATUS_HALTED) && TICKS_READ() - now < LIMIT) {}
    r->sp_cursor = sp[1];
    r->sp_status = sp[4];
    r->dpc_cursor = dp[2];
    r->dpc_status = dp[3];
    r->pending = *mi;
    r->ri_after = *ri;
    r->pre_end = dmem[RTC_LOCAL_END_BEFORE / 4];
    r->pre_status = dmem[RTC_LOCAL_STATUS_BEFORE / 4];
    r->post_status = dmem[RTC_LOCAL_STATUS_AFTER / 4];
    r->offer_status = dmem[PGO_SP_QUEUE / 4];
    r->value = dmem[PGO_SP_RESULT / 4];
    r->tap_status = dmem[RTC_LOCAL_TAP_STATUS / 4];
    r->tap_end = dmem[RTC_LOCAL_TAP_END / 4];
    r->peer = dmem[RTC_LOCAL_PEER / 4];
    const bool dma = (r->key.mask & SP) != 0;
    const uint32_t expected_high = dma ? SP_HIGH ^ r->key.swap : GUARD;
    const uint32_t expected_low = dma ? SP_LOW ^ r->key.swap : GUARD;
    if ((r->sp_status & 15u) != 3 || !(r->pending & MI_SP) ||
        r->sp_cursor != (dma ? r->source + 8 : sp_before))
        r->flags |= BAD_SP;
    if (dmem[PGO_SP_OWNER_DEST / 4 - 1] != GUARD || dmem[PGO_SP_OWNER_DEST / 4 + 2] != GUARD ||
        dmem[PGO_SP_OWNER_DEST / 4] != expected_high || dmem[PGO_SP_OWNER_DEST / 4 + 1] != expected_low ||
        ram(r->source)[0] != (SP_HIGH ^ r->key.swap) || ram(r->source)[1] != (SP_LOW ^ r->key.swap) ||
        ram(r->source)[-1] != GUARD || ram(r->source)[2] != GUARD ||
        ram(r->list)[-1] != GUARD || ram(r->list)[0] || ram(r->list)[1] || ram(r->list)[2] != GUARD ||
        ram(OWNER_LIST)[-1] != GUARD || ram(OWNER_LIST)[TRAIN_BYTES / 4] != GUARD ||
        ram(AUDIT)[-1] != GUARD || ram(AUDIT)[2] != GUARD)
        r->flags |= BAD_WORD;
    if ((r->key.observer == DONOR && r->value) ||
        (r->key.observer == SP_DATA && r->value != GUARD && r->value != expected_high) ||
        (r->key.observer == DPC_CURSOR && r->peer != GUARD && r->peer != expected_high))
        r->flags |= BAD_WORD;
    if (r->dpc_cursor != r->end || (r->dpc_status & TLS_IDLE) || (r->pending & MI_DP)) {
        r->flags |= BAD_DP;
    } else {
        /* Audit a separate mapped FullSync after the last dependent probe. */
        dp[0] = AUDIT;
        dma_barrier();
        dp[1] = AUDIT + 8;
        dma_barrier();
        const uint32_t start = TICKS_READ();
        while (!(*mi & MI_DP) && TICKS_READ() - start < LIMIT) {}
        if (!(*mi & MI_DP) || dp[2] != AUDIT + 8)
            r->flags |= BAD_DP;
    }
    sp[4] = SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_BROKE;
    *mode = 0x800;
    dma_barrier();
    r->ack = *mi;
    if (r->ack & (MI_SP | MI_DP))
        r->flags |= BAD_SETUP;
}

static void score_controls(struct row *r, uint32_t owner_end)
{
    const struct cell *const key = &r->key;
    if (!sustained(key) && (key->mask & (SP | DP)) == (SP | DP)) {
        const bool dpc_first = r->pre_end == r->end || (r->pre_status & 0x600) == 0x600;
        const bool sp_first = r->pre_end == owner_end && !((r->pre_status | r->post_status) & 0x200) &&
                              r->tap_end == r->end;
        if (!(key->window ? sp_first : dpc_first))
            r->flags |= BAD_READINESS;
    }
    if (sustained(key) && key->observer == SP_DATA && key->mask & SP && key->slots >= 160) {
        if (r->value != (SP_HIGH ^ key->swap))
            r->flags |= BAD_TRAIN;
        if (key->owner == TRAIN && key->window && (r->peer <= owner_end || r->peer >= r->end))
            r->flags |= BAD_TRAIN;
    }
}

static void run_cell(const struct cell *key)
{
    struct packet *const p = &PACKET;
    if (p->flags & (BAD_SETUP | BAD_PHASE | BAD_SP | BAD_DP))
        return;
    if (p->count == ROWS) {
        p->flags |= BAD_SETUP;
        return;
    }
    struct row *const r = &p->rows[p->count++];
    *r = (struct row){.key = *key};
    const uint32_t pages[] = {PAGE_A, PAGE_B};
    const uint32_t targets[] = {pages[key->swap] + CPU_WORD, pages[!key->swap] + CPU_WORD,
                                key->placement ? OWNER_PAGE + 0x40 : THIRD_PAGE + CPU_WORD};
    r->cpu = targets[CPU_PAGE];
    r->probe = targets[key->probe];
    r->source = pages[key->swap] + SP_WORD;
    r->list = pages[!key->swap] + DPC_WORD;
    const uint32_t owner_end = OWNER_LIST + (key->owner == PARKED ? 0 : OWNER_BYTES);
    r->end = sustained(key) ? (key->owner == TRAIN ? OWNER_LIST + TRAIN_BYTES : owner_end) :
                              r->list + (key->mask & DP ? 8 : 0);
    if ((sp[4] & 0xd) != 1 || (dp[3] & TLS_IDLE) || (*mi & (MI_SP | MI_DP))) {
        p->flags |= r->flags = BAD_SETUP;
        return;
    }
    stage_rsp(r);
    dp[0] = OWNER_LIST;
    dma_barrier();
    dp[1] = OWNER_LIST;
    dma_barrier();
    if (!wait_current(OWNER_LIST)) {
        p->flags |= r->flags = BAD_SETUP;
        return;
    }
    dp[0] = OWNER_LIST;
    dma_barrier();
    if (!align_line(r)) {
        p->flags |= r->flags = BAD_PHASE;
        return;
    }

    const bool stream = sustained(key);
    const struct window window = windows[key->window];
    const struct plan plan = {
        .cpu = (uintptr_t)ram(r->cpu), .age = window.cpu_age,
        .owner = owner_end, .start = stream ? 0 : r->list,
        .end = key->owner == PREFIX ? 0 : r->end, .gate = stream ? 48 : window.gate,
        .origin = p->dpc_origin, .phase = p->phase,
        .prime = (uintptr_t)ram(PRIME), .probe = (uintptr_t)ram(r->probe),
    };
    uint32_t *const demand = CODE + (accu_rtc_demand - accu_rtc_cpu);
    *(volatile uint32_t *)UncachedAddr(demand) = key->mask & CPU ? *accu_rtc_demand : 0;
    dma_barrier();
    inst_cache_hit_invalidate(demand, sizeof *demand);
    const uint32_t sp_before = sp[1];
    r->ri_before = *ri;
    typedef void (*worker)(const struct plan *, struct clock *, const void *);
    ((worker)(uintptr_t)CODE)(&plan, &r->time, CODE);

    const struct clock *const c = &r->time;
    const unsigned half = c->open[1] - c->open[0] - 1;
    if (half > 1 || c->open[2] - c->open[0] != 4 ||
        2 * ((c->open[2] - p->dpc_origin) % 3) + half != p->phase ||
        c->probe.lo - c->sp_done.hi > LIMIT || c->probe.lo - c->dp_done.hi > LIMIT ||
        !(c->rsp_valid & 1) || c->prime_word != (PRIME_TAG ^ RTC_COOKIE) ||
        c->offer.lo - c->open[2] - plan.gate > 32 ||
        (!stream && c->demand.lo - c->open[2] - plan.age > 32))
        r->flags |= BAD_PHASE;
    if (c->probe_word != (tag(r->probe) ^ RTC_COOKIE) ||
        (!stream && c->word != ((key->mask & CPU ? tag(r->cpu) : 0) ^ RTC_COOKIE)))
        r->flags |= BAD_WORD;
    if (key->owner == PARKED && key->mask == CPU) {
        const unsigned elapsed = c->demand.hi - c->demand.lo;
        if (elapsed < 16 || elapsed > 23)
            r->flags |= BAD_TIMING;
    }
    observe_end(r, sp_before);
    score_controls(r, owner_end);
    if (!(r->ri_before & r->ri_after & RI_ENABLE) || ((r->ri_before ^ r->ri_after) & ~RI_BANK))
        r->flags |= BAD_PHASE;
    p->flags |= r->flags;
    vi[0] = BEAM_MODE;
    dma_barrier();
}

static unsigned order(unsigned i, unsigned count, bool reverse)
{
    return reverse ? count - 1 - i : i;
}

static void swap_pair(struct cell *key, bool reverse)
{
    /* Interleave the assignments so repeat observations at one placement
       are two VI edges apart, as in the calibrated RPY1 pair. */
    for (unsigned s = 0; s < 2; ++s) {
        key->swap = order(s, 2, reverse);
        run_cell(key);
    }
}

static void trio(bool reverse)
{
    for (unsigned w = 0; w < COUNT(windows); ++w)
        for (unsigned o = 0; o < 2; ++o)
            for (unsigned p = 0; p < 2; ++p)
                for (unsigned m = 0; m < 8; ++m) {
                    struct cell key = {
                        .owner = order(o, 2, reverse), .window = order(w, COUNT(windows), reverse),
                        .placement = order(p, 2, reverse), .mask = order(m, 8, reverse), .slots = 4,
                    };
                    for (unsigned probe = 0; probe < 3; ++probe) {
                        key.probe = order(probe, 3, reverse);
                        swap_pair(&key, reverse);
                    }
                    if (key.mask != (SP | DP) && key.mask != (CPU | SP | DP))
                        continue;
                    key.probe = CPU_PAGE;
                    for (unsigned c = 0; c < COUNT(triad_cuts); ++c)
                        for (unsigned t = 0; t < 3; ++t) {
                            key.slots = triad_cuts[order(c, COUNT(triad_cuts), reverse)];
                            key.observer = SP_DATA + order(t, 3, reverse);
                            swap_pair(&key, reverse);
                        }
                }
}

static void streams(bool reverse)
{
    for (unsigned o = 0; o < 2; ++o)
        for (unsigned w = 0; w < 2; ++w) {
            struct cell key = {
                .owner = PREFIX + order(o, 2, reverse), .window = order(w, 2, reverse),
                .mask = SP, .slots = 4, .probe = CPU_PAGE,
            };
            swap_pair(&key, reverse);
            for (unsigned c = 0; c < COUNT(local_cuts); ++c)
                for (unsigned t = 0; t < 3; ++t) {
                    key.slots = local_cuts[order(c, COUNT(local_cuts), reverse)];
                    key.observer = SP_DATA + order(t, 3, reverse);
                    swap_pair(&key, reverse);
                }
            key.mask = 0;
            key.observer = DPC_CURSOR;
            for (unsigned c = 0; c < COUNT(local_cuts); ++c) {
                key.slots = local_cuts[order(c, COUNT(local_cuts), reverse)];
                swap_pair(&key, reverse);
            }
        }
}

static void compact(void)
{
    static const struct cell cells[] = {
        {PARKED, 0, 0, 0, CPU, DONOR, 4, CPU_PAGE},
        {PARKED, 0, 0, 0, SP, DONOR, 4, SP_PAGE},
        {PARKED, 1, 1, 0, DP, DONOR, 4, DP_PAGE},
        {MAPPED, 0, 0, 1, CPU | SP | DP, SP_DATA, 16, CPU_PAGE},
        {MAPPED, 1, 1, 0, CPU | SP | DP, DPC_CURSOR, 36, DP_PAGE},
        {PREFIX, 0, 0, 0, SP, SP_DATA, 80, CPU_PAGE},
        {TRAIN, 0, 0, 0, SP, DPC_CURSOR, 80, CPU_PAGE},
        {TRAIN, 1, 1, 0, SP, SP_DATA, 160, CPU_PAGE},
    };
    for (unsigned i = 0; i < COUNT(cells); ++i)
        run_cell(&cells[i]);
}

static void stage_video(void)
{
    static const uint32_t setup[] = {
        BEAM_MODE, 0x1e0000, 320, 1023, 0, 0x03e52239, 525, 3093, 0x0c150c15,
        0, 0x03ff0000, 0x000e0204, 0x200, 0x400,
    };
    vi[0] = 0;
    for (unsigned i = 1; i < COUNT(setup); ++i)
        if (i != 4)
            vi[i] = setup[i];
    vi[0] = BEAM_MODE;
    dma_barrier();
}

static uint32_t pc(const uint32_t *label)
{
    return (uintptr_t)(CODE + (label - accu_rtc_cpu));
}

#include "rdram_three_parcel.inc"
#include "rdram_three_crossover.inc"
#include "rdram_cbus_ready.inc"

static void three_clients(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    const unsigned profile = accu_test_argument();
    if (profile >= TC_FORWARD && profile <= TC_INSERT_REVERSE) {
        tc_scope(result, profile, false);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    const uint32_t state = C0_STATUS(), start = TICKS_READ();
    C0_WRITE_STATUS(state & ~1u);
    *mask = 0x554;                    /* Mask all peers and leave SP enabled. */
    *mask = 2;
    struct packet *const p = &PACKET;
    memset(p, 0, offsetof(struct packet, rows));
    p->magic = MAGIC;
    p->version = 2;
    p->stride = sizeof *p->rows;
    p->profile = profile;
    p->phase = 0;
    p->line = LINE;
    p->code = pc(accu_rtc_cpu);
    p->opening = pc(accu_rtc_open);
    p->owner_pc = pc(accu_rtc_owner_start);
    p->release_pc = pc(accu_rtc_release);
    p->follower_pc = pc(accu_rtc_follower);
    p->extend_pc = pc(accu_rtc_extend);
    p->demand_pc = pc(accu_rtc_demand);
    p->probe_pc = pc(accu_rtc_probe);
    p->rsp_offer = (accu_rtc_rsp_offer - accu_rtc_rsp) * 4;
    p->rsp_tap = (accu_rtc_rsp_read - accu_rtc_rsp) * 4;
    p->original_end = OWNER_LIST + OWNER_BYTES;
    p->train_end = OWNER_LIST + TRAIN_BYTES;
    const size_t bytes = (accu_rtc_cpu_end - accu_rtc_cpu) * 4;
    if (bytes > ACCU_grant_inc_code_BYTES || !accu_guard_rcp_origin(&p->dpc_origin) ||
        !accu_probe_quiet_ntsc_video() || !(*ri & RI_ENABLE) ||
        *ram(0x04500004) || (*ram(0x0450000c) & 0xc0000000u) ||
        ((*ram(0x04600010) | *ram(0x04800018)) & 3u)) {
        p->flags = BAD_SETUP;
    } else {
        dp[3] = 0x15;
        stage_video();
        p->h = vi[9];
        p->v = vi[10];
        p->vi_status = vi[0];
        prepare_pages();
        for (unsigned i = 0; i < (unsigned)(accu_rtc_rsp_end - accu_rtc_rsp); ++i)
            imem[i] = accu_rtc_rsp[i];
        dma_barrier();
        accu_install_code(CODE, accu_rtc_cpu, bytes);
        if (p->profile == PARCEL_FORWARD || p->profile == PARCEL_REVERSE) {
            parcel_scope(p, state, start, result);
            return;
        }
        const bool short_path = !p->profile || p->profile == ACCU_RECIPROCAL_COMPACT;
        const bool reverse = p->profile == ACCU_RECIPROCAL_REVERSE;
        if (short_path) {
            compact();
        } else if (reverse) {
            streams(reverse);
            trio(reverse);
        } else {
            trio(reverse);
            streams(reverse);
        }
        if (!p->flags && p->count != (short_path ? 8u : ROWS))
            p->flags |= BAD_SETUP;
    }
    if (p->profile == PARCEL_FORWARD || p->profile == PARCEL_REVERSE) {
        parcel_scope(p, state, start, result);
        return;
    }
    p->elapsed = TICKS_READ() - start;
    C0_WRITE_STATUS(state);
    accu_exact(result, p->flags, 0);
    if (p->profile || p->flags) {
        const size_t bytes = offsetof(struct packet, rows) + p->count * sizeof *p->rows;
        data_cache_hit_writeback(p, bytes);
        accu_probe_capture(ID, p, bytes);
    }
}

static const struct accu_parameter_range rtc_ranges[] = {
    {ACCU_RECIPROCAL_FORWARD, ACCU_RECIPROCAL_COMPACT, 1, "RTC1 reciprocal and compact scopes"},
    {PARCEL_FORWARD, PARCEL_REVERSE, 1, "Mapped parcel witnesses in reciprocal order"},
    {TC_FORWARD, TC_REVERSE, 1, "Idle SP, DPC and PI crossover in reciprocal order"},
    {TC_SCOUT, TC_SCOUT, 1, "Isolated and forced-order crossover calibration"},
    {TC_INSERT_FORWARD, TC_INSERT_REVERSE, 1, "PI insertion at matched SP and DPC launches"},
};
static const struct accu_parameters rtc_parameters = {.ranges = rtc_ranges, .range_count = COUNT(rtc_ranges)};
const struct accu_test_meta accu_meta_4036 = {.parameters = &rtc_parameters};

#include "rdram_two_reader_versions.inc"
#include "rdram_pairwise_versions.inc"

static void joint_translation(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    tc_scope(result, accu_test_argument(), true);
}

static const struct accu_parameter_range jt_ranges[] = {
    {1, 2, 1, "Two-RCP-clock translation grid in reciprocal order"},
    {3, 4, 1, "Reciprocal grid with the opening advanced by two CPU clocks"},
    {5, 6, 1, "Reciprocal translation from a second BANK-relative origin"},
    {7, 8, 1, "Two-CPU-clock offset from the second BANK-relative origin"},
};
static const struct accu_parameters jt_parameters = {.ranges = jt_ranges, .range_count = COUNT(jt_ranges)};
const struct accu_test_meta accu_meta_4128 = {.parameters = &jt_parameters};

#include "rdram_drained_history.inc"

#include "rdram_cbus_retry.inc"
#include "rdram_dp_return_tail.inc"
#include "rdram_dp_tail_link.inc"
#include "rdram_sp_clear_halt.inc"

ACCU_TEST_TABLE(accu_rdram_three_tests) = {
    {RVP_ID, "rdram.pairwise-pi-publication", pairwise_versions, .expansion = true,
     .flags = ACCU_TEST_RCP_PHASE_ENTRY | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_4131},
    {RVO_ID, "rdram.two-readers-around-pi-publication", two_reader_versions, .expansion = true,
     .flags = ACCU_TEST_RCP_PHASE_ENTRY | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_4130},
    {SHD_ID, "rcp.sp-clear-halt-during-dpc-train", sp_clear_halt_across_dp, .expansion = true,
     .flags = ACCU_TEST_RCP_PHASE_ENTRY | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_4140},
    {DLK_ID, "rcp.dpc-tail-and-cpu-dmem-return", dp_tail_link, .expansion = true,
     .flags = ACCU_TEST_RCP_PHASE_ENTRY | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_4135},
    {DRT_ID, "rcp.dpc-return-tail-sp-release", dp_return_tail, .expansion = true,
     .flags = ACCU_TEST_RCP_PHASE_ENTRY | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_4134},
    {ID, "rdram.three-client-deferral", three_clients, .expansion = true,
     .flags = ACCU_TEST_RCP_PHASE_ENTRY | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_4036},
    {CRB_ID, "rcp.register-during-ri-wait (CPU clocks)", cbus_ready, .expansion = true,
     .flags = ACCU_TEST_RCP_PHASE_ENTRY | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_4124},
    {JT_ID, "rdram.sp-dpc-joint-phase-translation", joint_translation, .expansion = true,
     .flags = ACCU_TEST_RCP_PHASE_ENTRY | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_4128},
    {DC_ID, "rdram.drained-cpu-command-history", dc_test, .expansion = true,
     .flags = ACCU_TEST_RCP_PHASE_ENTRY | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_4129},
    {CGR_ID, "rcp.sp-wait-command-reply (CPU clocks)", cbus_retry, .expansion = true,
     .flags = ACCU_TEST_RCP_PHASE_ENTRY | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_4132},
    {0},
};
