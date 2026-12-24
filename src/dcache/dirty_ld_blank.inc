#include "rdp/rdp_vi.h"

enum {
    DLB_SCOPE = 2, DLB_VERSION = 3, DLB_CODE_BYTES = ACCU_refresh_field_code_BYTES,
    DLB_AGE = 512, DLB_V_WINDOW = 0x002501ff,
    DLB_SAME = DLR_FRAME - 0x80, DLB_OTHER = DLR_NEAR - 0x80,
    DLB_VI_MODES = 2, DLB_WIDTH = 320, DLB_X = 512, DLB_H_SYNC = 3093,
    DLB_BAD_TIMING = 256,
};

static const struct dlb_arm {
    uint8_t store, prefix, state, history;
    /* Cumulative CPU clocks at body and trailing LD close by RCP phase.
       Both access widths and both VI types have the same checkpoints. */
    uint16_t clocks[3][2];
} dlb_arms[] = {
    {0,  0, DLR_CLEAN, 0, {{ 38, 73}, { 37, 72}, { 37, 73}}},
    {0,  4, DLR_CLEAN, 0, {{157,192}, {156,191}, {155,190}}},
    {0, 12, DLR_CLEAN, 0, {{469,504}, {468,503}, {467,502}}},
    {0,  0, DLR_CLEAN, 1, {{ 45, 81}, { 44, 80}, { 45, 80}}},
    {0,  4, DLR_CLEAN, 1, {{163,198}, {162,197}, {164,199}}},
    {0, 12, DLR_CLEAN, 1, {{475,510}, {474,509}, {476,511}}},
    {0,  0, DLR_HOT,   0, {{  4, 39}, {  4, 39}, {  4, 40}}},
    {0,  4, DLR_HOT,   0, {{  9, 45}, {  9, 44}, {  9, 44}}},
    {0, 12, DLR_HOT,   0, {{ 25, 60}, { 25, 60}, { 25, 61}}},
    {1,  0, DLR_CLEAN, 0, {{ 41, 76}, { 40, 75}, { 40, 76}}},
    {1,  4, DLR_CLEAN, 0, {{168,204}, {167,203}, {166,202}}},
    {1,  0, DLR_CLEAN, 1, {{ 48, 84}, { 47, 83}, { 48, 83}}},
    {1,  4, DLR_CLEAN, 1, {{174,210}, {173,209}, {175,211}}},
    {1,  0, DLR_HOT,   0, {{  3, 39}, {  3, 38}, {  3, 38}}},
    {1,  4, DLR_HOT,   0, {{ 16, 51}, { 16, 51}, { 16, 52}}},
};
enum {
    DLB_COHORT = DLB_VI_MODES * DLR_WIDTHS,
    DLB_CELLS = DLR_PHASES * DLB_COHORT * (sizeof dlb_arms / sizeof *dlb_arms),
    DLB_ROWS = DLR_PASSES * DLB_CELLS,
};

static const uint64_t dlb_source[] = {UINT64_C(0x5e734189a7ce120b), UINT64_C(0xd293e6423fb8bc70)};

struct dlb_work {
    struct dlr_work common;
    uint32_t control, primer, vi_edge[2], vi_line, primed;
    uint64_t source[2];
    uint32_t beam_at_ri, first_ri[2], second_ri[2];
};
struct dlb_row {
    uint32_t pass, width, prefix, state, history, mode, phase, flags, store, busy;
    struct dlb_work work;
};
struct dlb_packet {
    uint32_t magic, version, complete, expected, flags, stride, profile, elapsed;
    uint32_t runner, body, frame, tail, victim, primers[2], age;
    uint32_t line, control, width, xscale, hsync, hstart, vstart, origin;
    struct dlb_row rows[DLB_ROWS];
};

#define DLB_PACKET (*(struct dlb_packet *)ACCU_SCRATCH(probe_packet))
enum { ACCU_dlb_live_OFFSET = CLR_LIVE - ACCU_SCRATCH_BASE, ACCU_dlb_live_BYTES = DLB_BYTES };
#define DLB_WORK (*(struct dlb_work *)ACCU_SCRATCH(dlb_live))

extern const uint32_t dlb_image[], dlb_end[], dlb_body[], dlb_close[], dlb_report[];

_Static_assert(sizeof(struct dlb_work) == DLB_BYTES &&
    offsetof(struct dlb_work, vi_edge) == DLB_VI_EDGE &&
    offsetof(struct dlb_work, source) == DLB_SOURCE &&
    offsetof(struct dlb_work, beam_at_ri) == DLB_BEAM_RI &&
    offsetof(struct dlb_work, first_ri) == DLB_FIRST_RI &&
    offsetof(struct dlb_work, second_ri) == DLB_SECOND_RI &&
    sizeof(struct dlb_row) == 328 && offsetof(struct dlb_packet, rows) == 96 &&
    sizeof DLB_PACKET <= ACCU_probe_packet_BYTES &&
    CLR_RUNNER == ACCU_SCRATCH_BASE + ACCU_refresh_field_code_OFFSET &&
    CLR_LIVE + DLB_BYTES <= ACCU_SCRATCH_BASE + ACCU_PROBE_PACKET_OFFSET &&
    ((DLB_SAME ^ DLR_FRAME) >> 11) == 0 && ((DLB_OTHER ^ DLR_FRAME) >> 11) != 0 &&
    ((DLB_OTHER ^ DLR_FRAME) >> 20) == 0 && DLB_SAME + 16 <= DLR_FRAME - 16 &&
    DLB_OTHER + 16 <= DLR_NEAR - 16 &&
    ((DLR_FRAME ^ (DLR_TAIL + 16)) >> 11) == 0,
    "DLR1 blank-video phase sampler and same-bank row primers");
ACCU_SCRATCH_CHECK(dlb_live, DLB_BYTES, 16);
ACCU_SCRATCH_BEFORE(timed_scanout, probe_packet);

static void dlb_install(const struct dlb_row *r, unsigned slots)
{
    uint32_t image[DLB_CODE_BYTES / 4];
    const size_t bytes = 4 * (dlb_end - dlb_image);
    memcpy(image, dlb_image, bytes);
    uint32_t *const body = image + (dlb_body - dlb_image);
    const unsigned op = r->store ? (r->width == DLR_LD ? 0x3f : 0x2b) :
                                  (r->width == DLR_LD ? 0x37 : 0x23);
    for (unsigned i = 0; i < slots; ++i) {
        body[2 * i] = memory_instruction(op, 17, 2, 16 * i);
        body[2 * i + 1] = memory_instruction(op, 17, 3, 16 * i + 8);
    }
    if (!r->prefix)
        body[1] = 0x00401025; /* Dependent use after the first load, same slot on stores. */
    const unsigned end = 2 * slots;
    memcpy(body + end, dlb_close, 5 * 4);
    const unsigned branch = end + 3;
    const unsigned offset = dlb_report - dlb_body - branch - 1;
    body[branch] = 0x10000000u | (offset & 0xffffu);
    accu_install_code((void *)CLR_RUNNER, image, bytes);
}

static bool dlb_video(void)
{
    /* Clear inherited fetch state with an empty field. Both arms then
       advance with H_START closed and the same normal vertical range. */
    return accu_vi_start_scanout(2, 0, DLB_V_WINDOW);
}

static bool dlb_stores(const struct dlb_row *r, unsigned slots)
{
    data_cache_hit_writeback_invalidate((void *)DLR_FRAME, slots * 16);
    const volatile uint32_t *const ram = UncachedAddr((void *)DLR_FRAME);
    bool valid = true;
    for (int line = -1; line <= (int)slots; ++line)
        for (unsigned word = 0; word < 4; ++word) {
            uint32_t expected = dlr_word(DLR_FRAME + line * 16, word);
            if (line >= 0 && line < (int)slots && (r->prefix || word < 2)) {
                const uint64_t value = dlb_source[word / 2];
                if (r->width == DLR_LD)
                    expected = word & 1 ? (uint32_t)value : value >> 32;
                else if (!(word & 1))
                    expected = value;
            }
            valid &= ram[line * 4 + (int)word] == expected;
        }
    return valid;
}

static unsigned dlb_inspect(const struct dlb_row *r, unsigned slots, uintptr_t primer)
{
    const struct dlb_work *const q = &r->work;
    const struct dlr_work *const w = &q->common;
    const unsigned half = w->stamp[1] - w->stamp[0] - 1;
    unsigned flags = 0;
    if (half > 1 || w->stamp[2] - w->stamp[0] != 4 ||
        (2 * ((w->stamp[2] - w->origin) % 3) + half) % 6 != r->phase)
        flags |= BAD_STAMPS;
    const uint32_t age = w->stamp[2] - w->ri[1];
    if ((!w->ri[0] && !w->ri[1]) || (w->ri[2] & 0x30000) != 0x30000 ||
        w->ri[1] - w->ri[0] > 128 || age < DLB_AGE || age > DLB_AGE + 96 ||
        w->ri[2] != w->ri[5] || w->stamp[5] - w->ri[0] >= 1600)
        flags |= DLR_BAD_RI;
    const unsigned beam = q->beam_at_ri & 0x3fe;
    const unsigned close = w->beam & 0x3fe;
    if ((q->vi_line & 0x3fe) != DLB_LINE || q->vi_edge[1] - q->vi_edge[0] > 128 ||
        beam < DLB_LINE || q->first_ri[1] - q->vi_edge[0] >= DLR_RI_LIMIT ||
        (r->mode ? (close <= beam || close >= (DLB_V_WINDOW & 0x3fe)) : close != 0))
        flags |= DLR_BAD_PHASE;
    /* The opening is relative to the last witnessed rise. Earlier BANK
       readback intervals can differ while both arms stay in the aperture. */
    if (q->first_ri[1] - q->first_ri[0] > 128 || w->ri[0] - q->first_ri[1] < 6000 ||
        q->second_ri[1] - q->second_ri[0] > 128 || w->ri[1] - q->first_ri[0] >= DLR_RI_LIMIT)
        flags |= DLR_BAD_RI;
    if (r->busy || dlr_vi[0] != q->control || dlr_vi[9] ||
        dlr_vi[10] != DLB_V_WINDOW || dlr_vi[2] != DLB_WIDTH ||
        dlr_vi[7] != DLB_H_SYNC || dlr_vi[12] != DLB_X)
        flags |= BAD_SETUP;

    for (unsigned i = 0; i < slots; ++i) {
        const uintptr_t old = (r->state == DLR_HOT ? DLR_FRAME : DLR_NEAR) + 16 * i;
        if (!dlr_tag(w->pre[i], old) || !dlr_tag(w->post[i], DLR_FRAME + 16 * i))
            flags |= DLR_BAD_TAG;
    }
    if ((w->pre[DLR_SLOTS] & 0xc0) || !dlr_tag(w->post[DLR_SLOTS], DLR_TAIL))
        flags |= DLR_BAD_TAG;

    const uintptr_t last = DLR_FRAME + 16 * (slots - 1);
    const uint64_t first = r->store ? dlb_source[0] : dlr_value(r->width, last, 0);
    const uint64_t second = r->store ? dlb_source[1] : r->prefix ? dlr_value(r->width, last, 2) : 0;
    if (q->primed != dlr_word(primer, 0) || w->values[0] != first || w->values[1] != second ||
        w->values[2] != dlr_value(DLR_LD, DLR_TAIL, 0) ||
        !(r->store ? dlb_stores(r, slots) : dlr_words(DLR_FRAME, slots, false)) ||
        !dlr_words(DLR_NEAR, slots, false) || !dlr_words(DLR_TAIL, 1, false))
        flags |= BAD_DATA;
    return flags;
}

static void dlb_visit(struct dlb_row *r, uint32_t origin, uintptr_t primer)
{
    const unsigned slots = r->prefix ? r->prefix : 1;
    dlb_install(r, slots);
    dlr_seed(DLR_FRAME, slots);
    dlr_seed(DLR_NEAR, slots);
    dlr_seed(DLR_TAIL, 1);
    if (!dlb_video()) {
        r->flags = DLR_BAD_PHASE;
        return;
    }
    r->busy = accu_refresh_devices_busy();
    DLB_WORK = (struct dlb_work){
        .common = {.phase = r->phase, .age = DLB_AGE, .slots = slots, .victim = DLR_NEAR,
                   .state = r->state, .origin = origin},
        .control = 2 * r->mode, .primer = primer | 0x20000000u,
        .source = {r->store ? dlb_source[0] : 0, r->store ? dlb_source[1] : 0},
    };
    ((void (*)(struct dlb_work *))CLR_RUNNER)(&DLB_WORK);
    r->work = DLB_WORK;
    r->busy |= accu_refresh_devices_busy();
    r->flags = dlb_inspect(r, slots, primer);
}

static unsigned dlb_cell(unsigned row)
{
    return row < DLB_CELLS ? row : DLB_ROWS - 1 - row;
}

static const struct dlb_arm *dlb_arm_at(unsigned cell)
{
    return &dlb_arms[cell / (DLR_PHASES * DLB_COHORT)];
}

static void dlb_score(struct accu_result *result, struct dlb_packet *p)
{
    /* Require matched refresh ages for each LW/LD or SW/SD and VI cohort.
       Project each absolute checkpoint independently onto its Count half. */
    for (unsigned base = 0; base < p->complete; base += DLB_COHORT) {
        const struct dlb_arm *const a = dlb_arm_at(dlb_cell(base));
        const uint32_t refresh = p->rows[base].work.common.ri[2];
        uint32_t common_lo = 0, common_hi = UINT32_MAX;
        for (unsigned i = 0; i < DLB_COHORT; ++i) {
            struct dlb_row *const r = &p->rows[base + i];
            const struct dlr_work *const w = &r->work.common;
            const uint32_t lo = w->stamp[2] - w->ri[1], hi = w->stamp[2] - w->ri[0];
            if (lo > common_lo)
                common_lo = lo;
            if (hi < common_hi)
                common_hi = hi;
            if (w->ri[2] != refresh)
                r->flags |= DLR_BAD_RI;

            const unsigned half = w->stamp[1] - w->stamp[0] - 1;
            const uint16_t *const clocks = a->clocks[r->phase % 3];
            const unsigned ends[] = {clocks[0], clocks[1], clocks[1] + 4u};
            for (unsigned cut = 0; cut < 3; ++cut) {
                const unsigned expected = (ends[cut] + half) / 2;
                const unsigned observed = w->stamp[3 + cut] - w->stamp[2];
                accu_timing_check(result, 2 * observed - half, 2 * expected - half, 2 * expected - half);
                if (observed != expected)
                    r->flags |= DLB_BAD_TIMING;
            }
            p->flags |= r->flags;
        }
        if (common_lo > common_hi)
            p->flags |= DLR_BAD_PHASE;
    }
}

static void dlb_capture(struct accu_result *result)
{
    struct dlb_packet *const p = &DLB_PACKET;
    p->elapsed = TICKS_READ() - p->elapsed;
    if (result->kind != ACCU_FAULT) {
        accu_exact(result, p->complete, p->expected);
        if (p->complete == p->expected) {
            accu_exact(result, p->flags, 0);
            if (!p->flags)
                dlb_score(result, p);
            if (p->flags & ~DLB_BAD_TIMING)
                accu_exact(result, p->flags & ~DLB_BAD_TIMING, 0);
        }
    }
    accu_probe_capture(DLR_ID, p, offsetof(struct dlb_packet, rows) + p->complete * sizeof(struct dlb_row));
}

static void dlb_run(uint32_t start)
{
    struct dlb_packet *const p = &DLB_PACKET;
    *p = (struct dlb_packet){
        .magic = DLR_MAGIC, .version = DLB_VERSION, .expected = DLB_ROWS,
        .stride = sizeof(struct dlb_row), .profile = DLB_SCOPE, .elapsed = start,
        .runner = CLR_RUNNER, .body = CLR_RUNNER + 4 * (dlb_body - dlb_image),
        .frame = DLR_FRAME, .tail = DLR_TAIL, .victim = DLR_NEAR, .primers = {DLB_SAME, DLB_OTHER},
        .age = DLB_AGE, .line = DLB_LINE, .control = 2, .width = DLB_WIDTH,
        .xscale = DLB_X, .hsync = DLB_H_SYNC, .vstart = DLB_V_WINDOW,
    };
    accu_after_cleanup(dlb_capture);
    if (dlb_end - dlb_image > DLB_CODE_BYTES / 4 ||
        !accu_expansion_workspace(PhysicalAddr((void *)DLB_SAME), DLR_TAIL - DLB_SAME + 32) ||
        !accu_expansion_workspace(PhysicalAddr((void *)DLB_OTHER), DLR_NEAR - DLB_OTHER + 16 * (DLR_SLOTS + 1)) ||
        !accu_probe_quiet_ntsc_video() || !accu_rdp_entry_phase(&p->origin)) {
        p->flags = BAD_SETUP;
        return;
    }
    void *const fb = ACCU_SCRATCH(timed_scanout);
    accu_probe_clear_buffers(fb, ACCU_timed_scanout_BYTES);
    dlr_vi[1] = PhysicalAddr(fb);
    dlr_vi[2] = DLB_WIDTH;
    dlr_vi[3] = 1023;
    dlr_vi[11] = 0x000e0204;
    dlr_vi[12] = DLB_X;
    dlr_vi[13] = 1024;
    for (unsigned i = 0; i < 2; ++i) {
        const uintptr_t address = p->primers[i];
        data_cache_hit_writeback_invalidate((void *)address, 16);
        *(volatile uint32_t *)UncachedAddr((void *)address) = dlr_word(address, 0);
    }

    for (unsigned i = 0; i < DLB_ROWS; ++i) {
        const unsigned cell = dlb_cell(i);
        const struct dlb_arm *const a = dlb_arm_at(cell);
        struct dlb_row *const r = &p->rows[p->complete++];
        *r = (struct dlb_row){.pass = i / DLB_CELLS, .width = cell % DLR_WIDTHS, .prefix = a->prefix,
             .state = a->state, .history = a->history, .mode = cell / DLR_WIDTHS % DLB_VI_MODES,
             .phase = cell / DLB_COHORT % DLR_PHASES, .store = a->store};
        dlb_visit(r, p->origin, p->primers[a->history]);
        p->flags |= r->flags;
    }
}
