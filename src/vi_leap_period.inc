#define LEAP_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.123.vi_leap_period")))
#define LEAP_DATA __attribute__((section(".rodata.accu64.after_scopes.final.123.vi_leap_period")))

enum {
    LEAP_MAGIC = 0x564c5031, /* VLP1 */
    LEAP_H = 3093, LEAP_V = 525, LEAP_CONTROL = 0x13016,
    LEAP_INTERVALS = 64, LEAP_PASSES = 2, LEAP_CALIBRATIONS = 3,
    LEAP_BAD_ECHO = 1, LEAP_BAD_EDGE = 2, LEAP_BAD_DEVICE = 4, LEAP_BAD_RESTORE = 8,
};
static const struct leap_mode {
    uint32_t horizontal, leap;
} leap_modes[] LEAP_DATA = {
    {LEAP_H, LEAP_H},
    {LEAP_H, LEAP_H - 16},
    {LEAP_H, LEAP_H + 16},
    {LEAP_H + 1, LEAP_H},
    {LEAP_H, LEAP_H + 128},
    {1023, LEAP_H},
    {LEAP_H, LEAP_H},
};

static const uint16_t leap_lines[] LEAP_DATA = {190, 192, 194, 520, 522, 524, 0, 2, 4};
enum {
    LEAP_MODES = sizeof leap_modes / sizeof *leap_modes,
    LEAP_LINES = sizeof leap_lines / sizeof *leap_lines,
    LEAP_ROWS = LEAP_PASSES * LEAP_MODES,
};

struct leap_point { uint32_t lo, line, hi; };
struct leap_edge { struct leap_point before, after; };
struct leap_row {
    uint32_t pass, mode, h_sync, leap, complete, flags;
    uint32_t vi_before[VI_REGS], vi_after[VI_REGS], before[DEVICES], after[DEVICES];
    struct leap_edge warmup, edge[LEAP_INTERVALS + 1][LEAP_LINES];
};

struct leap_report {
    uint32_t magic, version, expected, count, flags, stride, fields, edges, tv;
    uint32_t extra_count[LEAP_PASSES][LEAP_CALIBRATIONS];
    uint32_t saved[VI_REGS], restored[VI_REGS];
    struct leap_row rows[LEAP_ROWS];
    struct leap_edge extra[LEAP_PASSES][LEAP_CALIBRATIONS][LEAP_INTERVALS];
};

#define leap_packet (*(struct leap_report *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof(struct leap_edge) == 24 && offsetof(struct leap_row, edge) == 232 &&
               offsetof(struct leap_report, rows) == 172 && sizeof leap_packet + 64 <= ACCU_probe_packet_BYTES,
               "Progressive VI packet layout");

static inline struct leap_point leap_current(void)
{
    struct leap_point point;
    asm volatile("mfc0 %0,$9\n\tlw %1,0(%3)\n\tmfc0 %2,$9"
                 : "=&r"(point.lo), "=&r"(point.line), "=&r"(point.hi) : "r"(vi + 4) : "memory");
    return point;
}

static LEAP_CODE bool leap_edge_at(struct leap_edge *out, unsigned target)
{
    struct leap_point before = leap_current();
    const uint32_t start = before.lo;
    struct leap_point after;
    do {
        after = leap_current();
        const unsigned previous = before.line & 0x3fe;
        if (previous != target && (after.line & 0x3fe) == target) {
            *out = (struct leap_edge){before, after};
            return previous == (target ? target - 2 : LEAP_V - 1);
        }
        before = after;
    } while (after.hi - start < TICKS_FROM_MS(46));
    /* Store the last poll even if the requested line never arrived. */
    *out = (struct leap_edge){before, after};
    return false;
}

static LEAP_CODE void leap_vi_snapshot(uint32_t *dst)
{
    for (unsigned i = 0; i < VI_REGS; ++i)
        dst[i] = vi[i];
}

static LEAP_CODE bool leap_mode_echo(const uint32_t *regs, const struct leap_row *row)
{
    return regs[0] == LEAP_CONTROL && regs[2] == 320 && regs[3] == 1023 && regs[6] == LEAP_V &&
           regs[7] == row->h_sync && regs[8] == row->leap && regs[9] == 0 &&
           regs[10] == 0x002501ff && regs[12] == 512 && regs[13] == 1024;
}

static LEAP_CODE unsigned leap_measure(struct leap_row *row)
{
    vi[7] = row->h_sync;
    vi[8] = row->leap;
    asm volatile("sync" ::: "memory");
    leap_vi_snapshot(row->vi_before);
    snapshot(row->before);
    if (!leap_mode_echo(row->vi_before, row))
        return LEAP_BAD_ECHO;
    if (!idle(row->before))
        return LEAP_BAD_DEVICE;
    if (!leap_edge_at(&row->warmup, leap_lines[0]))
        return LEAP_BAD_EDGE;

    for (unsigned field = 0; field <= LEAP_INTERVALS; ++field)
        for (unsigned i = 0; i < LEAP_LINES; ++i) {
            struct leap_edge *const edge = &row->edge[field][i];
            if (!leap_edge_at(edge, leap_lines[i]))
                return LEAP_BAD_EDGE;
            ++row->complete;
        }
    /* Extend the absolute-clock calibration with just the line-192 anchor. */
    const unsigned mode = row->mode;
    if (mode == 0 || mode >= LEAP_MODES - 2) {
        const unsigned slot = mode ? mode - (LEAP_MODES - LEAP_CALIBRATIONS) : 0;
        uint32_t *const count = &leap_packet.extra_count[row->pass][slot];
        for (unsigned i = 0; i < LEAP_INTERVALS; ++i) {
            if (!leap_edge_at(&leap_packet.extra[row->pass][slot][i], 192))
                return LEAP_BAD_EDGE;
            ++*count;
        }
    }
    leap_vi_snapshot(row->vi_after);
    snapshot(row->after);
    if (!leap_mode_echo(row->vi_after, row))
        return LEAP_BAD_ECHO;
    if (!idle(row->after) || !stable(row->before, row->after))
        return LEAP_BAD_DEVICE;
    return 0;
}

static LEAP_CODE void leap_finish(struct accu_result *result)
{
    struct leap_report *const p = &leap_packet;
    leap_vi_snapshot(p->restored);
    for (unsigned i = 0; i < VI_REGS; ++i)
        if (i != 4 && p->restored[i] != p->saved[i])
            p->flags |= LEAP_BAD_RESTORE;
    data_cache_hit_writeback(p, sizeof *p);
    accu_probe_capture(ACCU_VI_READ_CLOCK, p, sizeof *p);
    if (result->kind != ACCU_FAULT)
        accu_exact(result, p->flags, 0);
}

static LEAP_CODE void progressive_leap_period(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    struct leap_report *const p = &leap_packet;
    memset(p, 0, sizeof *p);
    p->magic = LEAP_MAGIC;
    p->version = 2;
    p->expected = LEAP_ROWS;
    p->stride = sizeof p->rows[0];
    p->fields = LEAP_INTERVALS;
    p->edges = LEAP_LINES;
    p->tv = get_tv_type();
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    leap_vi_snapshot(saved);
    memcpy(p->saved, saved, sizeof saved);
    accu_on_cleanup(restore_video);
    accu_after_cleanup(leap_finish);

    program_video(0);
    vi[0] = LEAP_CONTROL;
    asm volatile("sync" ::: "memory");
    for (unsigned pass = 0; pass < LEAP_PASSES; ++pass)
        for (unsigned i = 0; i < LEAP_MODES; ++i) {
            const unsigned mode = pass ? LEAP_MODES - 1 - i : i;
            struct leap_row *const row = &p->rows[p->count++];
            row->pass = pass;
            row->mode = mode;
            row->h_sync = leap_modes[mode].horizontal;
            const uint32_t leap = leap_modes[mode].leap;
            row->leap = (leap << 16) | leap;
            row->flags = leap_measure(row);
            p->flags |= row->flags;
            if (row->flags)
                return;
        }
}

static LEAP_CODE void vi_read_clock_select(struct accu_result *result)
{
    if (accu_test_argument() == 1)
        progressive_leap_period(result);
    else
        read_clock(result);
}

static const struct accu_parameter_range leap_range[] LEAP_DATA = {
    {1, 1, 1, "Progressive H_SYNC and LEAP"},
};
static const struct accu_parameters leap_parameters LEAP_DATA = {
    .ranges = leap_range, .range_count = 1,
};
const struct accu_test_meta accu_meta_1400 LEAP_DATA = {.parameters = &leap_parameters};

#undef LEAP_DATA
#undef LEAP_CODE
