/* The CPU starts a 2 KiB RDRAM -> IMEM read, then releases the RSP to
 * queue a second read into DMEM. See sp_cpu_queue_work.inc for the
 * producer and opcode() for the instructions enabled in each trial.
 *
 * #1429 (sp.cpu-queue) asks whether the RSP can queue a read behind
 * four shapes of CPU transfer. The control leaves the queue slot empty.
 *
 * #1430 (sp.incoming-full, ACCU64_INCOMING_FULL) always fills that slot.
 * Can the RSP redirect the queued read, or change the addresses the next
 * read will use, by writing registers while FULL? We check the first
 * question after BREAK and the second with a fresh RD_LEN write alone.
 * Both reads must use the original address pair.
 */

#define FIXTURE_BUFFER(name) ACCU_PROBE_BUFFER(name)
#define FIXTURE_CLEAR(name) ACCU_PROBE_CLEAR_BUFFERS(name)

#include "probe_devices.h"
#include "probe_capture.h"
#include "rdram_fixtures.h"

#include <rdk.h>
#include <stdint.h>

#include "../../tests/sp_cpu_queue/layout.h"

enum {
    MAGIC = 0x53435131, VISITS = 2, BINARY = 2,
    PRIMARY_WORDS = 512, WATCHED = 0x7f8, RESULT_WORDS = 16,
    LIMIT = 5000000, MI_SP = 1, IP2 = 0x400, SETUP = 1, BREAK_TIMEOUT = 2,
    BAD_RESULT = 8,
    LOCAL_GUARD = 1, PRIMARY_DATA = 2, NEXT_DATA = 4, NEXT_SOURCE = 8,
};

#ifdef ACCU64_INCOMING_FULL
enum { VERSION = 2, SHAPES = 1, ARMS = 3, NEXT_WORDS = 16, REUSE_TIMEOUT = 4,
       TRIAL_BYTES = 484, PACKET_BYTES = 5880, ADDRESS_ONLY = 1, THIRD_OFFER = 2 };
typedef unsigned arm_t;
#else
enum { VERSION = 1, SHAPES = 4, ARMS = 2, NEXT_WORDS = 24, TRIAL_BYTES = 156, PACKET_BYTES = 5072 };
typedef bool arm_t;
#endif
#define FIFO (SP_STATUS_DMA_BUSY | SP_STATUS_DMA_FULL)
#define GUARD UINT32_C(0x9c5b7dd3)

static volatile uint32_t *const sp = (void *)0xa4040000u, *const pc = (void *)0xa4080000u;
static volatile uint32_t *const dmem = (void *)0xa4000000u, *const imem = (void *)0xa4001000u;
static volatile uint32_t *const mi = (void *)0xa4300008u, *const vi = (void *)0xa4400000u;
static volatile const uint32_t *const dp = (void *)0xa410000cu;
static volatile const uint32_t *const ai = (void *)0xa4500000u;
static volatile const uint32_t *const pi = (void *)0xa4600010u, *const si = (void *)0xa4800018u;
extern const uint32_t producer[], producer_end[], offer_mem[], offer_dram[], offer_len[], after_break[];

/* These SP_RD_LEN values encode rows minus one in bits 12..19 and
 * bytes per row minus one in bits 0..11. Hardware rounds each row up
 * to eight-byte units. All four shapes fill the same 2 KiB without gaps. */
static const uint32_t lengths[SHAPES] = {
    0x000ff000, /* 256 rows of 8 bytes */
#ifndef ACCU64_INCOMING_FULL
    0x0001f038, /* 32 rows of 64 bytes */
    0x000031f8, /* 4 rows of 512 bytes */
    0x000007f8, /* 1 row of 2048 bytes */
#endif
};

static _Alignas(2048) uint32_t source[PRIMARY_WORDS] FIXTURE_BUFFER(PROBE_WORKSPACE);
static _Alignas(64) uint32_t successor[NEXT_WORDS] FIXTURE_BUFFER(PROBE_WORKSPACE);
#ifdef ACCU64_INCOMING_FULL
extern const uint32_t rewrite_mem[], rewrite_dram[], third_len[];
static _Alignas(64) uint32_t alternate[NEXT_WORDS] FIXTURE_BUFFER(PROBE_WORKSPACE);
#endif

struct bracket { uint32_t lo, hi; };
struct owner { uint32_t status, full, busy, mem, dram, rd, wr; };

struct trial {
    uint32_t failed;
    struct bracket issue, release, load, irq;
    uint32_t value, cause, raw_mi, ack, ack_cause, pc, done, guards, status_after_load;
    struct owner rsp[2], terminal;
#ifdef ACCU64_INCOMING_FULL
    struct owner rewritten, reused;
    struct bracket reuse;
    uint32_t reuse_mi, reuse_guards;
    uint32_t queued_data[2][RESULT_WORDS], reused_data[2][RESULT_WORDS];
#endif
};

struct sp_cpu_queue_report {
    uint32_t magic, version, ready, tv, failed, completed, source, successor,
             retired_pc, watched, expected, initial[5], lengths[SHAPES];
#ifdef ACCU64_INCOMING_FULL
    uint32_t alternate;
#endif
    struct trial trials[VISITS][SHAPES][BINARY][ARMS];
};
#define report (*(struct sp_cpu_queue_report *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof report <= ACCU_probe_packet_BYTES, "Probe packet scratch capacity");
_Static_assert(sizeof(struct owner) == 28 && sizeof(struct trial) == TRIAL_BYTES, "Owner and row layout");
_Static_assert(sizeof report == PACKET_BYTES, "USB layout");

static void fence(void)
{
    __asm__ volatile("sync" ::: "memory");
}

static uint32_t tag(unsigned i)
{
    return 0x67b53ea4u ^ (i * 0x01047925u);
}

static uint32_t next_tag(unsigned i)
{
    return 0x42e8b169u ^ (i * 0x31458d79u);
}

/* A zero instruction is a NOP. Keep the producer's snapshots and BREAK
 * at the same instruction offsets as we enable different register writes. */
static uint32_t opcode(const uint32_t *p, arm_t arm)
{
#ifdef ACCU64_INCOMING_FULL
    /* #1430 always queues the 64-byte successor. Arm 0 stops there.
     * ADDRESS_ONLY writes an alternate address pair while FULL.
     * THIRD_OFFER also writes RD_LEN to request eight more bytes. */
    const bool address_write = p == rewrite_mem || p == rewrite_dram;
    return (address_write && arm < ADDRESS_ONLY) ||
           (p == third_len && arm < THIRD_OFFER) ? 0 : *p;
#else
    /* #1429 replaces all three offer writes in the control. */
    return !arm && (p == offer_mem || p == offer_dram || p == offer_len) ? 0 : *p;
#endif
}

static void stage(arm_t arm)
{
    for (const uint32_t *p = producer; p < producer_end; ++p)
        imem[ENTRY / 4 + (p - producer)] = opcode(p, arm);

    /* WATCHED is the first word of the primary's last eight-byte beat.
     * A CPU read before that beat becomes visible would see GUARD. */
    imem[WATCHED / 4] = GUARD;
    imem[0xff0 / 4] = GUARD;
    for (unsigned i = DMEM_TARGET / 4 - 1; i <= DMEM_TARGET / 4 + RESULT_WORDS; ++i)
        dmem[i] = GUARD;
    dmem[IN_SOURCE / 4] = report.successor;
#ifdef ACCU64_INCOMING_FULL
    for (unsigned i = OTHER_TARGET / 4 - 1; i <= OTHER_TARGET / 4 + RESULT_WORDS; ++i)
        dmem[i] = GUARD;
    dmem[IN_OTHER_SOURCE / 4] = report.alternate;
#endif

    for (unsigned i = OUT_BEFORE / 4; i <= OUT_DONE / 4; ++i)
        dmem[i] = 0;

    *pc = ENTRY;
    sp[4] = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR |
            SP_WSTATUS_CLEAR_SSTEP | SP_WSTATUS_SET_INTR_BREAK;
    fence();
}

static struct owner mailbox_owner(unsigned offset)
{
    const volatile uint32_t *p = dmem + offset / 4;
    return (struct owner){p[0], p[1], p[2], p[3], p[4], p[5], p[6]};
}

static void verify_data(struct trial *t, arm_t arm)
{
    const volatile uint32_t *const input = UncachedAddr(source);
    const volatile uint32_t *const next = UncachedAddr(successor);

    for (unsigned i = 0; i < PRIMARY_WORDS; ++i)
        if (imem[i] != tag(i) || input[i] != tag(i))
            t->guards |= PRIMARY_DATA;
    for (unsigned i = 0; i < NEXT_WORDS; ++i)
        if (next[i] != next_tag(i))
            t->guards |= NEXT_SOURCE;
#ifdef ACCU64_INCOMING_FULL
    /* Save both destinations before reuse() can change them. The original
     * and alternate source patterns are distinct even at equal offsets. */
    const volatile uint32_t *const other = UncachedAddr(alternate);
    for (unsigned i = 0; i < RESULT_WORDS; ++i) {
        t->queued_data[0][i] = dmem[DMEM_TARGET / 4 + i];
        t->queued_data[1][i] = dmem[OTHER_TARGET / 4 + i];
        if (other[i] != next_tag(i + 32))
            t->guards |= NEXT_SOURCE;
    }
    if (dmem[OTHER_TARGET / 4 - 1] != GUARD || dmem[OTHER_TARGET / 4 + RESULT_WORDS] != GUARD)
        t->guards |= LOCAL_GUARD;
#else
    /* #1429 packs two 32-byte rows into DMEM. The second row skips
     * four source words in RDRAM. The NOP control must leave all guards. */
    for (unsigned i = 0; i < RESULT_WORDS; ++i) {
        const unsigned index = i < 8 ? i : i + 4;
        if (dmem[DMEM_TARGET / 4 + i] != (arm ? next_tag(index) : GUARD))
            t->guards |= NEXT_DATA;
    }
#endif

    for (const uint32_t *p = producer; p < producer_end; ++p)
        if (imem[ENTRY / 4 + (p - producer)] != opcode(p, arm))
            t->guards |= LOCAL_GUARD;
    if (imem[0xff0 / 4] != GUARD || dmem[DMEM_TARGET / 4 - 1] != GUARD ||
        dmem[DMEM_TARGET / 4 + RESULT_WORDS] != GUARD)
        t->guards |= LOCAL_GUARD;
}

#ifdef ACCU64_INCOMING_FULL
/* #1430. A correct 64-byte payload proves which addresses the queued
 * transfer used. It cannot tell us whether the writes while FULL changed
 * the address registers saved for a future transfer. Change the first
 * eight bytes of both sources to make that second question observable. */
static void reuse(struct trial *t, uint32_t origin)
{
    volatile uint32_t *const next = UncachedAddr(successor);
    volatile uint32_t *const other = UncachedAddr(alternate);
    for (unsigned i = 0; i < 2; ++i) {
        next[i] = next_tag(i + 64);
        other[i] = next_tag(i + 96);
    }
    fence();

    t->reuse.lo = TICKS_READ() - origin;
    /* Write RD_LEN only. The RSP remains halted after BREAK. */
    sp[2] = 7;
    fence();
    while (sp[4] & FIFO) {
        if (TICKS_READ() - origin - t->reuse.lo >= LIMIT) {
            t->failed = REUSE_TIMEOUT;
            return;
        }
    }
    t->reuse.hi = TICKS_READ() - origin;

    t->reused = (struct owner){sp[4], sp[5], sp[6], sp[0], sp[1], sp[2], sp[3]};
    t->reuse_mi = mi[0];
    for (unsigned i = 0; i < RESULT_WORDS; ++i) {
        t->reused_data[0][i] = dmem[DMEM_TARGET / 4 + i];
        t->reused_data[1][i] = dmem[OTHER_TARGET / 4 + i];
    }
    t->reuse_guards = (dmem[DMEM_TARGET / 4 - 1] != GUARD) +
                      (dmem[DMEM_TARGET / 4 + RESULT_WORDS] != GUARD) +
                      (dmem[OTHER_TARGET / 4 - 1] != GUARD) +
                      (dmem[OTHER_TARGET / 4 + RESULT_WORDS] != GUARD);

    /* Restore both RDRAM inputs for the next trial. */
    for (unsigned i = 0; i < 2; ++i) {
        next[i] = next_tag(i);
        other[i] = next_tag(i + 32);
    }
    fence();
}
#endif

static void measure(struct trial *t, unsigned shape, bool load, arm_t arm)
{
    stage(arm);
    if (C0_CAUSE() & IP2) {
        t->failed = SETUP;
        return;
    }

    /* Start the CPU-owned read into IMEM offsets 0..0x7ff. The RSP
     * executes above it at ENTRY (0x900) and writes its samples to DMEM. */
    sp[0] = 0x1000;
    sp[1] = report.source;
    fence();
    const uint32_t origin = TICKS_READ();
    sp[2] = lengths[shape];
    fence();
    t->issue = (struct bracket){0, TICKS_READ() - origin};

    t->release.lo = TICKS_READ() - origin;
    sp[4] = SP_WSTATUS_CLEAR_HALT;
    fence();
    t->release.hi = TICKS_READ() - origin;

    /* One observer reads IMEM before polling. The other goes straight
     * to Cause.IP2. Both must see the same DMA and interrupt outcome. */
    if (load) {
        /* Keep the dependent consume inside the Count bracket. */
        uint32_t lo, hi, value;
        __asm__ volatile(
            "mfc0 %0,$9\n\tlw %2,0(%3)\n\tor %2,%2,$zero\n\tmfc0 %1,$9\n\tnop\n\tnop"
            : "=&r"(lo), "=&r"(hi), "=&r"(value) : "r"(imem + WATCHED / 4) : "memory");
        t->load = (struct bracket){lo - origin, hi - origin};
        t->value = value;
        t->status_after_load = sp[4];
    }

    /* BREAK raises MI.SP. Bracket its arrival on IP2 between the last
     * negative poll and the first positive one, then check MI directly. */
    uint32_t previous = t->release.lo;
    do {
        const uint32_t before = TICKS_READ() - origin;
        t->cause = C0_CAUSE();
        if (t->cause & IP2) {
            t->irq = (struct bracket){previous, TICKS_READ() - origin};
            break;
        }
        previous = before;
    } while (previous < LIMIT);

    if (!t->irq.hi) {
        t->failed = BREAK_TIMEOUT;
        return;
    }

    t->raw_mi = mi[0];
    t->pc = *pc;
    t->terminal = (struct owner){sp[4], sp[5], sp[6], sp[0], sp[1], sp[2], sp[3]};

    sp[4] = SP_WSTATUS_CLEAR_INTR;
    fence();
    t->ack = mi[0];
    t->ack_cause = C0_CAUSE();

    /* The RSP saved these samples while the primary was active. The
     * CPU's terminal sample above was taken after both slots drained. */
    t->rsp[0] = mailbox_owner(OUT_BEFORE);
    t->rsp[1] = mailbox_owner(OUT_AFTER);
    t->done = dmem[OUT_DONE / 4];
    verify_data(t, arm);
#ifdef ACCU64_INCOMING_FULL
    t->rewritten = mailbox_owner(OUT_REWRITTEN);
    reuse(t, origin);
#endif
}

static bool drained(const struct owner *o, unsigned mem, uint32_t dram, unsigned len)
{
    return o->mem == mem && o->dram == dram && o->rd == len && o->wr == len && !(o->busy | o->full);
}

static bool fifo(const struct owner *o, bool full)
{
    return (o->status & FIFO) == (SP_STATUS_DMA_BUSY | (full ? SP_STATUS_DMA_FULL : 0)) &&
           o->busy == 1 && o->full == (unsigned)full;
}

static bool valid_trial(const struct trial *t, bool load, arm_t arm)
{
    /* At OUT_BEFORE the primary must still own the cursors and the
     * second slot must be free. The length aliases have no skip field
     * set because all primary shapes read contiguous rows. */
    const struct owner *before = &t->rsp[0];
    if (!fifo(before, false) || ((before->mem | before->dram) & 7) ||
        before->mem < 0x1000 || before->mem >= 0x1800 ||
        before->dram < report.source || before->dram >= report.source + 2048 ||
        (before->rd | before->wr) >> 20 ||

        /* BREAK must halt the RSP with both slots empty. MI.SP and IP2
         * must both be asserted before ACK and clear afterwards. */
        t->guards || (t->terminal.status & (FIFO | 3)) != 3 ||
        t->pc != report.retired_pc || t->done != DONE_TAG ||
        !(t->raw_mi & MI_SP) || !(t->cause & IP2) ||
        (t->ack & MI_SP) || (t->ack_cause & IP2) ||

        /* The optional load must return the incoming word at 0x7f8. */
        t->value != (load ? report.expected : 0))
        return false;
#ifdef ACCU64_INCOMING_FULL
    /* #1430 has the same prediction for all three arms. The queue is
     * full on both sides of the rewrite slots. The queued read ends 64
     * bytes past the original pair. Reuse starts back at that pair,
     * so both cursors must now be eight bytes past the start. */
    (void)arm;
    if (!fifo(&t->rsp[1], true) || !fifo(&t->rewritten, true) ||
        !drained(&t->terminal, DMEM_TARGET + 64, report.successor + 64, 0xff8) ||
        !drained(&t->reused, DMEM_TARGET + 8, report.successor + 8, 0xff8) ||
        !t->reuse.hi || (t->reuse_mi & MI_SP) || t->reuse_guards)
        return false;

    /* Only the original window changes. The reuse read replaces its
     * first two words with the fresh tags and preserves the other 14. */
    for (unsigned i = 0; i < RESULT_WORDS; ++i)
        if (t->queued_data[0][i] != next_tag(i) ||
            t->queued_data[1][i] != GUARD ||
            t->reused_data[0][i] != next_tag(i < 2 ? i + 64 : i) ||
            t->reused_data[1][i] != GUARD)
            return false;
    return true;
#else
    /* #1429 expects FULL only when the RSP issued the successor.
     * One 16-byte skip between rows advances RDRAM by 80 bytes while
     * DMEM advances by 64. Without the offer, the primary ends at 0x1800. */
    return fifo(&t->rsp[1], arm) &&
           drained(&t->terminal, arm ? DMEM_TARGET + 64 : 0x1800,
                   arm ? report.successor + 80 : report.source + 2048, arm ? 0x01000ff8 : 0xff8) &&
           t->issue.hi <= t->release.lo && t->release.lo <= t->release.hi &&
           t->release.hi <= t->irq.hi && t->irq.lo <= t->irq.hi &&
           (load ? t->release.hi <= t->load.lo && t->load.lo <= t->load.hi &&
                   t->load.hi <= t->irq.hi : !t->load.lo && !t->load.hi);
#endif
}

static void test(struct accu_result *result)
{
    /* Follow measure() for one CPU launch and the RSP's response.
     * #1429 varies the primary and the queue offer. #1430 varies the
     * writes after admission and adds the RD_LEN-only probe in reuse().
     * valid_trial() checks the saved state for each combination. */
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_sp_video(result))
        return;

    FIXTURE_CLEAR(PROBE_WORKSPACE);
    memset(&report, 0, sizeof report);
    report.magic = MAGIC;
    report.version = VERSION;
    report.tv = get_tv_type();
    report.source = PhysicalAddr(source);
    report.successor = PhysicalAddr(successor);
#ifdef ACCU64_INCOMING_FULL
    report.alternate = PhysicalAddr(alternate);
#endif
    report.retired_pc = ENTRY + (after_break - producer) * 4;
    report.watched = WATCHED;
    report.expected = tag(WATCHED / 4);
    memcpy(report.lengths, lengths, sizeof lengths);

    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    const uint32_t saved_vi = vi[0], saved_mask = mi[1];
    vi[0] = 0;
    fence();

    report.initial[0] = sp[4];
    report.initial[1] = *dp;
    report.initial[2] = ai[3];
    report.initial[3] = ai[1];
    report.initial[4] = *pi | *si;

    if (report.tv != TV_NTSC || (sp[4] & (SP_STATUS_HALTED | FIFO)) != SP_STATUS_HALTED ||
        (*dp & 0x740) || (ai[3] & 0x80000000u) || ai[1] || ((*pi | *si) & 3) ||
        producer_end - producer >= (0xff0 - ENTRY) / 4) {
        report.failed = SETUP;
    } else {
        mi[1] = 0x555;
        mi[1] = 2; /* Leave only SP able to publish Cause.IP2. */

        for (unsigned i = 0; i < PRIMARY_WORDS; ++i)
            source[i] = tag(i);
        for (unsigned i = 0; i < NEXT_WORDS; ++i)
            successor[i] = next_tag(i);
        data_cache_hit_writeback(source, sizeof source);
        data_cache_hit_writeback(successor, sizeof successor);
#ifdef ACCU64_INCOMING_FULL
        for (unsigned i = 0; i < NEXT_WORDS; ++i)
            alternate[i] = next_tag(i + 32);
        data_cache_hit_writeback(alternate, sizeof alternate);
#endif

        /* Reverse the complete schedule on the second visit. Store by
         * shape, observer and arm so each result has the same coordinates
         * in both orders. #1429 collects 32 trials and #1430 collects 12. */
        for (unsigned visit = 0; visit < VISITS && !report.failed; ++visit)
            for (unsigned i = 0; i < SHAPES && !report.failed; ++i)
                for (unsigned j = 0; j < BINARY && !report.failed; ++j)
                    for (unsigned k = 0; k < ARMS && !report.failed; ++k) {
                        const unsigned shape = visit ? SHAPES - 1 - i : i;
                        const bool load = j ^ visit;
#ifdef ACCU64_INCOMING_FULL
                        const arm_t arm = visit ? ARMS - 1 - k : k;
#else
                        const arm_t arm = k ^ visit;
#endif

                        struct trial *const t = &report.trials[visit][shape][load][arm];
                        measure(t, shape, load, arm);
                        report.failed = t->failed;
                        report.completed += !t->failed;
                    }

        sp[4] = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR |
                SP_WSTATUS_CLEAR_INTR_BREAK;
        mi[1] = 0x555;
        uint32_t mask = 0;
        for (unsigned i = 0; i < 6; ++i)
            if (saved_mask & (1u << i))
                mask |= 2u << (2 * i);
        mi[1] = mask;
    }

    vi[0] = saved_vi;
    fence();

    /* Publish the captured rows before grading. Every trial must pass
     * the functional checks. #1429 also checks bracket order. Neither
     * variant scores the elapsed Count values against a timing band. */
    data_cache_hit_writeback(&report, sizeof report);
    report.ready = 1;
    data_cache_hit_writeback(&report, 16);
    data_cache_hit_writeback(&report, sizeof report);
    accu_probe_capture(PROBE_ID, &report, sizeof report);

    unsigned failed = report.failed;
    if (!failed)
        for (unsigned visit = 0; visit < VISITS; ++visit)
            for (unsigned shape = 0; shape < SHAPES; ++shape)
                for (unsigned load = 0; load < BINARY; ++load)
                    for (unsigned arm = 0; arm < ARMS; ++arm)
                        if (!valid_trial(&report.trials[visit][shape][load][arm], load, arm))
                            failed = BAD_RESULT;

    accu_exact(result, failed, 0);
}
