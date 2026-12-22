/* Paired mode words over the DSW3 moving taper, split planes and sampler. */
enum {
    OT_ID = 2484, OT_MAGIC = 0x4f545031, /* OTP1 */
    OT_OPAQUE = 0x00552078, OT_MODES = 2, OT_FILL_WIDTH = 64,
};
enum { OT_PASS, OT_REJECT, OT_MIXED, OT_NOP };

struct ot_case { uint8_t height, draws, depth; };
enum {
    OT_SHORT_SINGLE, OT_TALL_SINGLE, OT_SHORT_TRAIN, OT_TALL_TRAIN,
    OT_SHORT_SINGLE_REJECT, OT_TALL_SINGLE_REJECT, OT_SHORT_TRAIN_REJECT, OT_TALL_TRAIN_REJECT,
    OT_SHORT_SINGLE_MIXED, OT_TALL_SINGLE_MIXED, OT_SHORT_TRAIN_MIXED, OT_TALL_TRAIN_MIXED,
    OT_NOP_SINGLE, OT_NOP_TRAIN, OT_CASES,
};
enum { OT_COMPACT_SHORT, OT_COMPACT_TALL, OT_COMPACT_TALL_OPAQUE,
       OT_COMPACT_CONTROL, OT_COMPACT_MIXED };
static const struct ot_case ot_cases[OT_CASES] = {
    [OT_SHORT_SINGLE] = {12, 1, OT_PASS}, [OT_TALL_SINGLE] = {24, 1, OT_PASS},
    [OT_SHORT_TRAIN] = {12, 16, OT_PASS}, [OT_TALL_TRAIN] = {24, 16, OT_PASS},
    [OT_SHORT_SINGLE_REJECT] = {12, 1, OT_REJECT}, [OT_TALL_SINGLE_REJECT] = {24, 1, OT_REJECT},
    [OT_SHORT_TRAIN_REJECT] = {12, 16, OT_REJECT}, [OT_TALL_TRAIN_REJECT] = {24, 16, OT_REJECT},
    [OT_SHORT_SINGLE_MIXED] = {12, 1, OT_MIXED}, [OT_TALL_SINGLE_MIXED] = {24, 1, OT_MIXED},
    [OT_SHORT_TRAIN_MIXED] = {12, 16, OT_MIXED}, [OT_TALL_TRAIN_MIXED] = {24, 16, OT_MIXED},
    [OT_NOP_SINGLE] = {0, 1, OT_NOP}, [OT_NOP_TRAIN] = {0, 16, OT_NOP},
};
static const struct { uint8_t treatment, opaque; } ot_compact[] = {
    [OT_COMPACT_SHORT] = {OT_SHORT_TRAIN, 1},
    [OT_COMPACT_TALL] = {OT_TALL_TRAIN, 0}, [OT_COMPACT_TALL_OPAQUE] = {OT_TALL_TRAIN, 1},
    [OT_COMPACT_CONTROL] = {OT_NOP_TRAIN, 1},
    [OT_COMPACT_MIXED] = {OT_TALL_TRAIN_MIXED, 1},
};
enum { OT_PER_ORDER = OT_CASES * OT_MODES * OBSERVERS, OT_ROWS = 2 * OT_PER_ORDER };

struct ot_span {
    uint32_t coverage, passing, color, depth, pass_words, color_words, depth_words;
};
struct ot_row {
    uint32_t visit, treatment, mode, observer, flags, height, draws, depth;
    uint32_t command_hash, color_hash, depth_hash, pixels, z_pixels, guards;
    uint32_t ri_before, ri_after, sp_before, sp_after, start, end, current, status, pending, ack;
    struct pipe_sample sample;
    struct ot_span span[MAX_ROWS];
};
struct ot_packet {
    uint32_t magic, version, stride, profile, count, completed, flags, elapsed;
    uint32_t command, color, depth, texture, scan, sampler, live, pitch, x, y, mode_hi, phase, age, step;
    uint32_t vi[8];
    struct ot_row rows[OT_ROWS];
};
#define OT_PACKET (*(struct ot_packet *)ACCU_SCRATCH(probe_packet))

_Static_assert(offsetof(struct ot_packet, rows) == 120 && sizeof(struct ot_row) == 1072 &&
    offsetof(struct ot_row, sample) == 96 && sizeof OT_PACKET + 64 <= ACCU_probe_packet_BYTES,
    "OTP1 packet and sampler layout");
_Static_assert(X + MAX_ROWS + 9 < OT_FILL_WIDTH && (unsigned)OT_FILL_WIDTH <= PITCH &&
    Y + MAX_ROWS < LINES && (OT_FILL_WIDTH % 4) == 0, "OTP1 initialized color and Z footprint");

static uint32_t ot_clear(unsigned depth)
{
    if (depth == OT_MIXED)
        return FAR_Z;  /* Even x is near, odd x is far. */
    return depth == OT_REJECT ? 0 : FAR_Z * 0x10001u;
}

static bool ot_seed(unsigned depth)
{
    const uint32_t clear = ot_clear(depth);
    /* RDP fills also initialize hidden coverage/Z bits under the taper.
       SGI RDP Command Summary, Fill Rectangle and Set Other Modes. */
    const uint32_t rect = 0xf6000000 | ((OT_FILL_WIDTH - 1) * 4 << 12) | (Y + MAX_ROWS - 1) * 4;
    const uint32_t prefix[] = {
        0xe7000000, 0, 0xed000000, (PITCH * 4 << 12) | LINES * 4,
        0xef300000, 0, 0xff100000 | (PITCH - 1), ZBUF,
        0xf7000000, clear, rect, Y * 4,
        0xe7000000, 0, 0xff100000 | (PITCH - 1), COLOR,
        0xf7000000, BG * 0x10001u, rect, Y * 4,
        0xe9000000, 0,
    };

    memcpy(cached(PRIMER), prefix, sizeof prefix);
    data_cache_hit_writeback(cached(PRIMER), sizeof prefix);
    dma_barrier();
    dpc[DPC_START] = PRIMER;
    dpc[DPC_END] = PRIMER + sizeof prefix;
    dma_barrier();
    const bool done = accu_rdp_wait_dp();
    *mi_mode = 0x800;
    dma_barrier();
    return done && dpc[DPC_CURRENT] == PRIMER + sizeof prefix &&
        !(dpc[DPC_STATUS] & DPC_IDLE) && !(*mi_interrupt & MI_DP);
}

static void ot_generate(struct ot_row *r)
{
    const unsigned words = r->draws * TRI_WORDS;
    uint32_t *const list = cached(START);
    if (r->depth == OT_NOP) {
        memset(list, 0, words * sizeof *list);
    } else {
        const struct profile p = {.width = 8, .walk = 1};
        const struct shape g = shape_for(&p, Y, r->height, r->draws);

        for (unsigned i = 0; i < r->draws; ++i)
            write_taper(list + i * TRI_WORDS, &g, i, i);
    }
    list[words] = 0xe9000000;
    list[words + 1] = 0;
    r->command_hash = hash(list, words + 2);
    data_cache_hit_writeback(list, (words + 2) * sizeof *list);
    dma_barrier();
}

/* DSW3's archived aligned walking footprints, starting at X + row.
   The entries include partially covered outer pixels. */
static const uint8_t ot_coverage12[] = {9, 8, 7, 7, 6, 5, 5, 4, 4, 3, 2, 2};
static const uint8_t ot_coverage24[] = {9, 9, 8, 8, 8, 7, 7, 7, 6, 6, 6, 5,
                                       5, 5, 5, 4, 4, 4, 3, 3, 3, 2, 2, 2};

static bool ot_clear_words(const uint32_t *plane, unsigned count, uint32_t clear)
{
    for (unsigned i = 0; i < count; ++i)
        if (plane[i] != clear)
            return false;
    return true;
}

static bool ot_outside_plane(uint32_t address, uint32_t clear)
{
    const uint32_t *const plane = cached(address);
    data_cache_hit_invalidate(cached(address), PIXELS * 2);
    if (!ot_clear_words(plane, Y * PITCH / 2, clear))
        return false;
    for (unsigned y = Y; y < Y + MAX_ROWS; ++y)
        if (!ot_clear_words(plane + (y * PITCH + OT_FILL_WIDTH) / 2, (PITCH - OT_FILL_WIDTH) / 2, clear))
            return false;

    const unsigned end = (Y + MAX_ROWS) * PITCH;
    return ot_clear_words(plane + end / 2, (PIXELS - end) / 2, clear);
}

static void ot_inspect(struct ot_row *r)
{
    const uint16_t *const c_guard = (void *)cached(COLOR - 32);
    const uint16_t *const z_guard = (void *)cached(ZBUF - 32);
    const uint16_t *const c = c_guard + 16, *const z = z_guard + 16;
    for (unsigned j = 0; j < MAX_ROWS; ++j) {
        const unsigned offset = (Y + j) * PITCH * 2;
        data_cache_hit_invalidate(cached(COLOR + offset), OT_FILL_WIDTH * 2);
        data_cache_hit_invalidate(cached(ZBUF + offset), OT_FILL_WIDTH * 2);
    }

    data_cache_hit_invalidate(cached(COLOR - 32), 32);
    data_cache_hit_invalidate(cached(ZBUF - 32), 32);
    data_cache_hit_invalidate(cached(COLOR + PIXELS * 2), 32);
    data_cache_hit_invalidate(cached(ZBUF + PIXELS * 2), 32);
    const uint8_t *const coverage = r->height == 12 ? ot_coverage12 : ot_coverage24;
    const unsigned final_z = DEPTH_FIRST - (r->draws - 1) * 0x40;
    const uint32_t clear = ot_clear(r->depth);
    uint32_t color_hash = 2166136261u, depth_hash = 2166136261u;
    for (unsigned j = 0; j < 16; ++j)
        r->guards += c_guard[j] != GUARD || z_guard[j] != GUARD ||
            c[PIXELS + j] != GUARD || z[PIXELS + j] != GUARD;

    for (unsigned j = 0; j < MAX_ROWS; ++j) {
        const unsigned y = Y + j, left = X + j;
        struct ot_span *const s = j < r->height ? &r->span[j] : NULL;
        const uint32_t *const color_row = (const void *)(c + y * PITCH);
        const uint32_t *const depth_row = (const void *)(z + y * PITCH);
        const unsigned first = s ? left & ~1u : OT_FILL_WIDTH;
        const unsigned limit = s ? (left + coverage[j] + 1) & ~1u : OT_FILL_WIDTH;
        if (!ot_clear_words(color_row, first / 2, BG * 0x10001u) ||
            !ot_clear_words(depth_row, first / 2, clear) ||
            !ot_clear_words(color_row + limit / 2, (OT_FILL_WIDTH - limit) / 2, BG * 0x10001u) ||
            !ot_clear_words(depth_row + limit / 2, (OT_FILL_WIDTH - limit) / 2, clear))
            r->flags |= BAD_RENDER;

        if (s) {
            s->coverage = (1u << coverage[j]) - 1;
            s->passing = r->depth == OT_PASS ? s->coverage : r->depth == OT_MIXED ?
                s->coverage & (left & 1 ? 0x155u : 0x0aau) : 0;
        }
        for (unsigned x = first; x < limit; ++x) {
            const unsigned i = y * PITCH + x;
            const unsigned color = c[i], depth = z[i];
            const unsigned initial = (clear >> (x & 1 ? 0 : 16)) & 0xffff;
            const unsigned lane = x - left;
            const bool painted = color != BG, written = depth != initial;
            const bool covered = lane < coverage[j];
            const bool expected = covered && ((s->passing >> lane) & 1);
            if (painted != expected || written != expected || (written && depth != final_z))
                r->flags |= BAD_RENDER;
            if (covered) {
                const unsigned word = x / 4 - left / 4;
                s->color |= painted << lane;
                s->depth |= written << lane;
                s->color_words |= painted << word;
                s->depth_words |= written << word;
                s->pass_words |= expected << word;
            }
            r->pixels += painted;
            r->z_pixels += written;
            color_hash = (color_hash ^ color) * 16777619u;
            depth_hash = (depth_hash ^ depth) * 16777619u;
        }

        if (s && (s->color_words != s->pass_words || s->depth_words != s->pass_words))
            r->flags |= BAD_RENDER;
    }
    r->color_hash = color_hash;
    r->depth_hash = depth_hash;
    if (r->guards || hash(UncachedAddr(cached(START)), r->draws * TRI_WORDS + 2) != r->command_hash)
        r->flags |= BAD_RENDER;
}

static void ot_capture(struct ot_row *r)
{
    if (!quiet() || !ot_seed(r->depth) || !prime_mode(r->mode)) {
        r->flags = BAD_SETUP;
        return;
    }
    ot_generate(r);
    const bool irq = r->observer == IRQ;
    const uint32_t end = START + r->draws * TRI_BYTES + 8;
    /* SGI RSP Programmer's Guide §4, DPC CURRENT advances at command
       intake. Observe raw MI.DP on a reciprocal launch of the same list. */
    WORK = (struct pipe_sample){
        .start = START, .end = end, .port = irq ? (uintptr_t)mi_interrupt : (uintptr_t)&dpc[DPC_CURRENT],
        .mask = irq ? MI_DP : 0xffffff, .targets = irq ? 1 : 2,
        .target = {irq ? MI_DP : START + 8, end},
    };
    r->ri_before = *ri;
    r->sp_before = *sp_status;
    ((void (*)(struct pipe_sample *))CODE)(&WORK);
    r->sample = WORK;

    const bool drained = accu_rdp_wait_dp();
    r->start = dpc[DPC_START];
    r->end = dpc[DPC_END];
    r->current = dpc[DPC_CURRENT];
    r->status = dpc[DPC_STATUS];
    r->pending = *mi_interrupt;
    r->sp_after = *sp_status;
    if (drained && !(r->status & DPC_BUSY))
        r->ri_after = *ri;
    *mi_mode = 0x800;
    dma_barrier();
    r->ack = *mi_interrupt;

    if (!drained || r->start != START || r->end != end || r->current != end ||
        (r->status & DPC_IDLE) || !(r->pending & MI_DP) || (r->ack & MI_DP) || !quiet())
        r->flags |= BAD_DPC;
    const struct pipe_sample *const s = &r->sample;
    if ((s->previous & 0x3fe) != PRESS_BEAM - 2 || (s->beam & 0x3fe) != PRESS_BEAM ||
        s->edge_hi - s->edge_lo >= 128 || s->offer_lo - s->edge_hi < PRESS_LAUNCH ||
        s->offer_lo - s->edge_hi >= PRESS_LAUNCH + 32 || s->offer_hi - s->offer_lo >= 64 ||
            ((r->ri_before ^ r->ri_after) & ~0x10000u) ||
        r->sp_before != r->sp_after || !(r->ri_before & r->ri_after & 0x20000))
        r->flags |= BAD_PHASE;

    if (s->seen != s->targets || !s->polls || s->endpoint_end != end)
        r->flags |= BAD_DPC;
    for (unsigned i = 0; i < s->seen; ++i) {
        const struct pipe_cut *const cut = &s->cuts[i];
        if ((cut->first.value & s->mask) < cut->target ||
            (cut->last.hi && (cut->last.value & s->mask) >= cut->target) ||
            cut->target != s->target[i] || cut->first.hi - s->offer_hi >= TP_LIMIT ||
            (!irq && (cut->first.value > end || (cut->first.value & 7))))
            r->flags |= BAD_DPC;
    }

    if (!(r->flags & BAD_DPC))
        ot_inspect(r);
}

static void ot_check(struct ot_packet *p)
{
    for (unsigned i = 0; i < p->completed; ++i) {
        const struct ot_row *const a = &p->rows[i];
        for (unsigned j = 0; j < i; ++j) {
            const struct ot_row *const b = &p->rows[j];
            if (a->draws != b->draws || a->height != b->height || (a->depth == OT_NOP) != (b->depth == OT_NOP))
                continue;
            if (a->command_hash != b->command_hash)
                p->flags |= BAD_PAIR;
            if (a->mode == b->mode && a->depth == b->depth &&
                (a->color_hash != b->color_hash || a->depth_hash != b->depth_hash))
                p->flags |= BAD_PAIR;
        }
    }
}

struct ot_interval { int32_t lo, hi; };

static struct ot_interval ot_elapsed(const struct ot_row *r)
{
    const struct pipe_sample *const s = &r->sample;
    const struct pipe_cut *const c = &s->cuts[r->observer == IRQ ? 0 : 1];
    const int32_t lo = c->last.hi ? (int32_t)(c->last.lo - s->offer_hi) : 0;
    return (struct ot_interval){lo > 0 ? lo : 0, c->first.hi - s->offer_lo};
}

static struct ot_interval ot_difference(struct ot_interval a, struct ot_interval b)
{
    return (struct ot_interval){a.lo - b.hi, a.hi - b.lo};
}

/* A taper changes the span length from row to row. Compare rows individually so
 * an error at a narrow end cannot be hidden by the wider rows. */
static void ot_compare_rows(struct accu_result *result, struct ot_interval tall, struct ot_interval short_draw,
                            struct ot_interval nop)
{
    /* On the original console the added rows take longer than the
       short train after its byte-matched command-only control. */
    const struct ot_interval rows = ot_difference(tall, short_draw);
    const struct ot_interval short_work = ot_difference(short_draw, nop);
    accu_timing_check(result, ot_difference(rows, short_work).lo, 1, TP_LIMIT);
}

static struct ot_interval ot_full_elapsed(const struct ot_packet *p, unsigned visit, unsigned mode,
                                          unsigned observer, unsigned treatment)
{
    const unsigned key = (treatment * OT_MODES + mode) * OBSERVERS + observer;
    return ot_elapsed(&p->rows[visit ? OT_ROWS - 1 - key : key]);
}

static void ot_score(struct accu_result *result, const struct ot_packet *p)
{
    /* Score a resolved ordering through both sides of the poll bracket.
       The full packet retains the narrower, phase-sensitive mode deltas. */
    if (!p->profile) {
        const struct ot_interval nop = ot_elapsed(&p->rows[OT_COMPACT_CONTROL]);
        const struct ot_interval tall_opaque = ot_elapsed(&p->rows[OT_COMPACT_TALL_OPAQUE]);
        const struct ot_interval short_draw = ot_elapsed(&p->rows[OT_COMPACT_SHORT]);
        ot_compare_rows(result, tall_opaque, short_draw, nop);
        accu_timing_check(result, ot_difference(tall_opaque, nop).lo, 1, TP_LIMIT);
        accu_timing_check(result, ot_difference(ot_elapsed(&p->rows[OT_COMPACT_TALL]), nop).lo, 1, TP_LIMIT);
        accu_timing_check(result, ot_difference(ot_elapsed(&p->rows[OT_COMPACT_MIXED]), nop).lo, 1, TP_LIMIT);
        return;
    }

    for (unsigned visit = 0; visit < 2; ++visit)
        for (unsigned mode = 0; mode < OT_MODES; ++mode)
            for (unsigned obs = 0; obs < OBSERVERS; ++obs) {
                const struct ot_interval nop1 = ot_full_elapsed(p, visit, mode, obs, OT_NOP_SINGLE);
                const struct ot_interval nop16 = ot_full_elapsed(p, visit, mode, obs, OT_NOP_TRAIN);
                const struct ot_interval nop_step = ot_difference(nop16, nop1);
                for (unsigned depth = OT_PASS; depth <= OT_MIXED; ++depth) {
                    const unsigned base = depth * 4;
                    const struct ot_interval short1 = ot_full_elapsed(p, visit, mode, obs, base + OT_SHORT_SINGLE);
                    const struct ot_interval tall1 = ot_full_elapsed(p, visit, mode, obs, base + OT_TALL_SINGLE);
                    const struct ot_interval short16 = ot_full_elapsed(p, visit, mode, obs, base + OT_SHORT_TRAIN);
                    const struct ot_interval tall16 = ot_full_elapsed(p, visit, mode, obs, base + OT_TALL_TRAIN);
                    const struct ot_interval short_step = ot_difference(short16, short1);
                    const struct ot_interval tall_step = ot_difference(tall16, tall1);
                    accu_timing_check(result, ot_difference(short_step, nop_step).lo, 1, TP_LIMIT);
                    accu_timing_check(result, ot_difference(tall_step, nop_step).lo, 1, TP_LIMIT);
                    accu_timing_check(result, ot_difference(tall16, short16).lo, 1, TP_LIMIT);
                    if (depth == OT_PASS && obs == IRQ)
                        ot_compare_rows(result, tall16, short16, nop16);
                }
            }
}

static void opaque_taper(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, get_tv_type() != TV_NTSC ? ACCU_SKIP_TV_REGION : ACCU_SKIP_EXPANSION);
        return;
    }
    if (!accu_probe_claim_rdp_video(result))
        return;
    const uint32_t status = C0_STATUS(), start = TICKS_READ();

    C0_WRITE_STATUS(status & ~1u);
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(probe_packet), sizeof OT_PACKET);
    struct ot_packet *const p = UncachedAddr(&OT_PACKET);
    memset(p, 0, offsetof(struct ot_packet, rows));
    const unsigned profile = accu_test_argument();
    const unsigned count = profile ? OT_ROWS : sizeof ot_compact / sizeof *ot_compact;
    p->magic = OT_MAGIC;
    p->version = 1;
    p->stride = sizeof(struct ot_row);
    p->profile = profile;
    p->count = count;
    p->command = START;
    p->color = COLOR;
    p->depth = ZBUF;
    p->texture = TEXTURE;
    p->scan = SCAN;
    p->sampler = (uintptr_t)CODE;
    p->live = (uintptr_t)&WORK;
    p->pitch = PITCH;
    p->x = X;
    p->y = Y;
    p->mode_hi = MODE_HI;
    p->phase = PRESS_BEAM;
    p->age = PRESS_LAUNCH;
    p->step = TP_STEP;

    if (!quiet()) {
        p->flags = BAD_SETUP;
        goto done;
    }
    /* The per-arm fills reset the entire active band. Its two planes'
       exteriors remain canaries for the complete sequence. */
    seed_plane(COLOR, BG * 0x10001u);
    seed_plane(ZBUF, FAR_Z * 0x10001u);
    if (!setup_video()) {
        p->flags = BAD_SETUP;
        goto done;
    }
    const unsigned regs[] = {0, 1, 2, 6, 9, 10, 12, 13};
    for (unsigned i = 0; i < sizeof regs / sizeof *regs; ++i)
        p->vi[i] = vi[regs[i]];
    accu_install_code(CODE, accu_thin_depth_image, TP_CODE_BYTES);

    for (unsigned i = 0; i < count; ++i) {
        const unsigned visit = profile ? i / OT_PER_ORDER : 0;
        const unsigned key = visit ? count - 1 - i : i;
        const unsigned treatment = profile ? key / (OT_MODES * OBSERVERS) : ot_compact[key].treatment;
        const struct ot_case *const a = &ot_cases[treatment];
        const unsigned mode = profile ? key / OBSERVERS % OT_MODES : ot_compact[key].opaque;
        /* Keep the capture's C work cached. Publish the completed row
           after sampling so diagnostic traffic cannot alter the poll. */
        struct ot_row row = {
            .visit = visit, .treatment = treatment, .mode = mode ? OT_OPAQUE : MODE_LO,
            .observer = profile ? key % OBSERVERS : IRQ,
            .height = a->height, .draws = a->draws, .depth = a->depth,
        };
        ot_capture(&row);
        p->rows[p->completed++] = row;
        p->flags |= row.flags;
        if (row.flags & (BAD_SETUP | BAD_DPC | BAD_PHASE))
            break;
    }

    if (!(p->flags & (BAD_SETUP | BAD_DPC | BAD_PHASE)) &&
        (!ot_outside_plane(COLOR, BG * 0x10001u) || !ot_outside_plane(ZBUF, FAR_Z * 0x10001u)))
        p->flags |= BAD_RENDER;
    if (!p->flags)
        ot_check(p);
done:
    p->elapsed = TICKS_READ() - start;
    C0_WRITE_STATUS(status);
    accu_probe_capture(OT_ID, p, offsetof(struct ot_packet, rows) + p->completed * sizeof(struct ot_row));

    accu_exact(result, p->flags, 0);
    if (!p->flags)
        ot_score(result, p);
}

static const struct accu_parameter_range ot_ranges[] = {{1, 1, 1, "Scope: both observers and orders"}};
static const struct accu_parameters ot_parameters = {.ranges = ot_ranges, .range_count = 1};
const struct accu_test_meta accu_meta_2484 = {.parameters = &ot_parameters};
