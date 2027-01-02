#include "cause_ce_lifetime_layout.h"
#include "probe_capture.h"
#include "rdram_fixtures.h"
#include "scratch_code.h"
#include "semantic_cases.h"
#include "test_policy.h"
#include <string.h>

enum {
    ID = 4083, MAGIC = 0x43434531, /* CCE1 */
    CU1 = 1u << 29, CU2 = 1u << 30, EXL = 2, INT_MASK = 0xff00,
    SOFT_IP = 0x300, IP7 = 0x8000, CE = 0x30000000, FRAME = 0x8000007c,
    IRQ_FORWARD = ACCU_RECIPROCAL_FORWARD, IRQ_REVERSE = ACCU_RECIPROCAL_REVERSE,
    IRQ_COMPACT_CASES = 3, IRQ_CASES = 8,
    IRQ_GROUPS = 8, IRQ_PENDING_TICKS = 8, IRQ_MIDDLE_TICKS = 24,
};
enum fault { NO_FAULT, BREAK, SYSCALL, COP1, COP2 };
enum successor { CAUSE_SAMPLE, ALU_SUCCESSOR, COP1_SUCCESSOR, SUCCESSORS };
enum irq_runway { INTEGER_RUNWAY, COP1_RUNWAY, INTEGER_FIRST, COP1_FIRST };

static const struct {
    uint8_t first, second;
} cases[] = {
    {NO_FAULT, NO_FAULT}, {BREAK, SYSCALL},
    {COP1, NO_FAULT}, {COP2, NO_FAULT},
    {COP1, COP2}, {COP2, COP1}, {COP1, SYSCALL}, {COP2, SYSCALL},
};
static const uint32_t faults[] = {
    [NO_FAULT] = 0, [BREAK] = 0x0000000d, [SYSCALL] = 0x0000000c,
    [COP1] = 0x44020000, [COP2] = 0x48020000, /* MFC1/MFC2 v0,$0. */
};
static const uint8_t exception_codes[] = {
    [BREAK] = 9, [SYSCALL] = 8, [COP1] = 11, [COP2] = 11,
};
enum { CASES = sizeof cases / sizeof *cases, VISITS = CASES * SUCCESSORS * 2 * 2 };

struct frame {
    uint32_t hits, cause, epc, status, before_eret;
};
struct sample {
    uint32_t start;
    struct frame first, second;
    uint32_t returned, returned_status, successor_value, after_alu, alu_value, after_cop1, cop1_value;
    uint32_t after_write, second_before, second_out, marker;
    uint32_t visit, input_status, final_status, fallback_hits, fallback_cause, fallback_epc, normal, restored_cause;
};
struct irq_sample {
    uint32_t start;
    struct frame first;
    uint32_t arm, compare, readback, pending, open[3], clock[3];
    struct frame irq;
    uint32_t prefix, returned, returned_status, final_marker, ack;
    uint32_t visit, input_status, fallback_hits, normal, final_status;
};
struct irq_packet {
    uint32_t count, compare, restored_compare;
    struct irq_sample samples[IRQ_GROUPS * IRQ_CASES];
};
struct packet {
    uint32_t magic, version, stride, count, selector, incoming, write_word, restored;
    struct semantic_log log;
    struct sample samples[VISITS];
    struct irq_packet irq;
};
#define REPORT ((struct packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(CCE_CODE == SEM_CODE && CCEI_IMAGE_BYTES + 16 <= SEM_CODE_BYTES &&
               CCE_FIRST_RETURN + 32 < CCE_SECOND_PC &&
               CCE_SECOND_RETURN + 20 < (CCE_VECTOR & 0x3fff) &&
               (CCE_VECTOR & 0x3fff) + 32 <= CCE_HANDLER_PC &&
               sizeof(struct packet) <= ACCU_probe_packet_BYTES,
               "Fixed code and vector indices, and packet capacity");
_Static_assert(offsetof(struct sample, first) == CCE_FIRST_FRAME &&
               offsetof(struct sample, second) == CCE_SECOND_FRAME &&
               offsetof(struct sample, returned) == CCE_RETURN &&
               offsetof(struct sample, returned_status) == CCE_STATUS_OUT &&
               offsetof(struct sample, successor_value) == CCE_SUCCESSOR_VALUE &&
               offsetof(struct sample, after_alu) == CCE_ALU &&
               offsetof(struct sample, alu_value) == CCE_ALU_VALUE &&
               offsetof(struct sample, after_cop1) == CCE_COP1 &&
               offsetof(struct sample, cop1_value) == CCE_COP1_VALUE &&
               offsetof(struct sample, after_write) == CCE_AFTER_WRITE &&
               offsetof(struct sample, second_before) == CCE_SECOND_BEFORE &&
               offsetof(struct sample, second_out) == CCE_SECOND_OUT &&
               offsetof(struct sample, marker) == CCE_COMPLETE &&
               offsetof(struct frame, cause) == CCE_ENTRY &&
               offsetof(struct frame, epc) == CCE_EPC &&
               offsetof(struct frame, status) == CCE_STATUS &&
               offsetof(struct frame, before_eret) == CCE_PRE_ERET &&
               sizeof(struct frame) == 20 && sizeof(struct sample) == 120,
               "CCE1 assembly and packet layout");
_Static_assert(offsetof(struct irq_sample, first) == CCE_FIRST_FRAME &&
               offsetof(struct irq_sample, arm) == CCEI_ARM &&
               offsetof(struct irq_sample, compare) == CCEI_COMPARE &&
               offsetof(struct irq_sample, readback) == CCEI_READBACK &&
               offsetof(struct irq_sample, pending) == CCEI_PENDING &&
               offsetof(struct irq_sample, open) == CCEI_OPEN &&
               offsetof(struct irq_sample, clock) == CCEI_CLOCK &&
               offsetof(struct irq_sample, irq) == CCEI_FRAME &&
               offsetof(struct irq_sample, prefix) == CCEI_PREFIX &&
               offsetof(struct irq_sample, returned) == CCEI_RETURN &&
               offsetof(struct irq_sample, returned_status) == CCEI_STATUS &&
               offsetof(struct irq_sample, final_marker) == CCEI_FINAL &&
               offsetof(struct irq_sample, ack) == CCEI_ACK &&
               sizeof(struct irq_sample) == 124, "CCE1 interrupt visit layout");

extern const uint32_t cause_ce_image[CCE_IMAGE_BYTES / 4];
extern const uint32_t cause_ce_interrupt_image[CCEI_IMAGE_BYTES / 4];
extern void semantic_exception_vector(void);

static uint32_t read_cause(void)
{
    uint32_t value;
    __asm__ volatile("mfc0 %0,$13" : "=r"(value));
    return value;
}

static uint32_t restore_software_pending(void)
{
    const uint32_t value = REPORT->incoming & SOFT_IP;
    __asm__ volatile("mtc0 %0,$13; nop; nop; nop" :: "r"(value) : "memory");
    return read_cause();
}

static void cleanup(void)
{
    if (REPORT->version == 2) {
        C0_WRITE_COMPARE(REPORT->irq.compare);
        REPORT->irq.restored_compare = C0_COMPARE();
        semantic_cleanup_check(0xff0b, REPORT->irq.restored_compare, REPORT->irq.compare);
    }
    REPORT->restored = restore_software_pending();
    semantic_cleanup_check(0xff0a, REPORT->restored & SOFT_IP, REPORT->incoming & SOFT_IP);
    semantic_cpu_end();
}

static unsigned irq_visits(unsigned selector)
{
    return IRQ_GROUPS * (selector == IRQ_FORWARD || selector == IRQ_REVERSE ? IRQ_CASES : IRQ_COMPACT_CASES);
}

static void finish(struct accu_result *result)
{
    struct packet *const p = REPORT;
    semantic_check(&p->log, UINT32_MAX, 0, p->count, VISITS);
    size_t bytes = offsetof(struct packet, samples) + p->count * sizeof(struct sample);
    if (p->version == 2) {
        semantic_check(&p->log, UINT32_MAX, 1, p->irq.count, irq_visits(p->selector));
        bytes = offsetof(struct packet, irq.samples) + p->irq.count * sizeof(struct irq_sample);
    }
    accu_probe_capture(ID, p, bytes);
    if (result->kind != ACCU_FAULT) {
        accu_exact(result, p->log.failures, 0);
        if (!p->log.failures)
            accu_record_handled_exception();
    }
}

/* VR4300 UM §§6.3.6–7 and 6.4.10–12. Validate each exception before
 * interpreting its CE and the two ERET-adjacent Cause samples. */
static void check_frame(struct semantic_log *log, unsigned visit, unsigned field,
                        const struct frame *f, enum fault kind, uint32_t epc,
                        bool delay, uint32_t status, uint32_t soft_ip)
{
    semantic_check(log, visit, field, f->hits, kind != NO_FAULT);
    if (kind == NO_FAULT)
        return;
    const uint32_t want = (delay ? 0x80000000u : 0) | (exception_codes[kind] << 2);
    semantic_check(log, visit, field + 1, f->cause & (FRAME | SOFT_IP), want | soft_ip);
    semantic_check(log, visit, field + 2, f->epc, epc);
    semantic_check(log, visit, field + 3, f->status, status | EXL);
    semantic_check(log, visit, field + 4, f->before_eret & (FRAME | SOFT_IP), want | soft_ip);
}

static void materialize(uint32_t *image, enum fault first, enum fault second,
                        enum successor successor, bool delay, bool write)
{
    memcpy(image, cause_ce_image, sizeof cause_ce_image);
    image[CCE_FIRST_PC / 4] = delay ? SEM_I(4, 0, 0, 1) : faults[first];
    image[CCE_FIRST_PC / 4 + 1] = delay ? faults[first] : 0;
    if (successor != CAUSE_SAMPLE) {
        image[CCE_FIRST_RETURN / 4] = successor == ALU_SUCCESSOR
            ? SEM_I(13, 0, 3, CCE_VALUE) : 0x44030000; /* ORI or MFC1 v1,f0. */
        image[CCE_SECOND_TAP_PC / 4] = 0x40056800; /* MFC0 a1,Cause. */
    }
    if (write)
        image[CCE_WRITE_PC / 4] = 0x408a6800; /* MTC0 t2,Cause. */
    if (second == COP1)
        image[CCE_DISABLE_PC / 4 + 1] = 0x40826000; /* MTC0 v0,Status. */
    image[CCE_SECOND_PC / 4] = faults[second];
}

static void run_visit(struct packet *p, struct sample *s, unsigned visit, uint32_t enabled_status)
{
    const unsigned scenario = visit / (SUCCESSORS * 4);
    const enum successor successor = visit / 4 % SUCCESSORS;
    const bool delay = (visit & 2) != 0, write = (visit & 1) != 0;
    const enum fault first = cases[scenario].first, second = cases[scenario].second;
    uint32_t image[CCE_IMAGE_BYTES / 4];
    materialize(image, first, second, successor, delay, write);
    struct semantic_cpu guest = semantic_cpu_init();
    guest.status = first == COP1 ? enabled_status & ~CU1 : enabled_status;
    guest.gpr[0] = (int32_t)(uintptr_t)s;
    guest.gpr[1] = enabled_status;
    guest.gpr[2] = p->write_word;
    guest.gpr[3] = (int32_t)(uintptr_t)semantic_exception_vector;
    guest.fp[0] = CCE_VALUE;
    s->visit = visit;
    s->input_status = guest.status;
    semantic_cpu_run(&guest, image, sizeof image / sizeof *image);
    s->final_status = guest.status;
    s->normal = guest.normal;
    s->fallback_hits = semantic_cpu_trap()->hits;
    s->fallback_cause = semantic_cpu_trap()->cause;
    s->fallback_epc = semantic_cpu_trap()->epc;
    s->restored_cause = restore_software_pending();
}

static uint32_t exception_ce(enum fault kind)
{
    if (kind == COP1)
        return 1u << 28;
    if (kind == COP2)
        return 2u << 28;
    return 0;
}

static void grade_visit(struct packet *p, const struct sample *s, uint32_t enabled_status)
{
    const unsigned visit = s->visit, scenario = visit / (SUCCESSORS * 4);
    const enum successor successor = visit / 4 % SUCCESSORS;
    const bool delay = (visit & 2) != 0, write = (visit & 1) != 0;
    const enum fault first = cases[scenario].first, second = cases[scenario].second;
    struct semantic_log *const log = &p->log;
    const uint32_t incoming_ip = p->incoming & SOFT_IP;
    const uint32_t after_ip = (write ? p->write_word : p->incoming) & SOFT_IP;
    const uint32_t second_status = second == COP1 ? enabled_status & ~CU1 : enabled_status;
    check_frame(log, visit, 0, &s->first, first, CCE_CODE + CCE_FIRST_PC,
                delay, s->input_status, incoming_ip);
    check_frame(log, visit, 8, &s->second, second, CCE_CODE + CCE_SECOND_PC,
                false, second_status, after_ip);
    const uint32_t first_flags = (first == NO_FAULT ? s->start : s->first.cause) & FRAME;
    const uint32_t second_flags = second == NO_FAULT ? first_flags : s->second.cause & FRAME;
    semantic_check(log, visit, 16, s->start & SOFT_IP, incoming_ip);
    semantic_check(log, visit, 17, s->returned & (FRAME | SOFT_IP), first_flags | incoming_ip);
    semantic_check(log, visit, 18, s->after_alu & (FRAME | SOFT_IP), first_flags | incoming_ip);
    semantic_check(log, visit, 19, s->after_cop1 & (FRAME | SOFT_IP), first_flags | incoming_ip);
    semantic_check(log, visit, 20, s->after_write & (FRAME | SOFT_IP), first_flags | after_ip);
    semantic_check(log, visit, 21, s->second_before & (FRAME | SOFT_IP), first_flags | after_ip);
    semantic_check(log, visit, 22, s->second_out & (FRAME | SOFT_IP), second_flags | after_ip);
    semantic_check(log, visit, 23, s->successor_value, successor == CAUSE_SAMPLE ? 0 : CCE_VALUE);
    semantic_check(log, visit, 24, s->alu_value, CCE_ALU_MARKER);
    semantic_check(log, visit, 25, s->cop1_value, CCE_VALUE);
    semantic_check(log, visit, 26, s->marker, CCE_COMPLETE_MARKER);
    semantic_check(log, visit, 27, s->returned_status, enabled_status);
    semantic_check(log, visit, 28, s->final_status, enabled_status);
    semantic_check(log, visit, 29, s->normal, 1);
    semantic_check(log, visit, 30, s->fallback_hits, 0);
    semantic_check(log, visit, 31, s->restored_cause & SOFT_IP, incoming_ip);

    /* Use the actual opening CE for the no-exception control. A
       synchronous exception provides its own seed, including the
       VR4300 behavior of clearing CE on BREAK and SYSCALL. */
    const uint32_t first_ce = first == NO_FAULT ? s->start & CE : exception_ce(first);
    const uint32_t second_ce = second == NO_FAULT ? first_ce : exception_ce(second);
    if (first != NO_FAULT) {
        semantic_check(log, visit, 32, s->first.cause & CE, first_ce);
        semantic_check(log, visit, 33, s->first.before_eret & CE, first_ce);
    }
    semantic_check(log, visit, 34, s->returned & CE, first_ce);
    semantic_check(log, visit, 35, s->after_alu & CE, first_ce);
    semantic_check(log, visit, 36, s->after_cop1 & CE, first_ce);
    semantic_check(log, visit, 37, s->after_write & CE, first_ce);
    semantic_check(log, visit, 38, s->second_before & CE, first_ce);
    if (second != NO_FAULT) {
        semantic_check(log, visit, 39, s->second.cause & CE, second_ce);
        semantic_check(log, visit, 40, s->second.before_eret & CE, second_ce);
    }
    semantic_check(log, visit, 41, s->second_out & CE, second_ce);
}

struct irq_case {
    enum fault seed;
    enum irq_runway runway;
    bool masked;
    unsigned ticks;
};

static struct irq_case irq_case_for(unsigned selector, unsigned visit)
{
    const unsigned span = irq_visits(selector) / IRQ_GROUPS;
    const unsigned group = visit / span;
    const unsigned index = visit % span;
    const unsigned arm = span == IRQ_CASES ? index : (const uint8_t[]){0, 2, 5}[index];
    return (struct irq_case){group & 2 ? COP2 : COP1, (group & 1) | ((group & 4) >> 1), arm < 2,
                             arm == 0 || arm == 2 ? IRQ_PENDING_TICKS :
                             arm == 1 ? IRQ_MIDDLE_TICKS : 22 + arm - 3};
}

static bool irq_cop1(enum irq_runway runway, unsigned word)
{
    if (runway < INTEGER_FIRST)
        return runway == COP1_RUNWAY;
    return (word & 1) == (runway == INTEGER_FIRST);
}

static unsigned irq_value(unsigned word)
{
    return CCE_VALUE + word % 4;
}

static bool irq_count_taps_valid(const uint32_t taps[3])
{
    const uint32_t first_gap = taps[1] - taps[0];
    return (first_gap == 1 || first_gap == 2) && taps[2] - taps[0] == 3;
}

static void grade_irq_timing(struct semantic_log *log, const struct irq_sample *s,
                             unsigned visit, bool pending)
{
    const bool open_valid = irq_count_taps_valid(s->open);
    const bool entry_valid = irq_count_taps_valid(s->clock);
    semantic_check(log, visit, 28, open_valid, 1);
    semantic_check(log, visit, 29, entry_valid, 1);
    if (!open_valid || !entry_valid)
        return;

    /* Each triplet spaces its Count reads by three CPU clocks. The
     * first gap identifies the half of a Count tick at the first read
     * and again at the third read. */
    const int open_half = (int)(s->open[1] - s->open[0]) - 1;
    const int entry_half = (int)(s->clock[1] - s->clock[0]) - 1;
    const int64_t match = 2 * (int64_t)(int32_t)(s->compare - s->open[2]) - open_half;
    const int64_t slot = pending ? 1 : match - 4;
    const bool in_runway = slot >= 0 && slot < CCEI_WORDS;
    semantic_check(log, visit, 30, in_runway && s->irq.epc == CCE_CODE + CCEI_RUNWAY + 4 * slot, 1);
    const int64_t entry = 2 * (int64_t)(s->clock[0] - s->open[0]) + entry_half - open_half;
    semantic_check(log, visit, 31, entry == slot + 18, 1);
}

static void irq_visit(struct irq_sample *s, struct irq_case cell, uint32_t status, unsigned visit)
{
    uint32_t image[CCEI_IMAGE_BYTES / 4];
    memcpy(image, cause_ce_interrupt_image, sizeof image);
    image[CCE_FIRST_PC / 4] = faults[cell.seed];
    if (cell.masked)
        image[CCEI_ENABLE / 4] &= ~1u;
    for (unsigned i = 0; i < CCEI_WORDS; ++i)
        image[CCEI_RUNWAY / 4 + i] = irq_cop1(cell.runway, i) ? 0x44030000u | ((i % 4) * 2 << 11) :
                                                              SEM_I(13, 0, 3, irq_value(i));

    struct semantic_cpu guest = semantic_cpu_init();
    guest.status = cell.seed == COP1 ? status & ~CU1 : status;
    guest.gpr[0] = (int32_t)(uintptr_t)s;
    guest.gpr[1] = status;
    guest.gpr[2] = cell.ticks;
    guest.gpr[3] = (int32_t)(uintptr_t)semantic_exception_vector;
    for (unsigned i = 0; i < 4; ++i)
        guest.fp[i] = irq_value(i);
    s->visit = visit;
    s->input_status = guest.status;
    semantic_cpu_run(&guest, image, sizeof image / sizeof *image);
    s->normal = guest.normal;
    s->fallback_hits = semantic_cpu_trap()->hits;
    s->final_status = guest.status;
}

/* VR4300 UM §§6.3.3–7, 6.4.12 and 6.4.18 define Compare acknowledgement,
 * interrupt eligibility and the exception frame. The qualified CE
 * value is a separate silicon observation. In the alternating body it
 * follows the retired word before EPC. At the first runway word, the
 * predecessor is the Status write (COP0). */
static void grade_irq(struct semantic_log *log, const struct irq_sample *s, struct irq_case cell,
                      uint32_t status, uint32_t soft_ip)
{
    const unsigned visit = s->visit + VISITS;
    const uint32_t seeded = exception_ce(cell.seed) | (11 << 2);
    const uint32_t cause_mask = FRAME | CE | IP7 | SOFT_IP;
    const uint32_t pending = cell.ticks == IRQ_PENDING_TICKS ? IP7 : 0;
    const uint32_t active = status | IP7 | !cell.masked;
    check_frame(log, visit, 0, &s->first, cell.seed, CCE_CODE + CCE_FIRST_PC,
                false, s->input_status, soft_ip);
    semantic_check(log, visit, 5, s->first.cause & CE, seeded & CE);
    semantic_check(log, visit, 6, s->first.before_eret & CE, seeded & CE);
    semantic_check(log, visit, 7, s->compare - s->arm, cell.ticks);
    semantic_check(log, visit, 8, s->readback, s->compare);
    semantic_check(log, visit, 9, s->pending & cause_mask, seeded | pending | soft_ip);
    semantic_check(log, visit, 10, s->irq.hits, !cell.masked);
    semantic_check(log, visit, 11, s->returned_status, cell.masked ? active : status);
    semantic_check(log, visit, 12, s->final_marker, irq_value(CCEI_WORDS - 1));
    semantic_check(log, visit, 13, s->ack & (cause_mask & ~CE), (cell.masked ? seeded & FRAME : 0) | soft_ip);
    semantic_check(log, visit, 14, s->normal, 1);
    semantic_check(log, visit, 15, s->fallback_hits, 0);
    semantic_check(log, visit, 16, s->final_status, status);
    if (cell.masked) {
        semantic_check(log, visit, 17, s->returned & cause_mask, seeded | IP7 | soft_ip);
        semantic_check(log, visit, 25, s->ack & CE, seeded & CE);
        return;
    }
    const unsigned offset = s->irq.epc - (CCE_CODE + CCEI_RUNWAY);
    const bool in_runway = offset < 4 * CCEI_WORDS && !(offset & 3);
    semantic_check(log, visit, 18, in_runway, 1);
    semantic_check(log, visit, 19, s->irq.cause & (FRAME | IP7 | SOFT_IP), IP7 | soft_ip);
    semantic_check(log, visit, 20, s->irq.status, active | EXL);
    const unsigned word = offset / 4;
    semantic_check(log, visit, 23, s->irq.before_eret & (cause_mask & ~CE), soft_ip);
    semantic_check(log, visit, 24, s->returned & (cause_mask & ~CE), soft_ip);
    if (in_runway) {
        const uint32_t ce = word && irq_cop1(cell.runway, word - 1) ? 1u << 28 : 0;
        semantic_check(log, visit, 21, s->prefix, word ? irq_value(word - 1) : 0);
        semantic_check(log, visit, 22, s->irq.cause & CE, ce);
        semantic_check(log, visit, 25, s->ack & CE, ce);
        semantic_check(log, visit, 26, s->irq.before_eret & CE, ce);
        semantic_check(log, visit, 27, s->returned & CE, ce);
    }
    grade_irq_timing(log, s, visit, pending != 0);
}

static void run_irq_visits(struct packet *p, uint32_t status)
{
    const unsigned count = irq_visits(p->selector);
    const uint32_t vector[] = {semantic_jump(2, CCE_CODE + CCE_HANDLER_PC), 0x401a6800}; /* MFC0 k0,Cause. */
    p->irq.compare = C0_COMPARE();
    p->version = 2;
    accu_install_code((void *)CCE_VECTOR, vector, sizeof vector);
    for (unsigned i = 0; i < count; ++i) {
        const unsigned visit = p->selector == IRQ_REVERSE ? count - 1 - i : i;
        const struct irq_case cell = irq_case_for(p->selector, visit);
        struct irq_sample *const sample = &p->irq.samples[p->irq.count++];
        irq_visit(sample, cell, status, visit);
        grade_irq(&p->log, sample, cell, status, p->incoming & SOFT_IP);
    }
}

static void cause_ce_test(struct accu_result *result)
{
    struct packet *const p = REPORT;
    memset(p, 0, sizeof *p);
    p->magic = MAGIC;
    p->version = 1;
    p->stride = sizeof(struct sample);
    p->selector = accu_test_argument();
    p->incoming = read_cause();
    p->write_word = CE | ((p->incoming ^ SOFT_IP) & SOFT_IP);
    semantic_reset(&p->log, ID);
    if (!semantic_cpu_begin(result))
        return;
    accu_on_cleanup(cleanup);
    accu_after_cleanup(finish);

    const uint32_t vector[] = {semantic_jump(2, CCE_CODE + CCE_HANDLER_PC), 0};
    accu_install_code((void *)CCE_VECTOR, vector, sizeof vector);
    const uint32_t status = semantic_cpu_init().status & ~(CU2 | INT_MASK);
    for (unsigned i = 0; i < VISITS; ++i) {
        const unsigned visit = p->selector == ACCU_RECIPROCAL_REVERSE ? VISITS - 1 - i : i;
        struct sample *const s = &p->samples[p->count++];
        run_visit(p, s, visit, status);
        grade_visit(p, s, status);
    }
    if (p->selector <= ACCU_RECIPROCAL_COMPACT)
        run_irq_visits(p, status);
}

ACCU_TEST_TABLE(accu_cause_ce_tests) = {
    {ID, "cp0.cause-ce-return-lifetime", cause_ce_test,
     .flags = ACCU_TEST_QUIET, .meta = &accu_meta_reciprocal_scope},
    {0},
};
