#define FIXTURE_BUFFER(name) ACCU_PROBE_BUFFER(name)
#define FIXTURE_CLEAR(name) ACCU_PROBE_CLEAR_BUFFERS(name)

#include "probe_devices.h"
#include "probe_capture.h"
#include "rdram_fixtures.h"

#include <rdk.h>
#include <stdint.h>

#include "../../tests/sp_rdlen_reuse/layout.h"

enum {
    MAGIC = 0x53525231, VISITS = 2, ORIGINS = 4, MODES = 4,
    BLOCKS = 3, WORDS = 10, LEADING_WORDS = 2, SOURCE_WORDS = 16,
    ORIGINAL = 0, OVERRIDE = 1, DECOY = 2,
    WRITE_MEM = 1, WRITE_DRAM = 2, WRITE_BOTH = WRITE_MEM | WRITE_DRAM,
    FIRST_LENGTH = 15, RELOAD_LENGTH = 7, STAGE_ONLY = -1, WAIT_LIMIT = 250000,
    MEM = 0, DRAM = 1, RD_LEN = 2, WR_LEN = 3, STATUS = 4,
    BAD_SETUP = 1, BAD_TIMEOUT = 2, BAD_STATE = 4, BAD_CURSOR = 8, BAD_DATA = 16,
};

static volatile uint32_t *const sp = (void *)0xa4040000u;
static volatile uint32_t *const pc = (void *)0xa4080000u;
static volatile uint32_t *const imem = (void *)0xa4001000u;
static volatile uint32_t *const dmem = (void *)0xa4000000u;
static volatile const uint32_t *const mi = (void *)0xa4300008u;
extern const uint32_t producer[], producer_end[];

static const uint32_t local[BLOCKS] = {0x380, 0x5c0, 0x900};
static _Alignas(64) uint32_t source[BLOCKS][SOURCE_WORDS] FIXTURE_BUFFER(PROBE_WORKSPACE);

struct registers {
    uint32_t status, mem, dram, rd_len, wr_len, pc, mi;
};

struct trial {
    uint32_t ordinal, first_rsp, second_rsp, override, completed;
    struct registers staged, first, second;
    uint32_t before[BLOCKS][WORDS], after[BLOCKS][WORDS];
    uint32_t source_errors, code_errors;
};

struct sp_rdlen_reuse_report {
    uint32_t magic, version, ready, failed, tv, completed, initial_sp, break_pc;
    uint32_t local[BLOCKS], dram[BLOCKS], visits, rows_per_visit;
    struct trial trials[VISITS][ORIGINS][MODES];
};
#define report (*(struct sp_rdlen_reuse_report *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof report <= ACCU_probe_packet_BYTES, "Probe packet scratch capacity");
_Static_assert(sizeof(struct trial) == 352 && sizeof report == 11328, "USB layout");

static void barrier(void)
{
    __asm__ volatile("sync" ::: "memory");
}

static bool wait_idle(bool broke)
{
    const uint32_t mask = SP_STATUS_HALTED | SP_STATUS_BROKE |
                          SP_STATUS_DMA_FULL | SP_STATUS_DMA_BUSY;
    const uint32_t expected = SP_STATUS_HALTED | (broke ? SP_STATUS_BROKE : 0);
    const uint32_t start = TICKS_READ();
    do {
        if ((sp[STATUS] & mask) == expected)
            return true;
    } while (TICKS_READ() - start < WAIT_LIMIT);
    return false;
}

static struct registers sample(void)
{
    return (struct registers){sp[STATUS], sp[MEM], sp[DRAM], sp[RD_LEN], sp[WR_LEN],
                             *pc & 0xffcu, *mi};
}

static const uint32_t prepare = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_BROKE |
                                SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_INTR_BREAK |
                                SP_WSTATUS_CLEAR_SSTEP;

static bool issue(bool rsp, unsigned writes, unsigned mem, unsigned dram, int length)
{
    sp[STATUS] = prepare;
    barrier();
    if (!wait_idle(false))
        return false;
    if (rsp) {
        dmem[IN_WRITES / 4] = writes;
        dmem[IN_MEM / 4] = mem;
        dmem[IN_DRAM / 4] = dram;
        dmem[IN_LEN / 4] = (uint32_t)length;
        *pc = ENTRY;
        barrier();
        sp[STATUS] = SP_WSTATUS_CLEAR_HALT;
    } else {
        if (writes & WRITE_MEM)
            sp[MEM] = mem;

        if (writes & WRITE_DRAM)
            sp[DRAM] = dram;
        if (length >= 0)
            sp[RD_LEN] = (uint32_t)length;
    }
    barrier();
    return wait_idle(rsp);
}

static uint32_t tag(unsigned phase, unsigned block, unsigned word)
{
    return 0x5d800071u ^ (phase << 26) ^ (block << 20) ^ (word * 0x00012345u);
}

static uint32_t guard(unsigned block, unsigned word)
{
    return 0xc400a769u ^ (block << 20) ^ (word * 0x00010421u);
}

static void fill_sources(unsigned phase)
{
    for (unsigned b = 0; b < BLOCKS; ++b) {
        volatile uint32_t *const ram = UncachedAddr(source[b]);
        for (unsigned w = 0; w < SOURCE_WORDS; ++w)
            ram[w] = tag(phase, b, w);
    }
    barrier();
}

static void copy_windows(uint32_t out[BLOCKS][WORDS])
{
    for (unsigned b = 0; b < BLOCKS; ++b)
        for (unsigned w = 0; w < WORDS; ++w)
            out[b][w] = dmem[local[b] / 4 - LEADING_WORDS + w];
}

/* Does writing RD_LEN alone restart from the programmed addresses or continue
 * from the visible end cursors? Copy 16 bytes, then request eight more. Vary the
 * issuer of each request and replace neither, either or both addresses before the
 * reload. */
static bool run_trial(struct trial *t)
{
    for (unsigned b = 0; b < BLOCKS; ++b)
        for (unsigned w = 0; w < WORDS; ++w)
            dmem[local[b] / 4 - LEADING_WORDS + w] = guard(b, w);
    fill_sources(1);

    // Stage a distinct pair through the future reload's initiator.
    // The first descriptor replaces it through its own initiator.
    if (!issue(t->second_rsp, WRITE_BOTH, local[DECOY], report.dram[DECOY], STAGE_ONLY))
        return false;
    t->staged = sample();
    t->completed |= 1;
    if (!issue(t->first_rsp, WRITE_BOTH, local[ORIGINAL], report.dram[ORIGINAL], FIRST_LENGTH))
        return false;
    t->first = sample();
    copy_windows(t->before);
    t->completed |= 2;

    // New tags distinguish a second copy even when it reuses the first qword.
    fill_sources(2);
    if (!issue(t->second_rsp, t->override, local[OVERRIDE], report.dram[OVERRIDE],
               RELOAD_LENGTH))
        return false;
    t->second = sample();
    copy_windows(t->after);
    t->completed |= 4;

    for (unsigned b = 0; b < BLOCKS; ++b) {
        volatile const uint32_t *const ram = UncachedAddr(source[b]);
        for (unsigned w = 0; w < SOURCE_WORDS; ++w)
            t->source_errors += ram[w] != tag(2, b, w);
    }
    for (unsigned i = 0; i < producer_end - producer; ++i)
        t->code_errors += imem[ENTRY / 4 + i] != producer[i];
    return true;
}

/* Only an RSP-issued command runs the producer through BREAK. In that case also
 * check the stopped PC against the end of the producer. */
static bool registers_match(const struct registers *r, bool rsp)
{
    return (r->status & 0x6f) == (SP_STATUS_HALTED | (rsp ? SP_STATUS_BROKE : 0)) &&
           !(r->mi & 1) && (!rsp || r->pc == report.break_pc);
}

static unsigned check_trial(const struct trial *t, const struct registers *previous)
{
    const unsigned mem = t->override & WRITE_MEM ? OVERRIDE : ORIGINAL;
    const unsigned dram = t->override & WRITE_DRAM ? OVERRIDE : ORIGINAL;
    unsigned failed = 0;
    if (!registers_match(&t->staged, t->second_rsp) ||
        !registers_match(&t->first, t->first_rsp) ||
        !registers_match(&t->second, t->second_rsp) ||
        t->first.rd_len != 0xff8 || t->first.wr_len != 0xff8 ||
        t->second.rd_len != 0xff8 || t->second.wr_len != 0xff8)
        failed |= BAD_STATE;

    /* Staging the decoy must leave the preceding transfer's end cursors visible.
     * Each completed request then reports its selected base plus the encoded
     * length plus one. */
    if ((previous && (t->staged.mem != previous->mem || t->staged.dram != previous->dram ||
                      t->staged.rd_len != previous->rd_len || t->staged.wr_len != previous->wr_len)) ||
        t->first.mem != local[ORIGINAL] + FIRST_LENGTH + 1 ||
        t->first.dram != report.dram[ORIGINAL] + FIRST_LENGTH + 1 ||
        t->second.mem != local[mem] + RELOAD_LENGTH + 1 ||
        t->second.dram != report.dram[dram] + RELOAD_LENGTH + 1)
        failed |= BAD_CURSOR;

    for (unsigned b = 0; b < BLOCKS; ++b)
        for (unsigned w = 0; w < WORDS; ++w) {

            /* The first copy changes four words at ORIGINAL. The reload replaces
             * only two words at the selected MEM address with the second pattern
             * from the selected DRAM address. Every other word must survive
             * unchanged. */
            const uint32_t before = b == ORIGINAL && w >= LEADING_WORDS && w < LEADING_WORDS + 4
                                    ? tag(1, b, w) : guard(b, w);
            const uint32_t after = b == mem && w >= LEADING_WORDS && w < LEADING_WORDS + 2
                                   ? tag(2, dram, w) : before;
            if (t->before[b][w] != before || t->after[b][w] != after)
                failed |= BAD_DATA;
        }
    if (t->source_errors || t->code_errors)
        failed |= BAD_DATA;
    return failed;
}

static void run(void)
{
    for (unsigned i = 0; i < producer_end - producer; ++i)
        imem[ENTRY / 4 + i] = producer[i];
    barrier();

    /* Reverse the case order on alternate visits. Carry the actual predecessor
     * across the turn so the staging check follows execution order. */
    const struct registers *previous = NULL;
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned slot = 0; slot < ORIGINS * MODES; ++slot) {
            const unsigned index = visit & 1 ? ORIGINS * MODES - 1 - slot : slot;
            const unsigned origins = index / MODES, mode = index % MODES;
            struct trial *const t = &report.trials[visit][origins][mode];
            t->ordinal = 1 + visit * ORIGINS * MODES + slot;
            t->first_rsp = origins >> 1;
            t->second_rsp = origins & 1;
            t->override = mode;
            if (!run_trial(t)) {
                report.failed |= BAD_TIMEOUT;
                return;
            }
            report.failed |= check_trial(t, previous);
            previous = &t->second;
            ++report.completed;
        }
}

static void test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_sp_video(result))
        return;
    FIXTURE_CLEAR(PROBE_WORKSPACE);

    memset(&report, 0, sizeof report);
    report.magic = MAGIC;
    report.version = 1;
    report.tv = get_tv_type();
    report.break_pc = ENTRY + (producer_end - producer) * sizeof *producer;
    report.visits = VISITS;
    report.rows_per_visit = ORIGINS * MODES;
    for (unsigned b = 0; b < BLOCKS; ++b) {
        report.local[b] = local[b];
        report.dram[b] = PhysicalAddr(source[b] + LEADING_WORDS);
    }

    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    report.initial_sp = sp[STATUS];
    if ((report.initial_sp & (SP_STATUS_HALTED | SP_STATUS_DMA_FULL | SP_STATUS_DMA_BUSY)) ==
        SP_STATUS_HALTED)
        run();
    else
        report.failed = BAD_SETUP;
    sp[STATUS] = prepare;
    barrier();

    report.ready = 1;
    data_cache_hit_writeback(&report, sizeof report);
    data_cache_hit_writeback(&report, sizeof report);
    accu_probe_capture(PROBE_ID, &report, sizeof report);
    accu_exact(result, report.failed, 0);
}
