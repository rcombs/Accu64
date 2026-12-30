#include "si_target_supply_layout.h"

enum { SUL_FORWARD = 0x14, SUL_REVERSE, SUL_MAGIC = 0x53554c31 }; /* SUL1 */
enum { SUL_BAD_TAG = 64, SUL_BAD_TIMING = 128 };
enum { SUL_WARM, SUL_FIRST_COLD, SUL_SECOND_COLD, SUL_STATES };
enum { SUL_DELAY, SUL_BEFORE, SUL_ROUTES };
enum { SUL_LATE_SLOT = 114, SUL_REFILL_MIN = 32, SUL_REFILL_MAX = 128 };

static const uint8_t sul_slots[] = {86, 90, 94, 96, 98, 100, 102, 108, SUL_LATE_SLOT};
enum { SUL_ROWS = sizeof sul_slots / sizeof sul_slots[0] * SUL_STATES * SUL_ROUTES * RSC_ARMS };

struct sul_row {
    struct swe_row sample;
    uint32_t before[2], after[2], stamps[2], state;
};

struct sul_packet {
    uint32_t magic, version, parameter, origin, count, flags, elapsed;
    uint32_t sw_pc, tap_pc, starting_status, tag, saved[WORDS];
    struct sul_row rows[SUL_ROWS];
};

extern const uint32_t sul_caller[], sul_caller_end[], sul_cached_size[];
extern const uint32_t sul_worker[], sul_end[], sul_store[], sul_read[], sul_observer_base[];
extern const uint32_t sul_jump[], sul_after_jump[], sul_target_image[], sul_target_image_end[], sul_status[];

_Static_assert(SUL_LINE >= ACCU_SCRATCH_BASE + ACCU_semantic_code_OFFSET &&
               SUL_LINE + 64 <= ACCU_SCRATCH_BASE + ACCU_semantic_code_OFFSET + ACCU_semantic_code_BYTES &&
               (SUL_LINE & 0x3fff) + 64 <= (SLR_CACHED & 0x3fff) &&
               SLR_CALLER >= ACCU_SCRATCH_BASE + ACCU_probe_packet_OFFSET + sizeof(struct sul_packet) &&
               offsetof(struct sul_row, before) - offsetof(struct swe_row, t) == SUL_TAG_BEFORE &&
               offsetof(struct sul_row, after) - offsetof(struct swe_row, t) == SUL_TAG_AFTER &&
               offsetof(struct sul_row, stamps) - offsetof(struct swe_row, t) == SUL_TARGET_STAMPS &&
               offsetof(struct sul_row, state) - offsetof(struct swe_row, t) == SUL_STATE,
               "Disjoint target indices and SI supply record");

static void sul_install(unsigned route, const struct rsc_arm *arm, unsigned bytes)
{
    uint32_t image[0x400 / sizeof(uint32_t)];
    memcpy(image, sul_worker, bytes);
    if (route == SUL_BEFORE) {
        image[sul_jump - sul_worker] = 0;
        image[sul_after_jump - sul_worker] = *sul_jump;
    }
    if (!arm->post)
        image[sul_store - sul_worker] = arm->arm == SWE_STORE_CUT_ARM ? *swe_cut : 0;
    if (arm->arm == SWE_STATUS) {
        uint32_t *const base = image + (sul_observer_base - sul_worker);
        *base = (*base & 0xffff0000u) | 0xa480;
    }
    const bool sham = arm->arm == SWE_STORE_CUT_ARM || arm->arm == SWE_NO_READ;
    image[sul_read - sul_worker] = arm->arm == SWE_STATUS ? *sul_status : arm->arm == SWE_MI ? *swe_mi :
                                   sham ? *swe_sham : *swe_read;
    accu_install_code((void *)SLR_CACHED, image, bytes);
}

static unsigned sul_check_tags(const struct sul_row *row)
{
    const unsigned state_mask = 0xc0;
    const unsigned tag_mask = 0x0fffffc0;
    const unsigned valid = ((SUL_LINE & 0x1ffff000) >> 4) | 0x80;
    if (row->state >= SUL_STATES)
        return SUL_BAD_TAG;
    for (unsigned i = 0; i < 2; ++i) {
        const bool cold = row->state == i + 1;
        if ((row->after[i] & tag_mask) != valid)
            return SUL_BAD_TAG;
        if (cold ? (row->before[i] & state_mask) != 0 : (row->before[i] & tag_mask) != valid)
            return SUL_BAD_TAG;
    }
    return 0;
}

static unsigned sul_check_target(const struct sul_row *row, unsigned route, int half)
{
    const struct slr_trace *const t = &row->sample.t;
    const int first = 2 * (int32_t)(row->stamps[0] - t->offer);
    const int second = 2 * (int32_t)(row->stamps[1] - t->offer);
    if (row->state == SUL_WARM) {
        /* The warm instructions are adjacent, with one extra redirect
           slot when JR follows SW. Count advances every two clocks. */
        const int first_expected = 2 + 2 * route + 2 * half;
        const int second_expected = 4 + 2 * route;
        if (!accu_timing_in_range(first, first_expected, first_expected) ||
            !accu_timing_in_range(second, second_expected, second_expected))
            return SUL_BAD_TIMING;
    } else if (!accu_timing_in_range(first, SUL_REFILL_MIN, SUL_REFILL_MAX) ||
               !accu_timing_in_range(second, first, SUL_REFILL_MAX)) {
        return SUL_BAD_TIMING;
    }
    return 0;
}

static unsigned sul_check_opening(const struct sul_row *row, unsigned route, uint32_t origin)
{
    const struct swe_row *const r = &row->sample;
    const struct slr_trace *const t = &r->t;
    const int half = reference_phase(t, origin) & 1;
    const int prior = 2 * (int32_t)(t->idle - t->reference[0]);
    /* The independent gate can stay fixed through multiple whole
       periods of prior-read deferral. Preserve the realized class. */
    if (2 * (int32_t)(t->offer - t->reference[0]) != SWE_EPOCH + (int)r->slot + 2 ||
        prior < SWE_PRIOR_RETURN || (prior - SWE_PRIOR_RETURN) % SWE_PERIOD)
        return BAD_PHASE;

    return sul_check_target(row, route, half);
}

static unsigned sul_grade(const struct sul_row *row, const struct rsc_arm *arm,
                          unsigned route, uint32_t origin)
{
    const unsigned failed = sul_check_opening(row, route, origin);
    if (failed)
        return failed;
    const struct swe_row *const r = &row->sample;
    const struct slr_trace *const t = &r->t;
    const unsigned phase = reference_phase(t, origin);
    const int half = phase & 1;
    const int close = 2 * (int32_t)(t->reply_close - t->reference[0]) - half +
                      swe_half(t->reply_close, r->extra.close_middle, r->extra.close_last) - SWE_EPOCH;
    if (r->arm == SWE_STORE_CUT_ARM) {
        const int replacement = 2 * (int32_t)(r->extra.store_cut - t->offer);
        const bool cold_delay = route == SUL_DELAY && row->state != SUL_WARM;
        const int lo = cold_delay ? SUL_REFILL_MIN : 2;
        const int hi = cold_delay ? SUL_REFILL_MAX : 2;
        const int sham_close = r->cut + SWE_TAP_OFFSET + 2;
        return accu_timing_in_range(replacement, lo, hi) &&
               accu_timing_in_range(close, sham_close, sham_close) ? 0 : SUL_BAD_TIMING;
    }

    /* At the late guard the measured cold target brackets lie past
       the ambiguous part of the sweep. Score only the measured
       phase family and the actual cold bracket from this visit. */
    const int target = r->slot + 2 - half + 2 * (int32_t)(row->stamps[0] - t->offer);
    const bool late = arm->post && route == SUL_DELAY && row->state != SUL_WARM &&
                      r->slot == SUL_LATE_SLOT && (phase == 0 || phase == 2 || phase == 3) &&
                      target >= 161 && swe_settled_opening(r, origin);
    if (r->arm == SWE_REPLY || r->arm == SWE_NO_STORE) {
        const int floor = late ? 5568 : arm->post ? 5472 : 3744;
        return accu_timing_in_range(close, floor, SWE_EARLY + SWE_TAP_OFFSET + 10000) ? 0 : SUL_BAD_TIMING;
    }
    if (late && r->cut == SWE_INTERIOR) {
        if (r->arm == SWE_STATUS && !(t->value & IO_BUSY))
            return BAD_STATUS;
        if (r->arm == SWE_MI && (t->value & MI_SI))
            return BAD_IRQ;
    }
    return 0;
}

static void sul_sweep(struct accu_result *result, unsigned parameter)
{
    struct sul_packet *const p = (void *)ACCU_SCRATCH(probe_packet);
    *p = (struct sul_packet){.magic = SUL_MAGIC, .version = 1, .parameter = parameter};
    const unsigned imem_bytes = slp_offset(slp_worker_end);
    const unsigned bytes = 4 * (sul_end - sul_worker);
    const unsigned caller_bytes = 4 * (sul_caller_end - sul_caller);
    if (caller_bytes > (SUL_LINE & 0x3fff) || sul_target_image_end - sul_target_image != 16) {
        accu_exact(result, BAD_SETUP, 0);
        return;
    }
    if (!swe_prepare_fixture(result, &p->origin, &p->starting_status, p->saved, imem_bytes, bytes))
        return;
    swe_install_caller(sul_caller, sul_caller_end, sul_cached_size, bytes);
    accu_install_code((void *)SUL_LINE, sul_target_image, 64);
    p->sw_pc = SLR_CACHED + 4 * (sul_store - sul_worker);
    p->tap_pc = SLR_CACHED + 4 * (sul_read - sul_worker);
    p->tag = p->saved[1] ^ SI_POSTED_TAG;
    const uint32_t start = TICKS_READ();
    for (unsigned i = 0; i < SUL_ROWS; ++i) {
        const unsigned visit = parameter == SUL_REVERSE ? SUL_ROWS - 1 - i : i;
        const unsigned cell = visit / RSC_ARMS;
        const unsigned route = cell % SUL_ROUTES;
        const struct rsc_arm *const arm = &rsc_arms[visit % RSC_ARMS];
        struct sul_row *const row = &p->rows[p->count++];
        struct swe_row *const r = &row->sample;
        r->history = SWE_SETTLED;
        r->slot = sul_slots[cell / (SUL_ROUTES * SUL_STATES)];
        r->cut = arm->cut;
        r->arm = arm->arm;
        row->state = cell / SUL_ROUTES % SUL_STATES;
        sul_install(route, arm, bytes);
        r->flags = swe_sample_visit(r, arm->post, p->tag, p->starting_status, p->saved);
        if (!(r->flags & BAD_SETUP))
            r->flags |= sul_check_tags(row);
        if (!arm->post && arm->arm == SWE_STATUS && (r->t.value & (IO_BUSY | SI_IRQ)))
            r->flags |= BAD_STATUS;
        if (!arm->post && arm->arm == SWE_MI && (r->t.value & MI_SI))
            r->flags |= BAD_IRQ;
        if (!r->flags)
            r->flags |= sul_grade(row, arm, route, p->origin);
        p->flags |= r->flags;
        if (r->flags & (BAD_SETUP | BAD_RESTORE))
            break;
    }
    p->flags |= slr_restore(p->saved, imem_bytes);
    p->elapsed = TICKS_READ() - start;
    accu_exact_scored(result, p->flags, SUL_BAD_TIMING);
    accu_probe_capture(SLR_ID, p, offsetof(struct sul_packet, rows) + p->count * sizeof p->rows[0]);
}
