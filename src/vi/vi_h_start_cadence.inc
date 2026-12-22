/* The same field history drives both CPU schedules. The legacy 64-load
   body remains an independent control at its original installed PC. */
#define CADENCE_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.5.vi_h_start_cadence")))

enum {
    CADENCE_MAGIC = 0x56474331, /* VGC1 */
    CADENCE_MODES = 3, CADENCE_BODIES = H_CADENCE_PACED + PREFIX_LINES - 1,
    CADENCE_ARMS = CADENCE_MODES * CADENCE_BODIES,
    CADENCE_ROWS = CADENCE_ARMS * EDGE_VISITS,
    CADENCE_BAD_CUT = 0x80, CADENCE_BAD_MATCH = 0x100, CADENCE_BAD_TIMING = 0x200,
};

struct cadence_marks {
    uint32_t body, mark, cuts[PREFIX_LINES][2], saved[4];
};
struct cadence_trial {
    struct field_trial field;
    struct cadence_marks marks;
};
struct cadence_header {
    struct header edge;
    uint32_t paced_pc, dependent_pc;
};
#define cadence_live (*(struct cadence_marks *)ACCU_SCRATCH(h_start_clear_plan))

extern const uint32_t accu_h_cadence_code[], accu_h_cadence_code_end[];
extern const uint32_t accu_h_cadence_legacy[], accu_h_cadence_return[], accu_h_start_edge_sample[];
extern const uint32_t accu_h_cadence_plan_warm[], accu_h_cadence_plan_warmed[];
extern const uint32_t accu_h_cadence_insert[], accu_h_cadence_second_lw[];
extern const uint32_t accu_h_cadence_dependent_lw[], accu_h_cadence_paced_first[];

_Static_assert(sizeof(struct cadence_marks) == H_CADENCE_BYTES &&
               offsetof(struct cadence_marks, body) == H_CADENCE_BODY &&
               offsetof(struct cadence_marks, mark) == H_CADENCE_MARK &&
               offsetof(struct cadence_marks, cuts) == H_CADENCE_CUTS &&
               offsetof(struct cadence_marks, saved) == H_CADENCE_SAVED &&
               H_CADENCE_BYTES <= ACCU_h_start_clear_plan_BYTES &&
               sizeof(struct cadence_trial) == 480 &&
               sizeof(struct cadence_header) == 104 &&
               sizeof(struct cadence_header) + CADENCE_ROWS * sizeof(struct cadence_trial) <= ACCU_probe_packet_BYTES,
               "VI load cadence packet and scratch layout");

CADENCE_CODE static bool install_cadence(unsigned body)
{
    const size_t bytes = 4 * (accu_h_cadence_code_end - accu_h_cadence_code);
    if (bytes > ACCU_h_start_cadence_code_BYTES)
        return false;
    uint32_t image[ACCU_h_start_cadence_code_BYTES / 4];
    memcpy(image, accu_h_cadence_code, bytes);
    const uintptr_t main_code = (uintptr_t)ACCU_SCRATCH(h_start_edge_code);
    image[accu_h_cadence_legacy - accu_h_cadence_code] =
        jump(main_code + 4 * (accu_h_start_edge_tap - accu_h_start_edge_code));
    image[accu_h_cadence_return - accu_h_cadence_code] =
        jump(main_code + 4 * (accu_h_start_edge_sample - accu_h_start_edge_code));
    image[accu_h_cadence_plan_warmed - accu_h_cadence_code] =
        jump((uintptr_t)ACCU_SCRATCH(h_start_fields_code) +
             4 * (accu_h_start_fields_prepared - accu_h_start_fields_code));
    if (body > H_CADENCE_PACED) {
        const size_t slot = accu_h_cadence_second_lw - accu_h_cadence_code + body - H_CADENCE_PACED;
        const size_t slack = accu_h_cadence_insert - accu_h_cadence_code;
        memmove(&image[slot + 1], &image[slot], (slack - slot) * sizeof image[0]);
        image[slot] = 0x400b4800; /* MFC0 t3, Count, after this visit's prefix. */
    }
    accu_install_code(ACCU_SCRATCH(h_start_cadence_code), image, bytes);
    return true;
}

CADENCE_CODE static bool cadence_cuts_ok(const struct cadence_trial *r)
{
    const struct sample *s = &r->field.trial.s;
    const struct cadence_marks *m = &r->marks;
    if (m->body > H_CADENCE_PACED)
        return m->mark - s->first <= s->eighth - s->first && m->mark != s->first && m->mark != s->eighth;
    if (m->body != H_CADENCE_PACED)
        return !m->mark;

    if (m->cuts[0][0] != s->start || m->cuts[0][1] != s->first ||
        m->cuts[PREFIX_LINES - 1][1] != s->eighth)
        return false;
    for (unsigned i = 0; i < PREFIX_LINES; ++i) {
        const uint32_t planned = s->next.hi + s->probe_age + i * H_CADENCE_PERIOD;
        const uint32_t elapsed = m->cuts[i][1] - m->cuts[i][0];
        if (m->cuts[i][0] - planned > 64 || !elapsed || elapsed > 128 ||
            (i && m->cuts[i][0] - m->cuts[i-1][1] > 128))
            return false;
    }
    return true;
}

CADENCE_CODE static bool cadence_intersects(uint32_t a, const struct beam_edge *edge_a,
                                             uint32_t b, const struct beam_edge *edge_b)
{
    return a - edge_a->hi <= b - edge_b->lo && b - edge_b->hi <= a - edge_a->lo;
}

CADENCE_CODE static unsigned cadence_grade(const struct cadence_trial *rows)
{
    unsigned flags = 0;
    for (unsigned visit = 0; visit < EDGE_VISITS; ++visit) {
        for (unsigned body = H_CADENCE_LONG; body <= H_CADENCE_PACED; ++body) {
            /* The second visit reverses the complete matrix. */
            const unsigned i = visit ? CADENCE_ROWS - 1 - body * CADENCE_MODES : body * CADENCE_MODES;
            const struct cadence_trial *const close = &rows[visit ? i - 1 : i + 1];
            const struct cadence_trial *const closed = &rows[visit ? i - 2 : i + 2];
            const struct sample *const a = &close->field.trial.s, *const b = &closed->field.trial.s;
            if (!cadence_intersects(a->start, &a->next, b->start, &b->next) ||
                a->write_lo - a->launch.hi > b->write_hi - b->launch.lo ||
                b->write_lo - b->launch.hi > a->write_hi - a->launch.lo) {
                flags |= CADENCE_BAD_MATCH;
                continue;
            }
            const int32_t first = (a->first - a->start) - (b->first - b->start);
            if (!accu_timing_in_range(first, -2, 2))
                flags |= CADENCE_BAD_TIMING;
            if (body == H_CADENCE_PACED) {
                bool matched = true;
                int32_t delayed = 0, nearest = INT32_MAX;
                for (unsigned j = 1; j < PREFIX_LINES; ++j) {
                    const uint32_t *const x = close->marks.cuts[j], *const y = closed->marks.cuts[j];
                    const int32_t extra = (x[1] - x[0]) - (y[1] - y[0]);
                    matched &= cadence_intersects(x[0], &a->next, y[0], &b->next);
                    if ((int64_t)extra * extra < (int64_t)nearest * nearest)
                        nearest = extra;
                    delayed += extra;
                }
                /* An adjacent opening can distribute the delay differently
                   across slots. Grade the matched service sum and keep each
                   signed slot in the packet. */
                if (!matched)
                    flags |= CADENCE_BAD_MATCH;
                else if ((!accu_timing_in_range(nearest, -2, 2) || !accu_timing_at_least(delayed, 5)))
                    flags |= CADENCE_BAD_TIMING;
            } else {
                const int32_t extra = (a->end - a->start) - (b->end - b->start);
                if (!accu_timing_at_least(extra, (body == H_CADENCE_LONG ? 120 : 12)))
                    flags |= CADENCE_BAD_TIMING;
            }
        }
    }
    return flags;
}

CADENCE_CODE void accu_vi_h_start_cadence(struct accu_result *result)
{
    if (!accu_probe_claim_ai_video(result))
        return;
    struct cadence_header *const h = (void *)ACCU_SCRATCH(probe_packet);
    struct cadence_trial *const rows = (void *)(h + 1);
    const size_t bytes = sizeof *h + CADENCE_ROWS * sizeof *rows;
    memset(h, 0, bytes);
    struct header *const edge = &h->edge;
    edge->magic = CADENCE_MAGIC;
    edge->stride = sizeof *rows;
    edge->total = CADENCE_ROWS;
    edge->ring = PhysicalAddr(target);
    edge->origin = PhysicalAddr(framebuffer);
    edge->code = (uintptr_t)ACCU_SCRATCH(h_start_edge_code);
    edge->write_pc = edge->code + 4 * (accu_h_start_edge_write - accu_h_start_edge_code);
    edge->load_pc = edge->code + 4 * (accu_h_start_edge_load - accu_h_start_edge_code) + 4;
    const uintptr_t code = (uintptr_t)ACCU_SCRATCH(h_start_cadence_code);
    h->dependent_pc = code + 4 * (accu_h_cadence_dependent_lw - accu_h_cadence_code);
    h->paced_pc = code + 4 * (accu_h_cadence_paced_first - accu_h_cadence_code);
    const uintptr_t warm = code + 4 * (accu_h_cadence_plan_warm - accu_h_cadence_code);
    if (!install_observer(true, false, code, warm)) {
        edge->failed = EDGE_BAD_SETUP;
        goto done;
    }

    seed();
    disable_interrupts();
    if (!drain_empty_ai() || !configure_vi(edge->vi) || !wait_line(522)) {
        edge->failed = EDGE_BAD_SETUP;
    } else {
        vi[12] = X_ADVANCE;
        fence();
        edge->vi[12] = vi[12];
        for (unsigned i = 0; i < CADENCE_ROWS; ++i) {
            struct cadence_trial *const r = &rows[i];
            struct trial *const t = &r->field.trial;
            t->visit = i / CADENCE_ARMS;
            const unsigned key = t->visit ? CADENCE_ROWS - 1 - i : i;
            const unsigned body = key / CADENCE_MODES;
            t->mode = key % CADENCE_MODES;
            t->phase = EDGE_WRITES - 1; /* Late write in the preceding field. */
            r->field.history.fields = 1;
            const struct tap_plan tap = { .age = taps[EDGE_TAPS - 1].age,
                                          .kind = H_EDGE_FIELD | (body == H_CADENCE_LONG ? H_EDGE_LONG : 0) };
            if (!install_cadence(body)) {
                t->flags = EDGE_BAD_SETUP;
                edge->failed |= t->flags;
                break;
            }
            cadence_live = (struct cadence_marks){ .body = body };
            measure(t, lines[0], &r->field.history, NULL, &tap);
            r->marks = cadence_live;
            memset(r->marks.saved, 0, sizeof r->marks.saved);
            if (!t->flags && !cadence_cuts_ok(r))
                t->flags = CADENCE_BAD_CUT;
            edge->failed |= t->flags;
            ++edge->complete;
        }
    }
    if (!edge->failed)
        edge->failed = cadence_grade(rows);
    enable_interrupts();
done:
    data_cache_hit_writeback(h, bytes);
    accu_probe_capture(ACCU_DCACHE_ZERO_FIRST_STORE, h, bytes);
    accu_exact_scored(result, edge->failed, CADENCE_BAD_TIMING);
}
