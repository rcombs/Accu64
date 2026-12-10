#include "sp_dma_response_internal.h"
#include "memory_map.h"
#include "rdp_vi.h"

extern void accu_sp_dma_response_legacy(struct accu_result *);
extern void accu_sp_response_warm_release(void);
extern void accu_sp_response_release(uint32_t, volatile struct stamp *);

enum {
    ADDRESS_MAGIC = 0x53444131, VIDEO_MODES = 2,
    ADDRESS_LENGTH = 8, ADDRESS_LINE = 192,
    BLANK_CONTROL = 0x13016, BLANK_V_START = 0x002501ff, EMPTY_V_START = 0x03ff0000,
    BAD_VIDEO = 2048,
};

enum { SHAM, BUSY, MEM, DRAM, LEN, DATA };
static const uint32_t commands[] __attribute__((section(".rodata.accu64.after_timing.sp_response_address_commands"))) = {
    [BUSY] = 0x400f3000, [DRAM] = 0x400f0800, [LEN] = 0x400f1000,
    [DATA] = 0x8c0f0000 | RESPONSE_DESTINATION, [SHAM] = 0,
};

struct address_cut { uint8_t gap, observer; };
static const struct address_cut address_cuts[]
    __attribute__((section(".rodata.accu64.after_timing.sp_response_address_cuts"))) = {
    {0, BUSY}, {0, DRAM}, {0, LEN},
    {1, BUSY}, {1, DRAM}, {1, LEN},
    {2, BUSY}, {2, DRAM}, {2, LEN},
    {3, BUSY}, {3, DRAM}, {3, LEN},
    {4, BUSY}, {4, DRAM}, {4, LEN},
    {12, DATA}, {16, DATA}, {24, DATA}, {12, SHAM},
};

static const struct address_cut address_sweep_cuts[]
    __attribute__((section(".rodata.accu64.after_timing.sp_response_address_sweep_cuts"))) = {
    {0, BUSY}, {0, DRAM}, {0, LEN},
    {1, BUSY}, {1, DRAM}, {1, LEN},
    {12, DATA}, {14, DATA}, {15, DATA}, {16, DATA}, {17, DATA}, {18, DATA},
    {24, DATA}, {12, SHAM},
};

static const uint16_t matched_address_gaps[]
    __attribute__((section(".rodata.accu64.after_timing.sp_response_address_gaps"))) = {0, RESPONSE_ADDRESS_GAP};
static const uint16_t swept_address_gaps[]
    __attribute__((section(".rodata.accu64.after_timing.sp_response_address_sweep_gaps"))) = {
    0, 1, 2, 4, RESPONSE_ADDRESS_GAP,
};

#define ARRAY_COUNT(array) (sizeof(array) / sizeof *(array))

struct address_arm {
    struct arm transfer;
    uint32_t beam, anchor_lo, anchor_hi;
};
struct address_packet {
    uint32_t magic, version, ready, failed, completed, source, destination;
    uint32_t early_pc, late_pc, offer_pc, sample_pc, end_pc, release_age;
    uint32_t video[VIDEO_MODES][14];
    struct device_state before[VIDEO_MODES], after[VIDEO_MODES];
    struct address_arm arms[];
};

#define address_report (*(struct address_packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof(struct address_arm) == 140 &&
               offsetof(struct address_packet, arms) == 324 &&
               sizeof(struct address_packet) + VISITS * VIDEO_MODES * ARRAY_COUNT(swept_address_gaps) *
                   ARRAY_COUNT(address_sweep_cuts) * sizeof(struct address_arm) <= ACCU_probe_packet_BYTES, "Address spacing wire layout");
_Static_assert(320 * 240 * 2 <= ACCU_sp_dma_response_source_OFFSET, "Scanout fits before tags");

extern const uint32_t sp_response_address[], sp_response_address_early[];
extern const uint32_t sp_response_address_offer[], sp_response_address_slots[], sp_response_address_end[];

static bool address_video(bool blank)
{
    vi[0] = 0;
    const uint32_t mode[14] = {
        BLANK_CONTROL, PhysicalAddr(accu_scratch), 320, 1023, 0, 0x03e52239,
        525, 3093, 0x0c150c15, 0, EMPTY_V_START, 0x000e0204, 512, 1024,
    };
    for (unsigned i = 1; i < 14; ++i)
        if (i != 4)
            vi[i] = mode[i];
    if (!accu_vi_start_scanout(BLANK_CONTROL, 0, blank ? BLANK_V_START : EMPTY_V_START))
        return false;
    if (!blank)
        accu_vi_stop_scanout();
    return true;
}

static bool idle_devices(struct device_state state)
{
    return !state.ai_len && !(state.ai_status & 0xc0000000u) && !(state.dpc & 0x742) &&
           !((state.pi | state.si) & 3) && !(state.mi & 1);
}

static bool address_video_guard(struct device_state state, bool blank)
{
    return state.vi_control == (blank ? BLANK_CONTROL : 0) && !state.h_start &&
           state.v_start == (blank ? BLANK_V_START : EMPTY_V_START) && idle_devices(state);
}

static bool address_anchor(volatile struct address_arm *r, bool blank)
{
    if (!blank) {
        r->beam = vi[4];
        uint32_t anchor;
        __asm__ volatile("mfc0 %0,$9; nop; nop; nop" : "=r"(anchor));
        r->anchor_lo = anchor;
        r->anchor_hi = anchor;
        return true;
    }
    const uint32_t start = TICKS_READ();
    uint32_t previous = start;
    bool preceding_line = false;
    do {
        const uint32_t lo = TICKS_READ();
        const uint32_t beam = vi[4];
        const uint32_t hi = TICKS_READ();
        if (preceding_line && (beam & 0x3fe) == ADDRESS_LINE) {
            r->beam = beam;
            r->anchor_lo = previous;
            r->anchor_hi = hi;
            return true;
        }
        preceding_line = (beam & 0x3fe) == ADDRESS_LINE - 2;
        previous = lo;
    } while (TICKS_READ() - start < TICKS_FROM_MS(40));
    return false;
}

static unsigned check_address_sample(const volatile struct arm *r, bool blank)
{
    const uint32_t sample = r->stamp.value;
    const bool primer = r->mode && !r->gap;
    const bool retired = r->gap >= 4;
    switch (r->observer) {
    case BUSY:
        return sample == 1 ? 0 : BAD_BUSY;
    case DRAM: {
        const uint32_t expected = primer ? PRIME_SOURCE + 8 : retired ? SOURCE + ADDRESS_LENGTH : SOURCE;
        return sample == expected ? 0 : BAD_SAMPLE_CURSOR;
    }
    case LEN:
        return sample == (primer || retired ? 0xff8 : 0) ? 0 : BAD_SAMPLE_LEN;
    case DATA:
        /* Live blank VI can leave the first destination word old at slot 16. */
        if (blank && r->gap == 16 && sample == GUARD)
            return 0;
        return sample == (r->gap == 12 ? GUARD : tag(0)) ? 0 : BAD_SAMPLE_DATA;
    default:
        return sample == RESPONSE_SHAM_VALUE ? 0 : BAD_SHAM;
    }
}

static __attribute__((noinline, section(".text.accu64.after_timing.sp_response_grade_sweep")))
unsigned check_sweep_sample(const volatile struct arm *r, bool blank)
{
    if (r->observer != DATA)
        return check_address_sample(r, blank);

    const uint32_t sample = r->stamp.value;
    /* These taps are separate launches. Even with VI disabled,
       the old word has recurred at slots 17 and 18. */
    if (!blank && (r->gap == 17 || r->gap == 18))
        return sample == GUARD || sample == tag(0) ? 0 : BAD_SAMPLE_DATA;

    const bool copied = r->gap == 24 || (!blank && r->gap >= 16);
    return sample == (copied ? tag(0) : GUARD) ? 0 : BAD_SAMPLE_DATA;
}

static unsigned finish_address_arm(volatile struct arm *r, unsigned end_pc)
{
    r->status = sp[4];
    r->raw_sp = *mi;
    r->mem = sp[0];
    r->dram = sp[1];
    r->rd_len = sp[2];
    r->wr_len = sp[3];
    r->pc = *pc;
    unsigned failed = 0;
    if ((r->status & (SP_STATUS_HALTED | SP_STATUS_BROKE | DMA_FLAGS)) !=
            (SP_STATUS_HALTED | SP_STATUS_BROKE) || r->pc != end_pc)
        failed |= BAD_STOP;
    if (!(r->raw_sp & 1))
        failed |= BAD_IRQ;
    if (r->mem != RESPONSE_DESTINATION + ADDRESS_LENGTH || r->dram != SOURCE + ADDRESS_LENGTH ||
            r->rd_len != 0xff8 || r->wr_len != 0xff8)
        failed |= BAD_CURSOR;
    for (unsigned i = 0; i < PAYLOAD_WORDS; ++i) {
        r->payload[i] = dmem[RESPONSE_DESTINATION / 4 + i];
        if (r->payload[i] != (i < ADDRESS_LENGTH / 4 ? tag(i) : GUARD))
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

static unsigned run_address_arm(volatile struct address_arm *row, unsigned *prior_slot,
                                unsigned *prior_address, unsigned address_gap, bool blank, bool sweep)
{
    volatile struct arm *const r = &row->transfer;
    if (!prepare(ADDRESS_LENGTH))
        return BAD_SETUP;
    const unsigned early = sp_response_address_early - sp_response_address;
    const unsigned late = sp_response_address_offer - sp_response_address - 1;
    const unsigned slot = sp_response_address_slots - sp_response_address + r->gap;
    if (sweep) {
        imem[*prior_address] = 0;
        imem[late - address_gap] = *sp_response_address_early;
        *prior_address = late - address_gap;
    } else {
        imem[early] = address_gap ? *sp_response_address_early : 0;
        imem[late] = address_gap ? 0 : *sp_response_address_early;
    }
    imem[*prior_slot] = 0;
    imem[slot] = r->opcode;
    *prior_slot = slot;
    sync_bus();
    accu_sp_response_warm_release();
    if (!address_anchor(row, blank))
        return BAD_VIDEO;
    accu_sp_response_release(row->anchor_hi + RESPONSE_RELEASE_AGE, &r->stamp);
    r->stamp.value = dmem[RESULT_WORD];
    const unsigned end_pc = (sp_response_address_end - sp_response_address - 1) * 4;
    const uint32_t age = r->stamp.issue_lo - row->anchor_hi;
    const uint32_t aperture = row->anchor_hi - row->anchor_lo;
    const uint32_t width = r->stamp.issue_hi - r->stamp.issue_lo;
    const bool anchored = blank ? aperture && aperture < RESPONSE_RELEASE_AGE : aperture == 0;
    const bool timed = anchored && width && width < 512 &&
                       age >= RESPONSE_RELEASE_AGE && age < RESPONSE_RELEASE_AGE + 16;
    const unsigned terminal = finish_address_arm(r, end_pc);
    const unsigned sampled = sweep ? check_sweep_sample(r, blank) : check_address_sample(r, blank);
    return terminal | sampled | (timed ? 0 : BAD_STAMP);
}

static void prepare_source(void)
{
    uint32_t *const src = (void *)ACCU_SCRATCH(sp_dma_response_source);
    const unsigned source_words = ACCU_sp_dma_response_source_BYTES / sizeof *src;
    data_cache_hit_writeback_invalidate(src, source_words * sizeof(uint32_t));
    volatile uint32_t *const bus = UncachedAddr(src);
    for (unsigned i = 0; i < PAYLOAD_WORDS; ++i)
        bus[i] = tag(i);
    bus[source_words - 2] = tag(PAYLOAD_WORDS);
    bus[source_words - 1] = tag(PAYLOAD_WORDS + 1);
}

static __attribute__((noinline, section(".text.accu64.after_timing.sp_response_address")))
void test_address_spacing(struct accu_result *result, bool sweep)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_sp_video(result))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    const struct address_cut *cuts = sweep ? address_sweep_cuts : address_cuts;
    const uint16_t *gaps = sweep ? swept_address_gaps : matched_address_gaps;
    const unsigned case_count = sweep ? ARRAY_COUNT(address_sweep_cuts) : ARRAY_COUNT(address_cuts);
    const unsigned mode_count = sweep ? ARRAY_COUNT(swept_address_gaps) : ARRAY_COUNT(matched_address_gaps);
    const unsigned cells = case_count * mode_count;
    const size_t bytes = sizeof(struct address_packet) + VISITS * VIDEO_MODES * cells * sizeof(struct address_arm);
    memset(&address_report, 0, bytes);
    data_cache_hit_writeback_invalidate(&address_report, bytes);
    volatile struct address_packet *const p = UncachedAddr(&address_report);
    p->magic = ADDRESS_MAGIC;
    p->version = sweep ? 2 : 1;
    p->source = SOURCE;
    p->destination = RESPONSE_DESTINATION;
    p->early_pc = (sp_response_address_early - sp_response_address) * 4;
    p->offer_pc = (sp_response_address_offer - sp_response_address) * 4;
    p->late_pc = p->offer_pc - 4;
    p->sample_pc = (sp_response_address_slots - sp_response_address) * 4;
    p->end_pc = (sp_response_address_end - sp_response_address - 1) * 4;
    p->release_age = RESPONSE_RELEASE_AGE;
    prepare_source();
    for (unsigned i = 0; i < sp_response_address_end - sp_response_address; ++i)
        imem[i] = sp_response_address[i];
    sync_bus();

    unsigned prior_slot = p->sample_pc / 4;
    unsigned prior_address = p->early_pc / 4;
    unsigned sequence = 0;
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned v = 0; v < VIDEO_MODES; ++v) {
            const unsigned blank = visit ? VIDEO_MODES - 1 - v : v;
            if (!address_video(blank)) {
                p->failed |= BAD_VIDEO;
                goto finished;
            }
            for (unsigned i = 0; i < 14; ++i)
                p->video[blank][i] = vi[i];
            p->before[blank] = device_state();
            if (!address_video_guard(p->before[blank], blank)) {
                p->failed |= BAD_SETUP;
                goto finished;
            }
            for (unsigned i = 0; i < cells; ++i) {
                const unsigned cell = visit ? cells - 1 - i : i;
                const unsigned arm = cell / mode_count;
                const unsigned mode = cell % mode_count;
                volatile struct address_arm *const row = &p->arms[(visit * VIDEO_MODES + blank) * cells +
                                                                 mode * case_count + arm];
                volatile struct arm *const r = &row->transfer;
                r->sequence = ++sequence;
                r->mode = mode;
                r->gap = cuts[arm].gap;
                r->observer = cuts[arm].observer;
                r->opcode = commands[r->observer];
                r->errors = run_address_arm(row, &prior_slot, &prior_address, gaps[mode], blank, sweep);
                p->failed |= r->errors;
                p->completed += !r->errors;
                if (r->errors & (BAD_SETUP | BAD_STOP | BAD_VIDEO))
                    goto finished;
            }
            p->after[blank] = device_state();
            if (!address_video_guard(p->after[blank], blank))
                p->failed |= BAD_SETUP;
        }
finished:
    p->ready = 1;
    sync_bus();
    accu_probe_capture(ACCU_SP_DMA_RESPONSE, &address_report, bytes);
    accu_exact(result, p->failed, 0);
}

__attribute__((section(".text.accu64.after_timing.sp_response_dispatch")))
void accu_sp_dma_response_dispatch(struct accu_result *result)
{
    const uint32_t profile = accu_memory_map_argument();
    if (profile)
        test_address_spacing(result, profile == RESPONSE_ADDRESS_SWEEP);
    else
        accu_sp_dma_response_legacy(result);
}
