#include "cpu/count_phase.h"
#include "fault.h"
#include "pi_staging_layout.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "report.h"
#include "rdram_fixtures.h"
#include "rdp/rdp_test.h"
#include "rdp/rdp_vi.h"
#include "scratch_code.h"

#include <rdk.h>
#include <stdbool.h>
#include <stddef.h>

enum {
    ID = 1599, MAGIC = 0x50494231, /* PIB1 */
    ASSET_BYTES = 16384, PAGE_BYTES = 512, CROSS_AT = 64, BOUNDARY = 128,
    BUFFER_OFFSET = 0x200, BUFFER_BYTES = 256, GUARD_BYTES = 32, SENTINEL = 0x2d7e,
    RI_BANK = 1u << 16, RI_ENABLE = 1u << 17, REFRESH_LEAD = 1024,
    EDGE_TIMEOUT = 16000, EDGE_BRACKET = 96, LAST_BYTES = 136,
    MI_PI = 0x10, IP2 = 0x400,
    PI_DMA_BUSY = 1, IO_BUSY = 2, PI_ERROR = 4, PI_IRQ = 8,
    BAD_SETUP = 1, BAD_ISSUE = 2, BAD_IRQ = 4, BAD_DATA = 8, BAD_ACK = 16, BAD_PHASE = 32,
};
enum { REG_DRAM, REG_CART, REG_RD_LEN, REG_WR_LEN, REG_STATUS, DOM1_LAT, DOM1_PWD, DOM1_PGS, DOM1_RLS };
/* N64 Programming Manual §27.1 identifies the separate domain bus
 * parameters. Reuse #1443's 40/12/07/03 and 512-byte configured page.
 * US6239810B1 Fig. 44 describes a 16-doubleword PI register file.
 * The page break and the proposed 128-byte boundary are independent cuts. */
static const uint32_t domain[] = {0x40, 0x12, 7, 3};
static const uint8_t lengths[] = {120, 128, LAST_BYTES};
static const uint16_t tap_ages[2][14] = {
    {1040, 1120, 1136, 1152, 1160, 1176, 1192, 1224, 1240, 1256, 1264, 1280, 1300, 1440},
    {1040, 1180, 1196, 1200, 1212, 1224, 1240, 1264, 1280, 1296, 1312, 1320, 1340, 1440},
};
static const struct placement { uint8_t shift, offset; } placements[] = {
    {0, 124}, {0, 128}, {8, 116}, {8, 120}, {8, 128},
};
#define LEN(array) (sizeof(array) / sizeof(*(array)))
enum { RAW_CASES = 4 * LEN(lengths), TAP_CASES = LEN(placements) * LEN(tap_ages[0]),
       PER_VISIT = RAW_CASES + LEN(tap_ages) * TAP_CASES, ROWS = 2 * PER_VISIT };

struct interval { uint32_t lo, hi; };
struct tap { uint32_t before, mi_before, issue, data, returned, mi_after, after; };
struct clock {
    uint32_t gate, length, tap_age, tap_address, phase[3], issue_hi, busy;
    struct interval raw;
    uint32_t mi;
    struct tap tap;
};
struct receipt { uint32_t enable, callback, posted, taken, callbacks, status, mi; };
struct saved_device {
    uint32_t sr, masked, mask, dram, cart, domain[4];
    bool registered;
};
struct workspace {
    struct clock clock;
    struct saved_device saved;
    volatile struct receipt *volatile active;
    volatile uint32_t unexpected;
};
struct row {
    uint32_t visit, page, shift, bytes, probe, failed;
    uint32_t dram_before, cart_before, status_before, mi_before;
    struct clock clock;
    uint32_t expected, status_irq, cause_irq, dram_irq, cart_irq;
    struct receipt software;
    uint32_t status_after, mi_after, cause_after, dram_after, cart_after, mismatches, guards, hash;
    struct interval refresh_rise;
};
struct packet {
    uint32_t magic, version, count, complete, flags, stride, per_visit;
    uint32_t asset, page_base, destination, page_bytes, break_at, domain[4];
    uint32_t code, bytes, issue_pc, poll_pc, tap_pc, live, epoch, refresh_lead, reserved;
    uint32_t sp, dp, ai_len, ai_status, si, ri_before, ri_after, vi_control, h_start, current, unexpected;
    struct row rows[ROWS];
};
#define CODE ACCU_SCRATCH(cache_pressure_code)
#define WORKSPACE (*(struct workspace *)ACCU_SCRATCH(isolated_fill_live))
#define LIVE WORKSPACE.clock
#define PACKET (*(struct packet *)ACCU_SCRATCH(probe_packet))
#define DEST (ACCU_SCRATCH(semantic_data) + BUFFER_OFFSET)
#define CODE_PC(symbol) ((uintptr_t)CODE + 4 * ((symbol) - accu_pi_stage_code))
#define SENTINEL_WORD (SENTINEL * 0x10001u)

_Static_assert(sizeof(struct clock) == PIB_CLOCK_SIZE && offsetof(struct clock, phase) == PIB_PHASE &&
               offsetof(struct clock, raw) == PIB_RAW && offsetof(struct clock, tap) == PIB_TAP &&
               sizeof WORKSPACE <= ACCU_isolated_fill_live_BYTES && sizeof(struct row) == 204 &&
               offsetof(struct packet, rows) == 144 && sizeof PACKET + 64 <= ACCU_probe_packet_BYTES,
               "PI staging clock and packet layout");
_Static_assert(!(BUFFER_OFFSET & 511) && BUFFER_OFFSET >= GUARD_BYTES &&
               BUFFER_OFFSET - GUARD_BYTES + BUFFER_BYTES <= ACCU_semantic_data_BYTES &&
               GUARD_BYTES + 8 + LAST_BYTES + GUARD_BYTES <= BUFFER_BYTES &&
               CROSS_AT < 120 && PAGE_BYTES - CROSS_AT + LAST_BYTES < ASSET_BYTES,
               "PI staging alignment, page crossings and phase cadence");
ACCU_SCRATCH_CHECK(cache_pressure_code, PRESS_CODE_BYTES, 32);
ACCU_SCRATCH_BEFORE(semantic_data, cache_pressure_code);
ACCU_SCRATCH_BEFORE(cache_pressure_code, isolated_fill_live);
ACCU_SCRATCH_BEFORE(isolated_fill_live, probe_packet);

extern const uint32_t accu_pi_stage_code[], accu_pi_stage_end[], accu_pi_stage_issue[],
    accu_pi_stage_raw[], accu_pi_stage_tap[];
extern const uint32_t accu_pi_stage_rise[], accu_pi_stage_rise_end[];
static volatile uint32_t *const pi = (void *)0xa4600000u;
static volatile const uint32_t *const mi = (void *)0xa4300008u;
static volatile uint32_t *const mi_mask = (void *)0xa430000cu;
static volatile const uint32_t *const sp = (void *)0xa4040010u;
static volatile const uint32_t *const dp = (void *)0xa410000cu;
static volatile const uint32_t *const ai = (void *)0xa4500000u;
static volatile const uint32_t *const si = (void *)0xa4800018u;
static volatile const uint32_t *const ri = (void *)0xa4700010u;
static volatile uint32_t *const vi = (void *)0xa4400000u;

static void status_write(uint32_t value)
{
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(value) : "memory");
}

static uint32_t cause_read(void)
{
    uint32_t value;
    __asm__ volatile("mfc0 %0,$13" : "=r"(value));
    return value;
}

static bool idle(void)
{
    const uint32_t begin = TICKS_READ();
    while (pi[REG_STATUS] & (PI_DMA_BUSY | IO_BUSY)) {
        if (TICKS_READ() - begin >= TICKS_FROM_MS(25))
            return false;
    }
    return true;
}

static void pi_callback(void)
{
    const uint32_t now = TICKS_READ();
    volatile struct receipt *const r = WORKSPACE.active;
    if (!r) {
        ++WORKSPACE.unexpected;
        return;
    }
    if (++r->callbacks == 1) {
        r->callback = now;
        r->status = pi[REG_STATUS];
        r->mi = *mi;
        r->posted = TICKS_READ();
    }
}

static void restore(void)
{
    struct saved_device *const saved = &WORKSPACE.saved;
    status_write(saved->masked);
    WORKSPACE.active = NULL;
    if (saved->registered) {
        unregister_PI_handler(pi_callback);
        saved->registered = false;
    }

    if (!idle())
        pi[REG_STATUS] = 1;
    pi[REG_STATUS] = 2;
    pi[REG_DRAM] = saved->dram;
    pi[REG_CART] = saved->cart;
    for (unsigned i = 0; i < LEN(domain); ++i)
        pi[DOM1_LAT + i] = saved->domain[i];
    uint32_t mask = 0x555;
    for (unsigned i = 0; i < 6; ++i)
        if (saved->mask & (1u << i))
            mask ^= 3u << (2 * i);
    *mi_mask = mask;
    accu_probe_restore_video();
    status_write(saved->sr);
}

static bool configure(struct packet *p)
{
    p->sp = *sp;
    p->dp = *dp;
    p->ai_len = ai[1];
    p->ai_status = ai[3];
    p->si = *si;
    if ((p->sp & 0xd) != 1 || (p->dp & 0x742) || p->ai_len || (p->ai_status & 0xc0000000u) ||
        (p->si & 3) || !idle() || (pi[REG_STATUS] & 15) || (*mi & MI_PI))
        return false;

    struct saved_device *const saved = &WORKSPACE.saved;
    saved->sr = C0_STATUS();
    saved->masked = (saved->sr & ~0xff01u) | IP2;
    status_write(saved->masked);
    saved->mask = *mi_mask;
    saved->dram = pi[REG_DRAM];
    saved->cart = pi[REG_CART];
    saved->registered = false;
    for (unsigned i = 0; i < LEN(domain); ++i)
        saved->domain[i] = pi[DOM1_LAT + i];
    accu_probe_save_video();
    accu_on_cleanup(restore);

    if (dfs_init(DFS_DEFAULT_LOCATION) != DFS_ESUCCESS || dfs_rom_size("/payload.bin") != ASSET_BYTES || !idle())
        return false;
    p->asset = dfs_rom_addr("/payload.bin") & 0x1fffffffu;
    if (p->asset < 0x10000000u || (p->asset & 1) || !idle())
        return false;
    p->page_base = (p->asset + PAGE_BYTES - 1) & ~(PAGE_BYTES - 1);
    pi[REG_STATUS] = 2;
    *mi_mask = 0x555;
    register_PI_handler(pi_callback);
    saved->registered = true;
    set_PI_interrupt(1);

    for (unsigned i = 0; i < LEN(domain); ++i) {
        pi[DOM1_LAT + i] = domain[i];
        p->domain[i] = pi[DOM1_LAT + i];
        if (p->domain[i] != domain[i])
            return false;
    }
    if (*mi_mask != MI_PI || (*mi & MI_PI) || !accu_probe_quiet_ntsc_video())
        return false;
    p->vi_control = vi[0];
    p->h_start = vi[9];
    p->current = vi[4];
    p->ri_before = *ri;
    return !(p->vi_control & 3) && !p->h_start && (p->ri_before & 0x20000);
}

static uint16_t payload(unsigned index)
{
    return index * 0x9e37u ^ (index >> 3) ^ 0x4567u;
}

static void check_payload_span(struct row *r, unsigned source_index, unsigned bytes)
{
    const uint16_t *const buffer = (const uint16_t *)(DEST - GUARD_BYTES);
    const unsigned from = (GUARD_BYTES + r->shift) / 2, to = from + r->bytes / 2;
    uint32_t hash = 2166136261u;
    data_cache_hit_invalidate((void *)buffer, bytes);
    for (unsigned i = 0; i < bytes / 2; ++i) {
        const uint16_t word = buffer[i];
        if (i >= from && i < to) {
            r->mismatches += word != payload(source_index + i - from);
            hash = (hash ^ word) * 16777619u;
        } else {
            r->guards += word != SENTINEL;
        }
    }
    r->hash = hash;

    const uint32_t word = r->clock.tap.data;
    const bool low = (word & 0xffff) == SENTINEL || (word & 0xffff) == (r->expected & 0xffff);
    const bool high = (word >> 16) == SENTINEL || (word >> 16) == (r->expected >> 16);
    if (r->mismatches || r->guards || (r->clock.tap_age && !(low && high)))
        r->failed |= BAD_DATA;
}

static void check_payload(struct row *r, unsigned source_index)
{
    check_payload_span(r, source_index, BUFFER_BYTES);
}

static bool refresh_rise(struct interval *edge)
{
    const uintptr_t code = CODE_PC(accu_pi_stage_rise);
    const unsigned found = ((unsigned (*)(struct interval *, uintptr_t, unsigned))code)(edge, code, EDGE_TIMEOUT);
    return found && edge->hi - edge->lo <= EDGE_BRACKET;
}

static void sample(struct row *r, uint32_t epoch, unsigned age)
{
    uint32_t *const buffer = (uint32_t *)(DEST - GUARD_BYTES);
    for (unsigned i = 0; i < BUFFER_BYTES / 4; ++i)
        buffer[i] = SENTINEL_WORD;
    data_cache_hit_writeback_invalidate(buffer, BUFFER_BYTES);

    const uint32_t cart = PACKET.page_base + (r->page ? PAGE_BYTES - CROSS_AT : 0);
    const uint32_t dram = PACKET.destination + r->shift;
    const unsigned source_index = (cart - PACKET.asset) / 2;
    if (!idle()) {
        r->failed |= BAD_SETUP;
        return;
    }
    r->status_before = pi[REG_STATUS];
    r->mi_before = *mi;
    pi[REG_DRAM] = dram;
    pi[REG_CART] = cart;
    r->dram_before = pi[REG_DRAM];
    r->cart_before = pi[REG_CART];

    if ((r->status_before & 15) || (r->mi_before & MI_PI) || r->dram_before != dram || r->cart_before != cart) {
        r->failed |= BAD_SETUP;
        return;
    }
    LIVE = (struct clock){.length = r->bytes - 1, .tap_age = age};
    if (age) {
        const unsigned index = source_index + r->probe / 2;
        r->expected = (uint32_t)payload(index) << 16 | payload(index + 1);
        LIVE.tap_address = (dram + r->probe) | 0xa0000000u;
    }
    /* Allow time to warm the copied worker after the refresh burst.
       Even the latest tap (1440 Count) fits before the next BANK edge
       (~2979 Count). Keep reciprocal visits on one Count phase grid.
       There are no RI reads during DMA. */
    if (!refresh_rise(&r->refresh_rise)) {
        r->failed |= BAD_SETUP;
        return;
    }
    const uint32_t offset = r->refresh_rise.hi - epoch + REFRESH_LEAD;
    const uint32_t gate = epoch + ((offset + 2) / 3) * 3;
    LIVE.gate = gate;
    ((void (*)(struct clock *, void *))CODE)(&LIVE, CODE);
    r->clock = LIVE;

    const struct clock *const c = &r->clock;
    r->status_irq = pi[REG_STATUS];
    r->cause_irq = cause_read();
    r->dram_irq = pi[REG_DRAM];
    r->cart_irq = pi[REG_CART];
    if (c->phase[2] - gate > 24 || c->phase[1] - c->phase[0] > 1 || c->phase[2] - c->phase[1] > 1 ||
        c->issue_hi - c->phase[2] > 32 || (c->busy & 15) != PI_DMA_BUSY) {
        r->failed |= BAD_ISSUE;
    }

    if (!(c->mi & MI_PI) || c->raw.hi - c->phase[2] > PIB_LIMIT || (r->status_irq & 15) != PI_IRQ ||
        !(r->cause_irq & IP2) || r->dram_irq != dram + r->bytes || r->cart_irq != cart + r->bytes) {
        r->failed |= BAD_IRQ;
        return;
    }
    if (age && (c->tap.issue - c->issue_hi - age > 32 || c->tap.returned - c->tap.issue > 128 ||
                c->tap.issue - c->tap.before > 64 || c->tap.after - c->tap.returned > 64))
        r->failed |= BAD_ISSUE;

    WORKSPACE.active = &r->software;
    r->software.enable = TICKS_READ();
    status_write(WORKSPACE.saved.masked | 1);
    volatile struct receipt *const token = &r->software;
    while (!token->posted && TICKS_READ() - token->enable < PIB_LIMIT) {}
    r->software.taken = TICKS_READ();
    status_write(WORKSPACE.saved.masked);
    WORKSPACE.active = NULL;
    r->status_after = pi[REG_STATUS];
    r->mi_after = *mi;
    r->cause_after = cause_read();
    r->dram_after = pi[REG_DRAM];
    r->cart_after = pi[REG_CART];

    if (!r->software.posted || r->software.callbacks != 1 || (r->software.status & 15) ||
        (r->software.mi & MI_PI) || (r->status_after & 15) || (r->mi_after & MI_PI) ||
        (r->cause_after & IP2) || r->dram_after != r->dram_irq || r->cart_after != r->cart_irq)
        r->failed |= BAD_ACK;
    if (!(r->status_after & (PI_DMA_BUSY | IO_BUSY)))
        check_payload(r, source_index);
}

/* A shift in launch time can move a transfer across refresh just as a change in
 * length can. Check alignment before attributing a timing step to a staging
 * boundary. */
static bool matched_launch(const struct row *rows)
{
    uint32_t lo = 0, hi = UINT32_MAX;
    for (unsigned i = 0; i < PER_VISIT; ++i) {
        const struct clock *const c = &rows[i].clock;
        const uint32_t open = c->phase[2] - c->gate, close = c->issue_hi - c->gate;
        if (open > lo)
            lo = open;
        if (close < hi)
            hi = close;
    }
    return lo <= hi;
}

struct band { int32_t lo, hi; };

static struct band difference(struct band to, struct band from)
{
    return (struct band){to.lo - from.hi, to.hi - from.lo};
}

static void score(struct packet *p, unsigned visit)
{
    /* Coarse direct-console apertures with a margin for Count phase and
       the raw MI polling bracket. Preserve the flat destination contrast. */
    static const struct band raw_bands[2][3] = {
        {{1108, 1143}, {1175, 1212}, {1254, 1290}},
        {{1166, 1202}, {1234, 1272}, {1312, 1348}},
    };
    static const struct band publication[2][2] = {
        {{1120, 1215}, {1240, 1320}},
        {{1198, 1280}, {1280, 1358}},
    };
    const struct row *const rows = &p->rows[visit * p->per_visit];

    struct band irq[2][2][3] = {0};
    struct band visible[2][2][3] = {0};
    for (unsigned i = 0; i < p->per_visit; ++i) {
        const struct row *const r = &rows[i];
        const struct clock *const c = &r->clock;
        if (c->tap_age)
            continue;
        const unsigned n = (r->bytes - lengths[0]) / 8;
        const struct band allowed = raw_bands[r->page][n];

        const struct band observed = {(int32_t)(c->raw.lo - c->issue_hi), (int32_t)(c->raw.hi - c->phase[2])};
        irq[r->page][r->shift / 8][n] = observed;
        accu_timing_overlaps(observed.lo, observed.hi, allowed.lo, allowed.hi);
    }
    for (unsigned page = 0; page < 2; ++page) {
        for (unsigned shift = 0; shift < 2; ++shift) {
            const struct band *const b = irq[page][shift];
            const struct band first = difference(b[1], b[0]), second = difference(b[2], b[1]);
            accu_timing_overlaps(first.lo, first.hi, 45, 92);
            accu_timing_overlaps(second.lo, second.hi, 54, 103);
            for (unsigned n = 0; n < LEN(lengths); ++n) {
                if (page) {
                    const struct band delta = difference(b[n], irq[0][shift][n]);
                    accu_timing_overlaps(delta.lo, delta.hi, 34, 85);
                }
                if (shift) {
                    const struct band delta = difference(b[n], irq[page][0][n]);
                    accu_timing_overlaps(delta.lo, delta.hi, -24, 24);
                }
            }
        }
    }

    for (unsigned i = 0; i < p->per_visit; ++i) {
        const struct row *const r = &rows[i];
        const struct clock *const c = &r->clock;
        if (!c->tap_age)
            continue;
        const struct band allowed = publication[r->page][r->probe >= BOUNDARY];
        const unsigned marker = r->probe >= BOUNDARY ? 2u : r->probe + r->shift >= BOUNDARY ? 1u : 0u;
        struct band *const b = &visible[r->page][r->shift / 8][marker];
        const int32_t lo = c->tap.issue - c->issue_hi, hi = c->tap.returned - c->phase[2];

        if (c->tap.data != r->expected)
            accu_timing_at_most(lo, allowed.hi);
        if (c->tap.data != SENTINEL_WORD)
            accu_timing_at_least(hi, allowed.lo);
        if (c->tap.data == SENTINEL_WORD && lo > b->lo)
            b->lo = lo;
        if (c->tap.data == r->expected && (!b->hi || hi < b->hi))
            b->hi = hi;
    }

    for (unsigned page = 0; page < 2; ++page) {
        const struct band aligned = visible[page][0][2];
        const struct band physical = visible[page][1][1];
        const struct band transferred = visible[page][1][2];
        /* Both comparisons share the aligned +128 read. Moving that
           physical word into the prefix is earlier. Keeping transfer
           offset +128 compares two different physical words. */
        if (aligned.lo && aligned.hi && physical.lo && physical.hi) {
            const struct band delta = difference(physical, aligned);
            accu_timing_overlaps(delta.lo, delta.hi, -155, -25);
        }
        if (aligned.lo && aligned.hi && transferred.lo && transferred.hi) {
            const struct band delta = difference(transferred, aligned);
            accu_timing_overlaps(delta.lo, delta.hi, -55, 55);
        }
    }
}

static void fixture(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    struct packet *const p = &PACKET;
    *p = (struct packet){.magic = MAGIC, .version = 2, .count = ROWS, .stride = sizeof(struct row),
        .per_visit = PER_VISIT, .destination = PhysicalAddr(DEST), .page_bytes = PAGE_BYTES, .break_at = CROSS_AT,
        .code = (uintptr_t)CODE, .bytes = 4 * (accu_pi_stage_end - accu_pi_stage_code),
        .issue_pc = CODE_PC(accu_pi_stage_issue), .poll_pc = CODE_PC(accu_pi_stage_raw),
        .tap_pc = CODE_PC(accu_pi_stage_tap), .live = (uintptr_t)&LIVE, .refresh_lead = REFRESH_LEAD};
    WORKSPACE.active = NULL;
    WORKSPACE.unexpected = 0;

    const size_t image_bytes = sizeof(uint32_t) * (accu_pi_stage_rise_end - accu_pi_stage_code);
    if (image_bytes > ACCU_cache_pressure_code_BYTES || !configure(p)) {
        p->flags |= BAD_SETUP;
        goto done;
    }
    accu_install_code(CODE, accu_pi_stage_code, image_bytes);
    p->epoch = TICKS_READ();
    for (unsigned i = 0; i < p->count; ++i) {
        const unsigned slot = i < PER_VISIT ? i : p->count - i - 1;
        const bool raw = slot < RAW_CASES;

        struct row *const r = &p->rows[p->complete++];
        unsigned age = 0;
        if (raw) {
            const unsigned cell = slot / LEN(lengths);
            *r = (struct row){.visit = i / PER_VISIT, .page = cell / 2, .shift = 8 * (cell & 1),
                              .bytes = lengths[slot % LEN(lengths)]};
        } else {
            const unsigned tap = slot - RAW_CASES;
            const unsigned page = tap / TAP_CASES;
            const struct placement *const a = &placements[(tap % TAP_CASES) / LEN(tap_ages[0])];
            *r = (struct row){.visit = i / PER_VISIT, .page = page, .shift = a->shift,
                              .bytes = LAST_BYTES, .probe = a->offset};
            age = tap_ages[page][tap % LEN(tap_ages[0])];
        }
        sample(r, p->epoch, age);
        p->flags |= r->failed;

        if (r->failed & (BAD_SETUP | BAD_ACK | BAD_IRQ))
            break;
    }
    if (!p->flags) {
        p->ri_after = *ri;
        /* Reopen delivery after the SDK's last ACK to detect a duplicate. */
        status_write(WORKSPACE.saved.masked | 1);
        const uint32_t begin = TICKS_READ();
        while (TICKS_READ() - begin < PIB_LIMIT) {}
        status_write(WORKSPACE.saved.masked);
        p->unexpected = WORKSPACE.unexpected;
        if (WORKSPACE.unexpected || (*mi & MI_PI))
            p->flags |= BAD_ACK;
        if (!matched_launch(p->rows) || !matched_launch(p->rows + PER_VISIT))
            p->flags |= BAD_PHASE;
    }
done:
    accu_exact(result, p->flags, 0);

    if (!p->flags) {
        accu_exact(result, p->complete, p->count);
        score(p, 0);
        score(p, 1);
    }
    accu_probe_capture(ID, p, offsetof(struct packet, rows) + p->complete * sizeof(struct row));
}

#include "pi_buffer_drain.inc"
#include "pi_cart_pages.inc"
#include "pi_buffer_video.inc"
#include "pi_buffer_visible_prefix.inc"
#include "pi_bulk_status_poll.inc"
#include "pi_bulk_return_cadence.inc"
#include "pi_mi_equal_period.inc"
#include "pi_single_drain.inc"
#include "sp_memory_reply.inc"
#include "pi_short_read_recovery.inc"
#include "pi_rom_word.inc"
#include "pi_refresh_drain.inc"

#include "pi_sp_buffer.inc"
#include "pi_mi_intr_edge.inc"

ACCU_TEST_TABLE(accu_pi_staging_tests) = {
    {ID, "pi.staging-boundary (Count)", fixture, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI},
    {PBD_ID, "pi.buffer-drain-slopes (Count)", pbd_test, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI,
     .meta = &accu_meta_2453},
    {PCS_ID, "pi.cartridge-page-separation (Count)", pcs_test, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI,
     .meta = &accu_meta_2463},
    ACCU_EXPANSION_TEST(PBV_ID, "pi.buffer-video-phase (Count)", pbv_test,
                       .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_2478),
    ACCU_EXPANSION_TEST(PBP_ID, "pi.bulk-status-poll (Count)", pbp_test,
                       .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_2499),
    ACCU_EXPANSION_TEST(PBR_ID, "pi.bulk-return-cadence (Count)", pbr_test,
                       .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_2505),
    ACCU_EXPANSION_TEST(PVP_ID, "pi.buffer-visible-prefix (Count)", pvp_test,
                       .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_2506),
    ACCU_EXPANSION_TEST(PEP_ID, "pi.mi-equal-period (Count)", pep_test,
                       .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_2507),
    {PRW_ID, "pi.idle-rom-word (Count)", prw_test,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_2509},
    {PRD_ID, "pi.refresh-edge-drain (Count)", prd_test,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_2513},
    {PTM_ID, "pi.terminal-interrupt-sample (CPU clocks)", ptm_default,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI},
    {PTB_ID, "pi.terminal-destination-prime (CPU clocks)", ptb_test,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_2864},
    {PRG_ID, "pi.refresh-guard-admission (CPU clocks)", prg_default,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI},
    ACCU_EXPANSION_TEST(PDS_ID, "pi.first-drain-single-register (CPU clocks)", pds_test,
                       .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_2683),
    ACCU_EXPANSION_TEST(SMD_ID, "pi.sp-memory-reply-at-drain", smd_test,
                       .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_4137),
    ACCU_EXPANSION_TEST(PSR_ID, "pi.short-write-read-recovery (CPU clocks)", psr_test,
                       .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_4138),
    {PSB_ID, "rdram.pi-buffer-sp-service", psb_run, .expansion = true,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI | ACCU_TEST_IDLE_AI_ENTRY | ACCU_TEST_RCP_PHASE_ENTRY,
     .meta = &accu_meta_4029},
    {MIE_PI_ID, "pi.mi-intr-sample-edge (CPU clocks)", mie_pi,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_4095},
    {MIE_TIMING_ID, "pi.mi-intr-dependent-return (CPU clocks)", mie_timing,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_4096},
    {MIE_SP_ID, "sp.mi-intr-sample-edge (CPU clocks)", mie_sp,
     .flags = ACCU_TEST_QUIET, .meta = &accu_meta_4097},
    {0},
};
