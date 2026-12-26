#include "ri_anchor_service_layout.h"
#include "rdp/rdp_test.h"
#include "scope_mailbox.h"
#include "test_policy.h"

enum {
    ANCHOR_SERVICE_ID = 4003,
    RAH_TAP = 0, RAD_FORWARD = 1, RAD_REVERSE = 2,
    RAH_MAGIC = 0x52414831, /* RAH1 */
    RAH_BAD_TAP = 1 << 5,
};

struct anchor_pair {
    struct read low, high;
    uint32_t low_later, high_later;
};

struct anchor_words {
    uint32_t low_open, low_return, low_later, low_word;
    uint32_t high_open, high_return, high_later, high_word;
};

struct anchor_live {
    struct live original;
    struct anchor_words extra;
};

struct anchor_row {
    struct row original;
    struct anchor_pair pair;
};

extern const uint32_t rre_anchor_lw[], rre_anchor_mask[], rre_anchor_branch[], rre_anchor_pad[];
extern const uint32_t rre_anchor_seen[], rre_anchor_redirect[], rre_anchor_warm_limit[];
extern const uint32_t rre_tap_end[], rre_tap_warm[], rre_tap_mask[], rre_tap_high[];
extern const uint32_t rre_tap_pad[], rre_tap_seen[], rre_tap_redirect[];

_Static_assert(offsetof(struct anchor_live, extra) == RAH_LOW_OPEN &&
               offsetof(struct anchor_live, extra.high_word) == RAH_HIGH_WORD &&
               sizeof(struct anchor_live) == RAH_LIVE_BYTES &&
               sizeof(struct anchor_live) <= ACCU_isolated_fill_live_BYTES &&
               sizeof(struct anchor_row) == 176 &&
               offsetof(struct packet, rows) + ROWS * sizeof(struct anchor_row) <= sizeof(struct packet),
               "RRE1 anchor tap locations");

static void anchor_install(void)
{
    const size_t bytes = (rre_tap_end - rre_image) * sizeof *rre_image;
    uint32_t image[ACCU_cache_pressure_code_BYTES / sizeof(uint32_t)];
    memcpy(image, rre_image, bytes);
    const uint32_t branch_register = 31u << 21;
    uint32_t *const branch = image + (rre_anchor_branch - rre_image);

    /* Keep the LW, the AND-to-branch dependency, the 13-Count
       branch and every delay slot at their original scratch PCs.
       Save the whole low word in the old seen-low delay slot.
       A valid RI_REFRESH word is nonzero with refresh enabled. */
    image[rre_anchor_mask - rre_image] = rre_tap_mask[0];
    *branch = (*branch & ~branch_register) | (rre_tap_high[0] & branch_register);
    image[rre_anchor_pad - rre_image] = rre_tap_pad[0];
    image[rre_anchor_seen - rre_image] = rre_tap_seen[0];
    memcpy(image + (rre_anchor_warm_limit - rre_image), rre_tap_warm, 2 * sizeof *image);
    memcpy(image + (rre_anchor_redirect - rre_image), rre_tap_redirect, 4 * sizeof *image);
    accu_install_code((void *)RRE_CODE, image, bytes);
}

static bool anchor_valid(const struct anchor_row *r)
{
    const struct read *const low = &r->pair.low, *const high = &r->pair.high;
    const unsigned low_service = low->hi - low->lo, high_service = high->hi - high->lo;
    const uint32_t normalized = high_service == 12 ? r->pair.high_later : high->hi;
    const bool padded = low_service != 13;
    return valid_read(RI_REFRESH, low->word) && valid_read(RI_REFRESH, high->word) &&
           !(low->word & RRE_BANK) && (high->word & RRE_BANK) &&
           (!padded || r->pair.low_later - low->hi == 1) &&
           r->pair.high_later - high->hi == 1 &&
           r->original.live.edge[0] == low->lo && r->original.live.edge[1] == normalized;
}

static void anchor_capture(struct accu_result *result)
{
    struct packet *const p = &PACKET;
    p->elapsed = TICKS_READ() - p->elapsed;
    if (p->restored_h != p->saved_h || p->restored_leap != p->saved_leap ||
        p->busy_before != p->busy_after || p->select != p->select_after ||
        !valid_read(RI_REFRESH, p->refresh_after))
        p->flags |= BAD_SETUP;

    if (result->kind != ACCU_FAULT) {
        accu_exact(result, p->flags, 0);
        if (!p->flags) {
            const struct anchor_row *const rows = (const void *)p->rows;
            for (unsigned i = 0; i < p->complete; ++i) {
                const struct anchor_pair *const pair = &rows[i].pair;
                /* The old validator uses a 17-Count issue gap and a
                   normalized 30–32 Count transition aperture. */
                accu_timing_check(result, 2 * (pair->high.lo - pair->low.lo), 34, 34);
                accu_timing_check(result, 2 * (rows[i].original.live.edge[1] - pair->low.lo), 60, 64);
            }
        }
    }
    const size_t bytes = offsetof(struct packet, rows) + p->complete * sizeof(struct anchor_row);
    data_cache_hit_writeback(p, bytes);
    accu_probe_capture(ANCHOR_SERVICE_ID, p, bytes);
}

static void anchor_tap(struct accu_result *result)
{
    const uint32_t start = TICKS_READ();
    struct packet *const p = &PACKET;
    memset(p, 0, sizeof *p);
    p->magic = RAH_MAGIC;
    p->version = 1;
    p->count = ROWS;
    p->stride = sizeof(struct anchor_row);
    p->elapsed = start;
    p->code = RRE_CODE;
    p->body = PC(rre_body);
    p->poll_lw = PC(rre_anchor_lw);
    p->shot_lw = PC(rre_end);
    p->live = RRE_LIVE;
    p->seed = RRE_DATA;
    p->saved_h = vi[7];
    p->saved_leap = vi[8];
    p->busy_before = accu_refresh_devices_busy();
    p->refresh = refresh_read(RI_REFRESH);
    p->select = refresh_read(RI_SELECT);

    accu_after_cleanup(anchor_capture);
    if (p->busy_before || !(p->refresh & RRE_ENABLE)) {
        p->flags = BAD_SETUP;
        return;
    }

    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    accu_probe_save_video();
    accu_on_cleanup(restore);
    if (!accu_probe_quiet_ntsc_video() ||
        (rre_tap_end - rre_image) * sizeof *rre_image > ACCU_cache_pressure_code_BYTES) {
        p->flags = BAD_SETUP;
        return;
    }
    p->quiet_vi = vi[0];
    p->normal_h = vi[7];
    p->leap = vi[8];
    if (p->quiet_vi || p->normal_h != NORMAL || p->leap != 0x0c150c15 ||
        vi[9] || vi[10] != 0x03ff0000) {
        p->flags = BAD_SETUP;
        return;
    }

    SEED = 0x7651a42d;
    anchor_install();
    struct anchor_live *const scratch = (void *)&LIVE;
    struct anchor_row *const rows = (void *)p->rows;
    for (unsigned pass = 0; pass < PASSES; ++pass)
        for (unsigned i = 0; i < CELLS; ++i) {
            const unsigned cell = pass & 1 ? CELLS - 1 - i : i;
            struct anchor_row *const r = &rows[p->complete++];
            memset(&scratch->extra, 0, sizeof scratch->extra);
            measure(&r->original, pass, cell, start);
            const struct anchor_words w = scratch->extra;
            r->pair = (struct anchor_pair){
                .low = {w.low_open, w.low_word, w.low_return},
                .high = {w.high_open, w.high_word, w.high_return},
                .low_later = w.low_word && w.low_return - w.low_open != 13 ? w.low_later : 0,
                .high_later = w.high_later,
            };
            if (!anchor_valid(r))
                r->original.flags |= RAH_BAD_TAP;
            p->flags |= r->original.flags;
        }

    p->busy_after = accu_refresh_devices_busy();
    p->refresh_after = refresh_read(RI_REFRESH);
    p->select_after = refresh_read(RI_SELECT);
}

enum {
    RAD_MAGIC = 0x52414431, /* RAD1 */
    RAD_PHASES = 6, RAD_ARMS = 4, RAD_FIRST = -24, RAD_LAST = 22, RAD_STEP = 2,
    RAD_OFFSETS = 3 + (RAD_LAST - RAD_FIRST) / RAD_STEP,
    RAD_ROWS = RAD_OFFSETS * 2 * RAD_PHASES * RAD_ARMS,
    RAD_QUIET = -384, RAD_LATE = 256, RAD_SHAM_CLOCKS = 4,
};

struct rad_edge {
    struct read before, after;
};
struct rad_sample {
    uint32_t stage, open[3], prior_end[3], target_open, target_end[3];
    uint32_t prior_word, prior_used, target_word, target_used, counter, prime_value;
    struct rad_edge pre[RAD_PRE_EDGES];
    struct read confirm;
    struct rad_edge post[RAD_POST_EDGES];
    uint32_t pad;
};
struct rad_work {
    struct rad_sample sample;
    uint32_t origin, phase, lead, bank, entry;
    uint64_t saved[9];
};
struct rad_row {
    struct rad_sample sample;
    uint32_t flags, prior_clocks, target_clocks, target_phase;
};
struct rad_packet {
    uint32_t magic, version, parameter, count, complete, flags, stride, elapsed;
    uint32_t origin, code, slot, ri, ri_after, select, select_after, busy_before, busy_after;
    uint32_t saved[7], active[7], restored[7];
    struct rad_row rows[RAD_ROWS];
};

#define RAD_WORK (*(volatile struct rad_work *)UncachedAddr(ACCU_SCRATCH(isolated_fill_live)))
#define RAD_PACKET (*(struct rad_packet *)ACCU_SCRATCH(probe_packet))

extern const uint32_t rad_image[], rad_target_use[];
extern const uint32_t rad_prior[], rad_prior_lw[], rad_prior_end[], rad_prior_sham[];
extern const uint32_t rad_adjacent[], rad_separated[];

_Static_assert(sizeof(struct rad_sample) == RAD_SAMPLE_BYTES &&
               offsetof(struct rad_sample, target_end) == RAD_TARGET_END &&
               offsetof(struct rad_sample, pre) == RAD_PRE &&
               offsetof(struct rad_sample, post) == RAD_POST &&
               offsetof(struct rad_work, entry) == RAD_ENTRY &&
               offsetof(struct rad_work, saved) == RAD_SAVED &&
               sizeof(struct rad_work) == RAD_WORK_BYTES &&
               sizeof(struct rad_work) <= ACCU_isolated_fill_live_BYTES &&
               RAD_CODE_BYTES <= ACCU_cache_pressure_code_BYTES &&
               (RAD_PRIME & 15) == 0 && (RAD_PRIME & 0x1fffffff) < (RAD_CODE & 0x1fffffff) &&
               sizeof(struct rad_row) == 196 && offsetof(struct rad_packet, rows) == 152 &&
               sizeof RAD_PACKET <= ACCU_probe_packet_BYTES, "RAD1 sampler and packet layout");

static void rad_video(uint32_t out[7])
{
    out[0] = vi[0];
    for (unsigned i = 0; i < 6; ++i)
        out[i + 1] = vi[6 + i];
}

static void rad_restore(void)
{
    accu_probe_restore_video();
    rad_video(RAD_PACKET.restored);
}

static bool rad_word(uint32_t word)
{
    return !((word ^ RAD_PACKET.ri) & ~RRE_BANK);
}

static bool rad_read(const struct read *r, unsigned bank)
{
    const uint32_t length = r->hi - r->lo;
    return rad_word(r->word) && length && length <= 32 && !!(r->word & RRE_BANK) == bank;
}

static bool rad_transition(const struct rad_edge *edge, unsigned bank)
{
    return rad_read(&edge->before, bank ^ 1) && rad_read(&edge->after, bank) &&
           edge->after.hi - edge->before.lo <= 64 &&
           edge->after.lo - edge->before.hi <= 12;
}

static uint32_t rad_midpoint(const struct rad_edge *edge)
{
    return edge->before.lo + (edge->after.hi - edge->before.lo) / 2;
}

static unsigned rad_base_clocks(unsigned phase)
{
    return 25 + (phase % 3 == 1);
}

static unsigned rad_open_phase(unsigned target_phase)
{
    return (target_phase + RAD_PHASES - (RAD_GAP + 1) % RAD_PHASES) % RAD_PHASES;
}

static unsigned rad_install(bool prior, bool separated, unsigned pad)
{
    uint32_t image[RAD_CODE_BYTES / sizeof(uint32_t)];
    memcpy(image, rad_image, sizeof image);
    const size_t words = rad_prior_end - rad_prior;
    uint32_t *const entry = image + RAD_TARGET / 4 - 1 - words - pad;
    memset(entry, 0, (words + pad) * sizeof *image);
    memcpy(entry, rad_prior, words * sizeof *image);
    if (!prior)
        entry[rad_prior_lw - rad_prior] = *rad_prior_sham;
    memcpy(image + (rad_target_use - rad_image), separated ? rad_separated : rad_adjacent,
           2 * sizeof *image);
    accu_install_code((void *)RAD_CODE, image, sizeof image);
    return RAD_CODE + sizeof *image * (entry - image);
}

struct rad_cell {
    bool prior, separated;
    unsigned bank, phase;
    int offset;
};

static struct rad_cell rad_plan(unsigned profile, unsigned index)
{
    const unsigned cell = profile == RAD_REVERSE ? RAD_ROWS - 1 - index : index;
    const unsigned slot = cell / (RAD_ARMS * RAD_PHASES * 2);
    return (struct rad_cell){
        .prior = cell & 1,
        .separated = (cell / 2) & 1,
        .phase = (cell / RAD_ARMS) % RAD_PHASES,
        .bank = (cell / (RAD_ARMS * RAD_PHASES)) % 2,
        .offset = slot == 0 ? RAD_QUIET : slot == RAD_OFFSETS - 1 ? RAD_LATE :
                  RAD_FIRST + ((int)slot - 1) * RAD_STEP,
    };
}

static void rad_grade(struct rad_row *row, bool prior, bool separated, unsigned bank,
                      unsigned phase, int offset, unsigned pad)
{
    const struct rad_sample *const s = &row->sample;
    const uint32_t mid = rad_midpoint(&s->pre[1]);
    if (s->stage != 2 ||
        !rad_transition(&s->pre[0], bank ^ 1) || !rad_transition(&s->pre[1], bank) ||
        !rad_transition(&s->post[0], !(s->confirm.word & RRE_BANK)) ||
        !rad_transition(&s->post[1], !!(s->confirm.word & RRE_BANK)) ||
        !rad_read(&s->confirm, !!(s->confirm.word & RRE_BANK)) ||
        s->confirm.lo - (mid + RAD_PERIOD + RAD_CONFIRM_COUNT) > 12 ||
        s->open[2] - (mid + RAD_PERIOD + offset / 2 - RAD_GAP / 2) > 2)
        row->flags |= BAD_EDGE;

    if ((prior ? !rad_word(s->prior_word) : s->prior_word != RAD_SHAM_WORD) ||
        !rad_word(s->target_word) || s->prior_used != (s->prior_word & RRE_BANK) ||
        s->target_used != (separated ? s->target_word & RRE_BANK : s->target_word) ||
        s->counter || s->prime_value != RAD_PRIME_WORD)
        row->flags |= BAD_VALUE;

    const uint32_t prior_stamps[] = {s->open[0], s->open[1], s->open[2],
                                    s->prior_end[0], s->prior_end[1], s->prior_end[2]};
    const unsigned open_half = s->open[1] - s->open[0] - 1;
    const unsigned prior_close_half = s->prior_end[1] - s->prior_end[0] - 1;
    const unsigned target_close_half = s->target_end[1] - s->target_end[0] - 1;
    const unsigned target_half = (prior_close_half + 7 + pad) % 2;
    if (!accu_count_phase_cycles(prior_stamps, &row->prior_clocks) ||
        (2 * ((s->open[2] - RAD_PACKET.origin) % 3) + open_half) % RAD_PHASES != rad_open_phase(phase) ||
        s->target_open - s->prior_end[0] != (prior_close_half + 7 + pad) / 2 ||
        target_close_half > 1 || s->target_end[2] - s->target_end[0] != 3 ||
        s->target_end[0] - s->target_open > 96) {
        row->flags |= BAD_COUNT;
        return;
    }
    row->target_phase = (2 * ((s->target_open - RAD_PACKET.origin) % 3) +
                         target_half + 1) % RAD_PHASES;
    row->target_clocks = 2 * (s->target_end[0] - s->target_open) + target_close_half - target_half;
    if ((!prior && (row->prior_clocks != RAD_SHAM_CLOCKS || row->target_phase != phase)) ||
        (offset == RAD_QUIET &&
         (((s->target_word ^ s->pre[1].after.word) & RRE_BANK) ||
          (prior && ((s->prior_word ^ s->pre[1].after.word) & RRE_BANK)))))
        row->flags |= BAD_COUNT;
}

static void rad_capture(struct accu_result *result)
{
    struct rad_packet *const p = &RAD_PACKET;
    p->elapsed = TICKS_READ() - p->elapsed;
    if (p->complete != p->count || p->busy_before || p->busy_after || !rad_word(p->ri_after) ||
        p->select != p->select_after || memcmp(p->saved, p->restored, sizeof p->saved))
        p->flags |= BAD_SETUP;
    if (result->kind != ACCU_FAULT) {
        accu_exact(result, p->flags, 0);
        for (unsigned i = 0; !p->flags && i < p->complete; ++i) {
            const struct rad_cell cell = rad_plan(p->parameter, i);
            if (cell.offset != RAD_QUIET && cell.offset != RAD_LATE)
                continue;
            const struct rad_row *const row = &p->rows[i];
            const unsigned before = (rad_open_phase(cell.phase) + 1) % RAD_PHASES;
            const unsigned prior = cell.prior ? rad_base_clocks(before) : RAD_SHAM_CLOCKS;
            const unsigned target = rad_base_clocks(cell.phase) + !cell.separated;
            accu_timing_check(result, row->prior_clocks, prior, prior);
            accu_timing_check(result, row->prior_clocks + 7 + row->sample.pad, RAD_GAP, RAD_GAP);
            accu_timing_check(result, row->target_clocks, target, target);
        }
    }
    const size_t bytes = offsetof(struct rad_packet, rows) + p->complete * sizeof(struct rad_row);
    data_cache_hit_writeback(p, bytes);
    accu_probe_capture(ANCHOR_SERVICE_ID, p, bytes);
}

static void rad_directed(struct accu_result *result, unsigned profile)
{
    const uint32_t start = TICKS_READ();
    struct rad_packet *const p = &RAD_PACKET;
    memset(p, 0, sizeof *p);
    p->magic = RAD_MAGIC;
    p->version = 1;
    p->parameter = profile;
    p->count = RAD_ROWS;
    p->stride = sizeof(struct rad_row);
    p->elapsed = start;
    p->code = RAD_CODE;
    p->slot = RAD_CODE + RAD_TARGET;
    rad_video(p->saved);
    p->busy_before = accu_refresh_devices_busy();
    p->ri = refresh_read(RI_REFRESH);
    p->select = refresh_read(RI_SELECT);
    accu_after_cleanup(rad_capture);
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    accu_probe_save_video();
    accu_on_cleanup(rad_restore);
    if (p->busy_before || !(p->ri & RRE_ENABLE) || !accu_probe_quiet_ntsc_video() ||
        !accu_rdp_entry_phase(&p->origin)) {
        p->flags = BAD_SETUP;
        return;
    }
    rad_video(p->active);
    if (p->active[0] || p->active[1] != 525 || p->active[2] != NORMAL ||
        p->active[3] != 0x0c150c15 || p->active[4] || p->active[5] != 0x03ff0000) {
        p->flags = BAD_SETUP;
        return;
    }

    data_cache_hit_writeback_invalidate(CachedAddr((void *)RAD_PRIME), 16);
    refresh_write(RAD_PRIME, RAD_PRIME_WORD);
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(isolated_fill_live), sizeof RAD_WORK);
    for (unsigned i = 0; i < RAD_ROWS; ++i) {
        const struct rad_cell cell = rad_plan(profile, i);
        const unsigned open = rad_open_phase(cell.phase);
        const unsigned before = (open + 1) % RAD_PHASES;
        const unsigned pad = RAD_GAP - 7 - (cell.prior ? rad_base_clocks(before) : RAD_SHAM_CLOCKS);
        volatile struct rad_work *const work = &RAD_WORK;
        *work = (struct rad_work){
            .sample.pad = pad, .origin = p->origin, .phase = open,
            .lead = RAD_PERIOD + cell.offset / 2, .bank = cell.bank,
            .entry = rad_install(cell.prior, cell.separated, pad),
        };
        ((void (*)(volatile struct rad_work *, uintptr_t))RAD_CODE)(work, RAD_CODE);
        struct rad_row *const row = &p->rows[p->complete++];
        row->sample = work->sample;
        rad_grade(row, cell.prior, cell.separated, cell.bank, cell.phase, cell.offset, pad);
        p->flags |= row->flags;
        if (row->sample.stage != 2)
            break;
    }
    p->busy_after = accu_refresh_devices_busy();
    p->ri_after = refresh_read(RI_REFRESH);
    p->select_after = refresh_read(RI_SELECT);
}

static void anchor_service_test(struct accu_result *result)
{
    struct accu_scope_selection selection;
    const unsigned parameter = accu_test_argument();
    if (!accu_scope_read_selection(&selection) || selection.version != ACCU_SCOPE_CONFIG_VERSION ||
        selection.id != ANCHOR_SERVICE_ID || selection.parameter != parameter ||
        sys_reset_type() != RESET_COLD) {
        accu_skip(result, ACCU_SKIP_BOOT_FIXTURE);
        return;
    }
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    if (parameter == RAH_TAP)
        anchor_tap(result);
    else if (parameter == RAD_FORWARD || parameter == RAD_REVERSE)
        rad_directed(result, parameter);
    else
        accu_skip(result, ACCU_SKIP_BOOT_FIXTURE);
}

static const struct accu_parameter_range anchor_ranges[] = {
    {RAH_TAP, RAH_TAP, 1, "Tapped RRE1 poll"},
    {RAD_FORWARD, RAD_REVERSE, 1, "Directed predecessor and consumer comparison, opposite orders"},
};
static const struct accu_parameters anchor_parameters = {
    .ranges = anchor_ranges,
    .range_count = sizeof anchor_ranges / sizeof *anchor_ranges,
};
const struct accu_test_meta accu_meta_4003 = {.parameters = &anchor_parameters};
ACCU_TEST_TABLE(accu_ri_anchor_service_tests) = {
    ACCU_ON_DEMAND(ANCHOR_SERVICE_ID, "ri.low-high-anchor-service (CPU clocks)", anchor_service_test,
                   .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_4003),
    {0},
};
