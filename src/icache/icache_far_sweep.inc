#define ICL_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.103.icache_far_sweep")))
#define ICL_DATA __attribute__((section(".rodata.accu64.after_scopes.final.103.icache_far_sweep")))

enum {
    ICL_FAR = 1,
    ICL_SWEEP_FIRST = 2900, ICL_SWEEP_STEP = 6, ICL_SWEEP_COUNT = 14,
    ICL_SWEEP_ROWS = VISITS * ICL_MODES * (ICL_SWEEP_COUNT + 1) * PLACEMENTS,
    ICL_NEAR_FIRST = 2512, ICL_NEAR_STEP = 8, ICL_NEAR_AGES = 7,
    ICL_NEAR_PREFIX_7 = ICL_NEAR_AGES, ICL_NEAR_PREFIX_8, ICL_NEAR_LATE, ICL_NEAR_GATES,
    ICL_NEAR_PHASES = 6, ICL_NEAR_CELLS = ICL_NEAR_PHASES * ICL_NEAR_GATES,
    ICL_NEAR_ROWS = VISITS * ICL_MODES * ICL_NEAR_CELLS * PLACEMENTS,
    ICL_SINGLE_LATE = 6, ICL_SINGLE_CELLS,
    /* Settled A-only excess over the resident 7-Count pair. */
    ICL_SINGLE_DELAY = 25,
};

enum icl_single_arm {
    ICL_HOT_HOT, ICL_COLD_HOT, ICL_HOT_COLD, ICL_COLD_COLD,
    ICL_ALIAS_HOT_A, ICL_ALIAS_HOT_B,
    ICL_DELAYED_HOT_COLD, ICL_DELAYED_ALIAS_HOT_A, ICL_SINGLE_ARMS
};

enum { ICL_SINGLE_ROWS = VISITS * ICL_MODES * ICL_SINGLE_CELLS * ICL_SINGLE_ARMS };

_Static_assert((unsigned)ICL_SWEEP_ROWS <= ICL_ROWS, "Far sweep fits the ICL packet");
_Static_assert(IC_INDEX(idr_runner) + ICL_NEAR_RUNNER_BYTES <= IC_INDEX(idr_a),
               "The entire phase gate is disjoint from both helper indices");
_Static_assert(IC_INDEX(idr_runner) + ICL_SINGLE_RUNNER_BYTES <= IC_INDEX(idr_a),
               "All priming, polling and timed lines are disjoint from both helpers");
_Static_assert(offsetof(struct icl_row, edge) == offsetof(struct icl_row, sample) + ICL_PRE_OPEN,
               "The phase runner returns its two stamps in the unused edge words");
_Static_assert(offsetof(struct icl_row, edge.lo) == offsetof(struct icl_row, sample) + ICL_PRE_TAG_A &&
               offsetof(struct icl_row, edge.hi) == offsetof(struct icl_row, sample) + ICL_PRE_TAG_B,
               "The single-miss runner uses the remaining edge words for initial tags");

struct icl_phase_stamp {
    uint32_t pre_open, post_close;
};

struct icl_near_tail {
    uint32_t origin;
    struct icl_phase_stamp stamp[ICL_NEAR_ROWS];
};

struct icl_single_stamp {
    struct icl_phase_stamp phase;
    uint32_t tag_a, tag_b, arm;
};

struct icl_single_tail {
    uint32_t origin;
    struct icl_single_stamp stamp[ICL_SINGLE_ROWS];
};

_Static_assert(sizeof(struct icl_report) + ICL_NEAR_ROWS * sizeof(struct icl_row) +
               sizeof(struct icl_near_tail) <= ACCU_probe_packet_BYTES, "Near sweep fits the ICL packet");
_Static_assert(sizeof(struct icl_report) + ICL_SINGLE_ROWS * sizeof(struct icl_row) +
               sizeof(struct icl_single_tail) <= ACCU_probe_packet_BYTES, "Single-miss sweep fits the ICL packet");

extern const uint32_t icl_near_runner[], icl_near_open[], icl_near_pair[], icl_near_close[];
extern const uint32_t icl_single_runner[], icl_single_open[], icl_single_pair[], icl_single_close[];

static const unsigned icl_single_prime[ICL_SINGLE_ARMS] ICL_DATA = {
    [ICL_COLD_HOT] = ICL_DROP_A, [ICL_HOT_COLD] = ICL_DROP_B,
    [ICL_COLD_COLD] = ICL_DROP_A | ICL_DROP_B, [ICL_ALIAS_HOT_A] = ICL_PRIME_ALIAS_A,
    [ICL_DELAYED_HOT_COLD] = ICL_DROP_B, [ICL_DELAYED_ALIAS_HOT_A] = ICL_PRIME_ALIAS_A,
};

static const unsigned icl_single_misses[ICL_SINGLE_ARMS] ICL_DATA = {
    0, 1, 1, 2, 1, 2, 1, 1,
};

static ICL_CODE unsigned icl_near_pairs(unsigned gate)
{
    switch (gate) {
        case ICL_NEAR_PREFIX_7: return 7;
        case ICL_NEAR_PREFIX_8: return 8;
        default: return 16;
    }
}

/* Console results for the separate late cut at lines 344 and 350. */
static const struct icl_band icl_sweep_late[ICL_MODES] ICL_DATA = {{43, 49}, {45, 49}};

static inline uint32_t icl_valid_tag(uint32_t pc)
{
    return ((pc & 0x00fff000u) >> 4) | 0x80u;
}

static ICL_CODE bool icl_single_tags_ok(const struct icl_row *r, const struct icl_single_stamp *single)
{
    const uint32_t a = single->tag_a & 0xffffff80u, b = single->tag_b & 0xffffff80u;
    if (r->collide)
        return a == b && a == icl_valid_tag(single->arm == ICL_ALIAS_HOT_B ? r->b_pc : r->a_pc);
    const unsigned cold = icl_single_prime[single->arm];
    return ((cold & ICL_DROP_A) ? !(a & 0x80u) : a == icl_valid_tag(r->a_pc)) &&
           ((cold & ICL_DROP_B) ? !(b & 0x80u) : b == icl_valid_tag(r->b_pc));
}

/* The argument-zero setup stays in its qualified layout. Both scope
   runners put the pair loop at the same scratch PCs. */
static ICL_CODE unsigned icl_sweep_visit(struct icl_row *r, unsigned index, icl_run run,
                                        const struct icl_gate *gate, uint32_t origin,
                                        struct icl_phase_stamp *stamp, struct icl_single_stamp *single)
{
    const unsigned byte = entry_bytes[gate->entry];
    /* Leave room to check and reinstall the helper images between
       phase groups before the next pair starts polling its anchor. */
    if (single) {
        /* Give each arm its own field at the old colliding arm's line. */
        const unsigned phase = r->phase == ICL_SINGLE_LATE ? ICL_SWEEP_COUNT : r->phase + 1;
        r->line = ICL_FIRST_LINE + ICL_LINE_STRIDE * (2 * phase + (1 ^ r->visit)) + ICL_PHASE_GAP * phase;
    } else
        r->line = ICL_FIRST_LINE + (stamp ? ICL_PHASE_GAP * (r->phase % ICL_NEAR_GATES)
                                          : ICL_LINE_STRIDE * index + ICL_PHASE_GAP * r->phase);
    r->a_pc = (uintptr_t)ACCU_SCRATCH(idr_a) + byte;
    r->b_pc = (uintptr_t)accu_scratch + b_offsets[r->placement][r->collide] + byte;
    struct icl_sample *const s = &r->sample;
    s->anchor = r->line - gate->lead;
    s->age = gate->age + (single && single->arm >= ICL_DELAYED_HOT_COLD ? ICL_SINGLE_DELAY : 0);
    if (stamp || single) {
        /* Equal scanline for both members, independent field per arm.
           Take RI at the same prepare line before warming the runner. */
        if (!icl_wait_line(522) || !icl_wait_line(r->line - 4))
            return BAD_PHASE;
        if (stamp) {
            s->tag_a = r->phase / ICL_NEAR_GATES;
            s->tag_b = origin;
        }
    }
    const unsigned prime = single ? icl_single_prime[single->arm] : 0;
    r->ri_before = *(volatile uint32_t *)0xa4700010u;
    if (run(r->a_pc, r->b_pc, gate->pairs | 0x100 | prime, s))
        return BAD_PHASE;

    const struct cut *const c = &s->cut;
    unsigned failed = 0;
    struct icl_phase_stamp *const measured = single ? &single->phase : stamp;
    if (measured) {
        if (single) {
            single->tag_a = r->edge.lo;
            single->tag_b = r->edge.hi;
        }
        *measured = (struct icl_phase_stamp){r->edge.previous, r->edge.line};
        r->edge = (struct icl_edge){0};
        const uint32_t before = c->open - measured->pre_open;
        const uint32_t after = measured->post_close - c->close;
        if (before < 1 || before > 2 || after < 1 || after > 2 ||
            (stamp && 2 * ((c->open - origin) % 3) + 2 - before != r->phase / ICL_NEAR_GATES))
            failed |= BAD_PHASE;
    }
    const uint32_t coarse = s->age - (stamp ? ICL_NEAR_GATE_LEAD : 0);
    if (c->previous != s->anchor - 2 || c->beam != s->anchor ||
        c->beam_hi - c->beam_lo > 128 ||
        s->gate_lo - c->beam_hi < coarse || s->gate_lo - c->beam_hi > coarse + 12 ||
        c->open - s->gate_hi > (stamp ? 64u : 16u) || c->after_count - c->close > 128 ||
        c->open == c->close ||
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
    if (stamp) {
        const unsigned age = r->phase % ICL_NEAR_GATES;
        /* The long collision visits cross. The resident and late
           controls stay in their launch lines. Retain the shorter
           collision endpoints as independent observations. */
        if (age == ICL_NEAR_LATE || age < ICL_NEAR_AGES || !r->collide) {
            const uint32_t expected = r->collide ? r->line : s->anchor;
            if (c->after != expected)
                failed |= BAD_PHASE;
        }
    }
    r->ri_after = *(volatile uint32_t *)0xa4700010u;
    if (!(r->ri_before & ICL_RI_ENABLE) || ((r->ri_before ^ r->ri_after) & ~ICL_RI_BANK))
        failed |= BAD_DEVICE;
    if (c->a != gate->pairs || c->b != gate->pairs)
        failed |= BAD_RETURN;
    if ((s->tag_a & 0xffffff80u) != icl_valid_tag(r->collide ? r->b_pc : r->a_pc) ||
        (s->tag_b & 0xffffff80u) != icl_valid_tag(r->b_pc) ||
        (single && !icl_single_tags_ok(r, single)))
        failed |= ICL_BAD_TAG;
    return failed;
}

static ICL_CODE void icl_sweep_score(struct accu_result *result, const struct icl_report *p,
                                    const struct icl_near_tail *near,
                                    const struct icl_single_tail *single)
{
    for (unsigned i = 0; i < p->count; ++i) {
        const struct icl_row *const r = &p->row[i];
        /* Resident pair is 14 CPU clocks including Count endpoints.
           See VR4300 User's Manual §§6.3.3 and 11.3.3. */
        if (near) {
            const struct icl_phase_stamp *const s = &near->stamp[i];
            const unsigned gate = r->phase % ICL_NEAR_GATES;
            /* VR4300 User's Manual §§6.3.3 and 11.3.3. */
            const unsigned resident_cycles = 11 * icl_near_pairs(gate) + 3;
            const uint32_t half_before = 2 - (r->sample.cut.open - s->pre_open);
            const uint32_t half_after = s->post_close - r->sample.cut.close - 1;
            const uint32_t cycles = 2 * icl_elapsed(r) + half_after - half_before;
            if (!r->collide)
                accu_timing_check(result, cycles, resident_cycles, resident_cycles);
            else if (gate == ICL_NEAR_LATE) {
                const struct icl_band band = icl_late[0][1];
                accu_timing_check(result, icl_elapsed(r) - ((resident_cycles + half_before) / 2),
                                  band.lo, band.hi);
            }
        } else if (single) {
            const unsigned misses = icl_single_misses[single->stamp[i].arm];
            const struct icl_phase_stamp *const s = &single->stamp[i].phase;
            const unsigned half_before = 2 - (r->sample.cut.open - s->pre_open);
            const unsigned half_after = s->post_close - r->sample.cut.close - 1;
            const unsigned cycles = 2 * icl_elapsed(r) + half_after - half_before;
            /* 14 resident CPU clocks and at least 14 more per serialized
               miss before external service (VR4300 UM §§6.3.3, 11.3.3). */
            if (!misses)
                accu_timing_check(result, cycles, 14, 14);
            else if (r->phase == ICL_SINGLE_LATE)
                accu_timing_check(result, icl_elapsed(r), misses == 1 ? 31 : 50,
                                  misses == 1 ? 35 : 61);
            else
                accu_timing_check(result, cycles, 14 + 14 * misses, INT32_MAX);
        } else if (!r->collide)
            accu_timing_check(result, icl_elapsed(r), 7, 7);
        else if (r->phase == ICL_SWEEP_COUNT) {
            const struct icl_band band = icl_sweep_late[r->mode];
            accu_timing_check(result, icl_elapsed(r) - 7, band.lo, band.hi);
        }
    }
}

/* The near sweep keeps the settled video and helper setup of the far
   sweep. It visits six Count residues relative to a DPC response. */
void ICL_CODE accu_icache_line_sweep(struct accu_result *result, unsigned argument)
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
    const bool guarded = argument == 3 || argument == 4;
    const bool split = argument >= 5;
    const bool reverse = (argument & 1) == 0;
    const unsigned rows = split ? ICL_SINGLE_ROWS : guarded ? ICL_NEAR_ROWS : ICL_SWEEP_ROWS;
    struct icl_near_tail *const near = guarded ? (void *)&p->row[rows] : NULL;
    struct icl_single_tail *const single = split ? (void *)&p->row[rows] : NULL;
    const size_t tail_size = split ? sizeof *single : guarded ? sizeof *near : 0;
    const unsigned bytes_to_clear = sizeof *p + rows * sizeof(struct icl_row) + tail_size;
    const uint32_t *const image = split ? icl_single_runner : guarded ? icl_near_runner : icl_runner;
    const unsigned image_bytes = split ? ICL_SINGLE_RUNNER_BYTES : guarded ? ICL_NEAR_RUNNER_BYTES : IDR_RUNNER_BYTES;
    memset(p, 0, bytes_to_clear);
    p->magic = ICL_MAGIC;
    p->version = split ? 4 : guarded ? 3 : 2;
    p->stride = sizeof(struct icl_row);
    p->runner = (uintptr_t)code;
    p->open = p->runner + ((uintptr_t)(split ? icl_single_open : guarded ? icl_near_open : icl_open) - (uintptr_t)image);
    p->pair = p->runner + ((uintptr_t)(split ? icl_single_pair : guarded ? icl_near_pair : icl_pair) - (uintptr_t)image);
    p->close = p->runner + ((uintptr_t)(split ? icl_single_close : guarded ? icl_near_close : icl_close) - (uintptr_t)image);
    p->scan = PhysicalAddr(plane);
    p->tv = get_tv_type();
    p->modes = ICL_MODES;
    /* ERA1 uses scratch that overlaps the future scanout plane. Take
       the standard DPC reference with VI stopped, before seeding it. */
    uint32_t *const origin = split ? &single->origin : guarded ? &near->origin : NULL;
    if (origin) {
        if (!video(false, p->scan)) {
            p->flags |= BAD_DEVICE;
            goto finish;
        }
        if (!accu_rdp_entry_phase(origin)) {
            p->flags |= BAD_PHASE;
            goto finish;
        }
    }
    accu_install_code(code, image, image_bytes);
    data_cache_hit_writeback_invalidate(plane, ACCU_timed_scanout_BYTES);
    volatile uint32_t *const pixels = UncachedAddr(plane);
    for (unsigned i = 0; i < ACCU_timed_scanout_BYTES / sizeof *pixels; ++i)
        pixels[i] = SCAN_WORD;
    __asm__ volatile("sync" ::: "memory");
    if (!origin && !video(false, p->scan)) {
        p->flags |= BAD_DEVICE;
        goto finish;
    }
    /* video() already crossed an empty field before stopping the beam.
       Resume that closed geometry without another field restart. */
    vi[0] = VISIBLE;
    __asm__ volatile("sync" ::: "memory");
    for (unsigned order = 0; order < VISITS; ++order)
        for (unsigned pass = 0; pass < ICL_MODES; ++pass) {
            const unsigned visit = order ^ reverse;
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
            const unsigned cells = split ? ICL_SINGLE_CELLS : guarded ? ICL_NEAR_CELLS : ICL_SWEEP_COUNT + 1;
            const unsigned arms = split ? ICL_SINGLE_ARMS : PLACEMENTS;
            for (unsigned phase = 0; phase < cells; ++phase) {
                const unsigned age = guarded ? phase % ICL_NEAR_GATES : phase;
                const bool prefix = guarded && (age == ICL_NEAR_PREFIX_7 || age == ICL_NEAR_PREFIX_8);
                const unsigned programmed = guarded ? ICL_NEAR_FIRST + ICL_NEAR_STEP * age
                                                    : ICL_SWEEP_FIRST + ICL_SWEEP_STEP * (age + split);
                const struct icl_gate sweep_gate = {
                    prefix ? icl_gates[ICL_CROSS_TRAIN].age : programmed,
                    2, guarded ? icl_near_pairs(age) : 1, 0,
                };
                const struct icl_gate *gate = &sweep_gate;
                if (guarded && age == ICL_NEAR_LATE)
                    gate = &icl_gates[ICL_CLEAR_TRAIN];
                if (split ? age == ICL_SINGLE_LATE : !guarded && age == ICL_SWEEP_COUNT)
                    gate = &icl_gates[ICL_LATE];
                const unsigned entry = gate->entry;
                icl_helpers(entry, true, &p->flags);
                for (unsigned arm = 0; arm < arms; ++arm) {
                    const unsigned index = p->count++;
                    struct icl_row *const r = &p->row[index];
                    r->visit = visit;
                    r->mode = mode;
                    r->placement = guarded ? 0 : ICL_FAR;
                    r->phase = phase;
                    struct icl_single_stamp *const cut = split ? &single->stamp[index] : NULL;
                    if (cut) {
                        cut->arm = visit ? arms - 1 - arm : arm;
                        r->collide = cut->arm == ICL_ALIAS_HOT_A || cut->arm == ICL_ALIAS_HOT_B ||
                                     cut->arm == ICL_DELAYED_ALIAS_HOT_A;
                    } else
                        r->collide = arm ^ visit;
                    r->flags = icl_sweep_visit(r, slot, (icl_run)code, gate,
                                              origin ? *origin : 0, near ? &near->stamp[index] : NULL, cut);
                    if (!origin && slot && r->sample.cut.open - (r - 1)->next.hi > TICKS_FROM_MS(2))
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
    if (!code_intact(code, image, image_bytes))
        p->flags |= BAD_CODE;
    for (unsigned i = 0; i < ACCU_timed_scanout_BYTES / sizeof *pixels; ++i)
        if (pixels[i] != SCAN_WORD) {
            p->flags |= BAD_CODE;
            break;
        }
finish:
    if (p->count != rows)
        p->flags |= BAD_PHASE;
    size_t bytes = offsetof(struct icl_report, row) + p->count * sizeof(struct icl_row);
    if (origin) {
        const size_t tail_bytes = sizeof *origin + p->count * (split ? sizeof *single->stamp : sizeof *near->stamp);
        if (p->count != rows)
            memmove(&p->row[p->count], origin, tail_bytes);
        bytes += tail_bytes;
    }
    data_cache_hit_writeback(p, bytes);
    accu_probe_capture(ACCU_ICACHE_CLOSED_LINE, p, bytes);
    accu_exact(result, p->flags, 0);
    if (!p->flags)
        icl_sweep_score(result, p, near, single);
}

#undef ICL_DATA
#undef ICL_CODE
