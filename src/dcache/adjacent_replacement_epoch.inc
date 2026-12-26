/* The VI clock runs from the first visit to the last. The sampler
   programs only a future compare and acknowledges the previous VI
   interrupt. Waiting on Cause avoids a read during the launch aperture. */
static void epoch_plan(struct epoch_row *s, unsigned cell, bool reverse)
{
    *s = (struct epoch_row){.walk.walk = {.pass = reverse, .stride = LINE}};
    struct row *const r = &s->walk.walk;
    if (cell < EPOCH_AGES * EPOCH_ARMS) {
        const unsigned age = cell / EPOCH_ARMS, arm = cell % EPOCH_ARMS;
        if (arm == 5) {
            /* The estimate places the probe near the next line only.
               Actual marker timestamps and BANK observations do the fit. */
            s->walk.delay = 5958 - 2 * ADR_EPOCH_LEAD + (int)(31 * age % EPOCH_AGES) - 36;
            s->kind = EPOCH_MARKER | (age % 5 == 0 ? EPOCH_HOLDOUT : 0);
            r->length = 1;
            r->state = HIT;
        } else {
            s->walk.delay = age;
            r->state = arm != 4 ? DIRTY : CLEAN;
            r->length = arm == 4 ? 80 : 79 + arm;
        }
    } else if ((cell -= EPOCH_AGES * EPOCH_ARMS) < EPOCH_QUIET) {
        s->walk.delay = -216 + (int)(cell % 6);
        r->length = 79 + cell / 6;
        r->state = DIRTY;
    } else {
        cell -= EPOCH_QUIET;
        s->walk.delay = 32 * (cell / 6) + cell % 6;
        r->length = ADR_LINES;
        r->state = DIRTY;
        s->kind = EPOCH_HOLDOUT;
    }
}

static void epoch_visit(struct epoch_row *s, struct admission_row *admission)
{
    struct row *const r = &s->walk.walk;
    const bool marker = s->kind & EPOCH_MARKER;
    if (admission) {
        LIVE.admission_mode = s->kind & ADMISSION_STOPPED ? 0 : 2;
        LIVE.admission_mask = !!(s->kind & ADMISSION_STATUS);
        memset(LIVE.mask_before, 0, sizeof LIVE.mask_before);
        __asm__ volatile("move %0,$sp" : "=r"(admission->sp));
    }
    LIVE.length = r->length;
    LIVE.launch_age = s->walk.delay;
    LIVE.marker = marker;
    prepare(r);
    void (*const run)(const volatile void *, struct live *, unsigned, unsigned) = (void *)ADR_CODE;
    run(marker ? (const volatile void *)ri_refresh : (const volatile void *)ADR_DEMAND, &LIVE, LINE, 0);

    if (admission) {
        admission->control = vi[0];
        memcpy(admission->control_edge, LIVE.control_edge, sizeof admission->control_edge);
        memcpy(admission->mask_before, LIVE.mask_before, sizeof admission->mask_before);
        memcpy(admission->mask_after, LIVE.mask_after, sizeof admission->mask_after);
    }
    /* These reads come after both close brackets and the tag snapshots.
       Keep their real line labels. A poll can miss an opportunity. */
    uint32_t poll_end;
    observe_bank(&s->walk, &poll_end);
    memcpy(s->walk.ri_before, LIVE.ri_before, sizeof s->walk.ri_before);
    s->compare = LIVE.compare;
    s->arm_beam = LIVE.arm_beam;
    memcpy(s->arm_count, LIVE.arm_count, sizeof s->arm_count);
    memcpy(s->arm_cause, LIVE.arm_cause, sizeof s->arm_cause);
    const unsigned offset = 2 * ADR_EPOCH_LEAD + LIVE.launch_age;
    r->phase = (2 * ((LIVE.edge[1] - PACKET.phase_origin) % 3) + offset) % PHASES;
    /* The code opens at the planned half-slot relative to the positive
       Cause poll. The physical BANK bracket is independently recorded. */
    r->flags = inspect(r, PACKET.phase_origin, r->phase, false, NULL, true, marker);
    retain_row(r, false);
    if (marker) {
        memcpy(s->marker_pre, LIVE.marker_pre, sizeof s->marker_pre);
        r->taps[0] = ADR_CODE + 4 * (adr_epoch_preload - adr_image);
        r->taps[1] = poll_end;
        if (s->marker_pre[0] - r->edge[1] - 2700 > 3 ||
            s->marker_pre[2] - s->marker_pre[0] > 32 ||
            r->stamp[2] - s->marker_pre[2] < 192 ||
            poll_end - s->walk.poll_start > 32 ||
            ((s->marker_pre[1] ^ s->walk.poll_ri) & ~RI_BANK))
            r->flags |= BAD_EDGE;
    }
    const unsigned beam = s->arm_beam & 0x3fe;
    /* The regular compare is three lines ahead. From the last lines it
       instead waits for compare 4 of the next field. At line 516 that
       can be seven lines, which still brackets the intended interrupt. */
    const unsigned arm_limit = beam < 516 ? 10000 : 23000;
    if (s->compare != (beam < 516 ? beam + 6 : 4) ||
        s->arm_count[1] - s->arm_count[0] > 64 ||
        r->edge[1] - s->arm_count[1] > arm_limit ||
        (s->arm_cause[0] & 0x400) || s->arm_cause[1] - s->arm_count[1] > 512 ||
        r->edge[1] - s->arm_cause[1] < 1024 ||
        !s->walk.edge_count || (s->walk.poll_ri ^ r->ri[1]) & ~RI_BANK)
        r->flags |= BAD_EDGE;
    uint32_t ri = s->walk.poll_ri;
    for (unsigned i = 0; i < s->walk.edge_count; ++i) {
        const struct bank_edge *const edge = &s->walk.bank[i];
        if ((ri ^ edge->ri) != RI_BANK || edge->hi - edge->lo > 128)
            r->flags |= BAD_EDGE;
        ri = edge->ri;
    }
}

static bool install_epoch(bool admission)
{
    /* Install the alternate anchor and extend the in-image I-cache warm
       pass. Neither patch changes any instruction in the timed loop. */
    const unsigned bytes = admission ? ADR_ADMISSION_BYTES : ADR_EPOCH_BYTES;
    accu_install_code((void *)(ADR_CODE + ADR_BYTES), adr_epoch, bytes - ADR_BYTES);
    const uint32_t warm = (adr_warm_limit[0] & 0xffff0000u) | bytes;
    const uint32_t dispatch = 0x10000000u | (uint16_t)(adr_epoch - adr_anchor_dispatch - 1);
    accu_install_code((void *)(uintptr_t)(ADR_CODE + 4 * (adr_warm_limit - adr_image)), &warm, 4);
    accu_install_code((void *)(uintptr_t)(ADR_CODE + 4 * (adr_anchor_dispatch - adr_image)), &dispatch, 4);
    patch(LINE, 0);

    return 4 * (adr_epoch_end - adr_image) == ADR_EPOCH_BYTES &&
           accu_vi_start_scanout(2, 0, EMPTY_WINDOW);
}

static void measure_epoch(bool reverse)
{
    if (!install_epoch(false)) {
        PACKET.flags |= BAD_SETUP;
        return;
    }
    for (unsigned i = 0; i < EPOCH_CELLS; ++i) {
        struct epoch_row row;
        epoch_plan(&row, reverse ? EPOCH_CELLS - 1 - i : i, reverse);
        epoch_visit(&row, NULL);
        PACKET.epoch[PACKET.complete++] = row;
        PACKET.flags |= row.walk.walk.flags;
    }
    if (vi[0] != 2 || vi[6] != 525 || vi[7] != 3093 || vi[8] != 0x0c150c15 ||
        vi[9] || vi[10] != EMPTY_WINDOW)
        PACKET.flags |= BAD_DEVICE;
}

enum { EPOCH_SCALE = 4096, EPOCH_LINE_CPU = 5958 * EPOCH_SCALE + 3 * EPOCH_SCALE / 8 };
enum { EPOCH_OBSERVE, EPOCH_EXACT_QUIET, EPOCH_EXACT_HIGH, EPOCH_EXACT_LOW, EPOCH_EXACT_EARLY };

static bool epoch_lines(uint32_t lines[EPOCH_CELLS])
{
    unsigned field = 0;
    lines[0] = PACKET.epoch[0].compare;
    for (unsigned i = 1; i < PACKET.complete; ++i) {
        const struct epoch_row *const a = &PACKET.epoch[i - 1], *const b = &PACKET.epoch[i];
        const unsigned clocks = 2 * (b->walk.walk.edge[1] - a->walk.walk.edge[1]);
        /* The nominal ratio only disambiguates nearby ordinal labels.
           The fitter below uses the observed Count intervals. */
        const unsigned steps = (clocks + 1490) / 2979;
        const int labels = (int)b->compare - (int)a->compare;
        const int field_length = (int)steps - labels;
        if (!steps || steps >= 100 || (unsigned)((int)clocks - 2979 * (int)steps + 128) > 256)
            return false;
        if (labels < 0 && field_length >= 520 && field_length <= 530) {
            if (field && field != field_length)
                return false;
            field = field_length;
        } else if (labels != (int)steps) {
            return false;
        }
        lines[i] = lines[i - 1] + steps;
    }
    return field != 0;
}

static int64_t epoch_clock(uint32_t t)
{
    return (int64_t)(t - PACKET.phase_origin) * 2 * EPOCH_SCALE;
}

static bool epoch_rate(const uint32_t lines[EPOCH_CELLS], int64_t rate[2])
{
    rate[0] = 0;
    rate[1] = INT32_MAX;
    /* Use independent, distant training endpoints to bound the shared
       rate. Integer division rounds the rate outward. */
    for (unsigned i = 0; i < PACKET.complete / 2; ++i) {
        const unsigned j = PACKET.complete - 1 - i;
        const struct epoch_row *const a = &PACKET.epoch[i], *const b = &PACKET.epoch[j];
        if ((a->kind | b->kind) & EPOCH_HOLDOUT)
            continue;
        const int64_t lo = epoch_clock(b->walk.walk.edge[0]) -
                           epoch_clock(a->walk.walk.edge[1]) - EPOCH_SCALE;
        const int64_t hi = epoch_clock(b->walk.walk.edge[1]) + EPOCH_SCALE -
                           epoch_clock(a->walk.walk.edge[0]);
        const int64_t steps = lines[j] - lines[i];
        const int64_t low = lo / steps, high = (hi + steps - 1) / steps;
        if (low > rate[0])
            rate[0] = low;
        if (high < rate[1])
            rate[1] = high;
    }
    return rate[0] > 0 && rate[0] <= rate[1];
}

static bool epoch_aperture(const uint32_t lines[EPOCH_CELLS], const int64_t rate[2],
                           unsigned i, int64_t age[2])
{
    const struct row *const r = &PACKET.epoch[i].walk.walk;
    int64_t lo = INT64_MIN, hi = INT64_MAX;
    const unsigned first = i > 16 ? i - 16 : 0;
    const unsigned end = i + 17 < PACKET.complete ? i + 17 : PACKET.complete;
    for (unsigned j = first; j < end; ++j) {
        const struct epoch_row *const a = &PACKET.epoch[j];
        if (j == i || a->kind & EPOCH_HOLDOUT)
            continue;
        const int steps = (int)lines[i] + 2 - (int)lines[j];
        const int64_t lower = epoch_clock(a->walk.walk.edge[0]) + steps * rate[steps < 0];
        const int64_t upper = epoch_clock(a->walk.walk.edge[1]) + EPOCH_SCALE + steps * rate[steps >= 0];
        if (lower > lo)
            lo = lower;
        if (upper < hi)
            hi = upper;
    }
    const int64_t opening = epoch_clock(r->stamp[2]) + EPOCH_SCALE * (r->phase & 1);
    /* Normalize time remaining to the next observed VI opportunity
       using the measured rate. The constant is the coordinate origin
       of the qualified shelves, in CPU clocks per line. */
    age[0] = opening - hi + EPOCH_LINE_CPU;
    age[1] = opening - lo + EPOCH_LINE_CPU;
    return lo <= hi;
}

static void score_epoch(struct accu_result *result)
{
    uint32_t lines[EPOCH_CELLS];
    int64_t rate[2];
    if (!epoch_lines(lines) || !epoch_rate(lines, rate)) {
        PACKET.flags |= BAD_EDGE;
        accu_exact(result, PACKET.flags, 0);
        return;
    }
    unsigned shelf[2] = {0};
    for (unsigned i = 0; i < PACKET.complete; ++i) {
        struct epoch_row *const s = &PACKET.epoch[i];
        const struct row *const r = &s->walk.walk;
        if (s->kind & EPOCH_MARKER)
            continue;
        int64_t age[2];
        if (!epoch_aperture(lines, rate, i, age)) {
            PACKET.flags |= BAD_EDGE;
            break;
        }
        s->age[0] = age[0];
        s->age[1] = age[1];
        const int cadence = r->state == DIRTY ? 141 : 75;
        const unsigned quiet = (78 + (r->length - 1) * cadence + r->phase % 3) / 2;
        if (r->state == CLEAN || s->walk.delay < 0 || r->length == 79) {
            s->grade = EPOCH_EXACT_QUIET;
            score_row(result, r, (struct range){quiet, quiet});
            continue;
        }
        /* The exact extra costs on both plateaus have the same rounding
           rule as the half-clock recurrence. Leave knee and ramp visits
           visible, since their aperture can admit a different cost. */
        const bool high_shelf = age[0] >= 403 * EPOCH_SCALE && age[1] <= 410 * EPOCH_SCALE;
        const bool low_shelf = age[0] >= 443 * EPOCH_SCALE && age[1] <= 463 * EPOCH_SCALE;
        const bool early = age[0] >= 386 * EPOCH_SCALE && age[1] <= 391 * EPOCH_SCALE;
        const unsigned rounding = (r->length & 1) == (r->phase % 3 == 1);
        unsigned extra;
        if (high_shelf && r->length < ADR_LINES) {
            ++shelf[0];
            s->grade = EPOCH_EXACT_HIGH;
            extra = 76 + rounding;
        } else if (low_shelf) {
            ++shelf[1];
            s->grade = EPOCH_EXACT_LOW;
            extra = 58 + rounding;
        } else if (early) {
            s->grade = EPOCH_EXACT_EARLY;
            extra = r->length == 80 ? 0 : 58 + rounding;
        } else {
            continue;
        }
        score_row(result, r, (struct range){quiet + extra, quiet + extra});
    }
    if (!shelf[0] || !shelf[1])
        PACKET.flags |= BAD_EDGE;
    if (PACKET.flags)
        accu_exact(result, PACKET.flags, 0);
}
