#include "icache_vi_rows_layout.h"

#define VRW_CODE_FN __attribute__((noipa, section(".text.accu64.after_scopes.final.110.vi_rows")))
#define VRW_DATA __attribute__((section(".rodata.accu64.after_scopes.final.110.vi_rows")))

/* Does closing H suppress VI's memory traffic? Hold the A primer fixed,
   move the source under the beam, and probe the predicted row and both
   neighbors during service and after it. Empty V should retain A. */
struct vrw_layout { uint16_t width, offset; };
static const struct vrw_layout vrw_layouts[] VRW_DATA = {
    {320, 0}, {320, 128}, {320, 2048},      /* rotate, then recover the pattern */
    {320, 96}, {320, 104}, {320, 120},     /* 32, 24 or 8 bytes left in a row */
    {316, 336}, {308, 1008}, {256, 1280},  /* preserve the starting row offset */
};

enum {
    VRW_LAYOUTS = sizeof vrw_layouts / sizeof *vrw_layouts,
    VRW_PLANS = 8, VRW_LINES = 20, VRW_GROUPS = VRW_LAYOUTS * VISITS * ICL_MODES,
    VRW_ROWS = VRW_GROUPS * VRW_PLANS * VRW_LINES,
    VRW_SURFACE = ACCU_timed_scanout_BYTES + 2048,
    VRW_A_WORD = 0x2d96b853,
};

/* Sixteen positions for the 640-byte stride, then additional boundary
   cases at widths 308 and 316. n is relative to #2414's VI_CURRENT 124. */
static const uint8_t vrw_lines[VRW_LINES] VRW_DATA = {
    4, 7, 10, 13, 16, 19, 22, 25, 28, 31, 34, 37, 40, 43, 46, 49, 85, 97, 106, 112,
};
struct vrw_trace {
    uint32_t stamp[4], word, cause[VRW_CAUSES];
};
struct vrw_row {
    uint32_t n, plan, address, stamp[4], word, ip2, after;
};
struct vrw_packet {
    uint32_t magic, version, flags, count, origin, scan, prime, code;
    struct devices state[VRW_GROUPS][2];
    struct vrw_row rows[VRW_ROWS];
};

_Static_assert(VRW_CODE == ACCU_SCRATCH_BASE + ACCU_redirect_runner_OFFSET &&
               VRW_BYTES <= VRP_BYTES && VRP_BYTES <= ACCU_redirect_runner_BYTES &&
               VRW_PRIME == ACCU_SCRATCH_BASE + ACCU_idr_a_OFFSET &&
               IC_INDEX(idr_a) + IDR_LINE <= IC_INDEX(redirect_runner) &&
               IC_INDEX(redirect_runner) + VRP_BYTES <= 0x4000,
               "VI observer and A have distinct I-cache indices");
_Static_assert(ACCU_timed_scanout_OFFSET + VRW_SURFACE <= ACCU_timed_pixels_OFFSET + ACCU_timed_pixels_BYTES &&
               ACCU_timed_pixels_OFFSET + ACCU_timed_pixels_BYTES <= ACCU_probe_packet_OFFSET &&
               sizeof(struct vrw_packet) <= ACCU_probe_packet_BYTES &&
               offsetof(struct vrw_packet, rows) == 5792 && sizeof(struct vrw_row) == 40 &&
               offsetof(struct vrw_trace, cause) == 20 && VRW_CAUSES == 21,
               "VI row surface, assembly stamps and RAW packet");

extern const uint32_t vrw_image[];
typedef unsigned (*vrw_runner)(unsigned, struct vrw_trace *, uintptr_t, unsigned);

/* Closed-H NTSC empirical model, in RCP clocks. A row change between
   lines costs five. Spanning two rows across three source positions
   adds ten. A split 32-byte span has a further position-specific cost.
   The observations identify the final row. Request order is unknown. */
static VRW_CODE_FN unsigned vrw_service(unsigned y, unsigned stride)
{
    const unsigned z = y & 2047;
    unsigned slots = 99 + 5 * (z + 24 < stride) + 10 * (z + 2 * stride + 24 >= 2048);
    for (unsigned i = 0; i < 3; ++i)
        if (((y + i * stride) & 2047) + 24 >= 2048)
            slots += i ? 7 : 12;
    return slots;
}

static VRW_CODE_FN bool vrw_grade_read(struct accu_result *result, const struct vrw_row *r,
                                      const struct devices *state, unsigned origin,
                                      unsigned prime, unsigned shift)
{
    const unsigned stride = 2 * state->width;
    const unsigned y = state->origin + (42 + r->n) * stride;
    const bool passing = state->v_start == WINDOW_V;
    const unsigned page = passing ? y + 24 : prime;
    const bool hit = (page >> 11) == (r->address >> 11);

    /* VR4300 UM §6.3.3. The opening pair is three clocks apart,
       the closing pair one. Recover the half at each first stamp. */
    const unsigned half = r->stamp[1] - r->stamp[0] - 1;
    const unsigned phase = (2 * ((r->stamp[0] - origin) % 3) + half + 4) % 3;
    const int end = 2 * (r->stamp[2] - r->stamp[0]) + (r->stamp[3] - r->stamp[2]) - half - 4;
    const unsigned irq = __builtin_ctz(r->ip2);
    const unsigned irq_phase = (phase + irq) % 3;
    /* The IRQ itself must land on the observed RCP sampling grid. */
    if (irq_phase == 2) {
        accu_exact(result, BAD_PHASE, 0);
        return false;
    }
    if (r->plan & 1) {
        /* The late read has no remaining VI hold. */
        const unsigned issue = VRW_CAUSES + 8 + 3 * VRW_DELAY - shift;
        const unsigned residue = (phase + issue) % 3;
        const int cost = hit ? 35 - (residue == 2) : 42 + (residue == 1);
        accu_timing_check(result, end - (int)issue, cost, cost);
    } else {
        const unsigned slots = (passing ? vrw_service(y, stride) : 80) - 5 * hit;
        /* Model endpoint is one clock after the first closing Count.
           Preserve the hole between nonconsecutive predictions. */
        const int elapsed = end + 1 - (int)irq;
        const int fast = (3 * slots + irq_phase) / 2;
        const int slow = (3 * (slots + 1) + irq_phase) / 2;
        const int expected = elapsed == slow ? slow : fast;
        accu_timing_check(result, elapsed, expected, expected);
    }
    return true;
}

static VRW_CODE_FN void vrw_grade(struct accu_result *result, const struct vrw_packet *p)
{
    accu_exact(result, p->flags, 0);
    if (p->flags)
        return;
    for (unsigned i = 0; i < VRW_ROWS; ++i) {
        const unsigned group = i / (VRW_PLANS * VRW_LINES);
        if (!vrw_grade_read(result, &p->rows[i], p->state[group], p->origin, p->prime, 0))
            return;
    }
}

static VRW_CODE_FN unsigned vrw_sample(struct vrw_row *r, unsigned n, unsigned plan,
                                       const struct devices *state)
{
    const unsigned line = 124 + 2 * n;
    const unsigned y = state->origin + (42 + n) * 2 * state->width;
    const unsigned address = plan >= 6 ? (VRW_PRIME & 0x1fffffff) : y + (plan / 2) * 2048 - 2048;
    r->n = n;
    r->plan = plan;
    r->address = address;

    /* Stack saves can evict a dirty packet line. Give both refresh
       phases a line after warming. Starting only two lines early cost
       two extra RCP clocks at the conflicting D-cache indices. */
    struct vrw_trace t;
    if (!icl_wait_line(line - 6) ||
        !((vrw_runner)ACCU_SCRATCH(redirect_runner))(line, &t, address | 0xa0000000,
                                                     plan & 1 ? VRW_DELAY : 0))
        return BAD_PHASE;
    r->after = vi[4];
    r->word = t.word;
    for (unsigned i = 0; i < 4; ++i)
        r->stamp[i] = t.stamp[i];
    unsigned bits = 0;
    for (unsigned i = 0; i < VRW_CAUSES; ++i)
        bits |= ((t.cause[i] >> 10) & 1) << i;
    r->ip2 = bits;
    const unsigned ticks = t.stamp[1] - t.stamp[0];
    /* Require low followed by high with a single transition. */
    if (r->after != line || ticks - 1 > 1 || t.stamp[3] - t.stamp[2] > 1 ||
        !bits || (bits & 1) || bits + (bits & -bits) != (1u << VRW_CAUSES))
        return BAD_PHASE;
    return t.word == (plan >= 6 ? VRW_A_WORD : SCAN_WORD) ? 0 : BAD_RETURN;
}

static VRW_CODE_FN bool vrw_state(struct devices d, unsigned scan, unsigned width, unsigned vertical)
{
    if (d.h_start || d.width != width || !(d.refresh & ICL_RI_ENABLE))
        return false;
    d.h_start = WINDOW_H;
    d.width = 320;
    return device_window_ok(&d, true, scan, vertical);
}

static inline __attribute__((always_inline)) bool vrw_prepare(unsigned scan, uint32_t *origin,
                                                               const uint32_t *image, size_t bytes)
{
    void *const plane = ACCU_SCRATCH(timed_scanout);
    void *const prime = ACCU_SCRATCH(idr_a);
    accu_probe_save_video();
    accu_on_cleanup(accu_probe_restore_video);
    /* Acquire the DPC origin before seeding the overlapping surface. */
    if (!video(false, scan) || !accu_rdp_entry_phase(origin))
        return false;
    accu_install_code(ACCU_SCRATCH(redirect_runner), image, bytes);
    data_cache_hit_writeback_invalidate(prime, IDR_LINE);
    *(volatile uint32_t *)UncachedAddr(prime) = VRW_A_WORD;
    data_cache_hit_writeback_invalidate(plane, VRW_SURFACE);
    volatile uint32_t *const pixels = UncachedAddr(plane);
    for (unsigned i = 0; i < VRW_SURFACE / 4; ++i)
        pixels[i] = SCAN_WORD;
    __asm__ volatile("sync" ::: "memory");

    /* Keep only VI on IP2. The shared cleanup restores VI, MI and Status. */
    icl_saved_status = C0_STATUS();
    C0_WRITE_STATUS(icl_saved_status & ~1u);
    icl_saved_mask = *icl_mi_mask;
    icl_used_refresh_gate = false;
    accu_on_cleanup(icl_restore_compare);
    *icl_mi_mask = ICL_MI_MASK_ONLY_VI;
    vi[0] = VISIBLE;
    __asm__ volatile("sync" ::: "memory");
    return true;
}

void VRW_CODE_FN accu_icache_vi_rows(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    struct vrw_packet *const p = (void *)ACCU_SCRATCH(probe_packet);
    void *const code = ACCU_SCRATCH(redirect_runner);
    void *const plane = ACCU_SCRATCH(timed_scanout);
    void *const prime = ACCU_SCRATCH(idr_a);
    memset(p, 0, sizeof *p);
    p->magic = 0x56525731; /* VRW1 */
    p->version = 1;
    p->scan = PhysicalAddr(plane);
    p->prime = PhysicalAddr(prime);
    p->code = (uintptr_t)code;

    if (!vrw_prepare(p->scan, &p->origin, vrw_image, VRW_BYTES)) {
        p->flags = BAD_DEVICE;
        goto done;
    }

    for (unsigned g = 0; g < VRW_GROUPS; ++g) {
        const unsigned visit = (g / ICL_MODES) % VISITS;
        const unsigned vertical = ((g % ICL_MODES) ^ visit) ? WINDOW_V : EMPTY_V;
        const struct vrw_layout layout = vrw_layouts[g / (VISITS * ICL_MODES)];
        const unsigned scan = p->scan + layout.offset;
        /* Change the surface only in empty V. Settle each V transition. */
        if (!(g % (VISITS * ICL_MODES))) {
            vi[1] = scan;
            vi[2] = layout.width;
            __asm__ volatile("sync" ::: "memory");
        }
        if (!icl_select_vertical(vertical)) {
            p->flags = BAD_DEVICE;
            goto done;
        }
        struct devices *const state = p->state[g];
        snapshot(state);
        if (!vrw_state(state[0], scan, layout.width, vertical)) {
            p->flags = BAD_DEVICE;
            goto done;
        }
        for (unsigned a = 0; a < VRW_PLANS; ++a) {
            const unsigned plan = visit ? VRW_PLANS - 1 - a : a;
            for (unsigned i = 0; i < VRW_LINES; ++i) {
                p->flags = vrw_sample(&p->rows[p->count++], vrw_lines[i], plan, state);
                if (p->flags)
                    goto done;
            }
        }
        snapshot(state + 1);
        if (!vrw_state(state[1], scan, layout.width, vertical) ||
            ((state[0].refresh ^ state[1].refresh) & ~ICL_RI_BANK)) {
            p->flags = BAD_DEVICE;
            goto done;
        }
    }
    if (!code_intact(code, vrw_image, VRW_BYTES))
        p->flags |= BAD_CODE;
done:
    if (p->count != VRW_ROWS)
        p->flags |= BAD_PHASE;
    vrw_grade(result, p);
    const size_t bytes = offsetof(struct vrw_packet, rows) + p->count * sizeof(struct vrw_row);
    data_cache_hit_writeback(p, bytes);
    accu_probe_capture(ACCU_ICACHE_CLOSED_LINE, p, bytes);
}

enum {
    VRP_FIRST = 4, VRP_LINES = 3, VRP_ARMS = 8, VRP_GROUPS = VISITS * ICL_MODES,
    VRP_ROWS = VRP_GROUPS * VRP_ARMS * VRP_LINES,
    VRP_LINE_CLOCKS = 5958, VRP_LINE_SLACK = 8,
};
struct vrp_trace {
    struct vrw_trace probe;
    uint32_t previous[2], read_line, next[2], next_cause[VRW_CAUSES];
};
struct vrp_row {
    struct vrw_row probe;
    uint32_t previous[2], next[2], next_ip2, following_line;
};
struct vrp_packet {
    uint32_t magic, version, flags, count, origin, scan, prime, code;
    struct devices state[VRP_GROUPS][2];
    struct vrp_row rows[VRP_ROWS];
    struct vrp_trace trace;
};
extern const uint32_t vrp_image[];
typedef unsigned (*vrp_runner)(unsigned, struct vrp_trace *, uintptr_t, unsigned);

_Static_assert(sizeof(struct vrp_packet) <= ACCU_probe_packet_BYTES &&
               offsetof(struct vrp_trace, previous) == VRP_PREVIOUS &&
               offsetof(struct vrp_trace, read_line) == VRP_READ_LINE &&
               offsetof(struct vrp_trace, next) == VRP_NEXT &&
               offsetof(struct vrp_trace, next_cause) == VRP_NEXT_CAUSE &&
               sizeof(struct vrp_row) == 64, "VI phase worker and RAW packet");

static VRW_CODE_FN uint32_t vrp_ip2(const uint32_t cause[VRW_CAUSES])
{
    uint32_t bits = 0;
    for (unsigned i = 0; i < VRW_CAUSES; ++i)
        bits |= ((cause[i] >> 10) & 1) << i;
    return bits;
}

static bool vrp_transition(uint32_t bits)
{
    return bits && !(bits & 1) && bits + (bits & -bits) == (1u << VRW_CAUSES);
}

static VRW_CODE_FN unsigned vrp_sample(struct vrp_packet *p, unsigned n, unsigned arm)
{
    struct vrp_row *const r = &p->rows[p->count++];
    struct vrp_trace *const t = &p->trace;
    const unsigned line = 124 + 2 * n;
    const unsigned address = arm & 2 ? p->prime : p->scan + (42 + VRP_FIRST) * 640;
    const unsigned mode = (arm & 1 ? VRW_DELAY : 0) | (arm >> 2);
    r->probe.n = n;
    r->probe.plan = arm;
    r->probe.address = address;
    if (!icl_wait_line(line - 6) ||
        !((vrp_runner)ACCU_SCRATCH(redirect_runner))(line, t, address | 0xa0000000, mode))
        return BAD_PHASE;

    r->probe.after = t->read_line;
    r->following_line = vi[4];
    r->probe.word = t->probe.word;
    for (unsigned i = 0; i < 4; ++i)
        r->probe.stamp[i] = t->probe.stamp[i];
    for (unsigned i = 0; i < 2; ++i) {
        r->previous[i] = t->previous[i];
        r->next[i] = t->next[i];
    }
    r->probe.ip2 = vrp_ip2(t->probe.cause);
    r->next_ip2 = vrp_ip2(t->next_cause);
    const unsigned half = t->probe.stamp[1] - t->probe.stamp[0] - 1;
    const unsigned previous_half = t->previous[1] - t->previous[0] - 1;
    const unsigned next_half = t->next[1] - t->next[0] - 1;
    if (r->probe.after != line || r->following_line != line + 2 || half > 1 ||
        previous_half > 1 || next_half > 1 || t->probe.stamp[3] - t->probe.stamp[2] > 1 ||
        !vrp_transition(r->probe.ip2) || !vrp_transition(r->next_ip2))
        return BAD_PHASE;

    const int irq = (int)__builtin_ctz(r->probe.ip2), next = (int)__builtin_ctz(r->next_ip2);
    /* The previous poll is six clocks wide. Its first Count tap follows
       the winning Cause sample by three clocks. Both dense trains date
       the first high sample directly. */
    const int before = (int)(2 * (t->probe.stamp[0] - t->previous[0])) + (int)half -
                       (int)previous_half + irq + 7;
    const int after = (int)(2 * (t->next[0] - t->probe.stamp[0])) + (int)next_half - (int)half + next - irq;
    if (before > VRP_LINE_CLOCKS + VRP_LINE_SLACK || before + 5 < VRP_LINE_CLOCKS - VRP_LINE_SLACK ||
        after < VRP_LINE_CLOCKS - VRP_LINE_SLACK || after > VRP_LINE_CLOCKS + VRP_LINE_SLACK)
        return BAD_PHASE;
    return t->probe.word == (arm & 2 ? VRW_A_WORD : SCAN_WORD) ? 0 : BAD_RETURN;
}

void VRW_CODE_FN accu_icache_vi_row_phase(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    struct vrp_packet *const p = (void *)ACCU_SCRATCH(probe_packet);
    memset(p, 0, sizeof *p);
    p->magic = 0x56525731; /* VRW1, fixed targets and paired edges */
    p->version = 2;
    p->scan = PhysicalAddr(ACCU_SCRATCH(timed_scanout));
    p->prime = PhysicalAddr(ACCU_SCRATCH(idr_a));
    p->code = (uintptr_t)ACCU_SCRATCH(redirect_runner);
    if (!vrw_prepare(p->scan, &p->origin, vrp_image, VRP_BYTES)) {
        p->flags = BAD_DEVICE;
        goto done;
    }
    vi[1] = p->scan;
    vi[2] = 320;
    __asm__ volatile("sync" ::: "memory");
    for (unsigned g = 0; g < VRP_GROUPS; ++g) {
        const unsigned visit = g / ICL_MODES;
        const unsigned vertical = ((g % ICL_MODES) ^ visit) ? WINDOW_V : EMPTY_V;
        struct devices *const state = p->state[g];
        if (!icl_select_vertical(vertical)) {
            p->flags = BAD_DEVICE;
            goto done;
        }
        snapshot(state);
        if (!vrw_state(state[0], p->scan, 320, vertical)) {
            p->flags = BAD_DEVICE;
            goto done;
        }
        for (unsigned a = 0; a < VRP_ARMS; ++a) {
            const unsigned arm = visit ? VRP_ARMS - 1 - a : a;
            for (unsigned i = 0; i < VRP_LINES; ++i) {
                const unsigned n = VRP_FIRST + (visit ? VRP_LINES - 1 - i : i);
                p->flags = vrp_sample(p, n, arm);
                if (p->flags)
                    goto done;
            }
        }
        snapshot(state + 1);
        if (!vrw_state(state[1], p->scan, 320, vertical) ||
            ((state[0].refresh ^ state[1].refresh) & ~ICL_RI_BANK)) {
            p->flags = BAD_DEVICE;
            goto done;
        }
    }
    if (!code_intact(ACCU_SCRATCH(redirect_runner), vrp_image, VRP_BYTES))
        p->flags = BAD_CODE;
done:
    if (p->count != VRP_ROWS)
        p->flags |= BAD_PHASE;
    accu_exact(result, p->flags, 0);
    if (!p->flags) {
        for (unsigned i = 0; i < p->count; ++i) {
            const struct vrw_row *const r = &p->rows[i].probe;
            if (!vrw_grade_read(result, r, p->state[i / (VRP_ARMS * VRP_LINES)],
                                p->origin, p->prime, (r->plan >> 2) * VRP_SHIFT))
                break;
        }
    }
    const size_t bytes = offsetof(struct vrp_packet, rows) + p->count * sizeof(struct vrp_row);
    data_cache_hit_writeback(p, bytes);
    accu_probe_capture(ACCU_ICACHE_CLOSED_LINE, p, bytes);
}

#include "icache_vi_train.inc"
#include "icache_vi_intervals.inc"

#undef VRW_DATA
#undef VRW_CODE_FN
