#include "memory/memory_map.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdp_test.h"

#include <rdk.h>

static uint32_t address(const void *p)
{
    return (uintptr_t)p & 0x1fffffffu;
}

enum {
    RECT_WIDTH = RDP_COPY_WIDTH, RECT_HEIGHT = RDP_COPY_HEIGHT, RECT_PIXELS = 8, RECT_SAMPLE = 18,
    RECT_ARMS = 2, RECT_PHASES = 3,
};
enum { RECT_PREFILL = 0x18181818, RECT_PRIME = 0x82138213,
       RECT_TAIL = 0x384bd183, RECT_FRESH = 0x64976497 };

/* The two standalone cases borrow the private command, pixel and texture
 * buffers used by the triangle tests. Their observations are separate. */
enum { RECT_FRESH_WORD = 64 };

struct rect_edge {
    uint32_t tick, start, end, current, status, mi;
};
struct rect_run {
    uint32_t source, color, base, prime_end, end, fresh, fresh_end, x, failed;
    uint32_t irq_lo[RECT_PHASES], irq_hi[RECT_PHASES];
    struct rect_edge complete[RECT_PHASES], after_ack[RECT_PHASES], fresh_start;
    uint32_t markers[RECT_PHASES][4];
    uint32_t words[RECT_PHASES][RECT_SAMPLE];
};
static struct rect_run rect_runs[RECT_ARMS] __attribute__((aligned(64), section(".gnu.linkonce.b.accu64_rect_runs")));

static void rect_sample(struct rect_edge *e, uint32_t t)
{
    e->tick = TICKS_READ() - t;
    e->start = dpc[DPC_START];
    e->end = dpc[DPC_END];
    e->current = dpc[DPC_CURRENT];
    e->status = dpc[DPC_STATUS];
    e->mi = *mi_interrupt;
}

static const uint32_t rect_textures[RECT_ARMS][8] = {
    {0xb5b5b5b5, 0xb5b5b5b5, 0xb5b5b5b5, 0xb5b5b5b5,
     0xb5b5b5b5, 0xb5b5b5b5, 0xb5b5b5b5, 0xb5b5b5b5},
    {0xf80107c1, 0x003fffff, 0x4211c631, 0xa5295ad7,
     0x7c1f83e1, 0x001f7fff, 0x294b94a5, 0xfad5adef},
};

static void rect_stage(struct rect_run *r, unsigned arm, unsigned x, unsigned pixels, bool rgba32)
{
    memset(accu_copy_color, 0x18, sizeof accu_copy_color);
    memset(accu_copy_marks, 0x18, sizeof accu_copy_marks);
    memcpy(accu_copy_texture, rect_textures[arm], sizeof accu_copy_texture);
    data_cache_hit_writeback_invalidate(accu_copy_color, sizeof accu_copy_color);
    data_cache_hit_writeback_invalidate(accu_copy_marks, sizeof accu_copy_marks);
    data_cache_hit_writeback(accu_copy_texture, sizeof accu_copy_texture);

    r->x = x;
    r->source = address(accu_copy_texture);
    r->color = address(accu_copy_color);
    const uint32_t marks = address(accu_copy_marks);
    const uint32_t commands[] = {
        0xe7000000, 0, 0xff180003, marks,
        0xed000000, 0x00010004, 0xef300000, 0,
        0xf7000000, RECT_PRIME, 0xf6000000, 0,
        0xe7000000, 0,
        (rgba32 ? 0xff180000 : 0xff100000) | (RECT_WIDTH - 1), r->color,
        0xed000000, (512 * 4 << 12) | (RECT_HEIGHT * 4),
        0xfd100007, r->source, 0xf5100000, 0x07000000, /* RGBA16 source. */
        0xe6000000, 0, 0xf3000000, 0x0700f000,
        0xe7000000, 0, 0xf5100400, 0x00080200, 0xf2000000, 0x0001c004,
        0xfa000000, 0x67a5b7ff, 0xfcffffff, 0xfffdf6fb,
        0xef200000, 0,
        0xe9000000, 0, /* Primer FullSync, replaced with NOP for the copy. */
        0xe4000008 | ((x + pixels - 1) * 4 << 12), (x * 4 << 12) | 8,
        0, 0x10000400,
        0xe7000000, 0, 0xff180003, marks,
        0xed000000, 0x00010004, 0xef300000, 0,
        0xf7000000, RECT_TAIL, 0xf6004000, 0x00004000,
        0xe9000000, 0,
    };
    enum { PRIME_WORDS = 40 };
    const uint32_t fresh[] = {
        0xe7000000, 0, 0xff180003, marks,
        0xed000000, 0x00010004, 0xef300000, 0,
        0xf7000000, RECT_FRESH, 0xf6008000, 0x00008000,
        0xe9000000, 0,
    };
    _Static_assert(sizeof commands <= RECT_FRESH_WORD * 4, "disjoint COPY32 lists");

    memcpy(accu_copy_commands, commands, sizeof commands);
    memcpy(accu_copy_commands + RECT_FRESH_WORD, fresh, sizeof fresh);
    data_cache_hit_writeback(accu_copy_commands, sizeof commands);
    data_cache_hit_writeback(accu_copy_commands + RECT_FRESH_WORD, sizeof fresh);
    r->base = address(accu_copy_commands);
    r->prime_end = r->base + PRIME_WORDS * 4;
    r->end = r->base + sizeof commands;
    r->fresh = address(accu_copy_commands + RECT_FRESH_WORD);
    r->fresh_end = r->fresh + sizeof fresh;
}

static bool rect_submit(struct rect_run *r, unsigned phase, uint32_t base, uint32_t end, unsigned stride)
{
    const volatile uint32_t *const marks = UncachedAddr(accu_copy_marks);
    const volatile uint32_t *const row = (const volatile uint32_t *)UncachedAddr(accu_copy_color) + 2 * stride;
    uint32_t start = TICKS_READ();
    dpc[DPC_START] = base;
    if (phase == 2) {
        dma_barrier();
        rect_sample(&r->fresh_start, start);
    }
    dpc[DPC_END] = end;

    uint32_t last_clear = 0;
    for (;;) {
        uint32_t before = TICKS_READ() - start;
        if (*mi_interrupt & MI_DP) {
            r->irq_lo[phase] = last_clear;
            r->irq_hi[phase] = TICKS_READ() - start;
            break;
        }
        if (before >= TICKS_FROM_MS(10))
            break;
        last_clear = before;
    }

    struct rect_edge *e = &r->complete[phase];
    rect_sample(e, start);
    for (unsigned i = 0; i < 4; ++i)
        r->markers[phase][i] = marks[i];
    for (unsigned i = 0; i < RECT_SAMPLE - 2; ++i)
        r->words[phase][i] = row[i];
    r->words[phase][RECT_SAMPLE - 2] = row[-1];
    r->words[phase][RECT_SAMPLE - 1] = row[stride];
    *mi_mode = 0x800;
    dma_barrier();
    rect_sample(&r->after_ack[phase], start);
    return r->irq_hi[phase] && (e->mi & MI_DP) && e->end == end && e->current == end &&
           !(r->after_ack[phase].mi & MI_DP);
}

static bool rect_measure(struct rect_run *r, unsigned pattern, unsigned x, unsigned pixels, bool rgba32)
{
    const unsigned stride = rgba32 ? RECT_WIDTH : RECT_WIDTH / 2;
    rect_stage(r, pattern, x, pixels, rgba32);
    if (!rect_submit(r, 0, r->base, r->prime_end, stride) || r->markers[0][0] != RECT_PRIME ||
        (r->after_ack[0].status & DPC_BUSY)) {
        r->failed = 1;
        return false;
    }

    for (unsigned i = 0; i < RECT_SAMPLE; ++i)
        if (r->words[0][i] != RECT_PREFILL)
            r->failed |= 2;

    uint32_t *fence = accu_copy_commands + (r->prime_end - r->base) / 4 - 2;
    *fence = 0;
    data_cache_hit_writeback(fence, 8);
    const bool complete = rect_submit(r, 1, r->base, r->end, stride);
    for (unsigned i = RECT_SAMPLE - 2; i < RECT_SAMPLE; ++i)
        if (r->words[1][i] != RECT_PREFILL)
            r->failed |= 4;
    if (!complete || (r->after_ack[1].status & DPC_BUSY))
        r->failed |= 8;

    if (r->markers[1][0] != RECT_PRIME || r->markers[1][1] != RECT_TAIL ||
        r->markers[1][2] != RECT_PREFILL || r->markers[1][3] != RECT_PREFILL)
        r->failed |= 16;

    if (!complete)
        return false;

    /* Issue the following range even when the copied bytes were wrong. */
    const bool fresh = rect_submit(r, 2, r->fresh, r->fresh_end, stride);
    const struct rect_edge *s = &r->fresh_start;
    if (!(s->status & START_VALID) || s->start != r->fresh || s->current != r->end || (s->mi & MI_DP))
        r->failed |= 32;
    const bool drained = fresh && !(r->after_ack[2].status & DPC_BUSY);
    if (!drained)
        r->failed |= 64;
    if (r->markers[2][0] != RECT_PRIME || r->markers[2][1] != RECT_TAIL ||
        r->markers[2][2] != RECT_FRESH || r->markers[2][3] != RECT_PREFILL ||
        memcmp(r->words[1], r->words[2], sizeof r->words[1]))
        r->failed |= 128;
    return drained;
}

static bool rect_copy32_data(const uint32_t *words, unsigned expected_mask, bool patterned_word)
{
    unsigned mask = 0;
    for (unsigned i = 0; i < RECT_SAMPLE - 2; ++i)
        mask |= (words[i] != RECT_PREFILL) << i;
    /* The companion words vary on original hardware. Keep their raw
     * values and require the measured shape and stable packing witness. */
    return mask == expected_mask && (!patterned_word || words[3] == 0x42c6a55a);
}

static void rect_run_case(struct accu_result *result, unsigned arm)
{
    struct rect_run *r = &rect_runs[arm];
    memset(r, 0, sizeof *r);
    if (!accu_rdp_claim(result))
        return;
    rect_measure(r, arm, arm * 2, RECT_PIXELS, true);
    if (r->complete[1].tick && !rect_copy32_data(r->words[1], arm ? 0x3c : 0x03, arm != 0))
        r->failed |= 4;

    accu_exact(result, r->failed, 0);
}

enum {
    FOOTPRINT_MAGIC = 0x43524631, /* CRF1 */
    FOOTPRINT_OFFSETS = 4, FOOTPRINT_LENGTHS = 4, FOOTPRINT_VISITS = 2,
    FOOTPRINT_ARMS = FOOTPRINT_OFFSETS * FOOTPRINT_LENGTHS * RECT_ARMS,
    FOOTPRINT_TRIALS = FOOTPRINT_VISITS * FOOTPRINT_ARMS,
    FOOTPRINT_SETUP = 0x100, FOOTPRINT_SEED = 0x200,
};

struct footprint_trial {
    uint32_t pattern, pixels;
    struct rect_run rect;
};

struct footprint_report {
    uint32_t magic, version, stride, total, count, flags, format, width;
    uint32_t vi_control, vi_h_start, vi_v_start, ai, sp, pi, si, mi;
    struct footprint_trial trials[FOOTPRINT_TRIALS];
};

_Static_assert(sizeof(struct rect_run) == 123 * sizeof(uint32_t) &&
               sizeof(struct footprint_report) <= ACCU_probe_packet_BYTES,
               "COPY rectangle packet fits its RAW workspace");
ACCU_SCRATCH_BEFORE(copy_commands, probe_packet);

enum { SEED_COLS = 32, SEED_ROWS = 64, SEED_BYTES = 2 * SEED_COLS * SEED_ROWS };

_Static_assert((size_t)SEED_BYTES <= ACCU_copy_depth_BYTES, "Full TMEM seed fits the idle COPY depth surface");

/* COPY32 can expose lanes outside the short patterned upload. Give all
 * of TMEM a known state before each primer while keeping the timed list
 * and its target geometry unchanged. */
static bool rect_seed_tmem(void)
{
    const uint32_t source = address(ACCU_SCRATCH(copy_depth));
    const uint32_t commands[] = {
        0xe7000000, 0,
        0xef000000, 0,
        0xfd100000 | (SEED_COLS - 1), source,
        0xf5100000 | ((SEED_COLS / 4) << 9), 7u << 24,
        0xe6000000, 0,
        0xf4000000, (7u << 24) | ((SEED_COLS - 1) * 4 << 12) | (SEED_ROWS - 1) * 4,
        0xe9000000, 0,
    };

    memcpy(accu_copy_commands, commands, sizeof commands);
    data_cache_hit_writeback(accu_copy_commands, sizeof commands);
    const uint32_t start = address(accu_copy_commands), end = start + sizeof commands;
    dpc[DPC_START] = start;
    dpc[DPC_END] = end;
    const bool complete = accu_rdp_wait_dp() && dpc[DPC_CURRENT] == end;
    *mi_mode = 0x800;
    dma_barrier();
    return complete && !(dpc[DPC_STATUS] & DPC_BUSY) && !(*mi_interrupt & MI_DP);
}

static bool footprint_data(const struct footprint_trial *row, unsigned length_slot, bool rgba32)
{
    const uint32_t *const words = row->rect.words[1];
    const unsigned x = row->rect.x;
    if (rgba32) {
        static const uint16_t expected[FOOTPRINT_OFFSETS][FOOTPRINT_LENGTHS] = {
            {0x01, 0x03, 0x03, 0x03}, {0x02, 0x00, 0x06, 0x0e},
            {0x04, 0x0c, 0x0c, 0x3c}, {0x08, 0x18, 0x18, 0x38},
        };
        return rect_copy32_data(words, expected[x][length_slot], x == 2 && row->pixels == 8 && row->pattern);
    }

    for (unsigned i = 0; i < 2 * (RECT_SAMPLE - 2); ++i) {
        const unsigned texel = i - x;
        uint16_t expected = RECT_PREFILL & 0xffff;
        if (i >= x && texel < row->pixels)
            expected = rect_textures[row->pattern][texel / 2] >> (texel & 1 ? 0 : 16);
        if ((uint16_t)(words[i / 2] >> (i & 1 ? 0 : 16)) != expected)
            return false;
    }
    return true;
}

/* Check the exact set of pixels written by the copy. Changing the rectangle
 * offset can move its ends across a transfer boundary. */
static void rect_footprint(struct accu_result *result, bool rgba32)
{
    struct footprint_report *const report = (void *)ACCU_SCRATCH(probe_packet);
    volatile const uint32_t *const vi = (void *)0xa4400000u;
    memset(report, 0, sizeof *report);
    report->magic = FOOTPRINT_MAGIC;
    report->version = 1;
    report->stride = sizeof(struct footprint_trial);
    report->total = FOOTPRINT_TRIALS;
    report->format = rgba32 ? 32 : 16;
    report->width = RECT_WIDTH;

    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_video(result))
        return;
    const bool quiet = accu_probe_quiet_ntsc_video();
    report->vi_control = vi[0];
    report->vi_h_start = vi[9];
    report->vi_v_start = vi[10];
    report->ai = io_read(0x0450000c);
    report->sp = *sp_status;
    report->pi = io_read(0x04600010);
    report->si = io_read(0x04800018);
    report->mi = *mi_interrupt;

    if (!quiet || (report->vi_control & 3) || report->vi_h_start ||
        (report->sp & 0xd) != 1 || (report->ai & 0xc0000000u) ||
        (report->pi & 3) || (report->si & 3) || (report->mi & MI_DP)) {
        report->flags = FOOTPRINT_SETUP;
    } else {
        void *const seed = ACCU_SCRATCH(copy_depth);
        memset(seed, 0, SEED_BYTES);
        data_cache_hit_writeback(seed, SEED_BYTES);
        for (unsigned i = 0; i < FOOTPRINT_TRIALS; ++i) {
            if (!rect_seed_tmem()) {
                report->flags |= FOOTPRINT_SEED;
                break;
            }
            const unsigned arm = i < FOOTPRINT_ARMS ? i : FOOTPRINT_TRIALS - 1 - i;
            struct footprint_trial *const row = &report->trials[i];
            const unsigned length_slot = arm / RECT_ARMS % FOOTPRINT_LENGTHS;
            row->pattern = arm % RECT_ARMS;
            row->pixels = 1u << length_slot;
            const unsigned x = arm / (RECT_ARMS * FOOTPRINT_LENGTHS);
            const bool drained = rect_measure(&row->rect, row->pattern, x, row->pixels, rgba32);
            if (!footprint_data(row, length_slot, rgba32))
                row->rect.failed |= 4;
            ++report->count;
            report->flags |= row->rect.failed;
            if (!drained)
                break;
        }
    }

    data_cache_hit_writeback(report, sizeof *report);
    accu_probe_capture(RDP_COPY_RECT_LAST, report, sizeof *report);
    accu_exact(result, report->flags, 0);
}

void accu_rdp_copy_rect_aligned(struct accu_result *result)
{
    rect_run_case(result, 0);
}

void accu_rdp_copy_rect_offset(struct accu_result *result)
{
    const unsigned scope = accu_test_argument();
    if (scope == RDP_COPY_RECT_FOOTPRINT_32 || scope == RDP_COPY_RECT_FOOTPRINT_16)
        rect_footprint(result, scope == RDP_COPY_RECT_FOOTPRINT_32);
    else
        rect_run_case(result, 1);
}

void accu_rdp_copy_rect_emit(unsigned id, struct text_chunk *chunk,
                             void (*emit)(struct text_chunk *, const char *, ...))
{
    if (id < RDP_COPY_RECT_FIRST || id > RDP_COPY_RECT_LAST)
        return;
    const struct rect_run *r = &rect_runs[id - RDP_COPY_RECT_FIRST];
    if (!r->base)
        return;
    emit(chunk, "ACCU64/1 COPYRECT %u %u %06x %06x %06x %06x %06x %06x %06x %02x\n",
         id, r->x, r->source, r->color, r->base, r->prime_end, r->end, r->fresh, r->fresh_end, r->failed);

    for (unsigned phase = 0; phase < RECT_PHASES; ++phase) {
        if (!r->complete[phase].tick)
            continue;
        const struct rect_edge *e = &r->complete[phase], *ack = &r->after_ack[phase];
        emit(chunk, "ACCU64/1 COPYRECTEDGE %u %u %u %u %u %06x %06x %06x %03x %02x %u %03x %02x\n",
             id, phase, r->irq_lo[phase], r->irq_hi[phase], e->tick, e->start, e->end, e->current,
             e->status, e->mi, ack->tick, ack->status, ack->mi);
        emit(chunk, "ACCU64/1 COPYRECTMARK %u %u %08x %08x %08x %08x\n", id, phase,
             r->markers[phase][0], r->markers[phase][1], r->markers[phase][2], r->markers[phase][3]);

        for (unsigned i = 0; i < RECT_SAMPLE; i += 6)
            emit(chunk, "ACCU64/1 COPYRECTDATA %u %u %u %08x %08x %08x %08x %08x %08x\n",
                 id, phase, i, r->words[phase][i], r->words[phase][i+1], r->words[phase][i+2],
                 r->words[phase][i+3], r->words[phase][i+4], r->words[phase][i+5]);
    }
    const struct rect_edge *s = &r->fresh_start;
    if (r->complete[2].tick)
        emit(chunk, "ACCU64/1 COPYRECTSTART %u %u %06x %06x %06x %03x %02x\n",
             id, s->tick, s->start, s->end, s->current, s->status, s->mi);
}
