#include "rdp_short_wrap_layout.h"
#include "rdp_test.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdram_fixtures.h"
#include "scratch_code.h"
#include "refresh_hw.h"
#include "test_policy.h"

#include <rdk.h>
#include <rdpq_macros.h>
#include <string.h>

#define SHORT_SOURCE 0x3fe000u
#define SHORT_LOCAL 0xf00u
#define SHORT_LEN 0x04ffu
#define LONG_SOURCE 0x400000u
#define ROWS 256u
#define WIDTH 4096u
#define STRIDE 8184u
#define LONG_END (LONG_SOURCE + (ROWS - 1) * STRIDE + WIDTH)
#define SP_ENTRY 0x300u
#define WITNESS 0x400u
#define SHORT_TAG 0x56424593u
#define TAG(word, row) (0x915a7243u ^ (word) * 0x01010101u ^ (row))
#define COMMANDS SWD_COMMANDS
#define PRIME 0x273000u
#define COLOR 0x260000u
#define DEPTH 0x280000u
#define TEXTURE 0x274000u
#define SURFACE_WORDS (256u * 104u / 2u)
#define DRAW_END SWD_END
#define CLEAR_COLOR 0x22232223u
#define CLEAR_DEPTH 0xfffcfffcu
#define GUARD 0x716d9bc3u
#define SIG(n) (0x80u << (n))
#define KSEG1(physical) ((volatile uint32_t *)(0xa0000000u | (physical)))

#define ORI(rt, rs, imm) (0x34000000u | (rs) << 21 | (rt) << 16 | (imm))
#define LUI(rt, imm) (0x3c000000u | (rt) << 16 | (imm))
#define MFC0(rt, rd) (0x40000000u | (rt) << 16 | (rd) << 11)
#define MTC0(rt, rd) (0x40800000u | (rt) << 16 | (rd) << 11)
#define LW(rt, off) (0x8c000000u | (rt) << 16 | (off))
#define SW(rt, off) (0xac000000u | (rt) << 16 | (off))
#define BNEZ(rs, rel) (0x14000000u | (rs) << 21 | ((rel) & 0xffffu))

/* The timed RSP code is identical in all arms. SIG2 and SIG3 surround
 * the actual long RD_LEN write with no intervening instructions. SIG1
 * proves the RSP read the short payload before the long DMA begins. */
static const uint32_t program[] = {
    ORI(8, 0, SHORT_LOCAL), MTC0(8, 0), LUI(9, SHORT_SOURCE >> 16),
    ORI(9, 9, SHORT_SOURCE & 0xffffu), MTC0(9, 1), ORI(7, 0, SHORT_LEN),
    ORI(12, 0, 0x400), MTC0(12, 4), MTC0(7, 2),
    MFC0(5, 6), 0, BNEZ(5, -3), 0,
    LW(19, SHORT_LOCAL), ORI(12, 0, 0x1000), MTC0(12, 4),
    MTC0(0, 0), LUI(9, LONG_SOURCE >> 16), MTC0(9, 1),
    0x2407ffffu, /* ADDIU r7, zero, -1 supplies the full wrapping descriptor. */
    ORI(12, 0, 0x4000), LUI(13, 1), MTC0(12, 4), MTC0(7, 2), MTC0(13, 4),
    MFC0(5, 6), 0, BNEZ(5, -3), 0,
    SW(19, WITNESS), 13,
};

static void command(volatile uint32_t **p, uint32_t hi, uint32_t lo)
{
    *(*p)++ = hi;
    *(*p)++ = lo;
}

/* Bulk command stream and texture from Accu64 #1135 (5bbc5fe), copyright
 * 2026 Accu64 contributors, MIT. Its standalone bulk arm had unread
 * work for roughly 239,000 Count. The command and image addresses here
 * match the qualified ROM; the independent DMA uses a different region. */
static void draw_commands(void)
{
    const uint32_t paint[] = {0x07c107c1u, 0xf801f801u};
    volatile uint32_t *texture = KSEG1(TEXTURE);
    for (unsigned i = 0; i < 1024; ++i)
        texture[i] = paint[i / 512];
    KSEG1(COLOR)[SURFACE_WORDS] = GUARD;
    KSEG1(DEPTH)[SURFACE_WORDS] = GUARD;

    volatile uint32_t *p = KSEG1(COMMANDS);
    const uint64_t combiner = RDPQ_COMBINER_TEX_SHADE;
    command(&p, 0xe7000000u, 0);
    command(&p, 0xfc000000u | (combiner >> 32 & 0xffffffu), (uint32_t)combiner);
    command(&p, 0xef882c3fu, 0x00552078u);
    command(&p, 0xf5101000u, 0x00080200u);
    command(&p, 0xf2000000u, (31u * 4u << 12) | 4u);
    for (unsigned group = 0; group < 16; ++group) {
        const unsigned y = group < 8 ? 16 : 72;
        const unsigned bottom = (y + 24) * 4;
        const unsigned bank = group / 8;
        command(&p, 0xe7000000u, 0);
        command(&p, 0xfd10001fu, TEXTURE + bank * 2048);
        command(&p, 0xf5100000u, 0x07000000u);
        command(&p, 0xe6000000u, 0);
        command(&p, 0xf3000000u, 0x07000000u | (63u << 12) | 256u);
        for (unsigned i = 0; i < 4; ++i) {
            const unsigned draw = 4 * (group % 8) + i;
            const uint32_t triangle[44] = {
                [0] = 0x0f800000u | bottom,
                [1] = bottom << 16 | y * 4u,
                [2] = 8u << 16, [4] = 8u << 16, [6] = 72u << 16,
                [7] = 0u - (64u << 16) / 24u,
                [8] = 0x00ff00ffu, [9] = 0x00ff00ffu,
                [25] = 0x40000000u,
                [40] = (0x20000u - draw * 0x800u) << 13,
            };
            for (unsigned j = 0; j < 44; ++j)
                *p++ = triangle[j];
        }
    }
    command(&p, 0xe9000000u, 0);

    p = KSEG1(PRIME);
    command(&p, 0xe7000000u, 0);
    command(&p, 0xed000000u, (256u * 4u << 12) | (104u * 4u));
    command(&p, 0xef300000u, 0);
    command(&p, 0xfe000000u, DEPTH);
    command(&p, 0xff1000ffu, DEPTH);
    command(&p, 0xf7000000u, CLEAR_DEPTH);
    command(&p, 0xf6000000u | (255u * 4u << 12) | (103u * 4u), 0);
    command(&p, 0xe7000000u, 0);
    command(&p, 0xff1000ffu, COLOR);
    command(&p, 0xf7000000u, CLEAR_COLOR);
    command(&p, 0xf6000000u | (255u * 4u << 12) | (103u * 4u), 0);
    command(&p, 0xe9000000u, 0);
    dma_barrier();
}


enum {
    ID = 4013, MAGIC = 0x53574432, /* SWD2 */
    ARMS = 4, VISITS = 8, CUTS = 3, POLL_LIMIT = 850000,
    SP_IRQ = 1, DMA = 4, HALT_BREAK = 3, DMA_FULL = 8,
    CLEAR_DP = 0x800, LAUNCH_LIMIT = 330, RATE_SCALE = 100,
    RATE_LOW = 815, RATE_HIGH = 880, DRAIN_LOW = 121000, DRAIN_HIGH = 127000,
};
enum { LIVE = 1, QUIET = 2 };
enum { SHORT_OFFER, SHORT_RETURN, LONG_PRE, LONG_POST, EDGE_COUNT };
enum {
    BAD_SETUP = 1, BAD_PHASE = 2, BAD_SP = 4, BAD_DP = 8,
    BAD_PAYLOAD = 16, BAD_EDGE = 32, BAD_CUT = 64,
};
enum { TRANSITION, UNREAD, RASTER_TAIL, DP_PENDING, DRAINED };

struct span { uint32_t lo, hi; };
struct launch {
    struct span edge, end, release;
    uint32_t beam, mi;
};
struct sample {
    struct span time;
    uint32_t status, dpc, current, mi, dram0, local, dram1, len, status_after, beam;
};
struct visit {
    uint32_t mode, flags;
    struct launch launch;
    struct span old_end, old_ack, dpc_terminal, dp_irq, final_ack;
    uint32_t old_mi, old_echo, final_mi, final_echo;
    uint32_t pc, wr_len, dma_full, dma_busy, short_tag, row_hash, row_errors;
    uint32_t color_hash, depth_hash, guards, ri_before, ri_after;
    uint32_t marker_status[EDGE_COUNT];
    struct span marks[EDGE_COUNT], busy_first, busy_clear;
    struct sample cut[CUTS], busy_sample, busy_tail, idle_sample, terminal;
};
struct packet {
    uint32_t magic, version, profile, complete, stride, flags, short_source, long_source, long_end;
    uint32_t start, end, observer, vi_mode, hstart, ai, elapsed;
    struct visit visit[VISITS];
};
#define PACKET (*(struct packet *)ACCU_SCRATCH(trace_work))
#define OBSERVER ACCU_SCRATCH(semantic_rsp_code)
ACCU_SCRATCH_CHECK(semantic_rsp_code, SWD_CODE_BYTES, 32);
_Static_assert(sizeof(struct launch) == 32 && offsetof(struct launch, mi) == SWD_LAUNCH_MI &&
               offsetof(struct visit, marker_status) - offsetof(struct visit, launch) == SWD_LAUNCH_MARKERS &&
               sizeof(struct sample) == 48 && sizeof(struct visit) == 544 && offsetof(struct packet, visit) == 64,
               "Short-to-wrap assembly and packet layout");
_Static_assert(sizeof(struct packet) <= ACCU_trace_work_BYTES &&
               ACCU_SCRATCH_BASE + ACCU_trace_work_OFFSET + ACCU_trace_work_BYTES <= 0x80000000u + COLOR,
               "The observation ledger must stay outside both draw surfaces");
_Static_assert(SHORT_SOURCE >= ACCU_EXPANSION_FIXTURE_BASE && SHORT_SOURCE + 1280 <= LONG_SOURCE &&
               LONG_END <= ACCU_EXPANSION_FIXTURE_END && COLOR + SURFACE_WORDS * 4 < COMMANDS &&
               DRAW_END < PRIME && PRIME + 96 <= TEXTURE && TEXTURE + 4096 < DEPTH,
               "The bulk command and texture bytes must stay disjoint from the SP DMA sources");

extern const uint32_t swd_image[], swd_sample[];
static volatile uint32_t *const sp = (void *)0xa4040000u, *const vi = (void *)0xa4400000u;
static volatile uint32_t *const ai = (void *)0xa4500000u;
static volatile uint32_t *const imem = (void *)0xa4001000u, *const dmem = (void *)0xa4000000u;
static uint32_t saved_ai;
static bool rdp_live;

static inline uint32_t count(void)
{
    return TICKS_READ();
}

static inline void read_sample(struct sample *s, uint32_t gate)
{
    void *const entry = (uint32_t *)OBSERVER + (swd_sample - swd_image);
    ((void (*)(struct sample *, uint32_t))entry)(s, gate);
}

static void acknowledge(struct span *time, uint32_t *before, uint32_t *after)
{
    *before = *mi_interrupt;
    time->lo = count();
    *mi_mode = CLEAR_DP;
    dma_barrier();
    time->hi = count();
    *after = *mi_interrupt;
}

static void restore(void)
{
    if (rdp_live)
        accu_rdp_wait_dp();
    ai[2] = saved_ai;
    accu_probe_restore_rdp_sp_video();
}

static void setup(void)
{
    /* Cross an empty field before restating the reference's blank
       progressive NTSC geometry. H_START stays closed during every arm. */
    static const uint32_t video[] = {
        0x13016, 0x650000, 320, 1023, 0, 0x03e52239, 0x20d, 0xc15,
        0x0c150c15, 0, 0x002501ff, 0x000e0204, 0x200, 0x400,
    };
    vi[0] = 0;
    for (unsigned i = 1; i < sizeof video / sizeof *video; ++i)
        if (i != 4)
            vi[i] = video[i];
    vi[0] = video[0];
    ai[2] = 0;
    data_cache_writeback_invalidate_all();

    volatile uint32_t *const short_source = KSEG1(SHORT_SOURCE);
    for (unsigned i = 0; i < 1280 / 4; ++i)
        short_source[i] = i ? TAG(i, 0) : SHORT_TAG;
    for (unsigned row = 0; row < ROWS; ++row) {
        volatile uint32_t *const source = KSEG1(LONG_SOURCE + row * STRIDE);
        for (unsigned i = 0; i < WIDTH / 4; ++i)
            source[i] = TAG(i, row);
    }
    draw_commands();
    accu_install_code(OBSERVER, swd_image, SWD_CODE_BYTES);
}

static bool prime(void)
{
    sp[4] = 0x00aaaaaeu;
    if ((sp[4] & 13u) != 1u || (*mi_interrupt & (SP_IRQ | MI_DP)))
        return false;
    for (unsigned i = 0; i < sizeof program / sizeof *program; ++i)
        imem[SP_ENTRY / 4 + i] = program[i];
    dmem[WITNESS / 4] = 0;
    *SP_PC = SP_ENTRY;
    dma_barrier();
    dpc[DPC_START] = PRIME;
    dpc[DPC_END] = PRIME + 96;
    dma_barrier();
    rdp_live = true;
    if (!accu_rdp_wait_dp())
        return false;
    rdp_live = false;
    *mi_mode = CLEAR_DP;
    dma_barrier();
    return dpc[DPC_CURRENT] == PRIME + 96 && !(*mi_interrupt & MI_DP);
}

static void edge(struct span *e, bool found, struct span cut)
{
    if (!e->hi) {
        if (found)
            e->hi = cut.hi;
        else
            e->lo = cut.lo;
    }
}

static int32_t position(uint32_t cursor)
{
    const uint32_t delta = cursor - LONG_SOURCE;
    const unsigned row = delta / STRIDE, col = delta % STRIDE;
    return row < ROWS && col <= WIDTH && !(col & 7) ? (int32_t)(row * WIDTH + col) : -1;
}

static bool payload(const struct sample *s, struct span *bytes)
{
    const int32_t a = position(s->dram0), b = position(s->dram1);
    if (!(s->status & s->status_after & DMA) || a < 0 || b < a ||
        s->local >= WIDTH || (s->local & 7) || ((s->local - a) & 0xfff) > (unsigned)(b - a))
        return false;
    *bytes = (struct span){a, b};
    return true;
}

static unsigned owner(const struct sample *s)
{
    if (s->current >= COMMANDS && s->current < DRAW_END && (s->dpc & DMA_BUSY) && !(s->mi & MI_DP))
        return UNREAD;
    if (s->current == DRAW_END && (s->dpc & 0x60) && !(s->mi & MI_DP))
        return RASTER_TAIL;
    if (s->current == DRAW_END && !(s->dpc & 0x760))
        return s->mi & MI_DP ? DP_PENDING : DRAINED;
    return TRANSITION;
}

static void track_dp(struct visit *r, const struct sample *s)
{
    edge(&r->dpc_terminal, s->current == DRAW_END, s->time);
    edge(&r->dp_irq, s->mi & MI_DP, s->time);
}

static bool drain_control(struct visit *r)
{
    struct sample s;
    dpc[DPC_START] = COMMANDS;
    r->old_end.lo = count();
    dpc[DPC_END] = DRAW_END;
    dma_barrier();
    r->old_end.hi = count();
    r->dpc_terminal.lo = r->dp_irq.lo = r->old_end.lo;
    rdp_live = true;
    do {
        read_sample(&s, r->old_end.hi);
        track_dp(r, &s);
        if (r->dpc_terminal.hi && r->dp_irq.hi) {
            acknowledge(&r->old_ack, &r->old_mi, &r->old_echo);
            rdp_live = false;
            return (r->old_mi & (SP_IRQ | MI_DP)) == MI_DP && !(r->old_echo & (SP_IRQ | MI_DP));
        }
    } while (s.time.hi - r->old_end.hi < POLL_LIMIT);
    return false;
}

static void track_sp(struct visit *r, const struct sample *s)
{
    struct span bytes;
    const bool coherent = payload(s, &bytes);
    if (!r->busy_first.hi) {
        edge(&r->busy_first, coherent, s->time);
        if (coherent)
            r->busy_sample = *s;
    }
    if (coherent) {
        r->busy_clear.lo = s->time.lo;
        r->busy_tail = *s;
    }
    if (!r->busy_clear.hi && !(s->status & DMA) && !(s->status_after & DMA) &&
        (s->status_after & SIG(LONG_POST)) && s->dram0 == LONG_END && s->dram1 == LONG_END) {
        r->busy_clear.hi = s->time.hi;
        r->idle_sample = *s;
    }
}

static bool observe(struct visit *r)
{
    const uint32_t origin = r->launch.release.hi;
    const bool quiet = r->mode & QUIET, live = r->mode & LIVE;
    r->busy_first.lo = r->busy_clear.lo = r->launch.release.lo;
    if (live)
        r->dpc_terminal.lo = r->dp_irq.lo = r->launch.end.lo;
    struct sample cut;
    if (quiet) {
        static const uint32_t cuts[] = {192, 4096, 12288};
        for (unsigned i = 0; i < CUTS; ++i) {
            read_sample(&r->cut[i], origin + cuts[i]);
            track_sp(r, &r->cut[i]);
            if (live)
                track_dp(r, &r->cut[i]);
        }
        cut = r->cut[CUTS - 1];
    } else {
        read_sample(&cut, origin);
        r->cut[0] = cut;
        track_sp(r, &cut);
        if (live)
            track_dp(r, &cut);
    }

    /* The edge visitor observes admission and retirement independently.
       Between them the Count loop issues no SP or DPC requests. */
    uint32_t next = r->busy_first.hi && !r->busy_clear.hi ? origin + 110000 : cut.time.hi + 96;
    do {
        read_sample(&cut, next);
        track_sp(r, &cut);
        if (live)
            track_dp(r, &cut);
        if ((cut.status & 15) == HALT_BREAK && (cut.status_after & 15) == HALT_BREAK &&
            (!live || (r->dpc_terminal.hi && r->dp_irq.hi))) {
            r->terminal = cut;
            return true;
        }
        next = cut.time.hi + 96;
    } while (cut.time.hi - origin < POLL_LIMIT);
    r->terminal = cut;
    return false;
}

static uint32_t surface_hash(volatile const uint32_t *surface)
{
    uint32_t hash = 2166136261u;
    for (unsigned i = 0; i < SURFACE_WORDS; ++i)
        hash = (hash ^ surface[i]) * 16777619u;
    return hash;
}

static void witnesses(struct visit *r, unsigned terminal_pc, bool dpc_edges_seen)
{
    r->pc = *SP_PC;
    r->wr_len = sp[3];
    r->dma_full = sp[5];
    r->dma_busy = sp[6];
    const struct sample *const s = &r->terminal;
    if ((s->status_after & 0x78f) != 0x783 || s->dram1 != LONG_END || s->local ||
        s->len != 0xff800ff8u || r->wr_len != s->len || r->pc != terminal_pc ||
        r->dma_full || r->dma_busy) {
        r->flags |= BAD_SP;
    } else {
        r->short_tag = dmem[WITNESS / 4];
        uint32_t hash = 2166136261u;
        for (unsigned i = 0; i < WIDTH / 4; ++i) {
            if (i == WITNESS / 4)
                continue;
            const uint32_t word = dmem[i];
            r->row_errors += word != TAG(i, ROWS - 1);
            hash = (hash ^ word) * 16777619u;
        }
        r->row_hash = hash;
    }
    const uint32_t irq = r->mode & LIVE ? MI_DP : 0;
    if ((r->final_mi & (SP_IRQ | MI_DP)) != irq || r->final_echo & (SP_IRQ | MI_DP) ||
        s->current != DRAW_END || !dpc_edges_seen)
        r->flags |= BAD_DP;
    if (r->flags & BAD_DP)
        return;

    r->color_hash = surface_hash(KSEG1(COLOR));
    r->depth_hash = surface_hash(KSEG1(DEPTH));
    r->guards = KSEG1(COLOR)[0] == CLEAR_COLOR && KSEG1(DEPTH)[0] == CLEAR_DEPTH &&
        KSEG1(COLOR)[SURFACE_WORDS] == GUARD && KSEG1(DEPTH)[SURFACE_WORDS] == GUARD;
    if (r->short_tag != SHORT_TAG || r->row_errors || !r->guards ||
        r->color_hash != 0x438d4965 || r->depth_hash != 0x16f0eec5)
        r->flags |= BAD_PAYLOAD;
}

static bool measure(struct visit *r)
{
    if (!prime() || (!(r->mode & LIVE) && !drain_control(r))) {
        r->flags |= BAD_SETUP;
        return false;
    }
    r->ri_before = refresh_read(0xa4700010u);
    rdp_live = r->mode & LIVE;
    ((void (*)(struct launch *, unsigned, void *))OBSERVER)(&r->launch, r->mode, OBSERVER);
    if (!r->launch.release.hi) {
        r->flags |= BAD_PHASE;
        return false;
    }
    if ((r->launch.beam & 0x3fe) != SWD_BEAM || r->launch.mi & (SP_IRQ | MI_DP) ||
        r->launch.release.lo - r->launch.edge.hi > LAUNCH_LIMIT ||
        (r->mode & LIVE && (!r->launch.end.lo ||
                            r->launch.release.lo - r->launch.end.hi > LAUNCH_LIMIT)))
        r->flags |= BAD_PHASE;
    if (!observe(r)) {
        r->flags |= BAD_SP | BAD_DP;
        return false;
    }
    acknowledge(&r->final_ack, &r->final_mi, &r->final_echo);
    rdp_live = false;
    r->ri_after = refresh_read(0xa4700010u);
    if (vi[9] || ai[2] || ((r->ri_before ^ r->ri_after) & ~0x10000u))
        r->flags |= BAD_SETUP;
    witnesses(r, 0x37c, r->dpc_terminal.hi && r->dp_irq.hi);
    return true;
}

static void score(struct accu_result *result, struct visit *r)
{
    const unsigned expected = r->mode & LIVE ? UNREAD : DRAINED;
    if (owner(&r->cut[0]) != expected)
        r->flags |= BAD_CUT;
    if (r->mode & QUIET) {
        struct span a, b;
        const struct sample *const first = &r->cut[1], *const last = &r->cut[2];
        const uint32_t dt_low = last->time.lo - first->time.hi;
        const uint32_t dt_high = last->time.hi - first->time.lo;
        if (owner(first) != expected || owner(last) != expected ||
            !payload(first, &a) || !payload(last, &b) ||
            !dt_low || dt_high < dt_low || dt_high > POLL_LIMIT || b.lo < a.hi) {
            r->flags |= BAD_CUT;
            return;
        }
        /* Compare the complete interval to the physical band. Phase and
           register-read widths leave both signs of the paired contrast. */
        const unsigned lower = (b.lo - a.hi) * RATE_SCALE / dt_high;
        const unsigned upper = (b.hi - a.lo) * RATE_SCALE / dt_low;
        const unsigned witness = upper < RATE_LOW ? upper : lower < RATE_LOW ? RATE_LOW : lower;
        accu_timing_check(result, witness,
                          RATE_LOW, RATE_HIGH);
    } else {
        const uint32_t lower = r->busy_clear.lo - r->busy_first.hi;
        const uint32_t upper = r->busy_clear.hi - r->busy_first.lo;
        if (!r->marks[SHORT_RETURN].hi || !r->marks[LONG_PRE].hi || !r->marks[LONG_POST].hi ||
            !r->marks[SHORT_OFFER].hi || !r->busy_first.hi || !r->busy_clear.hi ||
            !lower || upper < lower || upper > POLL_LIMIT) {
            r->flags |= BAD_EDGE;
            return;
        }
        const unsigned witness = upper < DRAIN_LOW ? upper : lower < DRAIN_LOW ? DRAIN_LOW : lower;
        accu_timing_check(result, witness,
                          DRAIN_LOW, DRAIN_HIGH);
    }
}

static bool begin(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return false;
    }
    if (get_memory_size() != 0x800000u) {
        accu_skip(result, ACCU_SKIP_EXPANSION);
        return false;
    }
    if (ai[1] || (ai[3] & 0xc0000000u) ||
        ((refresh_read(0xa4600010u) | refresh_read(0xa4800018u)) & 3u)) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return false;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return false;
    saved_ai = ai[2];
    rdp_live = false;
    accu_on_cleanup(restore);
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    return true;
}

static void test(struct accu_result *result)
{
    if (!begin(result))
        return;
    const unsigned profile = accu_test_argument();
    const uint32_t start = count();
    memset(&PACKET, 0, sizeof PACKET);
    PACKET.magic = MAGIC;
    PACKET.version = 1;
    PACKET.profile = profile;
    PACKET.stride = sizeof(struct visit);
    PACKET.short_source = SHORT_SOURCE;
    PACKET.long_source = LONG_SOURCE;
    PACKET.long_end = LONG_END;
    PACKET.start = COMMANDS;
    PACKET.end = DRAW_END;
    PACKET.observer = (uintptr_t)OBSERVER;
    if (!accu_probe_quiet_ntsc_video()) {
        PACKET.flags = BAD_SETUP;
    } else {
        setup();
        PACKET.vi_mode = vi[0];
        PACKET.hstart = vi[9];
        PACKET.ai = ai[2];
        for (unsigned i = 0; i < (profile ? VISITS : ARMS); ++i) {
            struct visit *const r = &PACKET.visit[PACKET.complete++];
            const unsigned pass = i / ARMS;
            r->mode = pass == (profile == 2) ? i % ARMS : ARMS - 1 - i % ARMS;
            if (!measure(r))
                break;
        }
    }
    accu_exact(result, 0, 0);
    for (unsigned i = 0; i < PACKET.complete; ++i) {
        struct visit *const r = &PACKET.visit[i];
        if (!r->flags)
            score(result, r);
        PACKET.flags |= r->flags;
    }
    PACKET.elapsed = count() - start;
    if (PACKET.complete != (profile ? VISITS : ARMS))
        PACKET.flags |= BAD_SETUP;
    if (PACKET.flags)
        accu_exact(result, PACKET.flags, 0);
    accu_probe_capture(ID, &PACKET, offsetof(struct packet, visit) + PACKET.complete * sizeof(struct visit));
}

static const uint32_t parameters[] = {0, 1, 2};
static const struct accu_parameters options = {.values = parameters, .value_count = 3};
const struct accu_test_meta accu_meta_4013 = {.parameters = &options};

#include "rdp_wrap_overlap.inc"

ACCU_TEST_TABLE(accu_rdp_short_wrap_tests) = {
    ACCU_EXPANSION_TEST(ID, "rsp.short-wrap-prior-rdp", test, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_4013),
    ACCU_EXPANSION_TEST(SWR_ID, "rdp.short-wrap-overlap (Count)", swr_test,
                        .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_4014),
    {0},
};
