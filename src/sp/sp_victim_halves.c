#include "fault.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdp/rdp_test.h"
#include "refresh.h"
#include "report.h"
#include "scratch_code.h"
#include "sp_cpu_request_class_layout.h"
#include "sp_parcel_refill_layout.h"
#include "sp_short_packet_layout.h"
#include "test_policy.h"

#include <rdk.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

enum { IDLE, CLEAN_MISS, DIRTY_MISS, CLEAN_WB, DIRTY_WB, POSTED, ANNULLED, ROW_READ };
enum { PARKED, PRIMARY, OFFER, LOCAL_TAP, BUSY_TAP };
enum { INDEPENDENT, CONFLICT, PLACEMENTS };
enum { FIRST, SECOND, DISJOINT };
enum {
    ID = 4041, MAGIC = 0x44565031, /* DVP1 */
    OLD0 = 0x43ec957b, OLD1 = 0x4bff318f, OLD2 = 0x4bff318c, OLD3 = 0x4bff318d,
    GUARD = 0x2bef936a, PRIME = 0x27136c84, CONTROL = 0x57e8c342,
    BANK = 0x10000, RI_ON = 0x20000, MI_SP = 1, TAG_MASK = 0xffffffc0u, TAG_VALID = 0xc0,
    RSP_STOP_SLOT = 36, FIRST_DELAY = 5, LAST_DELAY = CRC_PAD,
    MAX_ROWS = 700, BAD_SETUP = 1, BAD_PHASE = 2, BAD_CPU = 4, BAD_SP = 8,
    BAD_TAG = 16, BAD_BACKING = 32, BAD_WITNESS = 64, BAD_TIME = 128,
};

struct plan {
    uint8_t op, role, place, half, delay, phase, tap, swap;
};
struct row {
    uint32_t op, role, place, half, delay, phase, tap, swap;
    uint32_t flags, victim, target, source, before_ri, after_ri, open_clocks, cpu_clocks;
    uint32_t status, pc, mem, dram, pending, ack, tap_value;
    uint32_t qword[2], backing[4], guards;
    struct crc_trace trace;
};
struct packet {
    uint32_t magic, version, profile, expected, count, flags, stride, origin, elapsed;
    uint32_t code, release, operation, close, rsp_entry, offer, break_pc, live;
    uint32_t vi_control, vi_h, vi_v, beam, ri;
    struct row rows[MAX_ROWS];
};

struct live {
    struct crc_live cpu;
    uint32_t backing[4];
};

#define LIVE (*(struct live *)ACCU_SCRATCH(cache_pressure_live))
#define PACKET (*(struct packet *)ACCU_SCRATCH(probe_packet))

extern const uint32_t accu_short_packet_rsp[], accu_short_packet_rsp_offer[], accu_short_packet_rsp_length[];
static volatile uint32_t *const sp = (void *)0xa4040000u;
static volatile uint32_t *const pc = (void *)0xa4080000u;
static volatile uint32_t *const dmem = (void *)0xa4000000u;
static volatile uint32_t *const imem = (void *)0xa4001000u;
static volatile uint32_t *const mask = (void *)0xa430000cu;
static volatile const uint32_t *const ri = (void *)0xa4700010u;
static volatile const uint32_t *const vi = (void *)0xa4400000u;
static const uint32_t old_words[] = {OLD0, OLD1, OLD2, OLD3};

_Static_assert(offsetof(struct live, backing) == CRC_VICTIM_BACKING &&
               sizeof LIVE <= ACCU_cache_pressure_live_BYTES && sizeof PACKET <= ACCU_probe_packet_BYTES &&
               offsetof(struct packet, rows) == 88 && sizeof(struct row) == 256,
               "DVP1 shares CRC1's fixed ledger and fits the scope mailbox");
_Static_assert((SHORT_DEMAND & 0x1fff) == (SHORT_ALIAS & 0x1fff) &&
               (SHORT_DEMAND ^ 0x200000) + 0x900 < ACCU_EXPANSION_FIXTURE_END &&
               ((SHORT_DEMAND + 0x80) & 0x1fff) < (PRESS_LIVE_OFFSET & 0x1fff),
               "Distinct D-cache index for live state and matching expansion geometry");

static volatile uint32_t *ram(uint32_t physical)
{
    return (void *)(uintptr_t)(0xa0000000u | physical);
}

static void *cached(uint32_t physical)
{
    return (void *)(uintptr_t)(0x80000000u | physical);
}

static unsigned cpu_pc(const uint32_t *label)
{
    return CRC_CODE + 4 * (label - crc_image);
}

static bool dirty(unsigned op)
{
    return op == DIRTY_MISS || op == DIRTY_WB || op == ANNULLED;
}

static bool allocate(unsigned op)
{
    return op == CLEAN_MISS || op == DIRTY_MISS || op == CLEAN_WB || op == DIRTY_WB || op == ANNULLED;
}

static bool refill(unsigned op)
{
    return op == CLEAN_MISS || op == DIRTY_MISS;
}

static bool transfer(unsigned role)
{
    return role == PRIMARY || role == LOCAL_TAP || role == BUSY_TAP;
}

static unsigned tag(unsigned address)
{
    return ((address & ~0xfffu) >> 4) | TAG_VALID;
}

static void seed_line(unsigned address)
{
    volatile uint32_t *const backing = ram(address);
    data_cache_hit_writeback_invalidate(cached(address), 16);
    backing[-1] = backing[4] = GUARD;
    for (unsigned i = 0; i < 4; ++i)
        backing[i] = old_words[i];
    ram(address + 0x40)[0] = ram(address + 0x840)[0] = PRIME;
    ram(address + 0x80)[0] = CONTROL;
    ram(address + 0x80)[1] = ~CONTROL;
}

static unsigned rsp_break(const struct row *r)
{
    return r->tap ? r->tap + 8 : RSP_STOP_SLOT;
}

static void stage_rsp(const struct row *r, unsigned offer)
{
    volatile uint32_t *const slot = imem + offer / 4;
    imem[PCR_RSP_START / 4 + (accu_short_packet_rsp_length - accu_short_packet_rsp)] =
        0x34030000u | (r->role == OFFER ? SP_WSTATUS_SET_INTR : 7);
    slot[0] = r->role == OFFER ? 0x40832000u : transfer(r->role) ? *accu_short_packet_rsp_offer : 0;
    for (unsigned i = 1; i <= RSP_STOP_SLOT + 1; ++i)
        slot[i] = 0;
    if (r->tap) {
        const unsigned local = PCR_LOCAL + 4 * (r->half == SECOND);
        slot[r->tap] = r->role == LOCAL_TAP ? 0x8c040000u | local : 0x40043000u; /* LW or MFC0 DMA_BUSY. */
        slot[r->tap + 1] = 0xac040000u | PCR_RSP_POLL_COUNT;
    }
    const unsigned end = rsp_break(r);
    for (unsigned i = 0; i < 4; ++i)
        slot[end - 6 + i] = 0x8c000000u | ((i + 1) << 16) | (PCR_RSP_SAVED + 4 * i);
    slot[end] = 0x0000000du;
    dmem[(PCR_RSP_SAVED + 16) / 4] = r->source;
    dmem[PCR_RSP_POLL_COUNT / 4] = GUARD;
    for (int i = -1; i <= 2; ++i)
        dmem[PCR_LOCAL / 4 + i] = GUARD;
    *pc = PCR_RSP_START;
    sp[4] = SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_SET_INTR_BREAK |
            SP_WSTATUS_CLEAR_SSTEP;
}

static bool triplet(const uint32_t t[3], unsigned *half)
{
    *half = t[1] - t[0] - 1;
    return *half <= 1 && t[2] - t[0] == 4;
}

static unsigned check_phase(struct row *r, const struct packet *p)
{
    const struct crc_trace *const t = &r->trace;
    unsigned release, open, close;
    if (!triplet(t->release, &release) || !triplet(t->open, &open) || !triplet(t->close, &close))
        return BAD_PHASE;
    r->open_clocks = 2 * (t->open[0] - t->release[0]) + open - release;
    r->cpu_clocks = 2 * (t->close[0] - t->open[0]) + close - open;
    if (2 * ((t->release[0] - p->origin) % 3) + release != r->phase ||
        r->open_clocks != r->delay + 15 || r->cpu_clocks < 13 || r->cpu_clocks > 256 ||
        t->edge[1] - t->edge[0] > 112 || t->release[0] - t->edge[1] < 512 ||
        t->release[0] - t->edge[1] > 576 || t->release[0] - t->prime[0][0] < 105 ||
        t->release[0] - t->prime[0][0] > 160 || t->release[0] - t->prime[1][0] < 61 ||
        t->release[0] - t->prime[1][0] > 116 || t->irq[1] - t->edge[1] > 1024 ||
        (t->ri & (BANK | RI_ON)) != (BANK | RI_ON) ||
        (((r->before_ri ^ t->ri) | (r->after_ri ^ t->ri)) & ~BANK) ||
        t->irq[1] - t->irq[0] > 768)
        return BAD_PHASE;
    return 0;
}

static void values(const struct row *r, uint32_t expected[4])
{
    memcpy(expected, old_words, sizeof old_words);
    if (r->op == DIRTY_WB || r->op == DIRTY_MISS) {
        expected[0] = CRC_NEW_WORD;
        expected[3] = CRC_NEW_TAIL;
    } else if (r->op == POSTED) {
        expected[r->half == SECOND ? 3 : 0] = CRC_NEW_WORD;
    }
}

static unsigned check(struct row *r, const struct packet *p)
{
    const struct crc_trace *const t = &r->trace;
    unsigned flags = check_phase(r, p);
    uint32_t expected[4];
    values(r, expected);
    const bool dma = transfer(r->role), control = r->half == DISJOINT;
    const unsigned first = 2 * (r->half == SECOND), lane = r->half == SECOND;
    const uint32_t old = control ? CONTROL : old_words[first + lane];
    const uint32_t new = control ? CONTROL : expected[first + lane];
    const uint32_t other = control ? ~CONTROL : old_words[first + 1 - lane];
    if ((r->status & 0xf) != 3 || r->pc != p->offer + 4 * (rsp_break(r) + 1) ||
        !(r->pending & MI_SP) || (r->ack & MI_SP) ||
        (dma && (r->mem != PCR_LOCAL + 8 || r->dram != r->source + 8)))
        flags |= BAD_SP;
    if (r->qword[1 - lane] != (dma ? other : GUARD) ||
        (dma ? r->qword[lane] != old && r->qword[lane] != new : r->qword[lane] != GUARD) ||
        (r->role == LOCAL_TAP ? r->tap_value != GUARD && r->tap_value != r->qword[lane] :
         r->role == BUSY_TAP ? r->tap_value > 1 : r->tap_value != GUARD))
        flags |= BAD_SP;
    if (allocate(r->op) &&
        ((t->before[1] & TAG_MASK) != tag(r->victim) ||
         (t->after[1] & TAG_MASK) != tag(refill(r->op) ? r->target : r->victim)))
        flags |= BAD_TAG;
    if (t->value != (refill(r->op) ? OLD0 : r->op == ROW_READ ? CONTROL : 0))
        flags |= BAD_CPU;
    if (r->guards || memcmp(r->backing, expected, sizeof expected) || t->prep_backing ||
        t->prime[0][2] != PRIME || t->prime[1][2] != PRIME || t->fence[0] || t->fence[1] || t->fence[2])
        flags |= BAD_BACKING;
    return flags;
}

static bool visit(struct row *r, const struct packet *p)
{
    if ((sp[4] & 15) != 1 || (*mi_interrupt & MI_SP)) {
        r->flags = BAD_SETUP;
        return false;
    }
    r->target = SHORT_DEMAND;
    r->victim = r->place == CONFLICT ? SHORT_ALIAS : SHORT_DEMAND ^ 0x200000u;
    r->source = r->victim + (r->half == DISJOINT ? 0x80 : 8 * r->half);
    seed_line(r->victim);
    seed_line(r->target);
    stage_rsp(r, p->offer);
    r->before_ri = ri[0];
    const unsigned base = r->swap ? r->target : r->victim;
    const unsigned last = r->swap ? r->victim : r->target;
    const unsigned address = refill(r->op) ? r->target :
        r->op == ROW_READ ? (r->half == SECOND ? r->target : r->victim) + 0x80 :
        r->victim + (r->op == POSTED && r->half == SECOND ? 12 : 0);
    const bool uncached = r->op == ROW_READ || r->op == POSTED;
    LIVE.cpu = (struct crc_live){
        .address = (uintptr_t)(uncached ? (void *)ram(address) : cached(address)),
        .target = (uintptr_t)cached(r->target), .seed = (uintptr_t)cached(r->victim),
        .prep = (allocate(r->op) ? CRC_PREP_D : 0) | (dirty(r->op) ? CRC_PREP_DIRTY : 0),
        .delay = r->delay, .origin = p->origin, .phase = (r->phase + 2) % 6,
        .prime = {(uintptr_t)ram(base + 0x840), (uintptr_t)ram(last + 0x840),
                  (uintptr_t)ram(base + 0x40), (uintptr_t)ram(last + 0x40)},
    };
    static const uint32_t ops[] = {0, 0x8ee30000u, 0x8ee30000u, 0xbef90000u, 0xbef90000u,
                                   0xaee60000u, 0, 0x8ee30000u};
    accu_install_code((void *)(uintptr_t)p->operation, &ops[r->op], 4);
    dma_barrier();

    /* CRC1 warms the complete worker before preparing the private tag.
       The two priming loads touch disjoint words. The mirrored copy
       omits CRC1's uncached backing witness before the timed aperture.
       Only the selected CPU operation and SP offer touch the payload
       before the closing Count/Cause path (VR4300 UM §§5.4.8, 6.3.3). */
    const unsigned error = ((unsigned (*)(struct crc_live *))(uintptr_t)CRC_CODE)(&LIVE.cpu);
    r->trace = LIVE.cpu.trace;
    if (error) {
        r->flags = BAD_SETUP;
        return false;
    }

    const uint32_t start = TICKS_READ();
    while ((sp[4] & 0x0d) != 1 && TICKS_READ() - start < 1000) {}
    r->status = sp[4];
    r->pc = *pc;
    r->mem = sp[0];
    r->dram = sp[1];
    r->pending = *mi_interrupt;
    r->tap_value = dmem[PCR_RSP_POLL_COUNT / 4];
    r->qword[0] = dmem[PCR_LOCAL / 4];
    r->qword[1] = dmem[PCR_LOCAL / 4 + 1];
    sp[4] = SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_BROKE;
    dma_barrier();
    r->ack = *mi_interrupt;
    r->after_ri = ri[0];
    memcpy(r->backing, LIVE.backing, sizeof r->backing);
    r->guards = (ram(r->victim)[-1] != GUARD) + (ram(r->victim)[4] != GUARD) +
                (ram(r->target)[-1] != GUARD) + (ram(r->target)[4] != GUARD) +
                (ram(r->victim + 0x80)[0] != CONTROL) + (ram(r->victim + 0x80)[1] != (uint32_t)~CONTROL) +
                (dmem[PCR_LOCAL / 4 - 1] != GUARD) + (dmem[PCR_LOCAL / 4 + 2] != GUARD);
    for (unsigned i = 0; i < 4; ++i)
        r->guards += ram(r->target)[i] != old_words[i];
    r->flags = check(r, p);
    /* Release the annulled cache line only after its old backing has
       been observed. Each following visit seeds its own backing. */
    data_cache_hit_writeback_invalidate(cached(r->victim), 16);
    return (r->status & 0x0d) == 1;
}

static unsigned grade(struct row *r)
{
    static const uint8_t fixed_clocks[] = {
        [IDLE] = 13, [CLEAN_WB] = 17, [DIRTY_WB] = 23, [POSTED] = 13, [ANNULLED] = 13,
    };
    const unsigned age = r->open_clocks, lane = r->half == SECOND;
    const bool conflict = r->place == CONFLICT;
    unsigned want = r->op == ROW_READ ? 45 : fixed_clocks[r->op];
    if (r->op == ROW_READ) {
        const bool displaced = (r->half == FIRST) != (r->swap != 0);
        if (conflict && displaced)
            want += r->phase == 0 ? 8 : 7;
    } else if (refill(r->op)) {
        /* The three issue residues account for the quiet fill.
           The two late cuts have their own matched SP-on timings. */
        want = 46 + ((age + r->phase) % 3 == 0);
        if (transfer(r->role) && r->half != DISJOINT) {
            if (age == 105)
                want = conflict ? 72 : 57;
            else if (age == 127 && conflict)
                want += 7;
        }
    }
    if (r->cpu_clocks != want)
        r->flags |= BAD_TIME;

    if (r->role == OFFER) {
        const unsigned half = r->trace.release[1] - r->trace.release[0] - 1;
        const unsigned lo = 2 * (r->trace.irq[0] - r->trace.release[0]) - half - 10;
        const unsigned hi = 2 * (r->trace.irq[1] - r->trace.release[0]) - half - 10;
        if (lo < 90 || hi > 134 || hi - lo > 20)
            r->flags |= BAD_WITNESS;
    }
    if (transfer(r->role) && r->half != DISJOINT) {
        const unsigned first_old = r->op == DIRTY_MISS ? (r->phase == 0 ? 59 : 58) :
                                   r->op == DIRTY_WB ? 88 : r->op == POSTED ? (r->phase == 0 ? 99 : 98) : 0;
        const uint32_t expected = age < first_old ?
            (r->op == POSTED || !lane ? CRC_NEW_WORD : CRC_NEW_TAIL) :
            old_words[lane ? 3 : 0];
        if (r->qword[lane] != expected)
            r->flags |= BAD_WITNESS;
        if (r->role == BUSY_TAP && r->tap_value != (r->tap < (conflict ? 24u : 18u)))
            r->flags |= BAD_WITNESS;
        if (r->role == LOCAL_TAP) {
            const bool visible = r->op == IDLE ? r->tap >= (conflict ? 22u : 18u) :
                                 r->tap == 22 && (age == 60 || (age == 54 && !conflict));
            if (r->tap_value != (visible ? expected : GUARD))
                r->flags |= BAD_WITNESS;
        }
    }
    return r->flags;
}

static unsigned plans(struct plan *schedule, bool full)
{
    /* These are CPU issue ages from HALT clear, expressed as the
       delay passed to CRC1. Keep the calibrated endpoints and
       tighten only the three visibility transitions. */
    static const uint8_t miss_delays[] = {5, 35, 37, 39, 40, 41, 42, 43, 44, 45, 47, 90, 112};
    static const uint8_t wb_delays[] = {5, 67, 69, 70, 71, 72, 73, 74, 75, 76, 77, 79, 112};
    static const uint8_t sw_delays[] = {5, 77, 79, 81, 82, 83, 84, 85, 87, 89, 90, 112};
    static const struct {
        uint8_t writer, count;
        const uint8_t *delays;
    } sweep[] = {
        {DIRTY_MISS, sizeof miss_delays, miss_delays}, {DIRTY_WB, sizeof wb_delays, wb_delays},
        {POSTED, sizeof sw_delays, sw_delays},
    };
    static const uint8_t slots[] = {12, 16, 18, 20, 22, 24};
    static const uint8_t busy_slots[] = {4, 10, 18, 24};
    static const uint8_t active_delays[] = {39, 42, 45};
    unsigned n = 0;
    for (unsigned place = 0; place < PLACEMENTS; ++place) {
        for (unsigned phase = 0; phase <= 2; phase += 2) {
            for (unsigned swap = 0; swap <= 1; ++swap)
                for (unsigned half = FIRST; half <= SECOND; ++half)
                    schedule[n++] = (struct plan){ROW_READ, PARKED, place, half, 90, phase, 0, swap};
            for (unsigned half = FIRST; half <= SECOND; ++half) {
                schedule[n++] = (struct plan){IDLE, OFFER, place, half, FIRST_DELAY, phase, 0, 0};
                for (unsigned i = 0; i < sizeof sweep / sizeof *sweep; ++i) {
                    for (unsigned j = 0; j < sweep[i].count; ++j) {
                        const unsigned delay = sweep[i].delays[j];
                        if (full || j == 0 || j + 1 == sweep[i].count)
                            schedule[n++] = (struct plan){sweep[i].writer, PRIMARY, place, half, delay, phase, 0, 0};
                        if (full && sweep[i].writer == DIRTY_MISS) {
                            if (half == FIRST) {
                                schedule[n++] = (struct plan){DIRTY_MISS, PARKED, place, half, delay, phase, 0, 0};
                                schedule[n++] = (struct plan){CLEAN_MISS, PARKED, place, half, delay, phase, 0, 0};
                            }
                            schedule[n++] = (struct plan){CLEAN_MISS, PRIMARY, place, half, delay, phase, 0, 0};
                        }
                    }
                }
                schedule[n++] = (struct plan){CLEAN_WB, PRIMARY, place, half, 66, phase, 0, 0};
                schedule[n++] = (struct plan){ANNULLED, PRIMARY, place, half, 66, phase, 0, 0};
                if (full) {
                    for (unsigned j = 0; j < sizeof slots; ++j)
                        schedule[n++] = (struct plan){IDLE, LOCAL_TAP, place, half, FIRST_DELAY, phase, slots[j], 0};
                    for (unsigned j = 0; j < sizeof busy_slots; ++j)
                        schedule[n++] = (struct plan){IDLE, BUSY_TAP, place, half, FIRST_DELAY, phase, busy_slots[j], 0};
                    for (unsigned j = 0; j < sizeof active_delays; ++j) {
                        schedule[n++] = (struct plan){DIRTY_MISS, LOCAL_TAP, place, half, active_delays[j], phase, 16, 0};
                        schedule[n++] = (struct plan){DIRTY_MISS, LOCAL_TAP, place, half, active_delays[j], phase, 22, 0};
                    }
                } else {
                    const unsigned first_old = phase == 0 ? 44 : 43;
                    schedule[n++] = (struct plan){DIRTY_MISS, PRIMARY, place, half, first_old - 1, phase, 0, 0};
                    schedule[n++] = (struct plan){DIRTY_MISS, PRIMARY, place, half, first_old, phase, 0, 0};
                    schedule[n++] = (struct plan){CLEAN_MISS, PRIMARY, place, half, 45, phase, 0, 0};
                    schedule[n++] = (struct plan){DIRTY_MISS, PRIMARY, place, half, 45, phase, 0, 0};
                    schedule[n++] = (struct plan){DIRTY_MISS, LOCAL_TAP, place, half, 45, phase, 16, 0};
                    schedule[n++] = (struct plan){DIRTY_MISS, LOCAL_TAP, place, half, 45, phase, 22, 0};
                }
            }
            schedule[n++] = (struct plan){DIRTY_MISS, PRIMARY, place, DISJOINT, 66, phase, 0, 0};
            schedule[n++] = (struct plan){IDLE, PRIMARY, place, DISJOINT, FIRST_DELAY, phase, 0, 0};
        }
    }
    return n;
}

static void capture(struct accu_result *result)
{
    struct packet *const p = &PACKET;
    p->elapsed = TICKS_READ() - p->elapsed;
    accu_probe_capture(ID, p, offsetof(struct packet, rows) + p->count * sizeof *p->rows);
}

static void victim_halves(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    struct packet *const p = &PACKET;
    memset(p, 0, offsetof(struct packet, rows));
    p->elapsed = TICKS_READ();
    p->magic = MAGIC;
    p->version = 1;
    p->profile = accu_test_argument();
    p->stride = sizeof *p->rows;
    p->code = CRC_CODE;
    p->release = cpu_pc(crc_release);
    p->operation = cpu_pc(crc_operation);
    p->close = cpu_pc(crc_close);
    p->rsp_entry = PCR_RSP_START;
    p->offer = PCR_RSP_START + 4 * (accu_short_packet_rsp_offer - accu_short_packet_rsp);
    p->break_pc = p->offer + 4 * RSP_STOP_SLOT;
    p->live = (uintptr_t)&LIVE;
    accu_after_cleanup(capture);
    if (!accu_guard_rcp_origin(&p->origin) || accu_refresh_devices_busy() ||
        (crc_capture_backing_end - crc_image) * 4 > CRC_CODE_BYTES) {
        p->flags = BAD_SETUP;
        goto done;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    if (!accu_probe_quiet_ntsc_video()) {
        p->flags = BAD_SETUP;
        goto done;
    }
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    *mask = 0x556;
    p->beam = vi[4];
    p->vi_control = vi[0];
    p->vi_h = vi[9];
    p->vi_v = vi[10];
    p->ri = ri[0];
    if ((p->vi_control & 3) || p->vi_h || p->vi_v != 0x03ff0000u || !(p->ri & RI_ON)) {
        p->flags = BAD_SETUP;
        goto done;
    }
    accu_install_code((void *)(uintptr_t)CRC_CODE, crc_image, 4 * (crc_capture_backing_end - crc_image));
    accu_install_code((void *)(uintptr_t)cpu_pc(crc_prep_read), crc_no_backing, 4);
    const uint32_t capture_branch = 0x10000000u | (crc_capture_backing - crc_finish - 1); /* B */
    accu_install_code((void *)(uintptr_t)cpu_pc(crc_finish), &capture_branch, 4);
    for (unsigned i = 0; i < accu_short_packet_rsp_offer - accu_short_packet_rsp; ++i)
        imem[PCR_RSP_START / 4 + i] = accu_short_packet_rsp[i];
    dma_barrier();

    struct plan schedule[MAX_ROWS];
    const unsigned n = plans(schedule, p->profile == 1 || p->profile == 2);
    p->expected = n;
    for (unsigned i = 0; i < n; ++i) {
        const struct plan *const q = &schedule[p->profile == 2 ? n - 1 - i : i];
        struct row *const r = &p->rows[p->count++];
        *r = (struct row){.op = q->op, .role = q->role, .place = q->place, .half = q->half,
                          .delay = q->delay, .phase = q->phase, .tap = q->tap, .swap = q->swap};
        const bool settled = visit(r, p);
        p->flags |= r->flags;
        if (!settled)
            break;
    }
done:
    if (!p->flags && p->count != p->expected)
        p->flags |= BAD_SETUP;
    if (!p->flags)
        for (unsigned i = 0; i < p->count; ++i)
            p->flags |= grade(&p->rows[i]);
    accu_exact_scored(result, p->flags, BAD_TIME);
}

ACCU_TEST_TABLE(accu_sp_victim_halves_tests) = {
    ACCU_EXPANSION_TEST(ID, "rdram.dirty-victim-half-publication (CPU clocks)", victim_halves,
                       .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI | ACCU_TEST_IDLE_AI_ENTRY |
                                ACCU_TEST_RCP_PHASE_ENTRY, .meta = &accu_meta_reciprocal_scope),
    {0},
};
