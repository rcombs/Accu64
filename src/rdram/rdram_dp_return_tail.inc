/* Change only the number of mapped NOPs offered on the same DPC END.
   Separate local word, BUSY and CURRENT visits preserve the one-tap path.
   The Cause marker has its own post-RD_LEN visit in both SP arms. */
enum {
    DRT_ID = 4134, DRT_MAGIC = 0x44525431, /* DRT1 */
    DRT_BASE_QWORDS = 140, DRT_ONE = 1, DRT_TRAIN = 7, DRT_LATE, DRT_SHIFTED,
    DRT_CROSS_FIRST = 11, DRT_CROSS_LAST = 12,
};
static const struct crb_owner_window drt_windows[] = {
    {8 * (DRT_BASE_QWORDS + 0), CRB_OWNER_AGE}, [DRT_ONE] = {8 * (DRT_BASE_QWORDS + 1), CRB_OWNER_AGE},
    {8 * (DRT_BASE_QWORDS + 2), CRB_OWNER_AGE}, {8 * (DRT_BASE_QWORDS + 5), CRB_OWNER_AGE},
    {8 * (DRT_BASE_QWORDS + 9), CRB_OWNER_AGE}, {8 * (DRT_BASE_QWORDS + 10), CRB_OWNER_AGE},
    {8 * (DRT_BASE_QWORDS + 11), CRB_OWNER_AGE},
    [DRT_TRAIN] = {TRAIN_BYTES, CRB_OWNER_AGE},
    [DRT_LATE] = {TRAIN_BYTES, CRB_OWNER_AGE + 12},
    [DRT_SHIFTED] = {TRAIN_BYTES, CRB_OWNER_AGE + 1},
    {TRAIN_BYTES, CRB_OWNER_AGE + 2}, {TRAIN_BYTES, CRB_OWNER_AGE + 3}, {TRAIN_BYTES, CRB_OWNER_AGE + 4},
};

/* BEGIN DRT1 SCORE */
static const uint8_t drt_tail_edges[] = {12, 21, 21, 21, 21, 22, 22, 22, 12};
static const struct {
    uint8_t edge[4], marker[2], offer[2];
} drt_phases[] = {
    /* Publication slots by SP step, then late marker masks in sham/active. */
    {{24, 23, 22, 21}, {0xc, 0xe}, {0x8, 0xc}}, /* 2184 */
    {{12, 24, 23, 22}, {0xc, 0xe}, {0x8, 0xc}}, /* 2185 */
    {{12, 12, 24, 23}, {0xc, 0xe}, {0x8, 0xc}}, /* 2186 */
    {{12, 12, 24, 23}, {0xc, 0xe}, {0x8, 0xc}}, /* 2187 */
    {{12, 12, 24, 23}, {0xe, 0xf}, {0xc, 0xe}}, /* 2188 */
    {{12, 12, 24, 23}, {0xf, 0xf}, {0xe, 0xf}}, /* 2189 */
    {{12, 12, 24, 23}, {0xf, 0xf}, {0xe, 0xf}}, /* 2190 */
    {{12, 12, 24, 23}, {0xf, 0xf}, {0xf, 0xf}}, /* 2191 */
    {{12, 12, 12, 12}, {0xc, 0xe}, {0x8, 0xc}}, /* 2192 */
    {{12, 12, 12, 12}, {0xc, 0xe}, {0x8, 0xc}}, /* 2193 */
};

/* Unshifted steps 4, 7 and release +3 Count at steps 0, 3. The
   same nominal issue offset need not give the same public sequence. */
static const struct {
    uint8_t edge[4], cursor[2][4], marker_late_sham, offer_late[2];
} drt_shifted[] = {
    {{21, 21, 21, 21}, {{150, 150, 150, 150}, {150, 150, 150, 150}}, 0, {0, 0}}, /* 2184 */
    {{21, 21, 21, 21}, {{150, 150, 150, 150}, {150, 150, 150, 150}}, 0, {0, 0}}, /* 2185 */
    {{22, 21, 23, 21}, {{149, 150, 148, 150}, {150, 150, 149, 150}}, 2, {0, 2}}, /* 2188 */
    {{22, 21, 24, 21}, {{149, 150, 147, 150}, {150, 150, 148, 150}}, 2, {2, 2}}, /* 2189 */
    {{12, 12, 12, 23}, {{143, 146, 145, 148}, {140, 140, 140, 149}}, 0, {0, 0}}, /* 2192 */
    {{12, 12, 12, 23}, {{143, 146, 145, 148}, {140, 140, 140, 149}}, 0, {0, 0}}, /* 2193 */
};

static unsigned drt_phase(const struct crb_key *k)
{
    return 2u * (drt_windows[k->owner].age - CRB_OWNER_AGE) + !k->owner_first;
}

static unsigned drt_steps_return(unsigned slot, unsigned first, unsigned limit)
{
    if (slot < first)
        return 0;
    const unsigned elapsed = slot - first + 1;
    return elapsed < limit ? elapsed : limit;
}

static unsigned drt_tail_cursor(const struct crb_key *k)
{
    const unsigned first = k->delay ? (k->dma ? 3 : 4) : (k->dma ? 28 : 7);
    unsigned qwords = DRT_BASE_QWORDS + drt_steps_return(k->slot, first, 10);
    if (k->delay && !k->dma)
        qwords += drt_steps_return(k->slot, 30, 3);
    const unsigned end = drt_windows[k->owner].bytes / 8;
    return qwords < end ? qwords : end;
}

static unsigned drt_phase_cursor(const struct crb_key *k, unsigned phase, unsigned edge)
{
    const unsigned step = k->delay;
    if (k->slot == 12) {
        if (k->dma && edge == 12)
            return 140;
        if (phase >= 8)
            return 140 + (step > 1 ? step - 1 : 0);
        const unsigned count = (phase < 2 ? 147 - phase : 145) + step + k->dma;
        return count < 150 ? count : 150;
    }
    if (k->slot == 30) {
        if (k->dma)
            return edge == 12 ? 143 : 150;
        const unsigned count = phase < 2 ? 149 - phase + step : 150;
        return count > 150 ? count : 150;
    }
    return 0;
}

static unsigned drt_local_grade(const struct crb_row *r, unsigned edge, unsigned cursor, unsigned marker)
{
    const struct crb_key *const k = &r->key;
    const struct tc_trace *const t = &r->time;
    if (t->pi.hi - t->pi.lo != 3 || t->sp.hi - t->sp.lo != 3 ||
        (marker && (t->marker.lo - t->open[2] != marker || t->marker.hi - t->marker.lo != 7)))
        return BAD_PHASE;
    const bool busy = k->dma && k->slot < edge;
    if (k->observer == CRB_WORD && r->local != (k->dma && !busy ? SP_HIGH : GUARD))
        return BAD_WORD;
    if (k->observer == CRB_BUSY && !!(r->local & SP_STATUS_DMA_BUSY) != busy)
        return BAD_SP;
    if (cursor && r->local != OWNER_LIST + 8 * cursor)
        return BAD_DP;
    return 0;
}

static unsigned drt_grade(const struct crb_row *r)
{
    const struct crb_key *const k = &r->key;
    unsigned edge = 12, cursor = 0, marker = 0;
    if (k->owner == DRT_LATE) {
        if (k->observer == CRB_OFFER)
            marker = 1382;
        if (k->observer == CRB_CURSOR) {
            if (k->slot == 4) marker = 1394;
            if (k->slot == 12) cursor = 140;
            if (k->slot == 28) cursor = k->dma ? 141 : 149;
            if (k->slot == 30) cursor = k->dma ? 143 : 150;
        }
    } else if (k->release_shift || k->delay > 3) {
        const unsigned i = 2 * ((drt_windows[k->owner].age - CRB_OWNER_AGE) / 2) + !k->owner_first;
        const unsigned arm = k->release_shift ? 2 + (k->delay == 3) : (k->delay == 7);
        edge = drt_shifted[i].edge[arm];
        if (k->observer == CRB_OFFER)
            marker = 1382 + 4 * ((drt_shifted[i].offer_late[k->dma] >> arm) & 1);
        if (k->observer == CRB_CURSOR && k->slot == 4)
            marker = 1394 + 4 * ((k->dma ? 0xa : drt_shifted[i].marker_late_sham) >> arm & 1);
        if (k->observer == CRB_CURSOR && k->slot == 12)
            cursor = drt_shifted[i].cursor[k->dma][arm];
    } else if (k->owner < DRT_TRAIN || (k->owner == DRT_TRAIN && !k->owner_first && (k->delay == 0 || k->delay == 3))) {
        if (k->delay)
            edge = drt_tail_edges[k->owner];
        if (k->observer == CRB_CURSOR) {
            cursor = drt_tail_cursor(k);
            if (k->slot == 4)
                marker = k->delay ? 1394 : 1390;
        }
        if (k->observer == CRB_OFFER)
            marker = k->delay ? 1382 : 1378;
    } else {
        const unsigned phase = drt_phase(k);
        edge = drt_phases[phase].edge[k->delay];
        if (k->observer == CRB_OFFER)
            marker = 1378 + 4 * ((drt_phases[phase].offer[k->dma] >> k->delay) & 1);
        if (k->observer == CRB_CURSOR) {
            cursor = drt_phase_cursor(k, phase, edge);
            if (k->slot == 4)
                marker = 1390 + 4 * ((drt_phases[phase].marker[k->dma] >> k->delay) & 1);
        }
    }

    return drt_local_grade(r, edge, cursor, marker);
}

static unsigned drt_cross_edge(const struct crb_key *k)
{
    /* Both probes at step 1 cross at 23 for the short tails and at
       24 with at least ten qwords. The full step-7 range crosses at 18. */
    const unsigned end = drt_windows[k->owner].bytes / 8;
    return k->delay == 7 ? 18 : 23 + (end >= 150);
}

static unsigned drt_cross_cursor(const struct crb_key *k)
{
    if (k->delay == 1) {
        const unsigned end = drt_windows[k->owner].bytes / 8;
        const unsigned limit = end < 150 ? end - DRT_BASE_QWORDS : 10;
        return DRT_BASE_QWORDS + drt_steps_return(k->slot, 6 - k->dma, limit);
    }
    /* At the first tap the active and sham cursors have already
       reached qwords 143 and 142. Only the sham continues at the late cuts. */
    if (!k->dma && k->slot >= 28)
        return k->slot == 28 ? 153 : 155;
    const unsigned cursor = 141 + k->dma + k->slot;
    return cursor < 150 ? cursor : 150;
}

static bool drt_cross_compact_key(const struct crb_key *k)
{
    return (k->owner == DRT_ONE && k->delay == 1) || (k->owner == DRT_TRAIN && k->delay == 7);
}

static unsigned drt_cross_grade(const struct crb_row *r)
{
    const struct crb_key *const k = &r->key;
    if (k->delay == 0 || k->delay == 3)
        return drt_grade(r);
    unsigned cursor = 0, marker = 0;
    if (k->observer == CRB_OFFER)
        marker = k->delay == 1 ? 1378 : 1382;
    if (k->observer == CRB_CURSOR) {
        cursor = drt_cross_cursor(k);
        if (k->slot == 4)
            marker = (k->delay == 1 ? 1390 : 1394) + 4 * k->dma;
    }
    return drt_local_grade(r, drt_cross_edge(k), cursor, marker);
}

static unsigned drt_visit_grade(const struct crb_row *r, unsigned profile)
{
    const bool cross = profile >= DRT_CROSS_FIRST || (!profile && drt_cross_compact_key(&r->key));
    return cross ? drt_cross_grade(r) : drt_grade(r);
}
/* END DRT1 SCORE */

static void drt_tap_at_release(struct crb_packet *p, unsigned owner, unsigned step, bool first,
                               unsigned observer, unsigned slot, unsigned release_shift)
{
    for (unsigned dma = 0; dma < 2; ++dma) {
        struct crb_key *const key = crb_add(p, owner, dma, CRB_NOP, observer, CRB_ISOLATED, 0, slot, step);
        if (key) {
            key->owner_first = first;
            key->release_shift = release_shift;
        }
    }
}

static void drt_tap(struct crb_packet *p, unsigned owner, unsigned step, bool first,
                    unsigned observer, unsigned slot)
{
    drt_tap_at_release(p, owner, step, first, observer, slot, 0);
}

static void drt_all_taps(struct crb_packet *p, unsigned owner, unsigned step,
                         const uint8_t *slots, unsigned count)
{
    drt_tap(p, owner, step, false, CRB_OFFER, 1);
    for (unsigned i = 0; i < count; ++i)
        for (unsigned tap = CRB_WORD; tap <= CRB_CURSOR; ++tap)
            drt_tap(p, owner, step, false, tap, slots[i]);
}

static void drt_tails(struct crb_packet *p)
{
    static const uint8_t slots[] = {
        2, 3, 4, 8, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 30, 32,
    };
    const unsigned step = p->profile <= 2 ? 3 : 0;
    for (unsigned owner = 0; owner <= DRT_TRAIN; ++owner)
        drt_all_taps(p, owner, step, slots, COUNT(slots));
    if (step == 0) {
        static const uint8_t late[] = {3, 4, 8, 11, 12, 21, 22, 27, 28, 30, 32};
        drt_all_taps(p, DRT_LATE, 3, late, COUNT(late));
    }
}

static void drt_anomaly(struct crb_packet *p)
{
    static const uint8_t words[] = {10, 11, 12, 18, 19, 20, 21, 22, 23, 24};
    static const uint8_t cursors[] = {1, 2, 3, 4, 8, 12, 20, 22, 28, 30, 32};
    const unsigned first_step = p->profile <= 6 ? 0 : 2;
    for (unsigned i = 0; i <= 4; ++i) {
        const unsigned owner = i ? DRT_SHIFTED + i - 1 : DRT_TRAIN;
        for (unsigned step = first_step; step < first_step + 2; ++step) {
            for (unsigned first = 0; first < 2; ++first) {
                drt_tap(p, owner, step, first, CRB_OFFER, 1);
                for (unsigned j = 0; j < COUNT(words); ++j) {
                    drt_tap(p, owner, step, first, CRB_WORD, words[j]);
                    drt_tap(p, owner, step, first, CRB_BUSY, words[j]);
                }
                for (unsigned j = 0; j < COUNT(cursors); ++j)
                    drt_tap(p, owner, step, first, CRB_CURSOR, cursors[j]);
            }
        }
    }
}

static void drt_release_controls(struct crb_packet *p)
{
    static const uint8_t owners[] = {DRT_TRAIN, DRT_SHIFTED + 1, DRT_SHIFTED + 3};
    static const uint8_t word_slots[] = {12, 21, 22, 23, 24};
    static const uint8_t cursor_slots[] = {4, 12, 20, 24, 28, 30};
    static const uint8_t steps[] = {0, 3, 4, 7};
    for (unsigned i = 0; i < COUNT(owners); ++i) {
        for (unsigned first = 0; first < 2; ++first) {
            for (unsigned shift = 0; shift <= 3; shift += 3) {
                for (unsigned j = 0; j < (shift ? 2 : COUNT(steps)); ++j) {
                    const unsigned owner = owners[i], step = steps[j];
                    drt_tap_at_release(p, owner, step, first, CRB_OFFER, 1, shift);
                    for (unsigned k = 0; k < COUNT(word_slots); ++k) {
                        drt_tap_at_release(p, owner, step, first, CRB_WORD, word_slots[k], shift);
                        drt_tap_at_release(p, owner, step, first, CRB_BUSY, word_slots[k], shift);
                    }
                    for (unsigned k = 0; k < COUNT(cursor_slots); ++k)
                        drt_tap_at_release(p, owner, step, first, CRB_CURSOR, cursor_slots[k], shift);
                }
            }
        }
    }
}

static void drt_tail_phase_cross(struct crb_packet *p)
{
    static const uint8_t arms[][2] = {
        {DRT_ONE, 1}, {3, 1}, {5, 1}, {DRT_TRAIN, 1},
        {DRT_TRAIN, 7}, {DRT_TRAIN, 3}, {DRT_TRAIN, 0},
    };
    static const uint8_t cursors[] = {1, 2, 3, 4, 5, 6, 7, 8, 12, 16, 20, 24, 28, 30};
    for (unsigned i = 0; i < COUNT(arms); ++i) {
        const unsigned owner = arms[i][0], step = arms[i][1];
        /* Keep the CPU END at clock 2185 and the SP release unshifted. */
        drt_tap(p, owner, step, false, CRB_OFFER, 1);
        for (unsigned slot = 11; slot <= 25; ++slot) {
            drt_tap(p, owner, step, false, CRB_WORD, slot);
            drt_tap(p, owner, step, false, CRB_BUSY, slot);
        }
        for (unsigned j = 0; j < COUNT(cursors); ++j)
            drt_tap(p, owner, step, false, CRB_CURSOR, cursors[j]);
    }
}

static void drt_compact_cross(struct crb_packet *p)
{
    static const uint8_t cursor_slots[][3] = {{4, 5, 6}, {1, 4, 12}};
    for (unsigned arm = 0; arm < COUNT(cursor_slots); ++arm) {
        const struct crb_key key = {.owner = arm ? DRT_TRAIN : DRT_ONE, .delay = arm ? 7 : 1};
        const unsigned edge = drt_cross_edge(&key);
        drt_tap(p, key.owner, key.delay, false, CRB_OFFER, 1);
        for (unsigned slot = edge - 1; slot <= edge; ++slot) {
            drt_tap(p, key.owner, key.delay, false, CRB_WORD, slot);
            drt_tap(p, key.owner, key.delay, false, CRB_BUSY, slot);
        }
        for (unsigned i = 0; i < COUNT(cursor_slots[arm]); ++i)
            drt_tap(p, key.owner, key.delay, false, CRB_CURSOR, cursor_slots[arm][i]);
    }
}

static void drt_schedule(struct crb_packet *p)
{
    if (p->profile >= DRT_CROSS_FIRST) {
        drt_tail_phase_cross(p);
    } else if (p->profile >= 9) {
        drt_release_controls(p);
    } else if (p->profile >= 5) {
        drt_anomaly(p);
    } else if (p->profile) {
        drt_tails(p);
    } else {
        static const uint8_t slots[] = {4, 11, 12, 21, 22, 28, 30};
        static const uint8_t opposite_owners[] = {0, DRT_TRAIN};
        for (unsigned owner = 0; owner <= DRT_TRAIN; ++owner) {
            const unsigned edge = drt_tail_edges[owner];
            drt_tap(p, owner, 3, false, CRB_OFFER, 1);
            for (unsigned slot = edge - 1; slot <= edge; ++slot) {
                drt_tap(p, owner, 3, false, CRB_WORD, slot);
                drt_tap(p, owner, 3, false, CRB_BUSY, slot);
            }
            drt_tap(p, owner, 3, false, CRB_CURSOR, 4);
            drt_tap(p, owner, 3, false, CRB_CURSOR, 12);
            drt_tap(p, owner, 3, false, CRB_CURSOR, 30);
        }
        for (unsigned i = 0; i < COUNT(opposite_owners); ++i) {
            static const uint8_t opposite[] = {4, 11, 12, 28, 30};
            drt_all_taps(p, opposite_owners[i], 0, opposite, COUNT(opposite));
        }
        drt_all_taps(p, DRT_LATE, 3, slots, COUNT(slots));
        const unsigned owner = DRT_SHIFTED + 1;
        for (unsigned first = 0; first < 2; ++first) {
            for (unsigned step = 0; step <= 3; ++step) {
                const unsigned edge = drt_phases[5 - first].edge[step];
                drt_tap(p, owner, step, first, CRB_OFFER, 1);
                for (unsigned slot = edge - 1; slot <= edge; ++slot) {
                    drt_tap(p, owner, step, first, CRB_WORD, slot);
                    drt_tap(p, owner, step, first, CRB_BUSY, slot);
                }
                drt_tap(p, owner, step, first, CRB_CURSOR, 4);
                drt_tap(p, owner, step, first, CRB_CURSOR, 12);
                drt_tap(p, owner, step, first, CRB_CURSOR, 30);
            }
        }
        drt_compact_cross(p);
    }
}

static void drt_report(struct accu_result *result, struct crb_packet *p)
{
    if (result->kind == ACCU_FAULT)
        return;
    for (unsigned i = 0; i < p->count; ++i) {
        struct crb_row *const r = &p->rows[i];
        if (!r->flags)
            r->flags = drt_visit_grade(r, p->profile);
        p->flags |= r->flags;
        crb_score(result, r);
    }
    accu_exact(result, p->flags, 0);
}

static void dp_return_tail(struct accu_result *result)
{
    static const struct crb_scope scope = {
        .id = DRT_ID, .magic = DRT_MAGIC, .last_profile = DRT_CROSS_LAST, .shift_rsp = true, .owner_phase = true,
        .windows = drt_windows, .schedule = drt_schedule, .report = drt_report,
    };
    crb_run(result, &scope);
}

static const struct accu_parameter_range drt_ranges[] = {
    {1, 2, 1, "Partial final DPC parcel at SP step 3"},
    {3, 4, 1, "Partial final DPC parcel at SP step 0 and later-END control"},
    {5, 6, 1, "Both END halves near +1092, SP steps 0 and 1"},
    {7, 8, 1, "Both END halves near +1092, SP steps 2 and 3"},
    {9, 10, 1, "Independently moved SP release at fixed END phases"},
    {DRT_CROSS_FIRST, DRT_CROSS_LAST, 1, "Matched SP offer steps across partial DPC tails"},
};
static const struct accu_parameters drt_parameters = {.ranges = drt_ranges, .range_count = COUNT(drt_ranges)};
const struct accu_test_meta accu_meta_4134 = {.parameters = &drt_parameters};
