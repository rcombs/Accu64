#include "dbus_reply_layout.h"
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

enum { NONE, EARLY, NEAR, AFTER, STORES };
enum { DRY, FAST, CART, LONG_CART, BACKING };
enum { QUIET, MARK, CAL, DMA, PUBLICATION, OFFER };
enum { PARKED, IN, OUT };
enum { ID = 4021, MAGIC = 0x44425231, PHASES = 2, ORDERS = 2, MAX_PLANS = 250 };
enum {
    BAD_SETUP = 1, BAD_PHASE = 2, BAD_WORD = 4, BAD_DMA = 8, BAD_RESTORE = 16, BAD_TIMING = 32,
    RI_BANK = 0x10000, RI_ENABLE = 0x20000, IP2 = 0x400, MI_SP = 1,
};
#define GUARD UINT32_C(0x2bef936a)
#define OLD UINT32_C(0xb34907d1)
#define NEW UINT32_C(0xa73c08f2)
#define RAM0 UINT32_C(0x79603c82)
#define RAM1 UINT32_C(0xe5985607)
#define LOCAL0 UINT32_C(0x18be751b)
#define LOCAL1 UINT32_C(0x61f4aba8)
#define CART_HEADER UINT32_C(0x80371240)

struct plan { uint32_t kind, endpoint, store, equal, direction, other, pre, post; };
struct sample {
    uint32_t target, origin, phase, release, pointer, tag, delay, cal;
    uint32_t edge[2], bank, prime[3], launch[2], gate[3], early_hi, near[2];
    uint32_t open[3], close[3], post[2], cause[2], value, irq[2], done, release_taps[3];
};
struct row {
    uint32_t order, flags, outer, pi_before, pi_after, domain, ri_after;
    uint32_t local, marked, ram[2], sp_status, sp_local, sp_dram, mi, errors;
    struct plan plan;
    struct sample sample;
};
struct state {
    uint32_t mask, domain[4], cart, status, dram, vi[3], busy;
};
struct packet {
    uint32_t magic, version, profile, expected, count, flags, stride, origin;
    uint32_t code, access, write_pc[3], rsp_entry, offer, observe, ram, primers[2], elapsed;
    struct accu_cart_identity identity;
    struct state saved, restored;
    struct row row[ORDERS * PHASES * MAX_PLANS];
};

#define CODE ACCU_SCRATCH(paced_wrap_code)
#define LIVE (*(struct sample *)ACCU_SCRATCH(paced_wrap_work))
#define RAM ((volatile uint32_t *)UncachedAddr(ACCU_SCRATCH(dcr_source) + 8))
#define PACKET (*(struct packet *)ACCU_SCRATCH(probe_packet))
static volatile uint32_t *const sp = (void *)0xa4040000u;
static volatile uint32_t *const dmem = (void *)0xa4000000u;
static volatile uint32_t *const imem = (void *)0xa4001000u;
static volatile uint32_t *const sp_pc = (void *)0xa4080000u;
static volatile uint32_t *const pi = (void *)0xa4600000u;
static volatile uint32_t *const mi = (void *)0xa4300000u;
static volatile const uint32_t *const vi = (void *)0xa4400000u;
static volatile const uint32_t *const ri = (void *)0xa4700010u;

extern const uint32_t dbr_code[], dbr_end[], dbr_access[], dbr_read[], dbr_early[], dbr_near[], dbr_post[], dbr_write[];
extern const uint32_t dbr_rsp[], dbr_rsp_end[], dbr_offer[], dbr_observe[], dbr_in[], dbr_out[];
extern const uint32_t dbr_local_sample[], dbr_busy_sample[];

_Static_assert(sizeof(struct sample) == DBR_BYTES && offsetof(struct sample, open) == DBR_OPEN &&
               offsetof(struct sample, irq) == DBR_IRQ && offsetof(struct sample, launch) == DBR_LAUNCH &&
               sizeof(struct row) == 252 && sizeof PACKET <= ACCU_probe_packet_BYTES &&
               sizeof LIVE <= ACCU_paced_wrap_work_BYTES, "DBR1 sampler and packet layout");
_Static_assert((ACCU_dcr_source_OFFSET & 0x7ff) + 8 + 0x80 < 2048 &&
               8 + 0x880 + 8 < ACCU_dcr_source_BYTES, "DBR1 tagged qword and matched row primers");

static struct state state_read(void)
{
    struct state s = {
        .mask = mi[3], .cart = pi[1], .status = pi[4], .dram = pi[0],
        .vi = {vi[0], vi[9], vi[10]}, .busy = accu_refresh_devices_busy(),
    };
    for (unsigned i = 0; i < 4; ++i)
        s.domain[i] = pi[5 + i];
    return s;
}

static void restore(void)
{
    const struct state *const s = &PACKET.saved;
    if (!(pi[4] & 3)) {
        pi[5] = s->domain[0];
        pi[1] = s->cart;
        dma_barrier();
    }
    accu_probe_restore_sp_video();
    uint32_t command = 0;
    for (unsigned i = 0; i < 6; ++i)
        command |= (s->mask & (1u << i) ? 2u : 1u) << (2 * i);
    mi[3] = command;
}

static unsigned half(const uint32_t t[3])
{
    return t[1] - t[0] - 1;
}

static bool triplet(const uint32_t t[3])
{
    return half(t) <= 1 && t[2] - t[0] == 4;
}

static unsigned phase_at(const uint32_t t[3], uint32_t origin)
{
    return (2 * ((t[2] - origin) % 3) + half(t)) % 6;
}

static bool calibrated_cart(const struct packet *p)
{
    static const uint32_t domain[] = {0x40, 0x12, 0x07, 0x03};
    return p->identity.signature == 0x53437632 && p->identity.firmware_version == 0x00020014 &&
           p->identity.firmware_revision == 2 && !memcmp(p->saved.domain, domain, sizeof domain);
}

static bool ordinary_timing(const struct row *r, const struct packet *p)
{
    switch (r->plan.endpoint) {
    case DRY:
        return r->outer == 3;
    case FAST:
        return r->outer == 15;
    case CART:
    case LONG_CART: {
        if (!calibrated_cart(p))
            return true;
        const unsigned low = r->plan.endpoint == LONG_CART ? 266 : 218;
        return r->outer >= low && r->outer <= low + 2;
    }
    default:
        return true;
    }
}

static void stage(const struct packet *p, const struct plan *test)
{
    const unsigned offer = dbr_offer - dbr_rsp, observe = dbr_observe - dbr_rsp;
    const uint32_t *const ops[] = {NULL, dbr_in, dbr_out};
    const uint32_t *const tap[] = {dbr_observe, dbr_local_sample, dbr_busy_sample};
    for (unsigned i = 0; i < dbr_rsp_end - dbr_rsp; ++i)
        imem[DBR_RSP_ENTRY / 4 + i] = dbr_rsp[i];
    imem[DBR_RSP_ENTRY / 4 + offer] = ops[test->direction] ? *ops[test->direction] : 0;
    imem[DBR_RSP_ENTRY / 4 + observe] = *tap[test->direction];

    RAM[-1] = GUARD;
    RAM[0] = RAM0;
    RAM[1] = RAM1;
    RAM[2] = GUARD;
    dmem[DBR_CPU_TAG / 4 - 1] = GUARD;
    dmem[DBR_CPU_TAG / 4] = OLD;
    dmem[DBR_CPU_TAG / 4 + 1] = GUARD;
    dmem[DBR_DMA_LOCAL / 4 - 1] = GUARD;
    dmem[DBR_DMA_LOCAL / 4] = LOCAL0;
    dmem[DBR_DMA_LOCAL / 4 + 1] = LOCAL1;
    dmem[DBR_DMA_LOCAL / 4 + 2] = GUARD;
    dmem[DBR_RESULT / 4] = GUARD;
    dmem[DBR_RSP_PRE / 4] = test->pre;
    dmem[DBR_RSP_POST / 4] = test->post;
    *sp_pc = DBR_RSP_ENTRY;
    sp[0] = DBR_DMA_LOCAL;
    sp[1] = p->ram;
    sp[4] = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR |
            SP_WSTATUS_CLEAR_SSTEP | SP_WSTATUS_SET_INTR_BREAK;
}

static unsigned guards(void)
{
    return (RAM[-1] != GUARD) + (RAM[2] != GUARD) +
           (dmem[DBR_CPU_TAG / 4 - 1] != GUARD) + (dmem[DBR_CPU_TAG / 4 + 1] != GUARD) +
           (dmem[DBR_DMA_LOCAL / 4 - 1] != GUARD) + (dmem[DBR_DMA_LOCAL / 4 + 2] != GUARD);
}

static unsigned check(struct row *r, const struct packet *p)
{
    const struct plan *const test = &r->plan;
    const struct sample *const s = &r->sample;
    const bool cart = test->endpoint == CART || test->endpoint == LONG_CART;
    const bool running = test->kind != QUIET;
    unsigned flags = 0;
    if (!s->done || !(s->bank & RI_BANK) || !(s->bank & RI_ENABLE) ||
        ((s->bank ^ r->ri_after) & ~RI_BANK) || s->edge[1] - s->edge[0] > 96 ||
        s->prime[2] != GUARD || s->prime[0] - s->edge[1] < DBR_BANK_SETTLE ||
        s->launch[0] - s->prime[1] > 64 || s->launch[1] - s->launch[0] > 48 ||
        !triplet(s->release_taps) || phase_at(s->release_taps, p->origin) != s->phase)
        flags |= BAD_PHASE;
    if (test->kind != CAL && test->kind != OFFER) {
        if (!triplet(s->gate) || !triplet(s->open) || !triplet(s->close) ||
            phase_at(s->gate, p->origin) != s->phase ||
            phase_at(s->open, p->origin) != (s->phase + 3) % 6 ||
            s->gate[2] - s->launch[0] < s->delay || s->gate[2] - s->launch[0] > s->delay + 72 ||
            s->close[0] - s->open[2] > 640)
            flags |= BAD_PHASE;
        r->outer = 2 * (s->close[0] - s->open[2]) + half(s->close) - half(s->open);
        const uint32_t expected = test->endpoint == FAST ? mi[1] : cart ? CART_HEADER : 0;
        if (test->endpoint == BACKING ? s->value != RAM0 && s->value != LOCAL0 : s->value != expected)
            flags |= BAD_WORD;
        if (r->pi_after != (cart ? 0x10000004u : r->pi_before))
            flags |= BAD_WORD;
        if (test->kind != DMA && !(flags & BAD_PHASE) && !ordinary_timing(r, p))
            flags |= BAD_TIMING;
    }
    if (r->domain != p->saved.domain[0] + (test->endpoint == LONG_CART ? 32 : 0) ||
        r->local != (test->store && !test->equal ? NEW : OLD) || r->errors)
        flags |= BAD_WORD;

    if ((r->sp_status & (SP_STATUS_HALTED | SP_STATUS_BROKE | SP_STATUS_DMA_BUSY)) !=
        (SP_STATUS_HALTED | (running ? SP_STATUS_BROKE : 0)) || !!(r->mi & MI_SP) != running ||
        (running && (s->irq[1] - s->launch[0] > DBR_TIMEOUT ||
                     s->irq[1] - s->irq[0] > DBR_TIMEOUT)))
        flags |= BAD_DMA;
    if (test->direction) {
        const bool inbound = test->direction == IN;
        if (r->sp_dram != p->ram + 8 || r->sp_local != DBR_DMA_LOCAL + 8 ||
            r->ram[0] != (inbound ? RAM0 : LOCAL0) || r->ram[1] != (inbound ? RAM1 : LOCAL1) ||
            dmem[DBR_DMA_LOCAL / 4] != (inbound ? RAM0 : LOCAL0) ||
            dmem[DBR_DMA_LOCAL / 4 + 1] != (inbound ? RAM1 : LOCAL1) ||
            (inbound ? r->marked != RAM0 && r->marked != LOCAL0 : r->marked > 1))
            flags |= BAD_DMA;
    } else if (r->ram[0] != RAM0 || r->ram[1] != RAM1 ||
               (running ? r->marked != OLD &&
                          (r->marked != NEW || !test->store || test->equal ||
                           (test->store == AFTER && (s->cause[0] & IP2))) : r->marked != GUARD))
        flags |= BAD_DMA;
    return flags;
}

static bool measure(struct row *r, const struct packet *p, unsigned phase)
{
    const struct plan *const test = &r->plan;
    static const uintptr_t targets[] = {0, 0xa4300004u, 0xb0000000u, 0xb0000000u, 0};
    const uint32_t *const slots[] = {dbr_early, dbr_near, dbr_post};
    const uint32_t nop = 0;

    pi[5] = p->saved.domain[0] + (test->endpoint == LONG_CART ? 32 : 0);
    pi[1] = 0x10000020u;
    stage(p, test);
    for (unsigned i = 0; i < STORES - 1; ++i)
        accu_install_code(CODE + 4 * (slots[i] - dbr_code), test->store == i + 1 ? dbr_write : &nop, 4);
    accu_install_code(CODE + 4 * (dbr_access - dbr_code), test->endpoint == DRY ? dbr_access : dbr_read, 4);

    LIVE = (struct sample){
        .target = test->endpoint == BACKING ? (uintptr_t)RAM : targets[test->endpoint],
        .origin = p->origin, .phase = phase, .release = test->kind == QUIET ? 0 : SP_WSTATUS_CLEAR_HALT,
        .pointer = p->primers[test->other], .tag = test->equal ? OLD : NEW,
        .delay = test->kind == PUBLICATION ? DBR_ISSUE_AGE + 105 : DBR_ISSUE_AGE,
        .cal = test->kind == CAL || test->kind == OFFER,
    };
    dma_barrier();
    r->pi_before = pi[1];
    ((void (*)(struct sample *))CODE)(&LIVE);
    r->sample = LIVE;

    /* Timed RSP tap and Cause observation already closed. Allow
       the qword to settle before touching RI or the payload. */
    const uint32_t now = TICKS_READ();
    while (((sp[4] & SP_STATUS_HALTED) == 0 || sp[6]) && TICKS_READ() - now < DBR_TIMEOUT) {}
    const bool stopped = (sp[4] & SP_STATUS_HALTED) && !sp[6] && !(pi[4] & 3);
    if (!stopped) {
        r->flags = BAD_DMA;
        return false;
    }
    r->ri_after = ri[0];
    r->pi_after = pi[1];
    r->domain = pi[5];
    r->sp_status = sp[4];
    r->sp_dram = sp[1];
    r->sp_local = sp[0];
    r->mi = mi[2];
    r->local = dmem[DBR_CPU_TAG / 4];
    r->marked = dmem[DBR_RESULT / 4];
    r->ram[0] = RAM[0];
    r->ram[1] = RAM[1];
    r->errors = guards();
    r->flags = check(r, p);
    return true;
}

static unsigned plans(struct plan *p, bool full)
{
    static const unsigned cuts[] = {39, 43, 47, 51, 81, 85, 89, 93, 97};
    static const unsigned launches[] = {68, 74, 80, 86, 92};
    unsigned n = 0;
    for (unsigned end = FAST; end <= (full ? LONG_CART : CART); ++end)
        for (unsigned store = NONE; store < STORES; ++store)
            p[n++] = (struct plan){QUIET, end, store, 0, PARKED, 0, 1, 1};
    if (full) {
        for (unsigned end = FAST; end <= LONG_CART; ++end)
            p[n++] = (struct plan){QUIET, end, NEAR, 1, PARKED, 0, 1, 1};
    } else {
        p[n++] = (struct plan){QUIET, LONG_CART, NEAR, 0, PARKED, 0, 1, 1};
    }
    for (unsigned cut = 0; cut < sizeof cuts / sizeof *cuts; ++cut) {
        if (!full && cut != 2 && cut != 7)
            continue;
        p[n++] = (struct plan){CAL, DRY, NONE, 0, PARKED, 0, cuts[cut], 1};
        for (unsigned end = CART; end <= (full ? LONG_CART : CART); ++end) {
            if (full)
                p[n++] = (struct plan){MARK, end, NONE, 0, PARKED, 0, cuts[cut], 1};
            for (unsigned store = EARLY; store < STORES; ++store)
                p[n++] = (struct plan){MARK, end, store, 0, PARKED, 0, cuts[cut], 1};
        }
        if (full && (cut == 2 || cut == 3)) {
            for (unsigned store = EARLY; store < STORES; ++store)
                p[n++] = (struct plan){MARK, FAST, store, 0, PARKED, 0, cuts[cut], 1};
            p[n++] = (struct plan){MARK, CART, NEAR, 1, PARKED, 0, cuts[cut], 1};
        }
    }
    for (unsigned direction = IN; direction <= OUT; ++direction)
        for (unsigned row = 0; row <= full; ++row)
            for (unsigned time = 0; time < sizeof launches / sizeof *launches; ++time) {
                if (!full && time != 1)
                    continue;
                p[n++] = (struct plan){OFFER, DRY, NONE, 0, direction, row, launches[time], 1};
                p[n++] = (struct plan){DMA, DRY, NONE, 0, direction, row, launches[time], 10};
                p[n++] = (struct plan){DMA, CART, NONE, 0, direction, row, launches[time], 10};
                if (full)
                    p[n++] = (struct plan){DMA, LONG_CART, NONE, 0, direction, row, launches[time], 10};
                if (full && (time == 2 || time == 3))
                    for (unsigned end = DRY; end <= LONG_CART; ++end) {
                        if (end == FAST)
                            continue;
                        p[n++] = (struct plan){DMA, end, NONE, 0, direction, row, launches[time], 1};
                        p[n++] = (struct plan){DMA, end, NONE, 0, direction, row, launches[time], 4};
                    }
                if (direction == OUT)
                    p[n++] = (struct plan){PUBLICATION, BACKING, NONE, 0, direction, row, launches[time], 10};
            }
    return n;
}

static void capture(struct accu_result *result)
{
    struct packet *const p = &PACKET;
    p->restored = state_read();
    const struct state *const a = &p->saved, *const b = &p->restored;
    if (a->mask != b->mask || a->cart != b->cart || a->dram != b->dram || a->status != b->status ||
        a->busy != b->busy || memcmp(a->domain, b->domain, sizeof a->domain) || memcmp(a->vi, b->vi, sizeof a->vi))
        p->flags |= BAD_RESTORE;
    if (result->kind != ACCU_FAULT)
        accu_exact(result, p->flags, 0);
    accu_probe_capture(ID, p, offsetof(struct packet, row) + p->count * sizeof *p->row);
}

static void dbus_reply(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    if (!accu_probe_claim_sp_video(result))
        return;
    struct packet *const p = &PACKET;
    const uint32_t start = TICKS_READ();
    memset(p, 0, offsetof(struct packet, row));
    p->saved = state_read();
    p->magic = MAGIC;
    p->version = 2;
    p->profile = accu_test_argument();
    p->stride = sizeof *p->row;
    p->code = (uintptr_t)CODE;
    p->access = p->code + 4 * (dbr_access - dbr_code);
    p->write_pc[0] = p->code + 4 * (dbr_early - dbr_code);
    p->write_pc[1] = p->code + 4 * (dbr_near - dbr_code);
    p->write_pc[2] = p->code + 4 * (dbr_post - dbr_code);
    p->rsp_entry = DBR_RSP_ENTRY;
    p->offer = DBR_RSP_ENTRY + 4 * (dbr_offer - dbr_rsp);
    p->observe = DBR_RSP_ENTRY + 4 * (dbr_observe - dbr_rsp);
    p->ram = PhysicalAddr(RAM);
    p->primers[0] = (uintptr_t)RAM + 0x80;
    p->primers[1] = p->primers[0] + 0x800;
    p->identity = *accu_boot_cart_identity();
    accu_on_cleanup(restore);
    accu_after_cleanup(capture);
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    const bool full = p->profile != 0;
    if (!accu_guard_rcp_origin(&p->origin) || p->saved.busy || (p->saved.status & 7) ||
        p->saved.domain[0] > 0xdf || !accu_probe_quiet_ntsc_video() ||
        vi[0] || vi[9] || vi[10] != 0x03ff0000 || !(ri[0] & RI_ENABLE) ||
        (dbr_end - dbr_code) * 4 > ACCU_paced_wrap_code_BYTES) {
        p->flags = BAD_SETUP;
        return;
    }

    mi[3] = 0x556;
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(dcr_source), ACCU_dcr_source_BYTES);
    for (unsigned i = 0; i < 2; ++i)
        *(volatile uint32_t *)(uintptr_t)p->primers[i] = GUARD;
    accu_install_code(CODE, dbr_code, (dbr_end - dbr_code) * sizeof *dbr_code);

    struct plan schedule[MAX_PLANS];
    const unsigned n = plans(schedule, full);
    const unsigned orders = full ? ORDERS : 1;
    const unsigned phases = full ? PHASES : 1;
    const unsigned cells = n * phases;
    p->expected = orders * cells;
    for (unsigned order = 0; order < orders; ++order) {
        const bool reverse = (order != 0) != (p->profile == 2);
        for (unsigned i = 0; i < cells; ++i) {
            const unsigned cell = reverse ? cells - 1 - i : i;
            struct row *const r = &p->row[p->count++];
            *r = (struct row){.order = order, .plan = schedule[cell % n]};
            const bool settled = measure(r, p, 3 * (cell / n));
            p->flags |= r->flags;
            if (!settled)
                goto done;
        }
    }
done:
    p->elapsed = TICKS_READ() - start;
    if (vi[0] || !(ri[0] & RI_ENABLE))
        p->flags |= BAD_SETUP;
}

static const struct accu_parameter_range ranges[] = {{1, 2, 1, "DBUS reply and write-data sweep in reciprocal order"}};
static const struct accu_parameters parameters = {.ranges = ranges, .range_count = 1};
const struct accu_test_meta accu_meta_4021 = {.parameters = &parameters};

ACCU_TEST_TABLE(accu_dbus_reply_tests) = {
    {ID, "rcp.dbus-reply-write-turn (CPU clocks)", dbus_reply,
     .flags = ACCU_TEST_RCP_PHASE_ENTRY | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_4021},
    {0},
};
