/* Run the ROS1 register slot in its own scratch image. RBH_DATA and
   RBH_PRIME here read the installed DSR1 image. Neither address is
   written by the marker. Each subsequent stream visit warms its own
   code, prepares its victim tags, and primes the original RAM rows. */
static unsigned dsr_clock_mark(struct dsr_clock_marker *m, const struct dsr_packet *p,
                               unsigned index, bool falling)
{
    const unsigned step = index / 3;
    void *const code = ACCU_SCRATCH(grant_release_code);
    *m = (struct dsr_clock_marker){
        .origin = p->origin, .phase = index % 3 + 3 * (step & 1), .port = RI_REFRESH,
        .bank = falling ? BANK : 0, .offset = DSR_CLOCK_MARK_FIRST + (int)(17 * step % DSR_CLOCK_MARK_OFFSETS),
        .kind = 2, .prime_port = RBH_PRIME, .period = DSR_BANK_PERIOD,
        .sampler = (uintptr_t)code, .load = (uintptr_t)code + 4 * (ros_load - ros_sampler),
    };
    const uint32_t primer = refresh_read(RBH_PRIME);
    /* A cached packet slot can alias the ROS1 preload index. Keep the
       trace at the fixed uncached live address through the tag checks. */
    volatile struct dsr_clock_marker *const live = (void *)DSR_WORK;
    *live = *m;
    ((void (*)(volatile struct dsr_clock_marker *, void *))code)(live, code);
    *m = *live;
    if (!m->stage)
        return BAD_PROGRESS;

    unsigned flags = 0;
    const struct dsr_clock_read *const groups[] = {m->pre, m->post, m->confirm};
    const unsigned counts[] = {RCS_PRE_COUNT, RCS_POST_COUNT, 2};
    for (unsigned group = 0; group < ARRAY_COUNT(groups); ++group)
        for (unsigned i = 0; i < counts[group]; ++i) {
            const struct dsr_clock_read *const e = &groups[group][i];
            if (!rfh_ri(e->ri, p->initial_ri) || !((e->hi - e->lo) > 0 && e->hi - e->lo < 160) ||
                (group != 2 && i && (e->ri ^ groups[group][i - 1].ri) != BANK))
                flags |= BAD_TRACE;
        }

    const unsigned half = dsr_count_half(m->stamp);
    const unsigned phase = (2 * ((m->stamp[0] - p->origin) % 3) + half + DSR_CLOCK_LOAD_CYCLES) % 6;
    const int age = 2 * (int32_t)(m->stamp[0] - m->forecast) + (int)half + DSR_CLOCK_LOAD_CYCLES;
    if ((m->pre[0].ri & BANK) != m->bank || !rfh_ri(m->value, p->initial_ri) ||
        m->prime.ri != primer || !dsr_taps(m->stamp, 4) || !dsr_taps(m->stamp + 3, 3) ||
        phase != m->phase || (unsigned)(age - m->offset) > 5)
        flags |= BAD_TRACE;
    if (!rfh_tag(m->tag_before, RBH_DATA, 0x0fffffc0u, 0xc0) || m->tag_after != m->tag_before)
        flags |= DSR_BAD_TAGS;
    return flags;
}

static void dsr_clock_sweep(struct dsr_packet *p, unsigned parameter, uint32_t image[DSR_CODE_BYTES / 4])
{
    const bool reverse = parameter == DSR_CLOCK_REVERSE;
    const unsigned prefix_count = ARRAY_COUNT(dsr_clock_prefixes);
    accu_install_code(ACCU_SCRATCH(grant_release_code), ros_sampler, RCD_BYTES);
    uint32_t epoch = 0;
    bool installed_falling = false;
    for (unsigned i = 0; i < DSR_CLOCK_ROWS; ++i) {
        const unsigned cell = reverse ? DSR_CLOCK_ROWS - 1 - i : i;
        const bool falling = cell >= DSR_CLOCK_GROUP;
        const unsigned slot = cell % DSR_CLOCK_GROUP;
        const unsigned pair = slot / 3, position = slot % 3;
        /* Each two-shot pair has an independent marker outside its
           launch sequence. The remaining marker bookends the polarity. */
        const bool marker = position == 2 || slot == DSR_CLOCK_GROUP - 1;
        if (falling != installed_falling) {
            dsr_install(image, falling ? dsr_stream_fall_image : dsr_stream_image, 4);
            installed_falling = falling;
        }
        struct dsr_clock_row *const entry = &p->clock[p->complete++];
        *entry = (struct dsr_clock_row){.is_marker = marker};
        if (entry->is_marker) {
            entry->flags = dsr_clock_mark(&entry->marker, p, pair, falling);
        } else {
            const unsigned plan = pair / prefix_count, prefix = pair % prefix_count;
            const unsigned arm = prefix + position * prefix_count;
            const bool first = position == (unsigned)reverse;
            const unsigned lead = plan ? DSR_CLOCK_FIRST + (plan - 1) * DSR_CLOCK_STEP : DSR_STREAM_QUIET;
            const unsigned lines = dsr_clock_prefixes[prefix];
            struct dsr_space_row *const shot = &entry->stream;
            struct dsr_row *const row = &shot->row;
            *row = (struct dsr_row){.visit = reverse, .plan = plan, .geometry = arm, .phase = DSR_CLOCK_PHASE,
                .trace = {.lead = lead, .dirty = position ? DSR_STREAM_CLEAN_PREFIX : DSR_STREAM_LINES}};
            dsr_seed_words(DSR_TARGET, 4 * DSR_STREAM_LINES);
            dsr_seed_words(DSR_STREAM_VICTIM, 4 * DSR_STREAM_LINES);
            DSR_WORK->shift = epoch;
            DSR_WORK->pen_prime = !first;
            dsr_launch(p, row, (struct dsr_cut){lines, 4}, false, 0, row->phase);
            row->trace.tail = lines;
            shot->offer = DSR_WORK->offer;
            if (first)
                epoch = row->trace.pre.count.hi;
            entry->scheduling_origin = epoch;
            row->flags = dsr_check_stream(p, shot, falling);
            if (!dsr_clock_pair_grid(epoch, shot->offer, row->trace.pre.count.hi, first))
                row->flags |= DSR_BAD_GRID;
            entry->flags = row->flags;
        }
        p->flags |= entry->flags;
        if (p->flags)
            return;
    }
}

static void dsr_score_clock(struct accu_result *result, const struct dsr_packet *p)
{
    for (unsigned group = 0; group < DSR_CLOCK_ROWS; group += DSR_CLOCK_GROUP) {
        int lo[1 + DSR_CLOCK_LEADS], hi[1 + DSR_CLOCK_LEADS];
        for (unsigned plan = 0; plan < ARRAY_COUNT(lo); ++plan) {
            lo[plan] = INT32_MAX;
            hi[plan] = INT32_MIN;
        }
        for (unsigned i = group; i < group + DSR_CLOCK_GROUP; ++i) {
            const struct dsr_clock_row *const e = &p->clock[i];
            if (e->is_marker)
                continue;
            const struct dsr_space_row *const shot = &e->stream;
            const struct dsr_row *const row = &shot->row;
            const struct dsr_trace *const s = &row->trace;
            const unsigned plan = row->plan;
            const int opening = 2 * (int32_t)(s->open[2] - shot->offer) + dsr_count_half(s->open);
            lo[plan] = opening < lo[plan] ? opening : lo[plan];
            hi[plan] = opening > hi[plan] ? opening : hi[plan];
            dsr_score_stream_visit(result, row);
        }
        for (unsigned plan = 0; plan < ARRAY_COUNT(lo); ++plan)
            accu_timing_check(result, hi[plan] - lo[plan], 0, 4);
    }
}
