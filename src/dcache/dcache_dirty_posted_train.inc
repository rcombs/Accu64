enum {
    DPT_ID = 2843, DPT_MAGIC = 0x44505431, /* DPT1 */
    DPT_LINES = DPX_LINES, DPT_SPLIT = 128, DPT_SHIFT = 32,
    DPT_TARGET = LOW_REGION + DWS_TARGET_OFFSET, DPT_VICTIM = DPT_TARGET - DWS_CACHE_BYTES,
    DPT_POST = 1, DPT_DWELL = 2, DPT_OPEN_PHASE = 4, DPT_ROWS = 2 * 2 * 2 * 2 * 4,
    DPE_QUIET = 64, DPE_COLLISION_BASE = 80,
};

struct dpt_row {
    uint32_t order, placement, arm;
    struct dsv_row run;
    struct dsv_bank bank;
};

struct dpx_observation {
    uint32_t prefix, age, open, close;
};

struct dpt_anchor {
    uint32_t pending, prior_beam, prior_count, ack, clear_lo, clear_cause, clear_hi, after;
};
struct dpx_live {
    struct dsv_prefix_live train;
    uint32_t open, close, terminal_bytes, pad_open, pad_close;
    struct dpt_anchor anchor;
    uint32_t clean_addr, clean_tags[3], clean_data;
};
_Static_assert(offsetof(struct dpx_live, train.gap_entry) == DPX_AFTER_POST &&
               offsetof(struct dpx_live, open) == DPX_TAP_OPEN &&
               offsetof(struct dpx_live, close) == DPX_TAP_CLOSE &&
               offsetof(struct dpx_live, terminal_bytes) == DPH_BYTES &&
               offsetof(struct dpx_live, pad_open) == DPH_PAD_OPEN &&
               offsetof(struct dpx_live, pad_close) == DPH_PAD_CLOSE &&
               offsetof(struct dpx_live, anchor.pending) == DPR_PENDING &&
               offsetof(struct dpx_live, anchor.clear_hi) == DPR_CLEAR_HI &&
               offsetof(struct dpx_live, clean_addr) == DPB_VICTIM_ADDR &&
               offsetof(struct dpx_live, clean_tags) == DPB_VICTIM_TAGS &&
               offsetof(struct dpx_live, clean_data) == DPB_VICTIM_DATA &&
               sizeof(struct dpx_live) <= ACCU_cache_triples_live_BYTES &&
               DPR_IMAGE_BYTES * 2 <= ACCU_cache_probe_arena_BYTES,
               "The aligned crossing uses the DPT1 live slot and code arena");

struct dpt_packet {
    uint32_t magic, version, stride, full, complete, expected, flags, elapsed;
    uint32_t target, victim, sink, origin, code, loop, post_pc, wait_pc, successor;
    uint32_t initial_vi[VI_REGS];
    struct dvt_edge survey[2][6];
    struct dpt_row row[DPT_ROWS];
};

_Static_assert(sizeof(struct dpt_row) == 304 && offsetof(struct dpt_packet, row) == 268 &&
               sizeof(struct dpt_packet) <= ACCU_cache_triples_live_OFFSET - ACCU_probe_packet_OFFSET,
               "Posted train packet fits below the independent live scratch record");
_Static_assert(!(DPT_TARGET & 0x7ff) && !(DPT_VICTIM & 0x7ff) &&
               (DPT_SHIFT + DPT_LINES) * 16 < (DSV_SINK_PHYS & 0x1fff) &&
               DWS_IMAGE_BYTES * 2 <= ACCU_cache_probe_arena_BYTES,
               "Dirty train and sink use disjoint cache indices");

extern const uint32_t dpt_image[], dpt_loop[], dpt_post_slots[], dpt_wait_slot[], dpt_successor[], dpt_wait_branch[];
extern const uint32_t dpx_image[], dpx_loop[], dpx_image_post[], dpx_taps[], dpx_tap_words[];
extern const uint32_t dpt_hold_image[], dpt_hold_loop[], dpt_hold_image_post[], dpt_hold_taps[];
extern const uint32_t dpt_hold_shift[], dpt_hold_pad_end[], dpt_hold_terminal[];
extern const uint32_t dpt_hold_window_branch[], dpe_save_open[];
extern const uint32_t dpt_hold_compare_arm[], dpt_hold_warm_limit[], dpt_hold_fresh_gate[], dpt_hold_fresh_warm[];

struct dph_cut {
    uint32_t shift, post_words[3], shift_word, open_word, close_word, stop_word;
    uint32_t pad_open, pad_close;
};

static uint32_t dph_branch(const uint32_t *from, const uint32_t *to)
{
    return 0x10000000u | ((uint32_t)(to - (from + 1)) & 0xffffu);
}

static unsigned dpx_tap_offset(unsigned slot)
{
    return DPX_PAIR_WORDS * (slot / 2) + DPX_SECOND_TAP * (slot % 2);
}

static unsigned dpe_window_prefix(unsigned prefix)
{
    return prefix <= DPE_QUIET ? DPE_QUIET - 2 : DPE_COLLISION_BASE;
}

/* The admission view keeps the DPH1 entry, dirty preparation and Count
 * gate. For the first SW, replace only instructions after its issue PC.
 * Otherwise redirect the original interior fall-through to a short
 * warmed window. Until its terminal tap it repeats the original eight
 * SWs, pointer ADDIU and taken branch with its store in the delay slot.
 * The existing fall-through and two NOPs add one RCP period at entry. */
static DSV_CODE void dpe_install(uint32_t *image, unsigned prefix, struct dph_cut *hold)
{
    enum { PAIR_WORDS = 10, SECOND_SW = 4, ADVANCE = 7, BACKEDGE = 8 };
    uint32_t *const loop = image + (dpt_hold_loop - dpt_hold_image);
    uint32_t *const terminal = image + (dpt_hold_terminal - dpt_hold_image);
    hold->close_word = dpx_tap_words[1];
    if (prefix == 1) {
        hold->open_word = loop[-1]; /* Original opening Count in $t0. */
        const uint32_t stop = dph_branch(loop + 6, terminal);
        loop[4] = loop[3];
        loop[3] = loop[2];
        loop[2] = loop[1];
        loop[1] = hold->close_word;
        loop[5] = dpe_save_open[0];
        loop[6] = stop;
        loop[7] = 0;
        hold->stop_word = stop;
        return;
    }

    uint32_t *const branch = image + (dpt_hold_window_branch - dpt_hold_image);
    uint32_t *tail = image + (dpt_hold_taps - dpt_hold_image);
    hold->shift_word = *branch = dph_branch(branch, tail);
    *tail++ = 0;
    *tail++ = 0;

    /* Start the first collision window after line 80 and the quiet
       control after 62. Each unobserved pair keeps its original cadence. */
    const unsigned slot = prefix - dpe_window_prefix(prefix) - 1;
    for (unsigned pair = 0; pair < slot / 2; ++pair) {
        memcpy(tail, loop, PAIR_WORDS * sizeof *tail);
        tail[BACKEDGE] = dph_branch(tail + BACKEDGE, tail + PAIR_WORDS);
        tail += PAIR_WORDS;
    }
    const unsigned sw = (slot & 1) * SECOND_SW;
    memcpy(tail, loop, sw * sizeof *tail);
    tail += sw;
    hold->open_word = *tail++ = dpx_tap_words[0];
    *tail++ = loop[sw];
    *tail++ = hold->close_word;
    *tail++ = loop[sw + 1];
    *tail++ = loop[sw + 2];
    if (sw) {
        *tail++ = loop[ADVANCE];
        hold->stop_word = *tail = dph_branch(tail, terminal);
        tail[1] = loop[PAIR_WORDS - 1];
    } else {
        *tail++ = loop[3];
        hold->stop_word = *tail = dph_branch(tail, terminal);
        tail[1] = 0;
    }
}

static DSV_CODE void dpt_install(uint32_t *code, unsigned arm, const struct dpx_observation *cut,
                                 struct dph_cut *hold, bool fresh)
{
    const unsigned size = fresh ? DPR_IMAGE_BYTES : cut ? DPX_IMAGE_BYTES : DWS_IMAGE_BYTES;
    const uint32_t *const program = hold ? dpt_hold_image : cut ? dpx_image : dpt_image;
    const uint32_t *const post = hold ? dpt_hold_image_post : cut ? dpx_image_post : dpt_post_slots;
    uint32_t *const image = code + size / sizeof *code;
    memcpy(image, program, size);
    if (fresh) {
        uint32_t *const entry = image + (dpt_hold_compare_arm - program);
        entry[1] = entry[0];
        entry[0] = dph_branch(dpt_hold_compare_arm, dpt_hold_fresh_gate);
        image[dpt_hold_warm_limit - program] = dpt_hold_fresh_warm[0];
    }
    if (arm & DPT_POST)
        memcpy(image + (post - program), dsv_burst_words, 3 * sizeof *code);
    if (arm & DPT_DWELL)
        image[dpt_wait_slot - dpt_image] = dpt_wait_branch[0];
    if (hold && cut->prefix < DPT_SPLIT) {
        dpe_install(image, cut->prefix, hold);
    } else if (hold) {
        const unsigned slot = cut->prefix - DPH_LATE_START - 1;
        const uint32_t *const tap = dpt_hold_taps + dpx_tap_offset(slot);
        const uint32_t *const stop = dpt_hold_taps + dpx_tap_offset(slot + 1);
        /* Both arms execute the same instructions outside the three
           midpoint slots. The last line is complete before the cut. */
        image[dpt_hold_shift - program] = dph_branch(dpt_hold_shift, dpt_hold_pad_end - hold->shift * DPH_SHIFT_CLOCKS);
        image[tap - program] = dpx_tap_words[0];
        image[tap - program + 2] = dpx_tap_words[1];
        image[stop - program] = dph_branch(stop, dpt_hold_terminal);
        image[stop - program + 1] = 0;
        hold->shift_word = image[dpt_hold_shift - program];
        hold->open_word = image[tap - program];
        hold->close_word = image[tap - program + 2];
        hold->stop_word = image[stop - program];
        memcpy(hold->post_words, image + (post - program), sizeof hold->post_words);
    } else if (cut) {
        const unsigned first = cut->prefix >= DPT_SPLIT ? DPX_LATE_START : DPX_EARLY_START;
        const unsigned slot = cut->prefix - first;
        /* Each unrolled pair contains 14 instructions. The two
           fixed placeholders around each allocating SW are slots
           0 and 2, or 6 and 8. */
        uint32_t *const aperture = image + (dpx_taps - program) + dpx_tap_offset(slot);
        aperture[0] = dpx_tap_words[0];
        aperture[2] = dpx_tap_words[1];
    }
    accu_install_code(code, image, size);
}

#include "dcache_dirty_allocation_cut_install.inc"

/* Use the DSV1 video and dirty-tag preparation, with the victim only
 * one D-cache alias away. Capture VI and RI before the measured train,
 * and publish its split and successor stamps after the terminal drain. */
static DSV_CODE void dpt_measure(struct dpt_row *r, uint32_t *code, uint32_t scan,
                                 uint32_t vertical, uint32_t clock_origin, struct dpx_observation *cut,
                                 struct dph_cut *hold, struct dpt_anchor *anchor,
                                 const struct dpb_plan *plan, uint32_t donor[4])
{
    const unsigned shift = r->placement ? DPT_SHIFT * 16 : 0;
    uint32_t *const target = (void *)(uintptr_t)(0x80000000u | (DPT_TARGET + shift));
    uint32_t *const victim = (void *)(uintptr_t)(0x80000000u | (DPT_VICTIM + shift));
    uint32_t *const sink = (void *)(uintptr_t)(0x80000000u | DSV_SINK_PHYS);
    volatile struct dpx_live *const timed = UncachedAddr(ACCU_SCRATCH(cache_triples_live));
    volatile struct dsv_prefix_live *const live = &timed->train;
    struct dws_row *const s = &r->run.store;
    const unsigned words = DPT_LINES * 4;
    const bool admission = hold && cut->prefix < DPT_SPLIT;
    const bool allocation_cut = plan && plan->endpoint != DPB_LEGACY;
    const bool terminal = admission || allocation_cut;
    unsigned written = hold ? cut->prefix * 4 : words;
    if (allocation_cut)
        written = 4 * (plan->tap + (plan->endpoint != DPB_BEFORE) + (plan->endpoint == DPB_SUCCESSOR));
    if (plan) {
        if (!dpb_install(code, plan)) {
            s->flags = BAD_EDGE;
            return;
        }
    } else {
        dpt_install(code, r->arm, cut, hold, anchor != NULL);
    }
    dws_seed(target, words, 0);
    dws_seed(victim, words, 1);
    dsv_seed_sink(sink);
    if (plan && plan->clean) {
        uint32_t *const clean = victim + 4 * plan->tap;
        ((volatile uint32_t *)UncachedAddr(clean))[3] = DWS_VICTIM_VALUE;
        timed->clean_addr = (uintptr_t)clean;
        timed->clean_data = 0;
    }
    live->stream.sample.lines = DPT_LINES;
    live->stream.sample.age = cut ? cut->age : dws_ages[s->phase];
    live->stream.sample.anchor = DWS_ANCHOR_LINE;
    live->stream.sample.witness = (uintptr_t)UncachedAddr(victim + written - 1);
    live->stream.tail.prefix = DPT_SPLIT;
    if (cut) {
        const bool later = cut->prefix >= DPT_SPLIT;
        live->stream.tail.prefix = allocation_cut ? plan->tap - 1 :
                                   admission ? dpe_window_prefix(cut->prefix) :
                                   later ? DPT_SPLIT : DPX_EARLY_START;
        live->gap_entry = (uintptr_t)(target + 4 * (hold ? DPH_LATE_START : later ? DPX_LATE_START : DPT_LINES));
        timed->open = 0;
        timed->close = 0;
        if (hold || allocation_cut)
            timed->terminal_bytes = written * sizeof *target;
    }
    live->stream.tail.sink = (uintptr_t)UncachedAddr(sink);
    live->stream.tail.phase = 0;
    live->stream.tail.first_close = 0;
    live->bank.terminal = 0;
    live->bank.sync_open = clock_origin;
    for (unsigned i = 0; i < 4; ++i)
        live->stream.tail.sink_data[i] = 0;
    if (anchor) {
        timed->anchor = (struct dpt_anchor){0};
        /* The history sampler starts at 178 and leaves on 190.
           Schedule an IRQ inside that window as a pending control. */
        vi[3] = DWS_ANCHOR_LINE - 4;
        vi[4] = 0;
        fence();
    }

    struct devices before, after;
    sample_devices(&before);
    s->ri_before = *wvs_ri;
    s->mi_before = before.mi;
    s->h_start = vi[9];
    if (!(s->ri_before & WVS_REFRESH_ENABLED) || !quiet(&before) || ai[2]) {
        s->flags = BAD_DEVICE;
        return;
    }
    const unsigned failed = ((dws_run)code)(target, victim, &live->stream.sample);
    if (anchor) {
        *anchor = timed->anchor;
        anchor->after = C0_CAUSE();
    }
    if (failed) {
        s->flags = BAD_EDGE;
        return;
    }
    s->sample = live->stream.sample;
    r->run.tail = live->stream.tail;
    r->bank = live->bank;
    if (plan && plan->clean) {
        /* Index Load Tag reports PState 11 for any valid D-cache
           line (§5.4.8, VR4300 UM). The selected donor's cached
           read and backing stamp supply the clean-state witness. */
        const unsigned addr = DPT_VICTIM + shift + 16 * plan->tap;
        for (unsigned i = 0; i < 3; ++i) {
            donor[i] = timed->clean_tags[i];
            const unsigned expected = (((addr + 16 * i - 16) >> 12) << 8) | 0xc0;
            if ((donor[i] & ~63u) != expected)
                s->flags |= DWS_TAG_ERROR;
        }
        donor[3] = timed->clean_data;
        if (donor[3] != DWS_VICTIM_VALUE)
            s->flags |= BAD_DATA;
    }
    if (cut) {
        cut->open = timed->open;
        cut->close = timed->close;
    }
    if (hold && !admission) {
        hold->pad_open = timed->pad_open;
        hold->pad_close = timed->pad_close;
    }
    sample_devices(&after);
    s->ri_after = *wvs_ri;
    s->mi_after = after.mi;
    if (!quiet(&after) || ai[2] || before.start != after.start || before.end != after.end ||
        before.current != after.current || ((s->ri_before ^ s->ri_after) & ~0x10000u))
        s->flags |= BAD_DEVICE;
    r->run.vertical = vi[10];
    if (s->h_start || vi[9] || vi[1] != scan || vi[2] != 320 || vi[0] != VI_CONTROL ||
        (anchor && vi[3] != DWS_ANCHOR_LINE) ||
        r->run.vertical != vertical)
        s->flags |= BAD_VIDEO;
    const struct dws_sample *const c = &s->sample;
    const struct dsv_tail *const t = &r->run.tail;
    const uint32_t half = t->pre_stamp[1] - t->pre_stamp[0];
    /* The DSV1 pad falls straight into the triplet, two CPU clocks
       ahead of the shared gate's branch-and-delay-slot convention. */
    const uint32_t phase = (2 * ((c->open - clock_origin) % 3) + half - 1) % 6;
    const uint32_t settle = t->last_open - t->post_close;
    const uint32_t dwell = (r->arm & DPT_DWELL) ? DPT_DWELL_COUNT : 0;
    /* The legacy short scope permits the preceding public line after
       a launch on the old pending IRQ. */
    const uint32_t earliest_end_beam = terminal && !anchor ? c->previous : c->beam;
    if (c->beam != DWS_ANCHOR_LINE || c->previous + 2 != c->beam ||
        c->edge_hi - c->edge_lo > 128 || c->open - c->edge_hi < c->age ||
        c->open - c->edge_hi > c->age + 128 || half < 1 || half > 2 ||
        c->open - t->pre_stamp[0] != 4 ||
        c->end_hi - c->end_lo > 128 || c->end_beam < earliest_end_beam || c->end_beam > 230 ||
        c->close - c->open >= 100000 ||
        (!terminal && (t->next_close - c->open >= c->close - c->open ||
                        t->post_close - t->next_close > 128 || settle < dwell || settle - dwell > 32 ||
                        t->last_close - t->last_open > 192 ||
                        c->close - t->last_close >= c->close - c->open)) ||
        r->bank.next_beam[2] != c->end_beam + 2 ||
        r->bank.next_beam[1] - r->bank.next_beam[0] > 256)
        s->flags |= BAD_EDGE;
    if (phase != DPT_OPEN_PHASE)
        s->flags |= DWS_PHASE_ERROR;
    if (cut) {
        const uint32_t opening = c->open - c->edge_hi;
        const uint32_t tapped = cut->open - c->open, returned = cut->close - c->open;
        const uint32_t midpoint = t->next_close - c->open;
        const uint32_t *const bank = r->bank.edge;
        if (c->edge_hi - c->edge_lo != 3 || opening - c->age - 7 > 2 ||
            (!allocation_cut && ((!tapped && !(admission && cut->prefix == 1)) ||
                       returned <= tapped || returned >= c->close - c->open ||
                       (!admission && (cut->prefix < DPT_SPLIT ? returned >= midpoint : tapped <= midpoint)))) ||
            ((bank[2] ^ s->ri_before) & ~0x10000u) ||
            bank[1] - bank[0] > 128 || c->open - bank[1] > 24000)
            s->flags |= BAD_EDGE;
    }
    if (terminal)
        r->run.tail.next_close = r->run.tail.post_close = r->run.tail.last_open = r->run.tail.last_close = 0;
    if (c->pre_errors || c->post_errors)
        s->flags |= DWS_TAG_ERROR;
    const unsigned displaced = plan && plan->clean && plan->endpoint == DPB_BEFORE ? written + 4 : written;
    dws_check_payload(s, target, victim, written, displaced);
    if (hold || allocation_cut) {
        const volatile uint32_t *const target_ram = UncachedAddr(target);
        const volatile uint32_t *const victim_ram = UncachedAddr(victim);
        s->data_errors += dws_words(target_ram, written + GUARDS, words + GUARDS, written, 0, true);
        s->eviction_errors += dws_words(victim_ram, displaced + GUARDS, words + GUARDS, displaced, 1, false);
        if (s->data_errors)
            s->flags |= BAD_DATA;
        if (s->eviction_errors)
            s->flags |= DWS_EVICTION_ERROR;
    }

    const volatile uint32_t *const ram = UncachedAddr(sink);
    for (int i = -4; i < 8; ++i) {
        const uint32_t expected = i >= 0 && i < 3 && (r->arm & DPT_POST)
            ? DWS_TARGET_VALUE : wvs_seed(2, i);
        if (ram[i] != expected || (i >= 0 && i < 4 && t->sink_data[i] != expected))
            s->flags |= BAD_DATA;
        if (i >= 0 && i < 4) {
            r->run.sink_before[i] = t->sink_data[i];
            r->run.sink_after[i] = ram[i];
        }
    }
}

static DSV_CODE void dpt_collect(struct dpt_packet *p, uint32_t *code, uint32_t clock_origin)
{
    const unsigned orders = p->full ? 2 : 1, ages = p->full ? 2 : 1, arms = p->full ? 4 : 2;
    for (unsigned order = 0; order < orders; ++order)
        for (unsigned mode = 0; mode < 2; ++mode) {
            const unsigned passing = mode ^ order;
            const uint32_t vertical = passing ? DSV_PASS : DSV_EMPTY;
            if (!p->full && !mode) {
                /* As in DSV1, configure_vi_at already crossed a blank
                   field and returned at line zero with H closed. */
                if ((vi[4] & 0x3fe) != 0 || vi[9]) {
                    p->flags |= BAD_VIDEO;
                    return;
                }
                vi[10] = DSV_EMPTY;
                fence();
            } else if (!dsv_vertical_window(vertical)) {
                p->flags |= BAD_VIDEO;
                return;
            }
            if (p->full && !order && !dvt_survey(p->survey[passing], DWS_ANCHOR_LINE, 6)) {
                p->flags |= BAD_VIDEO;
                return;
            }
            for (unsigned n = 0; n < 2 * ages * arms; ++n) {
                const unsigned cell = order ? 2 * ages * arms - 1 - n : n;
                struct dpt_row *const r = &p->row[p->complete++];
                *r = (struct dpt_row){
                    .order = order, .placement = cell / (ages * arms), .arm = cell % arms,
                    .run.store = {.visible = passing, .dense = 1, .phase = cell / arms % ages},
                };
                dpt_measure(r, code, p->origin, vertical, clock_origin, NULL, NULL, NULL, NULL, NULL);
                p->flags |= r->run.store.flags;
                if (r->run.store.flags & (BAD_DEVICE | BAD_VIDEO | BAD_EDGE))
                    return;
            }
        }
}

/* Keep the signed comparisons within a coordinate and visitation order.
 * The dwell and immediate resumes can cross different VI edges, so each
 * has its own control and bounds. Runtime and payload checks precede
 * timing comparisons. Individual post-successor slopes are diagnostic. */
static DSV_CODE void dpt_score(struct dpt_packet *p)
{
    for (unsigned i = 0; i < p->complete; i += 2) {
        const struct dpt_row *const first = &p->row[i];
        const struct dpt_row *const second = first + 1;
        const bool posted_first = first->arm & DPT_POST;
        const bool dwell = first->arm & DPT_DWELL;
        const bool passing = first->run.store.visible;
        const struct dsv_row *const rows[] = {
            &(posted_first ? second : first)->run,
            &(posted_first ? first : second)->run,
        };
        const struct dws_sample *const a = &rows[0]->store.sample, *const b = &rows[1]->store.sample;
        if (a->open - a->edge_hi > b->open - b->edge_lo ||
            b->open - b->edge_hi > a->open - a->edge_lo) {
            p->flags |= DWS_PHASE_ERROR;
            continue;
        }
        int32_t post[2], successor[2], latter[2];
        for (unsigned arm = 0; arm < 2; ++arm) {
            const struct dws_sample *const c = &rows[arm]->store.sample;
            const struct dsv_tail *const t = &rows[arm]->tail;
            post[arm] = t->post_close - t->next_close;
            successor[arm] = t->last_close - t->last_open;
            latter[arm] = c->close - t->last_open;
            accu_timing_in_range(c->close - c->open, (passing ? 9140 : 9020) + (dwell ? 380 : 0),
                                 (passing ? 9270 : 9180) + (dwell ? 390 : 0));
            accu_timing_in_range(t->next_close - c->open, 4490, 4680);
            accu_timing_in_range(latter[arm], 4490, 4710);
            accu_timing_in_range(post[arm], 2, 5);
            accu_timing_in_range(successor[arm], dwell ? 22 : arm ? 48 : 24, dwell ? 29 : arm ? 56 : 30);
        }
        accu_timing_in_range(post[1] - post[0], -2, 2);
        accu_timing_in_range(successor[1] - successor[0], dwell ? -2 : 21, dwell ? 2 : 28);
        accu_timing_in_range(latter[1] - latter[0], dwell ? -4 : passing ? 23 : 10,
                             dwell ? 7 : passing ? 44 : 24);
    }
}

#include "dcache_dirty_train_crossing.inc"
#include "dcache_dirty_train_mixed.inc"
#include "dcache_dirty_train_rows.inc"
#include "dcache_dirty_allocation_cut.inc"

static DSV_CODE void dpt_test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() < 0x700000) {
        accu_skip(result, get_tv_type() != TV_NTSC ? ACCU_SKIP_TV_REGION : ACCU_SKIP_EXPANSION);
        return;
    }
    const unsigned profile = accu_test_argument();
    if (profile == DPM_ACTIVE_SCOPE) {
        dpm_active_test(result);
        return;
    }
    if (profile == DPB_SCOPE) {
        dpb_test(result);
        return;
    }
    if (profile == DPR_SCOPE) {
        dpr_test(result);
        return;
    }
    if (profile == DPM_SCOPE) {
        dpm_test(result);
        return;
    }
    if (profile >= DPX_SCOPE && profile <= DPE_SCOPE) {
        dpx_test(result, profile);
        return;
    }
    const uint32_t start = TICKS_READ();
    if (!accu_probe_claim_ai_video(result))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    struct dpt_packet *const p = (void *)ACCU_SCRATCH(probe_packet);
    uint32_t *const code = (void *)ACCU_SCRATCH(cache_probe_arena);
    uint32_t *const screen = &regions[0].words[SCREEN_OFFSET / 4];
    const bool full = accu_test_argument() != 0;
    memset(p, 0, offsetof(struct dpt_packet, row));
    p->magic = DPT_MAGIC;
    p->version = 1;
    p->stride = sizeof(struct dpt_row);
    p->full = full;
    p->expected = full ? DPT_ROWS : 8;
    p->target = DPT_TARGET;
    p->victim = DPT_VICTIM;
    p->sink = DSV_SINK_PHYS;
    p->origin = PhysicalAddr(screen);
    p->code = (uintptr_t)code;
    p->loop = p->code + 4 * (dpt_loop - dpt_image);
    p->post_pc = p->code + 4 * (dpt_post_slots - dpt_image);
    p->wait_pc = p->code + 4 * (dpt_wait_slot - dpt_image);
    p->successor = p->code + 4 * (dpt_successor - dpt_image);
    const uint32_t scan_hash = dws_fill_scanout(screen);
    if (drain_empty_ai() && configure_vi_at(p->initial_vi, p->origin))
        dpt_collect(p, code, start);
    else
        p->flags |= BAD_DEVICE;
    if (p->complete != p->expected)
        p->flags |= BAD_EDGE;
    if (dws_scanout_hash(screen) != scan_hash)
        p->flags |= BAD_DATA;
    if (!p->flags)
        dpt_score(p);
    p->elapsed = TICKS_READ() - start;
    const size_t bytes = offsetof(struct dpt_packet, row) + p->complete * sizeof(struct dpt_row);
    data_cache_hit_writeback(p, bytes);
    accu_probe_capture(DPT_ID, p, bytes);
    accu_exact(result, p->flags, 0);
}

static const struct accu_parameter_range dpt_ranges[] = {
    {1, DPB_SCOPE, 1, "Dirty allocation train"},
    {DPM_ACTIVE_SCOPE, DPM_ACTIVE_SCOPE, 1, "Dirty donor transitions during active scanout"},
};
static const struct accu_parameters dpt_parameters = {
    .ranges = dpt_ranges, .range_count = sizeof dpt_ranges / sizeof *dpt_ranges,
};
const struct accu_test_meta accu_meta_2843 = {.parameters = &dpt_parameters};
