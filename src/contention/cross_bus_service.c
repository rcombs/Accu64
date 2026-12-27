#include "cross_bus_service_layout.h"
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
    ID = 4032, MAGIC = 0x43425331, MAX_PLANS = 294, MAX_ROWS = 2 * MAX_PLANS,
    EMPTY = 0x1b6300, NEXT = EMPTY + 8, SP_RAM = 0x1b6400, PI_RAM = 0x1b6480,
    PRIME = SP_RAM + 0x100, OTHER = PRIME + 0x800, ROM = 0x10000000, PI_AGE = 64,
    PI_DRAM = 0, PI_CART = 1, PI_LEN = 3, REG_PI_STATUS = 4, PI_LAT = 5,
    PI_BUSY = 3, PI_ERROR = 4, PI_ACK = 2, MI_SP = 1, MI_PI = 0x10,
    DP_FREEZE = 2, SET_FREEZE = 8, CLEAR_FREEZE = 4,
    RI_BANK = 0x10000, RI_ENABLE = 0x20000,
    RUN_STATE = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR |
                SP_WSTATUS_CLEAR_SSTEP | SP_WSTATUS_SET_INTR_BREAK,
    ACCU_cbs_ram_OFFSET = EMPTY - 16 - (ACCU_SCRATCH_BASE & 0x1fffffff),
    ACCU_cbs_ram_BYTES = OTHER + 16 - EMPTY + 16,
};
enum { DRY, FAST, CART, SLOW_CART, PI_READ, SLOW_PI, BACKING };
enum { SHAM, CPU_END, CPU_FREEZE, CPU_MI };
enum { PARKED, RSP_END, RSP_IN, RSP_OUT };
enum { TAP_END, TAP_LOCAL, TAP_BUSY };
enum { NONE, PI_STATE, PI_DATA, PI_IRQ };
enum { BAD_SETUP = 1, BAD_CLOCK = 2, BAD_ROUTE = 4, BAD_SP = 8, BAD_PI = 16,
       BAD_TAG = 32, BAD_RESTORE = 64, BAD_EARLY_END = 128 };
#define GUARD UINT32_C(0x2bef936a)
#define RAM0 UINT32_C(0x79603c82)
#define RAM1 UINT32_C(0xe5985607)
#define LOCAL0 UINT32_C(0x18be751b)
#define LOCAL1 UINT32_C(0x61f4aba8)
#define OLD_PI UINT32_C(0x6a2c995d)
#define ROM_MAGIC UINT32_C(0x80371240)

struct edge { uint32_t lo, hi; };
struct step {
    uint32_t age, op, address, data;
    struct edge at;
    uint32_t value, cause_before, cause_after, reserved;
};
struct sample {
    struct step step[CBS_STEPS];
    uint32_t origin, phase, count, prime;
    struct edge edge;
    uint32_t ri;
    struct edge prime_at;
    uint32_t prime_value, release[3], release_close;
    struct edge irq;
    uint32_t done;
};
struct plan {
    uint32_t endpoint, command, rsp, tap, placement, pre, post, cmd_age, read_age, probe;
};
struct device_state {
    uint32_t pi_dram, pi_cart, pi_status, pi_domain[4], mask, vi_control, vi_h, vi_v;
};
struct row {
    struct plan plan;
    uint32_t reverse, flags, ri_after, beam_before, beam_after, pi_lat, before_pi_cart;
    uint32_t dpc_start, dpc_end, dpc_current, dpc_status, mi, mask;
    uint32_t sp_status, sp_dram, sp_local, tap, local[2], ram[2];
    uint32_t pi_status, pi_dram, pi_cart, pi_data[2], ack_mi;
    struct edge pi_last, pi_first;
    struct sample s;
};
struct packet {
    uint32_t magic, version, profile, expected, count, flags, stride, elapsed;
    uint32_t origin, code, release, write, read, rsp_entry, rsp_offer, rsp_tap, rsp_break;
    uint32_t pi_payload[2], mi_version, initial_ri, final_ri;
    struct accu_cart_identity identity;
    struct device_state saved, restored;
    struct row rows[MAX_ROWS];
};

#define CODE ACCU_SCRATCH(paced_wrap_code)
#define LIVE (*(struct sample *)ACCU_SCRATCH(paced_wrap_work))
#define PACKET (*(struct packet *)ACCU_SCRATCH(probe_packet))
static volatile uint32_t *const sp = (void *)0xa4040000u;
static volatile uint32_t *const dmem = (void *)0xa4000000u;
static volatile uint32_t *const imem = (void *)0xa4001000u;
static volatile uint32_t *const sp_pc = (void *)0xa4080000u;
static volatile uint32_t *const pi = (void *)0xa4600000u;
static volatile uint32_t *const mi = (void *)0xa4300000u;
static volatile const uint32_t *const vi = (void *)0xa4400000u;
static volatile const uint32_t *const ri = (void *)0xa4700010u;
extern const uint32_t cbs_start[], cbs_end[], cbs_release[], cbs_write[], cbs_read[];
extern const uint32_t cbs_rsp[], cbs_rsp_end[], cbs_offer[], cbs_tap[], cbs_ops[], cbs_taps[], cbs_break[];

ACCU_SCRATCH_CHECK(cbs_ram, ACCU_cbs_ram_BYTES, 16);
ACCU_SCRATCH_BEFORE(paced_wrap_code, cbs_ram);
ACCU_SCRATCH_BEFORE(cbs_ram, paced_wrap_work);
_Static_assert(sizeof(struct step) == CBS_STEP_SIZE && offsetof(struct sample, origin) == CBS_ORIGIN &&
               offsetof(struct sample, release) == CBS_RELEASE && offsetof(struct sample, done) == CBS_DONE &&
               sizeof LIVE == CBS_SIZE && sizeof LIVE <= ACCU_paced_wrap_work_BYTES &&
               sizeof(struct row) == 352 && sizeof PACKET <= ACCU_probe_packet_BYTES,
               "CBS1 guest packet and installed work layout");

static volatile uint32_t *ram(unsigned address)
{
    return (void *)(uintptr_t)(0xa0000000u | address);
}

static bool pi_job(unsigned endpoint)
{
    return endpoint == PI_READ || endpoint == SLOW_PI;
}

static bool scalar_cart(unsigned endpoint)
{
    return endpoint == CART || endpoint == SLOW_CART;
}

static bool stock_domain(const struct device_state *s)
{
    static const uint32_t domain[] = {0x40, 0x12, 0x07, 0x03};
    return !memcmp(s->pi_domain, domain, sizeof domain);
}

static struct device_state state(void)
{
    struct device_state s = {
        .pi_dram = pi[PI_DRAM], .pi_cart = pi[PI_CART], .pi_status = pi[REG_PI_STATUS],
        .mask = mi[3], .vi_control = vi[0], .vi_h = vi[9], .vi_v = vi[10],
    };
    for (unsigned i = 0; i < 4; ++i)
        s.pi_domain[i] = pi[PI_LAT + i];
    return s;
}

static void drain_empty(void)
{
    if (dpc[DPC_STATUS] & START_VALID)
        dpc[DPC_END] = dpc[DPC_START];
    dma_barrier();
    dpc[DPC_STATUS] = CLEAR_FREEZE;
    dma_barrier();
}

static void restore(void)
{
    struct packet *const p = &PACKET;
    const struct device_state *const s = &p->saved;
    if (!(pi[REG_PI_STATUS] & PI_BUSY)) {
        if (mi[2] & MI_PI)
            pi[REG_PI_STATUS] = PI_ACK;
        pi[PI_LAT] = s->pi_domain[0];
        pi[PI_DRAM] = s->pi_dram;
        pi[PI_CART] = s->pi_cart;
        dma_barrier();
    }
    drain_empty();
    accu_probe_restore_rdp_sp_video();
    dma_barrier();
    p->restored = state();
    p->final_ri = ri[0];
    if (memcmp(s, &p->restored, sizeof *s) || ((p->initial_ri ^ p->final_ri) & ~RI_BANK) ||
        (mi[2] & (MI_PI | MI_DP)))
        p->flags |= BAD_RESTORE;
}

static void capture(struct accu_result *result)
{
    struct packet *const p = &PACKET;
    p->elapsed = TICKS_READ() - p->elapsed;
    if (result->kind != ACCU_FAULT)
        accu_exact(result, p->flags, 0);
    accu_probe_capture(ID, p, offsetof(struct packet, rows) + p->count * sizeof *p->rows);
}

static bool prepare(struct row *r, const struct packet *p)
{
    const struct plan *const q = &r->plan;
    drain_empty();
    dpc[DPC_START] = EMPTY;
    dpc[DPC_END] = EMPTY;
    dma_barrier();
    if (dpc[DPC_CURRENT] != EMPTY || (dpc[DPC_STATUS] & DPC_BUSY))
        return false;
    dpc[DPC_STATUS] = SET_FREEZE;
    dpc[DPC_START] = NEXT;
    mi[3] = 16; /* Keep the unrelated MI AI source masked. */
    dma_barrier();
    if (dpc[DPC_START] != NEXT || dpc[DPC_END] != EMPTY || dpc[DPC_CURRENT] != EMPTY ||
        (dpc[DPC_STATUS] & (DP_FREEZE | START_VALID | DMA_BUSY | 1)) != (DP_FREEZE | START_VALID))
        return false;

    const unsigned rsp = CBS_RSP_ENTRY / 4;
    imem[rsp + (cbs_offer - cbs_rsp)] = cbs_ops[q->rsp];
    imem[rsp + (cbs_tap - cbs_rsp)] = cbs_taps[q->tap];
    dmem[CBS_RSP_PRE / 4] = q->pre;
    dmem[CBS_RSP_POST / 4] = q->post;
    dmem[CBS_RSP_ARG / 4] = q->rsp == RSP_END ? NEXT : 7;
    dmem[CBS_RSP_VALUE / 4] = GUARD;
    dmem[CBS_LOCAL / 4 - 1] = dmem[CBS_LOCAL / 4 + 2] = GUARD;
    dmem[CBS_LOCAL / 4] = LOCAL0;
    dmem[CBS_LOCAL / 4 + 1] = LOCAL1;
    *sp_pc = CBS_RSP_ENTRY;
    sp[0] = CBS_LOCAL;
    sp[1] = SP_RAM;
    sp[4] = RUN_STATE;

    volatile uint32_t *const backing = ram(SP_RAM), *const payload = ram(PI_RAM);
    backing[-1] = backing[2] = payload[-1] = payload[2] = GUARD;
    backing[0] = RAM0;
    backing[1] = RAM1;
    payload[0] = payload[1] = OLD_PI;
    pi[PI_LAT] = p->saved.pi_domain[0] + (q->endpoint == SLOW_CART || q->endpoint == SLOW_PI ? 32 : 0);
    pi[PI_CART] = pi_job(q->endpoint) ? ROM : ROM + 32;
    pi[PI_DRAM] = PI_RAM;
    dma_barrier();
    r->pi_lat = pi[PI_LAT];
    r->before_pi_cart = pi[PI_CART];
    r->beam_before = vi[4];
    return true;
}

static void step(struct sample *s, unsigned age, unsigned op, unsigned addr, unsigned data)
{
    unsigned i = s->count++;
    while (i && s->step[i - 1].age > age) {
        s->step[i] = s->step[i - 1];
        --i;
    }
    s->step[i] = (struct step){.age = age, .op = op, .address = addr, .data = data};
}

static struct sample schedule(const struct plan *q, uint32_t origin, unsigned phase)
{
    struct sample s = {.origin = origin, .phase = phase, .prime = (uintptr_t)ram(q->placement ? OTHER : PRIME)};
    if (q->cmd_age) {
        static const uint32_t addr[] = {0, 0xa4100004u, 0xa410000cu, 0xa430000cu};
        static const uint32_t value[] = {0, NEXT, SET_FREEZE, 32};
        step(&s, q->cmd_age, q->command == SHAM ? CBS_NOP : CBS_SW, addr[q->command], value[q->command]);
    }
    if (pi_job(q->endpoint)) {
        step(&s, PI_AGE, CBS_SW, (uintptr_t)&pi[PI_LEN], 7);
        static const uintptr_t probes[] = {0, 0xa4600010u, 0xa0000000u | (PI_RAM + 4), 0xa4300008u};
        step(&s, q->read_age, q->probe == NONE ? CBS_NOP : CBS_LW, probes[q->probe], 0);
    } else {
        static const uintptr_t probes[] = {0, 0xa4300004u, 0xb0000000u, 0xb0000000u,
                                           0, 0, 0xa0000000u | SP_RAM};
        step(&s, q->read_age, q->endpoint == DRY ? CBS_NOP : CBS_LW, probes[q->endpoint], 0);
    }
    return s;
}

static void observe_pi(struct row *r)
{
    if (pi_job(r->plan.endpoint)) {
        const uint32_t start = TICKS_READ();
        for (;;) {
            const uint32_t lo = TICKS_READ();
            const uint32_t raw = mi[2];
            const uint32_t hi = TICKS_READ();
            if (raw & MI_PI) {
                r->pi_first = (struct edge){lo, hi};
                break;
            }
            r->pi_last = (struct edge){lo, hi};
            if (hi - start > TICKS_FROM_US(300))
                break;
        }
    }
    r->pi_status = pi[REG_PI_STATUS];
    r->pi_dram = pi[PI_DRAM];
    r->pi_cart = pi[PI_CART];
    r->pi_data[0] = ram(PI_RAM)[0];
    r->pi_data[1] = ram(PI_RAM)[1];
    r->mi = mi[2];
    if (pi_job(r->plan.endpoint)) {
        pi[REG_PI_STATUS] = PI_ACK;
        dma_barrier();
    }
    r->ack_mi = mi[2];
}

static unsigned verify(const struct row *r, const struct packet *p)
{
    const struct plan *const q = &r->plan;
    const struct sample *const s = &r->s;
    unsigned flags = 0;
    const bool end = q->command == CPU_END || q->rsp == RSP_END;
    const bool dma = q->rsp == RSP_IN || q->rsp == RSP_OUT;
    const bool running_pi = pi_job(q->endpoint);
    const bool inbound = q->rsp == RSP_IN;
    const unsigned half = s->release[1] - s->release[0] - 1;
    if (!s->done || s->edge.hi - s->edge.lo > 120 || (s->ri & (RI_BANK | RI_ENABLE)) != (RI_BANK | RI_ENABLE) ||
        ((s->ri ^ r->ri_after) & ~RI_BANK) || s->prime_at.lo - s->edge.hi < 192 || s->prime_value != GUARD ||
        s->release[2] - s->release[0] != 4 || half > 1 ||
        2 * ((s->release[2] - p->origin) % 3) + half != s->phase ||
        s->release_close - s->release[2] > 64 || s->irq.hi - s->release[2] > 2460)
        flags |= BAD_CLOCK;
    if (r->dpc_start != NEXT || r->dpc_end != (end ? NEXT : EMPTY) || r->dpc_current != (end ? NEXT : EMPTY) ||
        (r->dpc_status & (DP_FREEZE | DPC_BUSY | 1)) != (DP_FREEZE | (end ? 0 : START_VALID)) ||
        (r->mi & (MI_DP | MI_SP)) != MI_SP || !!(r->mask & 4) != (q->command == CPU_MI))
        flags |= BAD_ROUTE;
    if ((r->sp_status & 0x0f) != 3 || (dma && (r->sp_dram != SP_RAM + 8 || r->sp_local != CBS_LOCAL + 8)) ||
        r->local[0] != (inbound ? RAM0 : LOCAL0) || r->local[1] != (inbound ? RAM1 : LOCAL1) ||
        r->ram[0] != (q->rsp == RSP_OUT ? LOCAL0 : RAM0) || r->ram[1] != (q->rsp == RSP_OUT ? LOCAL1 : RAM1))
        flags |= BAD_SP;
    if (q->tap == TAP_END && (r->tap != EMPTY && (!end || r->tap != NEXT)))
        flags |= BAD_ROUTE;
    if (q->tap == TAP_LOCAL && r->tap != LOCAL0 && (!inbound || r->tap != RAM0))
        flags |= BAD_TAG;
    if (q->tap == TAP_BUSY && (r->tap > 1 || (!dma && r->tap)))
        flags |= BAD_SP;
    /* The early cut closes well before the first independent PI
       publication. Both the CPU END and sham reserve the same slot.
       Cause qualifies that the RSP tap preceded the PI_STATUS read. */
    if (running_pi && q->probe == PI_STATE && q->cmd_age == 128 && stock_domain(&p->saved)) {
        const struct step *const t = &s->step[s->count - 1];
        if (!(t->value & 1) || !(t->cause_before & 0x400) ||
            r->tap != (q->command == CPU_END ? NEXT : EMPTY))
            flags |= BAD_EARLY_END;
    }
    if ((r->pi_status & (PI_BUSY | PI_ERROR)) || !!(r->mi & MI_PI) != running_pi || (r->ack_mi & MI_PI) ||
        (running_pi && (!r->pi_first.hi || r->pi_cart != ROM + 8 || r->pi_dram != PI_RAM + 8)) ||
        (scalar_cart(q->endpoint) && r->pi_cart != ROM + 4) ||
        (!running_pi && !scalar_cart(q->endpoint) && r->pi_cart != r->before_pi_cart) ||
        r->pi_data[0] != (running_pi ? p->pi_payload[0] : OLD_PI) ||
        r->pi_data[1] != (running_pi ? p->pi_payload[1] : OLD_PI))
        flags |= BAD_PI;
    for (unsigned i = 0; i < s->count; ++i) {
        const struct step *const t = &s->step[i];
        const unsigned age = t->at.lo - s->release[2];
        const unsigned span = t->at.hi - t->at.lo;
        if (age < t->age || age > t->age + 190 || span > 220)
            flags |= BAD_CLOCK;
        if (t->op == CBS_LW) {
            if ((q->endpoint == FAST && t->value != p->mi_version) ||
                (scalar_cart(q->endpoint) && t->value != p->pi_payload[0]) ||
                (q->endpoint == BACKING && t->value != RAM0 && (q->rsp != RSP_OUT || t->value != LOCAL0)) ||
                (running_pi && q->probe == PI_DATA && t->value != OLD_PI && t->value != p->pi_payload[1]))
                flags |= BAD_TAG;
            if (q->command == SHAM && q->rsp == PARKED &&
                ((q->endpoint == FAST && (span < 5 || span > 14)) ||
                 (scalar_cart(q->endpoint) && p->identity.signature == 0x53437632 &&
                  p->identity.firmware_version == 0x00020014 && p->identity.firmware_revision == 2 &&
                  stock_domain(&p->saved) &&
                  (span < (q->endpoint == CART ? 105 : 129) || span > (q->endpoint == CART ? 116 : 140)))))
                flags |= BAD_CLOCK;
        }
    }
    if (ram(SP_RAM)[-1] != GUARD || ram(SP_RAM)[2] != GUARD || ram(PI_RAM)[-1] != GUARD ||
        ram(PI_RAM)[2] != GUARD || ram(EMPTY)[-1] != GUARD || ram(NEXT)[2] != GUARD ||
        dmem[CBS_LOCAL / 4 - 1] != GUARD || dmem[CBS_LOCAL / 4 + 2] != GUARD)
        flags |= BAD_TAG;
    return flags;
}

static void visit(const struct plan *plan, unsigned reverse, unsigned phase)
{
    struct packet *const p = &PACKET;
    struct row *const r = &p->rows[p->count++];
    *r = (struct row){.plan = *plan, .reverse = reverse};
    if (!prepare(r, p)) {
        p->flags |= r->flags = BAD_SETUP;
        return;
    }
    LIVE = schedule(plan, p->origin, phase);
    ((void (*)(struct sample *))CODE)(&LIVE);
    r->s = LIVE;
    const uint32_t start = TICKS_READ();
    while (((sp[4] & 0x0d) != 1) && TICKS_READ() - start < TICKS_FROM_US(200)) {}
    observe_pi(r);
    r->ri_after = ri[0];
    r->beam_after = vi[4];
    r->dpc_start = dpc[DPC_START];
    r->dpc_end = dpc[DPC_END];
    r->dpc_current = dpc[DPC_CURRENT];
    r->dpc_status = dpc[DPC_STATUS];
    r->mask = mi[3];
    r->sp_status = sp[4];
    r->sp_dram = sp[1];
    r->sp_local = sp[0];
    r->tap = dmem[CBS_RSP_VALUE / 4];
    for (unsigned i = 0; i < 2; ++i) {
        r->local[i] = dmem[CBS_LOCAL / 4 + i];
        r->ram[i] = ram(SP_RAM)[i];
    }
    p->flags |= r->flags = verify(r, p);
}

static unsigned plans(struct plan *plan)
{
    static const unsigned scalar[] = {24, 40, 54, 63, 68, 73, 79, 88};
    static const unsigned posted[] = {28, 32, 36, 42};
    static const unsigned pi_cuts[] = {92, 140, 178, 198, 218, 240, 282, 340};
    static const unsigned cpu_cuts[] = {128, 164, 196, 220, 244};
    unsigned n = 0;
    for (unsigned ep = FAST; ep <= SLOW_CART; ++ep) {
        for (unsigned i = 0; i < sizeof scalar / sizeof *scalar; ++i)
            for (unsigned op = PARKED; op <= RSP_END; ++op)
                plan[n++] = (struct plan){ep, SHAM, op, TAP_END, 0, scalar[i], 2, 0, 112, NONE};
        for (unsigned cmd = SHAM; cmd <= CPU_MI; ++cmd)
            for (unsigned i = 0; i < sizeof posted / sizeof *posted; ++i)
                plan[n++] = (struct plan){ep, cmd, PARKED, TAP_END, 0, posted[i], 1, 97, 112, NONE};
    }
    for (unsigned ep = PI_READ; ep <= SLOW_PI; ++ep) {
        for (unsigned i = 0; i < sizeof pi_cuts / sizeof *pi_cuts; ++i)
            for (unsigned read = PI_STATE; read <= PI_IRQ; ++read)
                plan[n++] = (struct plan){ep, SHAM, PARKED, TAP_END, 0, 18, 2, 0, pi_cuts[i], read};
        for (unsigned i = 0; i < sizeof cpu_cuts / sizeof *cpu_cuts; ++i) {
            const unsigned age = cpu_cuts[i];
            for (unsigned cmd = SHAM; cmd <= CPU_END; ++cmd) {
                plan[n++] = (struct plan){ep, cmd, PARKED, TAP_END, 0, (age - 18) / 3, 1, age, age + 16, PI_DATA};
                plan[n++] = (struct plan){ep, cmd, PARKED, TAP_END, 0, (age + 5) / 3, 1, age, age + 32, PI_STATE};
                plan[n++] = (struct plan){ep, cmd, PARKED, TAP_END, 0, (age + 5) / 3, 1, age, age + 32, PI_IRQ};
            }
        }
        plan[n++] = (struct plan){ep, CPU_FREEZE, PARKED, TAP_END, 0, 67, 1, 196, 228, PI_STATE};
        plan[n++] = (struct plan){ep, CPU_MI, PARKED, TAP_END, 0, 67, 1, 196, 228, PI_STATE};
    }
    for (unsigned place = 0; place < 2; ++place)
        for (unsigned rsp = PARKED; rsp <= RSP_OUT; ++rsp) {
            if (rsp == RSP_END)
                continue;
            plan[n++] = (struct plan){DRY, SHAM, rsp, TAP_LOCAL, place, 58, 1, 164, 216, NONE};
            plan[n++] = (struct plan){DRY, SHAM, rsp, TAP_LOCAL, place, 58, 10, 164, 216, NONE};
            for (unsigned cmd = SHAM; cmd <= CPU_END; ++cmd)
                for (unsigned j = 0; j < 2; ++j) {
                    const unsigned age = j ? 190 : 164;
                    plan[n++] = (struct plan){CART, cmd, rsp, TAP_LOCAL, place, 58, 1, age, 216, NONE};
                    plan[n++] = (struct plan){CART, cmd, rsp, TAP_LOCAL, place, 58, 10, age, 216, NONE};
                    plan[n++] = (struct plan){BACKING, cmd, rsp, TAP_BUSY, place, 58, 3, age, 208, NONE};
                }
        }
    return n;
}

static void cross_bus_service(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    if (mi[2] & MI_PI) {
        accu_skip(result, 1);
        return;
    }
    const struct device_state original = state();
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    struct packet *const p = &PACKET;
    memset(p, 0, offsetof(struct packet, rows));
    p->elapsed = TICKS_READ();
    p->magic = MAGIC;
    p->version = 1;
    p->profile = accu_test_argument();
    p->stride = sizeof *p->rows;
    p->code = CBS_CODE;
    p->release = CBS_CODE + 4 * (cbs_release - cbs_start);
    p->write = CBS_CODE + 4 * (cbs_write - cbs_start);
    p->read = CBS_CODE + 4 * (cbs_read - cbs_start);
    p->rsp_entry = CBS_RSP_ENTRY;
    p->rsp_offer = CBS_RSP_ENTRY + 4 * (cbs_offer - cbs_rsp);
    p->rsp_tap = CBS_RSP_ENTRY + 4 * (cbs_tap - cbs_rsp);
    p->rsp_break = CBS_RSP_ENTRY + 4 * (cbs_break - cbs_rsp);
    p->identity = *accu_boot_cart_identity();
    p->saved = original;
    p->initial_ri = ri[0];
    accu_on_cleanup(restore);
    accu_after_cleanup(capture);
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    if ((uintptr_t)CODE != CBS_CODE || !accu_guard_rcp_origin(&p->origin) || accu_refresh_devices_busy() ||
        (p->saved.pi_status & 7) || p->saved.pi_domain[0] > 0xdf || !(p->initial_ri & RI_ENABLE) ||
        !accu_probe_quiet_ntsc_video() || (cbs_end - cbs_start) * 4 > ACCU_paced_wrap_code_BYTES) {
        p->flags |= BAD_SETUP;
        return;
    }
    mi[3] = 0x556;
    p->pi_payload[0] = *(volatile const uint32_t *)0xb0000000u;
    p->pi_payload[1] = *(volatile const uint32_t *)0xb0000004u;
    if (p->pi_payload[0] != ROM_MAGIC) {
        p->flags |= BAD_SETUP;
        return;
    }
    p->mi_version = mi[1];
    data_cache_hit_writeback_invalidate((void *)(0x80000000u | (EMPTY - 16)), ACCU_cbs_ram_BYTES);
    *ram(PRIME) = *ram(OTHER) = GUARD;
    ram(EMPTY)[-1] = ram(NEXT)[2] = GUARD;
    ram(EMPTY)[0] = ram(EMPTY)[1] = ram(NEXT)[0] = ram(NEXT)[1] = 0;
    for (unsigned i = 0; i < cbs_rsp_end - cbs_rsp; ++i)
        imem[CBS_RSP_ENTRY / 4 + i] = cbs_rsp[i];
    accu_install_code(CODE, cbs_start, 4 * (cbs_end - cbs_start));

    const bool full = p->profile == ACCU_RECIPROCAL_FORWARD || p->profile == ACCU_RECIPROCAL_REVERSE;
    if (full) {
        struct plan plan[MAX_PLANS];
        const unsigned n = plans(plan);
        p->expected = 2 * n;
        for (unsigned pass = 0; pass < 2; ++pass) {
            const unsigned reverse = pass ^ (p->profile == ACCU_RECIPROCAL_REVERSE);
            for (unsigned i = 0; i < n && !(p->flags & BAD_SETUP); ++i)
                visit(&plan[reverse ? n - 1 - i : i], reverse, 3 * pass);
        }
    } else {
        static const struct plan compact[] = {
            {FAST, SHAM, PARKED, TAP_END, 0, 24, 2, 0, 112, NONE},
            {CART, SHAM, RSP_END, TAP_END, 0, 63, 2, 0, 112, NONE},
            {SLOW_CART, CPU_END, PARKED, TAP_END, 0, 64, 1, 97, 112, NONE},
            {PI_READ, SHAM, PARKED, TAP_END, 0, 44, 1, 128, 160, PI_STATE},
            {PI_READ, CPU_END, PARKED, TAP_END, 0, 44, 1, 128, 160, PI_STATE},
            {SLOW_PI, SHAM, PARKED, TAP_END, 0, 73, 2, 0, 340, PI_DATA},
            {CART, CPU_END, RSP_IN, TAP_LOCAL, 0, 76, 3, 190, 216, NONE},
            {BACKING, CPU_END, RSP_OUT, TAP_BUSY, 1, 76, 3, 190, 194, NONE},
        };
        p->expected = sizeof compact / sizeof *compact;
        for (unsigned i = 0; i < p->expected && !(p->flags & BAD_SETUP); ++i)
            visit(&compact[i], i & 1, 3 * (i & 1));
    }
}

ACCU_TEST_TABLE(accu_cross_bus_service_tests) = {
    {ID, "rcp.cross-bus-service", cross_bus_service, .flags = ACCU_TEST_RCP_PHASE_ENTRY | ACCU_TEST_CLEAR_PI,
     .meta = &accu_meta_reciprocal_scope},
    {0},
};
