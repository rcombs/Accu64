/* Fix the CPU probe at A and record a long train within each NTSC field.
   Each four-line group puts witnesses 5, 9 and 13 lines before its target.
   They bracket distinct fractional phases even when the integer period
   between neighboring lines is the same. Grade the released word and
   deadline in ROM. Reconstruct fractional phase on the host. */
static const uint8_t vrt_lines[] VRW_DATA = {
    4, 10, 14, 18, 23, 35, 39, 43, 48, 60, 64, 68, 73, 85, 89, 93,
    98, 110, 114, 118, 123, 135, 139, 143, 148, 160, 164, 168, 173, 186,
};
enum {
    VRT_LINES = sizeof vrt_lines / sizeof *vrt_lines,
    VRT_ARMS = 24,
    VRT_GROUPS = VISITS * ICL_MODES,
    VRT_ROWS = VRT_GROUPS * VRT_ARMS * VRT_LINES,
};

struct vrt_packet {
    uint32_t magic, version, flags, count, origin, scan, prime, code;
    struct devices state[VRT_GROUPS][2];
    struct vrw_row rows[VRT_ROWS];
};

_Static_assert(sizeof(struct vrt_packet) <= ACCU_probe_packet_BYTES &&
               offsetof(struct vrt_packet, rows) == 672,
               "same-field VI packet layout");

static VRW_CODE_FN void vrt_grade(struct accu_result *result, const struct vrt_packet *p)
{
    accu_exact(result, p->flags, 0);
    if (p->flags)
        return;
    for (unsigned i = 0; i < VRT_ROWS; ++i) {
        const struct vrw_row *const row = &p->rows[i];
        if (i % VRT_LINES) {
            const struct vrw_row *const prev = row - 1;
            /* Confirm that waiting for a line never crossed a field.
               At 3093, one scan line is about 2979 Count ticks.
               The loose ceiling includes sampling overhead and is
               well below a field even at the longest gap. */
            const unsigned gap = row->n - prev->n;
            const unsigned interval = row->stamp[0] - prev->stamp[0];
            if (!interval || interval >= 4096 * gap) {
                accu_exact(result, BAD_PHASE, 0);
                return;
            }
        }
        const unsigned group = i / (VRT_ARMS * VRT_LINES);
        if (!vrw_grade_read(result, row, p->state[group], p->origin, p->prime, 0))
            return;
    }
}

void VRW_CODE_FN accu_icache_vi_row_train(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    struct vrt_packet *const p = (void *)ACCU_SCRATCH(probe_packet);
    void *const code = ACCU_SCRATCH(redirect_runner);
    memset(p, 0, sizeof *p);
    p->magic = 0x56525731; /* VRW1 */
    p->version = 3;
    p->scan = PhysicalAddr(ACCU_SCRATCH(timed_scanout));
    p->prime = PhysicalAddr(ACCU_SCRATCH(idr_a));
    p->code = (uintptr_t)code;
    if (!vrw_prepare(p->scan, &p->origin, vrw_image, VRW_BYTES)) {
        p->flags = BAD_DEVICE;
        goto done;
    }

    for (unsigned g = 0; g < VRT_GROUPS; ++g) {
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
        /* Each arm ascends through one field. The next arm waits for
           the first target in a new field. Alternate the first read
           mode between visits and keep late controls in each window. */
        for (unsigned arm = 0; arm < VRT_ARMS; ++arm) {
            const unsigned plan = 6 + ((arm + !visit) % 4 == 0);
            for (unsigned i = 0; i < VRT_LINES; ++i) {
                p->flags = vrw_sample(&p->rows[p->count++], vrt_lines[i], plan, state);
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
    if (!code_intact(code, vrw_image, VRW_BYTES))
        p->flags = BAD_CODE;
done:
    if (p->count != VRT_ROWS)
        p->flags |= BAD_PHASE;
    vrt_grade(result, p);
    const size_t bytes = offsetof(struct vrt_packet, rows) + p->count * sizeof(struct vrw_row);
    data_cache_hit_writeback(p, bytes);
    accu_probe_capture(ACCU_ICACHE_CLOSED_LINE, p, bytes);
}
