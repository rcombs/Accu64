#include "imem_cursor_bracket_layout.h"
#include "probe_devices.h"
#include "refresh.h"
#include "test_policy.h"

/* A wide wrapping transfer might publish DRAM progress before the
 * corresponding IMEM address. Read the cursors in both orders at
 * selected times within the same #1046 request. The dry visit issues
 * the identical program and observes its IRQ through CP0 Cause. */
enum {
    WIC_MAGIC = 0x57494331, /* WIC1 */
    WIC_ROW = 4, WIC_FIRST = 2064, WIC_LAST = 2144, WIC_STEP = 2,
    WIC_BEFORE = 1824, WIC_AFTER = 1952,
    WIC_CUTS = (WIC_LAST - WIC_FIRST) / WIC_STEP + 1,
    WIC_AGES = 2, WIC_TRIALS = WIC_AGES * (2 * WIC_CUTS + 1),
    WIC_BAD_SETUP = 1, WIC_BAD_PHASE = 2, WIC_BAD_IRQ = 4,
    WIC_BAD_TAP = 8, WIC_BAD_END = 16, WIC_BAD_DATA = 32,
    WIC_BAD_ORDER = 64, WIC_BAD_WINDOW = 128,
    WIC_RI_ENABLE = 1 << 17, WIC_RI_BANK = 1 << 16,
    WIC_BUFFER_OFFSET = 0x32000,
};

static const unsigned wic_ages[] = {256, 640};
static volatile const uint32_t *const wic_ri = (void *)0xa4700010u;
static volatile const uint32_t *const wic_vi = (void *)0xa4400000u;

struct wic_stamp { uint32_t lo, value, hi; };
struct wic_trace {
    uint32_t edge[2], release[2], irq[2];
    struct wic_stamp taps[3];
    uint32_t stage;
};
struct wic_row {
    uint32_t age, offset, order, flags;
    struct wic_trace trace;
    uint32_t ri[2], final[5], raw_mi, pc, early, late, bad_words, guard;
    int32_t progress[3];
};
struct wic_packet {
    uint32_t magic, version, profile, count, expected, stride, flags;
    uint32_t source, width, rows, skip, local, release_pc, tap_pc, initial_ri, video[3];
    struct wic_row visits[WIC_TRIALS];
};
/* The original #1046 backing extends into the raw export area.
   Keep the report above it until the mailbox copies the result. */
#define WIC_PACKET (*(struct wic_packet *)(ACCU_SCRATCH(probe_packet) + WIC_BUFFER_OFFSET))
#define WIC_CODE ACCU_SCRATCH(cache_pressure_code)
#define WIC_GUARD UINT32_C(0x15917961)

extern const uint32_t accu_wic_image[], accu_wic_release[], accu_wic_tap[];
typedef void wic_worker(struct wic_trace *, unsigned, unsigned, unsigned);

_Static_assert(WIC_CODE_BYTES <= ACCU_cache_pressure_code_BYTES &&
               sizeof(struct wic_trace) == WIC_TRACE_BYTES &&
               offsetof(struct wic_trace, taps) == WIC_TAPS &&
               offsetof(struct wic_trace, stage) == WIC_STAGE &&
               sizeof(struct wic_row) == 144 && offsetof(struct wic_packet, visits) == 72 &&
               ACCU_rsp_progress_source_OFFSET + ACCU_rsp_progress_source_BYTES <=
                   ACCU_probe_packet_OFFSET + WIC_BUFFER_OFFSET &&
               WIC_BUFFER_OFFSET + sizeof WIC_PACKET <= ACCU_probe_packet_BYTES &&
               ACCU_cache_pressure_code_OFFSET + WIC_CODE_BYTES <= ACCU_rsp_progress_source_OFFSET,
               "WIC1 scratch and packet layout");
_Static_assert(WIC_RELEASE_WORD == (SP_RELEASE | SP_CLEAR_BROKE | SP_CLEAR_STEP | SP_SET_BREAK_IRQ | SP_ACK_IRQ),
               "Keep the original #1046 release command");

static void wic_taps(struct wic_row *r, unsigned source)
{
    const struct wic_trace *const t = &r->trace;
    unsigned positions[3];
    if (t->taps[0].lo - t->release[0] - r->offset > 16 ||
            (int32_t)(t->taps[0].lo - t->irq[1]) <= 0)
        r->flags |= WIC_BAD_PHASE;
    for (unsigned i = 0; i < 3; ++i) {
        const struct wic_stamp *const tap = &t->taps[i];
        if (tap->hi - tap->lo == 0 || tap->hi - tap->lo > 48 ||
                (i && (int32_t)(tap->lo - t->taps[i - 1].hi) < 0))
            r->flags |= WIC_BAD_TAP;
        if ((r->order ^ i) & 1) {
            if ((tap->value & ~0xff8u) != 0x1000)
                r->flags |= WIC_BAD_TAP;
            r->progress[i] = (tap->value - MAX_IMEM_LOCAL) & 0xfffu;
        } else {
            const int bytes = max_imem_bytes(source, tap->value);
            if (bytes < WIC_ROW * PROGRESS_WIDTH || bytes >= (WIC_ROW + 1) * PROGRESS_WIDTH)
                r->flags |= WIC_BAD_WINDOW;
            r->progress[i] = bytes;
        }
        positions[i] = (unsigned)r->progress[i] % PROGRESS_WIDTH;
    }
    /* All three positions are interior to row four in this aperture.
       Reject a middle cursor outside the enclosing pair in either order. */
    if (positions[1] < positions[0] || positions[1] > positions[2])
        r->flags |= WIC_BAD_ORDER;
    if ((r->offset == WIC_FIRST && positions[0] >= WIC_BEFORE) ||
            (r->offset == WIC_LAST && positions[0] < WIC_AFTER))
        r->flags |= WIC_BAD_WINDOW;
}

static bool wic_observe(struct wic_row *r, const struct wic_packet *p,
                        const uint32_t *program, unsigned words, unsigned span)
{
    /* Use the same primer and misaligned descriptor fields as #1046. */
    sp_registers[MEM_ADDR] = OBSERVATION_OFFSET;
    sp_registers[DRAM_ADDR] = p->source;
    sync_access();
    sp_registers[READ_LEN] = 7;
    if (!wait_for_dma() || sp_registers[DRAM_ADDR] != p->source + 8) {
        r->flags |= WIC_BAD_SETUP;
        return false;
    }
    write_program(program, words);
    sp_dmem[OBSERVATION_OFFSET / 4] = 0;
    *sp_pc = PROGRAM_OFFSET;
    sync_access();

    r->ri[0] = *wic_ri;
    ((wic_worker *)WIC_CODE)(&r->trace, r->offset, r->order, r->age);
    const struct wic_trace *const t = &r->trace;
    if (!t->stage) {
        r->flags |= WIC_BAD_SETUP;
        return false;
    }
    if (t->edge[1] - t->edge[0] > 96 || t->release[0] - t->edge[1] - r->age > 20 ||
            t->release[1] - t->release[0] > 64)
        r->flags |= WIC_BAD_PHASE;
    if (!(t->stage & WIC_IRQ_SEEN) || t->irq[1] - t->release[0] > 1024 || t->irq[1] - t->irq[0] > 16)
        r->flags |= WIC_BAD_IRQ;
    if (r->order != WIC_DRY)
        wic_taps(r, p->source);

    if (!wait_for_dma()) {
        r->flags |= WIC_BAD_END;
        return false;
    }
    r->ri[1] = *wic_ri;
    r->final[0] = sp_registers[STATUS];
    r->final[1] = sp_registers[MEM_ADDR];
    r->final[2] = sp_registers[DRAM_ADDR];
    r->final[3] = sp_registers[READ_LEN];
    r->final[4] = sp_registers[WRITE_LEN];
    r->raw_mi = *mi_irq;
    r->pc = *sp_pc;
    r->early = sp_dmem[OBSERVATION_OFFSET / 4];
    if (!(r->raw_mi & 1) || r->pc != PROGRAM_OFFSET + words * 4 || r->early != MAX_IMEM_RESIDENT)
        r->flags |= WIC_BAD_IRQ;
    if ((r->final[0] & (SP_HALT | SP_BROKE | SP_DMA_FLAGS)) != (SP_HALT | SP_BROKE) ||
            r->final[1] != MAX_IMEM_LOCAL || r->final[2] != p->source + span ||
            r->final[3] != (PROGRESS_SKIP << 20 | 0xff8u) || r->final[4] != r->final[3])
        r->flags |= WIC_BAD_END;
    if (!(r->ri[0] & WIC_RI_ENABLE) || ((r->ri[0] ^ r->ri[1]) & ~WIC_RI_BANK) ||
            ((r->ri[0] ^ p->initial_ri) & ~WIC_RI_BANK))
        r->flags |= WIC_BAD_PHASE;
    const uint32_t *const last = max_imem_source + (COMPACT_IMEM_ROWS - 1) * PROGRESS_STRIDE / 4;
    for (unsigned i = 0; i < PROGRESS_WIDTH / 4; ++i)
        r->bad_words += sp_imem[(MAX_IMEM_LOCAL / 4 + i) & 1023] != last[i];
    const volatile uint32_t *const bus = UncachedAddr(max_imem_source);
    r->guard = bus[span / 4];
    if (r->bad_words || r->guard != WIC_GUARD || sp_dmem[OBSERVATION_OFFSET / 4 + 1] != max_imem_source[1])
        r->flags |= WIC_BAD_DATA;

    if (!r->bad_words) {
        sp_dmem[OBSERVATION_OFFSET / 4] = 0;
        if (run_rsp(PROGRAM_OFFSET + 8 * 4, SP_CLEAR_BREAK_IRQ))
            r->late = sp_dmem[OBSERVATION_OFFSET / 4];
        if (r->late != MAX_IMEM_REPLACEMENT || (*mi_irq & 1))
            r->flags |= WIC_BAD_DATA;
    }
    return true;
}

static void wic_restore(void)
{
    /* The guard uses one cleanup callback for both devices. */
    *mi_mask = 1;
    accu_wrapping_imem_restore();
    accu_probe_restore_video();
}

static void wic_scope(struct accu_result *result, unsigned profile)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    max_imem_trace[1].count = 0;
    if (!claim_rsp(result, &restore.state))
        return;
    accu_probe_save_video();
    accu_on_cleanup(wic_restore);
    const uint32_t sr = C0_STATUS();
    C0_WRITE_STATUS(sr & ~1u);
    *mi_mask = 2; /* Observe MI.SP at CP0 Cause with CPU interrupts masked. */

    struct wic_packet *const p = &WIC_PACKET;
    memset(p, 0, sizeof *p);
    p->magic = WIC_MAGIC;
    p->version = 2;
    p->profile = profile;
    p->stride = sizeof(struct wic_row);
    p->expected = WIC_TRIALS;
    max_imem_source = progress_source;
    p->source = PhysicalAddr(max_imem_source);
    p->width = PROGRESS_WIDTH;
    p->rows = COMPACT_IMEM_ROWS;
    p->skip = PROGRESS_SKIP;
    p->local = MAX_IMEM_LOCAL;
    p->release_pc = (uintptr_t)WIC_CODE + 4 * (accu_wic_release - accu_wic_image);
    p->tap_pc = (uintptr_t)WIC_CODE + 4 * (accu_wic_tap - accu_wic_image);
    if (accu_refresh_devices_busy() || !accu_probe_quiet_ntsc_video()) {
        p->flags |= WIC_BAD_SETUP;
        goto finished;
    }
    p->video[0] = wic_vi[0];
    p->video[1] = wic_vi[9];
    p->video[2] = wic_vi[10];
    p->initial_ri = *wic_ri;
    if (p->video[0] || p->video[1] || p->video[2] != 0x03ff0000 || !(p->initial_ri & WIC_RI_ENABLE)) {
        p->flags |= WIC_BAD_SETUP;
        goto finished;
    }

    const unsigned span = (COMPACT_IMEM_ROWS - 1) * PROGRESS_STRIDE + PROGRESS_WIDTH;
    const uint32_t desc = (PROGRESS_SKIP << 20) | ((COMPACT_IMEM_ROWS - 1) << 12) | 0xffeu;
    const uint32_t program[] = MAX_IMEM_PROGRAM(p->source, true, desc);
    const unsigned regs[] = {7, 8, 9}, words = sizeof program / sizeof *program;
    if (!save_wrapping_imem(regs, sizeof regs / sizeof *regs, words, OBSERVATION_OFFSET, 2)) {
        p->flags |= WIC_BAD_SETUP;
        goto finished;
    }
    stage_wrapping_imem_at(program, words, (MAX_IMEM_LOCAL & 0xfff) / 4, PROGRAM_OFFSET, 8,
                           ACTIVE_ORI(7, 0, MAX_IMEM_REPLACEMENT), COMPACT_IMEM_ROWS);
    max_imem_source[span / 4] = WIC_GUARD;
    data_cache_hit_writeback(max_imem_source + span / 4, 4);
    accu_install_code(WIC_CODE, accu_wic_image, WIC_CODE_BYTES);

    for (unsigned i = 0; i < p->expected; ++i) {
        const unsigned cell = profile == 2 ? p->expected - 1 - i : i;
        const unsigned per_age = 2 * WIC_CUTS + 1, cut = cell % per_age;
        struct wic_row *const r = &p->visits[p->count++];
        r->age = wic_ages[cell / per_age];
        r->order = cut == per_age - 1 ? WIC_DRY : cut & 1;
        r->offset = r->order == WIC_DRY ? 0 : WIC_FIRST + WIC_STEP * (cut / 2);
        const bool drained = wic_observe(r, p, program, words, span);
        p->flags |= r->flags;
        if (!drained)
            break;
    }
finished:
    *mi_mask = 1;
    C0_WRITE_STATUS(sr);
    if (p->count != p->expected)
        p->flags |= WIC_BAD_SETUP;
    accu_exact(result, p->flags, 0);
    accu_probe_capture(SP_IMEM_COMPACT_ID, p, offsetof(struct wic_packet, visits) + p->count * sizeof(*p->visits));
}

static const struct accu_parameter_range wic_ranges[] = {{1, 2, 1, "Wide IMEM cursor bracket, forward or reverse"}};
static const struct accu_parameters wic_parameters = {.ranges = wic_ranges, .range_count = 1};
const struct accu_test_meta accu_meta_1046 = {.parameters = &wic_parameters};
