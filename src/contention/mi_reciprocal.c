#include "mi_reciprocal_layout.h"

#include "probe_capture.h"
#include "probe_devices.h"
#include "rdp/rdp_test.h"
#include "scratch_code.h"
#include "test_policy.h"

#include <rdk.h>
#include <string.h>

enum { ID = 2677, MAGIC = 0x4d525031 }; /* MRP1 */
enum peer { SP, PI, DP, PEERS };
enum target { SHAM, VERSION, PENDING, MASK, SAME_PORT, OTHER_PORT, TARGETS };
enum {
    MI_SP = 1, MI_PI = 16, RI_BANK = 0x10000, RI_ENABLE = 0x20000,
    PI_DRAM = 0, PI_CART, PI_READ_LEN, PI_WRITE_LEN, PI_STATUS_REG, PI_DOMAIN,
    PI_DMA_BUSY = 1, PI_BUSY = 3, PI_IRQ = 8, PI_ERROR = 4, PI_RESET = 1, PI_ACK = 2,
    SP_STATUS_REG = 4, SP_BUSY = 6, SP_ENTRY = 0x700, SP_DEST = 0x100,
    DP_WIDTH = 64, DP_HEIGHT = 24, DP_DRAIN = DPC_BUSY | 0x38,
    SP_BYTES = 2048, PI_BYTES = 512, DP_BYTES = 2 * DP_WIDTH * DP_HEIGHT,
    DATA_OFFSET = 0x1010, GUARD_BYTES = 16, ROWS = 2 * 2 * PEERS * TARGETS,
    CART_SOURCE = 0x10101000, /* Linked overlay bundle at ROM byte 0x101000. */
    BAD_SETUP = 1, BAD_IRQ = 2, BAD_DATA = 4, BAD_VALUE = 8, BAD_SAMPLES = 16,
    BAD_PHASE = 32,
};
#define SENTINEL UINT32_C(0xdb4fa593)
#define PIXELS UINT32_C(0x39713971)
#define CODE ACCU_SCRATCH(cache_pressure_code)
#define LIVE (*(struct live *)ACCU_SCRATCH(semantic_data))
#define PACKET (*(struct packet *)ACCU_SCRATCH(probe_packet))

struct sample { uint32_t open, close, value, cause_open, cause_close, cause; };
struct live {
    uint32_t target, offer, value, start_rsp, phase, count, parked;
    uint32_t edge_lo, edge_hi, ri, offer_lo, offer_hi, last_clear, first_set, cause, reserved;
    struct sample samples[MRP_PROBES];
};
struct row {
    uint32_t peer, target, flags, ri_after, mi_before, mi_after, status, terminal;
    uint32_t ack_mi, ack_cause, errors, completion_lo, completion_hi;
    struct live live;
};
struct packet {
    uint32_t magic, version, profile, count, flags, stride, period, read_pc;
    uint32_t source, data, list, elapsed;
    uint32_t setup, ai_length, ai_status, si_status, ri, dp_entry;
    struct row rows[ROWS];
};

_Static_assert(sizeof(struct live) == MRP_LIVE_BYTES && sizeof(struct sample) == MRP_SAMPLE_BYTES &&
               offsetof(struct live, edge_lo) == MRP_EDGE_LO && offsetof(struct live, samples) == MRP_SAMPLE &&
               offsetof(struct live, cause) == MRP_CAUSE && offsetof(struct row, live) == 52 &&
               offsetof(struct packet, rows) == 72 && sizeof PACKET <= ACCU_probe_packet_BYTES,
               "MRP1 sampler and packet layouts");
_Static_assert(MRP_LIVE_BYTES < 0x1000 && !(MRP_LIVE_BYTES & 15) &&
               !(ACCU_semantic_data_OFFSET & 0x1fff) &&
               DATA_OFFSET + DP_BYTES + GUARD_BYTES <= ACCU_semantic_data_BYTES &&
               SP_DEST + SP_BYTES + GUARD_BYTES < 0xfc0,
               "Warmed D-cache lines and all DMA/guard ranges are disjoint");

extern const uint32_t accu_mrp_image[], accu_mrp_end[], accu_mrp_offer[], accu_mrp_read[];
extern const uint32_t accu_mrp_rsp[], accu_mrp_rsp_save[], accu_mrp_rsp_restore[], accu_mrp_rsp_end[];

static volatile uint32_t *const sp = (void *)0xa4040000u;
static volatile uint32_t *const sp_pc = (void *)0xa4080000u;
static volatile uint32_t *const dmem = (void *)0xa4000000u;
static volatile uint32_t *const imem = (void *)0xa4001000u;
static volatile uint32_t *const pi = (void *)0xa4600000u;
static volatile uint32_t *const mask = (void *)0xa430000cu;
static volatile const uint32_t *const ri_refresh = (void *)0xa4700010u;
static volatile const uint32_t *const ai = (void *)0xa4500000u;
static volatile const uint32_t *const si_status = (void *)0xa4800018u;

/* N64 Programming Manual §27.1 and PR/rcp.h define the PI domain
 * registers and RCP map. Keep the DMA timings fixed between visits. */
static const uint32_t domain[] = {0x40, 0x12, 7, 3};
static const uint32_t irq[] = {MI_SP, MI_PI, MI_DP};
/* End the short trains before the incumbent publishes completion, so the
 * tighter Cause-only tail can distinguish a delay from read placement. */
static const unsigned probes[] = {7, MRP_PROBES, 32};
static const unsigned bytes[] = {SP_BYTES, PI_BYTES, DP_BYTES};
static const uint32_t device_ports[] = {0xa4040010, 0xa4600010, 0xa410000c};
static const uint32_t offers[] = {0xa4040008, 0xa460000c, 0xa4100004};
static const uint32_t internal_ports[] = {0, 0xa4300004, 0xa4300008, 0xa430000c};
static const unsigned launch_phases[] = {128, 181};
static struct {
    uint32_t status, pi_dram, pi_cart, domain[4];
    bool rsp_saved, dp_offered;
    uint32_t reference[PI_BYTES / 4];
} saved;

static volatile uint32_t *backing(void)
{
    return UncachedAddr(ACCU_SCRATCH(semantic_data) + DATA_OFFSET);
}

static void status_write(uint32_t value)
{
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(value) : "memory");
}

static bool wait_clear(volatile uint32_t *port, uint32_t bits)
{
    const uint32_t start = TICKS_READ();
    do {
        if (!(*port & bits))
            return true;
    } while (TICKS_READ() - start < 50000);
    return false;
}

static void select_irq(uint32_t bit)
{
    unsigned command = 0x555;
    for (unsigned i = 0; i < 6; ++i)
        if (bit & (1u << i))
            command ^= 3u << (2 * i);
    *mask = command;
}

static void park_rsp(void)
{
    sp[SP_STATUS_REG] = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR |
                    SP_WSTATUS_CLEAR_INTR_BREAK | SP_WSTATUS_CLEAR_SSTEP;
}

static uint32_t rsp_pc(const uint32_t *entry)
{
    return SP_ENTRY + (uintptr_t)entry - (uintptr_t)accu_mrp_rsp;
}

static bool run_rsp_helper(const uint32_t *entry)
{
    park_rsp();
    *sp_pc = rsp_pc(entry);
    dma_barrier();
    sp[SP_STATUS_REG] = SP_WSTATUS_CLEAR_HALT;
    const uint32_t start = TICKS_READ();
    do {
        if (sp[SP_STATUS_REG] & SP_STATUS_BROKE)
            return true;
    } while (TICKS_READ() - start < 50000);
    return false;
}

static void restore(void)
{
    select_irq(0);
    park_rsp();
    if (saved.rsp_saved && wait_clear(sp + SP_BUSY, 1))
        run_rsp_helper(accu_mrp_rsp_restore);
    if (saved.dp_offered) {
        dpc[DPC_STATUS] = 0x25; /* Set flush, clear freeze and XBUS. */
        wait_clear(dpc + DPC_STATUS, DP_DRAIN);
    }
    if (!wait_clear(pi + PI_STATUS_REG, PI_BUSY))
        pi[PI_STATUS_REG] = PI_RESET;
    pi[PI_STATUS_REG] = PI_ACK;
    pi[PI_DRAM] = saved.pi_dram;
    pi[PI_CART] = saved.pi_cart;
    for (unsigned i = 0; i < sizeof domain / sizeof domain[0]; ++i)
        pi[PI_DOMAIN + i] = saved.domain[i];
    dma_barrier();
    accu_probe_restore_rdp_sp_video();
    status_write(saved.status);
}

static bool prepare(void)
{
    PACKET.setup = 1;
    if (!accu_probe_quiet_ntsc_video())
        return false;
    PACKET.setup = 2;
    PACKET.ai_length = ai[1];
    PACKET.ai_status = ai[3];
    PACKET.si_status = *si_status;
    PACKET.ri = *ri_refresh;
    if (PACKET.ai_length || (PACKET.ai_status & 0xc0000000u) ||
        (PACKET.si_status & 3) || !(PACKET.ri & RI_ENABLE))
        return false;
    PACKET.setup = 3;
    PACKET.dp_entry = accu_rdp_prepare_entry();
    if (PACKET.dp_entry != ACCU_RDP_ENTRY_SETTLED)
        return false;

    /* Check PI DMA against independent CPU cartridge reads of the same
       nonzero data, as in PBR1. All cartridge setup precedes cache warming. */
    PACKET.setup = 4;
    PACKET.source = CART_SOURCE;
    for (unsigned i = 0; i < sizeof domain / sizeof domain[0]; ++i)
        pi[PI_DOMAIN + i] = domain[i];
    volatile const uint32_t *const rom = (void *)(uintptr_t)(0xa0000000u | PACKET.source);
    uint32_t any = 0;
    for (unsigned i = 0; i < PI_BYTES / 4; ++i) {
        saved.reference[i] = rom[i];
        any |= saved.reference[i];
    }

    PACKET.setup = 5;
    for (unsigned i = 0; i < accu_mrp_rsp_end - accu_mrp_rsp; ++i)
        imem[SP_ENTRY / 4 + i] = accu_mrp_rsp[i];
    saved.rsp_saved = run_rsp_helper(accu_mrp_rsp_save);
    park_rsp();
    if (!any || !saved.rsp_saved || (pi[PI_STATUS_REG] & (PI_BUSY | PI_ERROR | PI_IRQ)))
        return false;
    PACKET.setup = 0;
    return true;
}

static uint32_t sp_pattern(unsigned word)
{
    return 0xf8396e7du ^ (word * 0x144e9e67u);
}

static unsigned command_bytes(void)
{
    /* Mapped RDP commands, a 64x24 RGBA16 fill and a FullSync. The
       color image is disjoint from the command list and is read back. */
    const uint32_t commands[] = {
        0xe7000000, 0, 0xff100000 | (DP_WIDTH - 1), PACKET.data,
        0xed000000, (DP_WIDTH * 4 << 12) | (DP_HEIGHT * 4),
        0xef300000, 0, 0xf7000000, PIXELS,
        0xf6000000 | ((DP_WIDTH - 1) * 4 << 12) | ((DP_HEIGHT - 1) * 4), 0,
        0xe9000000, 0,
    };
    uint32_t *const list = (void *)ACCU_SCRATCH(dcr_commands);
    memcpy(list, commands, sizeof commands);
    data_cache_hit_writeback(list, sizeof commands);
    return sizeof commands;
}

static uint32_t arm_device(enum peer peer, bool parked)
{
    volatile uint32_t *const data = backing();
    const unsigned words = bytes[peer] / 4;
    const int guard = GUARD_BYTES / 4;
    for (int i = -guard; i < (int)words + guard; ++i)
        data[i] = SENTINEL;

    if (peer == SP) {
        volatile uint32_t *const dest = dmem + SP_DEST / 4;
        for (unsigned i = 0; i < words; ++i)
            data[i] = sp_pattern(i);
        for (int i = -guard; i < (int)words + guard; ++i)
            dest[i] = SENTINEL;
        sp[0] = SP_DEST;
        sp[1] = PACKET.data;
        *sp_pc = SP_ENTRY;
        sp[SP_STATUS_REG] = SP_WSTATUS_SET_INTR_BREAK;
    } else if (peer == PI) {
        pi[PI_DRAM] = PACKET.data;
        pi[PI_CART] = PACKET.source;
    } else {
        const uint32_t end = PACKET.list + command_bytes();
        if (!parked)
            dpc[DPC_START] = PACKET.list;
        return end;
    }
    return bytes[peer] - 1;
}

static uint32_t read_port(enum peer peer, enum target target)
{
    if (target < SAME_PORT)
        return internal_ports[target];
    return device_ports[target == SAME_PORT ? peer : peer == PI ? SP : PI];
}

static void install(size_t size, bool parked, bool sham)
{
    uint32_t image[ACCU_cache_pressure_code_BYTES / 4];
    memcpy(image, accu_mrp_image, size);
    if (parked)
        image[accu_mrp_offer - accu_mrp_image] = 0;
    if (sham)
        image[accu_mrp_read - accu_mrp_image] = 0;
    accu_install_code(CODE, image, size);
}

static void check_output(struct row *r)
{
    const enum peer peer = r->peer;
    const unsigned words = bytes[peer] / 4;
    const int guard = GUARD_BYTES / 4;
    volatile const uint32_t *const data = peer == SP ? dmem + SP_DEST / 4 : backing();
    for (int i = -guard; i < (int)words + guard; ++i) {
        uint32_t expected = SENTINEL;
        if (!r->live.parked && i >= 0 && (unsigned)i < words)
            expected = peer == SP ? sp_pattern(i) : peer == PI ? saved.reference[i] : PIXELS;
        r->errors += data[i] != expected;
    }
    if (r->errors)
        r->flags |= BAD_DATA;
}

static void check_samples(struct row *r, uint32_t parked_value)
{
    const struct live *const l = &r->live;
    const uint32_t bit = irq[r->peer];
    uint32_t last_clear = l->offer_lo, last_open = l->offer_lo;
    bool seen = false;
    for (unsigned i = 0; i < l->count; ++i) {
        const struct sample *const s = &l->samples[i];
        const bool previously_seen = seen;
        if (s->open - last_open >= MRP_TIMEOUT || s->open == last_open ||
            s->close - s->open > MRP_TIMEOUT || s->cause_open - s->close > 8 ||
            s->cause_close - s->cause_open > 8)
            r->flags |= BAD_SAMPLES;
        last_open = s->open;
        if (s->cause & MRP_IP2) {
            if (!seen) {
                r->completion_lo = last_clear - l->offer_hi;
                r->completion_hi = s->cause_close - l->offer_lo;
            }
            seen = true;
        } else {
            if (seen)
                r->flags |= BAD_IRQ;
            last_clear = s->cause_open;
        }

        const uint32_t value = s->value;
        bool valid;
        switch (r->target) {
        case SHAM: valid = !value; break;
        case VERSION: valid = value == 0x02020102; break;
        case PENDING:
            valid = !(value & ~0x3fu) && !((value ^ r->mi_before) & ~bit) &&
                    (!l->parked || !(value & bit)) && (!previously_seen || (value & bit));
            break;
        case MASK: valid = value == bit; break;
        case OTHER_PORT: valid = value == parked_value; break;
        default:
            if (l->parked)
                valid = value == parked_value;
            else if (r->peer == SP)
                valid = ((value ^ parked_value) & ~(SP_STATUS_HALTED | SP_STATUS_BROKE |
                                                   SP_STATUS_DMA_BUSY)) == 0;
            else if (r->peer == PI)
                /* All 96 openings precede the 512-byte DMA's terminal page. */
                valid = value == PI_DMA_BUSY;
            else
                valid = !(value & ~0x7f8u);
        }
        if (!valid)
            r->flags |= BAD_VALUE;
    }

    if (!seen && (l->cause & MRP_IP2)) {
        r->completion_lo = l->last_clear - l->offer_hi;
        r->completion_hi = l->first_set - l->offer_lo;
    }
    if (l->parked ? seen : (!(l->cause & MRP_IP2) || r->completion_hi > MRP_TIMEOUT ||
                            r->completion_lo > r->completion_hi))
        r->flags |= BAD_IRQ;
}

static void finish(struct row *r)
{
    const uint32_t bit = irq[r->peer];
    const bool launched = !r->live.parked;
    r->ri_after = *ri_refresh;
    r->mi_after = *mi_interrupt;
    if ((r->mi_after & bit) != (launched ? bit : 0) ||
        !(r->ri_after & RI_ENABLE))
        r->flags |= BAD_IRQ;

    if (r->peer == SP) {
        r->status = sp[SP_STATUS_REG];
        r->terminal = sp[1];
        if (!wait_clear(sp + SP_BUSY, 1)) {
            r->flags |= BAD_DATA;
            return;
        }
        if (launched && ((r->status & 15) != (SP_STATUS_HALTED | SP_STATUS_BROKE) ||
                         r->terminal != PACKET.data + SP_BYTES))
            r->flags |= BAD_DATA;
        park_rsp();
    } else if (r->peer == PI) {
        r->status = pi[PI_STATUS_REG];
        r->terminal = pi[PI_DRAM];
        if (r->status != (launched ? PI_IRQ : 0) ||
            (launched && r->terminal != PACKET.data + PI_BYTES))
            r->flags |= BAD_DATA;
        if (!wait_clear(pi + PI_STATUS_REG, PI_BUSY))
            pi[PI_STATUS_REG] = PI_RESET;
        pi[PI_STATUS_REG] = PI_ACK;
    } else {
        r->status = dpc[DPC_STATUS];
        r->terminal = dpc[DPC_CURRENT];
        if (launched && (r->terminal != r->live.value || !wait_clear(dpc + DPC_STATUS, DP_DRAIN)))
            r->flags |= BAD_DATA;
        else
            saved.dp_offered = false;
        *mi_mode = 0x800;
    }
    dma_barrier();
    r->ack_mi = *mi_interrupt;
    r->ack_cause = C0_CAUSE();
    if ((r->ack_mi & bit) || (r->ack_cause & MRP_IP2))
        r->flags |= BAD_IRQ;
    check_output(r);
}

static void visit(struct row *r, size_t code_bytes, unsigned phase, bool parked)
{
    const enum peer peer = r->peer;
    select_irq(irq[peer]);
    r->mi_before = *mi_interrupt;
    if (*mask != irq[peer] || (r->mi_before & irq[peer]) || (C0_CAUSE() & MRP_IP2)) {
        r->flags |= BAD_SETUP;
        return;
    }

    install(code_bytes, parked, r->target == SHAM);
    const uint32_t value = arm_device(peer, parked);
    const uint32_t address = read_port(peer, r->target);
    const uint32_t parked_value = r->target >= SAME_PORT ? *(volatile uint32_t *)(uintptr_t)address : 0;
    saved.dp_offered = peer == DP && !parked;
    LIVE = (struct live){.target = address, .offer = offers[peer], .value = value,
        .start_rsp = peer == SP && !parked ? SP_WSTATUS_CLEAR_HALT : 0,
        .phase = phase, .count = probes[peer], .parked = parked};
    dma_barrier();
    ((void (*)(struct live *, void *))(uintptr_t)CODE)(&LIVE, CODE);

    r->live = LIVE;
    if ((r->live.ri & (RI_BANK | RI_ENABLE)) != (RI_BANK | RI_ENABLE))
        r->flags |= BAD_SETUP;
    else {
        const struct live *const l = &r->live;
        if (l->edge_hi - l->edge_lo > 64 || l->offer_lo - l->edge_hi - phase > 8 ||
            l->offer_hi - l->offer_lo > 8)
            r->flags |= BAD_PHASE;
        check_samples(r, parked_value);
    }
    finish(r);
}

static bool matched_phase(const struct live *a, const struct live *b)
{
    /* Bound each offer relative to the sampled transition. Check the
       entire RI configuration as well as the overlapping launch age. */
    return a->ri == b->ri && a->offer_lo - a->edge_hi <= b->offer_hi - b->edge_lo &&
           b->offer_lo - b->edge_hi <= a->offer_hi - a->edge_lo;
}

static unsigned grade_phase(struct accu_result *result, const struct row *rows)
{
    static const int quiet_completion[PEERS][2] = {{224, 304}, {4480, 4640}, {880, 1024}};
    const struct row *arms[PEERS][TARGETS][2];
    for (unsigned i = 0; i < PEERS * TARGETS * 2; ++i)
        arms[rows[i].peer][rows[i].target][rows[i].live.parked] = &rows[i];

    for (unsigned peer = 0; peer < PEERS; ++peer) {
        const struct row *const control = arms[peer][SHAM][0];
        const struct live *const sham = &control->live;
        accu_timing_overlaps(control->completion_lo, control->completion_hi,
                             quiet_completion[peer][0], quiet_completion[peer][1]);
        for (unsigned target = 0; target < TARGETS; ++target) {
            const struct row *const incumbent = arms[peer][target][0];
            const struct live *const active = &incumbent->live;
            const struct live *const parked = &arms[peer][target][1]->live;
            if (!matched_phase(active, sham) || !matched_phase(active, parked))
                return BAD_PHASE;

            if (target != SHAM) {
                /* Subtract opposite endpoints to account for both launch
                   and completion apertures. External status reads delay
                   this mapped fill even at the disjoint PI port. */
                const int lower = (int32_t)incumbent->completion_lo - (int32_t)control->completion_hi;
                const int upper = (int32_t)incumbent->completion_hi - (int32_t)control->completion_lo;
                const bool external_rdp = peer == DP && target >= SAME_PORT;
                accu_timing_overlaps(lower, upper, external_rdp ? 10 : -16, external_rdp ? 40 : 16);
            }
            for (unsigned i = 0; i < active->count; ++i) {
                const struct sample *const s = &active->samples[i], *const p = &parked->samples[i];
                const int age = (int32_t)(s->open - active->offer_lo);
                const int parked_age = (int32_t)(p->open - parked->offer_lo);
                const int sham_age = (int32_t)(sham->samples[i].open - sham->offer_lo);
                const int deadline = MRP_FIRST + i * MRP_PERIOD;
                const int read = (int32_t)(s->close - s->open);
                const int parked_read = (int32_t)(p->close - p->open);
                /* The polling branch and stamp move the actual opening
                   several clocks past the deadline. Grade every opening. */
                accu_timing_check(result, age - deadline, 0, 8);
                accu_timing_check(result, parked_age - deadline, 0, 8);
                accu_timing_check(result, age - sham_age, -4, 4);
                accu_timing_check(result, age - parked_age, -4, 4);

                if (target == SHAM) {
                    /* NOP and OR between Count reads span three CPU clocks. */
                    accu_timing_check(result, read, 1, 2);
                    accu_timing_check(result, parked_read, 1, 2);
                } else if (target < SAME_PORT) {
                    /* The fast MI return and slow external status return
                       have disjoint bands across the sampled clock phases. */
                    accu_timing_check(result, read, 6, 10);
                    accu_timing_check(result, parked_read, 6, 10);
                    accu_timing_check(result, read - parked_read, -2, 2);
                } else {
                    accu_timing_check(result, read, 11, 20);
                    accu_timing_check(result, parked_read, 11, 20);
                }
            }
        }
    }
    return 0;
}

static void capture(struct accu_result *result)
{
    (void)result;
    PACKET.elapsed = TICKS_READ() - PACKET.elapsed;
    accu_probe_capture(ID, &PACKET, offsetof(struct packet, rows) + PACKET.count * sizeof(struct row));
}

static void test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    const size_t code_bytes = (accu_mrp_end - accu_mrp_image) * sizeof *accu_mrp_image;
    const unsigned profile = accu_test_argument();
    memset(&PACKET, 0, offsetof(struct packet, rows));
    PACKET.magic = MAGIC;
    PACKET.version = 1;
    PACKET.profile = profile;
    PACKET.stride = sizeof(struct row);
    PACKET.period = MRP_PERIOD;
    PACKET.elapsed = TICKS_READ();
    PACKET.data = PhysicalAddr(backing());
    PACKET.list = PhysicalAddr(ACCU_SCRATCH(dcr_commands));
    PACKET.read_pc = (uintptr_t)CODE + (uintptr_t)accu_mrp_read - (uintptr_t)accu_mrp_image;
    accu_after_cleanup(capture);
    if (!code_bytes || code_bytes > ACCU_cache_pressure_code_BYTES || (code_bytes & 31) ||
        (pi[PI_STATUS_REG] & (PI_BUSY | PI_IRQ | PI_ERROR)) || (*mi_interrupt & MI_PI)) {
        PACKET.flags = BAD_SETUP;
        accu_exact(result, PACKET.flags, 0);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;

    saved.status = C0_STATUS();
    status_write(saved.status & ~0xff01u); /* Preserve held Cause.IP2 without CPU service. */
    saved.pi_dram = pi[PI_DRAM];
    saved.pi_cart = pi[PI_CART];
    saved.rsp_saved = false;
    saved.dp_offered = false;
    for (unsigned i = 0; i < sizeof domain / sizeof domain[0]; ++i)
        saved.domain[i] = pi[PI_DOMAIN + i];
    accu_on_cleanup(restore);
    data_cache_hit_writeback_invalidate((void *)(ACCU_SCRATCH(semantic_data) + 0x1000), 0x1000);

    if (!prepare()) {
        PACKET.flags = BAD_SETUP;
    } else {
        const unsigned cells = PEERS * TARGETS * 2;
        for (unsigned i = 0; i < 2 * cells; ++i) {
            const bool reverse = profile == 2;
            const unsigned cell = reverse ? cells - 1 - i % cells : i % cells;
            const unsigned phase = launch_phases[reverse ? 1 - i / cells : i / cells];
            struct row *const r = &PACKET.rows[PACKET.count++];
            *r = (struct row){.peer = cell / (TARGETS * 2), .target = cell / 2 % TARGETS};
            visit(r, code_bytes, phase, !(cell & 1));
            PACKET.flags |= r->flags;
            if (r->flags & (BAD_SETUP | BAD_IRQ | BAD_DATA))
                break;
        }
    }
    accu_exact(result, PACKET.flags, 0);
    if (!PACKET.flags) {
        for (unsigned i = 0; i < PACKET.count; i += PEERS * TARGETS * 2)
            PACKET.flags |= grade_phase(result, &PACKET.rows[i]);
        if (PACKET.flags)
            accu_exact(result, PACKET.flags, 0);
    }
}

static const struct accu_parameter_range profiles[] = {{1, 2, 1, "Two launch phases, forward or reverse"}};
static const struct accu_parameters parameters = {.ranges = profiles, .range_count = 1};
const struct accu_test_meta accu_meta_2677 = {.parameters = &parameters};

ACCU_TEST_TABLE(accu_mi_reciprocal_tests) = {
    {ID, "bus.mi-reciprocal (Count)", test, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI,
     .meta = &accu_meta_2677},
    {0},
};
