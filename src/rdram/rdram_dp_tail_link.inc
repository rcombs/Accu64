/* Read an untouched SP DMEM word while the DPC returns a clipped list.
   SP runs the resident sham; its RD_LEN is annulled in every visit. A
   late dry RSP slot keeps the CPU latency sweep free of local reads. */
enum { DLK_ID = 4135, DLK_MAGIC = 0x444c4b31, DLK_TRAIN_FIRST = 11, DLK_LAST_PROFILE = 12 }; /* DLK1 */
enum dlk_owner { DLK_PARKED, DLK_140, DLK_141, DLK_149, DLK_150, DLK_FULL };
static const struct crb_owner_window dlk_windows[] = {
    {0, CRB_OWNER_AGE}, {140 * 8, CRB_OWNER_AGE}, {141 * 8, CRB_OWNER_AGE},
    {149 * 8, CRB_OWNER_AGE}, {150 * 8, CRB_OWNER_AGE}, {TRAIN_BYTES, CRB_OWNER_AGE},
};
static const uint8_t dlk_commands[] = {CRB_NOP, DLK_DMEM, CRB_VI, CRB_MI};

/* BEGIN DLK1 SCORE */
static unsigned dlk_close(const struct crb_key *k)
{
    /* The rates of both clock domains are unchanged. Use the CPU issue
       residue for the parked floor and the actual qualified issue clocks
       for the extra close time. DMEM and VI have different leading cuts. */
    static const uint8_t floor[][6] = {
        [CRB_NOP] = {2, 1, 2, 1, 2, 1},
        [CRB_VI] = {24, 25, 24, 23, 24, 23},
        [CRB_MI] = {14, 13, 12, 13, 14, 13},
        [DLK_DMEM] = {30, 31, 30, 29, 30, 29},
    };
    static const uint8_t dmem[78] = {
        [7] = 2, [8] = 2, [9] = 2,
        [18] = 4, [19] = 2, [20] = 2, [21] = 2,
        [46] = 4, [47] = 4, [48] = 2, [57] = 6, [58] = 4, [59] = 4, [60] = 2,
    };
    static const uint8_t vi[78] = {
        [13] = 2, [14] = 2, [15] = 4, [16] = 4, [17] = 4, [18] = 4, [19] = 2, [20] = 2, [21] = 2,
        [52] = 4, [53] = 4, [54] = 2, [55] = 2, [56] = 2, [57] = 6, [58] = 4, [59] = 4, [60] = 2,
    };
    const unsigned clock = cgr_cpu_clock(k);
    unsigned extra = 0;
    if (k->owner > DLK_140) {
        const unsigned offset = clock - 2730;
        const unsigned phase = k->owner == DLK_FULL ? offset % 78 : offset;
        if (phase < COUNT(dmem) && (k->owner == DLK_FULL || phase <= 21)) {
            if (k->command == DLK_DMEM)
                extra = dmem[phase];
            else if (k->command == CRB_VI)
                extra = vi[phase];
        }
    }
    return floor[k->command][clock % 6] + extra;
}

static unsigned dlk_cursor(const struct crb_key *k)
{
    const unsigned end = dlk_windows[k->owner].bytes / 8;
    unsigned qword = 140;
    if (k->observer == DLK_BEFORE) {
        qword = k->slot == 8 ? 134 : 130;
    } else {
        const unsigned clock = cgr_cpu_clock(k);
        const bool dmem = k->command == DLK_DMEM;
        const bool early = (dmem || k->command == CRB_VI) && clock == 2745;
        const bool moves_first = (dmem || k->command == CRB_VI) && clock >= 2746 && clock <= 2747;
        if (k->slot == 3 || k->slot == 4) {
            qword += k->slot == 4;
            if (dmem && clock >= 2737 && clock <= 2739)
                ++qword;
            if (dmem && clock == 2740)
                qword += 2;
            if (dmem && clock == 2744)
                qword += 3;
            if (k->slot == 4 && ((dmem && clock == 2736) || moves_first || early))
                --qword;
        }
        if (k->slot == 12) {
            const bool advances = dmem && (clock == 2738 || clock == 2744);
            qword = moves_first ? 147 : early ? 148 : advances ? 150 : 149;
        }
        if (k->slot == 30) {
            qword = moves_first || (dmem && clock == 2775) ? 150 : 151;
            if (dmem && clock == 2738)
                qword = 152;
        }
    }
    return end < qword ? end : qword;
}

static const uint8_t dlk_train_qwords[] = {1, 11, 71, 131, 141, 151};
static const uint16_t dlk_train_first[][COUNT(dlk_train_qwords)] = {
    [DLK_TRAIN_CPU] = {0, 0, 0, 263, 289, 315},
    [DLK_TRAIN_CPU_LATE] = {0, 0, 0, 199, 225, 251},
    [DLK_TRAIN_SP] = {37, 63, 219, 375, 401, 427},
    [DLK_TRAIN_SP_EARLY] = {53, 79, 235, 391, 417, 443},
};

static unsigned dlk_grade_train(const struct crb_row *r)
{
    const struct crb_key *const k = &r->key;
    const struct tc_trace *const t = &r->time;
    if (t->pi.hi - t->pi.lo != 3 || t->sp.hi - t->sp.lo != 3)
        return BAD_PHASE;
    if (crb_close(r) != 1)
        return BAD_TIMING;
    if (k->observer == DLK_TRAIN_DRY) {
        /* Two measured BREAK cuts bracket local time from clear-HALT.
           The earlier release arms share the same separate phase band. */
        const unsigned lower = 3 * k->slot / 4 + (k->delay < DLK_TRAIN_SP ? 9 : 13);
        return t->marker.lo - t->sp.lo != lower || t->marker.hi - t->marker.lo != 7 ? BAD_PHASE : 0;
    }
    if (k->owner == DLK_PARKED)
        return r->local == OWNER_LIST ? 0 : BAD_DP;
    for (unsigned i = 0; i < COUNT(dlk_train_qwords); ++i) {
        const unsigned edge = dlk_train_first[k->delay][i];
        if (edge && k->slot >= edge - 1 && k->slot <= edge + 1) {
            const unsigned cursor = dlk_train_qwords[i] + k->slot - edge;
            return r->local == OWNER_LIST + 8 * cursor ? 0 : BAD_DP;
        }
    }
    return BAD_SETUP;
}

static unsigned dlk_grade(const struct crb_row *r)
{
    const struct crb_key *const k = &r->key;
    const struct tc_trace *const t = &r->time;
    if (t->pi.hi - t->pi.lo != 3 || t->sp.hi - t->sp.lo != 3)
        return BAD_PHASE;
    if (k->observer == CRB_OFFER && k->age == CRB_ISOLATED &&
        (t->marker.lo - t->open[2] != 1382u + k->release_shift || t->marker.hi - t->marker.lo != 7))
        return BAD_PHASE;
    if (k->observer == DLK_QUIET && crb_close(r) != dlk_close(k))
        return BAD_TIMING;
    if ((k->observer == DLK_BEFORE || k->observer == CRB_CURSOR) &&
        r->local != OWNER_LIST + 8 * dlk_cursor(k))
        return BAD_DP;
    return 0;
}
/* END DLK1 SCORE */

static void dlk_add(struct crb_packet *p, unsigned owner, unsigned clock, unsigned tap, unsigned slot,
                    unsigned command, unsigned release_shift)
{
    struct crb_key *const key = crb_add(p, owner, 0, command, tap, (clock - 4) / 2,
                                        clock & 1 ? 0 : -1, slot, 3);
    if (key)
        key->release_shift = release_shift;
}

static void dlk_tap(struct crb_packet *p, unsigned owner, unsigned clock, unsigned tap, unsigned slot)
{
    for (unsigned i = 0; i < COUNT(dlk_commands); ++i)
        dlk_add(p, owner, clock, tap, slot, dlk_commands[i], 0);
}

static void dlk_launch(struct crb_packet *p, unsigned owner)
{
    /* The independent no-access witness polls before the RSP marker.
       A later read can delay CPU observation of an already raised Cause. */
    crb_add(p, owner, 0, CRB_NOP, CRB_OFFER, CRB_ISOLATED, 0, DLK_LATE_SLOT, 3);
}

static void dlk_current(struct crb_packet *p, unsigned owner)
{
    static const uint16_t clocks[] = {2747, 2748, 2751, 2752, 2775, 2776, 2778, 2779, 2787, 2791};
    static const uint8_t after[] = {2, 3, 4, 12, 30};
    dlk_launch(p, owner);
    for (unsigned i = 0; i < COUNT(clocks); ++i) {
        for (unsigned c = 0; c < 2; ++c) {
            const unsigned command = dlk_commands[c];
            if (clocks[i] == 2748 || clocks[i] == 2776 || clocks[i] == 2787)
                dlk_add(p, owner, clocks[i], CRB_OFFER, DLK_LATE_SLOT, command, 0);
            for (unsigned offset = 8; offset <= 24; offset += 8)
                dlk_add(p, owner, clocks[i], DLK_BEFORE, offset, command, 0);
            for (unsigned j = 0; j < COUNT(after); ++j)
                dlk_add(p, owner, clocks[i], CRB_CURSOR, after[j], command, 0);
        }
    }
    static const uint16_t first[] = {2736, 2737, 2739, 2740};
    for (unsigned i = 0; i < COUNT(first); ++i) {
        for (unsigned c = 0; c < 2; ++c) {
            const unsigned command = dlk_commands[c];
            dlk_add(p, owner, first[i], DLK_BEFORE, 16, command, 0);
            dlk_add(p, owner, first[i], DLK_BEFORE, 8, command, 0);
            dlk_add(p, owner, first[i], CRB_CURSOR, 3, command, 0);
            dlk_add(p, owner, first[i], CRB_CURSOR, 4, command, 0);
        }
    }
    static const uint16_t vi[] = {2743, 2745, 2748, 2787};
    for (unsigned i = 0; i < COUNT(vi); ++i) {
        dlk_add(p, owner, vi[i], DLK_BEFORE, 8, CRB_VI, 0);
        dlk_add(p, owner, vi[i], CRB_CURSOR, 4, CRB_VI, 0);
        dlk_add(p, owner, vi[i], CRB_CURSOR, 12, CRB_VI, 0);
    }
}

static void dlk_shift_release(struct crb_packet *p, unsigned owner)
{
    /* Move the SP sham's local offer slot beyond both CPU read clusters while
       preserving the absolute DPC and CPU clocks and the RSP program. */
    struct crb_key *const marker = crb_add(p, owner, 0, CRB_NOP, CRB_OFFER, CRB_ISOLATED,
                                           0, DLK_LATE_SLOT, 3);
    if (marker)
        marker->release_shift = 48;
    for (unsigned clock = 2736; clock <= 2793; ++clock) {
        if (clock > 2753 && clock < 2773)
            continue;
        for (unsigned c = 0; c < COUNT(dlk_commands); ++c)
            dlk_add(p, owner, clock, DLK_QUIET, DLK_LATE_SLOT, dlk_commands[c], 48);
    }
}

static void dlk_edge_history(struct crb_packet *p, unsigned owner)
{
    static const uint16_t clocks[] = {2738, 2746, 2747, 2748, 2749, 2750, 2751, 2752};
    static const uint8_t after[] = {2, 3, 4, 12, 30};
    dlk_launch(p, owner);
    for (unsigned i = 0; i < COUNT(clocks); ++i) {
        for (unsigned c = 0; c < 3; ++c) {
            const unsigned command = dlk_commands[c];
            for (unsigned offset = 8; offset <= 24; offset += 8)
                dlk_add(p, owner, clocks[i], DLK_BEFORE, offset, command, 0);
            for (unsigned j = 0; j < COUNT(after); ++j)
                dlk_add(p, owner, clocks[i], CRB_CURSOR, after[j], command, 0);
        }
    }
    /* Two clean-candidate issue sites between the two delay clusters.
       Compare them with the separately captured cursor-changing flanks. */
    for (unsigned clock = 2744; clock <= 2745; ++clock) {
        for (unsigned c = 0; c < 2; ++c) {
            const unsigned command = dlk_commands[c];
            dlk_add(p, owner, clock, DLK_BEFORE, 8, command, 0);
            dlk_add(p, owner, clock, CRB_CURSOR, 3, command, 0);
            dlk_add(p, owner, clock, CRB_CURSOR, 4, command, 0);
            dlk_add(p, owner, clock, CRB_CURSOR, 12, command, 0);
        }
    }
}

static void dlk_train_add(struct crb_packet *p, unsigned mode, unsigned owner, unsigned tap, unsigned slot)
{
    crb_add(p, owner, 0, CRB_NOP, tap, DLK_TRAIN_NOP, 0, slot, mode);
}

static void dlk_train_schedule(struct crb_packet *p, bool compact)
{
    for (unsigned mode = 0; mode < COUNT(dlk_train_phases); ++mode) {
        for (unsigned slot = 96; slot <= (compact ? 96u : 128u); slot += 32) {
            dlk_train_add(p, mode, DLK_PARKED, DLK_TRAIN_DRY, slot);
            dlk_train_add(p, mode, DLK_FULL, DLK_TRAIN_DRY, slot);
        }
        if (!compact)
            dlk_train_add(p, mode, DLK_PARKED, DLK_TRAIN_CURSOR, 192);
        for (unsigned i = 0; i < COUNT(dlk_train_qwords); ++i) {
            const unsigned edge = dlk_train_first[mode][i];
            if (!edge || (compact && dlk_train_qwords[i] != 1 && dlk_train_qwords[i] != 141))
                continue;
            for (unsigned slot = edge - 1; slot <= edge + !compact; ++slot)
                dlk_train_add(p, mode, DLK_FULL, DLK_TRAIN_CURSOR, slot);
        }
    }
}

static void dlk_schedule(struct crb_packet *p)
{
    if (p->profile >= DLK_TRAIN_FIRST) {
        dlk_train_schedule(p, false);
        return;
    }
    for (unsigned owner = DLK_PARKED; owner <= DLK_FULL; ++owner) {
        if (p->profile == 1 || p->profile == 2) {
            if (owner == DLK_PARKED || owner == DLK_FULL) {
                dlk_launch(p, owner);
                for (unsigned clock = 2730; clock <= 2879; ++clock)
                    dlk_tap(p, owner, clock, DLK_QUIET, DLK_LATE_SLOT);
            }
        } else if (p->profile == 3 || p->profile == 4) {
            if (owner != DLK_PARKED) {
                dlk_launch(p, owner);
                for (unsigned clock = 2736; clock <= 2799; ++clock)
                    dlk_tap(p, owner, clock, DLK_QUIET, DLK_LATE_SLOT);
            }
        } else if (p->profile >= 9) {
            dlk_edge_history(p, owner);
        } else if (p->profile >= 7) {
            dlk_shift_release(p, owner);
        } else if (p->profile) {
            dlk_current(p, owner);
        } else {
            static const uint16_t clocks[] = {2737, 2743, 2747, 2748, 2751, 2752, 2776, 2787, 2791};
            dlk_launch(p, owner);
            for (unsigned i = 0; i < COUNT(clocks); ++i)
                dlk_tap(p, owner, clocks[i], DLK_QUIET, DLK_LATE_SLOT);
            if (owner == DLK_140 || owner == DLK_141 || owner == DLK_FULL) {
                for (unsigned clock = 2747; clock <= 2748; ++clock) {
                    for (unsigned c = 0; c < 2; ++c) {
                        const unsigned command = dlk_commands[c];
                        dlk_add(p, owner, clock, DLK_BEFORE, 8, command, 0);
                        dlk_add(p, owner, clock, CRB_CURSOR, 4, command, 0);
                        dlk_add(p, owner, clock, CRB_CURSOR, 12, command, 0);
                    }
                }
            }
        }
    }
    /* Append the straight-line RSP image after the original Default
       visits. Both reciprocal profiles use only the new image. */
    if (!p->profile)
        dlk_train_schedule(p, true);
}

static void dlk_report(struct accu_result *result, struct crb_packet *p)
{
    if (result->kind == ACCU_FAULT)
        return;
    for (unsigned i = 0; i < p->count; ++i) {
        struct crb_row *const r = &p->rows[i];
        if (!r->flags)
            r->flags = dlk_train_observer(&r->key) ? dlk_grade_train(r) : dlk_grade(r);
        p->flags |= r->flags;
    }
    accu_exact(result, p->flags, 0);
}

static void dp_tail_link(struct accu_result *result)
{
    static const struct crb_scope scope = {
        .id = DLK_ID, .magic = DLK_MAGIC, .last_profile = DLK_LAST_PROFILE, .shift_rsp = true, .dmem_operand = true,
        .windows = dlk_windows, .schedule = dlk_schedule, .report = dlk_report,
    };
    crb_run(result, &scope);
}

static const struct accu_parameter_range dlk_ranges[] = {
    {1, 2, 1, "Parked and full-train CPU read sweep"},
    {3, 4, 1, "Clipped-tail CPU read sweep"},
    {5, 6, 1, "Independent CURRENT and launch-marker witnesses"},
    {7, 8, 1, "CPU return sweep with SP release moved 48 Count"},
    {9, 10, 1, "Independent CURRENT witnesses at both response-window edges"},
    {DLK_TRAIN_FIRST, DLK_LAST_PROFILE, 1, "Long-train CURRENT anchored to CPU or local SP END"},
};
static const struct accu_parameters dlk_parameters = {.ranges = dlk_ranges, .range_count = COUNT(dlk_ranges)};
const struct accu_test_meta accu_meta_4135 = {.parameters = &dlk_parameters};
