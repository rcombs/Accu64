/* Independent same-field IRQ and dependent-read intervals. All targets
   and their preceding compares are away from the NTSC LEAP boundary. */
#define VRV_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.115.vi_intervals")))
#define VRV_DATA __attribute__((section(".rodata.accu64.after_scopes.final.115.vi_intervals")))

static const uint8_t vrv_starts[] VRV_DATA = {4, 13, 19};
static const uint8_t vrv_offsets[] VRV_DATA = {0, 3, 7, 81, 84, 88, 162, 165, 169};
enum vrv_path { VRV_EARLY, VRV_REGISTER, VRV_LATE, VRV_PATHS };
enum {
    VRV_GROUPS = VISITS * VRV_PATHS,
    VRV_LINES = sizeof vrv_offsets,
    VRV_ARMS = 12 * sizeof vrv_starts,
    VRV_FOUR_LINES = 43,
    VRV_FOUR_ARMS = 2 * sizeof vrv_starts,
    VRV_ROWS = VRV_GROUPS * VRV_ARMS * VRV_LINES,
};
_Static_assert(VRV_FOUR_ARMS * VRV_FOUR_LINES <= VRV_ARMS * VRV_LINES,
               "four-line train fits the interval packet");

struct vrv_row {
    uint32_t n, after;
    struct vrw_trace trace;
};

struct vrv_packet {
    uint32_t magic, version, flags, count, origin, scan, prime, code;
    struct devices state[VRV_GROUPS][2];
    struct vrv_row rows[VRV_ROWS];
};

_Static_assert(sizeof(struct vrv_packet) <= ACCU_probe_packet_BYTES &&
               offsetof(struct vrv_packet, rows) == 992 && sizeof(struct vrv_row) == 112,
               "same-field interval packet layout");
extern const uint32_t vrw_register_image[];

static VRV_CODE unsigned vrv_sample(struct vrv_row *row, unsigned n, enum vrv_path path)
{
    const unsigned line = 124 + 2 * n;
    const uint32_t operand = path == VRV_REGISTER ? VRW_A_WORD : (VRW_PRIME | 0x20000000);
    struct vrw_trace trace;
    row->n = n;
    if (!icl_wait_line(line - 6) ||
        !((vrw_runner)ACCU_SCRATCH(redirect_runner))(line, &trace, operand,
                                                     path == VRV_LATE ? VRW_DELAY : 0))
        return BAD_PHASE;
    row->after = vi[4];
    row->trace = trace;
    if (row->after != line || trace.stamp[1] - trace.stamp[0] - 1 > 1 ||
        trace.stamp[3] - trace.stamp[2] > 1 || !vrp_transition(vrp_ip2(trace.cause)))
        return BAD_PHASE;
    return trace.word == VRW_A_WORD ? 0 : BAD_RETURN;
}

static VRV_CODE void vrv_grade(struct accu_result *result, const struct vrv_packet *p,
                              unsigned rows_per_group)
{
    accu_exact(result, p->flags, 0);
    if (p->flags)
        return;
    for (unsigned g = 0; g < VRV_GROUPS; ++g) {
        const unsigned order = g % VRV_PATHS;
        const enum vrv_path path = g < VRV_PATHS ? order : VRV_PATHS - 1 - order;
        for (unsigned i = 0; i < rows_per_group; ++i) {
            const struct vrv_row *const r = &p->rows[g * rows_per_group + i];
            const unsigned bits = vrp_ip2(r->trace.cause);
            if (path == VRV_REGISTER) {
                const uint32_t *const t = r->trace.stamp;
                const unsigned half = t[1] - t[0] - 1;
                const unsigned phase = (2 * ((t[0] - p->origin) % 3) + half + 4) % 3;
                if ((phase + __builtin_ctz(bits)) % 3 == 2) {
                    accu_exact(result, BAD_PHASE, 0);
                    return;
                }
                /* Two register instructions starting at the early LW slot. */
                const unsigned close = 2 * (t[2] - t[0]) + t[3] - t[2] - half - 4;
                accu_timing_check(result, close, VRW_CAUSES + 10, VRW_CAUSES + 10);
            } else {
                const struct vrw_row read = {
                    .n = r->n, .plan = 6 + (path == VRV_LATE), .address = p->prime,
                    .stamp = {r->trace.stamp[0], r->trace.stamp[1], r->trace.stamp[2], r->trace.stamp[3]},
                    .ip2 = bits,
                };
                if (!vrw_grade_read(result, &read, p->state[g], p->origin, p->prime, 0))
                    return;
            }
        }
    }
}

void VRV_CODE accu_icache_vi_intervals(struct accu_result *result, unsigned argument)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    struct vrv_packet *const p = (void *)ACCU_SCRATCH(probe_packet);
    void *const code = ACCU_SCRATCH(redirect_runner);
    const bool four_line = argument == VRV_FOUR_LINE_PROFILE;
    const unsigned arms = four_line ? VRV_FOUR_ARMS : VRV_ARMS;
    const unsigned lines = four_line ? VRV_FOUR_LINES : VRV_LINES;
    memset(p, 0, sizeof *p);
    p->magic = 0x56525731; /* VRW1 */
    p->version = four_line ? 5 : 4;
    p->scan = PhysicalAddr(ACCU_SCRATCH(timed_scanout));
    p->prime = PhysicalAddr(ACCU_SCRATCH(idr_a));
    p->code = (uintptr_t)code;
    if (!vrw_prepare(p->scan, &p->origin, vrw_image, VRW_BYTES) || !icl_select_vertical(EMPTY_V)) {
        p->flags = BAD_DEVICE;
        goto done;
    }

    for (unsigned g = 0; g < VRV_GROUPS; ++g) {
        const unsigned order = g % VRV_PATHS;
        const enum vrv_path path = g < VRV_PATHS ? order : VRV_PATHS - 1 - order;
        const uint32_t *const image = path == VRV_REGISTER ? vrw_register_image : vrw_image;
        struct devices *const state = p->state[g];
        accu_install_code(code, image, VRW_BYTES);
        snapshot(state);
        if (!vrw_state(state[0], p->scan, 320, EMPTY_V)) {
            p->flags = BAD_DEVICE;
            goto done;
        }
        for (unsigned arm = 0; arm < arms; ++arm) {
            const unsigned start = vrv_starts[arm % sizeof vrv_starts];
            for (unsigned i = 0; i < lines; ++i) {
                struct vrv_row *const row = &p->rows[p->count++];
                const unsigned offset = four_line ? 4 * i : vrv_offsets[i];
                p->flags = vrv_sample(row, start + offset, path);
                if (p->flags)
                    goto done;
                if (i) {
                    const unsigned gap = row->n - row[-1].n;
                    const unsigned ticks = row->trace.stamp[0] - row[-1].trace.stamp[0];
                    if (!ticks || ticks >= 4096 * gap) {
                        p->flags = BAD_PHASE;
                        goto done;
                    }
                }
            }
        }
        snapshot(state + 1);
        if (!vrw_state(state[1], p->scan, 320, EMPTY_V) ||
            ((state[0].refresh ^ state[1].refresh) & ~ICL_RI_BANK)) {
            p->flags = BAD_DEVICE;
            goto done;
        }
        if (!code_intact(code, image, VRW_BYTES)) {
            p->flags = BAD_CODE;
            goto done;
        }
    }
done:
    vrv_grade(result, p, arms * lines);
    const size_t bytes = offsetof(struct vrv_packet, rows) + p->count * sizeof(struct vrv_row);
    data_cache_hit_writeback(p, bytes);
    accu_probe_capture(ACCU_ICACHE_CLOSED_LINE, p, bytes);
}

#undef VRV_CODE
#undef VRV_DATA
