#include "pi_pbus_collision_layout.h"
#include "fault.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdp/rdp_test.h"
#include "refresh.h"
#include "report.h"
#include "scratch_code.h"
#include "test_policy.h"

#include <rdk.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

enum {
    ID = 4034, MAGIC = 0x50424331, WORDS = PBC_BYTES / 4,
    MAX_CASES = 370, MAX_ROWS = 2 * MAX_CASES,
    DEST = PBC_DEST, PAGE = 512, ASSET_BYTES = 16384,
    REG_DRAM = 0, REG_CART = 1, REG_WRITE = 3, REG_STATUS = 4, REG_LAT = 5,
    PI_DMA_ACTIVE = 1, IO_BUSY = 2, PI_ERROR = 4, PI_IRQ = 8, PI_ACK = 2, PI_RESET = 1, MI_PI = 0x10,
    RI_BANK = 0x10000, RI_ENABLE = 0x20000,
    ACCU_pbc_payload_OFFSET = DEST - 16 - (ACCU_SCRATCH_BASE & 0x1fffffff),
    ACCU_pbc_payload_BYTES = PBC_BYTES + 32,
    ACCU_pbc_primer_OFFSET = PBC_ROW_PRIMER - (ACCU_SCRATCH_BASE & 0x1fffffff),
    ACCU_pbc_primer_BYTES = sizeof(uint32_t),
};
enum { PARKED, LIVE_DMA };
enum { WITHIN, CROSS };
enum { UNPROBED, COUNT_SHAM, REGISTER, PIO, PIO_STATUS, STATUS, CURSOR, FIRST, LAST, PIO_ALT, RAW_MI };
enum { RACE, KNOWN_ORDER, BUSY_CONTROL, REJECT_CONTROL, RECOVERY_EARLY, RECOVERY_LATE };
enum { DENSE_FORWARD = 4, DENSE_REVERSE, DENSE_VERSION = 4 };
enum { RETURN_FORWARD = 6, RETURN_REVERSE, RETURN_VERSION = 5, COMPACT_LEGACY_ROWS = 8 };
enum {
    BAD_SETUP = 1, BAD_CLOCK = 2, BAD_IO = 4, BAD_PAYLOAD = 8,
    BAD_RESTORE = 16, BAD_ACK = 32, BAD_OVERLAP = 64, BAD_RECOVERY = 128,
    BAD_LATENCY = 256,
};
#define GUARD UINT32_C(0x29a4ec70)
#define OLD UINT32_C(0x621d930b)

struct edge { uint32_t lo, hi; };
struct clock {
    uint32_t origin, phase;
    int32_t age;
    uint32_t target, op, active, cart;
    struct edge ri;
    uint32_t bank;
    struct edge setup;
    uint32_t offer[3], offer_close, open[3], close[3], value;
    union {
        struct edge status;
        struct { uint32_t epoch, domain; } dense;
    };
    uint32_t status_value;
    struct edge irq_last, irq;
    uint32_t mi, done;
};
struct plan {
    uint32_t geometry, active, kind, known;
    int32_t age;
};
struct state {
    uint32_t dram, cart, status, domain[4], mask, vi_control, vi_h, vi_v;
};
struct row {
    struct plan plan;
    uint32_t reverse, flags, beam_before, beam_after, ri_after;
    uint32_t pi_status, pi_cart, pi_dram, mi, ack_status, ack_mi, mismatches, guards;
    uint32_t primer_address, primer_word;
    struct edge terminal;
    struct clock c;
    uint32_t destination[WORDS];
};
struct packet {
    uint32_t magic, version, profile, expected, count, flags, stride, elapsed;
    uint32_t origin, code, source_pc, offer_pc, read_pc, status_pc, terminal_pc;
    uint32_t asset, dma_source[2], pio_source, pio_word, mi_version;
    uint32_t initial_ri, final_ri, dest, bytes, busy_at_entry;
    struct accu_cart_identity identity;
    struct state saved, restored;
    struct row rows[MAX_ROWS];
};

#define CODE ACCU_SCRATCH(paced_wrap_code)
#define STATE (*(struct clock *)ACCU_SCRATCH(paced_wrap_work))
#define PACKET (*(struct packet *)ACCU_SCRATCH(probe_packet))
static volatile uint32_t *const pi = (void *)0xa4600000u;
static volatile uint32_t *const mi = (void *)0xa4300000u;
static volatile const uint32_t *const vi = (void *)0xa4400000u;
static volatile const uint32_t *const ri = (void *)0xa4700010u;
extern const uint32_t pbc_start[], pbc_end[], pbc_source[], pbc_offer[], pbc_read[], pbc_status[], pbc_terminal[];
extern const uint32_t pbc_offer_gate[], pbc_probe_gate[], pbc_dense_offer[], pbc_dense_probe[];

ACCU_SCRATCH_CHECK(pbc_payload, ACCU_pbc_payload_BYTES, 16);
ACCU_SCRATCH_CHECK(pbc_primer, ACCU_pbc_primer_BYTES, 4);
ACCU_SCRATCH_BEFORE(paced_wrap_code, pbc_payload);
ACCU_SCRATCH_BEFORE(pbc_payload, pbc_primer);
ACCU_SCRATCH_BEFORE(pbc_payload, paced_wrap_work);
_Static_assert(offsetof(struct clock, offer) == PBC_OFFER && offsetof(struct clock, status) == PBC_STATUS_LO &&
               offsetof(struct clock, dense.epoch) == PBC_DENSE_EPOCH &&
               offsetof(struct clock, done) == PBC_DONE && sizeof STATE == PBC_CLOCK_BYTES &&
               sizeof STATE <= ACCU_paced_wrap_work_BYTES && sizeof(struct row) == 352 &&
               sizeof PACKET <= ACCU_probe_packet_BYTES, "PBC1 copied clock and packet layout");

/* N64 Programming Manual §27.1 defines the timing registers.
   #1599 and #1443 use this tuple and its configured 512-byte page. */
static const uint32_t domain[] = {0x40, 0x12, 0x07, 0x03};
enum { DENSE_DOMAIN = 0x40120703 };

static volatile uint32_t *uncached(unsigned address)
{
    return (void *)(uintptr_t)(0xa0000000u | address);
}

static uint16_t payload(unsigned index)
{
    return index * 0x9e37u ^ (index >> 3) ^ 0x4567u;
}

static uint32_t pattern(unsigned address, unsigned asset)
{
    const unsigned i = (address - asset) / 2;
    return (uint32_t)payload(i) << 16 | payload(i + 1);
}

static bool idle(void)
{
    const uint32_t start = TICKS_READ();
    do {
        if (!(pi[REG_STATUS] & (PI_DMA_ACTIVE | IO_BUSY)))
            return true;
    } while (TICKS_READ() - start < TICKS_FROM_MS(2));
    return false;
}

static struct state state(void)
{
    struct state s = {
        .dram = pi[REG_DRAM], .cart = pi[REG_CART], .status = pi[REG_STATUS], .mask = mi[3],
        .vi_control = vi[0], .vi_h = vi[9], .vi_v = vi[10],
    };
    for (unsigned i = 0; i < 4; ++i)
        s.domain[i] = pi[REG_LAT + i];
    return s;
}

static void acknowledge(uint32_t status)
{
    /* RESET clears a test-owned error only after both PI engines
       have settled. ACK handles the ordinary interrupt-only case. */
    pi[REG_STATUS] = status & PI_ERROR ? PI_RESET | PI_ACK : PI_ACK;
    dma_barrier();
}

static void restore(void)
{
    struct packet *const p = &PACKET;
    const struct state *const saved = &p->saved;
    if (idle()) {
        if ((pi[REG_STATUS] & (PI_ERROR | PI_IRQ)) || (mi[2] & MI_PI))
            acknowledge(pi[REG_STATUS]);
        for (unsigned i = 0; i < 4; ++i)
            pi[REG_LAT + i] = saved->domain[i];
        pi[REG_DRAM] = saved->dram;
        pi[REG_CART] = saved->cart;
        mi[3] = saved->mask & MI_PI ? 0x200 : 0x100;
        dma_barrier();
    } else {
        p->flags |= BAD_RESTORE;
    }
    accu_probe_restore_video();
    p->restored = state();
    p->final_ri = ri[0];
    if (memcmp(&p->restored, saved, sizeof *saved) || ((p->initial_ri ^ p->final_ri) & ~RI_BANK) ||
        (mi[2] & MI_PI))
        p->flags |= BAD_RESTORE;
}

static void score_return(struct accu_result *result, struct packet *p);

static void capture(struct accu_result *result)
{
    struct packet *const p = &PACKET;
    p->elapsed = TICKS_READ() - p->elapsed;
    if (result->kind == ACCU_FAULT && p->count)
        p->rows[p->count - 1].c = STATE;
    else if (result->kind != ACCU_SKIPPED) {
        accu_exact(result, p->flags, 0);
        if (p->version == RETURN_VERSION && p->expected && p->count == p->expected &&
            !(p->flags & (BAD_SETUP | BAD_CLOCK | BAD_RESTORE)))
            score_return(result, p);
    }
    accu_probe_capture(ID, p, offsetof(struct packet, rows) + p->count * sizeof *p->rows);
}

static unsigned half(const uint32_t t[3])
{
    return t[1] - t[0] - 1;
}

static bool triplet(const uint32_t t[3])
{
    return half(t) <= 1 && t[2] - t[0] == 4;
}

static bool is_pio(unsigned kind)
{
    return kind == PIO || kind == PIO_STATUS || kind == PIO_ALT;
}

static struct clock schedule(const struct plan *q, const struct packet *p, unsigned phase)
{
    static const uintptr_t addr[] = {
        0, 0, 0xa4300004u, 0, 0, 0xa4600010u, 0xa4600004u,
        0xa0000000u | DEST, 0xa0000000u | (DEST + PBC_BYTES - 4), 0, 0xa4300008u,
    };
    const bool pio = is_pio(q->kind);
    const unsigned op = q->kind == UNPROBED ? PBC_NONE : q->kind == COUNT_SHAM ? PBC_SHAM :
                        q->kind == PIO_STATUS ? PBC_LW_STATUS : PBC_LW;
    return (struct clock){.origin = p->origin, .phase = phase, .age = q->age,
                          .target = pio ? (uintptr_t)uncached(p->pio_source) : addr[q->kind],
                          .op = op, .active = q->active, .cart = p->dma_source[q->geometry]};
}

static unsigned verify(struct row *r, const struct packet *p, bool exact)
{
    const struct plan *const q = &r->plan;
    const struct clock *const c = &r->c;
    const bool pio = is_pio(q->kind);
    unsigned flags = 0;
    if (!c->done || c->ri.hi - c->ri.lo > 110 || (c->bank & (RI_BANK | RI_ENABLE)) != (RI_BANK | RI_ENABLE) ||
        ((c->bank ^ r->ri_after) & ~RI_BANK) || c->offer[2] - c->ri.hi < PBC_LEAD ||
        c->offer[2] - c->ri.hi > PBC_LEAD + 100 || c->setup.hi - c->setup.lo > 48 ||
        !triplet(c->offer) || 2 * ((c->offer[2] - p->origin) % 3) + half(c->offer) != c->phase)
        flags |= BAD_CLOCK;
    if (q->kind != UNPROBED) {
        const int32_t age = c->open[2] - (q->age < 0 ? c->ri.hi + PBC_LEAD : c->offer[2]);
        const uint32_t duration = c->close[0] - c->open[2];
        if (!triplet(c->open) || !triplet(c->close) || duration > 2300 ||
            (!exact && (age < q->age || age > q->age + 90)))
            flags |= BAD_CLOCK;
        const uint32_t open_word = q->kind == FIRST ? c->cart : c->cart + PBC_BYTES - 4;
        if (((q->kind == FIRST || q->kind == LAST) && c->value != OLD && c->value != pattern(open_word, p->asset)) ||
            (q->kind == REGISTER && c->value != p->mi_version) ||
            (pio && q->known == KNOWN_ORDER && (c->value != p->pio_word || (r->pi_status & PI_ERROR))))
            flags |= BAD_IO;
    }

    if (q->known == BUSY_CONTROL &&
        ((c->status_value & 15) != (PI_DMA_ACTIVE | PI_ERROR) || !(r->pi_status & PI_ERROR)))
        flags |= BAD_OVERLAP;
    if (r->primer_word != pattern(r->primer_address, p->asset))
        flags |= BAD_PAYLOAD;
    if ((r->pi_status & (PI_DMA_ACTIVE | IO_BUSY)) || (r->mi & MI_PI) != (q->active ? MI_PI : 0) ||
        (q->active && !(c->mi & MI_PI)) || (!pio && (r->pi_status & PI_ERROR)) ||
        ((r->pi_status & PI_IRQ) != (q->active ? PI_IRQ : 0)))
        flags |= BAD_IO;
    if (q->active && !(pio && (r->pi_status & PI_ERROR)) &&
        (r->pi_dram != DEST + PBC_BYTES || (!pio && r->pi_cart != c->cart + PBC_BYTES)))
        flags |= BAD_IO;
    if (r->guards || r->mismatches)
        flags |= BAD_PAYLOAD;
    if ((r->ack_status & 15) || (r->ack_mi & MI_PI))
        flags |= BAD_ACK;
    return flags;
}

static unsigned read_domain(void)
{
    unsigned packed = 0;
    for (unsigned i = 0; i < sizeof domain / sizeof *domain; ++i)
        packed = (packed << 8) | (pi[REG_LAT + i] & 255);
    return packed;
}

static unsigned verify_dense(const struct row *r, const struct packet *p)
{
    const struct plan *const q = &r->plan;
    const struct clock *const c = &r->c;
    /* Dense visits use the old post-PIO status fields for the phase
       epoch and saved domain readback. Every timed register observer
       has a separate visit in this scope. */
    const uint32_t epoch = c->dense.epoch;
    unsigned flags = 0;
    if (epoch - c->ri.hi < PBC_LEAD || epoch - c->ri.hi > PBC_LEAD + 2 ||
        (epoch - p->origin) % 3 || c->offer[2] - epoch != c->phase / 2 ||
        half(c->offer) != (c->phase & 1) || r->beam_before || r->beam_after ||
        ((c->bank ^ p->initial_ri) & ~RI_BANK) ||
        (q->kind != UNPROBED &&
         (c->open[2] - epoch != (unsigned)q->age / 2 || half(c->open) != ((unsigned)q->age & 1))))
        flags |= BAD_CLOCK;
    if (c->dense.domain != DENSE_DOMAIN)
        flags |= BAD_RESTORE;
    const bool rejected = r->pi_status & PI_ERROR;
    if (is_pio(q->kind) && (c->value != (rejected ? r->primer_word : p->pio_word) ||
        (q->known == REJECT_CONTROL && !rejected)))
        flags |= BAD_IO;
    if ((q->known == RECOVERY_EARLY && !rejected) || (q->known == RECOVERY_LATE && rejected))
        flags |= BAD_RECOVERY;
    if (q->active && r->pi_dram != DEST + PBC_BYTES)
        flags |= BAD_PAYLOAD;
    if (q->kind == CURSOR && ((c->value - c->cart > PBC_BYTES) || (c->value & 1)))
        flags |= BAD_IO;
    if ((q->kind == STATUS && (c->value & ~(PI_DMA_ACTIVE | PI_IRQ))) ||
        (q->kind == RAW_MI && (c->value & ~0x3fu)))
        flags |= BAD_IO;
    return flags;
}

static bool visit(const struct plan *plan, unsigned reverse, unsigned phase, bool exact)
{
    struct packet *const p = &PACKET;
    struct row *const r = &p->rows[p->count++];
    *r = (struct row){.plan = *plan, .reverse = reverse};
    volatile uint32_t *const dest = uncached(DEST);
    for (int i = -4; i < WORDS + 4; ++i)
        dest[i] = i < 0 || i >= WORDS ? GUARD : OLD;
    /* Identify a retained PIO reply without sampling PI during DMA.
       The priming load finishes before the rising BANK gate. */
    r->primer_address = p->pio_source + (plan->kind == PIO_ALT ? 8 : 4);
    r->primer_word = *uncached(r->primer_address);
    pi[REG_DRAM] = DEST;
    dma_barrier();
    r->beam_before = vi[4];
    STATE = schedule(plan, p, phase);
    ((void (*)(struct clock *))CODE)(&STATE);
    r->c = STATE;

    r->terminal.lo = TICKS_READ();
    const bool drained = idle();
    r->pi_status = pi[REG_STATUS];
    r->mi = mi[2];
    r->pi_cart = pi[REG_CART];
    r->pi_dram = pi[REG_DRAM];
    r->terminal.hi = TICKS_READ();
    r->beam_after = vi[4];
    r->ri_after = ri[0];
    if (exact)
        r->c.dense.domain = read_domain();
    if (drained)
        acknowledge(r->pi_status);
    r->ack_status = pi[REG_STATUS];
    r->ack_mi = mi[2];

    for (int i = -4; i < WORDS + 4; ++i) {
        const uint32_t value = dest[i];
        if (i < 0 || i >= WORDS) {
            r->guards += value != GUARD;
        } else {
            r->destination[i] = value;
            r->mismatches += value != (plan->active ? pattern(r->c.cart + i * 4, p->asset) : OLD);
        }
    }
    r->flags = verify(r, p, exact);
    if (exact)
        r->flags |= verify_dense(r, p);
    p->flags |= r->flags;
    return drained && r->c.done;
}

static unsigned cases(struct plan *plan)
{
    enum {
        CART_STATE = (1u << PIO_STATUS) | (1u << STATUS),
        CART_CURSOR = 1u << CURSOR,
        FIRST_WORD = 1u << FIRST,
        DEST_WORDS = FIRST_WORD | (1u << LAST),
        MI_CONTROL = 1u << REGISTER,
        ALT_PRIMER = 1u << PIO_ALT,
    };
    /* Every age has a cart read and Count-only control. A selected
       observer makes its one additional read on a separate visit. */
    static const struct { int32_t age; unsigned taps; } cuts[] = {
        {-224, 0},
        {0, CART_STATE | CART_CURSOR | FIRST_WORD | ALT_PRIMER},
        {16, 0},
        {32, CART_STATE | CART_CURSOR | FIRST_WORD},
        {48, 0},
        {64, CART_STATE | CART_CURSOR | MI_CONTROL | ALT_PRIMER},
        {96, 0},
        {128, CART_STATE | CART_CURSOR},
        {320, FIRST_WORD},
        {560, CART_STATE | FIRST_WORD}, {600, CART_CURSOR | ALT_PRIMER},
        {640, CART_STATE | CART_CURSOR | FIRST_WORD | MI_CONTROL | ALT_PRIMER}, {680, CART_CURSOR},
        {720, CART_STATE | FIRST_WORD | ALT_PRIMER}, {768, 0},
        {1024, CART_STATE | CART_CURSOR},
        {1152, DEST_WORDS},
        {1192, CART_STATE | CART_CURSOR | DEST_WORDS},
        {1216, DEST_WORDS}, {1232, DEST_WORDS}, {1248, CART_STATE | DEST_WORDS | ALT_PRIMER},
        {1256, CART_STATE | DEST_WORDS}, {1264, CART_STATE | DEST_WORDS},
        {1280, CART_STATE | CART_CURSOR | DEST_WORDS | MI_CONTROL},
        {1304, CART_STATE | DEST_WORDS | ALT_PRIMER}, {1312, CART_STATE | DEST_WORDS},
        {1320, CART_STATE | DEST_WORDS}, {1328, CART_STATE | DEST_WORDS},
        {1344, CART_STATE | CART_CURSOR | DEST_WORDS},
        {1368, DEST_WORDS}, {1400, DEST_WORDS},
        {1440, CART_STATE | CART_CURSOR | DEST_WORDS},
        {1760, CART_STATE | DEST_WORDS}, {2240, ALT_PRIMER},
    };
    unsigned n = 0;
    for (unsigned g = WITHIN; g <= CROSS; ++g) {
        if (n + 3 > MAX_CASES)
            return 0;
        plan[n++] = (struct plan){g, PARKED, PIO, KNOWN_ORDER, 64};
        plan[n++] = (struct plan){g, PARKED, PIO_ALT, KNOWN_ORDER, 64};
        plan[n++] = (struct plan){g, LIVE_DMA, UNPROBED, RACE, 0};
        for (unsigned i = 0; i < sizeof cuts / sizeof *cuts; ++i) {
            const int32_t age = cuts[i].age;
            const unsigned order = age < 0 || age == 2240 ? KNOWN_ORDER : RACE;
            if (n + 2 + __builtin_popcount(cuts[i].taps) > MAX_CASES)
                return 0;
            plan[n++] = (struct plan){g, LIVE_DMA, PIO, order, age};
            plan[n++] = (struct plan){g, LIVE_DMA, COUNT_SHAM, RACE, age};
            for (unsigned k = REGISTER; k <= PIO_ALT; ++k) {
                if (cuts[i].taps & (1u << k)) {
                    const unsigned check = k == PIO_STATUS && age == 64 ? BUSY_CONTROL :
                                           k == PIO_ALT ? order : RACE;
                    plan[n++] = (struct plan){g, LIVE_DMA, k, check, age};
                }
            }
        }
    }
    return n;
}

#include "pi_pbus_recovery.inc"
#include "pi_pbus_return.inc"

static void pi_pbus_collision(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    if (!idle() || (pi[REG_STATUS] & (PI_ERROR | PI_IRQ)) || (mi[2] & MI_PI)) {
        accu_skip(result, 1);
        return;
    }
    struct packet *const p = &PACKET;
    memset(p, 0, offsetof(struct packet, rows));
    p->elapsed = TICKS_READ();
    p->magic = MAGIC;
    p->profile = accu_test_argument();
    const bool dense = p->profile == DENSE_FORWARD || p->profile == DENSE_REVERSE;
    const bool returns = p->profile == RETURN_FORWARD || p->profile == RETURN_REVERSE;
    p->version = dense ? DENSE_VERSION : returns || !p->profile ? RETURN_VERSION : 2;
    p->stride = sizeof *p->rows;
    p->code = (uintptr_t)CODE;
    p->source_pc = p->code + 4 * (pbc_source - pbc_start);
    p->offer_pc = p->code + 4 * (pbc_offer - pbc_start);
    p->read_pc = p->code + 4 * (pbc_read - pbc_start);
    p->status_pc = p->code + 4 * (pbc_status - pbc_start);
    p->terminal_pc = p->code + 4 * (pbc_terminal - pbc_start);
    p->identity = *accu_boot_cart_identity();
    p->saved = state();
    p->dest = DEST;
    p->bytes = PBC_BYTES;
    p->initial_ri = ri[0];
    p->busy_at_entry = accu_refresh_devices_busy();
    accu_probe_save_video();
    accu_on_cleanup(restore);
    accu_after_cleanup(capture);
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    if (p->code != PBC_CODE || !accu_guard_rcp_origin(&p->origin) || p->busy_at_entry ||
        !(p->initial_ri & RI_ENABLE) || !accu_probe_quiet_ntsc_video() ||
        (pbc_end - pbc_start) * 4 > ACCU_paced_wrap_code_BYTES ||
        dfs_init(DFS_DEFAULT_LOCATION) != DFS_ESUCCESS || dfs_rom_size("/payload.bin") != ASSET_BYTES || !idle()) {
        p->flags |= BAD_SETUP;
        return;
    }
    p->asset = dfs_rom_addr("/payload.bin") & 0x1fffffffu;
    if (p->asset < 0x10000000u || (p->asset & 1)) {
        p->flags |= BAD_SETUP;
        return;
    }
    const unsigned page = (p->asset + PAGE - 1) & ~(PAGE - 1);
    p->dma_source[WITHIN] = page + PAGE / 2;
    p->dma_source[CROSS] = page + PAGE - 64;
    p->pio_source = page + 0x104c;

    mi[3] = 0x100;
    for (unsigned i = 0; i < 4; ++i)
        pi[REG_LAT + i] = domain[i];
    dma_barrier();
    p->pio_word = *uncached(p->pio_source);
    p->mi_version = mi[1];
    if (p->pio_word != pattern(p->pio_source, p->asset) || !idle()) {
        p->flags |= BAD_SETUP;
        return;
    }
    data_cache_hit_writeback_invalidate((void *)(0x80000000u | (DEST - 16)), ACCU_pbc_payload_BYTES);
    accu_install_code(CODE, pbc_start, 4 * (pbc_end - pbc_start));

    if (returns) {
        return_sweep(p, false);
    } else if (dense) {
        dense_recovery(p);
    } else if (p->profile == ACCU_RECIPROCAL_FORWARD || p->profile == ACCU_RECIPROCAL_REVERSE) {
        struct plan plan[MAX_CASES];
        const unsigned n = cases(plan);
        if (!n) {
            p->flags |= BAD_SETUP;
            return;
        }
        p->expected = 2 * n;
        bool running = true;
        for (unsigned pass = 0; pass < 2 && running; ++pass) {
            const unsigned reverse = pass ^ (p->profile == ACCU_RECIPROCAL_REVERSE);
            for (unsigned i = 0; i < n && running; ++i)
                running = visit(&plan[reverse ? n - 1 - i : i], reverse, 3 * pass, false);
        }
    } else {
        static const struct plan compact[] = {
            {WITHIN, PARKED, PIO, KNOWN_ORDER, 64},
            {WITHIN, LIVE_DMA, PIO, KNOWN_ORDER, -224},
            {WITHIN, LIVE_DMA, UNPROBED, RACE, 0},
            {WITHIN, LIVE_DMA, PIO_STATUS, BUSY_CONTROL, 64},
            {WITHIN, LIVE_DMA, PIO_ALT, RACE, 64},
            {CROSS, LIVE_DMA, REGISTER, RACE, 64},
            {CROSS, LIVE_DMA, PIO_STATUS, RACE, 640},
            {CROSS, LIVE_DMA, PIO, KNOWN_ORDER, 2240},
        };
        _Static_assert(sizeof compact / sizeof *compact == COMPACT_LEGACY_ROWS, "Stable PBC1 compact packet prefix");
        p->expected = sizeof compact / sizeof *compact;
        bool running = true;
        for (unsigned i = 0; i < p->expected && running; ++i)
            running = visit(&compact[i], i & 1, 3 * (i & 1), false);
        if (running && !p->profile)
            return_sweep(p, true);
    }
    if (p->count != p->expected)
        p->flags |= BAD_CLOCK;
}

#include "pi_dma_count.inc"

ACCU_TEST_TABLE(accu_pi_pbus_collision_tests) = {
    {ID, "pi.pbus-pio-dma", pi_pbus_collision, .flags = ACCU_TEST_RCP_PHASE_ENTRY | ACCU_TEST_CLEAR_PI,
     .meta = &accu_meta_4034},
    {PCD_ID, "pi.dma-across-count-change", pi_dma_count,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_reciprocal_scope},
    {0},
};
