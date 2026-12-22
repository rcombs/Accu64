#define cursor_program accu_rsp_wrapped_cursor_cursor_program
#define cursor_after_break accu_rsp_wrapped_cursor_cursor_after_break
#define cursor_program_end accu_rsp_wrapped_cursor_cursor_program_end
#define PROBE_ID ACCU_RSP_WRAPPED_CURSOR
#define PROBE_WORKSPACE rsp_wrapped_cursor
#define FIXTURE_BUFFER(name) ACCU_PROBE_BUFFER(name)
#define FIXTURE_CLEAR(name) ACCU_PROBE_CLEAR_BUFFERS(name)

#include "fault.h"
#include "probe_devices.h"
#include "probe_capture.h"
#include "rdram_fixtures.h"

#include <cop0.h>
#include <rdk.h>
#include <stdint.h>

#include "../../tests/rsp_wrapped_cursor/layout.h"

enum {
    MAGIC = 0x52574331, VISITS = 4, WRAPPED = 256,
    PAGE = 2048, WORDS = ROW_BYTES / 4, STRIDE = ROW_BYTES + SKIP_BYTES,
    SPAN = (WRAPPED - 1) * STRIDE + ROW_BYTES,
    SOURCE_WORDS = (SOURCE_PHASE + SPAN) / 4 + 2,
    MEM = 0, DRAM, RD_LEN, WR_LEN, STATUS,
};
enum { BAD_SETUP = 1, BAD_CALLBACK = 2, BAD_BREAK = 4 };
#define GUARD UINT32_C(0x6ac27d91)
#define DMA_FLAGS (SP_STATUS_DMA_BUSY | SP_STATUS_DMA_FULL)
#define LIMIT TICKS_FROM_MS(35)

extern const uint32_t cursor_program[], cursor_program_end[], cursor_after_break[];
static volatile uint32_t *const sp = (void *)0xa4040000, *const pc = (void *)0xa4080000;
static volatile uint32_t *const imem = (void *)0xa4001000, *const dmem = (void *)0xa4000000;
static volatile uint32_t *const vi = (void *)0xa4400000, *const mi = (void *)0xa4300008;
static volatile const uint32_t *const ai = (void *)0xa4500000, *const dpc = (void *)0xa410000c;
static volatile const uint32_t *const pi = (void *)0xa4600010, *const si = (void *)0xa4800018;

enum { SOURCE_BASE = 0x427000 };
#define source_buffer (*(uint32_t (*)[SOURCE_WORDS])(uintptr_t)(0x80000000u | SOURCE_BASE))
_Static_assert(SOURCE_BASE + sizeof source_buffer <= ACCU_EXPANSION_FIXTURE_END, "Full DMA source fits in expansion RAM");
struct sample { uint32_t busy_before, dram_before, local, dram_after, busy_after; };

struct trial {
    uint32_t rows, length, sequence, error;
    uint32_t release_lo, release_hi, callback, callbacks, status_on_return, mi_on_return;
    uint32_t break_lo, break_hi, status, mem, dram, rd_len, wr_len, pc, raw_mi;
    uint32_t rsp_mem, rsp_dram, rsp_done, imem_errors, dmem_errors, source_errors, imem_hash;
    struct sample sample[SAMPLES];
};

struct rsp_wrapped_cursor_report {
    uint32_t magic, version, ready, setup, tv, visits, attempted, stride;
    uint32_t source, local, row_bytes, skip, samples, entry, after_break, code_hash;
    uint32_t idle_vi, initial_sp, initial_ai, initial_len, initial_dp, initial_pi, initial_si;
    struct trial trials[VISITS][2];
};
#define report (*(struct rsp_wrapped_cursor_report *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof report <= ACCU_probe_packet_BYTES, "Probe packet scratch capacity");
_Static_assert(sizeof(struct sample) == SAMPLE_BYTES, "Sampler layout");
_Static_assert(sizeof(struct trial) == 3624 && sizeof report == 29084, "Report layout");
_Static_assert(SAMPLE_START + SAMPLES * SAMPLE_BYTES < ROW_BYTES, "DMEM guard space");

static volatile uint32_t callback_tick, callback_count;
static bool callback_registered;

static void fence(void)
{
    __asm__ volatile("sync" ::: "memory");
}

static void sp_callback(void)
{
    callback_tick = TICKS_READ();
    ++callback_count;
}

static void release_callback(struct accu_result *result)
{
    (void)result;
    if (callback_registered) {
        unregister_SP_handler(sp_callback);
        callback_registered = false;
    }
}

static uint32_t row_word(unsigned row, unsigned local_word)
{
    if (ENTRY / 4 <= local_word && local_word < ENTRY / 4 + cursor_program_end - cursor_program)
        return cursor_program[local_word - ENTRY / 4];
    return 0x39260000u ^ (row << 16) ^ (local_word * 0x51bu);
}

static uint32_t hash(uint32_t previous, uint32_t value)
{
    return (previous ^ value) * 16777619u;
}

static void stage_source(void)
{
    uint32_t *const first = source_buffer + SOURCE_PHASE / 4;
    for (unsigned i = 0; i < SOURCE_WORDS; ++i)
        source_buffer[i] = GUARD;
    for (unsigned row = 0; row < WRAPPED; ++row) {
        uint32_t *const out = first + row * STRIDE / 4;
        for (unsigned i = 0; i < WORDS; ++i) {
            const unsigned local_word = (i + (LOCAL_START & 0xfff) / 4) % WORDS;
            out[i] = row_word(row, local_word);
        }
    }
    report.source = PhysicalAddr(first);
    report.code_hash = 2166136261u;

    for (const uint32_t *word = cursor_program; word < cursor_program_end; ++word)
        report.code_hash = hash(report.code_hash, *word);
    data_cache_hit_writeback(source_buffer, sizeof source_buffer);
    fence();
}

static void stage_run(uint32_t length)
{
    for (unsigned i = 0; i < WORDS; ++i) {
        imem[i] = row_word(WRAPPED, i);
        dmem[i] = GUARD;
    }
    dmem[INPUT_SOURCE / 4] = report.source;
    dmem[INPUT_LENGTH / 4] = length;
    *pc = ENTRY;
    sp[STATUS] = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_BROKE |
        SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_SSTEP | SP_WSTATUS_CLEAR_INTR_BREAK;
    fence();
}

/* Check the data across the wrap. Cursor arithmetic by itself cannot distinguish
 * a complete transfer from one that skipped a full turn. */
static void check_payload(struct trial *r)
{
    const volatile uint32_t *const first = UncachedAddr(source_buffer + SOURCE_PHASE / 4);
    r->imem_hash = 2166136261u;
    for (unsigned i = 0; i < WORDS; ++i) {
        const uint32_t word = imem[i];
        r->imem_errors += word != row_word(r->rows - 1, i);
        r->imem_hash = hash(r->imem_hash, word);
        const unsigned byte = i * 4;

        if ((byte < INPUT_SOURCE || (byte > OUTPUT_DONE && byte < SAMPLE_START)) ||
            byte >= SAMPLE_START + SAMPLES * SAMPLE_BYTES)
            r->dmem_errors += dmem[i] != GUARD;
    }
    r->dmem_errors += dmem[INPUT_SOURCE / 4] != report.source;
    r->dmem_errors += dmem[INPUT_LENGTH / 4] != r->length;
    r->source_errors = (first[-2] != GUARD) + (first[-1] != GUARD) +
                       (first[SPAN / 4] != GUARD) + (first[SPAN / 4 + 1] != GUARD);
    for (unsigned row = 0; row < WRAPPED; ++row) {
        const volatile uint32_t *const in = first + row * STRIDE / 4;
        r->source_errors += in[0] != row_word(row, (LOCAL_START & 0xfff) / 4);
        r->source_errors += in[WORDS - 1] != row_word(row, ((LOCAL_START & 0xfff) / 4 + WORDS - 1) % WORDS);

        if (row + 1 < WRAPPED)
            r->source_errors += (in[WORDS] != GUARD) + (in[STRIDE / 4 - 1] != GUARD);
    }
}

static void run(struct trial *r, unsigned rows)
{
    r->rows = rows;
    r->length = (SKIP_BYTES << 20) | ((rows - 1) << 12) | (ROW_BYTES - 1);
    stage_run(r->length);
    callback_count = 0;
    callback_tick = 0;
    r->release_lo = TICKS_READ();
    sp[STATUS] = SP_WSTATUS_CLEAR_HALT;
    fence();
    r->release_hi = TICKS_READ();

    /* Poll cached data and Count only until the CPU enters the SP callback. */
    while (!callback_count && TICKS_READ() - r->release_lo < LIMIT) {}
    if (!callback_count)
        r->error |= BAD_CALLBACK;
    r->callback = callback_tick;
    r->status_on_return = sp[STATUS];
    r->mi_on_return = mi[0];

    const unsigned retired = SP_STATUS_HALTED | SP_STATUS_BROKE;
    const uint32_t begin = TICKS_READ();
    for (;;) {
        const uint32_t before = TICKS_READ();
        r->status = sp[STATUS];
        if ((r->status & (retired | DMA_FLAGS)) == retired) {
            r->break_hi = TICKS_READ();
            break;
        }

        if (before - begin >= LIMIT) {
            r->error |= BAD_BREAK;
            return;
        }
        r->break_lo = before;
    }
    r->callbacks = callback_count;
    r->pc = *pc;
    r->mem = sp[MEM];
    r->dram = sp[DRAM];
    r->rd_len = sp[RD_LEN];
    r->wr_len = sp[WR_LEN];
    r->raw_mi = mi[0];
    r->rsp_mem = dmem[OUTPUT_LOCAL / 4];
    r->rsp_dram = dmem[OUTPUT_DRAM / 4];
    r->rsp_done = dmem[OUTPUT_DONE / 4];

    for (unsigned i = 0; i < SAMPLES; ++i) {
        const volatile uint32_t *const s = dmem + SAMPLE_START / 4 + i * SAMPLE_BYTES / 4;
        r->sample[i] = (struct sample){s[0], s[1], s[2], s[3], s[4]};
    }
    check_payload(r);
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

    if (!accu_probe_claim_rdp_sp_video(result))
        return;

    if (!accu_probe_quiet_video()) {
        accu_exact(result, BAD_SETUP, 0);
        return;
    }
    memset(&report, 0, sizeof report);
    const uint32_t saved_vi = vi[0], saved_mi = mi[1], saved_cpu = C0_STATUS();
    C0_WRITE_STATUS(saved_cpu & ~1u);
    vi[0] = 0;
    fence();
    report.magic = MAGIC;
    report.version = 1;
    report.tv = get_tv_type();
    report.visits = VISITS;
    report.stride = sizeof(struct trial);
    report.local = LOCAL_START;
    report.row_bytes = ROW_BYTES;
    report.skip = SKIP_BYTES;
    report.samples = SAMPLES;
    report.entry = ENTRY;
    report.after_break = ENTRY + (cursor_after_break - cursor_program) * 4;
    report.idle_vi = vi[0];
    report.initial_sp = sp[STATUS];
    report.initial_ai = ai[3];
    report.initial_len = ai[1];
    report.initial_dp = *dpc;
    report.initial_pi = *pi;
    report.initial_si = *si;

    if (report.tv != TV_NTSC || report.idle_vi ||
        (report.initial_sp & (SP_STATUS_HALTED | DMA_FLAGS)) != SP_STATUS_HALTED ||
        report.initial_len || (report.initial_ai & 0x80000000) || (report.initial_dp & 0x740) ||
        ((report.initial_pi | report.initial_si) & 3) || (mi[0] & 1) ||
        report.after_break > ROW_BYTES || PhysicalAddr(source_buffer) + sizeof source_buffer > get_memory_size()) {
        report.setup = BAD_SETUP;
    } else {
        stage_source();
        register_SP_handler(sp_callback);
        callback_registered = true;
        accu_after_cleanup(release_callback);
        mi[1] = 0x555;
        mi[1] = 2;              /* Only SP can reach the CPU dispatcher. */
        C0_WRITE_STATUS((saved_cpu & ~0xff00u) | 0x0401u);
        for (unsigned visit = 0; visit < VISITS && !report.setup; ++visit) {
            for (unsigned slot = 0; slot < 2; ++slot) {
                const unsigned wrapped = slot ^ (visit & 1);
                struct trial *const r = &report.trials[visit][wrapped];
                r->sequence = ++report.attempted;
                run(r, wrapped ? WRAPPED : 1);
                if (r->error & BAD_BREAK) {
                    report.setup = BAD_BREAK;
                    break;
                }
            }
        }

        C0_WRITE_STATUS(C0_STATUS() & ~1u);
        C0_WRITE_STATUS(saved_cpu & ~1u);
        unregister_SP_handler(sp_callback);
        callback_registered = false;
        mi[1] = 0x555;
        for (unsigned i = 0; i < 6; ++i)
            if (saved_mi & (1u << i))
                mi[1] = 2u << (i * 2);
    }
    vi[0] = saved_vi;
    report.ready = 1;

    data_cache_hit_writeback(&report, sizeof report);
    accu_probe_capture(PROBE_ID, &report, sizeof report);
    uint32_t failed = report.setup;
    for (unsigned v = 0; v < VISITS; ++v)
        for (unsigned arm = 0; arm < 2; ++arm) {
            const struct trial *trial = &report.trials[v][arm];
            failed |= trial->error | trial->imem_errors | trial->dmem_errors | trial->source_errors;
        }
    accu_exact(result, failed, 0);
}

ACCU_TEST_TABLE(accu_rsp_wrapped_cursor_tests) = {
    ACCU_ON_DEMAND(ACCU_RSP_WRAPPED_CURSOR, "rsp.wrapped-cursor", test, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI),
    {0},
};
