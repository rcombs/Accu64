/* Match the two-edge mixed seam to a translated single edge. The
   extra suffix makes the aperture at the cut distinguishable from
   a shift of the Count tap or return alone. */
enum {
    SLM_FORWARD = 0x160, SLM_REVERSE, SLM_SINGLE_FORWARD, SLM_SINGLE_REVERSE,
    SLM_ALT_FORWARD, SLM_ALT_REVERSE,
    SLM_STEP_COUNT = 5, SLM_ARM_COUNT = SLT_FORMS - 1,
    SLM_SWEEP = 2 * SLM_ARM_COUNT * 3 * SLM_STEP_COUNT,
    SLM_SUFFIX = 2 * SLM_ARM_COUNT * 3 * 2,
    SLM_CONTROLS = 2 * SLM_ARM_COUNT,
    SLM_QUIET = 2 * SLM_ARM_COUNT,
    SLM_ROWS = SLM_SWEEP + SLM_SUFFIX + SLM_CONTROLS + SLM_QUIET,
};
_Static_assert((int)SLM_ROWS <= (int)SLT_ROWS &&
               8 + 8 * SLT_PAIR_STRIDE + 17 + SLT_SUFFIX_WORDS + 10 <= SLT_IMAGE_WORDS,
               "Mixed return matrix and extended subject image fit SLT1 scratch");

static unsigned slm_coordinates(struct slt_row *r, unsigned cell, const struct spa_clock *g, unsigned profile)
{
    struct slp_row *const v = &r->visit;
    const bool alternate = profile >= SLM_ALT_FORWARD;
    const bool single = profile == SLM_SINGLE_FORWARD || profile == SLM_SINGLE_REVERSE;
    const unsigned subject = alternate ? 6 : 8;
    static const unsigned stock_ages[] = {3911, 3917, 3919, 3921, 3926};
    static const unsigned suffix_slots[] = {14, 15, 17};
    unsigned half_age = alternate ? 4344 : 3919;
    const bool subject_edge = single && cell < SLM_SWEEP + SLM_SUFFIX;
    v->run.phase = 5;
    v->run.automatic = true;
    v->trips = alternate ? 18 : 2 * SLT_PAIRS;
    v->edges = single ? 1 : 2;
    r->pair = single ? 2 : subject;
    r->arm = SLP_INDEPENDENT + cell % SLM_ARM_COUNT;
    if (cell < SLM_SWEEP) {
        cell /= SLM_ARM_COUNT;
        v->parity = cell & 1;
        r->slot = suffix_slots[cell / 2 % 3];
        half_age = stock_ages[cell / 6] + (alternate ? 424 : 0);
    } else if ((cell -= SLM_SWEEP) < SLM_SUFFIX) {
        cell /= SLM_ARM_COUNT;
        v->parity = cell & 1;
        r->slot = suffix_slots[cell / 2 % 3];
        r->shape = cell / 6 ? SLT_TAPPED : SLT_SUFFIX;
    } else if ((cell -= SLM_SUFFIX) < SLM_CONTROLS) {
        v->parity = cell / SLM_ARM_COUNT;
        r->slot = 17;
        if (single) {
            /* The actual first edge of the two-edge cohort, ending
               quietly before the subject pair of that cohort. */
            half_age = stock_ages[r->arm - SLP_INDEPENDENT];
        } else {
            v->run.automatic = false;
        }
    } else {
        v->edges = 0;
        r->pair = 0;
        r->slot = 17;
        r->shape = cell < SLM_CONTROLS + SLM_ARM_COUNT ? SLT_SUFFIX : SLT_TAPPED;
        half_age = 3540;
    }

    if (subject_edge)
        half_age += 4 * g->period - 2 * slp_pair_clocks(SLP_DEPENDENT) * (subject - r->pair);
    v->age = half_age / 2;
    v->cut = r->pair * SLT_PAIR_WORDS + r->slot;
    v->form = r->arm == SLP_INDEPENDENT ? SLP_INDEPENDENT : SLP_DEPENDENT;
    return half_age;
}

#include "ifetch_sp_mixed_return_timing.h"

static void slm_capture(struct accu_result *result)
{
    struct slt_packet *const p = &SLT_PACKET;
    if (!p->restored || p->complete != p->expected)
        p->header.flags |= SCR_BAD_RESTORE;
    spa_finish(&p->header, result);
    if (!p->header.flags && result->kind != ACCU_FAULT) {
        for (unsigned i = 0; i < p->complete; ++i) {
            struct slt_row *const r = &p->rows[i];
            r->quiet = slt_quiet(r);
            r->visit.expected = slm_expected(r, &p->clock);
            slm_grade(result, r);
        }
    }
    accu_probe_capture(PROBE_ID, p, offsetof(struct slt_packet, rows) + p->complete * sizeof p->rows[0]);
}

static void slm_run(struct accu_result *result, unsigned profile)
{
    if (!spa_selected(profile)) {
        accu_skip(result, ACCU_SKIP_BOOT_FIXTURE);
        return;
    }
    struct slt_packet *const p = &SLT_PACKET;
    accu_probe_clear_buffers(p, sizeof *p);
    p->header = (struct spa_header){.magic = SLT_MAGIC, .version = 2, .profile = profile};
    p->expected = SLM_ROWS;
    p->stride = sizeof p->rows[0];
    if (!spa_prepare(result, &p->header, slm_capture))
        return;
    accu_on_cleanup(slt_restore);
    for (unsigned i = 0; i < SLT_IMAGE_WORDS + 2; ++i)
        p->original_image[i] = slp_imem[i];
    for (unsigned i = 0; i < SLP_DATA_WORDS; ++i)
        p->original_data[i] = slp_dmem[i];
    p->saved = true;

    struct spa_clock *const g = &p->clock;
    struct refresh_vi_horizontal saved;
    if (!spa_train_waveform(g, &SLT_FIT, &saved,
                            profile >= SLM_ALT_FORWARD ? SLT_ALT_TOTAL : REFRESH_NTSC_TOTAL)) {
        p->header.flags |= g->flags;
        refresh_vi_restore_horizontal(&saved);
        return;
    }

    const int64_t rate = spa_rate(g);
    for (unsigned i = 0; i < p->expected; ++i) {
        const unsigned cell = profile & 1 ? p->expected - 1 - i : i;
        struct slt_row *const r = &p->rows[p->complete++];
        struct slp_row *const v = &r->visit;
        uint32_t image[SLT_IMAGE_WORDS] = {0};
        struct local_bound clock;
        const unsigned half_age = slm_coordinates(r, cell, g, profile);
        slt_stage(r, image);
        if (slp_visit_begin_half(v, g, &SLT_FIT, &clock, cell, rate, true, half_age)) {
            r->started = v->run.s.edge[0];
            r->checksum = v->run.s.edge[1];
            slt_verify(r, image);
            slp_visit_end(v, g, &clock, cell, rate, r->slot);
        }
        p->header.flags |= v->run.flags;
    }
    refresh_vi_restore_horizontal(&saved);
}
