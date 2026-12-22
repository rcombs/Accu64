/* #1426, sp.fifo-address
 *
 * Can an address write redirect a DMA that is already waiting in the SP
 * FIFO? The RSP keeps the first slot busy reading 2 KiB into lower IMEM.
 * It queues an eight-byte write to RDRAM in the second slot, then changes
 * the local address, the RDRAM address, both or neither while FULL is set.
 *
 * Read sp_fifo_address_work.inc for the RSP sequence. The CPU stages the
 * inputs, samples the transfer and checks the result in valid_trial().
 * The original local pair must reach the original RDRAM destination in
 * every case. The tags tell us which bytes moved even while the address
 * registers still describe the first DMA.
 */

#define FIXTURE_BUFFER(name) ACCU_PROBE_BUFFER(name)
#define FIXTURE_CLEAR(name) ACCU_PROBE_CLEAR_BUFFERS(name)

#include "probe_devices.h"
#include "probe_capture.h"
#include "rdram_fixtures.h"

#include <rdk.h>
#include <stdint.h>

#include "../../tests/sp_fifo_address/layout.h"

enum {
    MAGIC = 0x53464131, VISITS = 2, BANKS = 2, MODES = 4, DESTS = 2, WORDS = 8,
    DMEM_LOCAL = 0, IMEM_LOCAL = 0x1ff8, TARGET_WORD = 2, LIMIT = 5000000,
    MI_SP = 1, BAD_SETUP = 1, BAD_DMA_TIMEOUT = 2, BAD_BREAK_TIMEOUT = 4, BAD_RESULT = 8,
};
#define SENTINEL UINT32_C(0x371ec488)
#define LOCAL_GUARD UINT32_C(0x92d5bb07)
#define FIFO_STATE (SP_STATUS_DMA_BUSY | SP_STATUS_DMA_FULL)

static volatile uint32_t *const sp = (void *)0xa4040000u, *const pc = (void *)0xa4080000u;
static volatile uint32_t *const dmem = (void *)0xa4000000u, *const imem = (void *)0xa4001000u;
static volatile uint32_t *const mi = (void *)0xa4300008u, *const vi = (void *)0xa4400000u;
static volatile uint32_t *const dpc = (void *)0xa410000cu;
static volatile uint32_t *const ai = (void *)0xa4500000u;
static volatile uint32_t *const pi = (void *)0xa4600010u, *const si = (void *)0xa4800018u;
extern const uint32_t producer[], producer_end[];

static _Alignas(2048) uint32_t primary[PRIMARY_BYTES / 4] FIXTURE_BUFFER(PROBE_WORKSPACE);
/* Private space for the primary's work extent even if an implementation
 * incorrectly redirects the active DRAM cursor. */
static _Alignas(2048) uint32_t dest[DESTS][PRIMARY_BYTES / 4] FIXTURE_BUFFER(PROBE_WORKSPACE);
static const uint32_t tags[4][2] = {
    {0xd0234567, 0xd089abcd}, /* DMEM 0000 */
    {0xdf234567, 0xdf89abcd}, /* DMEM 0ff8 */
    {0x10234567, 0x1089abcd}, /* IMEM 1000 after the primary read */
    {0x1f234567, 0x1f89abcd}, /* IMEM 1ff8 */
};

struct owner {
    uint32_t status, mem, dram, rd_len, wr_len;
};

struct sample {
    uint32_t lo, hi;
    struct owner owner;
    uint32_t mi, after;
};

struct trial {
    uint32_t failed, release, retired_pc, ack;
    struct owner rsp[3];
    struct sample pending, drained, broke;
    uint32_t pending_words[DESTS][2];
    uint32_t words[DESTS][WORDS];
    uint32_t tail_errors, imem_errors, local_errors, done;
};
_Static_assert(sizeof(struct owner) == 20 && sizeof(struct trial) == 280, "Sample layout");

struct sp_fifo_address_report {
    uint32_t magic, version, ready, failed, tv, completed, primary_addr, dest_addr[DESTS],
             initial_sp, initial_dp, initial_ai_status, initial_ai_len, initial_pi,
             initial_si, spare;
    struct trial trials[VISITS][BANKS][MODES];
};
#define report (*(struct sp_fifo_address_report *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof report <= ACCU_probe_packet_BYTES, "Probe packet scratch capacity");
_Static_assert(sizeof report == 4544, "USB layout");

static void sync_bus(void)
{
    __asm__ volatile("sync" ::: "memory");
}

static uint32_t seed(unsigned side, unsigned i)
{
    return SENTINEL ^ (side << 24) ^ (i * 0x00010421u);
}

static struct owner owner_read(volatile const uint32_t *regs)
{
    const uint32_t status = regs[4];
    return (struct owner){status, regs[0], regs[1], regs[2], regs[3]};
}

static void sample(struct sample *s, uint32_t origin)
{
    s->lo = TICKS_READ() - origin;
    s->owner = owner_read(sp);
    s->mi = *mi;
    s->after = sp[4];
    s->hi = TICKS_READ() - origin;
}

static void stage(unsigned bank, unsigned mode)
{
    /* Use the opposite bank and offset for the proposed replacement.
     * A rewrite could affect just the bank bit or just the low 12 bits.
     * Tag all four combinations so a partial rewrite is visible too. */
    const uint32_t old_mem = bank ? IMEM_LOCAL : DMEM_LOCAL;
    const uint32_t new_mem = bank ? DMEM_LOCAL : IMEM_LOCAL;

    for (unsigned j = 0; j < DESTS; ++j) {
        volatile uint32_t *const out = UncachedAddr(dest[j]);
        for (unsigned i = 0; i < sizeof dest[j] / sizeof *dest[j]; ++i)
            out[i] = seed(j, i);
    }

    /* The producer runs above the incoming data at IMEM offset 0x800.
     * The primary DMA itself supplies the tag at IMEM offset zero. */
    for (unsigned i = 0; i < producer_end - producer; ++i)
        imem[ENTRY / 4 + i] = producer[i];
    imem[0x7f8 / 4] = LOCAL_GUARD;
    imem[0xff0 / 4] = LOCAL_GUARD;
    for (unsigned i = 0; i < 2; ++i) {
        imem[0xff8 / 4 + i] = tags[3][i];
        dmem[i] = tags[0][i];
        dmem[0xff8 / 4 + i] = tags[1][i];
    }
    dmem[2] = LOCAL_GUARD;
    dmem[0xff4 / 4] = LOCAL_GUARD;

    dmem[IN_PRIMARY / 4] = report.primary_addr;
    dmem[IN_OLD_MEM / 4] = old_mem;
    dmem[IN_OLD_DRAM / 4] = report.dest_addr[0];
    dmem[IN_NEW_MEM / 4] = new_mem;
    dmem[IN_NEW_DRAM / 4] = report.dest_addr[1];
    dmem[IN_REWRITE / 4] = mode;
    for (unsigned i = OUT_BEFORE / 4; i <= OUT_DONE / 4; ++i)
        dmem[i] = 0;

    *pc = ENTRY;
    sp[4] = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR |
            SP_WSTATUS_CLEAR_SIG0 | SP_WSTATUS_CLEAR_SIG1 | SP_WSTATUS_CLEAR_SSTEP |
            SP_WSTATUS_SET_INTR_BREAK;
    sync_bus();
}

static void observe_payload(struct trial *t)
{
    for (unsigned j = 0; j < DESTS; ++j) {
        volatile const uint32_t *const out = UncachedAddr(dest[j]);
        for (unsigned i = 0; i < WORDS; ++i)
            t->words[j][i] = out[i];
        for (unsigned i = WORDS; i < sizeof dest[j] / sizeof *dest[j]; ++i)
            t->tail_errors += out[i] != seed(j, i);
    }

    /* Check the entire primary read and the code still running above it.
     * A correct eight-byte result alone would miss collateral writes. */
    for (unsigned i = 0; i < sizeof primary / sizeof *primary; ++i)
        t->imem_errors += imem[i] != primary[i];
    for (unsigned i = 0; i < producer_end - producer; ++i)
        t->local_errors += imem[ENTRY / 4 + i] != producer[i];
    t->local_errors += imem[0xff0 / 4] != LOCAL_GUARD || dmem[2] != LOCAL_GUARD ||
                       dmem[0xff4 / 4] != LOCAL_GUARD;
    for (unsigned i = 0; i < 2; ++i) {
        t->local_errors += imem[0xff8 / 4 + i] != tags[3][i] ||
                           dmem[i] != tags[0][i] || dmem[0xff8 / 4 + i] != tags[1][i];
    }

    /* The RSP saved five registers at each of OUT_BEFORE, OUT_QUEUED
     * and OUT_REWRITTEN. Preserve their order for valid_trial(). */
    for (unsigned i = 0; i < 3; ++i) {
        const unsigned at = (OUT_BEFORE + i * 20) / 4;
        t->rsp[i] = (struct owner){dmem[at], dmem[at + 1], dmem[at + 2],
                                   dmem[at + 3], dmem[at + 4]};
    }
    t->done = dmem[OUT_DONE / 4];
}

static void measure(struct trial *t, unsigned bank, unsigned mode)
{
    stage(bank, mode);

    const uint32_t origin = TICKS_READ();
    sp[4] = SP_WSTATUS_CLEAR_HALT;
    sync_bus();
    t->release = TICKS_READ() - origin;

    const unsigned done_status = SP_STATUS_SIG1 | FIFO_STATE;
    do {
        const uint32_t status = sp[4];

        /* The CPU may catch the write still queued. Recheck BUSY and
         * FULL after reading both destinations so we can tell whether
         * the write could have started during this sample. */
        if (!t->pending.hi && (status & FIFO_STATE) == FIFO_STATE) {
            sample(&t->pending, origin);
            for (unsigned j = 0; j < DESTS; ++j) {
                volatile const uint32_t *const out = UncachedAddr(dest[j]);
                for (unsigned i = 0; i < 2; ++i)
                    t->pending_words[j][i] = out[TARGET_WORD + i];
            }
            t->pending.after = sp[4];
            t->pending.hi = TICKS_READ() - origin;
        }

        /* SIG1 is the producer's drain marker. Wait for both FIFO bits
         * to clear before inspecting the final data. */
        if ((status & done_status) == SP_STATUS_SIG1) {
            sample(&t->drained, origin);
            break;
        }
    } while (TICKS_READ() - origin < LIMIT);

    if (!t->drained.hi) {
        t->failed = BAD_DMA_TIMEOUT;
        return;
    }

    /* The producer waits at the BREAK gate while contents are checked. */
    observe_payload(t);
    sp[4] = SP_WSTATUS_SET_SIG0;
    sync_bus();

    const uint32_t start = TICKS_READ();
    do {
        if (*mi & MI_SP) {
            sample(&t->broke, origin);
            break;
        }
    } while (TICKS_READ() - start < LIMIT);
    if (!t->broke.hi)
        t->failed = BAD_BREAK_TIMEOUT;

    t->retired_pc = *pc;
    sp[4] = SP_WSTATUS_CLEAR_INTR;
    sync_bus();
    t->ack = *mi;
}

static bool valid_trial(const struct trial *t, unsigned bank)
{
    /* Before WR_LEN only the primary is active. Both later snapshots
     * must show a full queue, with aligned cursors still inside the
     * primary read. These sequential reads need not catch the same beat. */
    for (unsigned i = 0; i < 3; ++i) {
        const struct owner *o = &t->rsp[i];
        if ((o->status & FIFO_STATE) != (i ? FIFO_STATE : SP_STATUS_DMA_BUSY) ||
            ((o->mem | o->dram) & 7) || o->mem < 0x1000 || o->mem >= 0x1000 + PRIMARY_BYTES ||
            o->dram < report.primary_addr || o->dram >= report.primary_addr + PRIMARY_BYTES)
            return false;
    }

    /* Only a CPU sample bracketed by BUSY+FULL at both ends can require
     * untouched destinations and no SP interrupt. The RSP snapshots above
     * are mandatory even if the CPU missed that window. */
    const bool pending = (t->pending.owner.status & t->pending.after & FIFO_STATE) == FIFO_STATE &&
                         t->pending.hi;

    /* WR_LEN must have latched both original addresses. Only words 2
     * and 3 of destination zero may change. The second window and the
     * surrounding seed words detect redirection and overruns. */
    for (unsigned side = 0; side < DESTS; ++side) {
        for (unsigned i = 0; i < WORDS; ++i) {
            const bool written = side == 0 && (i == TARGET_WORD || i == TARGET_WORD + 1);
            const uint32_t expected = written ? tags[bank ? 3 : 0][i - TARGET_WORD] : seed(side, i);
            if (t->words[side][i] != expected)
                return false;
        }

        if (pending && (t->pending_words[side][0] != seed(side, TARGET_WORD) ||
                        t->pending_words[side][1] != seed(side, TARGET_WORD + 1)))
            return false;
    }

    /* Drain and BREAK must leave the same cursors and length aliases.
     * DMEM 0 advances to 8. IMEM 0x1ff8 wraps to 0x1000 within its bank.
     * Only BREAK should raise MI.SP, and acknowledgement must clear it. */
    const unsigned mask = 0x1cf;
    const unsigned drained = 0x40 | SP_STATUS_SIG1; /* INTR_BREAK and SIG1 */
    const unsigned broke = drained | SP_STATUS_SIG0 | SP_STATUS_HALTED | SP_STATUS_BROKE;
    const unsigned end = bank ? 0x1000 : 8;
    const struct sample *const points[] = {&t->drained, &t->broke};
    for (unsigned i = 0; i < 2; ++i) {
        const struct sample *s = points[i];
        if ((s->owner.status & mask) != (i ? broke : drained) ||
            (s->after & mask) != (i ? broke : drained) || !!(s->mi & MI_SP) != !!i ||
            s->owner.mem != end || s->owner.dram != report.dest_addr[0] + 8 ||
            s->owner.rd_len != 0xff8 || s->owner.wr_len != 0xff8)
            return false;
    }

    /* BREAK at IMEM offset 0x90c leaves PC at 0x910. The Count brackets
     * check the order of events, with no absolute latency requirement. */
    return !(pending && (t->pending.mi & MI_SP)) && !(t->ack & MI_SP) &&
           t->done == DONE_TAG && t->retired_pc == 0x910 &&
           !t->tail_errors && !t->imem_errors && !t->local_errors &&
           t->release && t->release <= t->drained.lo && t->drained.lo < t->drained.hi &&
           t->drained.hi <= t->broke.lo && t->broke.lo < t->broke.hi;
}

static void test(struct accu_result *result)
{
    /* #1426 checks which addresses an outgoing DMA uses after WR_LEN
     * has queued it. Follow measure() and sp_fifo_address_work.inc for
     * the CPU and RSP sides, then valid_trial() for the expected tags. */
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_sp_video(result))
        return;

    /* Put each possible destination eight bytes into its own buffer so
     * a write to either side of the requested pair disturbs a guard. */
    FIXTURE_CLEAR(PROBE_WORKSPACE);
    memset(&report, 0, sizeof report);
    report.magic = MAGIC;
    report.version = 1;
    report.tv = get_tv_type();
    report.primary_addr = PhysicalAddr(primary);
    for (unsigned j = 0; j < DESTS; ++j)
        report.dest_addr[j] = PhysicalAddr(dest[j] + TARGET_WORD);

    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    const uint32_t saved_vi = vi[0];
    vi[0] = 0;
    sync_bus();

    report.initial_sp = sp[4];
    report.initial_dp = *dpc;
    report.initial_ai_status = ai[3];
    report.initial_ai_len = ai[1];
    report.initial_pi = *pi;
    report.initial_si = *si;

    if ((report.initial_sp & (SP_STATUS_HALTED | FIFO_STATE)) != SP_STATUS_HALTED ||
        report.initial_dp & 0x740 || report.initial_ai_status & 0x80000000u ||
        report.initial_ai_len || (report.initial_pi | report.initial_si) & 3 ||
        producer_end - producer >= (0xff0 - ENTRY) / 4) {
        report.failed = BAD_SETUP;
    } else {
        for (unsigned i = 0; i < sizeof primary / sizeof *primary; ++i)
            primary[i] = i < 2 ? tags[2][i] : 0x35394c89u + 0x0109750du * i;
        primary[0x7f8 / 4] = LOCAL_GUARD;
        data_cache_hit_writeback(primary, sizeof primary);

        /* Repeat the eight bank/rewrite combinations in reverse order.
         * Both visits count. Stop collecting on a timeout. */
        for (unsigned visit = 0; visit < VISITS && !report.failed; ++visit)
            for (unsigned i = 0; i < BANKS && !report.failed; ++i)
                for (unsigned j = 0; j < MODES && !report.failed; ++j) {
                    const unsigned bank = i ^ visit, mode = visit ? MODES - 1 - j : j;
                    struct trial *const t = &report.trials[visit][bank][mode];

                    measure(t, bank, mode);
                    report.failed = t->failed;
                    if (!t->failed)
                        ++report.completed;
                }

        sp[4] = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR |
                SP_WSTATUS_CLEAR_INTR_BREAK | SP_WSTATUS_CLEAR_SIG0 | SP_WSTATUS_CLEAR_SIG1;
    }

    vi[0] = saved_vi;
    sync_bus();

    /* Publish the raw observations before grading. A complete capture
     * can still yield BAD_RESULT if any of the 16 trials disagrees. */
    data_cache_hit_writeback(&report, sizeof report);
    report.ready = 1;
    data_cache_hit_writeback(&report, 16);
    data_cache_hit_writeback(&report, sizeof report);
    accu_probe_capture(PROBE_ID, &report, sizeof report);

    unsigned failed = report.failed;
    if (!failed)
        for (unsigned visit = 0; visit < VISITS; ++visit)
            for (unsigned bank = 0; bank < BANKS; ++bank)
                for (unsigned mode = 0; mode < MODES; ++mode)
                    if (!valid_trial(&report.trials[visit][bank][mode], bank))
                        failed = BAD_RESULT;

    accu_exact(result, failed, 0);
}
