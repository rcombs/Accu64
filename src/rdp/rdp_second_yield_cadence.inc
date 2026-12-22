typedef void cadence_program(struct cadence_run *);

_Static_assert(CADENCE_CODE % 0x4000 == 0 && CADENCE_CODE_BYTES % 32 == 0 &&
               CADENCE_CODE + CADENCE_CODE_BYTES <= (0x80000000u | ARENA_BASE),
               "Fixed sampler fits before the render arena");
_Static_assert((unsigned)ROW_COLUMN < WIDTH && ROW_COLUMN >= 64 + 144 &&
               (GUARDS + FINAL_ROW * WIDTH + ROW_COLUMN + 1) / 1024 ==
               (GUARDS + FINAL_ROW * WIDTH + FINAL_COLUMN) / 1024,
               "Canary is outside the draw and in the final pixel's 2 KiB row");

static volatile uint16_t *cadence_word(uint32_t address)
{
    return (void *)(uintptr_t)(0xa0000000u | address);
}

static void install_cadence_poll(bool sham)
{
    uint32_t *const code = (void *)CADENCE_CODE;
    data_cache_hit_writeback_invalidate(code, CADENCE_CODE_BYTES);
    memcpy(UncachedAddr(code), accu_cadence_poll, CADENCE_CODE_BYTES);
    if (sham)
        ((volatile uint32_t *)UncachedAddr(code))[accu_cadence_access - accu_cadence_poll] = CADENCE_OR;
    fence();
    inst_cache_hit_invalidate(code, CADENCE_CODE_BYTES);
}

static void setup_cadence(struct trial *r)
{
    struct cadence_trace *const c = &r->cadence;
    c->mode = r->arm % CADENCE_MODES;
    c->pixel = r->color + 2 * (FINAL_ROW * WIDTH + FINAL_COLUMN);
    c->same_row = r->color + 2 * (FINAL_ROW * WIDTH + ROW_COLUMN);
    c->remote = c->same_row | 0x400000;
    c->period = r->arm / CADENCE_MODES % CADENCE_PERIODS ? 4 * TAIL_STEP : TAIL_STEP;
    volatile uint16_t *const near = cadence_word(c->same_row), *const remote = cadence_word(c->remote);
    c->near_before = *(const volatile uint32_t *)near;
    near[0] = remote[0] = HALFWORD_TAG;
    near[1] = remote[1] = HALFWORD_NEIGHBOR;
    fence();
}

#define cadence_work (*(struct cadence_run *)(ACCU_SCRATCH(probe_packet) + CADENCE_WORK_OFFSET))

static void stage_cadence(const struct trial *r)
{
    const struct cadence_trace *const c = &r->cadence;
    const bool pixel = c->mode == PIXEL_READ;
    const uint32_t addresses[] = {HALFWORD_TAG, 0xa0000000u | c->pixel,
                                  0xa0000000u | c->same_row, 0xa0000000u | c->remote};
    /* Stage the argument image before release so the first observer gate
       does not include a cold structure initialization or copy. */
    cadence_work = (struct cadence_run){
        .epoch = r->epoch, .period = c->period, .operand = addresses[c->mode],
        .sentinel = pixel ? r->tail.pre_color : HALFWORD_TAG, .end = r->want[3],
    };
}

static bool observe_cadence(struct trial *r, const struct state *opening)
{
    struct cadence_trace *const c = &r->cadence;
    __asm__ volatile("move %0,$sp" : "=r"(c->stack));
    c->first = r->irq[FINAL_SP].seen.count.hi + 1536;
    cadence_work.first = c->first;
    ((cadence_program *)CADENCE_CODE)(&cadence_work);
    c->reads = cadence_work.reads;
    const bool pixel = c->mode == PIXEL_READ;
    const struct cadence_reads *const s = &c->reads;
    if (!((s->mi_before | s->mi_after) & MI_DP))
        return false;

    const struct state seen = sample(r);
    acknowledge(r, DP_EDGE, opening, &seen);
    r->irq[DP_EDGE].raw = (struct bracket){
        (s->mi_before & MI_DP) ? s->mi_clear : s->lo, s->hi,
    };
    /* Preserve a late renderer observation without moving the raw DP tap.
     * This fallback begins only when the sampled pixel is still clear. */
    if (pixel && !s->data_positive) {
        for (uint32_t next = now(r); next < TAIL_LIMIT; next += c->period) {
            while (now(r) < next) {}
            c->late_lo = now(r);
            c->late_value = *cadence_word(c->pixel);
            c->late_hi = now(r);
            if (c->late_value != r->tail.pre_color)
                break;
        }
    }
    r->tail.ai_after = ai[1];
    r->final = sample(r);
    c->near_after = *(const volatile uint32_t *)cadence_word(c->same_row);
    c->remote_after = *(const volatile uint32_t *)cadence_word(c->remote);
    /* Restore the out-of-draw canary before hashing the original surface. */
    volatile uint16_t *const near = cadence_word(c->same_row);
    near[0] = near[1] = BG;
    fence();
    return true;
}

static void check_cadence(struct trial *r)
{
    const struct cadence_trace *const c = &r->cadence;
    const struct cadence_reads *const s = &c->reads;
    const struct bracket raw = r->irq[DP_EDGE].raw;
    const uint32_t tag = (HALFWORD_TAG << 16) | HALFWORD_NEIGHBOR;
    if (!s->polls || s->first < c->first || s->first > c->first + 32 ||
        s->lo < c->first + c->period * (s->polls - 1) ||
        s->lo > c->first + c->period * (s->polls - 1) + 32)
        r->errors |= BAD_TIME | BAD_SETUP;
    if (!s->cursor_negative || !s->cursor_positive || s->cursor_positive < s->cursor_negative ||
        raw.hi < s->cursor_negative || s->current != r->want[3])
        r->errors |= BAD_PUBLICATION;
    if (c->near_before != ((BG << 16) | BG) || c->near_after != tag || c->remote_after != tag)
        r->errors |= BAD_SURFACE;
    if (c->mode == PIXEL_READ) {
        if (!(s->data_negative && s->data_positive && s->data_negative <= s->data_positive) ||
            s->value != r->tail.final_color || raw.hi < s->data_negative)
            r->errors |= BAD_PUBLICATION;
    } else if (s->changes || s->data_positive || s->value != HALFWORD_TAG)
        r->errors |= BAD_SURFACE;
}

static struct bracket cadence_edge(const struct trial *r, bool cursor)
{
    if (cursor)
        return (struct bracket){r->cadence.reads.cursor_negative, r->cadence.reads.cursor_positive};
    return r->irq[DP_EDGE].raw;
}

/* Enclose the signed difference between two final-SP-relative intervals. */
static int32_t cadence_delta(const struct trial *r, const struct trial *control, bool cursor, bool lower)
{
    const struct bracket edge = cadence_edge(r, cursor), sp = r->irq[FINAL_SP].raw;
    const struct bracket peer = cadence_edge(control, cursor), peer_sp = control->irq[FINAL_SP].raw;
    if (lower)
        return (int32_t)(edge.lo - sp.hi) - (int32_t)(peer.hi - peer_sp.lo);
    return (int32_t)(edge.hi - sp.lo) - (int32_t)(peer.lo - peer_sp.hi);
}

static bool cadence_phase_matches(const struct trial *a, const struct trial *b)
{
    const struct interrupt *const x = &a->irq[FINAL_SP], *const y = &b->irq[FINAL_SP];
    const uint32_t at = a->cadence.reads.first, bt = b->cadence.reads.first;
    return x->seen.beam == y->seen.beam &&
           at - x->raw.hi <= bt - y->raw.lo && bt - y->raw.hi <= at - x->raw.lo;
}
