enum {
    ERA_SCAN_SHORT_ID = 2486, ERA_SCAN_MAGIC = 0x45525631, /* ERV1 */
    ERA_SCAN_CONTROL = 0x13016, ERA_SCAN_WIDTH = 320, ERA_SCAN_LINES = 240,
    ERA_SCAN_H = 0x006c02ec, ERA_SCAN_V = 0x002501ff, ERA_SCAN_EMPTY_V = 0x03ff0000,
    ERA_SCAN_LINE = 192, ERA_SCAN_LAST = 210, ERA_SCAN_SHORT_LAST = 476, ERA_SCAN_BAD_BEAM = 16,
    ERA_SCAN_WRAP_ROOM = 1u << 19,
    ERA_SCAN_TIMED = 3 * 2 * PHASES, ERA_SCAN_SHORT_PHASES = 3,
    ERA_SCAN_SHORT_TIMED = 3 * 2 * ERA_SCAN_SHORT_PHASES,
};
enum { ERA_VI_OFF, ERA_VI_H_CLOSED, ERA_VI_V_BLANK, ERA_VI_VISIBLE, ERA_VI_MODES };
enum {
    ERA_SCAN_ROWS = 2 * (PHASES + ERA_VI_MODES * ERA_SCAN_TIMED),
    ERA_SCAN_SHORT_ROWS = 2 * PHASES + ERA_VI_MODES * ERA_SCAN_SHORT_TIMED,
};

struct era_beam_sample {
    uint32_t lo, value, hi;
};
struct era_scan_row {
    uint32_t mode;
    struct era_beam_sample previous, opening, closing;
    struct era_row read;
};
struct era_scan_vi {
    uint32_t control, origin, width, h, v, first;
};
struct era_scan_packet {
    uint32_t magic, stride, count, complete, flags, origin, anchor, end_anchor;
    uint32_t ri_before, ri_after;
    struct era_context context;
    uint32_t code, open, load, close, elapsed, gate, last;
    struct era_scan_vi vi_state[2 * ERA_VI_MODES + 2];
    struct era_scan_row rows[ERA_SCAN_ROWS];
};

ACCU_SCRATCH_BEFORE(dcr_work, beam_counter_scanout);
ACCU_SCRATCH_BEFORE(beam_counter_scanout, probe_packet);
_Static_assert(2 * ERA_SCAN_WIDTH * ERA_SCAN_LINES == ACCU_beam_counter_scanout_BYTES &&
    sizeof(struct era_scan_packet) <= ACCU_probe_packet_BYTES &&
    sizeof(struct era_scan_row) == 148 && offsetof(struct era_scan_packet, rows) == 324,
    "ERV1 framebuffer and packet layout");

static unsigned era_scan_beam(uint32_t beam)
{
    return beam & 0x3fe;
}

static bool era_scan_wait_retrace(void)
{
    const uint32_t start = TICKS_READ();
    do {
        if (!era_scan_beam(vi[4]))
            return true;
    } while (TICKS_READ() - start < TICKS_FROM_MS(40));
    return false;
}

static bool era_scan_state(struct era_scan_vi *state, unsigned mode, unsigned first, bool compact)
{
    const uint32_t horizontal = mode == ERA_VI_OFF || mode == ERA_VI_H_CLOSED ? 0 : ERA_SCAN_H;
    const uint32_t vertical = mode == ERA_VI_OFF || mode == ERA_VI_V_BLANK ? ERA_SCAN_EMPTY_V : ERA_SCAN_V;
    const uint32_t scan = PhysicalAddr(ACCU_SCRATCH(beam_counter_scanout));
    /* SGI rcp.h: VI_CURRENT gives the half-line. H_VIDEO and V_VIDEO
       gate separate windows, and the low CONTROL bits select pixel size. */
    if (compact && mode == ERA_VI_H_CLOSED) {
        /* Quiet preparation has already crossed a complete empty field. */
        vi[0] = ERA_SCAN_CONTROL;
        dma_barrier();
        if (!era_scan_wait_retrace())
            return false;
        vi[10] = vertical;
        dma_barrier();
    } else if (compact && mode == ERA_VI_VISIBLE) {
        /* V has been empty since setup of the preceding programmed state.
           Open it at the next retrace and keep the rest of that state. */
        if (!era_scan_wait_retrace())
            return false;
        vi[10] = vertical;
        dma_barrier();
    } else if (mode != ERA_VI_OFF || first) {
        /* Setup has already crossed an empty field for the initial OFF arm. */
        accu_vi_stop_scanout();
        if (!accu_vi_start_scanout(ERA_SCAN_CONTROL, horizontal, vertical))
            return false;
        if (mode == ERA_VI_OFF)
            accu_vi_stop_scanout();
    }
    *state = (struct era_scan_vi){vi[0], vi[1], vi[2], vi[9], vi[10], first};
    return state->control == (mode == ERA_VI_OFF ? 0 : ERA_SCAN_CONTROL) &&
        state->origin == scan && state->width == ERA_SCAN_WIDTH &&
        state->h == horizontal && state->v == vertical;
}

static struct era_beam_sample era_scan_beam_read(void)
{
    struct era_beam_sample sample;
    sample.lo = TICKS_READ();
    sample.value = vi[4];
    sample.hi = TICKS_READ();
    return sample;
}

static bool era_scan_gate(struct era_scan_row *r)
{
    struct era_beam_sample previous = era_scan_beam_read();
    const uint32_t start = previous.lo;
    do {
        const struct era_beam_sample next = era_scan_beam_read();
        /* Reserve the rest of the sampling aperture before warming. When
           Count is about to wrap, the next field is past the rollover. */
        if (era_scan_beam(previous.value) == ERA_SCAN_LINE - 2 &&
            era_scan_beam(next.value) == ERA_SCAN_LINE && next.hi < UINT32_MAX - ERA_SCAN_WRAP_ROOM) {
            r->previous = previous;
            r->opening = next;
            return true;
        }
        previous = next;
    } while (previous.hi - start < TICKS_FROM_MS(40));
    r->opening = previous;
    return false;
}

static bool era_scan_capture(struct era_scan_packet *p, unsigned mode, unsigned target,
                             unsigned dep, unsigned phase, unsigned order, bool align)
{
    struct era_scan_row *const r = &p->rows[p->complete];
    r->mode = mode;
    if (mode == ERA_VI_OFF || !align) {
        /* The beam may stop when pixel output is disabled. Retain its
           bracket and use the same RI edge and Count gate as enabled VI. */
        r->previous = (struct era_beam_sample){0};
        r->opening = era_scan_beam_read();
    } else if (!era_scan_gate(r)) {
        r->closing = r->opening;
        r->read = (struct era_row){.target = target, .dependent = dep,
                                   .phase = phase, .order = order, .flags = ERA_SCAN_BAD_BEAM};
        ++p->complete;
        p->flags |= r->read.flags;
        return false;
    }
    era_measure(&r->read, &p->context, &p->origin, !p->complete, target, dep, phase, order);
    r->closing = era_scan_beam_read();
    ++p->complete;

    if ((mode != ERA_VI_OFF && (era_scan_beam(r->opening.value) < p->gate ||
                                era_scan_beam(r->closing.value) > p->last ||
                                era_scan_beam(r->closing.value) < era_scan_beam(r->opening.value) ||
                                (align && r->opening.hi - r->previous.lo > 256))) ||
        r->read.raw.edge[0] - r->opening.lo > r->closing.hi - r->opening.lo)
        r->read.flags |= ERA_SCAN_BAD_BEAM;
    p->flags |= r->read.flags;
    return !(r->read.flags & (ERA_SCAN_BAD_BEAM | ERA_BAD_DEVICE | ERA_BAD_PHASE));
}

/* Compare the END write at the same scanout phase. Traffic from VI can shift the
 * time at which RAM supplies the next commands. */
static void era_scan_grade(struct accu_result *result, struct era_scan_packet *p)
{
    struct era_row reference[PHASES];
    for (unsigned i = 0; i < PHASES; ++i)
        reference[i] = p->rows[i].read;
    p->anchor = era_reference(reference);
    for (unsigned i = 0; i < PHASES; ++i)
        reference[i] = p->rows[p->count - PHASES + i].read;
    p->end_anchor = era_reference(reference);

    if (p->anchor == 3 || p->anchor != p->end_anchor)
        p->flags |= ERA_BAD_ANCHOR;
    accu_exact(result, p->flags, 0);
    if (p->flags)
        return;
    for (unsigned i = 0; i < p->count; ++i) {
        struct era_scan_row *const r = &p->rows[i];
        r->read.relative = (r->read.residue + 3 - p->anchor) % 3;
        /* The original console retains ERA1's law in the selected beam
           aperture. Grade each arm using the opening STATUS anchor. */
        const unsigned expected = era_expected(&r->read);
        accu_timing_check(result, r->read.clocks, expected, expected);
    }
}

static void era_scanout(struct accu_result *result, bool compact)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    if (!accu_probe_claim_rdp_video(result))
        return;
    const uint32_t cpu_status = C0_STATUS();

    C0_WRITE_STATUS(cpu_status & ~1u);
    const uint32_t start = TICKS_READ();
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(dcr_work), sizeof(struct era_sample));
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(probe_packet), sizeof(struct era_scan_packet));
    struct era_scan_packet *const p = UncachedAddr(ACCU_SCRATCH(probe_packet));
    memset(p, 0, offsetof(struct era_scan_packet, rows));
    p->magic = ERA_SCAN_MAGIC;
    p->stride = sizeof(struct era_scan_row);
    p->count = compact ? ERA_SCAN_SHORT_ROWS : ERA_SCAN_ROWS;
    p->anchor = p->end_anchor = 3;
    p->code = ERA_CODE;
    p->open = ERA_CODE + ERA_OPEN;
    p->load = ERA_CODE + ERA_BODY;
    p->close = ERA_CODE + ERA_CLOSE;
    p->gate = ERA_SCAN_LINE;
    p->last = compact ? ERA_SCAN_SHORT_LAST : ERA_SCAN_LAST;
    p->ri_before = *ri;

    if (!drp_idle() || !(p->ri_before & ERA_RI_ENABLE))
        goto bad_device;
    if (compact) {
        if (!accu_probe_quiet_ntsc_video())
            goto bad_device;
    } else {
        accu_probe_park_ntsc_video();
    }

    void *const framebuffer = ACCU_SCRATCH(beam_counter_scanout);
    memset(framebuffer, 0x39, ACCU_beam_counter_scanout_BYTES);
    data_cache_hit_writeback(framebuffer, ACCU_beam_counter_scanout_BYTES);
    vi[1] = PhysicalAddr(framebuffer);
    vi[2] = ERA_SCAN_WIDTH;
    vi[3] = 1023;
    vi[4] = 0;
    vi[11] = 0x000e0204;
    vi[12] = 512;
    vi[13] = 1024;
    dma_barrier();

    if (!era_setup(&p->context, !compact) || !era_scan_state(&p->vi_state[0], ERA_VI_OFF, 0, compact))
        goto bad_device;

    for (unsigned phase = 0; phase < PHASES; ++phase)
        if (!era_scan_capture(p, ERA_VI_OFF, ERA_STATUS, 0, phase, 0, false))
            goto finish;
    const unsigned orders = compact ? 1 : 2;
    const unsigned arms = compact ? ERA_SCAN_SHORT_TIMED : ERA_SCAN_TIMED;
    const unsigned phases = compact ? ERA_SCAN_SHORT_PHASES : PHASES;
    for (unsigned order = 0; order < orders; ++order) {
        for (unsigned m = 0; m < ERA_VI_MODES; ++m) {
            const unsigned mode = order ? ERA_VI_MODES - 1 - m : m;
            struct era_scan_vi *const state = &p->vi_state[1 + order * ERA_VI_MODES + m];
            if (compact && mode == ERA_VI_OFF) {
                *state = p->vi_state[0];
                state->first = p->complete;
            } else if (!era_scan_state(state, mode, p->complete, compact))
                goto bad_device;
            for (unsigned arm = 0; arm < arms; ++arm) {
                const unsigned key = order ? arms - 1 - arm : arm;
                if (!era_scan_capture(p, mode, ERA_END + key / (2 * phases),
                                      key / phases % 2, key % phases, order, !compact || !arm))
                    goto finish;
            }
        }
    }

    if (!compact && !era_scan_state(&p->vi_state[orders * ERA_VI_MODES + 1], ERA_VI_OFF, p->complete, false))
        goto bad_device;
    for (unsigned phase = 0; phase < PHASES; ++phase)
        if (!era_scan_capture(p, compact ? ERA_VI_VISIBLE : ERA_VI_OFF, ERA_STATUS,
                              0, PHASES - 1 - phase, 1, false))
            goto finish;
    if (!era_idle_state(&p->context))
        goto bad_device;
    goto finish;

bad_device:
    p->flags |= ERA_BAD_DEVICE;
finish:
    p->ri_after = *ri;
    if ((p->ri_before ^ p->ri_after) & ~ERA_RI_BANK)
        p->flags |= ERA_BAD_DEVICE;
    if (p->complete == p->count && !p->flags)
        era_scan_grade(result, p);
    else
        accu_exact(result, p->flags, 0);
    p->elapsed = TICKS_READ() - start;

    C0_WRITE_STATUS(cpu_status);
    accu_probe_capture(compact ? ERA_SCAN_SHORT_ID : ERA_ID, p,
                       offsetof(struct era_scan_packet, rows) + p->complete * sizeof p->rows[0]);
}

static void era_scan_default(struct accu_result *result)
{
    era_scanout(result, true);
}

static void era_run(struct accu_result *result)
{
    if (accu_test_argument())
        era_scanout(result, false);
    else
        era_test(result);
}

static const struct accu_parameter_range era_ranges[] = {{1, 1, 1, "Scope: VI scanout"}};
static const struct accu_parameters era_parameters = {.ranges = era_ranges, .range_count = 1};
const struct accu_test_meta accu_meta_2482 = {.parameters = &era_parameters};
