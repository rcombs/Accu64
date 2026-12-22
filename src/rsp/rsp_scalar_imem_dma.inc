#define FIXTURE_BUFFER(name) ACCU_PROBE_BUFFER(name)
#define FIXTURE_CLEAR(name) ACCU_PROBE_CLEAR_BUFFERS(name)

#include "probe_devices.h"
#include "probe_capture.h"
#include "rdram_fixtures.h"

#include <rdk.h>
#include <stdint.h>

#include "../../tests/rsp_scalar_imem_dma/layout.h"

enum {
    MAGIC = 0x53494431, VISITS = 2, LOADS = 4, OBSERVERS = 3,
    SLOT_BYTES = 4096, SLOTS = 16, SUPPLIED_SLOT = 2, DMEM_WORDS = 1024,
    DMA_WORDS = (DMA_LENGTH + 1) / 4, RESIDENT_WORDS = (IMEM_START & 0xfff) / 4,
    MEM = 0, DRAM, RD_LEN, WR_LEN, STATUS,
};
enum { HALF, UNALIGNED, ALIGNED, SUPPLIED };
enum { PLAIN, SHAM, POLL };
enum { DMA_FLAGS = SP_STATUS_DMA_BUSY | SP_STATUS_DMA_FULL };
enum { END_CUT = 16384 };
static const uint32_t cuts[] = {128, 256, 384, 512, 768, 1024, 1536, 2048};
#define CUTS (sizeof cuts / sizeof cuts[0])
#define HASH_SEED UINT32_C(2166136261)

static volatile uint32_t *const sp = (void *)0xa4040000u, *const pc = (void *)0xa4080000u;
static volatile uint32_t *const imem = (void *)0xa4001000u, *const dmem = (void *)0xa4000000u;
static volatile const uint32_t *const mi = (void *)0xa4300008u;
static volatile const uint32_t *const dp = (void *)0xa410000cu, *const ai = (void *)0xa4500000u;
static volatile const uint32_t *const pi = (void *)0xa4600010u, *const si = (void *)0xa4800018u;
static volatile uint32_t *const vi = (void *)0xa4400000u;
extern const uint32_t producer[], scalar_load[], stopped[], producer_end[];
static _Alignas(SLOT_BYTES) uint32_t source[SLOTS][SLOT_BYTES / 4] FIXTURE_BUFFER(PROBE_WORKSPACE);
static volatile uint32_t dummy[] = {
    0xf17e0001, 0xf17e0002, 0xf17e0003, 0xf17e0004, 0xf17e0005, 0xf17e0006,
};

struct sample {
    uint32_t lo, status_lo, local, dram, rd_len, wr_len, status_hi, raw_mi, hi;
};
struct row {
    uint32_t visit, sequence, load, observer, instruction;
    uint32_t release_lo, release_hi, live_pc, stop_pc, stop_status, raw_mi_after_stop;
    uint32_t scalar, staged_local, staged_dram, staged_len, done;
    uint32_t imem_hash, imem_guard, dmem_hash, dmem_guard, source_hash;
    uint32_t imem_errors, dmem_errors, source_errors;
    struct sample time[CUTS], last;
};
struct rsp_scalar_imem_dma_report {
    uint32_t magic, version, ready, setup, tv, completed, base, stop_pc;
    uint32_t pattern, tail, initial_sp, video, ai, dp, pi, si;
    struct row rows[VISITS * LOADS * OBSERVERS];
};
#define report (*(struct rsp_scalar_imem_dma_report *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof report <= ACCU_probe_packet_BYTES, "Probe packet scratch capacity");
_Static_assert(sizeof(struct sample) == 36 && sizeof(struct row) == 420 &&
               sizeof report == 10144, "USB format");
_Static_assert(RESIDENT_WORDS + DMA_WORDS == DMEM_WORDS, "IMEM geometry");

static const uint32_t prepare = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_BROKE |
    SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_SSTEP | SP_WSTATUS_SET_INTR_BREAK |
    SP_WSTATUS_CLEAR_SIG0;

static void fence(void)
{
    __asm__ volatile("sync" ::: "memory");
}

static uint32_t hash(uint32_t prev, uint32_t value)
{
    return (prev ^ value) * 16777619u;
}

static uint32_t payload(unsigned slot, unsigned word)
{
    /* Distinct words in each source slot. Execution is confined to resident IMEM. */
    return 0x34000000u | (slot << 12) | word;
}

static uint32_t local_guard(unsigned bank, unsigned word)
{
    return (bank ? 0x3b00313du : 0x5d00ac71u) ^ (word * 0x101du);
}

static uint32_t initial_dmem(unsigned offset, uint32_t base, uint32_t mask)
{
    switch (offset) {
    case INPUT_WORD: return INPUT_PATTERN;
    case INPUT_TAIL: return TAIL_PATTERN;
    case INPUT_BASE: return base;
    case INPUT_MASK: return mask;
    default: return local_guard(0, offset / 4);
    }
}

static uint32_t initial_imem(unsigned word, uint32_t instruction)
{
    if (word == scalar_load - producer)
        return instruction;
    if (word < producer_end - producer)
        return producer[word];
    return local_guard(1, word);
}

static uint32_t opcode(unsigned load)
{
    if (load == HALF)
        return 0x84020000u | (INPUT_WORD + 2);
    return 0x8c020000u | (INPUT_WORD + (load == ALIGNED ? 0 : 2));
}

static void fill_source(void)
{
    for (unsigned slot = 0; slot < SLOTS; ++slot)
        for (unsigned w = 0; w < SLOT_BYTES / 4; ++w)
            source[slot][w] = payload(slot, w);
    data_cache_hit_writeback(source, sizeof source);
    fence();
}

/* Inspect both local memory banks. The instruction stream and the scalar
 * program's data give independent evidence of where the DMA landed. */
static void check_banks(struct row *r, uint32_t base, uint32_t mask)
{
    const unsigned slot = ((r->scalar ^ (r->scalar >> 16)) & mask) +
                          (r->load == SUPPLIED ? SUPPLIED_SLOT : 0);
    const volatile uint32_t *const src = UncachedAddr(source[slot]);
    r->imem_hash = r->imem_guard = r->dmem_hash = r->dmem_guard = r->source_hash = HASH_SEED;
    for (unsigned w = 0; w < DMEM_WORDS; ++w) {
        const uint32_t i = imem[w], d = dmem[w];
        r->imem_hash = hash(r->imem_hash, i);
        r->dmem_hash = hash(r->dmem_hash, d);

        if (w < RESIDENT_WORDS) {
            r->imem_guard = hash(r->imem_guard, i);
            r->imem_errors += i != initial_imem(w, r->instruction);
        } else {
            r->imem_errors += i != payload(slot, w - RESIDENT_WORDS);
        }
        const unsigned offset = w * 4;
        if (offset < OUTPUT_RAW || offset > OUTPUT_DONE) {
            r->dmem_guard = hash(r->dmem_guard, d);
            r->dmem_errors += d != initial_dmem(offset, base, mask);
        }

        const uint32_t s = src[w];
        r->source_hash = hash(r->source_hash, s);
        r->source_errors += s != payload(slot, w);
    }
}

/* Share one timed instruction path for real and dummy reads. */
static __attribute__((noinline, noclone)) void sample(struct sample *out,
                                                      volatile const uint32_t *regs,
                                                      volatile const uint32_t *irq)
{
    const uint32_t lo = TICKS_READ();
    const uint32_t status_lo = regs[STATUS], local = regs[MEM], dram = regs[DRAM];
    const uint32_t rd_len = regs[RD_LEN], wr_len = regs[WR_LEN], status_hi = regs[STATUS];
    const uint32_t raw_mi = *irq, hi = TICKS_READ();
    *out = (struct sample){lo, status_lo, local, dram, rd_len, wr_len, status_hi, raw_mi, hi};
}

static void wait_cut(uint32_t start, uint32_t cut)
{
    while (TICKS_READ() - start < cut) {}
}

static bool trial(struct row *r)
{
    const uint32_t mask = r->load == SUPPLIED ? 0 : SLOTS - 1;
    const uint32_t base = report.base + (r->load == SUPPLIED ? SUPPLIED_SLOT * SLOT_BYTES : 0);
    r->instruction = opcode(r->load);
    for (unsigned w = 0; w < DMEM_WORDS; ++w) {
        imem[w] = initial_imem(w, r->instruction);
        dmem[w] = initial_dmem(w * 4, base, mask);
    }
    /* Prime the sham inputs before release in all three observer arms. */
    for (unsigned i = 0; i < sizeof dummy / sizeof dummy[0]; ++i)
        (void)dummy[i];
    sp[STATUS] = prepare;
    *pc = 0;
    fence();
    r->release_lo = TICKS_READ();
    sp[STATUS] = SP_WSTATUS_CLEAR_HALT;
    fence();
    r->release_hi = TICKS_READ();

    for (unsigned i = 0; i < CUTS; ++i) {
        wait_cut(r->release_hi, cuts[i]);
        if (r->observer == POLL)
            sample(&r->time[i], sp, mi);
        if (r->observer == SHAM)
            sample(&r->time[i], dummy, dummy + 5);
    }
    wait_cut(r->release_hi, END_CUT);
    sample(&r->last, sp, mi);
    r->live_pc = *pc;
    sp[STATUS] = SP_WSTATUS_SET_SIG0;  /* Preserve any unexpected sticky MI.SP. */
    fence();
    const uint32_t stop_begin = TICKS_READ();
    do {
        r->stop_status = sp[STATUS];
    } while (!(r->stop_status & SP_STATUS_HALTED) && TICKS_READ() - stop_begin < END_CUT);
    r->stop_pc = *pc;
    r->raw_mi_after_stop = *mi;
    if ((r->stop_status & (SP_STATUS_HALTED | DMA_FLAGS)) != SP_STATUS_HALTED)
        return false;

    r->scalar = dmem[OUTPUT_RAW / 4];
    r->staged_local = dmem[OUTPUT_LOCAL / 4];
    r->staged_dram = dmem[OUTPUT_DRAM / 4];
    r->staged_len = dmem[OUTPUT_LEN / 4];
    r->done = dmem[OUTPUT_DONE / 4];
    check_banks(r, base, mask);
    return true;
}

static bool valid_trial(const struct row *r)
{
    static const uint32_t scalar[] = {0xffff83b4, 0x83b42656, 0x51c283b4, 0x83b42656};
    const unsigned slot = r->load == SUPPLIED ? SUPPLIED_SLOT : (r->scalar ^ (r->scalar >> 16)) & (SLOTS - 1);
    const uint32_t start = report.base + slot * SLOT_BYTES;
    if (r->scalar != scalar[r->load] || r->staged_local != IMEM_START || r->staged_dram != start ||
        r->staged_len != DMA_LENGTH || r->done != 0x5ac9 || r->stop_pc != report.stop_pc + 4 ||
        (r->stop_status & 0xef) != 0xc1 || (r->last.status_lo & 0xef) != 0x40 ||
        (r->last.status_hi & 0xef) != 0x40 || (r->last.raw_mi | r->raw_mi_after_stop) & 1 ||
        r->last.local != 0x1000 || r->last.dram != start + DMA_LENGTH + 1 ||
        r->last.rd_len != 0xff8 || r->last.wr_len != 0xff8 ||
        r->imem_errors || r->dmem_errors || r->source_errors)
        return false;

    for (unsigned i = 0; i < CUTS; ++i) {
        const struct sample *s = &r->time[i];
        if (r->observer == POLL) {
            if ((s->status_lo | s->status_hi) & SP_STATUS_DMA_FULL || (s->raw_mi & 1))
                return false;
            if ((s->status_lo & s->status_hi & SP_STATUS_DMA_BUSY) &&
                (((s->local | s->dram) & 7) || s->local < IMEM_START || s->local >= 0x2000 ||
                 s->dram < start || s->dram >= start + DMA_LENGTH + 1))
                return false;
        } else if (r->observer == SHAM &&
                   (s->status_lo != dummy[4] || s->status_hi != dummy[4] || s->local != dummy[0] ||
                    s->dram != dummy[1] || s->rd_len != dummy[2] || s->wr_len != dummy[3] ||
                    s->raw_mi != dummy[5])) {
            return false;
        }
    }
    return true;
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
    report.version = 3;
    report.tv = get_tv_type();
    report.pattern = INPUT_PATTERN;
    report.tail = TAIL_PATTERN;
    report.base = PhysicalAddr(source);
    report.stop_pc = (stopped - producer) * 4;

    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    vi[0] = 0;
    vi[9] = 0;   /* VI_H_START */
    fence();
    report.video = vi[0];
    report.initial_sp = sp[STATUS];
    report.ai = ai[3];
    report.dp = *dp;
    report.pi = *pi;
    report.si = *si;

    if ((report.initial_sp & (SP_STATUS_HALTED | DMA_FLAGS)) != SP_STATUS_HALTED ||
        ai[1] || (report.ai & 0x80000000u) || (report.dp & 0x740u) ||
        (report.pi & 3u) || (report.si & 3u) ||
        producer_end - producer > RESIDENT_WORDS) {
        report.setup = 1;
    } else {
        fill_source();
        for (unsigned visit = 0; visit < VISITS && !report.setup; ++visit) {
            for (unsigned step = 0; step < LOADS * OBSERVERS; ++step) {
                const unsigned i = visit ? LOADS * OBSERVERS - 1 - step : step;
                struct row *const r = &report.rows[report.completed];
                r->visit = visit;
                r->sequence = step;
                r->load = i / OBSERVERS;
                r->observer = i % OBSERVERS;
                if (!trial(r)) {
                    report.setup = 2;
                    break;
                }
                ++report.completed;
            }
        }
    }
    /* Snapshots are complete. Restore a halted SP before exporting. */
    sp[STATUS] = (prepare & ~SP_WSTATUS_SET_INTR_BREAK) | SP_WSTATUS_CLEAR_INTR_BREAK;
    fence();
    report.ready = 1;
    data_cache_hit_writeback(&report, sizeof report);
    data_cache_hit_writeback(&report, sizeof report);
    accu_probe_capture(PROBE_ID, &report, sizeof report);
    unsigned failed = report.setup;
    for (unsigned i = 0; i < report.completed; ++i)
        if (!valid_trial(&report.rows[i]))
            failed |= 4;

    accu_exact(result, failed, 0);
}
