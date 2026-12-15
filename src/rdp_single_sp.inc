#include "rdp_single_sp_layout.h"
#include "rdp_vi.h"

#define SSP_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.64.rdp_single_sp")))
#define SSP_DATA __attribute__((section(".rodata.accu64.after_scopes.final.64.rdp_single_sp")))

enum {
    SSP_MAGIC = 0x53535031, SSP_GATE_AGE = 768, SSP_EXTEND_AGE = 768,
    SSP_CAPACITY = 400, SSP_ROW_BYTES = 320, SSP_LOCAL = 0x540,
    SSP_PAGE = 0x10820, SSP_SEAM = 0x10fe0, SSP_HOLD_AGE = 2048, SSP_MAX_AGE = 160000,
    SSP_BAD_SETUP = 1, SSP_BAD_CLOCK = 2, SSP_BAD_DP = 4, SSP_BAD_SP = 8,
    SSP_BAD_BYTES = 16, SSP_BAD_SURFACE = 32, SSP_BAD_SAMPLE = 64,
};
enum {
    SSP_FETCH, SSP_REUSE, SSP_HOLD, SSP_COLOR_FIRST, SSP_COLOR_LAST, SSP_DEPTH_FIRST,
    SSP_SP_BUSY, SSP_TERMINAL, SSP_RAW_DP, SSP_END_ECHO,
};
static const int32_t ssp_phase[] SSP_DATA = {-80, 16, 112, 256, 60608, 68736};
enum {
    SSP_PHASES = sizeof ssp_phase / sizeof *ssp_phase,
    SSP_ARMS = 2 * 2 * 2 * 2, SSP_ECHO_PHASE = 3,
    SSP_SWEEP_ROWS = SSP_ARMS * SSP_PHASES * SSP_END_ECHO,
    SSP_VISIT_ROWS = SSP_SWEEP_ROWS + SSP_ARMS,
    SSP_ROWS = 2 * SSP_VISIT_ROWS,
};

struct ssp_offer { uint32_t at, address, data; };
struct ssp_clock {
    struct ssp_offer offer[SSP_EVENTS];
    uint32_t read, mode, expected, open, limit;
    struct bracket writes[SSP_EVENTS];
    struct r0e_word before, after, first;
    uint32_t upper;
};
struct ssp_row {
    uint32_t key, flags;
    struct bracket beam;
    uint32_t lines;
    struct bracket initial, extend, dma;
    struct r0e_word before, after, first;
    uint32_t initial_current, initial_status, current, end, status, raw_mi, ack;
    uint32_t sp_status, sp_local, sp_dram, sp_len, ri_before, ri_after;
    uint32_t color_hash, depth_hash, payload_hash;
};
struct ssp_report {
    uint32_t magic, version, count, complete, flags, stride, code, phase_count;
    uint32_t list, initial_end, final_end, tag_end, framebuffer, depth, texture, scan;
    uint32_t vi[VI_REGS];
    uint32_t source[2], local, bytes, vi_control, horizontal, vertical, gate, extend, hold;
    uint32_t pixels[3], texture_hash, command_hash[2];
    int32_t phase[SSP_PHASES];
    struct ssp_row rows[SSP_ROWS];
};

#define ssp_packet (*(struct ssp_report *)ACCU_SCRATCH(probe_packet))
#define ssp_live (*(struct ssp_clock *)ACCU_SCRATCH(rdp_vi_transition_plan))
_Static_assert(sizeof(struct ssp_clock) == SSP_PLAN_BYTES &&
               offsetof(struct ssp_clock, read) == SSP_READ_ADDRESS &&
               offsetof(struct ssp_clock, writes) == SSP_WRITES &&
               offsetof(struct ssp_clock, before) == SSP_BEFORE &&
               offsetof(struct ssp_clock, after) == SSP_AFTER &&
               offsetof(struct ssp_clock, first) == SSP_FIRST && offsetof(struct ssp_clock, upper) == SSP_UPPER, "Single SP CPU plan");
_Static_assert(sizeof(struct ssp_row) == 144 && offsetof(struct ssp_report, rows) == 208 &&
               sizeof ssp_packet <= ACCU_probe_packet_BYTES, "Single SP packet layout");
/* The shared clear and VI helpers use these three addresses in the common
   packet prefix. The two callee-owned structures alias the same scratch. */
_Static_assert(offsetof(struct ssp_report, framebuffer) == offsetof(struct rdp_vi_wrap_report, framebuffer) &&
               offsetof(struct ssp_report, depth) == offsetof(struct rdp_vi_wrap_report, depth) &&
               offsetof(struct ssp_report, scan) == offsetof(struct rdp_vi_wrap_report, scan) &&
               offsetof(struct ssp_report, vi) == offsetof(struct rdp_vi_wrap_report, vi),
               "Single SP shares the surface and scanout prefix");
_Static_assert(SSP_PAGE % 2048 + SSP_ROW_BYTES <= 2048 &&
               SSP_SEAM % 2048 + SSP_ROW_BYTES > 2048 &&
               SSP_SEAM + SSP_ROW_BYTES + 4 <= sizeof arena.pad &&
               SSP_PAGE + SSP_ROW_BYTES + 4 < SSP_SEAM - 4 &&
               ACCU_rdp_vi_transition_plan_OFFSET + ACCU_rdp_vi_transition_plan_BYTES < SSP_PAGE &&
               SLOT_BUF_BYTES + 8 <= sizeof arena.upper && SSP_CAPACITY + 8 < SLOT_BUF_FIRST,
               "Single SP sources, successor tag and command guards");

extern const uint32_t accu_rdp_single_sp[], accu_rdp_single_sp_end[];
static volatile uint32_t *const ssp_reg = (void *)0xa4040000;
static volatile uint32_t *const ssp_dmem = (void *)(0xa4000000 + SSP_LOCAL);
static volatile const uint32_t *const ssp_ri = (void *)0xa4700010u;

static inline uint32_t ssp_tag(int i) { return 0xfb246761u ^ ((uint32_t)i * 0x9e3779b9u); }

SSP_CODE static void ssp_seed(void)
{
    for (unsigned i = 0; i < TILE_TEXELS; ++i)
        arena.texture[0][i] = texel[0];
    for (unsigned i = 0; i < SCAN_WIDTH * SCAN_HEIGHT; ++i)
        arena.scan[i] = (i / SCAN_WIDTH & 16) ? 0x5295 : 0x318d;
    data_cache_hit_writeback(arena.texture, sizeof arena.texture);
    data_cache_hit_writeback(arena.scan, sizeof arena.scan);
    for (unsigned i = 0; i < 2; ++i) {
        volatile uint32_t *const p = UncachedAddr(arena.pad + (i ? SSP_SEAM : SSP_PAGE));
        for (int word = -1; word <= SSP_ROW_BYTES / 4; ++word)
            p[word] = ssp_tag(word);
    }
    sync_bus();
}

SSP_CODE static uint32_t ssp_commands(bool draw)
{
    memset(arena.upper, 0, SLOT_BUF_BYTES);
    slot_draw(arena.upper, draw ? SLOT_LARGE_Z : SLOT_NOP);
    /* Neither tag modifies the resident triangle or paints by itself.
       CURRENT crossing the first qword is the capacity-reuse witness. */
    arena.upper[SSP_CAPACITY / 4] = 0xfa000000;
    arena.upper[SSP_CAPACITY / 4 + 1] = 0x4679c5ff;
    arena.upper[SLOT_BUF_FIRST / 4] = 0xfa000000;
    arena.upper[SLOT_BUF_FIRST / 4 + 1] = 0x723c66ff;
    arena.upper[SLOT_BUF_BYTES / 4 - 2] = 0xe9000000;
    arena.upper[SLOT_BUF_BYTES / 4] = 0x24fc8341;
    arena.upper[SLOT_BUF_BYTES / 4 + 1] = 0xc703852a;
    data_cache_hit_writeback(arena.upper, SLOT_BUF_BYTES + 8);
    return hash(UncachedAddr(arena.upper), SLOT_BUF_BYTES / 2);
}

SSP_CODE static void ssp_plan(unsigned observer, bool draw, bool visible, bool active, int32_t offset, uint32_t gate)
{
    const struct ssp_offer initial = {gate, 0xa4100004, ssp_packet.initial_end};
    const struct ssp_offer extend = {gate + SSP_EXTEND_AGE, 0xa4100004, ssp_packet.final_end};
    const struct ssp_offer dma = {gate + offset, active ? 0xa4040008u : 0xa4040000u,
                                  active ? SSP_ROW_BYTES - 1 : SSP_LOCAL};
    ssp_live.offer[0] = offset < 0 ? dma : initial;
    ssp_live.offer[1] = offset < 0 ? initial : offset < SSP_EXTEND_AGE ? dma : extend;
    ssp_live.offer[2] = offset < SSP_EXTEND_AGE ? extend : dma;
    const uint32_t late = gate + (visible ? 65024 : 55296);
    ssp_live.open = gate;
    ssp_live.limit = gate + SSP_MAX_AGE;
    ssp_live.mode = SSP_THRESHOLD;
    ssp_live.read = 0xa4100008;
    ssp_live.upper = ssp_packet.final_end;
    ssp_live.expected = observer == SSP_FETCH ? ssp_packet.list + 8 :
                         observer == SSP_REUSE ? ssp_packet.tag_end : ssp_packet.final_end;
    switch (observer) {
    case SSP_FETCH:
        ssp_live.open = gate - 112;
        break;
    case SSP_HOLD:
        ssp_live.mode = SSP_ONCE;
        ssp_live.open = gate + SSP_HOLD_AGE;
        break;
    case SSP_COLOR_FIRST:
    case SSP_COLOR_LAST:
    case SSP_DEPTH_FIRST:
        ssp_live.mode = SSP_PIXEL;
        ssp_live.read = ssp_packet.pixels[observer - SSP_COLOR_FIRST] | 0xa0000000u;
        ssp_live.expected = observer == SSP_DEPTH_FIRST ? FAR_Z : BG;
        ssp_live.open = observer == SSP_COLOR_LAST ? late : gate + 96;
        if (!draw)
            ssp_live.mode = SSP_PIXEL_ONCE;
        break;
    case SSP_SP_BUSY:
        ssp_live.mode = SSP_IDLE;
        ssp_live.read = 0xa4040018;
        ssp_live.open = dma.at;
        break;
    case SSP_REUSE:
    case SSP_TERMINAL:
        if (draw)
            ssp_live.open = late;
        break;
    case SSP_END_ECHO:
        ssp_live.read = 0xa4100004;
        ssp_live.open = gate + SSP_EXTEND_AGE;
        break;
    case SSP_RAW_DP:
        ssp_live.mode = SSP_NONZERO;
        ssp_live.read = 0xa4300008;
        ssp_live.expected = MI_DP;
        if (draw)
            ssp_live.open = late;
        break;
    default:
        break;
    }
}

SSP_CODE static unsigned ssp_payload(struct ssp_row *r, bool active, unsigned source)
{
    const volatile uint32_t *const ram = UncachedAddr(arena.pad + (source ? SSP_SEAM : SSP_PAGE));
    unsigned mismatch = 0;
    uint32_t h = 2166136261u;
    for (int i = -1; i <= SSP_ROW_BYTES / 4; ++i) {
        const uint32_t word = ssp_dmem[i];
        const uint32_t expected = active && i >= 0 && i < SSP_ROW_BYTES / 4 ? ssp_tag(i) : 0xa105de26u;
        mismatch |= (word ^ expected) | (ram[i] ^ ssp_tag(i));
        h = (h ^ word) * 16777619u;
    }
    r->payload_hash = h;
    return mismatch ? SSP_BAD_SP : 0;
}

SSP_CODE static bool ssp_run(struct ssp_row *r, bool draw, bool visible, bool active,
                             unsigned source, unsigned observer, int32_t offset)
{
    if (!quiet()) {
        r->flags = SSP_BAD_SETUP;
        return false;
    }
    const uint32_t commands = ssp_commands(draw);
    if (commands != ssp_packet.command_hash[draw] || !r0e_prime(0x00552078, ssp_packet.framebuffer)) {
        r->flags = SSP_BAD_SETUP;
        return false;
    }
    for (int i = -1; i <= SSP_ROW_BYTES / 4; ++i)
        ssp_dmem[i] = 0xa105de26u;
    ssp_reg[0] = SSP_LOCAL;
    ssp_reg[1] = ssp_packet.source[source];
    dp[START] = ssp_packet.list;
    sync_bus();
    r->initial_current = dp[CURRENT];
    r->initial_status = dp[STATUS];
    r->ri_before = *ssp_ri;
    ssp_live = (struct ssp_clock){0};
    ssp_plan(observer, draw, visible, active, offset, 0);
    void (*const run)(struct ssp_clock *, unsigned) = (void (*)(struct ssp_clock *, unsigned))ACCU_SCRATCH(rdp_vi_transition_code);
    run(&ssp_live, 1);
    struct trial edge;
    if (!align(&edge)) {
        r->flags = SSP_BAD_CLOCK;
        return false;
    }
    const uint32_t gate = edge.epoch + SSP_GATE_AGE;
    for (unsigned i = 0; i < SSP_EVENTS; ++i)
        ssp_live.offer[i].at += gate;
    ssp_live.open += gate;
    ssp_live.limit += gate;
    run(&ssp_live, 0);
    r->beam = (struct bracket){edge.align_lo, edge.epoch};
    r->lines = edge.line_before << 16 | edge.line_after;
    r->initial = ssp_live.writes[offset < 0];
    r->extend = ssp_live.writes[offset < SSP_EXTEND_AGE ? 2 : 1];
    r->dma = ssp_live.writes[offset < 0 ? 0 : offset < SSP_EXTEND_AGE ? 1 : 2];
    r->before = ssp_live.before;
    r->after = ssp_live.after;
    r->first = ssp_live.first;
    const uint32_t start = TICKS_READ();
    while ((dp[CURRENT] != ssp_packet.final_end || !(*mi & MI_DP) || ssp_reg[6]) &&
           TICKS_READ() - start < LIMIT) {}
    r->current = dp[CURRENT];
    r->end = dp[END];
    r->status = dp[STATUS];
    r->raw_mi = *mi;
    r->sp_status = *sp;
    r->sp_local = ssp_reg[0];
    r->sp_dram = ssp_reg[1];
    r->sp_len = ssp_reg[2];
    r->ri_after = *ssp_ri;
    if (!(r->raw_mi & MI_DP) || r->current != ssp_packet.final_end || r->end != ssp_packet.final_end ||
        (r->status & (BUSY | FREEZE))) {
        dp[STATUS] = 0x20;
        sync_bus();
        r->flags |= SSP_BAD_DP;
        return false;
    }
    ack_dp();
    r->ack = *mi;
    if (!quiet() || (active && (r->sp_local != SSP_LOCAL + SSP_ROW_BYTES ||
                                r->sp_dram != ssp_packet.source[source] + SSP_ROW_BYTES ||
                                (r->sp_len & 0xfff) != 0xff8)))
        r->flags |= SSP_BAD_SP;
    r->flags |= ssp_payload(r, active, source);
    const volatile uint32_t *const list = UncachedAddr(arena.upper);
    if (hash(UncachedAddr(arena.upper), SLOT_BUF_BYTES / 2) != commands ||
        list[SLOT_BUF_BYTES / 4] != 0x24fc8341 || list[SLOT_BUF_BYTES / 4 + 1] != 0xc703852a ||
        hash(UncachedAddr(arena.texture[0]), TILE_TEXELS) != ssp_packet.texture_hash)
        r->flags |= SSP_BAD_BYTES;
    struct slot_row surface_row = {.shape = draw ? SLOT_LARGE_Z : SLOT_NOP};
    if (slot_surfaces(&surface_row))
        r->flags |= SSP_BAD_SURFACE;
    r->color_hash = surface_row.color_hash;
    r->depth_hash = surface_row.depth_hash;

    const bool pixel = observer >= SSP_COLOR_FIRST && observer <= SSP_DEPTH_FIRST;
    if (!r->first.hi || (!r->after.hi && (!pixel || draw)))
        r->flags |= SSP_BAD_SAMPLE;
    if (pixel && r->after.hi) {
        const uint16_t final = observer == SSP_COLOR_FIRST ? surface_row.first_color :
                               observer == SSP_COLOR_LAST ? surface_row.last_color : surface_row.first_z;
        if (r->after.value != final)
            r->flags |= SSP_BAD_SAMPLE;
    }
    /* Preserve schedule slip and each measured bracket in the raw packet.
       Reject missing stores rather than assigning an artificial deadline. */
    if (!r->initial.hi || !r->extend.hi || !r->dma.hi ||
        (int32_t)(r->initial.lo - gate) < 0 ||
        (int32_t)(r->extend.lo - gate - SSP_EXTEND_AGE) < 0 ||
        (int32_t)(r->dma.lo - gate - offset) < 0)
        r->flags |= SSP_BAD_CLOCK;
    return true;
}

SSP_CODE static void rdp_single_sp_scope(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    FIXTURE_CLEAR(PROBE_WORKSPACE);
    memset(&ssp_packet, 0, sizeof ssp_packet);
    ssp_packet.magic = SSP_MAGIC;
    ssp_packet.version = 1;
    ssp_packet.count = SSP_ROWS;
    ssp_packet.stride = sizeof(struct ssp_row);
    ssp_packet.phase_count = SSP_PHASES;
    ssp_packet.code = (uintptr_t)ACCU_SCRATCH(rdp_vi_transition_code);
    ssp_packet.list = PhysicalAddr(arena.upper);
    ssp_packet.initial_end = ssp_packet.list + SLOT_BUF_FIRST;
    ssp_packet.final_end = ssp_packet.list + SLOT_BUF_BYTES;
    ssp_packet.tag_end = ssp_packet.list + SSP_CAPACITY + 8;
    ssp_packet.framebuffer = PhysicalAddr(arena.color + GUARDS);
    ssp_packet.depth = PhysicalAddr(arena.depth + GUARDS);
    ssp_packet.texture = PhysicalAddr(arena.texture);
    ssp_packet.scan = PhysicalAddr(arena.scan);
    ssp_packet.source[0] = PhysicalAddr(arena.pad + SSP_PAGE);
    ssp_packet.source[1] = PhysicalAddr(arena.pad + SSP_SEAM);
    ssp_packet.local = SSP_LOCAL;
    ssp_packet.bytes = SSP_ROW_BYTES;
    ssp_packet.vi_control = VI_CONTROL;
    ssp_packet.horizontal = H_VISIBLE;
    ssp_packet.vertical = R0E_VISIBLE_V;
    ssp_packet.gate = SSP_GATE_AGE;
    ssp_packet.extend = SSP_EXTEND_AGE;
    ssp_packet.hold = SSP_HOLD_AGE;
    const unsigned first = (SLOT_Y * WIDTH + SLOT_X + 2) * 2;
    ssp_packet.pixels[0] = ssp_packet.framebuffer + first;
    ssp_packet.pixels[1] = ssp_packet.pixels[0] + (SLOT_LARGE_H - 1) * WIDTH * 2;
    ssp_packet.pixels[2] = ssp_packet.depth + first;
    memcpy(ssp_packet.phase, ssp_phase, sizeof ssp_phase);

    disable_interrupts();
    const size_t bytes = (accu_rdp_single_sp_end - accu_rdp_single_sp) * sizeof(uint32_t);
    if (bytes > ACCU_rdp_vi_transition_code_BYTES || !quiet()) {
        ssp_packet.flags = SSP_BAD_SETUP;
        goto export;
    }
    ssp_seed();
    if (!configure_video()) {
        ssp_packet.flags = SSP_BAD_SETUP;
        goto export;
    }
    ssp_packet.texture_hash = hash(UncachedAddr(arena.texture[0]), TILE_TEXELS);
    ssp_packet.command_hash[0] = ssp_commands(false);
    ssp_packet.command_hash[1] = ssp_commands(true);
    accu_install_code(ACCU_SCRATCH(rdp_vi_transition_code), accu_rdp_single_sp, bytes);
    unsigned last_visible = 2;
    for (unsigned visit = 0; visit < 2; ++visit)
        for (unsigned i = 0; i < SSP_VISIT_ROWS; ++i) {
            const unsigned key = visit ? SSP_VISIT_ROWS - 1 - i : i;
            const bool echo = key >= SSP_SWEEP_ROWS;
            const unsigned observer = echo ? SSP_END_ECHO : (key / 2) % SSP_END_ECHO;
            const unsigned combination = key / (2 * SSP_END_ECHO);
            const unsigned phase = echo ? SSP_ECHO_PHASE : combination % SSP_PHASES;
            const unsigned arm = echo ? key - SSP_SWEEP_ROWS : 2 * (combination / SSP_PHASES) + (key & 1);
            const unsigned visible = arm >> 3;
            if (visible != last_visible) {
                if (!accu_vi_start_scanout(VI_CONTROL, visible ? H_VISIBLE : 0, R0E_VISIBLE_V) ||
                    !wait_line(522) || vi[0] != VI_CONTROL || vi[9] != (visible ? H_VISIBLE : 0) ||
                    vi[10] != R0E_VISIBLE_V) {
                    ssp_packet.flags |= SSP_BAD_SETUP;
                    goto export;
                }
                last_visible = visible;
            }
            struct ssp_row *const r = &ssp_packet.rows[ssp_packet.complete++];
            r->key = key + visit * SSP_VISIT_ROWS;
            const bool complete = ssp_run(r, arm & 4, visible, arm & 1, (arm >> 1) & 1, observer, ssp_phase[phase]);
            ssp_packet.flags |= r->flags;
            if (!complete)
                goto export;
        }
export:
    enable_interrupts();
    const size_t retained = offsetof(struct ssp_report, rows) + ssp_packet.complete * sizeof(struct ssp_row);
    data_cache_hit_writeback(&ssp_packet, retained);
    accu_probe_capture(PROBE_ID, &ssp_packet, retained);
    accu_exact(result, ssp_packet.flags, 0);
}
