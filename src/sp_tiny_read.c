#include "memory_map.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdp_sustained_rsp_clock.h"
#include "rdp_sustained_rsp_layout.h"
#include "rdp_test.h"
#include "rdp_vi.h"
#include "scratch_code.h"
#include "sp_row_width_layout.h"

#include <libdragon.h>
#include <stddef.h>
#include <string.h>

enum {
    TEST_ID = 1541, MAGIC = 0x53545231, /* STR1 */
    WIDTH = 320, HEIGHT = 240, PIXELS = WIDTH * HEIGHT, GUARD_PIXELS = 16,
    BG = 0x296b, FAR_Z = 0xfffc, PIXEL_GUARD = 0x38e7,
    COMMAND = SCA_COMMAND, PRIMER = 0x506000, COLOR = 0x508000,
    TEXTURE = 0x555000, SCAN = 0x560000, DEPTH = 0x730000,
    DRAW_WORDS = 44, DRAWS = 64, COMMAND_WORDS = DRAWS * DRAW_WORDS + 2,
    CPU_FIRST = 0x422800, CPU_HOT = 0x422810, CPU_ALIAS = 0x424800, CPU_SINK = 0x422a00,
    SOURCE = RWS_SOURCE, SOURCE_PAGE = SOURCE & ~0x7ff, SOURCE_TOGGLE = 0x400,
    SP_PRIMER = SCA_SOURCE - 0x100, SP_PRIMER_LOCAL = 0x300, SP_PRIMER_WORD = 0xa5d7f163,
    GUARD = 0x624bd739, LOCAL_BYTES = 48, MI_SP = 1, DPC_IDLE = 0x772,
    H_OPEN = 0x006c02ec, V_WINDOW = 0x002501ff, VI_CONTROL = 0x13016,
    CLOSED_ARMS = 4 * 2 * 2, OPEN_ARMS = 2 * 2 * 2, PER_VISIT = CLOSED_ARMS + 3 * OPEN_ARMS,
    ROWS = 2 * PER_VISIT,
    BAD_SETUP = 1, BAD_PHASE = 2, BAD_SP = 4, BAD_DP = 8, BAD_CPU = 16, BAD_DATA = 32,
};
enum { CLOSED, OPEN, DRAW_CURRENT, DRAW_IRQ };

struct sp_state { uint32_t status, pc, mem, dram, rd, wr; };

struct row {
    uint32_t visit, width, clean, live, treatment, flags;
    uint32_t ri_before, ri_after, pending, ack, start, end, current, dpc_status;
    struct sp_state before, after;
    uint32_t groups, sum, source_hash, local_hash, cpu_backing;
    uint32_t command_hash, color_hash, depth_hash, color_touched, depth_touched, guards;
    struct sca_clock clock;
    uint32_t polls[RWS_ROWS];
};

struct packet {
    uint32_t magic, version, count, completed, flags, stride, per_visit;
    uint32_t source, toggle, primer, local, rows, issue_to_poll, poll_period;
    uint32_t cpu_code, cpu_lw, live, cpu_first, cpu_hot, cpu_alias, cpu_sink;
    uint32_t sp_start, sp_offer, sp_poll, sp_break;
    uint32_t line, end_age, release_age, command, command_end, scan, color, depth, texture;
    uint32_t vi_control, h_open, v_window, scan_hash, command_hash;
    struct row row[ROWS];
};

extern const uint32_t accu_tiny_cpu[], accu_tiny_cpu_padding[], accu_tiny_load_group[];
extern const uint32_t accu_tiny_rsp[], accu_tiny_rsp_end[], accu_tiny_issue[];
extern const uint32_t accu_tiny_poll[], accu_tiny_after_pad[], accu_tiny_break[], accu_tiny_advance[];

static volatile uint32_t *const sp = (void *)0xa4040000;
static volatile uint32_t *const pc = (void *)0xa4080000;
static volatile uint32_t *const dmem = (void *)0xa4000000;
static volatile uint32_t *const imem = (void *)0xa4001000;
static volatile uint32_t *const vi = (void *)0xa4400000;
static volatile uint32_t *const mi_mask = (void *)0xa430000c;
static volatile const uint32_t *const ri = (void *)0xa4700010;

#define REPORT (*(struct packet *)ACCU_SCRATCH(probe_packet))
#define CLOCK (*(struct sca_clock *)ACCU_SCRATCH(cache_pressure_live))
#define CODE ((void *)ACCU_SCRATCH(cache_pressure_code))
#define RSP_PC(word) (SCA_RSP_PC + 4 * ((word) - accu_tiny_rsp))

_Static_assert(sizeof(struct sca_clock) == SCA_SAMPLE_BYTES &&
    offsetof(struct sca_clock, iterations) == SCA_CPU &&
    offsetof(struct row, clock) == 148 && sizeof(struct row) == 564 &&
    offsetof(struct packet, row) == 156 && sizeof REPORT + 64 <= ACCU_probe_packet_BYTES,
    "STR1 mailbox and original CPU sampler ABI");
_Static_assert((SOURCE_PAGE & 0x7ff) == 0 && (SOURCE ^ SOURCE_TOGGLE) + LOCAL_BYTES < SOURCE_PAGE + 2048 &&
    SOURCE_PAGE > CPU_ALIAS + 16 && (CPU_FIRST & 0x1fff) == (CPU_ALIAS & 0x1fff) &&
    ((ACCU_SCRATCH_BASE + PRESS_LIVE_OFFSET) & 0x1fff) == 0x1000 &&
    SCA_CODE_BYTES <= ACCU_cache_pressure_code_BYTES && sizeof CLOCK <= ACCU_cache_pressure_live_BYTES &&
    RWS_POLLS + RWS_ROWS * 4 <= SP_PRIMER_LOCAL && SP_PRIMER_LOCAL + 8 < RWS_LOCAL - 4 &&
    COMMAND + COMMAND_WORDS * 4 < PRIMER && SCAN + PIXELS * 2 < DEPTH,
    "STR1 contained row, fixed cache indices, and non-overlapping guards");

static inline uint32_t *cached(unsigned address)
{
    return (void *)(uintptr_t)(0x80000000 | address);
}

static inline volatile uint32_t *ram(unsigned address)
{
    return UncachedAddr(cached(address));
}

static uint32_t hash(const volatile uint32_t *words, unsigned count)
{
    uint32_t h = 2166136261u;
    for (unsigned i = 0; i < count; ++i)
        h = (h ^ words[i]) * 16777619u;
    return h;
}

static bool quiet(void)
{
    volatile const uint32_t *const ai = (void *)0xa4500000;
    volatile const uint32_t *const pi = (void *)0xa4600010;
    volatile const uint32_t *const si = (void *)0xa4800018;
    return (sp[4] & 0xd) == 1 && !(sp[5] | sp[6]) && !ai[1] &&
        !(ai[3] & 0xc0000000u) && !((*pi | *si) & 3);
}

static bool video(unsigned horizontal)
{
    const uint32_t mode[] = {
        VI_CONTROL, SCAN, WIDTH, 1023, 0, 0x03e52239, 525, 3093, 0x0c150c15,
        horizontal, V_WINDOW, 0x000e0204, 512, 1024,
    };
    vi[0] = 0;
    for (unsigned i = 1; i < sizeof mode / sizeof *mode; ++i)
        if (i != 4)
            vi[i] = mode[i];
    dma_barrier();
    return accu_vi_start_scanout(mode[0], mode[9], mode[10]);
}

static void surface(unsigned address, unsigned value)
{
    data_cache_hit_writeback_invalidate(cached(address) - 8, (PIXELS / 2 + 16) * 4);
    volatile uint32_t *const base = ram(address - 32);
    for (unsigned i = 0; i < GUARD_PIXELS / 2; ++i)
        base[i] = base[(PIXELS + GUARD_PIXELS) / 2 + i] = PIXEL_GUARD * 0x10001u;
    for (unsigned i = 0; i < PIXELS / 2; ++i)
        base[GUARD_PIXELS / 2 + i] = value * 0x10001u;
}

static bool prime_draw(void)
{
    /* The resident texture and generated 20 by 20 shaded Z draw use the
     * CRP1/SCA1 list shape and physical addresses. */
    const uint64_t combiner = RDPQ_COMBINER_TEX_SHADE;
    const uint32_t words[] = {
        0xe7000000, 0, 0xed000000, (WIDTH * 4 << 12) | HEIGHT * 4,
        0xff100000 | (WIDTH - 1), COLOR, 0xfe000000, DEPTH,
        0xef882c3f, 0x00442478, 0xfd100007, TEXTURE, 0xf5100000, 0x07000000,
        0xe6000000, 0, 0xf3000000, 0x07007000, 0xe7000000, 0,
        0xf5100400, 0x00080200, 0xf2000000, 0x0001c000,
        0xfc000000 | ((combiner >> 32) & 0xffffff), (uint32_t)combiner, 0xe9000000, 0,
    };
    memcpy(cached(PRIMER), words, sizeof words);
    data_cache_hit_writeback(cached(PRIMER), sizeof words);
    dma_barrier();
    dpc[DPC_START] = PRIMER;
    dpc[DPC_END] = PRIMER + sizeof words;
    dma_barrier();
    const bool complete = accu_rdp_wait_dp();
    *mi_mode = 0x800;
    dma_barrier();
    return complete && !(*mi_interrupt & MI_DP) && dpc[DPC_CURRENT] == PRIMER + sizeof words &&
        !(dpc[DPC_STATUS] & DPC_IDLE);
}

static void plan_draw(void)
{
    enum { TOP = 8 * 4, BOTTOM = 28 * 4, LEFT = 16 << 16, RIGHT = 36 << 16 };
    static const uint32_t triangle[DRAW_WORDS] = {
        [0] = 0x0f800000 | BOTTOM, [1] = (BOTTOM << 16) | TOP,
        [2] = RIGHT, [4] = LEFT, [6] = RIGHT,
        [8] = 0x00f00000, [9] = 0x000000ff, [25] = 0x00010000, [40] = 0x59000000,
    };
    uint32_t *const list = cached(COMMAND);
    for (unsigned i = 0; i < DRAWS; ++i)
        memcpy(list + i * DRAW_WORDS, triangle, sizeof triangle);
    list[COMMAND_WORDS - 2] = 0xe9000000;
    list[COMMAND_WORDS - 1] = 0;
    data_cache_hit_writeback(list, COMMAND_WORDS * 4);
}

static unsigned source_for(unsigned i)
{
    return SOURCE ^ ((i & 1) * SOURCE_TOGGLE);
}

static uint32_t source_word(unsigned address)
{
    const unsigned offset = address - SOURCE_PAGE;
    return 0x367e194du ^ ((offset / RWS_STRIDE) * 0x13579bdfu) ^ ((offset % RWS_STRIDE / 4) * 0x01000101u);
}

static uint32_t local_word(unsigned i)
{
    return 0xe9c74d93u ^ (i * 0x10204081u);
}

static bool stage_sp(const struct row *r)
{
    const unsigned size = accu_tiny_rsp_end - accu_tiny_rsp;
    if (SCA_RSP_PC + size * 4 > 4096)
        return false;
    for (unsigned i = 0; i < size; ++i)
        imem[SCA_RSP_PC / 4 + i] = accu_tiny_rsp[i];
    imem[RSP_PC(accu_tiny_advance) / 4] = 0x3a100000 | SOURCE_TOGGLE; /* XORI s0,s0,toggle. */
    if (!r->live)
        for (unsigned i = 0; i < 3; ++i)
            imem[RSP_PC(accu_tiny_issue) / 4 - i] = 0;

    for (unsigned i = 0; i < RWS_ROWS; ++i)
        dmem[RWS_POLLS / 4 + i] = 0;
    volatile uint32_t *const local = dmem + RWS_LOCAL / 4;
    local[-1] = local[LOCAL_BYTES / 4] = GUARD;
    for (unsigned i = 0; i < LOCAL_BYTES / 4; ++i)
        local[i] = local_word(i);
    dmem[RWS_ADDRESS / 4] = SOURCE;
    dmem[RWS_LENGTH / 4] = r->width - 1;
    dmem[RWS_COUNT / 4] = RWS_ROWS;
    dmem[RWS_PRE_PC / 4] = RSP_PC(accu_tiny_poll);
    dmem[RWS_POST_PC / 4] = RSP_PC(accu_tiny_after_pad) - (RWS_PHASES - 1) * 4;
    dmem[RWS_DONE / 4] = dmem[RWS_SUM / 4] = 0;
    dmem[SP_PRIMER_LOCAL / 4] = dmem[SP_PRIMER_LOCAL / 4 + 1] = 0;
    *pc = SCA_RSP_PC;
    sp[4] = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_BROKE |
        SP_WSTATUS_CLEAR_SSTEP | SP_WSTATUS_SET_INTR_BREAK;
    sp[0] = SP_PRIMER_LOCAL;
    sp[1] = SP_PRIMER;
    dma_barrier();
    sp[2] = 7;
    dma_barrier();
    const uint32_t start = TICKS_READ();
    while ((sp[5] | sp[6]) && TICKS_READ() - start < TICKS_FROM_MS(2)) {}
    return quiet() && dmem[SP_PRIMER_LOCAL / 4] == SP_PRIMER_WORD &&
        dmem[SP_PRIMER_LOCAL / 4 + 1] == ~SP_PRIMER_WORD;
}

static void seed_line(unsigned address, unsigned link)
{
    data_cache_hit_writeback_invalidate(cached(address), 16);
    volatile uint32_t *const word = ram(address);
    word[0] = 0x80000000 | link;
    word[1] = 0;
    word[2] = GUARD;
    word[3] = GUARD ^ address;
}

static void stage_cpu(const struct row *r, unsigned end)
{
    const unsigned second = r->clean ? CPU_ALIAS : CPU_HOT;
    seed_line(CPU_FIRST, second);
    seed_line(second, CPU_FIRST);
    seed_line(CPU_SINK, 0);
    CLOCK = (struct sca_clock){
        .end = end, .first = 0x80000000 | CPU_FIRST, .second = 0x80000000 | second,
        .store = 0x80000000 | CPU_SINK, .observer = r->treatment == DRAW_IRQ,
    };
    dma_barrier();
}

static bool check_cpu(struct row *r)
{
    const struct sca_clock *const c = &r->clock;
    const unsigned second = r->clean ? CPU_ALIAS : CPU_HOT;
    const uint32_t second_tag = ((second >> 4) & 0xffffff00) | 0xc0;
    const uint32_t first_tag = r->clean ? second_tag : ((CPU_FIRST >> 4) & 0xffffff00) | 0xc0;
    bool good = c->iterations && c->next == c->first &&
        (c->pre_tags[0] & 0xffffffc0) == first_tag && (c->post_tags[0] & 0xffffffc0) == first_tag &&
        (c->pre_tags[1] & 0xffffffc0) == second_tag && (c->post_tags[1] & 0xffffffc0) == second_tag;
    data_cache_hit_writeback(cached(CPU_SINK), 16);
    dma_barrier();
    r->cpu_backing = ram(CPU_SINK)[1];
    const unsigned address[] = {CPU_FIRST, second, CPU_SINK};
    const uint32_t next[] = {c->second, c->first, 0x80000000};
    for (unsigned i = 0; i < 3; ++i) {
        const volatile uint32_t *const words = ram(address[i]);
        good &= words[0] == next[i] && words[1] == (i == 2 ? c->iterations : 0) &&
            words[2] == GUARD && words[3] == (GUARD ^ address[i]);
    }
    return good;
}

static bool check_payload(struct row *r, uint32_t source_hash)
{
    const unsigned words = r->width / 4;
    const unsigned final = source_for(RWS_ROWS - 1);
    const volatile uint32_t *const local = dmem + RWS_LOCAL / 4;
    bool good = local[-1] == GUARD && local[LOCAL_BYTES / 4] == GUARD &&
        dmem[SP_PRIMER_LOCAL / 4] == SP_PRIMER_WORD && dmem[SP_PRIMER_LOCAL / 4 + 1] == ~SP_PRIMER_WORD;
    uint32_t sum = 0;
    for (unsigned i = 0; i < RWS_ROWS; ++i) {
        r->polls[i] = dmem[RWS_POLLS / 4 + i];
        good &= r->live ? r->polls[i] > 0 : r->polls[i] == 1;
        const unsigned address = source_for(i);
        sum += r->live ? source_word(address) + source_word(address + r->width - 4)
            : local_word(0) + local_word(words - 1);
    }
    for (unsigned i = 0; i < LOCAL_BYTES / 4; ++i)
        good &= local[i] == (r->live && i < words ? source_word(final + i * 4) : local_word(i));
    r->local_hash = hash(local - 1, LOCAL_BYTES / 4 + 2);
    r->source_hash = hash(ram(SOURCE_PAGE), 2048 / 4);
    return good && r->sum == sum && r->source_hash == source_hash;
}

static bool check_surfaces(struct row *r, bool draw)
{
    const volatile uint16_t *const c = (const volatile uint16_t *)ram(COLOR - 32);
    const volatile uint16_t *const z = (const volatile uint16_t *)ram(DEPTH - 32);
    for (unsigned i = 0; i < PIXELS; ++i) {
        r->color_touched += c[GUARD_PIXELS + i] != BG;
        r->depth_touched += z[GUARD_PIXELS + i] != FAR_Z;
    }
    for (unsigned i = 0; i < GUARD_PIXELS; ++i) {
        r->guards += c[i] != PIXEL_GUARD || z[i] != PIXEL_GUARD;
        r->guards += c[PIXELS + GUARD_PIXELS + i] != PIXEL_GUARD || z[PIXELS + GUARD_PIXELS + i] != PIXEL_GUARD;
    }
    r->color_hash = hash(ram(COLOR), PIXELS / 2);
    r->depth_hash = hash(ram(DEPTH), PIXELS / 2);
    const unsigned touched = draw ? 20 * 20 : 0;
    return !r->guards && r->color_touched == touched && r->depth_touched == touched;
}

static struct sp_state state(void)
{
    return (struct sp_state){sp[4], *pc & 0xffc, sp[0], sp[1], sp[2], sp[3]};
}

static bool park_dpc(void)
{
    dpc[DPC_START] = COMMAND;
    dpc[DPC_END] = COMMAND;
    *mi_mask = 0x556; /* Observe only MI.SP through Cause.IP2. */
    dma_barrier();
    const uint32_t start = TICKS_READ();
    while (TICKS_READ() - start < TICKS_FROM_MS(3))
        if (dpc[DPC_CURRENT] == COMMAND && !(dpc[DPC_STATUS] & (DPC_IDLE & ~0x20)))
            return *mi_mask == MI_SP && !(*mi_interrupt & (MI_SP | MI_DP));
    return false;
}

static bool phase_ok(const struct sca_clock *c, bool draw)
{
    return c->stage == (draw ? 7 : 3) && c->previous == SCA_LINE - 2 && c->beam == SCA_LINE &&
        c->edge_hi - c->edge_lo < 128 && c->offer_lo - c->edge_hi >= SCA_END_AGE &&
        c->offer_lo - c->edge_hi < SCA_END_AGE + 32 && c->offer_hi - c->offer_lo < 64 &&
        c->release_lo - c->edge_hi >= SCA_SP_AGE && c->release_lo - c->edge_hi < SCA_SP_AGE + 32 &&
        c->release_hi - c->release_lo < 64 && c->sp_first_hi - c->release_hi < SCA_LIMIT &&
        c->sp_first_hi - c->sp_last_lo < 1024 && c->current.lo - c->sp_first_hi < 128;
}

static void capture(struct row *r, const struct packet *p, uint32_t source_hash)
{
    const bool draw = r->treatment >= DRAW_CURRENT;
    const unsigned end = draw ? p->command_end : COMMAND;
    surface(COLOR, BG);
    surface(DEPTH, FAR_Z);
    if (!quiet() || (draw && !prime_draw()) || !stage_sp(r) || !park_dpc()) {
        r->flags |= BAD_SETUP;
        return;
    }
    r->before = state();
    stage_cpu(r, end);
    r->ri_before = *ri;
    ((void (*)(struct sca_clock *))(uintptr_t)CODE)(&CLOCK);
    r->clock = CLOCK;
    const struct sca_clock *const c = &r->clock;
    r->after = state();
    r->groups = dmem[RWS_DONE / 4];
    r->sum = dmem[RWS_SUM / 4];
    if ((r->after.status & 15) != 3 || r->after.pc != p->sp_break + 4 ||
        r->groups != RWS_ROWS || !(c->cause & 0x400) ||
        (r->live ? (r->after.dram != source_for(RWS_ROWS - 1) + r->width ||
                    r->after.mem != RWS_LOCAL + r->width || r->after.rd != 0xff8) :
                   (r->after.mem != r->before.mem || r->after.dram != r->before.dram ||
                    r->after.rd != r->before.rd || r->after.wr != r->before.wr)))
        r->flags |= BAD_SP;

    const uint32_t start = TICKS_READ();
    if (draw)
        while (TICKS_READ() - start < TICKS_FROM_MS(20) &&
               (!(*mi_interrupt & MI_DP) || dpc[DPC_CURRENT] != end || (dpc[DPC_STATUS] & DPC_IDLE))) {}
    r->pending = *mi_interrupt;
    r->start = dpc[DPC_START];
    r->end = dpc[DPC_END];
    r->current = dpc[DPC_CURRENT];
    r->dpc_status = dpc[DPC_STATUS];
    if (r->start != COMMAND || r->end != end || r->current != end ||
        (r->dpc_status & (draw ? DPC_IDLE : DPC_IDLE & ~0x20)) ||
        (r->pending & (MI_SP | MI_DP)) != (draw ? MI_SP | MI_DP : MI_SP) ||
        c->before_sp.value < COMMAND || c->current.value < c->before_sp.value || c->current.value > end ||
        ((c->before_sp.value | c->current.value) & 7) ||
        (draw && (r->treatment == DRAW_IRQ ? !(c->dp_first.value & MI_DP) : c->dp_first.value != end)))
        r->flags |= BAD_DP;
    if (!(r->flags & (BAD_SP | BAD_DP)))
        r->ri_after = *ri;
    sp[4] = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_BROKE;
    *mi_mode = 0x800;
    dma_barrier();
    r->ack = *mi_interrupt;
    if (r->ack & (MI_SP | MI_DP))
        r->flags |= BAD_DP;
    if (!phase_ok(c, draw) || !(r->ri_before & r->ri_after & 0x20000) || vi[0] != VI_CONTROL ||
        vi[1] != SCAN || vi[2] != WIDTH || vi[9] != (r->treatment == CLOSED ? 0 : H_OPEN) ||
        vi[10] != V_WINDOW || vi[12] != 512 || vi[13] != 1024)
        r->flags |= BAD_PHASE;
    if (r->flags & (BAD_SP | BAD_DP))
        return;
    if (!check_cpu(r))
        r->flags |= BAD_CPU;
    const bool render_ok = check_surfaces(r, draw);
    r->command_hash = hash(ram(COMMAND), COMMAND_WORDS);
    if (!check_payload(r, source_hash) || !render_ok || r->command_hash != p->command_hash)
        r->flags |= BAD_DATA;
}

static struct row plan(unsigned visit, unsigned i)
{
    static const unsigned widths[] = {8, 16, 32, 48};
    const unsigned treatment = i < CLOSED_ARMS ? CLOSED : OPEN + (i - CLOSED_ARMS) / OPEN_ARMS;
    const unsigned arm = i < CLOSED_ARMS ? i : (i - CLOSED_ARMS) % OPEN_ARMS;
    return (struct row){
        .visit = visit, .treatment = treatment, .live = arm % 2, .clean = arm / 2 % 2,
        .width = widths[arm / 4 * (treatment == CLOSED ? 1 : 2)],
    };
}

static void check_pairs(struct packet *p)
{
    uint32_t colors[2] = {0}, depths[2] = {0};
    bool seen[2] = {false};
    for (unsigned i = 0; i < p->completed; ++i) {
        const struct row *const r = &p->row[i];
        const unsigned draw = r->treatment >= DRAW_CURRENT;
        if (seen[draw] && (r->color_hash != colors[draw] || r->depth_hash != depths[draw]))
            p->flags |= BAD_DATA;
        colors[draw] = r->color_hash;
        depths[draw] = r->depth_hash;
        seen[draw] = true;
    }
}

struct window { int32_t lo, hi; };

static struct window difference(struct window a, struct window b)
{
    return (struct window){a.lo - b.hi, a.hi - b.lo};
}

static struct window sp_duration(const struct sca_clock *c)
{
    return (struct window){(int32_t)(c->sp_last_lo - c->release_hi),
                           (int32_t)(c->sp_first_hi - c->release_lo)};
}

static void intersect(struct window *phase, uint32_t lo, uint32_t hi, const struct sca_clock *c)
{
    const int32_t first = (int32_t)(lo - c->edge_hi);
    const int32_t last = (int32_t)(hi - c->edge_lo);
    if (first > phase->lo)
        phase->lo = first;
    if (last < phase->hi)
        phase->hi = last;
}

static void score_closed(struct packet *p)
{
    for (unsigned visit = 0; visit < 2; ++visit)
        for (unsigned arm = 0; arm < CLOSED_ARMS; arm += 4) {
            struct window offer = {0, INT32_MAX}, release = offer;
            struct window times[4];
            for (unsigned i = 0; i < 4; ++i) {
                const unsigned index = visit ? PER_VISIT - 1 - arm - i : arm + i;
                const struct sca_clock *const c = &p->row[visit * PER_VISIT + index].clock;
                times[i] = sp_duration(c);
                intersect(&offer, c->offer_lo, c->offer_hi, c);
                intersect(&release, c->release_lo, c->release_hi, c);
            }
            if (offer.lo > offer.hi || release.lo > release.hi) {
                p->flags |= BAD_PHASE;
                continue;
            }
            const struct window warm = difference(times[1], times[0]);
            const struct window clean = difference(times[3], times[2]);
            const struct window displacement = difference(clean, warm);
            /* Broad physical pilot bands shared by the four contained widths.
             * Keep the BUSY polling quantization and raw Count brackets
             * separate from this CPU completion grade. */
            accu_timing_overlaps(warm.lo, warm.hi, 875, 1150);
            accu_timing_overlaps(displacement.lo, displacement.hi, 375, 950);
        }
}

static void tiny_read(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;

    const uint32_t status = C0_STATUS();
    C0_WRITE_STATUS(status & ~1u);
    struct packet *const p = &REPORT;
    *p = (struct packet){
        .magic = MAGIC, .version = 1, .count = ROWS, .stride = sizeof(struct row), .per_visit = PER_VISIT,
        .source = SOURCE, .toggle = SOURCE_TOGGLE, .primer = SP_PRIMER, .local = RWS_LOCAL,
        .rows = RWS_ROWS, .issue_to_poll = 3, .poll_period = 3, .cpu_code = (uintptr_t)CODE,
        .cpu_lw = (uintptr_t)CODE + (accu_tiny_load_group - accu_tiny_cpu) * 4,
        .live = (uintptr_t)&CLOCK, .cpu_first = CPU_FIRST, .cpu_hot = CPU_HOT, .cpu_alias = CPU_ALIAS,
        .cpu_sink = CPU_SINK, .sp_start = SCA_RSP_PC, .sp_offer = RSP_PC(accu_tiny_issue),
        .sp_poll = RSP_PC(accu_tiny_poll), .sp_break = RSP_PC(accu_tiny_break),
        .line = SCA_LINE, .end_age = SCA_END_AGE, .release_age = SCA_SP_AGE,
        .command = COMMAND, .command_end = COMMAND + COMMAND_WORDS * 4, .scan = SCAN, .color = COLOR,
        .depth = DEPTH, .texture = TEXTURE, .vi_control = VI_CONTROL, .h_open = H_OPEN, .v_window = V_WINDOW,
    };
    if (accu_tiny_cpu_padding - accu_tiny_cpu > SCA_CODE_BYTES / 4) {
        p->flags = BAD_SETUP;
        goto done;
    }
    data_cache_hit_writeback_invalidate(cached(SOURCE_PAGE), 2048);
    for (unsigned i = 0; i < 2048 / 4; ++i)
        ram(SOURCE_PAGE)[i] = source_word(SOURCE_PAGE + i * 4);
    const uint32_t source_hash = hash(ram(SOURCE_PAGE), 2048 / 4);
    data_cache_hit_writeback_invalidate(cached(SP_PRIMER), 16);
    ram(SP_PRIMER)[0] = SP_PRIMER_WORD;
    ram(SP_PRIMER)[1] = ~SP_PRIMER_WORD;
    for (unsigned i = 0; i < 16; ++i)
        cached(TEXTURE)[i] = 0xd687d687;
    data_cache_hit_writeback(cached(TEXTURE), 64);
    surface(SCAN, 0x39cf);
    p->scan_hash = hash(ram(SCAN - 32), PIXELS / 2 + 16);
    plan_draw();
    p->command_hash = hash(ram(COMMAND), COMMAND_WORDS);
    accu_install_code(CODE, accu_tiny_cpu, SCA_CODE_BYTES);
    unsigned last_h = UINT32_MAX;
    for (unsigned i = 0; i < p->count; ++i) {
        const unsigned visit = i / PER_VISIT, index = i % PER_VISIT;
        struct row *const r = &p->row[p->completed++];
        *r = plan(visit, visit ? PER_VISIT - 1 - index : index);
        const unsigned horizontal = r->treatment == CLOSED ? 0 : H_OPEN;
        if (horizontal != last_h && !video(horizontal))
            r->flags = BAD_SETUP;
        else
            capture(r, p, source_hash);
        last_h = horizontal;
        p->flags |= r->flags;
        if (r->flags & (BAD_SETUP | BAD_SP | BAD_DP))
            break;
    }
    if (!p->flags) {
        check_pairs(p);
        if (p->completed == p->count && !p->flags)
            score_closed(p);
    }
    if (p->scan_hash != hash(ram(SCAN - 32), PIXELS / 2 + 16))
        p->flags |= BAD_DATA;
done:
    C0_WRITE_STATUS(status);
    accu_probe_capture(TEST_ID, p, offsetof(struct packet, row) + p->completed * sizeof(struct row));
    accu_exact(result, p->flags, 0);
    if (!p->flags)
        accu_exact(result, p->completed, p->count);
}

ACCU_TEST_TABLE(accu_sp_tiny_read_tests) = {
    ACCU_ON_DEMAND(TEST_ID, "sp.tiny-read-pressure", tiny_read,
                   .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI),
    {0},
};
