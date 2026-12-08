#include "sp_dma_response.h"
#include "dcache_index_rsp_layout.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdram_fixtures.h"

#include <libdragon.h>
#include <stddef.h>

enum {
    MAGIC = 0x53445232, VISITS = 2,
    SOURCE = (ACCU_SCRATCH_BASE & 0x1fffffffu) + ACCU_sp_dma_response_source_OFFSET,
    PRIME_SOURCE = SOURCE + 0x80, PRIME_LOCAL = 0x440,
    PAYLOAD_WORDS = 12, RESULT_WORD = 2, FINISH_WAIT = 2048,
    BAD_SETUP = 1, BAD_STOP = 2, BAD_CURSOR = 4, BAD_PAYLOAD = 8, BAD_IRQ = 16, BAD_BUSY = 32,
    BAD_SAMPLE_CURSOR = 64, BAD_SAMPLE_LEN = 128, BAD_SAMPLE_DATA = 256, BAD_SHAM = 512, BAD_STAMP = 1024,
};
#define GUARD UINT32_C(0xa2df90c4)
#define DMA_FLAGS (SP_STATUS_DMA_BUSY | SP_STATUS_DMA_FULL)
static const uint32_t bytes[] = {0, 8, 16, 48, 8, 48};
static const uint8_t gaps[] = {0, 1, 2, 3, 4, 6, 8, 12, 16, 24, 32, 48, RESPONSE_MAX_GAP};
static const uint8_t cpu_gaps[] = {0, 32};
enum {
    SHAM, BUSY, MEM, DRAM, LEN, DATA, OBSERVERS,
    RSP_MODES = 4, CPU_MODES = 2, GAPS = sizeof gaps, CPU_GAPS = sizeof cpu_gaps,
    PER_VISIT = OBSERVERS * (RSP_MODES * GAPS + CPU_MODES * CPU_GAPS),
};
static const uintptr_t addresses[OBSERVERS] = {
    0, 0xa4040018u, 0xa4040000u, 0xa4040004u, 0xa4040008u, 0xa4000000u + RESPONSE_DESTINATION,
};
static const uint32_t commands[OBSERVERS] = {
    0, 0x400f3000, 0x400f0000, 0x400f0800, 0x400f1000, 0x8c0f0000 | RESPONSE_DESTINATION,
};
static volatile uint32_t *const sp = (void *)0xa4040000u, *const pc = (void *)0xa4080000u;
static volatile uint32_t *const dmem = (void *)0xa4000000u, *const imem = (void *)0xa4001000u;
static volatile uint32_t *const vi = (void *)0xa4400000u;
static volatile const uint32_t *const ai = (void *)0xa4500000u, *const dpc = (void *)0xa410000cu;
static volatile const uint32_t *const pi = (void *)0xa4600010u, *const si = (void *)0xa4800018u;
static volatile const uint32_t *const mi = (void *)0xa4300008u;

struct stamp { uint32_t issue_lo, issue_hi, read_lo, read_hi, value; };
struct device_state { uint32_t vi_control, h_start, v_start, beam, ai_len, ai_status, dpc, pi, si, mi; };
struct arm {
    uint32_t sequence, errors, mode, gap, observer, opcode;
    struct stamp stamp;
    uint32_t raw_sp, status, mem, dram, rd_len, wr_len, raw_acked, pc;
    uint32_t payload[PAYLOAD_WORDS], guard_errors;
};
struct packet {
    uint32_t magic, version, ready, failed, completed, source, destination, offer_pc, sample_pc;
    struct device_state before, after;
    struct arm arms[VISITS][PER_VISIT];
};
#define report (*(struct packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof(struct stamp) == RESPONSE_STAMP_BYTES &&
               offsetof(struct stamp, value) == RESPONSE_VALUE, "Assembly stamp");
_Static_assert(sizeof(struct arm) == 128 && sizeof(struct packet) == 86132, "Wire layout");
_Static_assert(sizeof report <= ACCU_probe_packet_BYTES, "Fits RAW capture arena");
ACCU_SCRATCH_CHECK(sp_dma_response_source, PRIME_SOURCE + 8 - SOURCE, 16);
ACCU_SCRATCH_BEFORE(sp_dma_response_source, probe_packet);
extern const uint32_t sp_response_rsp[], sp_response_rsp_offer[], sp_response_rsp_slots[], sp_response_rsp_end[];
extern void accu_sp_dma_response_cpu(uint32_t, uintptr_t, unsigned, volatile struct stamp *);

static void sync_bus(void)
{
    __asm__ volatile("sync" ::: "memory");
}

static uint32_t tag(unsigned word)
{
    return UINT32_C(0x76a92d10) ^ (word * UINT32_C(0x0103070b));
}

static struct device_state device_state(void)
{
    return (struct device_state){vi[0], vi[9], vi[10], vi[4], ai[1], ai[3], *dpc, *pi, *si, *mi};
}

static bool quiet(struct device_state state)
{
    return !state.vi_control && !state.h_start && state.v_start == 0x03ff0000 &&
           !state.ai_len && !(state.ai_status & 0xc0000000u) && !(state.dpc & 0x742) &&
           !((state.pi | state.si) & 3) && !(state.mi & 1);
}

static bool drain(void)
{
    const uint32_t start = TICKS_READ();
    do {
        if (!(sp[4] & DMA_FLAGS))
            return true;
    } while (TICKS_READ() - start < 20000);
    return false;
}

static bool prepare(uint32_t length)
{
    if ((sp[4] & (SP_STATUS_HALTED | DMA_FLAGS)) != SP_STATUS_HALTED)
        return false;
    sp[4] = SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_INTR_BREAK |
            SP_WSTATUS_CLEAR_SSTEP;
    sp[0] = PRIME_LOCAL;
    sp[1] = PRIME_SOURCE;
    sp[2] = 7;
    sync_bus();
    if (!drain() || dmem[PRIME_LOCAL / 4] != tag(PAYLOAD_WORDS) ||
            dmem[PRIME_LOCAL / 4 + 1] != tag(PAYLOAD_WORDS + 1) ||
            sp[0] != PRIME_LOCAL + 8 || sp[1] != PRIME_SOURCE + 8 || sp[2] != 0xff8)
        return false;

    for (unsigned i = RESPONSE_DESTINATION / 4 - 1; i <= RESPONSE_DESTINATION / 4 + PAYLOAD_WORDS; ++i)
        dmem[i] = GUARD;
    dmem[0] = SOURCE;
    dmem[1] = length ? length - 1 : 7;
    dmem[RESULT_WORD] = GUARD;
    *pc = 0;
    sync_bus();
    return !(*mi & 1);
}

static unsigned check_sample(const volatile struct arm *r, unsigned length, bool cpu)
{
    const uint32_t value = r->stamp.value;
    if (r->observer == SHAM)
        return value == RESPONSE_SHAM_VALUE ? 0 : BAD_SHAM;
    if (r->observer == BUSY) {
        /* Late RSP BUSY cuts are phase observations. The first twelve
           intervening slots consistently see the active request. */
        const bool checked = cpu || length == 0 || r->gap <= 12;
        const bool expected = length && (!cpu || !r->gap);
        return value > 1 || (checked && !!value != expected) ? BAD_BUSY : 0;
    }
    if (r->observer == DATA) {
        const bool published = length && (cpu || r->gap >= 16);
        return value == (published ? tag(0) : GUARD) ? 0 : BAD_SAMPLE_DATA;
    }

    uint32_t mem = PRIME_LOCAL + 8, dram = PRIME_SOURCE + 8, len = 0xff8;
    if (length && (cpu || r->gap >= 4)) {
        mem = RESPONSE_DESTINATION + length;
        dram = SOURCE + length;
    } else if (length && r->gap) {
        mem = RESPONSE_DESTINATION;
        dram = SOURCE;
        len = length - 8;
    }
    /* Cold captures retain the staged state beyond the first terminal
       samples. Grade both observed states in the transition window. */
    const bool transition = length && !cpu && r->gap >= 4 && r->gap < RESPONSE_MAX_GAP;
    if (r->observer == LEN)
        return value == len || (transition && value == length - 8) ? 0 : BAD_SAMPLE_LEN;
    const uint32_t expected = r->observer == MEM ? mem : dram;
    const uint32_t staged = r->observer == MEM ? RESPONSE_DESTINATION : SOURCE;
    return value == expected || (transition && value == staged) ? 0 : BAD_SAMPLE_CURSOR;
}

static unsigned run_arm(volatile struct arm *r, unsigned *prior_slot)
{
    const bool cpu = r->mode >= RSP_MODES;
    const unsigned length = bytes[r->mode];
    if (!prepare(length))
        return BAD_SETUP;

    if (cpu) {
        sp[0] = RESPONSE_DESTINATION;
        sp[1] = SOURCE;
        sync_bus();
        accu_sp_dma_response_cpu(length - 1, addresses[r->observer], r->gap, &r->stamp);
    } else {
        const unsigned offer = sp_response_rsp_offer - sp_response_rsp;
        const unsigned slot = sp_response_rsp_slots - sp_response_rsp + r->gap;
        imem[offer] = length ? *sp_response_rsp_offer : 0;
        imem[*prior_slot] = 0;
        imem[slot] = r->opcode;
        *prior_slot = slot;
        sync_bus();
        const uint32_t lo = TICKS_READ();
        sp[4] = INDEX_RSP_RELEASE;
        sync_bus();
        const uint32_t hi = TICKS_READ();
        /* One RSP observer per visit. No CPU device polls until the runway
           and its BREAK have had time to finish. */
        while (TICKS_READ() - hi < FINISH_WAIT) {}
        r->stamp.issue_lo = lo;
        r->stamp.issue_hi = hi;
        r->stamp.value = dmem[RESULT_WORD];
    }
    if (cpu) {
        const uint32_t sampled = r->stamp.read_hi;
        while (TICKS_READ() - sampled < FINISH_WAIT) {}
    }

    r->status = sp[4];
    r->raw_sp = *mi;
    r->mem = sp[0];
    r->dram = sp[1];
    r->rd_len = sp[2];
    r->wr_len = sp[3];
    r->pc = *pc;
    unsigned failed = 0;
    const uint32_t stop = SP_STATUS_HALTED | (cpu ? 0 : SP_STATUS_BROKE);
    if ((r->status & (SP_STATUS_HALTED | SP_STATUS_BROKE | DMA_FLAGS)) != stop ||
            r->pc != (cpu ? 0 : (sp_response_rsp_end - sp_response_rsp - 1) * 4))
        failed |= BAD_STOP;
    if (!!(r->raw_sp & 1) == cpu)
        failed |= BAD_IRQ;
    const uint32_t final_mem = length ? RESPONSE_DESTINATION + length : PRIME_LOCAL + 8;
    const uint32_t final_dram = length ? SOURCE + length : PRIME_SOURCE + 8;
    if (r->mem != final_mem || r->dram != final_dram || r->rd_len != 0xff8 || r->wr_len != 0xff8)
        failed |= BAD_CURSOR;
    failed |= check_sample(r, length, cpu);
    const volatile struct stamp *const stamp = &r->stamp;
    const uint32_t issue = stamp->issue_hi - stamp->issue_lo;
    const uint32_t response_lo = stamp->read_lo - stamp->issue_hi;
    const uint32_t response_hi = stamp->read_hi - stamp->issue_lo;
    if (!issue || issue >= 512 || (cpu && (response_lo >= response_hi || response_hi >= 512)))
        failed |= BAD_STAMP;

    for (unsigned i = 0; i < PAYLOAD_WORDS; ++i) {
        r->payload[i] = dmem[RESPONSE_DESTINATION / 4 + i];
        if (r->payload[i] != (i < length / 4 ? tag(i) : GUARD))
            failed |= BAD_PAYLOAD;
    }
    r->guard_errors = (dmem[RESPONSE_DESTINATION / 4 - 1] != GUARD) |
                      (dmem[RESPONSE_DESTINATION / 4 + PAYLOAD_WORDS] != GUARD) << 1;
    if (r->guard_errors)
        failed |= BAD_PAYLOAD;
    sp[4] = SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_BROKE;
    sync_bus();
    r->raw_acked = *mi;
    return failed | ((r->raw_acked & 1) ? BAD_IRQ : 0);
}

static void test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_sp_video(result))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    if (!accu_probe_quiet_ntsc_video()) {
        accu_exact(result, BAD_SETUP, 0);
        return;
    }
    memset(&report, 0, sizeof report);
    data_cache_hit_writeback_invalidate(&report, sizeof report);
    volatile struct packet *const p = UncachedAddr(&report);
    p->magic = MAGIC;
    p->version = 1;
    p->source = SOURCE;
    p->destination = RESPONSE_DESTINATION;
    p->offer_pc = (sp_response_rsp_offer - sp_response_rsp) * 4;
    p->sample_pc = (sp_response_rsp_slots - sp_response_rsp) * 4;
    p->before = device_state();
    if (!quiet(p->before)) {
        accu_exact(result, BAD_SETUP, 0);
        return;
    }

    uint32_t *const src = (void *)ACCU_SCRATCH(sp_dma_response_source);
    const unsigned source_words = ACCU_sp_dma_response_source_BYTES / sizeof *src;
    data_cache_hit_writeback_invalidate(src, source_words * sizeof(uint32_t));
    volatile uint32_t *const bus = UncachedAddr(src);
    for (unsigned i = 0; i < PAYLOAD_WORDS; ++i)
        bus[i] = tag(i);
    bus[source_words - 2] = tag(PAYLOAD_WORDS);
    bus[source_words - 1] = tag(PAYLOAD_WORDS + 1);
    for (unsigned i = 0; i < sp_response_rsp_end - sp_response_rsp; ++i)
        imem[i] = sp_response_rsp[i];
    sync_bus();

    unsigned prior_slot = p->sample_pc / 4;
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned step = 0; step < PER_VISIT; ++step) {
            const unsigned arm = visit ? PER_VISIT - step - 1 : step;
            const unsigned aperture = arm / OBSERVERS;
            const bool cpu = aperture >= RSP_MODES * GAPS;
            const unsigned cut = cpu ? aperture - RSP_MODES * GAPS : aperture;
            volatile struct arm *const r = &p->arms[visit][arm];
            r->sequence = visit * PER_VISIT + step + 1;
            r->mode = cpu ? RSP_MODES + cut / CPU_GAPS : cut / GAPS;
            r->gap = cpu ? cpu_gaps[cut % CPU_GAPS] : gaps[cut % GAPS];
            r->observer = arm % OBSERVERS;
            r->opcode = cpu ? addresses[r->observer] : commands[r->observer];
            r->errors = run_arm(r, &prior_slot);
            p->failed |= r->errors;
            p->completed += !r->errors;
            if (r->errors & (BAD_SETUP | BAD_STOP))
                goto finished;
        }
finished:
    p->after = device_state();
    if (!quiet(p->after))
        p->failed |= BAD_SETUP;
    p->ready = 1;
    sync_bus();
    accu_probe_capture(ACCU_SP_DMA_RESPONSE, &report, sizeof report);
    accu_exact(result, p->failed, 0);
}

ACCU_TEST_TABLE(accu_sp_dma_response_tests) = {
    ACCU_ON_DEMAND(ACCU_SP_DMA_RESPONSE, "rsp.sp-dma-response", test),
    {0},
};
