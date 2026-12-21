#define ICL_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.103.icache_far_sweep")))
#define ICL_DATA __attribute__((section(".rodata.accu64.after_scopes.final.103.icache_far_sweep")))

enum {
    ICL_FAR = 1,
    ICL_SWEEP_FIRST = 2900, ICL_SWEEP_STEP = 6, ICL_SWEEP_COUNT = 14,
    ICL_SWEEP_ROWS = VISITS * ICL_MODES * (ICL_SWEEP_COUNT + 1) * PLACEMENTS,
};

_Static_assert((unsigned)ICL_SWEEP_ROWS <= ICL_ROWS, "Far sweep fits the ICL packet");

/* Console results for the separate late cut at lines 344 and 350. */
static const struct icl_band icl_sweep_late[ICL_MODES] ICL_DATA = {{43, 49}, {45, 49}};

/* The argument-zero setup stays in its qualified layout. Both
   profiles still install the same complete scratch runner image. */
static ICL_CODE unsigned icl_sweep_visit(struct icl_row *r, unsigned index, icl_run run,
                                         const struct icl_gate *gate)
{
    const unsigned byte = entry_bytes[gate->entry];
    /* Leave room to check and reinstall the helper images between
       phase groups before the next pair starts polling its anchor. */
    r->line = ICL_FIRST_LINE + ICL_LINE_STRIDE * index + ICL_PHASE_GAP * r->phase;
    r->a_pc = (uintptr_t)ACCU_SCRATCH(idr_a) + byte;
    r->b_pc = (uintptr_t)accu_scratch + b_offsets[r->placement][r->collide] + byte;
    struct icl_sample *const s = &r->sample;
    s->anchor = r->line - gate->lead;
    s->age = gate->age;
    r->ri_before = *(volatile uint32_t *)0xa4700010u;
    if (run(r->a_pc, r->b_pc, gate->pairs | 0x100, s))
        return BAD_PHASE;

    const struct cut *const c = &s->cut;
    unsigned failed = 0;
    if (c->previous != s->anchor - 2 || c->beam != s->anchor ||
        c->beam_hi - c->beam_lo > 128 ||
        s->gate_lo - c->beam_hi < s->age || s->gate_lo - c->beam_hi > s->age + 12 ||
        c->open - s->gate_hi > 16 || c->after_count - c->close > 128 || c->open == c->close ||
        (c->after != s->anchor && c->after != r->line))
        failed |= BAD_PHASE;
    if (!gate->lead) {
        r->edge = (struct icl_edge){c->previous, c->beam, c->beam_lo, c->beam_hi};
    } else if (c->after == s->anchor) {
        if (!icl_next_edge(r->line, &r->edge))
            r->edge = (struct icl_edge){0};
    }
    if (!icl_next_edge(r->line + 2, &r->next))
        failed |= BAD_PHASE;
    r->ri_after = *(volatile uint32_t *)0xa4700010u;
    if (!(r->ri_before & ICL_RI_ENABLE) || ((r->ri_before ^ r->ri_after) & ~ICL_RI_BANK))
        failed |= BAD_DEVICE;
    if (c->a != gate->pairs || c->b != gate->pairs)
        failed |= BAD_RETURN;
    const uint32_t a_tag = ((r->collide ? r->b_pc : r->a_pc) & 0x00fff000u) >> 4;
    const uint32_t b_tag = (r->b_pc & 0x00fff000u) >> 4;
    if ((s->tag_a & 0xffffff80u) != (a_tag | 0x80u) ||
        (s->tag_b & 0xffffff80u) != (b_tag | 0x80u))
        failed |= ICL_BAD_TAG;
    return failed;
}

static ICL_CODE void icl_sweep_score(struct accu_result *result, const struct icl_report *p)
{
    for (unsigned i = 0; i < p->count; ++i) {
        const struct icl_row *const r = &p->row[i];
        /* Resident pair is 14 CPU clocks including Count endpoints.
           See VR4300 User's Manual §§6.3.3 and 11.3.3. */
        if (!r->collide)
            accu_timing_check(result, icl_elapsed(r), 7, 7);
        else if (r->phase == ICL_SWEEP_COUNT) {
            const struct icl_band band = icl_sweep_late[r->mode];
            accu_timing_check(result, icl_elapsed(r) - 7, band.lo, band.hi);
        }
    }
}

void ICL_CODE accu_icache_far_sweep(struct accu_result *result, unsigned argument)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    accu_probe_save_video();
    accu_on_cleanup(accu_probe_restore_video);
    struct icl_report *const p = (void *)ACCU_SCRATCH(probe_packet);
    void *const code = ACCU_SCRATCH(idr_runner);
    void *const plane = ACCU_SCRATCH(timed_scanout);
    memset(p, 0, sizeof *p);
    p->magic = ICL_MAGIC;
    p->version = 2;
    p->stride = sizeof(struct icl_row);
    p->runner = (uintptr_t)code;
    p->open = p->runner + ((uintptr_t)icl_open - (uintptr_t)icl_runner);
    p->pair = p->runner + ((uintptr_t)icl_pair - (uintptr_t)icl_runner);
    p->close = p->runner + ((uintptr_t)icl_close - (uintptr_t)icl_runner);
    p->scan = PhysicalAddr(plane);
    p->tv = get_tv_type();
    p->modes = ICL_MODES;
    accu_install_code(code, icl_runner, IDR_RUNNER_BYTES);
    data_cache_hit_writeback_invalidate(plane, ACCU_timed_scanout_BYTES);
    volatile uint32_t *const pixels = UncachedAddr(plane);
    for (unsigned i = 0; i < ACCU_timed_scanout_BYTES / sizeof *pixels; ++i)
        pixels[i] = SCAN_WORD;
    __asm__ volatile("sync" ::: "memory");
    if (!video(false, p->scan)) {
        p->flags |= BAD_DEVICE;
        goto finish;
    }
    /* video() already crossed an empty field before stopping the beam.
       Resume that closed geometry without another field restart. */
    vi[0] = VISIBLE;
    __asm__ volatile("sync" ::: "memory");
    for (unsigned order = 0; order < VISITS; ++order)
        for (unsigned pass = 0; pass < ICL_MODES; ++pass) {
            const unsigned visit = order ^ (argument == 2);
            const unsigned mode = pass ^ visit;
            const uint32_t vertical = mode ? WINDOW_V : EMPTY_V;
            if (!icl_select_vertical(vertical)) {
                p->flags |= BAD_DEVICE;
                goto finish;
            }
            struct devices *const state = p->state[visit][mode];
            snapshot(&state[0]);
            if (!(state[0].refresh & ICL_RI_ENABLE)) {
                p->flags |= BAD_DEVICE;
                goto finish;
            }
            const uint32_t status = C0_STATUS();
            C0_WRITE_STATUS(status & ~1u);
            unsigned slot = 0;
            for (unsigned phase = 0; phase <= ICL_SWEEP_COUNT; ++phase) {
                const struct icl_gate sweep_gate = {ICL_SWEEP_FIRST + ICL_SWEEP_STEP * phase, 2, 1, 0};
                const struct icl_gate *const gate = phase == ICL_SWEEP_COUNT ? &icl_gates[ICL_LATE] : &sweep_gate;
                const unsigned entry = gate->entry;
                icl_helpers(entry, true, &p->flags);
                for (unsigned arm = 0; arm < PLACEMENTS; ++arm) {
                    struct icl_row *const r = &p->row[p->count++];
                    r->visit = visit;
                    r->mode = mode;
                    r->placement = ICL_FAR;
                    r->phase = phase;
                    r->collide = arm ^ visit;
                    r->flags = icl_sweep_visit(r, slot, (icl_run)code, gate);
                    if (slot && r->sample.cut.open - (r - 1)->next.hi > TICKS_FROM_MS(2))
                        r->flags |= BAD_PHASE;
                    ++slot;
                    p->flags |= r->flags;
                    if (r->flags && !r->sample.cut.beam) {
                        C0_WRITE_STATUS(status);
                        goto finish;
                    }
                }
                icl_helpers(entry, false, &p->flags);
            }
            C0_WRITE_STATUS(status);
            snapshot(&state[1]);
            for (unsigned i = 0; i < 2; ++i) {
                /* Reuse IDL1's quiet-client checks after verifying H is closed. */
                struct devices d = state[i];
                if (d.h_start != 0)
                    p->flags |= BAD_DEVICE;
                d.h_start = WINDOW_H;
                if (!device_window_ok(&d, true, p->scan, vertical))
                    p->flags |= BAD_DEVICE;
            }
            if ((state[0].refresh ^ state[1].refresh) & ~ICL_RI_BANK)
                p->flags |= BAD_DEVICE;
        }
    if (!code_intact(code, icl_runner, IDR_RUNNER_BYTES))
        p->flags |= BAD_CODE;
    for (unsigned i = 0; i < ACCU_timed_scanout_BYTES / sizeof *pixels; ++i)
        if (pixels[i] != SCAN_WORD) {
            p->flags |= BAD_CODE;
            break;
        }
finish:
    if (p->count != ICL_SWEEP_ROWS)
        p->flags |= BAD_PHASE;
    const size_t bytes = offsetof(struct icl_report, row) + p->count * sizeof(struct icl_row);
    data_cache_hit_writeback(p, bytes);
    accu_probe_capture(ACCU_ICACHE_CLOSED_LINE, p, bytes);
    accu_exact(result, p->flags, 0);
    if (!p->flags)
        icl_sweep_score(result, p);
}

#undef ICL_DATA
#undef ICL_CODE
