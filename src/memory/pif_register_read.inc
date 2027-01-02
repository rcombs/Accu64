#include "pif_register_read_layout.h"
#include "fault.h"

#define PRX_TEXT __attribute__((noipa, section(".text.accu64.after_scopes.final.186.pif_register_read")))
#define PRX_DATA __attribute__((section(".rodata.accu64.after_scopes.final.186.pif_register_read")))

enum {
    PRX_ID = 4171, PRX_MAGIC = 0x50525831, /* PRX1 */
    PRX_PHASES = 6, PRX_FORWARD = 1, PRX_REVERSE = 2, PRX_SHORT_REVERSE = 3,
    PRX_SHAM_CLOCKS = 14, PRX_FIRST_CLOCKS = 371, PRX_PAIR_CLOCKS = 723,
    PRX_MI_ID = 0x02020102, PRX_SI_UNQUALIFIED = 1,
};
enum { PRX_EMPTY, PRX_FIRST, PRX_PAIR, PRX_PREFIX, PRX_ISOLATED, PRX_RECIPROCAL,
};
enum { PRX_SHAM, PRX_SP_STATUS, PRX_SP_BUSY, PRX_MI_VERSION, PRX_DP_STATUS, PRX_PORTS };
enum { PRX_BASES = 3 };

static const uint32_t prx_ports[] PRX_DATA = {
    [PRX_SHAM] = 0, [PRX_SP_STATUS] = 0xa4040010u, [PRX_SP_BUSY] = 0xa4040018u,
    [PRX_MI_VERSION] = 0xa4300004u, [PRX_DP_STATUS] = 0xa410000cu,
};
static const struct prx_cut { uint8_t shape, gap; } prx_short[] PRX_DATA = {
    {PRX_PAIR, 0}, {PRX_PAIR, 5}, {PRX_PREFIX, 0}, {PRX_ISOLATED, 0},
};

enum {
    PRX_FULL_CELLS = PRX_BASES + (PRX_PORTS - 1) * PRX_GAPS * 3,
    PRX_SHORT_CELLS = PRX_BASES + (PRX_PORTS - 1) * sizeof prx_short / sizeof *prx_short,
    PRX_TAIL_ROWS = 2 * (PRX_PORTS - 1),
    PRX_ROWS = PRX_PHASES * PRX_FULL_CELLS + PRX_TAIL_ROWS,
    PRX_GUARD = 0x7ce159ad,
};

struct prx_trace {
    struct prr_trace taps;
    struct accu_refresh_edge line;
    uint32_t ri_before, ri_start, ri_after, ri_end, reg, used, address, age, complete;
};
struct prx_work { uint32_t head[4]; struct prx_trace trace; uint32_t tail[4]; };
struct prx_row {
    uint32_t phase, port, shape, gap, flags, close_class;
    int32_t clocks;
    struct prx_trace trace;
};
struct prx_packet {
    uint32_t magic, version, stride, profile, expected, count, flags, elapsed;
    uint32_t code, first, middle, second, tail, close;
    uint32_t origin, initial_ri, ram_before, ram_after, initial_si, initial_mi, final_si, final_mi;
    uint32_t start_value[PRX_PORTS], final_value[PRX_PORTS];
    uint32_t vi_control, h_sync, h_start, v_start, v_sync, leap;
    struct prx_row rows[PRX_ROWS];
};

#define PRX_WORK (*(struct prx_work *)(void *)ACCU_SCRATCH(cop1_zero_live))
#define PRX_PACKET (*(struct prx_packet *)(void *)ACCU_SCRATCH(probe_packet))

extern const uint32_t prx_image[], prx_end[], prx_entry[], prx_gate[], prx_open[], prx_close[], prx_ops[];
extern const uint32_t prx_first[], prx_second[], prx_middle[], prx_tail[], prx_reg_use[];

_Static_assert(offsetof(struct prx_trace, line) == PRX_LINE && offsetof(struct prx_trace, ri_before) == PRX_RI_BEFORE &&
               offsetof(struct prx_trace, ri_end) == PRX_RI_END && offsetof(struct prx_trace, reg) == PRX_REG &&
               offsetof(struct prx_trace, used) == PRX_REG_USE && offsetof(struct prx_trace, address) == PRX_ADDRESS &&
               offsetof(struct prx_trace, age) == PRX_AGE && offsetof(struct prx_trace, complete) == PRX_DONE &&
               sizeof(struct prx_trace) == PRX_TRACE_BYTES && sizeof PRX_WORK <= ACCU_cop1_zero_live_BYTES &&
               sizeof(struct prx_row) == 164 && offsetof(struct prx_packet, rows) == 152 &&
               sizeof PRX_PACKET <= ACCU_probe_packet_BYTES, "PRX1 trace and live placement");

PRX_TEXT static struct prx_row prx_visit(unsigned index, bool compact)
{
    const unsigned width = compact ? PRX_SHORT_CELLS : PRX_FULL_CELLS;
    if (index >= width * PRX_PHASES) {
        index -= width * PRX_PHASES;
        return (struct prx_row){.phase = index < PRX_PORTS - 1 ? 0 : 5,
                                .shape = PRX_RECIPROCAL, .port = 1 + index % (PRX_PORTS - 1)};
    }
    struct prx_row r = {.phase = index / width};
    unsigned cell = index % width;
    if (cell < PRX_BASES) {
        r.shape = PRX_EMPTY + cell;
        return r;
    }
    cell -= PRX_BASES;
    if (compact) {
        const unsigned size = sizeof prx_short / sizeof *prx_short;
        r.port = 1 + cell / size;
        r.shape = prx_short[cell % size].shape;
        r.gap = prx_short[cell % size].gap;
    } else {
        r.port = 1 + cell / (PRX_GAPS * 3);
        r.shape = PRX_PAIR + cell % 3;
        r.gap = cell / 3 % PRX_GAPS;
    }
    return r;
}

PRX_TEXT static void prx_install(const struct prx_row *row, size_t bytes)
{
    uint32_t image[PRR_CODE_BYTES / sizeof(uint32_t)];
    memcpy(image, prx_image, bytes);
    const size_t gate = prx_gate - prx_image;
    if (row->phase & 1)
        image[gate] = (image[gate] & 0xffff0000u) | (uint16_t)(prx_open - prx_gate - 1);
    if (row->shape != PRX_EMPTY && row->shape != PRX_ISOLATED)
        image[prx_first - prx_image] = prx_ops[0];
    if (row->shape == PRX_PAIR || row->shape == PRX_RECIPROCAL)
        image[prx_second - prx_image] = prx_ops[1];
    if (row->port) {
        const size_t reg = row->shape == PRX_RECIPROCAL ? prx_tail - prx_image :
                           prx_middle - prx_image + PRX_GAPS - 1 - row->gap;
        image[reg] = prx_ops[2];
        if (row->shape != PRX_PAIR) {
            image[reg + 1] = prx_ops[3];
            image[prx_reg_use - prx_image] = prx_ops[4];
        }
    }
    accu_install_code(ACCU_SCRATCH(si_stream_code), image, bytes);
}

PRX_TEXT static unsigned prx_check(const struct prx_packet *p, struct prx_row *r)
{
    const struct prx_trace *const s = &r->trace;
    const struct prr_trace *const t = &s->taps;
    unsigned flags = 0;
    if (s->complete != 1 || !prr_idle(t->pre_status, t->pre_mi) ||
        !prr_idle(t->post_status, t->post_mi) ||
        t->pre_status != p->initial_si || t->post_status != p->initial_si ||
        t->pre_mi != p->initial_mi || t->post_mi != p->initial_mi)
        flags |= PRR_STATE;
    if (!prr_taps(t->anchor_open) || !prr_taps(t->anchor_close) || !prr_taps(t->open) || !prr_taps(t->close) ||
        t->anchor_open[2] - t->quiet < PRR_QUIET ||
        prr_clocks(t->anchor_open, 2, t->anchor_close, 0) < PRR_PIF_MIN ||
        t->anchor_close[0] - t->anchor_open[2] > 2048 || t->post_count - t->close[2] > 512 ||
        t->close[0] - t->open[2] > 1024 ||
        prr_clocks(t->anchor_close, 0, t->open, 2) != 2 * PRX_GAP_COUNT + (int)r->phase ||
        prr_clocks(p->rows[0].trace.taps.anchor_close, 0, t->anchor_close, 0) % PRR_PIF_CLOCKS)
        flags |= PRR_STAMPS;
    /* Both BANK witnesses and the entire timed path are inside a
       single blank line, well away from its horizontal turn. */
    const unsigned bracket = s->line.upper - s->line.lower;
    if (!bracket || bracket > PRR_LINE_BRACKET || s->ri_start - s->line.upper - s->age > 16 ||
        s->ri_end - s->line.lower > PRR_LINE_COUNT - PRR_LINE_MARGIN ||
        s->ri_end - t->close[2] > 96 || s->ri_before != s->ri_after ||
        (s->ri_before ^ p->initial_ri) & ~PRR_RI_BANK || !(s->ri_before & PRR_RI_ENABLE))
        flags |= PRR_REFRESH;
    if (t->anchor_value != p->ram_before || t->first_use || t->second_use || t->first_value || t->second_value ||
        s->reg != p->start_value[r->port] || s->used != s->reg)
        flags |= PRR_VALUE;
    r->clocks = prr_clocks(t->open, 2, t->close, 0);
    r->close_class = accu_count_phase_elapsed(t->anchor_close[0], p->origin, prr_half(t->anchor_close)) % 3;
    return flags;
}

static int prx_register_wait(unsigned port, unsigned issue)
{
    const unsigned residue = issue % 3;
    return port == PRX_MI_VERSION ? 12 - (residue == 2) : 22 + (residue == 1);
}

static int prx_expected(const struct prx_row *r)
{
    /* Each length has the same closing PC. The first-only and
       sham controls give the elapsed clocks spent in the intervening
       resident instructions through the closing Count stamp. */
    const int first = PRX_FIRST_CLOCKS - (int)r->phase;
    const int pair = PRX_PAIR_CLOCKS - (int)r->phase;
    if (r->shape == PRX_EMPTY)
        return PRX_SHAM_CLOCKS;
    if (r->shape == PRX_FIRST)
        return first;
    if (!r->port)
        return pair;

    /* The first slot issues one CPU clock after the final opening
       stamp. The intervening LW is at instruction 7-gap and the
       reciprocal LW is at instruction 10. The resident and
       first-only endings expose the elapsed predecessor time
       through the enclosing Count stamps. */
    const unsigned issue = r->close_class + r->phase + 8 - r->gap;
    if (r->shape == PRX_ISOLATED)
        return PRX_SHAM_CLOCKS + prx_register_wait(r->port, issue);

    /* Both classes zero and two were measured at every cut.
       Keep class one's mixed timing as observations. */
    if (r->close_class == PRX_SI_UNQUALIFIED)
        return -1;
    if (r->shape == PRX_RECIPROCAL)
        return pair + prx_register_wait(r->port, r->close_class + r->phase + 11 + pair - PRX_SHAM_CLOCKS);
    const int wait = prx_register_wait(r->port, issue + first - PRX_SHAM_CLOCKS);
    if (r->shape == PRX_PREFIX)
        return first + wait;
    /* The final PIF dependent use regains the six-clock close
       lattice. The independent register ending checks the time
       input to this rounding step at the same realized phase. */
    return pair + ((wait + 5) / 6) * 6;
}

PRX_TEXT static void prx_grade(struct prx_packet *p)
{
    for (unsigned i = 0; i < p->count; ++i) {
        struct prx_row *const r = &p->rows[i];
        const int expected = prx_expected(r);
        if (expected >= 0 && r->clocks != expected)
            r->flags |= PRR_TIMING;
        p->flags |= r->flags;
    }
}

PRX_TEXT static void prx_capture(struct accu_result *result)
{
    struct prx_packet *const p = &PRX_PACKET;
    if (result->kind == ACCU_FAULT)
        p->flags |= PRR_SETUP;
    p->elapsed = C0_COUNT() - p->elapsed;
    accu_probe_capture(PRX_ID, p, offsetof(struct prx_packet, rows) + p->count * sizeof *p->rows);
}

PRX_TEXT static void prx_test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    struct prx_packet *const p = &PRX_PACKET;
    const unsigned profile = accu_test_argument();
    const bool compact = profile != PRX_FORWARD && profile != PRX_REVERSE;
    const bool reverse = profile == PRX_REVERSE || profile == PRX_SHORT_REVERSE;
    const size_t bytes = sizeof(uint32_t) * (prx_end - prx_image);
    const volatile uint32_t *const status = (void *)PRR_STATUS;
    const volatile uint32_t *const mi = (void *)PRR_MI_INTR;
    const volatile uint32_t *const ram = (void *)PRR_PIF_RAM;
    const volatile uint32_t *const ri = (void *)PRR_RI;
    const volatile uint32_t *const vi = (void *)0xa4400000u;
    *p = (struct prx_packet){
        .magic = PRX_MAGIC, .version = 1, .stride = sizeof *p->rows, .profile = profile,
        .expected = compact ? PRX_PHASES * PRX_SHORT_CELLS + PRX_TAIL_ROWS : PRX_ROWS,
        .elapsed = C0_COUNT(), .code = PRR_CODE, .first = PRR_CODE + 4 * (prx_first - prx_image),
        .middle = PRR_CODE + 4 * (prx_middle - prx_image), .second = PRR_CODE + 4 * (prx_second - prx_image),
        .tail = PRR_CODE + 4 * (prx_tail - prx_image), .close = PRR_CODE + 4 * (prx_close - prx_image),
    };
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    accu_probe_save_video();
    accu_on_cleanup(accu_probe_restore_video);
    accu_after_cleanup(prx_capture);
    if (bytes > PRR_CODE_BYTES || !accu_guard_rcp_origin(&p->origin) || accu_refresh_devices_busy() ||
        !accu_probe_quiet_ntsc_video() || !accu_vi_start_scanout(0x13016, 0, 0x03ff0000)) {
        p->flags = PRR_SETUP;
        goto finish;
    }
    p->vi_control = vi[0];
    p->h_sync = vi[7];
    p->h_start = vi[9];
    p->v_start = vi[10];
    p->v_sync = vi[6];
    p->leap = vi[8];
    p->initial_si = *status;
    p->initial_mi = *mi;
    p->initial_ri = *ri;
    if (!prr_idle(p->initial_si, p->initial_mi) || !(p->initial_ri & PRR_RI_ENABLE) ||
        p->vi_control != 0x13016 || p->h_sync != 3093 || p->h_start || p->v_start != 0x03ff0000 ||
        p->v_sync != 525 || p->leap != 0x0c150c15) {
        p->flags = PRR_SETUP;
        goto finish;
    }
    for (unsigned port = 1; port < PRX_PORTS; ++port)
        p->start_value[port] = *(volatile uint32_t *)(uintptr_t)prx_ports[port];
    if (p->start_value[PRX_MI_VERSION] != PRX_MI_ID || p->start_value[PRX_SP_BUSY]) {
        p->flags |= PRR_VALUE;
        goto finish;
    }
    p->ram_before = *ram;
    prr_runner *const run = (void *)(PRR_CODE + 4 * (prx_entry - prx_image));
    for (unsigned i = 0; i < p->expected; ++i) {
        struct prx_row *const row = &p->rows[p->count++];
        *row = prx_visit(reverse ? p->expected - 1 - i : i, compact);
        PRX_WORK.trace = (struct prx_trace){.address = prx_ports[row->port],
                                           .age = reverse ? PRX_LAST_AGE : PRX_FIRST_AGE};
        for (unsigned j = 0; j < 4; ++j) {
            PRX_WORK.head[j] = PRX_GUARD ^ j;
            PRX_WORK.tail[j] = ~PRX_GUARD ^ j;
        }
        prx_install(row, bytes);
        run(&PRX_WORK.trace.taps, PRR_ROM_FIRST, PRR_ROM_LAST,
            PRX_GAP_COUNT + row->phase / 2 - PRR_GAP_OVERHEAD - !(row->phase & 1));
        row->trace = PRX_WORK.trace;
        row->flags = prx_check(p, row);
        for (unsigned j = 0; j < 4; ++j)
            if (PRX_WORK.head[j] != (PRX_GUARD ^ j) || PRX_WORK.tail[j] != (~PRX_GUARD ^ j))
                row->flags |= PRR_VALUE;
        p->flags |= row->flags;
        if (p->flags & PRR_STATE)
            break;
    }
    p->ram_after = *ram;
    p->final_si = *status;
    p->final_mi = *mi;
    if (p->ram_after != p->ram_before || p->final_si != p->initial_si || p->final_mi != p->initial_mi ||
        accu_refresh_devices_busy() || vi[0] != p->vi_control || vi[7] != p->h_sync ||
        vi[9] != p->h_start || vi[10] != p->v_start || vi[6] != p->v_sync || vi[8] != p->leap)
        p->flags |= PRR_STATE;
    for (unsigned port = 1; port < PRX_PORTS; ++port) {
        p->final_value[port] = *(volatile uint32_t *)(uintptr_t)prx_ports[port];
        if (p->final_value[port] != p->start_value[port])
            p->flags |= PRR_STATE;
    }
    if (!p->flags)
        prx_grade(p);
finish:
    accu_exact_scored(result, p->flags, PRR_TIMING);
}

ACCU_TEST_TABLE(accu_pif_register_read_tests) = {
    {PRX_ID, "si.pif-register-read-turn", prx_test, .flags = ACCU_TEST_QUIET | ACCU_TEST_RCP_PHASE_ENTRY,
     .meta = &accu_meta_reciprocal_scope},
    {0},
};
