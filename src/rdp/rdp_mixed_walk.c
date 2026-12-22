#include "memory/memory_map.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdp_mixed_walk_layout.h"
#include "rdp_cache_pressure_layout.h"
#include "rdp_sustained_rsp_layout.h"
#include "rdp_test.h"
#include "rdp_vi.h"
#include "scratch_code.h"

#include <rdk.h>
#include <stddef.h>
#include <string.h>

enum {
    ID = 1586, SHORT_ID = 1587, MAGIC = 0x4d574631, /* MWF1 */
    BG = 0x296b, FAR_Z = 0xfffc, GUARD = 0x38e7,
    DPC_IDLE_MASK = 0x772, PIPE_BUSY = 0x20, FREEZE = 2, DPC_FREEZE = 8, DPC_THAW = 4,
    H_OPEN = 0x006c02ec, V_WINDOW = 0x002501ff, VI_CONTROL = 0x13016,
    CLOSED_MIXED_LEAD = 16,
};
#define dp dpc
#define mi mi_interrupt
#define fence dma_barrier
#include "rdp_cache_pressure_common.inc"

enum {
    DRAINED, FROZEN, RASTER, SP_ONLY, JOINT, NOP, NOP_SP, BACKGROUNDS,
    VISITS = 2, PHASES = 2, VIDEO = 2, CPU_MODES = 2,
    PER_VISIT = BACKGROUNDS * PHASES * VIDEO * CPU_MODES,
    ROWS = VISITS * PER_VISIT, SHORT_ROWS = 7,
    DEPTH = 0x3c8000, DRAW_COUNT = 64, TRI_WORDS = 44,
    LIST_WORDS = DRAW_COUNT * TRI_WORDS + 2, END = PRESS_COMMAND + LIST_WORDS * 4,
    DRAW_WIDTH = 20, DRAW_ROWS = 20, DRAW_X = 16, DRAW_Y = 8,
    VICTIM = PRESS_CPU + PRESS_D_LINE + PRESS_D_ALIAS, DEMAND = PRESS_CPU + PRESS_D_LINE,
    WRITES = MW_GROUPS * 4, DESCRIPTORS = MW_GROUPS * SCA_DESC_PER_GROUP,
    SP_GUARD = 0x624bd739, SP_OLD = 0x624bd738, SP_LOCAL = 0x426acf05,
    MI_SP = 1, BAD_SETUP = 1, BAD_PHASE = 2, BAD_CPU = 4, BAD_DPC = 8, BAD_SP = 16,
    BAD_SURFACE = 32, BAD_CONTROL = 64,
    ENDPOINT_BUDGET = 250000, ENDPOINT_STEP = 64,
};

struct stamps { uint32_t lo, hi; };
struct reg_cut { uint32_t lo, value, hi; };
struct snapshot {
    struct reg_cut current;
    uint32_t start, end, status, mi, beam, sp, dram, rd, close;
};
struct tag { uint32_t pre_i, pre_d, post_i, post_d; };
struct sample {
    uint32_t end, offer_port, release_command, i, d, i_seed, d_seed, mixed, age;
    uint32_t previous, beam;
    struct stamps edge, offer, release;
    uint32_t open, close, sum, count;
    struct snapshot before, after;
    uint32_t offer_word;
    uint64_t trace[3];
    uint32_t tag_lo, tag_hi;
    struct tag tags[MW_STEPS];
};
struct transition { struct reg_cut last, first; };
struct row {
    uint32_t visit, background, mixed, shift, visible, flags, command_hash, color_hash, depth_hash;
    uint32_t color_pixels, depth_pixels, render_errors, data_errors, sp_errors;
    uint32_t ri_before, ri_after, h_start, v_start;
    struct stamps early_offer, thaw;
    struct transition terminal, irq;
    uint32_t final_start, final_end, final_current, final_status, final_mi, ack;
    uint32_t sp_pc, sp_status, sp_mem, sp_dram, sp_rd, sp_wr, sp_done, sp_sum;
    uint32_t sp_base[4], frozen_color, frozen_depth;
    struct sample sample;
};
struct packet {
    uint32_t magic, version, count, completed, flags, stride, elapsed, per_visit;
    uint32_t start, end, color, depth, texture, scan, sampler, lw_pc, call_pc, live;
    uint32_t i, d, i_alias, d_alias, beam, end_age, release_age, work_age, steps, trace;
    uint32_t sp_source, sp_dest, sp_start, sp_break, groups, scan_hash, saved_mask, restored_mask;
    struct row rows[ROWS];
};

#define LIVE (*(struct sample *)ACCU_SCRATCH(isolated_fill_live))
#define REPORT (*(struct packet *)ACCU_SCRATCH(probe_packet))
#define CODE ((void *)ACCU_SCRATCH(cache_pressure_code))
#define CODE_PC(sym) ((uintptr_t)CODE + 4 * ((sym) - accu_mw_code))

extern const uint32_t accu_mw_code[], accu_mw_code_end[], accu_mw_lw[], accu_mw_call[], accu_mw_target[];
extern const uint32_t accu_mw_rsp[], accu_mw_rsp_end[], accu_mw_rsp_break[];

static volatile uint32_t *const vi = (void *)0xa4400000;
static volatile uint32_t *const sp = (void *)0xa4040000;
static volatile uint32_t *const dmem = (void *)0xa4000000;
static volatile uint32_t *const pc = (void *)0xa4080000;
static volatile uint32_t *const mi_mask = (void *)0xa430000cu;
static volatile const uint32_t *const ri = (void *)0xa4700010;
static volatile const uint32_t *const ai = (void *)0xa4500000;
static volatile const uint32_t *const pi = (void *)0xa4600010;
static volatile const uint32_t *const si = (void *)0xa4800018;

_Static_assert(offsetof(struct sample, previous) == MW_EDGE && offsetof(struct sample, offer) == MW_END_BRACKET &&
               offsetof(struct sample, release) == MW_RELEASE_BRACKET && offsetof(struct sample, open) == MW_OPEN &&
               offsetof(struct sample, before) == MW_BEFORE && offsetof(struct sample, after) == MW_AFTER &&
               offsetof(struct sample, offer_word) == MW_OFFER_WORD && offsetof(struct sample, trace) == MW_PACKED &&
               offsetof(struct sample, tags) == MW_TAGS && sizeof(struct snapshot) == MW_SNAP_SIZE &&
               offsetof(struct snapshot, close) == MW_CUT_CLOSE && offsetof(struct packet, rows) == 144 &&
               sizeof(LIVE) <= ACCU_isolated_fill_live_BYTES && sizeof(REPORT) + 64 <= ACCU_probe_packet_BYTES,
               "MWF1 sampler and mailbox layout");
_Static_assert((int)END < PRESS_PRIMER && PRESS_PRIMER + 256 < PRESS_COLOR - 32 &&
               DEPTH - 32 >= ACCU_EXPANSION_FIXTURE_BASE && DEPTH + PRESS_PIXELS * 2 + 32 < 0x400000 &&
               (int)PRESS_COLOR >= 0x400000 && PRESS_COLOR + PRESS_PIXELS * 2 + 32 < PRESS_TEXTURE &&
               PRESS_TEXTURE + 64 < PRESS_SCAN && VICTIM + MW_STEPS * 16 < SCA_SOURCE - 4 &&
               SCA_SOURCE + MW_GROUPS * SCA_SOURCE_STEP < SCA_DEST - 4 &&
               SCA_DEST + WRITES * SCA_DEST_STEP + 4 < PRESS_COMMAND &&
               ((ACCU_SCRATCH_BASE + ACCU_isolated_fill_live_OFFSET) & 0x1fff) + sizeof(LIVE) <= (DEMAND & 0x1fff) &&
               ((ACCU_SCRATCH_BASE + ACCU_cache_pressure_code_OFFSET) & 0x3fff) >=
               (PRESS_CPU & 0x3fff) + MW_STEPS * 32, "MWF1 fixed disjoint code, tags, lists and surfaces");

static inline volatile uint32_t *ram(uint32_t address)
{
    return UncachedAddr(pressure_ram(address));
}

static uint32_t hash(const volatile uint32_t *words, unsigned n)
{
    uint32_t value = 2166136261u;
    for (unsigned i = 0; i < n; ++i)
        value = (value ^ words[i]) * 16777619u;
    return value;
}

static bool idle(void)
{
    return (sp[4] & 0xd) == 1 && !ai[1] && !(ai[3] & 0xc0000000u) && !((*pi | *si) & 3);
}

static bool video(bool visible)
{
    const uint32_t mode[] = {
        VI_CONTROL, PRESS_SCAN, PRESS_WIDTH, 1023, 0, 0x03e52239,
        525, 3093, 0x0c150c15, visible ? H_OPEN : 0, V_WINDOW, 0x000e0204, 512, 1024,
    };
    accu_vi_stop_scanout();
    for (unsigned i = 1; i < sizeof mode / sizeof *mode; ++i)
        if (i != 4)
            vi[i] = mode[i];
    return accu_vi_start_scanout(mode[0], mode[9], mode[10]);
}

static void generate(bool draw)
{
    const unsigned bottom = (DRAW_Y + DRAW_ROWS) * 4;
    const unsigned right = (DRAW_X + DRAW_WIDTH) << 16;
    const uint32_t tri[TRI_WORDS] = {
        [0] = 0x0f800000 | bottom, [1] = (bottom << 16) | (DRAW_Y << 2),
        [2] = right, [4] = DRAW_X << 16, [6] = right,
        [8] = 0x00f00000, [9] = 0x000000ff, [25] = 0x00010000, [40] = 0x59000000,
    };

    uint32_t *const commands = pressure_ram(PRESS_COMMAND);
    for (unsigned i = 0; i < DRAW_COUNT; ++i) {
        if (draw)
            memcpy(commands + i * TRI_WORDS, tri, sizeof tri);
        else
            memset(commands + i * TRI_WORDS, 0, sizeof tri);
    }
    commands[LIST_WORDS - 2] = 0xe9000000;
    commands[LIST_WORDS - 1] = 0;

    data_cache_hit_writeback(commands, LIST_WORDS * 4);
}

static void seed_targets(bool mixed)
{
    const unsigned aliases[] = {PRESS_CPU, PRESS_CPU + PRESS_I_ALIAS};
    for (unsigned i = 0; i < MW_STEPS; ++i)
        for (unsigned bank = 0; bank < 2; ++bank)
            accu_install_code(pressure_ram(aliases[bank] + 32 * i), accu_mw_target, 32);

    data_cache_hit_writeback_invalidate(pressure_ram(DEMAND), MW_STEPS * 16);
    data_cache_hit_writeback_invalidate(pressure_ram(VICTIM), MW_STEPS * 16);
    volatile uint32_t *const target = ram(DEMAND), *const victim = ram(VICTIM);
    for (unsigned i = 0; i < MW_STEPS; ++i) {
        const unsigned j = i * 4;
        target[j] = PRESS_DATA + i;
        victim[j] = ~PRESS_DATA - i;
        target[j + 1] = victim[j + 1] = PRESS_BACKING;
        target[j + 2] = victim[j + 2] = PRESS_D_GUARD_0;
        target[j + 3] = victim[j + 3] = PRESS_D_GUARD_1;
    }
    LIVE.i_seed = (uintptr_t)pressure_ram(aliases[mixed]);
    LIVE.d_seed = (uintptr_t)pressure_ram(mixed ? VICTIM : DEMAND);
}

static uint32_t sp_input(unsigned group, unsigned word)
{
    return 0x367e194d ^ (group * 0x13579bdfu) ^ (word * 0x01000101u);
}

static uint32_t sp_output(unsigned epoch, unsigned word)
{
    return (0xe9c74d93u + epoch) ^ (word * 0x10204081u);
}

static void seed_sp_rdram(void)
{
    data_cache_hit_writeback_invalidate(pressure_ram(SCA_SOURCE - 16), MW_GROUPS * SCA_SOURCE_STEP + 16);
    data_cache_hit_writeback_invalidate(pressure_ram(SCA_DEST - 16), WRITES * SCA_DEST_STEP + 32);
    for (unsigned group = 0; group < MW_GROUPS; ++group) {
        volatile uint32_t *const src = ram(SCA_SOURCE + group * SCA_SOURCE_STEP);
        src[-1] = src[SCA_READ_BYTES / 4] = SP_GUARD;
        for (unsigned i = 0; i < SCA_READ_BYTES / 4; ++i)
            src[i] = sp_input(group, i);
    }

    volatile uint32_t *const dest = ram(SCA_DEST);
    dest[-1] = dest[WRITES * SCA_DEST_STEP / 4] = SP_GUARD;
    for (unsigned i = 0; i < WRITES * SCA_DEST_STEP / 4; ++i)
        dest[i] = SP_OLD;
}

static void stage_sp(unsigned epoch)
{
    volatile uint32_t *const read = dmem + SCA_RSP_READ_LOCAL / 4;
    volatile uint32_t *const write = dmem + SCA_RSP_WRITE_LOCAL / 4;
    read[-1] = read[SCA_READ_BYTES / 4] = SP_GUARD;
    write[-1] = write[SCA_LONG_BYTES / 4] = SP_GUARD;
    for (unsigned i = 0; i < SCA_READ_BYTES / 4; ++i)
        read[i] = SP_LOCAL ^ i;
    for (unsigned i = 0; i < SCA_LONG_BYTES / 4; ++i)
        write[i] = sp_output(epoch, i);
    dmem[SCA_RSP_ENABLED / 4] = 1;
    dmem[SCA_RSP_DONE / 4] = 0;
    dmem[SCA_RSP_SUM / 4] = 0;
    *pc = SCA_RSP_PC;
    sp[0] = SCA_RSP_READ_LOCAL;
    sp[1] = SCA_SOURCE;
    sp[4] = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_BROKE |
            SP_WSTATUS_CLEAR_SSTEP | SP_WSTATUS_SET_INTR_BREAK;
    fence();
}

static bool wait_sp(void)
{
    const uint32_t start = TICKS_READ();
    while (!(*mi & MI_SP) && TICKS_READ() - start < ENDPOINT_BUDGET) {}
    return (*mi & MI_SP) && (sp[4] & 0xf) == 3;
}

static void check_sp(struct row *r, bool active, unsigned epoch, unsigned previous, bool compact)
{
    const volatile uint32_t *const read = dmem + SCA_RSP_READ_LOCAL / 4;
    const volatile uint32_t *const write = dmem + SCA_RSP_WRITE_LOCAL / 4;
    unsigned errors = read[-1] != SP_GUARD || read[SCA_READ_BYTES / 4] != SP_GUARD ||
                      write[-1] != SP_GUARD || write[SCA_LONG_BYTES / 4] != SP_GUARD;
    r->sp_pc = *pc;
    r->sp_status = sp[4];
    r->sp_mem = sp[0];
    r->sp_dram = sp[1];
    r->sp_rd = sp[2];
    r->sp_wr = sp[3];
    r->sp_done = dmem[SCA_RSP_DONE / 4];
    r->sp_sum = dmem[SCA_RSP_SUM / 4];

    uint32_t sum = 0;
    for (unsigned i = 0; i < MW_GROUPS; ++i) {
        const volatile uint32_t *const src = ram(SCA_SOURCE + i * SCA_SOURCE_STEP);
        sum += sp_input(i, 0);
        errors += src[-1] != SP_GUARD || src[SCA_READ_BYTES / 4] != SP_GUARD;
        for (unsigned j = 0; j < SCA_READ_BYTES / 4; j += compact ? 79 : 1)
            errors += src[j] != sp_input(i, j);
    }
    for (unsigned j = 0; j < SCA_READ_BYTES / 4; ++j)
        errors += read[j] != (active ? sp_input(MW_GROUPS - 1, j) : (SP_LOCAL ^ j));

    for (unsigned j = 0; j < SCA_LONG_BYTES / 4; ++j)
        errors += write[j] != sp_output(epoch, j);
    const volatile uint32_t *const dest = ram(SCA_DEST);
    errors += dest[-1] != SP_GUARD || dest[WRITES * SCA_DEST_STEP / 4] != SP_GUARD;
    const unsigned salt = active ? epoch : previous;
    for (unsigned i = 0; i < WRITES; ++i) {
        const unsigned words = (i & 1 ? SCA_LONG_BYTES : SCA_SHORT_BYTES) / 4;
        const volatile uint32_t *const line = dest + i * SCA_DEST_STEP / 4;
        if (compact) {
            errors += line[0] != (salt ? sp_output(salt, 0) : SP_OLD);
            errors += line[words - 1] != (salt ? sp_output(salt, words - 1) : SP_OLD);
            errors += line[words] != SP_OLD;
        } else {
            for (unsigned j = 0; j < SCA_DEST_STEP / 4; ++j)
                errors += line[j] != (salt && j < words ? sp_output(salt, j) : SP_OLD);
        }
    }

    if (active) {
        errors += r->sp_pc != REPORT.sp_break + 4 || (r->sp_status & 0xf) != 3 ||
                  r->sp_done != DESCRIPTORS || r->sp_sum != sum ||
                  r->sp_dram != SCA_DEST + (WRITES - 1) * SCA_DEST_STEP + SCA_LONG_BYTES ||
                  r->sp_mem != SCA_RSP_WRITE_LOCAL + SCA_LONG_BYTES ||
                  r->sp_rd != 0xff8 || r->sp_wr != 0xff8;
    } else {
        errors += r->sp_pc != SCA_RSP_PC || (r->sp_status & 0xf) != 1 || r->sp_done || r->sp_sum ||
                  r->sp_dram != r->sp_base[1] || r->sp_mem != r->sp_base[0] ||
                  r->sp_rd != r->sp_base[2] || r->sp_wr != r->sp_base[3];
    }
    r->sp_errors = errors;

    if (errors)
        r->flags |= BAD_SP;
}

static uint32_t tag(uint32_t address, bool instruction)
{
    return ((address >> 4) & 0xffffff00u) | (instruction ? 0x80 : 0xc0);
}

static void check_cpu(struct row *r)
{
    const struct sample *const t = &r->sample;
    const uint32_t sum = PRESS_DATA * (uint32_t)MW_STEPS + MW_STEPS * (MW_STEPS - 1) / 2;
    unsigned errors = t->sum != sum || t->count != MW_STEPS || !t->close || t->close - t->open >= 16000;
    const volatile uint32_t *const backing = ram(DEMAND), *const victims = ram(VICTIM);
    for (unsigned i = 0; i < MW_STEPS; ++i) {
        const struct tag *const a = &t->tags[i];
        const unsigned j = i * 4;
        errors += (a->pre_i & 0xffffffc0u) != tag((t->i_seed & 0x1fffffff) + 32 * i, true);
        errors += (a->pre_d & 0xffffffc0u) != tag((t->d_seed & 0x1fffffff) + 16 * i, false);
        errors += (a->post_i & 0xffffffc0u) != tag(PRESS_CPU + 32 * i, true);
        errors += (a->post_d & 0xffffffc0u) != tag(DEMAND + 16 * i, false);
        errors += backing[j] != PRESS_DATA + i || victims[j] != ~PRESS_DATA - i ||
                  backing[j + 1] != PRESS_BACKING ||
                  victims[j + 1] != (r->mixed && (i & 1) ? 0xa55aa55a : PRESS_BACKING) ||
                  backing[j + 2] != PRESS_D_GUARD_0 || victims[j + 2] != PRESS_D_GUARD_0 ||
                  backing[j + 3] != PRESS_D_GUARD_1 || victims[j + 3] != PRESS_D_GUARD_1;
    }
    uint16_t lower = t->open;

    for (unsigned i = 0; i < MW_TRACE; ++i) {
        const unsigned shift = 16 * (MW_TRACE - 1 - i);
        const uint16_t issue = t->trace[0] >> shift, returned = t->trace[1] >> shift, successor = t->trace[2] >> shift;
        errors += (uint16_t)(issue - lower) > 256 || (uint16_t)(returned - issue) > 256 ||
                  (uint16_t)(successor - returned) > 256;
        lower = successor;
    }
    r->data_errors = errors;
    if (errors)
        r->flags |= BAD_CPU;
}

static void check_surface(struct row *r, bool draw, bool compact)
{
    enum { ROWS_TO_EDGE = DRAW_Y + DRAW_ROWS };
    const volatile uint16_t *const c = (const void *)ram(PRESS_COLOR - 32);
    const volatile uint16_t *const z = (const void *)ram(DEPTH - 32);
    unsigned bad = 0;
    uint32_t ch = 2166136261u, zh = ch;
    for (unsigned y = compact ? DRAW_Y - 1 : 0; y < (compact ? ROWS_TO_EDGE + 1 : PRESS_HEIGHT); ++y)
        for (unsigned x = compact ? DRAW_X - 1 : 0; x < (compact ? DRAW_X + DRAW_WIDTH + 1 : PRESS_WIDTH); ++x) {
            const unsigned offset = 16 + y * PRESS_WIDTH + x;
            const bool covered = draw && x >= DRAW_X && x < DRAW_X + DRAW_WIDTH && y >= DRAW_Y && y < ROWS_TO_EDGE;
            const uint16_t color = c[offset], depth = z[offset];
            r->color_pixels += color != BG;
            r->depth_pixels += depth != FAR_Z;
            bad += (color != BG) != covered || (depth != FAR_Z) != covered;
            ch = (ch ^ color) * 16777619u;
            zh = (zh ^ depth) * 16777619u;
        }

    for (unsigned i = 0; i < 16; ++i)
        bad += c[i] != GUARD || z[i] != GUARD ||
               c[16 + PRESS_PIXELS + i] != GUARD || z[16 + PRESS_PIXELS + i] != GUARD;
    r->render_errors = bad;
    r->color_hash = ch;
    r->depth_hash = zh;
    if (bad)
        r->flags |= BAD_SURFACE;
}

static struct reg_cut read_reg(volatile const uint32_t *reg)
{
    const uint32_t lo = TICKS_READ();
    const uint32_t value = *reg;
    return (struct reg_cut){lo, value, TICKS_READ()};
}

static bool drain(struct row *r, bool already_done)
{
    const uint32_t start = TICKS_READ();
    if (!already_done) {
        /* CURRENT and raw MI.DP have separate last-negative/first-positive
           bounds. The last quiet cut can precede the first endpoint poll. */
        if (r->sample.after.current.value != END)
            r->terminal.last = r->sample.after.current;
        if (r->sample.after.close && !(r->sample.after.mi & MI_DP))
            r->irq.last = (struct reg_cut){r->sample.after.current.hi, r->sample.after.mi, r->sample.after.close};
        do {
            if (!r->terminal.first.hi) {
                const struct reg_cut cut = read_reg(&dp[DPC_CURRENT]);
                *(cut.value == END ? &r->terminal.first : &r->terminal.last) = cut;
            }
            if (!r->irq.first.hi) {
                const struct reg_cut cut = read_reg(mi);
                *(cut.value & MI_DP ? &r->irq.first : &r->irq.last) = cut;
            }
            if (r->terminal.first.hi && r->irq.first.hi)
                break;
            const uint32_t gate = TICKS_READ() + ENDPOINT_STEP;
            while ((int32_t)(TICKS_READ() - gate) < 0) {}
        } while (TICKS_READ() - start < ENDPOINT_BUDGET);
    }

    while ((dp[DPC_STATUS] & DPC_IDLE_MASK) && TICKS_READ() - start < ENDPOINT_BUDGET) {}
    r->final_start = dp[DPC_START];
    r->final_end = dp[DPC_END];
    r->final_current = dp[DPC_CURRENT];
    r->final_status = dp[DPC_STATUS];
    r->final_mi = *mi;
    *mi_mode = 0x800;
    fence();
    return r->final_start == PRESS_COMMAND && r->final_end == END && r->final_current == END &&
           !(r->final_status & DPC_IDLE_MASK) && !(*mi & MI_DP) &&
           (already_done || (r->terminal.first.hi && r->irq.first.hi && (r->final_mi & MI_DP)));
}

static bool submit(struct row *r, bool drained, bool frozen)
{
    if (drained) {
        /* The same list drains before the timed phase in this control. */
        dp[DPC_START] = PRESS_COMMAND;
        fence();
        r->early_offer.lo = TICKS_READ();
        dp[DPC_END] = END;
        fence();
        r->early_offer.hi = TICKS_READ();
        return drain(r, false);
    }

    dp[DPC_START] = PRESS_COMMAND;
    dp[DPC_END] = PRESS_COMMAND;
    fence();
    const uint32_t start = TICKS_READ();
    while ((dp[DPC_CURRENT] != PRESS_COMMAND || (dp[DPC_STATUS] & DPC_BUSY)) &&
           TICKS_READ() - start < ENDPOINT_BUDGET) {}
    if (dp[DPC_CURRENT] != PRESS_COMMAND || (dp[DPC_STATUS] & DPC_BUSY) || (*mi & MI_DP))
        return false;
    /* RCP DPC_STATUS controls the fetch gate independent of the END latch. */
    dp[DPC_STATUS] = frozen ? DPC_FREEZE : 0;
    fence();
    return !!(dp[DPC_STATUS] & FREEZE) == frozen;
}

static void check_window(struct row *r, bool drained, bool frozen, bool dma)
{
    const struct sample *const c = &r->sample;
    const struct snapshot *const first = &c->before, *const last = &c->after;
    if ((c->previous & 0x3fe) != MW_LINE - 2 || (c->beam & 0x3fe) != MW_LINE ||
        c->edge.hi - c->edge.lo >= 128 || c->offer.lo - c->edge.hi - MW_END_AGE >= 32 ||
        c->release.lo - c->edge.hi - MW_RELEASE_AGE >= 32 ||
        c->open - c->edge.hi - c->age >= 32 || c->offer.hi - c->offer.lo >= 64 ||
        c->release.hi - c->release.lo >= 64 || (int32_t)(c->open - first->close) <= 0 ||
        first->current.lo - c->edge.hi - (MW_CPU_AGE - 256) >= 32 ||
        last->current.lo - c->close >= 64 || (r->ri_before & 0x20000) == 0)
        r->flags |= BAD_PHASE;

    if (first->start != PRESS_COMMAND || last->start != PRESS_COMMAND || first->end != END || last->end != END ||
        (first->mi | last->mi) & MI_DP || (first->current.value | last->current.value) & 7 ||
        first->current.value < PRESS_COMMAND || last->current.value < first->current.value ||
        last->current.value > END || !!(first->status & FREEZE) != frozen || !!(last->status & FREEZE) != frozen)
        r->flags |= BAD_DPC;
    if (drained) {
        if (first->current.value != END || last->current.value != END || (first->status | last->status) & DPC_IDLE_MASK)
            r->flags |= BAD_DPC;
    } else if (frozen) {
        /* The frozen pipeline can retain outstanding DMA and PIPE flags.
           Check their stability, the cursor and unpainted backing. */
        if (first->current.value >= END || first->current.value != last->current.value ||
            ((first->status ^ last->status) & (PIPE_BUSY | DMA_BUSY | COMMAND_BUSY)) ||
            r->frozen_color != BG * 0x10001u || r->frozen_depth != FAR_Z * 0x10001u)
            r->flags |= BAD_DPC;
    } else {
        if (first->current.value >= END || last->current.value >= END ||
            !(first->status & PIPE_BUSY) || !(last->status & PIPE_BUSY))
            r->flags |= BAD_DPC;
    }

    if (dma) {
        if ((first->sp | last->sp) & 1 || (first->mi | last->mi) & MI_SP ||
            first->dram == SCA_SOURCE || last->dram == first->dram)
            r->flags |= BAD_SP;
    } else if ((first->sp & 0xf) != 1 || (last->sp & 0xf) != 1 || (first->mi | last->mi) & MI_SP ||
               first->dram != r->sp_base[1] || last->dram != r->sp_base[1] ||
               first->rd != r->sp_base[2] || last->rd != r->sp_base[2]) {
        r->flags |= BAD_SP;
    }
}

static bool trial(struct row *r, unsigned epoch, unsigned previous, bool compact)
{
    const unsigned arm = r->background;
    const bool drained = arm == DRAINED || arm == SP_ONLY || arm == NOP || arm == NOP_SP;
    const bool frozen = arm == FROZEN, draw = arm != NOP && arm != NOP_SP;
    const bool dma = arm == SP_ONLY || arm == JOINT || arm == NOP_SP;
    if (!idle() || !pressure_prime_surfaces(0x00442478, PRESS_COLOR, DEPTH, true)) {
        r->flags = BAD_SETUP;
        return false;
    }
    generate(draw);
    r->command_hash = hash(pressure_ram(PRESS_COMMAND), LIST_WORDS);
    LIVE = (struct sample){
        .end = END, .offer_port = (uintptr_t)&dp[drained ? DPC_STATUS : DPC_END],
        .offer_word = drained ? 0 : END, .release_command = dma ? SP_WSTATUS_CLEAR_HALT : 0,
        .i = (uintptr_t)pressure_ram(PRESS_CPU), .d = (uintptr_t)pressure_ram(DEMAND),
        .mixed = r->mixed, .age = MW_CPU_AGE + r->shift * MW_SHIFT,
    };
    /* The closed unshifted mixed walk can reach the SP-only service
     * transition at the nominal cut. Use the measured earlier plateau
     * for all seven members of that comparison. */
    if (!r->visible && !r->shift && r->mixed)
        LIVE.age -= CLOSED_MIXED_LEAD;
    if (!submit(r, drained, frozen)) {
        /* Release any accepted frozen range before the owner restores DPC. */
        dp[DPC_STATUS] = DPC_THAW;
        fence();
        r->flags = BAD_SETUP;
        return false;
    }
    seed_targets(r->mixed);
    stage_sp(epoch);
    for (unsigned i = 0; i < 4; ++i)
        r->sp_base[i] = sp[i];
    r->ri_before = *ri;
    ((void (*)(struct sample *))CODE)(&LIVE);
    r->sample = LIVE;

    if (frozen) {
        /* Observe payload after the quiet CPU interval and before thaw. */
        const unsigned pixel = DRAW_Y * PRESS_WIDTH + DRAW_X;
        r->frozen_color = *ram(PRESS_COLOR + 2 * pixel);
        r->frozen_depth = *ram(DEPTH + 2 * pixel);
        r->thaw.lo = TICKS_READ();
        dp[DPC_STATUS] = DPC_THAW;
        fence();
        r->thaw.hi = TICKS_READ();
    }

    check_window(r, drained, frozen, dma);
    if (!drain(r, drained))
        r->flags |= BAD_DPC;
    const bool settled = !dma || wait_sp();
    if (!settled)
        r->flags |= BAD_SP;
    r->h_start = vi[9];
    r->v_start = vi[10];
    if (settled) {
        r->ri_after = *ri;
        check_sp(r, dma, epoch, previous, compact);
    }
    *sp_status = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR;
    fence();
    r->ack = *mi;

    if (r->ack & (MI_SP | MI_DP) || r->h_start != (r->visible ? H_OPEN : 0) || r->v_start != V_WINDOW)
        r->flags |= BAD_CONTROL;
    check_cpu(r);
    check_surface(r, draw, compact);
    return settled;
}

static void prepare(void)
{
    uint32_t *const texture = pressure_ram(PRESS_TEXTURE);
    uint32_t *const scan = pressure_ram(PRESS_SCAN);
    for (unsigned i = 0; i < 16; ++i)
        texture[i] = 0xd687d687;
    for (unsigned i = 0; i < PRESS_PIXELS / 2; ++i)
        scan[i] = 0x39cf39cf;
    data_cache_hit_writeback(texture, 64);

    data_cache_hit_writeback(scan, PRESS_PIXELS * 2);
    REPORT.scan_hash = hash(scan, PRESS_PIXELS / 2);
    pressure_prepare_surfaces(PRESS_COLOR, DEPTH);
    seed_sp_rdram();
    accu_install_code(CODE, accu_mw_code, 4 * (accu_mw_code_end - accu_mw_code));
    volatile uint32_t *const imem = (void *)(0xa4001000 + SCA_RSP_PC);
    for (unsigned i = 0; i < accu_mw_rsp_end - accu_mw_rsp; ++i)
        imem[i] = accu_mw_rsp[i];
    fence();
}

static void restore(void)
{
    *sp_status = SP_WSTATUS_SET_HALT;
    if (dp[DPC_STATUS] & (DPC_BUSY | FREEZE)) {
        dp[DPC_STATUS] = DPC_THAW;
        fence();
        if (!accu_rdp_wait_dp())
            dp[DPC_STATUS] = 0x20; /* Flush an abandoned range before restoring ownership. */
    }
    accu_rdp_restore();
    accu_probe_restore_sp_video();
    uint32_t mask = 0;
    for (unsigned i = 0; i < 6; ++i)
        mask |= (REPORT.saved_mask & (1u << i) ? 2u : 1u) << (2 * i);
    *mi_mask = mask;
    fence();
    REPORT.restored_mask = *mi_mask;
}

struct range { int16_t lo, hi; };

static int32_t duration(const struct row *r)
{
    return r->sample.close - r->sample.open;
}

static bool phase_matched(const struct row *const *rows, unsigned count)
{
    int32_t earliest = 0, latest = INT32_MAX;
    for (unsigned i = 0; i < count; ++i) {
        const struct sample *const s = &rows[i]->sample;
        if (s->before.beam != rows[0]->sample.before.beam)
            return false;
        const int32_t lo = s->open - s->edge.hi, hi = s->open - s->edge.lo;
        if (lo > earliest)
            earliest = lo;

        if (hi < latest)
            latest = hi;
    }
    return earliest <= latest;
}

static void check_pair(struct accu_result *result, const struct row *after, const struct row *before,
                       struct range limit)
{
    const struct row *const pair[] = {before, after};
    if (!phase_matched(pair, 2)) {
        REPORT.flags |= BAD_PHASE;
        return;
    }
    accu_timing_check(result, duration(after) - duration(before), limit.lo, limit.hi);
}

/* Compare the CPU walk while the engine is held and while it drains. Group the
 * same walk across cases to keep its own memory demands fixed. */
static void grade_group(struct accu_result *result, const struct row *const arms[BACKGROUNDS],
                        bool mixed, bool visible, bool compact)
{
    /* Physical bands cover reciprocal cold captures and the compact
       opening. Visible SP-only visits include a 5554-Count walk after
       the same first four returns. Keep that late service in the grade. */
    static const struct range mixed_duration[VIDEO][BACKGROUNDS] = {
        {{3990, 4200}, {3990, 4200}, {4420, 4700}, {4830, 5170}, {5080, 5420}, {3990, 4200}, {4830, 5170}},
        {{4120, 4350}, {4120, 4350}, {4900, 5290}, {5000, 5710}, {5410, 5990}, {4120, 4350}, {4980, 5440}},
    };
    static const struct range mixed_delta[VIDEO][4] = {
        {{300, 620}, {720, 1070}, {-380, -65}, {720, 1090}},
        {{680, 1090}, {810, 1460}, {-1000, -125}, {730, 1170}},
    };
    for (unsigned i = 0; i < BACKGROUNDS; ++i) {
        if (!arms[i])
            continue;

        const struct range d = mixed ? mixed_duration[visible][i] : (struct range){921, 924};
        accu_timing_check(result, duration(arms[i]), d.lo, d.hi);
        if (!mixed) {
            for (unsigned j = 0; j < MW_TRACE; ++j) {
                const unsigned shift = 16 * (MW_TRACE - 1 - j);
                const struct sample *const s = &arms[i]->sample;
                const uint32_t issue = s->trace[0] >> shift, returned = s->trace[1] >> shift;
                accu_timing_check(result, (uint16_t)(returned - issue), 2, 2);
            }
        }
    }
    check_pair(result, arms[FROZEN], arms[DRAINED], mixed ? (struct range){-100, 100} : (struct range){-2, 2});

    if (compact && !mixed)
        return;
    const struct range *const limits = mixed_delta[visible];
    check_pair(result, arms[RASTER], arms[DRAINED], mixed ? limits[0] : (struct range){-2, 2});
    check_pair(result, arms[SP_ONLY], arms[DRAINED], mixed ? limits[1] : (struct range){-2, 2});
    const struct row *const quartet[] = {arms[DRAINED], arms[RASTER], arms[SP_ONLY], arms[JOINT]};
    if (!phase_matched(quartet, 4)) {
        REPORT.flags |= BAD_PHASE;
    } else {
        const int32_t interaction = duration(arms[JOINT]) - duration(arms[RASTER]) -
                                    duration(arms[SP_ONLY]) + duration(arms[DRAINED]);

        const struct range limit = mixed ? limits[2] : (struct range){-3, 3};
        accu_timing_check(result, interaction, limit.lo, limit.hi);
    }
    if (!compact)
        check_pair(result, arms[NOP_SP], arms[NOP], mixed ? limits[3] : (struct range){-2, 2});
}

static void score(struct accu_result *result)
{
    if (REPORT.version == 2) {
        const struct row *const mixed[BACKGROUNDS] = {
            &REPORT.rows[0], &REPORT.rows[1], &REPORT.rows[2], &REPORT.rows[3], &REPORT.rows[4],
        };
        const struct row *const resident[BACKGROUNDS] = {&REPORT.rows[5], &REPORT.rows[6]};
        grade_group(result, mixed, true, true, true);
        grade_group(result, resident, false, true, true);
        return;
    }

    for (unsigned v = 0; v < VISITS; ++v)
        for (unsigned b = 0; b < PER_VISIT; b += BACKGROUNDS) {
            const struct row *arms[BACKGROUNDS];
            for (unsigned a = 0; a < BACKGROUNDS; ++a) {
                const unsigned i = b + a;
                arms[a] = &REPORT.rows[v * PER_VISIT + (v ? PER_VISIT - 1 - i : i)];
            }
            grade_group(result, arms, arms[0]->mixed, arms[0]->visible, false);
        }
}

static void report(struct accu_result *result)
{
    if (REPORT.restored_mask != REPORT.saved_mask)
        REPORT.flags |= BAD_CONTROL;
    if (result->kind != ACCU_FAULT) {
        accu_exact(result, REPORT.completed, REPORT.count);
        accu_exact(result, REPORT.flags, 0);
        if (!REPORT.flags && REPORT.completed == REPORT.count) {
            score(result);
            if (REPORT.flags)
                accu_exact(result, REPORT.flags, 0);
        }
    }

    accu_probe_capture(REPORT.version == 2 ? SHORT_ID : ID, &REPORT,
                       offsetof(struct packet, rows) + REPORT.completed * sizeof(struct row));
}

static void run(struct accu_result *result, bool compact)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    const uint32_t saved_mask = *mi_mask;
    if (!accu_probe_claim_rdp_sp_video(result))
        return;

    const uint32_t start = TICKS_READ();
    const uint32_t status = C0_STATUS();
    C0_WRITE_STATUS(status & ~1u);
    memset(&REPORT, 0, offsetof(struct packet, rows));
    REPORT.magic = MAGIC;
    REPORT.version = compact ? 2 : 1;
    REPORT.saved_mask = saved_mask;
    accu_on_cleanup(restore);
    accu_after_cleanup(report);
    REPORT.count = compact ? SHORT_ROWS : ROWS;
    REPORT.stride = sizeof(struct row);
    REPORT.per_visit = compact ? SHORT_ROWS : PER_VISIT;
    REPORT.start = PRESS_COMMAND;
    REPORT.end = END;
    REPORT.color = PRESS_COLOR;
    REPORT.depth = DEPTH;
    REPORT.texture = PRESS_TEXTURE;
    REPORT.scan = PRESS_SCAN;
    REPORT.sampler = (uintptr_t)CODE;
    REPORT.lw_pc = CODE_PC(accu_mw_lw);
    REPORT.call_pc = CODE_PC(accu_mw_call);
    REPORT.live = (uintptr_t)&LIVE;
    REPORT.i = PRESS_CPU;
    REPORT.d = DEMAND;
    REPORT.i_alias = PRESS_CPU + PRESS_I_ALIAS;
    REPORT.d_alias = VICTIM;
    REPORT.beam = MW_LINE;
    REPORT.end_age = MW_END_AGE;
    REPORT.release_age = MW_RELEASE_AGE;
    REPORT.work_age = MW_CPU_AGE;
    REPORT.steps = MW_STEPS;
    REPORT.trace = MW_TRACE;
    REPORT.sp_source = SCA_SOURCE;
    REPORT.sp_dest = SCA_DEST;
    REPORT.sp_start = SCA_RSP_PC;
    REPORT.sp_break = SCA_RSP_PC + 4 * (accu_mw_rsp_break - accu_mw_rsp);
    REPORT.groups = MW_GROUPS;
    prepare();

    unsigned old_visible = VIDEO, previous_dma = 0;
    uint32_t witness[2][3] = {{0}};
    for (unsigned ordinal = 0; ordinal < REPORT.count; ++ordinal) {
        struct row *const r = &REPORT.rows[ordinal];
        memset(r, 0, sizeof *r);
        if (compact) {
            r->background = ordinal < 5 ? ordinal : ordinal - 5;
            r->mixed = ordinal < 5;
            /* Use the already qualified second opening. The unshifted
               compact quartet can sit near the late service boundary. */
            r->shift = 1;
            r->visible = 1;
        } else {
            r->visit = ordinal / PER_VISIT;
            const unsigned arm = r->visit ? PER_VISIT - 1 - ordinal % PER_VISIT : ordinal;
            r->background = arm % BACKGROUNDS;
            r->mixed = arm / BACKGROUNDS % CPU_MODES;
            r->shift = arm / (BACKGROUNDS * CPU_MODES) % PHASES;
            r->visible = arm / (BACKGROUNDS * CPU_MODES * PHASES);
        }
        ++REPORT.completed;

        if (r->visible != old_visible && !video(r->visible)) {
            REPORT.flags |= BAD_SETUP;
            break;
        }
        old_visible = r->visible;
        const bool settled = trial(r, ordinal + 1, previous_dma, compact);
        if (r->background == SP_ONLY || r->background == JOINT || r->background == NOP_SP)
            previous_dma = ordinal + 1;
        if (!r->flags) {
            uint32_t *const w = witness[r->background == NOP || r->background == NOP_SP];
            if (!w[0]) {
                w[0] = r->command_hash;
                w[1] = r->color_hash;
                w[2] = r->depth_hash;
            } else if (w[0] != r->command_hash || w[1] != r->color_hash || w[2] != r->depth_hash) {
                r->flags |= BAD_CONTROL;
            }
        }
        REPORT.flags |= r->flags;

        if (!settled || (r->flags & BAD_SETUP))
            break;
    }
    if (hash(ram(PRESS_SCAN), PRESS_PIXELS / 2) != REPORT.scan_hash)
        REPORT.flags |= BAD_CONTROL;
    REPORT.elapsed = TICKS_READ() - start;
    C0_WRITE_STATUS(status);
}

static void full(struct accu_result *result) { run(result, false); }
static void compact(struct accu_result *result) { run(result, true); }

ACCU_TEST_TABLE(accu_rdp_mixed_walk_tests) = {
    ACCU_ON_DEMAND(ID, "rdp.mixed-walk-frozen-drain", full,
                   .expansion = true, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI),
    ACCU_EXPANSION_TEST(SHORT_ID, "rdp.mixed-walk-service (Count)", compact, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI),
    {0},
};
