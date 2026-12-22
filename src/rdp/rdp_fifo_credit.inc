/* Use independent RDS1 tuple and pixel visits. Move only the command start
   and leading NOPs, so the draw and both long tails keep their bytes. */
#define CREDIT_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.3.zzz_rdp_fifo_credit")))
#define CREDIT_DATA __attribute__((section(".rodata.accu64.after_scopes.final.3.zzz_rdp_fifo_credit")))

enum {
    CREDIT_MAGIC = 0x52464331, /* RFC1 */
    CREDIT_PAGE = 2048, CREDIT_SEAM = 440, CREDIT_SHIFT = CREDIT_PAGE - CREDIT_SEAM,
    CREDIT_MAX_LEADING = 10, CREDIT_GUARD = 0x9a561c37,
    CREDIT_BAD_PHASE = 0x40, CREDIT_BAD_GEOMETRY = 0x80,
};

static const uint8_t credit_leading[] CREDIT_DATA = {0, 5, 6, 7, 8, 9, 10, 5, 6, 7, 8};
static const uint16_t credit_cuts[] CREDIT_DATA = {64, 96, 112, 144, 176, 208};
static const uint16_t credit_pixel_cuts[] CREDIT_DATA = {256, 384, 512, 640, 896};
static const uint8_t credit_shapes[] CREDIT_DATA = {SLOT_NOP, SLOT_LARGE, SLOT_LARGE_Z};

enum {
    CREDIT_CASES = sizeof credit_leading,
    CREDIT_ALIGNED = 7,
    CREDIT_CUTS = sizeof credit_cuts / sizeof *credit_cuts,
    CREDIT_PIXELS = sizeof credit_pixel_cuts / sizeof *credit_pixel_cuts,
    CREDIT_SHAPES = sizeof credit_shapes,
    CREDIT_COHORT = CREDIT_SHAPES + (CREDIT_SHAPES - 1),
    CREDIT_SWEEP_ROWS = CREDIT_CASES * CREDIT_CUTS * CREDIT_COHORT,
    CREDIT_ROWS = CREDIT_SWEEP_ROWS + 2 * CREDIT_PIXELS,
};
enum { CREDIT_ENTRY, CREDIT_FAR };

struct credit_row {
    struct slot_row trial;
    uint32_t leading, placement, next_page, settled_pixel;
};
struct rdp_credit_report {
    uint32_t magic, version, count, complete, flags, stride, aligned, shifted;
    uint32_t color, depth, texture, texture_hash, code, vi, h_start, v_start, sp, ai_len, pi_si, total_cases;
    struct credit_row rows[SLOT_VISITS][CREDIT_ROWS];
};
#define credit_report (*(struct rdp_credit_report *)r0e_report)

_Static_assert(CREDIT_SHIFT + 8 * CREDIT_MAX_LEADING + SLOT_BUF_BYTES + 8 <= sizeof arena.upper &&
               sizeof(struct credit_row) == 184 && offsetof(struct rdp_credit_report, rows) == 80 &&
               R0E_PACKET_OFFSET + sizeof credit_report <= ACCU_probe_packet_BYTES, "FIFO credit scratch");

CREDIT_CODE static void credit_plan(struct credit_row *r, unsigned key)
{
    struct slot_row *const q = &r->trial;
    if (key < CREDIT_SWEEP_ROWS) {
        const unsigned group = key / (CREDIT_CUTS * CREDIT_COHORT);
        const unsigned sample = key % CREDIT_COHORT;
        const bool pixel = sample >= CREDIT_SHAPES;
        r->leading = credit_leading[group];
        r->placement = group >= CREDIT_ALIGNED;
        q->shape = credit_shapes[pixel ? sample - CREDIT_SHAPES + 1 : sample];
        q->clock.observer = pixel ? SLOT_PIXEL : SLOT_TUPLE;
        q->clock.age = credit_cuts[key / CREDIT_COHORT % CREDIT_CUTS];
    } else {
        const unsigned n = key - CREDIT_SWEEP_ROWS;
        q->shape = SLOT_LARGE_Z;
        q->tap = n % 2;
        q->clock.observer = SLOT_PIXEL;
        q->clock.age = credit_pixel_cuts[n / 2];
    }
    const uint32_t start = r->placement ? credit_report.shifted : credit_report.aligned;
    r->next_page = (start & ~(CREDIT_PAGE - 1u)) + CREDIT_PAGE;
    q->clock.start = start;
    q->clock.final = q->clock.initial = start + SLOT_BUF_BYTES + r->leading * 8;
    if (q->clock.observer == SLOT_PIXEL) {
        const unsigned x = SLOT_X + (q->tap == CREDIT_FAR ? SLOT_LARGE_W - 2 : 2);
        q->clock.pixel = (uintptr_t)UncachedAddr(arena.color + GUARDS + SLOT_Y * WIDTH + x);
    }
}

CREDIT_CODE static bool credit_run(struct credit_row *r)
{
    struct slot_row *const q = &r->trial;
    const unsigned offset = (q->clock.start - PhysicalAddr(arena.upper)) / sizeof(uint32_t);
    const unsigned bytes = q->clock.final - q->clock.start;
    uint32_t *const list = arena.upper + offset;
    memset(list, 0, bytes);
    slot_draw(list + 2 * r->leading, q->shape);
    list[bytes / 4 - 2] = 0xe9000000;
    list[bytes / 4] = CREDIT_GUARD;
    if (offset)
        list[-1] = CREDIT_GUARD;
    data_cache_hit_writeback(list - !!offset, bytes + (offset ? 8 : 4));
    const volatile uint32_t *const backing = UncachedAddr(list);
    const uint32_t expected = hash((const volatile uint16_t *)backing, bytes / 2);
    if (!r0e_prime(slot_depth(q->shape) ? 0x00552078 : R0E_MODE_IMAGE_READ, credit_report.color)) {
        q->flags = SLOT_BAD_SETUP;
        return false;
    }

    slot_live = q->clock;
    ((void (*)(struct slot_clock *))ACCU_SCRATCH(rdp_0e_code))(&slot_live);
    q->clock = slot_live;
    const uint32_t begin = TICKS_READ();
    while (!(*mi & MI_DP) && TICKS_READ() - begin < LIMIT) {}
    q->current = dp[CURRENT];
    q->end = dp[END];
    q->status = dp[STATUS];
    q->raw_mi = *mi;
    if (!(q->raw_mi & MI_DP) || q->current != q->clock.final || q->end != q->clock.final ||
        (q->status & (BUSY | FREEZE))) {
        q->flags = SLOT_BAD_DP;
        return false;
    }
    ack_dp();
    q->ack = *mi;
    if ((q->ack & MI_DP) || !quiet())
        q->flags |= SLOT_BAD_SETUP;
    q->flags |= slot_surfaces(q);
    q->command_hash = hash((const volatile uint16_t *)backing, bytes / 2);
    if (q->command_hash != expected || backing[bytes / 4] != CREDIT_GUARD ||
        (offset && backing[-1] != CREDIT_GUARD) ||
        hash(UncachedAddr(arena.texture[0]), TILE_TEXELS) != credit_report.texture_hash)
        q->flags |= SLOT_BAD_INPUT;

    if (q->clock.observer == SLOT_PIXEL) {
        r->settled_pixel = *(volatile const uint16_t *)(uintptr_t)q->clock.pixel;
        const uint32_t value = q->clock.reads[0].value;
        if (value != BG && value != r->settled_pixel)
            q->flags |= SLOT_BAD_PIXELS;
        if ((!accu_timing_at_most(q->clock.offer.lo - q->clock.gate, 16) ||
             !accu_timing_at_most(q->clock.offer.hi - q->clock.offer.lo, 128) ||
             !accu_timing_at_most(q->clock.reads[0].lo - q->clock.gate - q->clock.age, 32) ||
             !accu_timing_at_most(q->clock.reads[0].hi - q->clock.reads[0].lo, 128)))
            q->flags |= SLOT_BAD_TIMING;
    } else {
        q->flags |= slot_check(q);
    }
    return true;
}

static bool credit_common(const struct slot_clock *a, const struct slot_clock *b)
{
    const int32_t a_lo = a->reads[0].lo - a->offer.hi, a_hi = a->reads[0].hi - a->offer.lo;
    const int32_t b_lo = b->reads[0].lo - b->offer.hi, b_hi = b->reads[0].hi - b->offer.lo;
    return a_lo <= b_hi && b_lo <= a_hi;
}

static bool credit_frontier_matches(const struct credit_row *r)
{
    const struct slot_clock *const c = &r->trial.clock;
    const unsigned threshold = r->trial.shape == SLOT_LARGE_Z ? 6 : 8;
    const unsigned frontier = r->leading < threshold ? 400 : r->placement ? CREDIT_SEAM : 480;
    const uint32_t cursor = c->reads[0].value - c->start;
    /* A cold +176 cut through the aligned ten-NOP Z case can precede the
       last qword of this burst. The independent +208 cut still has to
       reach the exact frontier with the same accepted range and guards. */
    const bool last_qword = c->age == 176 && !r->placement && r->leading == 10 &&
                            r->trial.shape == SLOT_LARGE_Z && cursor == frontier - 8;
    return (cursor == frontier || last_qword) && (c->reads[1].value & SLOT_PIPE_BUSY) &&
           c->reads[2].value == c->final && !(c->reads[3].value & MI_DP);
}

CREDIT_CODE static unsigned credit_score(void)
{
    unsigned flags = 0;
    for (unsigned v = 0; v < SLOT_VISITS; ++v) {
        const struct credit_row *const rows = credit_report.rows[v];
        for (unsigned i = 0; i < CREDIT_ROWS; ++i) {
            const struct slot_row *const t = &rows[i].trial;
            const unsigned shape = t->shape == SLOT_NOP ? 0 : t->shape == SLOT_LARGE ? 1 : 2;
            const struct slot_row *const canonical = &credit_report.rows[0][shape].trial;
            if (t->color_hash != canonical->color_hash || t->depth_hash != canonical->depth_hash)
                flags |= CREDIT_BAD_GEOMETRY;
            /* The later independent apertures stabilize after the partial
               burst seen at +144 on the cold console. */
            if (t->clock.observer == SLOT_TUPLE && t->clock.age >= 176 &&
                t->shape != SLOT_NOP && !credit_frontier_matches(&rows[i]))
                flags |= SLOT_BAD_FRONTIER;
            if (t->clock.observer == SLOT_PIXEL && t->shape == SLOT_LARGE_Z) {
                const uint32_t value = t->clock.reads[0].value;
                if ((t->clock.age == 176 && value != BG) ||
                    (i >= CREDIT_SWEEP_ROWS && t->tap == CREDIT_ENTRY && value == BG) ||
                    (i >= CREDIT_SWEEP_ROWS && t->tap == CREDIT_FAR &&
                     (t->clock.age == 896 ? value == BG : value != BG)))
                    flags |= SLOT_BAD_PIXELS;
            }
        }
        for (unsigned i = 0; i < CREDIT_SWEEP_ROWS; i += CREDIT_COHORT) {
            const struct slot_clock *const nop = &rows[i].trial.clock;
            const struct slot_clock *const e = &rows[i + 1].trial.clock;
            const struct slot_clock *const f = &rows[i + 2].trial.clock;
            if (!credit_common(nop, e) || !credit_common(nop, f))
                flags |= CREDIT_BAD_PHASE;
        }
    }
    return flags;
}

CREDIT_CODE static void rdp_fifo_credit_scope(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_rdp_claim(result) || !accu_probe_claim_ai_video(result))
        return;
    accu_on_cleanup(r0e_restore);
    FIXTURE_CLEAR(PROBE_WORKSPACE);
    memset(&credit_report, 0, sizeof credit_report);
    credit_report.magic = CREDIT_MAGIC;
    credit_report.version = 1;
    credit_report.count = SLOT_VISITS * CREDIT_ROWS;
    credit_report.stride = sizeof(struct credit_row);
    credit_report.total_cases = CREDIT_CASES;
    credit_report.aligned = PhysicalAddr(arena.upper);
    credit_report.shifted = credit_report.aligned + CREDIT_SHIFT;
    report.framebuffer = credit_report.color = PhysicalAddr(arena.color + GUARDS);
    report.depth = credit_report.depth = PhysicalAddr(arena.depth + GUARDS);
    credit_report.texture = PhysicalAddr(arena.texture);
    credit_report.code = (uintptr_t)ACCU_SCRATCH(rdp_0e_code);
    const size_t bytes = 4 * (accu_rdp_slot_observer_end - accu_rdp_slot_observer);
    disable_interrupts();
    if (bytes > ACCU_rdp_0e_code_BYTES || (credit_report.aligned & (CREDIT_PAGE - 1)) ||
        !prepare_ai() || !quiet() || !latch_stop_video()) {
        credit_report.flags = SLOT_BAD_SETUP;
        goto export;
    }
    credit_report.vi = vi[0];
    credit_report.h_start = vi[9];
    credit_report.v_start = vi[10];
    credit_report.sp = *sp;
    credit_report.ai_len = ai[1];
    credit_report.pi_si = (*pi & 3) | ((*si & 3) << 16);
    for (unsigned i = 0; i < TILE_TEXELS; ++i)
        arena.texture[0][i] = texel[0];
    data_cache_hit_writeback(arena.texture, sizeof arena.texture);
    credit_report.texture_hash = hash(UncachedAddr(arena.texture[0]), TILE_TEXELS);
    accu_install_code(ACCU_SCRATCH(rdp_0e_code), accu_rdp_slot_observer, bytes);
    for (unsigned v = 0; v < SLOT_VISITS; ++v)
        for (unsigned i = 0; i < CREDIT_ROWS; ++i) {
            const unsigned key = v ? CREDIT_ROWS - i - 1 : i;
            struct credit_row *const r = &credit_report.rows[v][key];
            credit_plan(r, key);
            const bool done = credit_run(r);
            credit_report.flags |= r->trial.flags;
            if (!done)
                goto export;
            r->trial.sequence = ++credit_report.complete;
        }
    credit_report.flags |= credit_score();
export:
    enable_interrupts();
    data_cache_hit_writeback(&credit_report, sizeof credit_report);
    accu_probe_capture(PROBE_ID, &credit_report, sizeof credit_report);
    accu_exact_scored(result, credit_report.flags, SLOT_BAD_TIMING);
}
