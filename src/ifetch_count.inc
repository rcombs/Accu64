/* Shared setup and RI recovery belong to the UIF family. The measured
   instructions and their launcher are copied into fixed scratch indices. */
#define PUBLICATION_CODE(name) __attribute__((noipa, section(".text.accu64.after_scopes.final.3.zz_ifetch_count." #name)))

extern const uint32_t accu_count_publication_image[COUNT_IMAGE_BYTES / 4];
typedef void (*count_runner_t)(const void *, uint32_t, struct count_clocks *, unsigned);

_Static_assert(sizeof(struct count_clocks) == COUNT_CLOCK_BYTES &&
               offsetof(struct count_clocks, first) == COUNT_FIRST &&
               offsetof(struct count_clocks, after) == COUNT_TAG_AFTER,
               "Count publication assembly layout");
_Static_assert(sizeof(struct count_trial) == 120, "UCP1 wire layout");
_Static_assert((TARGET & 0xfff) + COUNT_IMAGE_BYTES <= 0x800, "Resident image fits its physical page");

static bool count_tag(uint32_t raw, bool valid)
{
    const uint32_t state = raw & 0xc0;
    return valid ? state == 0x80 && (raw & 0x0fffff00) == ((TARGET & 0x1ffff000) >> 4) : state == 0;
}

static PUBLICATION_CODE(visit) unsigned count_visit(struct count_trial *r,
                                                     unsigned mode, unsigned gap, unsigned phase)
{
    uint32_t image[COUNT_IMAGE_BYTES / 4];
    memcpy(image, accu_count_publication_image, sizeof image);
    image[8 + gap] = COUNT_EARLY_MOVE;
    code[-1] = GUARD;
    code[COUNT_IMAGE_BYTES / 4] = GUARD;
    accu_install_code((void *)TARGET, image, sizeof image);

    const uintptr_t entry = TARGET + COUNT_BODY_ENTRY + (mode == COUNT_UNCACHED ? 0x20000000u : 0);
    const count_runner_t run = (count_runner_t)(TARGET + COUNT_RUNNER);
    struct sample edge;
    if (!anchor(&edge, lines[0]))
        return BAD_EDGE;
    const uint32_t deadline = edge.edge_hi + COUNT_AGE;
    vi[0] = 0;
    fence();
    const uint32_t stopped = vi[0];
    const uint32_t before = *ri;
    if (stopped || !(before & RI_ENABLE)) {
        vi[0] = VI_CONTROL;
        fence();
        return stopped ? BAD_SETUP : BAD_REFRESH;
    }

    armed_refresh = before;
    const uint32_t pause = TICKS_READ();
    *ri = before & ~RI_ENABLE;
    fence();
    wait_for(TICKS_FROM_US(2));
    const uint32_t during = *ri;
    const uint32_t now = TICKS_READ();
    const bool ready = !(during & RI_ENABLE) && (int32_t)(deadline - now) >= 128;
    if (ready)
        run((const void *)entry, deadline, &r->clocks, (phase << 2) | mode);
    restore_refresh();
    const uint32_t resume = TICKS_READ();
    const uint32_t after = *ri;
    const uint32_t beam = vi[4];
    vi[0] = VI_CONTROL;
    fence();
    wait_for(TICKS_FROM_MS(45));

    r->edge = (struct vertical_edge){edge.edge_lo, edge.edge_hi, edge.previous, edge.current};
    r->deadline = deadline;
    r->stopped = stopped;
    r->beam_after = beam;
    r->before = before;
    r->during = during;
    r->after = after;
    r->pause = pause;
    r->resume = resume;
    r->recovery = TICKS_READ() - resume;
    ++report.recovery;
    if (!ready || ((after ^ before) & ~RI_BANK) ||
        ((during ^ before) & ~(RI_BANK | RI_ENABLE)) || resume - pause >= PAUSE_MAX)
        return BAD_REFRESH;

    unsigned differences = (code[-1] != GUARD) + (code[COUNT_IMAGE_BYTES / 4] != GUARD);
    for (unsigned i = 0; i < COUNT_IMAGE_BYTES / 4; ++i)
        differences += code[i] != image[i];
    report.guard_errors += differences;
    return differences ? BAD_CODE : 0;
}

static PUBLICATION_CODE(check) unsigned count_check(const struct count_trial *r, unsigned mode, unsigned gap)
{
    const struct count_clocks *const c = &r->clocks;
    const uint32_t start = c->outer[2], stop = c->outer[3];
    uint32_t cycles;
    if (!count_tag(c->before[0], true) || !count_tag(c->before[1], mode != COUNT_COLD_NEXT) ||
        !count_tag(c->after[0], true) || !count_tag(c->after[1], true))
        return BAD_CODE;
    if (!accu_count_phase_cycles(c->outer, &cycles) || start - r->deadline > 32 ||
        c->first - start > stop - start || c->second - c->first > stop - start ||
        stop - c->second > stop - start || stop - start > 1024 ||
        c->late != c->first || c->tag != COUNT_BODY_TAG)
        return BAD_SAMPLE;
    const int32_t lead = (int32_t)(c->early - c->late);
    /* The same MFC0 can forward an earlier sample to its next consumer.
       The warm one-clock split can round away at a Count boundary. */
    const bool uncached = mode == COUNT_UNCACHED;
    const int32_t minimum = gap ? 0 : uncached ? -18 : -1;
    const int32_t maximum = !gap && uncached ? -16 : 0;
    unsigned failed = lead < minimum || lead > maximum ? BAD_PUBLICATION : 0;
    /* The closing inner Count precedes the cached close by 18 Count
       on console. Allow one tick for the independent sample phases. */
    const uint32_t tail = stop - c->second;
    if (uncached && (tail < 17 || tail > 19))
        failed |= BAD_STAMP_STAGE;
    return failed;
}

static PUBLICATION_CODE(sweep) unsigned count_sweep(void)
{
    if (!select_windows(0, V_EMPTY, ORIGIN))
        return BAD_EDGE;
    report.vi[9] = vi[9];
    report.vi[10] = vi[10];
    unsigned failed = 0;
    const unsigned count = COUNT_PHASES * COUNT_MODES * COUNT_GAPS;
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned i = 0; i < count; ++i) {
            const unsigned axis = visit ? count - i - 1 : i;
            const unsigned mode = axis % COUNT_MODES;
            const unsigned gap = axis / COUNT_MODES % COUNT_GAPS;
            const unsigned phase = axis / (COUNT_MODES * COUNT_GAPS);
            struct count_trial *const r = &report.publication[visit][phase][gap][mode];
            r->errors = count_visit(r, mode, consumer_gaps[gap], phase);
            if (!r->errors)
                r->errors = count_check(r, mode, consumer_gaps[gap]);
            failed |= r->errors;
            r->sequence = ++report.completed;
        }
    return failed;
}
