/* Keep the qualified CPU schedule for the SP resume and IRQ commands. */
#pragma GCC optimize("O2")

#include "probe_devices.h"
#include "probe_capture.h"
#include "rdram_fixtures.h"

/* A running SP interrupt followed by BREAK or quiet HALT during two incoming DMAs. */
#include <rdk.h>
#include <cop0.h>
#include <string.h>

enum {
    ROWS = 256, ROW_BYTES = 4096, STRIDE = ROW_BYTES + 4088, SOURCE_PHASE = 0x598,
    PRIMARY_LOCAL = 0x13f0, PRIMARY_LEN = 0xff8fffff,
    NEXT_LOCAL = 0xf00, NEXT_WORDS = 16, NEXT_BYTES = 4 * NEXT_WORDS,
    ENTRY_PC = 0x780, BREAK_PC = 0x7f4, QUIET_PC = 0x800,
    CODE_WORDS = (QUIET_PC - ENTRY_PC) / 4 + 2,
    BREAK_WORD = 0x0183018d, SENTINEL = 0xdeadface, GUARD = 0x63af5c21, OWNER_ACTIVE = 1,
    CONSUMER_WAIT = 4096, LIMIT = 2000000, SP_MI = 1, DP_MI = 0x20,
    SP_BUSY = SP_STATUS_DMA_BUSY, SP_FULL = SP_STATUS_DMA_FULL, SP_DMA = SP_BUSY | SP_FULL,
#ifdef SP_QUEUE_DEFERRED
    ARMS = 3,
#else
    ARMS = 2,
#endif
};
enum { ARM_QUIET, ARM_BREAK };
enum { BEFORE, FIRST, FIRST_ACK, CONSUMER, SECOND, SECOND_ACK, AFTER_DRAIN, SAMPLES };
enum { RELEASE, FIRST_EDGE, ACK_FIRST, CLEAR_OWNER, RESUME, SECOND_EDGE, ACK_SECOND, PROMOTION, DRAIN, EDGES };
enum {
    SETUP_FAILURE = 1, FIRST_TIMEOUT = 2, SECOND_TIMEOUT = 4, DRAIN_TIMEOUT = 8,
    BAD_IRQ = 16, BAD_PC = 32, BAD_OWNER = 64, BAD_DMA = 128, BAD_PAYLOAD = 256,
};

static volatile uint32_t *const sp_regs = (void *)0xa4040000;
static volatile uint32_t *const sp_pc = (void *)0xa4080000;
static volatile uint32_t *const imem = (void *)0xa4001000;
static volatile uint32_t *const dmem = (void *)0xa4000000;
static volatile const uint32_t *const mi = (void *)0xa4300008;
static volatile uint32_t *const mi_mask = (void *)0xa430000c;

/* Keep the original source phases and gap within an RDRAM device. */
#ifdef SP_QUEUE_DEFERRED
enum { PRIMARY_BASE = 0x420800, SECONDARY_BASE = 0x420140 };
#else
enum { PRIMARY_BASE = 0x41f800, SECONDARY_BASE = 0x41f580 };
#endif
#define primary_buffer (*(uint32_t (*)[(SOURCE_PHASE + (ROWS - 1) * STRIDE + ROW_BYTES) / 4]) \
    (uintptr_t)(0x80000000u | PRIMARY_BASE))
_Static_assert(PRIMARY_BASE + sizeof primary_buffer < ACCU_EXPANSION_FIXTURE_END, "Queued transfer fits in expansion RAM");
#define secondary_buffer (*(uint32_t (*)[NEXT_WORDS])(uintptr_t)(0x80000000u | SECONDARY_BASE))
_Static_assert(SECONDARY_BASE + sizeof secondary_buffer <= PRIMARY_BASE, "Queued sources must not overlap");
static volatile uint32_t owner;

struct interval {
    uint32_t lo, hi;
};
struct sample {
    uint32_t lo, mi, cause, status, dram_lo, local, dram_hi, read_len, write_len, pc, owner, hi;
};
struct arm {
    uint32_t failed, opcode, primary, secondary;
    struct interval edge[EDGES];
    struct sample point[SAMPLES];
    uint32_t imem_errors, guards[2], payload[NEXT_WORDS];
};
struct sp_queued_irq_break_report {
    uint32_t magic, version, ready, started;
    uint32_t vi_control, dpc_status, ai_len, mi_mask;
    struct arm arm[ARMS];
#ifdef SP_QUEUE_DEFERRED
    struct queue_trace {
        uint32_t count;
        struct queue_step {
            struct interval tick;
            uint32_t action, event, latched_owner, owner_before, owner_after, depth_before, depth_after;
        } steps[4];
    } queues[ARMS];
#endif
};
#define report (*(struct sp_queued_irq_break_report *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof report <= ACCU_probe_packet_BYTES, "Probe packet scratch capacity");

#ifdef SP_QUEUE_DEFERRED
_Static_assert(sizeof report == 1976, "Deferred SP queue IRQ USB packet layout");
#else
_Static_assert(sizeof report == 1032, "SP queue IRQ USB packet layout");
#endif

static void fence(void)
{
    __asm__ volatile("sync" ::: "memory");
}

static uint32_t phys(const void *p)
{
    return (uintptr_t)p & 0x007fffff;
}

static uint32_t payload_word(unsigned i)
{
    return 0x63199000u + i;
}

static void stage(struct arm *r, unsigned mode, uint32_t program[CODE_WORDS])
{
    uint32_t instructions[CODE_WORDS] = {
        0x340113f0, 0x40810000,                        /* SP_MEM_ADDR = 13F0 */
        0x3c010000, 0x34210000, 0x40810800,           /* primary source */
        0x3c01ff8f, 0x3421ffff, 0x40811000,           /* SP_RD_LEN = FF8FFFFF */
        0x34010f00, 0x40810000,                        /* queue a 64-byte DMEM read */
        0x3c010000, 0x34210000, 0x40810800,
        0x3401003f, 0x40811000,
        0x34015010, 0x40812000,                        /* SIG1, SIG2 and explicit MI.SP */
        0x40032000, 0x30631000, 0x1060fffd, 0,       /* wait for CPU SIG5 */
        0x3c010008, 0x40812000,                        /* clear SIG5 */
        [(BREAK_PC - ENTRY_PC) / 4] = mode == ARM_BREAK ? BREAK_WORD : 0,
        [(0x7f8 - ENTRY_PC) / 4] = 0x34010002,
        [(0x7fc - ENTRY_PC) / 4] = 0x40812000,        /* matched quiet HALT */
    };
    r->primary = phys(primary_buffer + SOURCE_PHASE / 4);
    r->secondary = phys(secondary_buffer);
    instructions[2] |= r->primary >> 16;
    instructions[3] |= r->primary & 0xffff;
    instructions[10] |= r->secondary >> 16;
    instructions[11] |= r->secondary & 0xffff;
    memcpy(program, instructions, sizeof instructions);

    /* The incoming rows preserve this private program while they overwrite IMEM. */
    memset(primary_buffer, 0, sizeof primary_buffer);
    for (unsigned row = 0; row < ROWS; ++row) {
        uint32_t *copy = primary_buffer + (SOURCE_PHASE + row * STRIDE) / 4;
        for (unsigned i = 0; i < CODE_WORDS; ++i) {
            unsigned offset = (ENTRY_PC + 4 * i - PRIMARY_LOCAL) & 0xfff;
            copy[offset / 4] = program[i];
        }
    }
    data_cache_hit_writeback(primary_buffer, sizeof primary_buffer);

    for (unsigned i = 0; i < CODE_WORDS; ++i)
        imem[ENTRY_PC / 4 + i] = program[i];
    volatile uint32_t *const local = dmem + NEXT_LOCAL / 4;
    local[-1] = local[NEXT_WORDS] = GUARD;
    for (unsigned i = 0; i < NEXT_WORDS; ++i) {
        secondary_buffer[i] = payload_word(i);
        local[i] = SENTINEL;
    }
    data_cache_hit_writeback(secondary_buffer, sizeof secondary_buffer);
    owner = OWNER_ACTIVE;
    fence();
    r->opcode = imem[BREAK_PC / 4];
}

static struct sample sample(uint32_t origin)
{
    struct sample s;
    s.lo = TICKS_READ() - origin;
    s.mi = *mi;
    s.cause = C0_CAUSE();
    s.status = sp_regs[4];
    s.dram_lo = sp_regs[1];
    s.local = sp_regs[0];
    s.dram_hi = sp_regs[1];
    s.read_len = sp_regs[2];
    s.write_len = sp_regs[3];
    s.pc = *sp_pc;
    s.owner = owner;
    s.hi = TICKS_READ() - origin;
    return s;
}

static bool wait_for(struct interval *edge, volatile const uint32_t *reg, uint32_t mask,
                     uint32_t want, uint32_t origin)
{
    for (;;) {
        uint32_t before = TICKS_READ() - origin;
        if ((*reg & mask) == want) {
            edge->hi = TICKS_READ() - origin;
            return true;
        }
        edge->lo = before;

        if (before >= LIMIT)
            return false;
    }
}

static void sp_command(struct interval *edge, uint32_t command, uint32_t origin)
{
    edge->lo = TICKS_READ() - origin;
    sp_regs[4] = command;
    fence();
    edge->hi = TICKS_READ() - origin;
}

#ifdef SP_QUEUE_DEFERRED
enum { POST = 1, RECEIVE };
struct message { uint32_t event, owner; };
struct queue {
    unsigned read, written;
    struct message messages[2];
    struct queue_trace *trace;
};

static void post_event(struct queue *queue, unsigned event, const struct sample *irq, uint32_t origin)
{
    if (!(irq->mi & SP_MI))
        return;

    struct queue_step *step = &queue->trace->steps[queue->trace->count++];
    step->tick.lo = TICKS_READ() - origin;
    step->action = POST;
    step->event = event;
    step->latched_owner = irq->owner;
    step->owner_before = owner;
    step->depth_before = queue->written - queue->read;
    queue->messages[queue->written++] = (struct message){event, irq->owner};
    step->depth_after = queue->written - queue->read;
    step->owner_after = owner;
    step->tick.hi = TICKS_READ() - origin;
}

static void receive_events(struct queue *queue, struct interval *clear_owner, uint32_t origin)
{
    while (queue->read < queue->written) {
        struct queue_step *step = &queue->trace->steps[queue->trace->count++];
        step->tick.lo = TICKS_READ() - origin;
        step->action = RECEIVE;
        step->owner_before = owner;
        step->depth_before = queue->written - queue->read;
        struct message message = queue->messages[queue->read++];
        step->event = message.event;
        step->latched_owner = message.owner;

        if (step->owner_before == OWNER_ACTIVE) {
            clear_owner->lo = TICKS_READ() - origin;
            owner = 0;
            fence();
            clear_owner->hi = TICKS_READ() - origin;
        }
        step->owner_after = owner;
        step->depth_after = queue->written - queue->read;
        step->tick.hi = TICKS_READ() - origin;
    }
}

static bool measure(struct arm *r, unsigned mode, bool defer, struct queue_trace *trace)
#else
static bool measure(struct arm *r, unsigned mode)
#endif
{
    if ((sp_regs[4] & (SP_STATUS_HALTED | SP_DMA)) != SP_STATUS_HALTED) {
        r->failed = SETUP_FAILURE;
        return false;
    }
    sp_regs[4] = 0x00aaaaae;  /* Clear signals and IRQ, halt, clear BROKE, and clear single step. */
    fence();
    uint32_t program[CODE_WORDS];
    stage(r, mode, program);
    *sp_pc = ENTRY_PC;
    sp_regs[4] = (1u << 8) | (1u << 10) | (1u << 16) | (1u << 18) | (1u << 24);
    fence();

    const uint32_t origin = TICKS_READ();
    r->point[BEFORE] = sample(origin);
    sp_command(&r->edge[RELEASE], SP_WSTATUS_CLEAR_HALT, origin);
    r->edge[FIRST_EDGE].lo = r->edge[RELEASE].lo;
    if (!wait_for(&r->edge[FIRST_EDGE], mi, SP_MI, SP_MI, origin)) {
        r->failed = FIRST_TIMEOUT;
        goto recover;
    }
    r->point[FIRST] = sample(origin);
    sp_command(&r->edge[ACK_FIRST], SP_WSTATUS_CLEAR_INTR, origin);
    r->point[FIRST_ACK] = sample(origin);
#ifdef SP_QUEUE_DEFERRED
    struct queue queue = {.trace = trace};
    post_event(&queue, 1, &r->point[FIRST], origin);
#endif
    while (TICKS_READ() - origin - r->edge[ACK_FIRST].hi < CONSUMER_WAIT) {}
#ifdef SP_QUEUE_DEFERRED
    if (!defer)
        receive_events(&queue, &r->edge[CLEAR_OWNER], origin);
#else
    r->edge[CLEAR_OWNER].lo = TICKS_READ() - origin;
    owner = 0;
    fence();
    r->edge[CLEAR_OWNER].hi = TICKS_READ() - origin;
#endif
    r->point[CONSUMER] = sample(origin);
    sp_command(&r->edge[RESUME], SP_WSTATUS_SET_SIG5, origin);
    r->edge[SECOND_EDGE].lo = r->edge[RESUME].lo;

    if (!(mode == ARM_BREAK ? wait_for(&r->edge[SECOND_EDGE], mi, SP_MI, SP_MI, origin)
                           : wait_for(&r->edge[SECOND_EDGE], &sp_regs[4], SP_STATUS_HALTED, SP_STATUS_HALTED, origin))) {
        r->failed = SECOND_TIMEOUT;
        goto recover;
    }
    r->point[SECOND] = sample(origin);
    sp_command(&r->edge[ACK_SECOND], SP_WSTATUS_CLEAR_INTR, origin);
    r->point[SECOND_ACK] = sample(origin);
#ifdef SP_QUEUE_DEFERRED
    post_event(&queue, 2, &r->point[SECOND], origin);
    receive_events(&queue, &r->edge[CLEAR_OWNER], origin);
#endif
    r->edge[PROMOTION].lo = r->edge[ACK_SECOND].lo;

    if (!wait_for(&r->edge[PROMOTION], &sp_regs[4], SP_FULL, 0, origin)) {
        r->failed = DRAIN_TIMEOUT;
        goto recover;
    }
    r->edge[DRAIN].lo = r->edge[PROMOTION].lo;
    if (!wait_for(&r->edge[DRAIN], &sp_regs[4], SP_DMA, 0, origin)) {
        r->failed = DRAIN_TIMEOUT;
        goto recover;
    }
    r->point[AFTER_DRAIN] = sample(origin);
    /* CPU local-memory reads follow drain so they cannot grant or stall an active parcel. */
    for (unsigned i = 0; i < CODE_WORDS; ++i)
        r->imem_errors += imem[ENTRY_PC / 4 + i] != program[i];
    volatile const uint32_t *const local = dmem + NEXT_LOCAL / 4;
    r->guards[0] = local[-1];
    r->guards[1] = local[NEXT_WORDS];
    for (unsigned i = 0; i < NEXT_WORDS; ++i)
        r->payload[i] = local[i];
    return true;

recover:
    sp_regs[4] = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_INTR;
    fence();
    return false;
}

static bool primary_cursor(uint32_t address, uint32_t base)
{
    const uint32_t offset = address - base;
    return offset / STRIDE < ROWS && offset % STRIDE < ROW_BYTES;
}

#ifdef SP_QUEUE_DEFERRED
/* Establish that the second request was queued before interpreting the BREAK
 * interrupt. Serial transfers can leave the same payload and final idle status. */
static bool valid_queue(const struct arm *r, const struct queue_trace *trace, bool breaks, bool defer)
{
    const uint32_t post_first[] = {POST, 1, 1, 1, 1, 0, 1};
    const uint32_t post_second[] = {POST, 2, defer, defer, defer, defer, 1 + defer};
    const uint32_t get_first[] = {RECEIVE, 1, 1, 1, 0, 1 + (defer && breaks), defer && breaks};
    const uint32_t get_second[] = {RECEIVE, 2, defer, 0, 0, 1, 0};
    const uint32_t *const expected[] = {
        post_first, defer && breaks ? post_second : get_first,
        defer ? get_first : post_second, get_second
    };

    if (trace->count != (breaks ? 4u : 2u))
        return false;
    uint32_t previous = 0;
    for (unsigned i = 0; i < trace->count; ++i) {
        const struct queue_step *step = &trace->steps[i];
        if (memcmp(&step->action, expected[i], sizeof post_first) ||
            previous > step->tick.lo || step->tick.lo > step->tick.hi || !step->tick.hi)
            return false;
        previous = step->tick.hi;

        if (step->action == POST) {
            const unsigned point = step->event == 1 ? FIRST : SECOND;
            const unsigned edge = step->event == 1 ? FIRST_EDGE : SECOND_EDGE;
            if (r->edge[edge].hi > r->point[point].lo ||
                r->point[point].hi > r->edge[edge + 1].lo ||
                r->edge[edge + 1].hi > r->point[point + 1].lo ||
                r->point[point + 1].hi > step->tick.lo)
                return false;
        } else if (step->event == 1) {
            if (step->tick.lo > r->edge[CLEAR_OWNER].lo ||
                r->edge[CLEAR_OWNER].hi > step->tick.hi ||
                (defer ? step->tick.lo < r->point[SECOND_ACK].hi : step->tick.hi > r->point[CONSUMER].lo))
                return false;
        }
    }
    return previous <= r->edge[PROMOTION].hi;
}
#endif

static unsigned score(const struct arm *r, bool breaks, bool defer)
{
    if (r->failed)
        return r->failed;
    unsigned failed = 0;
    const struct sample *before = &r->point[BEFORE], *done = &r->point[AFTER_DRAIN];
    for (unsigned i = 0; i < EDGES; ++i)
        if (!r->edge[i].hi || r->edge[i].lo > r->edge[i].hi)
            failed |= SETUP_FAILURE;

    for (unsigned i = 0; i < SAMPLES; ++i) {
        const struct sample *s = &r->point[i];
        if (!s->hi || s->lo > s->hi)
            failed |= SETUP_FAILURE;
        const bool raised = i == FIRST || (i == SECOND && breaks);
        if (!!(s->mi & SP_MI) != raised || !!(s->cause & 0x400) != raised)
            failed |= BAD_IRQ;
        if (s->owner != (defer ? i != AFTER_DRAIN : i <= FIRST_ACK))
            failed |= BAD_OWNER;

        if (i != BEFORE) {
            const unsigned halt = i < SECOND ? 0 : breaks ? 3 : 1;
            if ((s->status & 0x343) != (0x340 | halt))
                failed |= BAD_PC;
        }
        if (i > BEFORE && i < AFTER_DRAIN &&
            ((s->status & SP_DMA) != SP_DMA || !(s->local & 0x1000) ||
             !primary_cursor(s->dram_lo, r->primary) || !primary_cursor(s->dram_hi, r->primary) ||
             s->dram_lo > s->dram_hi))
            failed |= BAD_DMA;
    }

    if (r->edge[ACK_FIRST].hi + CONSUMER_WAIT > r->edge[defer ? RESUME : CLEAR_OWNER].lo ||
        r->edge[RESUME].lo > r->edge[SECOND_EDGE].hi ||
        (defer ? r->edge[ACK_SECOND].hi > r->edge[CLEAR_OWNER].lo ||
                 r->edge[SECOND_EDGE].hi > r->edge[ACK_SECOND].lo
               : r->edge[CLEAR_OWNER].hi > r->edge[RESUME].lo))
        failed |= BAD_OWNER;
    /* Quiet HALT can stop at the start of its landing pad or after either
       of its two NOPs while IMEM DMA is active. BREAK has a precise PC. */
    const bool stopped = breaks ? done->pc == BREAK_PC + 4 :
                         done->pc == QUIET_PC || done->pc == QUIET_PC + 4 ||
                         done->pc == QUIET_PC + 8;
    if (r->opcode != (breaks ? BREAK_WORD : 0) || before->pc != ENTRY_PC ||
        !stopped || r->point[SECOND].pc != done->pc)
        failed |= BAD_PC;
    if (((before->status | done->status) & SP_DMA) ||
        r->point[FIRST].dram_hi >= r->point[SECOND].dram_lo ||
        done->dram_lo != r->secondary + NEXT_BYTES || done->dram_hi != done->dram_lo ||
        done->local != NEXT_LOCAL + NEXT_BYTES || done->read_len != 0xff8 || done->write_len != 0xff8)
        failed |= BAD_DMA;

    if (r->imem_errors || r->guards[0] != GUARD || r->guards[1] != GUARD)
        failed |= BAD_PAYLOAD;
    for (unsigned word = 0; word < NEXT_WORDS; ++word)
        if (r->payload[word] != payload_word(word))
            failed |= BAD_PAYLOAD;
    return failed;
}

static void test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (get_memory_size() != 0x800000u) {
        accu_skip(result, ACCU_SKIP_EXPANSION);
        return;
    }

    if (!accu_probe_claim_sp_video(result))
        return;
    if (!accu_probe_quiet_ntsc_video()) {
        accu_exact(result, SETUP_FAILURE, 0);
        return;
    }
    memset(&report, 0, sizeof report);
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    report.magic = 0x51535032;
#ifdef SP_QUEUE_DEFERRED
    report.version = 2;
#else
    report.version = 1;
#endif
    report.vi_control = *(volatile const uint32_t *)0xa4400000;
    report.dpc_status = *(volatile const uint32_t *)0xa410000c;
    report.ai_len = *(volatile const uint32_t *)0xa4500004;
    report.mi_mask = *mi_mask;

    if (!(report.vi_control & 3) && !(report.dpc_status & 0x740) && !report.ai_len && !(*mi & (SP_MI | DP_MI))) {
        *mi_mask = 0x556;  /* Enable only MI.SP for the IP2 observation. */
        fence();
        for (unsigned i = 0; i < ARMS; ++i) {
#ifdef SP_QUEUE_DEFERRED
            const unsigned mode = i == ARMS - 1 ? ARM_QUIET : ARM_BREAK;
            ++report.started;
            if (!measure(&report.arm[i], mode, i != 0, &report.queues[i]))
                break;
#else
            unsigned mode = i == 0 ? ARM_BREAK : ARM_QUIET;
            ++report.started;
            if (!measure(&report.arm[i], mode))
                break;
#endif
        }

        uint32_t restore = 0;
        for (unsigned bit = 0; bit < 6; ++bit)
            restore |= (report.mi_mask & (1u << bit) ? 2u : 1u) << (2 * bit);
        *mi_mask = restore;
        fence();
    }
    data_cache_hit_writeback(&report, sizeof report);
    report.ready = 1;
    data_cache_hit_writeback(&report, 16);

    data_cache_hit_writeback(&report, sizeof report);
    accu_probe_capture(PROBE_ID, &report, sizeof report);
    uint32_t failed = report.started != ARMS ? SETUP_FAILURE : 0;
    for (unsigned i = 0; i < report.started; ++i) {
        const struct arm *arm = &report.arm[i];
#ifdef SP_QUEUE_DEFERRED
        const bool breaks = i < ARMS - 1, defer = i != 0;
        if (!arm->failed && !valid_queue(arm, &report.queues[i], breaks, defer))
            failed |= BAD_OWNER;
#else
        const bool breaks = i == 0, defer = false;
#endif
        failed |= score(arm, breaks, defer);
    }

    accu_exact(result, failed, 0);
}
