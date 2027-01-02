#include "count_phase.h"
#include "fault.h"
#include "probe_capture.h"
#include "rdp/rdp_test.h"
#include "rdram_fixtures.h"
#include "scratch_code.h"
#include "status_irq_recognition_layout.h"
#include "test_policy.h"

#include <rdk.h>
#include <string.h>

enum {
    ID = 4200, MAGIC = 0x53495231, /* SIR1 */
    IRQ_IP0 = 0x0100, IRQ_IP1 = 0x0200, IRQ_IP2 = 0x0400, IRQ_IP7 = 0x8000,
    SOFT_IP = IRQ_IP0 | IRQ_IP1, TEST_IP = SOFT_IP | IRQ_IP2 | IRQ_IP7,
    STATUS_IE = 1, STATUS_EXL = 2, STATUS_IM_IE = 0xff01, STATUS_REJECT = 0x0040001e,
    FRAME = 0xb000007c, CAUSE_BD = 0x80000000u,
    MI_SP_BIT = 1, SP_BUSY = 0xc,
};
/* Sources are enumerated independently of the CP0 bit positions. */
enum { SOURCE_IP0, SOURCE_IP1, SOURCE_IP2, SOURCE_IP7, SOURCE_ABSENT };
enum { OPEN_IE, OPEN_IM, OPEN_BOTH, CLEAR_EXL, KEEP_MASKED, MODES };
enum {
    PHASES = 6, SHORT_WAIT = 32, LONG_WAIT = 192,
    TIMER_LEAD = 16, FUTURE_LEAD = 1024, ACK_LIMIT = 512,
    ENTRY_CLOCKS = 11, STRAIGHT_CONTROL_CLOCKS = 13, BRANCH_CONTROL_CLOCKS = 12,
    COMPACT_ROWS = (SOURCE_ABSENT * MODES + 1) * PHASES,
    EXPANDED_ROWS = COMPACT_ROWS * 2 * 2,
    BAD_SETUP = 1, BAD_PHASE = 2, BAD_PENDING = 4, BAD_FRAME = 8,
    BAD_RETIRE = 16, BAD_CLOCK = 32, BAD_ACK = 64, BAD_RESTORE = 128,
    TAKEN_BRANCH = 0x10000002,
};

struct sample {
    uint32_t input_status, enable_status, sw_pending, sp_command, compare_lead, wait;
    uint32_t arm, settled, compare, readback, pre_cause, pre_status;
    uint32_t open[3], close[3];
    uint32_t hit, cause, epc, status, markers, return_cause, return_status, complete;
};

struct row {
    uint32_t source, mode, phase, branched, clocks, mi_pending, flags;
    uint32_t ack_mi, ack_cause, ack_age;
    struct sample time;
};

struct packet {
    uint32_t magic, version, profile, count, expected, flags, origin;
    uint32_t status, compare, cause, mi_mask, mi_sp;
    uint32_t after_status, after_compare, after_cause, after_mask, after_sp;
    struct row row[EXPANDED_ROWS];
};

struct saved_state {
    uint32_t epc, taglo, taghi, vector[SIR_VECTOR_BYTES / 4];
};

static struct saved_state saved;
static volatile uint32_t *const mi_mask = (void *)0xa430000cu;
static volatile const uint32_t *const mi_pending = (void *)0xa4300008u;
extern const uint32_t status_irq_image[], status_irq_vector[];
#define LIVE (*(struct sample *)SIR_LIVE)
#define PACKET (*(struct packet *)ACCU_SCRATCH(probe_packet))
#define VECTOR ((void *)SIR_VECTOR)

_Static_assert(SIR_CODE == ACCU_SCRATCH_BASE + ACCU_cache_pressure_code_OFFSET &&
               SIR_LIVE == ACCU_SCRATCH_BASE + ACCU_cache_pressure_live_OFFSET &&
               (SIR_CODE & 0x3fff) == 0x2000 && SIR_IMAGE_BYTES <= ACCU_cache_pressure_code_BYTES &&
               SIR_SAMPLE_BYTES <= ACCU_cache_pressure_live_BYTES && sizeof PACKET <= ACCU_probe_packet_BYTES,
               "SIR code and data use fixed, disjoint scratch and vector indices");
_Static_assert(sizeof(struct sample) == SIR_SAMPLE_BYTES && offsetof(struct sample, arm) == SIR_ARM &&
               offsetof(struct sample, open) == SIR_OPEN && offsetof(struct sample, close) == SIR_CLOSE &&
               offsetof(struct sample, complete) == SIR_COMPLETE &&
               offsetof(struct packet, row) == 68 && sizeof(struct row) == 144, "SIR1 capture layout");

static uint32_t read_cause(void)
{
    uint32_t cause;
    __asm__ volatile("mfc0 %0,$13" : "=r"(cause) :: "memory");
    return cause;
}

static void write_status(uint32_t status)
{
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(status) : "memory");
}

static void write_cause_pending(uint32_t software)
{
    __asm__ volatile("mtc0 %0,$13; nop; nop; nop" :: "r"(software) : "memory");
}

static void set_mi_mask(unsigned sources)
{
    unsigned command = 0;
    for (unsigned i = 0; i < 6; ++i)
        command |= (sources & (1u << i) ? 2u : 1u) << (2 * i);
    *mi_mask = command;
    dma_barrier();
}

static void restore(void)
{
    struct packet *const p = &PACKET;
    write_status(p->status & ~STATUS_IM_IE);
    set_mi_mask(0);
    *sp_status = p->mi_sp ? SP_WSTATUS_SET_INTR : SP_WSTATUS_CLEAR_INTR;
    dma_barrier();
    p->after_sp = *mi_pending & MI_SP_BIT;
    write_cause_pending(p->cause & SOFT_IP);
    accu_install_code(VECTOR, saved.vector, sizeof saved.vector);
    __asm__ volatile("mtc0 %0,$14; mtc0 %1,$28; mtc0 %2,$29; nop; nop; nop"
                     :: "r"(saved.epc), "r"(saved.taglo), "r"(saved.taghi) : "memory");
    C0_WRITE_COMPARE(p->compare);
    set_mi_mask(p->mi_mask);
    p->after_compare = C0_COMPARE();
    p->after_mask = *mi_mask;
    p->after_cause = read_cause();
    write_status(p->status);
    p->after_status = C0_STATUS();
    if (p->after_status != p->status || p->after_compare != p->compare ||
        p->after_mask != p->mi_mask || p->after_sp != p->mi_sp ||
        ((p->after_cause ^ p->cause) & (SOFT_IP | IRQ_IP7)) ||
        memcmp(VECTOR, saved.vector, sizeof saved.vector))
        p->flags |= BAD_RESTORE;
}

static unsigned source_pending(unsigned source)
{
    static const uint16_t pending[] = {IRQ_IP0, IRQ_IP1, IRQ_IP2, IRQ_IP7, 0};
    return pending[source];
}

static void acknowledge(struct row *r)
{
    /* A posted SP clear and the synchronized Cause input can settle at
       different times. Complete one acknowledgement before rearming. */
    *sp_status = SP_WSTATUS_CLEAR_INTR;
    dma_barrier();
    write_cause_pending(0);
    C0_WRITE_COMPARE(r->time.compare + 0x40000000u);
    const uint32_t start = C0_COUNT();
    do {
        r->ack_mi = *mi_pending;
        r->ack_cause = read_cause();
        r->ack_age = C0_COUNT() - start;
    } while (((r->ack_mi & MI_SP_BIT) || (r->ack_cause & TEST_IP)) && r->ack_age < ACK_LIMIT);
}

/* The same already-pending source is disabled before each write by just
   IE, its individual mask, both fields, or EXL. The sham has no pending
   source and uses IM7 so its Status operand matches the timer control. */
static struct sample prepare(unsigned source, unsigned mode, bool long_wait, uint32_t quiet)
{
    const unsigned pending = source_pending(source);
    const uint32_t mask = source == SOURCE_ABSENT ? IRQ_IP7 : pending;
    const uint32_t eligible = quiet | mask | STATUS_IE;
    uint32_t closed = quiet;
    if (mode == OPEN_IE || mode == KEEP_MASKED)
        closed |= mask;
    if (mode == OPEN_IM)
        closed |= STATUS_IE;
    if (mode == CLEAR_EXL)
        closed = eligible | STATUS_EXL;
    return (struct sample){
        .input_status = closed, .enable_status = mode == KEEP_MASKED ? closed : eligible,
        .sw_pending = pending & SOFT_IP,
        .sp_command = source == SOURCE_IP2 ? SP_WSTATUS_SET_INTR : SP_WSTATUS_CLEAR_INTR,
        .compare_lead = source == SOURCE_IP7 ? TIMER_LEAD : FUTURE_LEAD,
        .wait = long_wait ? LONG_WAIT : SHORT_WAIT,
    };
}

static unsigned inspect(const struct packet *p, struct row *r)
{
    const struct sample *const s = &r->time;
    const unsigned pending = source_pending(r->source);
    const unsigned half = s->open[1] - s->open[0] - 1;
    const uint32_t stamps[] = {s->open[0], s->open[1], s->open[2],
                               s->close[0], s->close[1], s->close[2]};
    const bool active = pending && r->mode != KEEP_MASKED;
    unsigned flags = 0;
    if (!accu_count_phase_cycles(stamps, &r->clocks) ||
        accu_count_phase_elapsed(s->open[2], p->origin, half) != r->phase ||
        s->settled - s->arm - s->wait > 4 || s->open[2] - s->settled > 96)
        flags |= BAD_PHASE;
    if (s->pre_status != s->input_status || s->compare - s->arm != s->compare_lead ||
        s->readback != s->compare || (s->pre_cause & TEST_IP) != pending ||
        (s->cause & TEST_IP) != pending || (s->return_cause & TEST_IP) != pending ||
        (r->mi_pending & MI_SP_BIT) != (r->source == SOURCE_IP2 ? MI_SP_BIT : 0))
        flags |= BAD_PENDING;

    if (s->hit != active || s->status != (s->enable_status | (active ? STATUS_EXL : 0)) ||
        (active ? (s->cause & FRAME) != (r->branched ? CAUSE_BD : 0) :
                  ((s->cause ^ s->pre_cause) & FRAME) != 0) ||
        ((s->return_cause ^ s->cause) & FRAME))
        flags |= BAD_FRAME;
    if (s->complete != 1 || s->return_status != (p->status & ~STATUS_IM_IE) ||
        (r->ack_cause & TEST_IP) || (r->ack_mi & MI_SP_BIT))
        flags |= BAD_ACK;

    /* The active write admits one more slot. A branch in that slot
       leaves its delay slot outstanding and records the branch EPC. */
    if (active) {
        if (s->epc != SIR_CODE + SIR_RUNWAY + (r->branched ? 0u : 4u) ||
            s->markers != (r->branched ? 0u : 1u))
            flags |= BAD_RETIRE;
    } else {
        const unsigned full = (1u << SIR_SLOTS) - 1;
        if (s->markers != (r->branched ? full & ~5u : full))
            flags |= BAD_RETIRE;
    }
    const unsigned clocks = active ? ENTRY_CLOCKS :
                            r->branched ? BRANCH_CONTROL_CLOCKS : STRAIGHT_CONTROL_CLOCKS;
    if (r->clocks != clocks)
        flags |= BAD_CLOCK;
    return flags;
}

static void finish(struct accu_result *result)
{
    const struct packet *const p = &PACKET;
    if (result->kind != ACCU_FAULT)
        accu_exact(result, p->flags | (p->count == p->expected ? 0 : BAD_SETUP), 0);
    accu_probe_capture(ID, p, offsetof(struct packet, row) + p->count * sizeof p->row[0]);
}

static void test(struct accu_result *result)
{
    struct packet *const p = &PACKET;
    memset(p, 0, offsetof(struct packet, row));
    p->magic = MAGIC;
    p->version = 2;
    p->profile = accu_test_argument();
    p->expected = p->profile ? EXPANDED_ROWS : COMPACT_ROWS;
    accu_after_cleanup(finish);
    p->status = C0_STATUS();
    p->compare = C0_COMPARE();
    p->cause = read_cause();
    p->mi_mask = *mi_mask;
    p->mi_sp = *mi_pending & MI_SP_BIT;
    if ((p->status & STATUS_REJECT) || (p->cause & IRQ_IP7) || (*sp_status & SP_BUSY) ||
        !accu_guard_rcp_origin(&p->origin)) {
        p->flags |= BAD_SETUP;
        return;
    }
    const uint32_t quiet = p->status & ~STATUS_IM_IE;
    write_status(quiet);
    set_mi_mask(0);
    memcpy(saved.vector, VECTOR, sizeof saved.vector);
    __asm__ volatile("mfc0 %0,$14; mfc0 %1,$28; mfc0 %2,$29"
                     : "=r"(saved.epc), "=r"(saved.taglo), "=r"(saved.taghi));
    accu_on_cleanup(restore);
    accu_install_code(VECTOR, status_irq_vector, SIR_VECTOR_BYTES);
    accu_install_code((void *)SIR_CODE, status_irq_image, SIR_IMAGE_BYTES);

    void (*const run)(struct sample *, uint32_t, uint32_t, unsigned) = (void *)SIR_CODE;
    bool branched = false;
    for (unsigned i = 0; i < p->expected; ++i) {
        const unsigned index = p->profile == 2 ? p->expected - 1 - i : i;
        const unsigned arm = index % COMPACT_ROWS / PHASES;
        const bool long_wait = index / COMPACT_ROWS & 1;
        const bool want_branch = index >= 2 * COMPACT_ROWS;
        if (want_branch != branched) {
            const uint32_t opcode = want_branch ? TAKEN_BRANCH : status_irq_image[SIR_RUNWAY / 4];
            accu_install_code((void *)(SIR_CODE + SIR_RUNWAY), &opcode, sizeof opcode);
            branched = want_branch;
        }
        struct row *const r = &p->row[p->count++];
        *r = (struct row){.source = arm / MODES, .mode = arm % MODES, .phase = index % PHASES,
                          .branched = branched};
        if (r->source == SOURCE_ABSENT)
            r->mode = OPEN_BOTH;
        set_mi_mask(r->source == SOURCE_IP2 ? MI_SP_BIT : 0);
        LIVE = prepare(r->source, r->mode, long_wait, quiet);
        run(&LIVE, p->origin, quiet, r->phase);
        r->time = LIVE;
        r->mi_pending = *mi_pending;
        acknowledge(r);
        r->flags = inspect(p, r);
        p->flags |= r->flags;
    }
}

static const struct accu_parameter_range ranges[] = {{1, 2, 1, "Expanded forward or reverse Status openings"}};
static const struct accu_parameters params = {.ranges = ranges, .range_count = 1};
const struct accu_test_meta accu_meta_4200 = {.parameters = &params};

ACCU_TEST_TABLE(accu_status_irq_tests) = {
    {ID, "cpu.irq.status-recognition", test, .flags = ACCU_TEST_RCP_PHASE_ENTRY | ACCU_TEST_CLEAR_PI,
     .meta = &accu_meta_4200},
    {0},
};
