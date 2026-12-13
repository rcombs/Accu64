#include <stdint.h>

__attribute__((always_inline)) static inline _Bool drain(void);
__attribute__((always_inline)) static inline _Bool prepare(uint32_t length);
__attribute__((always_inline)) static inline void sync_bus(void);
__attribute__((always_inline)) static inline uint32_t tag(unsigned word);
struct device_state;
__attribute__((always_inline)) static inline struct device_state device_state(void);

#include "sp_dma_response_internal.h"
#include "sp_dma_break_sample.h"
#include "memory_map.h"

/* Reuse SDB1's resident RSP prefix, CPU sampler and DMA primer. Keep the
 * scope and its constants after the existing BREAK timing bodies. */
#define PC_LATE(name) __attribute__((noinline, section(".text.accu64.after_scopes.final.3.sp_pc." #name)))
#define PC_DATA __attribute__((section(".rodata.accu64.after_scopes.final.3.sp_pc")))

static const uint32_t pc_entries[] PC_DATA = {0x180, 0x760};
static const uint8_t pc_break_cuts[] PC_DATA = {0, 4, 6, 8, 10, 12, 14, 16, 24, 32, SP_BREAK_MAX_SLIDE};
static const uint8_t pc_loop_cuts[] PC_DATA = {0, 16, 48, SP_BREAK_MAX_SLIDE};
enum { STATUS = 0, MI = 2, PC = 4, VI_WIDTH = 2, VI_BEAM = 4, VI_WORDS = 14 };
static const uint8_t pc_taps[] PC_DATA = {PC, STATUS, MI};
static const uint32_t pc_addresses[] PC_DATA = {[STATUS] = 0xa4040010, [MI] = 0xa4300008, [PC] = 0xa4080000};
extern void accu_sp_dma_break_width_dispatch(struct accu_result *result);

enum { PC_MAGIC = 0x53504331 }; /* SPC1 */
enum { PC_DMA = 1, PC_LOOP = 2, PC_LOOP_COUNT = 128 };
enum {
    PC_OBSERVERS = sizeof pc_taps / sizeof *pc_taps,
    PC_ENTRIES = sizeof pc_entries / sizeof *pc_entries,
    PC_BREAK_CUTS = sizeof pc_break_cuts / sizeof *pc_break_cuts,
    PC_LOOP_CUTS = sizeof pc_loop_cuts / sizeof *pc_loop_cuts,
    PC_MODES_PER_ENTRY = 2 * (PC_BREAK_CUTS + PC_LOOP_CUTS),
    PC_ARMS = PC_ENTRIES * PC_MODES_PER_ENTRY * SP_BREAK_PHASES * PC_OBSERVERS,
};

struct pc_row {
    uint32_t visit, entry, mode, phase, slide, tap, failed;
    struct break_sample sample;
    uint32_t status, settle_count, terminal_pc, raw_mi, ack_mi, mem, dram, rd_len, wr_len, payload[2], guards;
};
struct pc_snapshot {
    struct device_state dev;
    uint32_t video[VI_WORDS], refresh;
};
struct pc_report {
    uint32_t magic, version, ready, planned, completed, failed;
    uint32_t source, local, offer_offset, break_offset, loop_break_offset, phases;
    struct pc_snapshot before, after;
    struct pc_row rows[VISITS * PC_ARMS];
};
#define pc_capture (*(struct pc_report *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof(struct pc_row) == 112 && offsetof(struct pc_report, rows) == 248 &&
               sizeof pc_capture <= ACCU_probe_packet_BYTES, "SP PC packet and scratch layout");

/* The linker uses this first SPC1 section to guard the legacy prefix. */
__attribute__((noinline, section(".text.accu64.after_scopes.final.2.sp_pc_begin")))
void accu_sp_pc_snapshot(struct pc_snapshot *snapshot)
{
    volatile const uint32_t *const ri_refresh = (void *)0xa4700010u;
    snapshot->dev = device_state();
    for (unsigned i = 0; i < VI_WORDS; ++i)
        snapshot->video[i] = vi[i];
    snapshot->refresh = *ri_refresh;
}

static PC_LATE(quiet) bool pc_quiet(struct device_state d)
{
    return !d.vi_control && !d.h_start && d.v_start == 0x03ff0000 &&
           !d.ai_len && !(d.ai_status & 0xc0000000) && !(d.dpc & 0x742) &&
           !((d.pi | d.si) & 3) && !(d.mi & 1);
}

static PC_LATE(sample_check) unsigned pc_sample_check(const struct pc_row *r)
{
    const unsigned running = SP_STATUS_INTERRUPT_ON_BREAK;
    const unsigned stopped = running | SP_STATUS_HALTED | SP_STATUS_BROKE;
    const bool late = r->slide == SP_BREAK_MAX_SLIDE;
    const bool loop = r->mode & PC_LOOP;
    const unsigned value = r->sample.value;
    switch (r->tap) {
    case PC:
        /* Keep the full word in the active/transition visits. The late
           BREAK read has a known architectural continuation PC. */
        if (late && !loop && value != r->entry + pc_capture.break_offset + 4)
            return BAD_STOP;
        return 0;
    case STATUS:
        if (!(value & running) || ((value & SP_STATUS_BROKE) && !(value & SP_STATUS_HALTED)))
            return BAD_STOP;
        /* The late cut checks worker state. The settled cursor and
           payload checks independently require DMA to have drained. */
        if (late && (value & ~((r->mode & PC_DMA) ? SP_STATUS_DMA_BUSY : 0u)) !=
                    (loop ? running : stopped))
            return BAD_STOP;
        return 0;
    case MI:
        return ((loop && (value & 1)) || (late && !loop && !(value & 1))) ? BAD_IRQ : 0;
    default:
        return BAD_SETUP;
    }
}

static PC_LATE(arm) unsigned run_pc_arm(struct pc_row *r)
{
    const bool dma = r->mode & PC_DMA;
    const bool loop = r->mode & PC_LOOP;
    const unsigned halt = SP_STATUS_HALTED, broke = SP_STATUS_BROKE;
    const unsigned running = SP_STATUS_INTERRUPT_ON_BREAK;
    const uint32_t stop = r->entry + pc_capture.break_offset;
    if (!prepare(dma ? 8 : 0))
        return BAD_SETUP;

    imem[(r->entry + pc_capture.offer_offset) / 4] = dma ? *sp_dma_break_offer : 0;
    /* Immediate BREAK or a four-slot loop whose own BREAK is beyond
       all timed taps. A forced HALT in the branch loop can carry
       execution state into the next release and lose its DMA offer. */
    imem[r->entry / 4 + 3] = loop ? 0x340b0000 | PC_LOOP_COUNT : sp_dma_break_rsp[3];
    imem[stop / 4] = loop ? 0x256bffff : *sp_dma_break_stop;
    imem[stop / 4 + 1] = loop ? 0 : sp_dma_break_stop[1];
    imem[stop / 4 + 2] = loop ? 0x1560fffd : 0;
    imem[stop / 4 + 3] = 0;
    imem[stop / 4 + 4] = *sp_dma_break_stop;
    sp[4] = SP_BREAK_CLEAR_SIGNALS;
    *pc = r->entry;
    sync_bus();

    const struct break_plan plan = {pc_addresses[r->tap], (r->phase + 2) % SP_BREAK_PHASES, r->slide, 0};
    accu_sp_dma_break_sample(&r->sample, &plan);
    while (TICKS_READ() - r->sample.read_hi < FINISH_WAIT) {}

    r->settle_count = TICKS_READ();
    r->status = sp[4];
    r->raw_mi = *mi;
    r->terminal_pc = *pc;
    r->mem = sp[0];
    r->dram = sp[1];
    r->rd_len = sp[2];
    r->wr_len = sp[3];
    r->payload[0] = dmem[RESPONSE_DESTINATION / 4];
    r->payload[1] = dmem[RESPONSE_DESTINATION / 4 + 1];
    r->guards = (dmem[RESPONSE_DESTINATION / 4 - 1] != GUARD) |
                (dmem[RESPONSE_DESTINATION / 4 + 2] != GUARD) << 1;
    sp[4] = SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_BROKE;
    sync_bus();
    r->ack_mi = *mi;

    unsigned failed = pc_sample_check(r);
    const uint32_t terminal = r->entry + (loop ? pc_capture.loop_break_offset : pc_capture.break_offset) + 4;
    if (r->status != (running | halt | broke) || r->terminal_pc != terminal)
        failed |= BAD_STOP;
    if (!(r->raw_mi & 1) || (r->ack_mi & 1))
        failed |= BAD_IRQ;
    if (r->mem != (dma ? RESPONSE_DESTINATION : PRIME_LOCAL) + 8 ||
        r->dram != (dma ? SOURCE : PRIME_SOURCE) + 8 || r->rd_len != 0xff8 || r->wr_len != 0xff8)
        failed |= BAD_CURSOR;
    if (r->payload[0] != (dma ? tag(0) : GUARD) || r->payload[1] != (dma ? tag(1) : GUARD) || r->guards)
        failed |= BAD_PAYLOAD;
    const struct break_sample *const s = &r->sample;
    if (s->issue_lo - s->early < 2 || s->issue_lo - s->early > 3 ||
        s->issue_hi - s->issue_lo >= 128 || s->read_lo - s->issue_hi >= 2048 ||
        s->read_hi - s->read_lo >= 512 || s->next - s->read_hi > 1 || s->prior_lo || s->prior_hi)
        failed |= BAD_STAMP;
    return failed;
}

static PC_LATE(run) void sp_dma_pc(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_sp_video(result))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    vi[0] = 0;
    vi[VI_WIDTH] = 320;
    if (!accu_probe_quiet_ntsc_video()) {
        accu_exact(result, BAD_SETUP, 0);
        return;
    }
    vi[1] = 0;
    sync_bus();

    struct pc_report *const p = &pc_capture;
    memset(p, 0, sizeof *p);
    p->magic = PC_MAGIC;
    p->version = 1;
    p->planned = VISITS * PC_ARMS;
    p->source = SOURCE;
    p->local = RESPONSE_DESTINATION;
    p->offer_offset = (sp_dma_break_offer - sp_dma_break_rsp) * 4;
    p->break_offset = (sp_dma_break_stop - sp_dma_break_rsp) * 4;
    p->loop_break_offset = p->break_offset + 16;
    p->phases = SP_BREAK_PHASES;
    accu_sp_pc_snapshot(&p->before);
    if (!pc_quiet(p->before.dev) || p->before.video[VI_WIDTH] != 320) {
        p->failed = BAD_SETUP;
        goto finished;
    }
    uint32_t *const src = (void *)ACCU_SCRATCH(sp_dma_response_source);
    data_cache_hit_writeback_invalidate(src, ACCU_sp_dma_response_source_BYTES);
    volatile uint32_t *const bus = UncachedAddr(src);
    bus[0] = tag(0);
    bus[1] = tag(1);
    bus[(PRIME_SOURCE - SOURCE) / 4] = tag(PAYLOAD_WORDS);
    bus[(PRIME_SOURCE - SOURCE) / 4 + 1] = tag(PAYLOAD_WORDS + 1);
    for (unsigned entry = 0; entry < PC_ENTRIES; ++entry)
        for (unsigned i = 0; i < sp_dma_break_end - sp_dma_break_rsp; ++i)
            imem[pc_entries[entry] / 4 + i] = sp_dma_break_rsp[i];
    sync_bus();

    for (unsigned i = 0; i < p->planned; ++i) {
        const unsigned arm = i < PC_ARMS ? i : p->planned - 1 - i;
        const unsigned point = arm / SP_BREAK_PHASES / PC_OBSERVERS;
        const unsigned slot = point % (PC_BREAK_CUTS + PC_LOOP_CUTS);
        const bool loop = slot >= PC_BREAK_CUTS;
        struct pc_row *const r = &p->rows[i];
        r->visit = i / PC_ARMS;
        r->entry = pc_entries[point / PC_MODES_PER_ENTRY];
        r->mode = ((point % PC_MODES_PER_ENTRY) / (PC_BREAK_CUTS + PC_LOOP_CUTS)) | (loop ? PC_LOOP : 0);
        r->phase = arm % SP_BREAK_PHASES;
        r->tap = pc_taps[arm / SP_BREAK_PHASES % PC_OBSERVERS];
        r->slide = loop ? pc_loop_cuts[slot - PC_BREAK_CUTS] : pc_break_cuts[slot];
        r->failed = run_pc_arm(r);
        p->failed |= r->failed;
        ++p->completed;
        if (r->failed & BAD_SETUP)
            break;
    }
finished:
    accu_sp_pc_snapshot(&p->after);
    if (!pc_quiet(p->after.dev))
        p->failed |= BAD_SETUP;
    for (unsigned i = 0; i < VI_WORDS; ++i)
        if (i != VI_BEAM && p->before.video[i] != p->after.video[i])
            p->failed |= BAD_SETUP;
    p->ready = 1;
    data_cache_hit_writeback(p, sizeof *p);
    accu_probe_capture(ACCU_SP_DMA_RESPONSE, p, sizeof *p);
    accu_exact(result, p->failed, 0);
}

PC_LATE(dispatch) void accu_sp_dma_pc_dispatch(struct accu_result *result)
{
    if (accu_memory_map_argument() == RESPONSE_PC_SCOPE)
        sp_dma_pc(result);
    else
        accu_sp_dma_break_width_dispatch(result);
}
