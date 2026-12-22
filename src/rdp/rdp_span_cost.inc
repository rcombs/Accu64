
#define COST_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.89.rdp_span_cost")))
#define COST_DATA __attribute__((section(".rodata.accu64.after_scopes.final.89.rdp_span_cost")))

enum {
    COST_MAGIC = 0x53505831, /* SPX1 */
    COST_Y = 12, COST_PARTS = 4, COST_SHORT = 4, COST_LONG = 12,
    COST_SLOT = SLOT_TRIANGLE_QWORDS * 2,
    COST_GROUP = COST_PARTS * COST_SLOT,
    COST_DP_MASK = 0x800, COST_CLEAR_MASK = 0x555, COST_IP2 = 0x400,
    COST_BAD_STATE = 0x100,
};
enum {
    COST_NOP, COST_W1, COST_W2, COST_W3, COST_W4, COST_TALL, COST_W8,
    COST_W16, COST_W32, COST_W64, COST_W128, COST_UNALIGNED, COST_SPLIT,
    COST_PAGE_END, COST_PAGE_CROSS, COST_SHAPES,
};
static const struct cost_shape { uint8_t x, width, rows, parts; } cost_shapes[COST_SHAPES] COST_DATA = {
    {16, 0, 0, 0}, {16, 1, 16, 1}, {16, 2, 16, 1}, {16, 3, 16, 1},
    {16, 4, 16, 1}, {16, 4, 32, 1}, {16, 8, 16, 1}, {16, 16, 16, 1},
    {16, 32, 16, 1}, {16, 64, 16, 1}, {16, 128, 16, 1}, {17, 4, 16, 1},
    {16, 8, 16, 4}, {208, 32, 16, 1}, {220, 32, 16, 1},
};
enum {
    COST_BASE, COST_READ, COST_COMPARE, COST_UPDATE, COST_COMPARE_READ, COST_UPDATE_READ,
    COST_TEXTURE, COST_TEXTURE_READ, COST_TITLE,
};
static const uint32_t cost_modes[] COST_DATA = {
    0x00552000, 0x00552040, 0x00552010, 0x00552030, 0x00552050, 0x00552070,
    0x00552000, 0x00552040, 0x00442478,
};
enum { COST_FAR, COST_NEAR, COST_CLUSTERED, COST_ALTERNATE };
struct cost_case { uint8_t shape, groups, mode, seed; };

enum { COST_EXTRA_READ, COST_EXTRA_COMPARE_FAR, COST_EXTRA_UPDATE_FAR };
static const struct cost_case cost_extra[] COST_DATA = {
    [COST_EXTRA_READ] = {COST_W32, COST_LONG, COST_READ, COST_FAR},
    [COST_EXTRA_COMPARE_FAR] = {COST_W32, COST_LONG, COST_COMPARE, COST_FAR},
    [COST_EXTRA_UPDATE_FAR] = {COST_W32, COST_LONG, COST_UPDATE, COST_FAR},
    {COST_W32, COST_LONG, COST_COMPARE_READ, COST_FAR}, {COST_W32, COST_LONG, COST_UPDATE_READ, COST_FAR},
    {COST_W32, COST_LONG, COST_COMPARE, COST_NEAR}, {COST_W32, COST_LONG, COST_UPDATE, COST_NEAR},
    {COST_W32, COST_LONG, COST_COMPARE_READ, COST_NEAR}, {COST_W32, COST_LONG, COST_UPDATE_READ, COST_NEAR},
    {COST_W32, COST_LONG, COST_COMPARE, COST_CLUSTERED}, {COST_W32, COST_LONG, COST_COMPARE, COST_ALTERNATE},
    {COST_W32, COST_LONG, COST_UPDATE, COST_CLUSTERED}, {COST_W32, COST_LONG, COST_UPDATE, COST_ALTERNATE},
    {COST_W32, COST_LONG, COST_UPDATE_READ, COST_CLUSTERED}, {COST_W32, COST_LONG, COST_UPDATE_READ, COST_ALTERNATE},
    {COST_W32, COST_LONG, COST_TEXTURE, COST_FAR}, {COST_W32, COST_LONG, COST_TEXTURE_READ, COST_FAR},
};
static const struct cost_case cost_publication[] COST_DATA = {
    {COST_W64, 1, COST_TEXTURE_READ, COST_FAR}, {COST_W128, 1, COST_TEXTURE_READ, COST_FAR},
    {COST_W64, 1, COST_TITLE, COST_FAR}, {COST_W128, 1, COST_TITLE, COST_FAR},
};
static const uint16_t cost_ages[] COST_DATA = {128, 208, 352, 576, 896};
static const uint16_t cost_entry_ages[] COST_DATA = {64, 96, 128, 192, 256};
static const uint8_t cost_observers[] COST_DATA = {SLOT_CAUSE, SLOT_TERMINAL, SLOT_IRQ};
enum {
    COST_EDGES = sizeof cost_observers,
    COST_EXTRA = sizeof cost_extra / sizeof *cost_extra,
    COST_PUBLICATION = sizeof cost_publication / sizeof *cost_publication,
    COST_AGES = sizeof cost_ages / sizeof *cost_ages,
    COST_MATRIX = (COST_SHAPES * 2 + COST_EXTRA) * COST_EDGES,
    COST_TUPLES = 2,
    COST_BLOCK = COST_EDGES + COST_TUPLES + SPAN_TAPS * COST_AGES,
    COST_VISITS = COST_MATRIX + COST_PUBLICATION * COST_BLOCK,
};

struct cost_devices {
    uint32_t vi_control, h_start, v_start, beam, ri, sp, ai_len, ai_status, pi, si, mask, cause;
};

struct cost_row {
    struct slot_clock clock;
    uint32_t sequence, visit, errors, shape, mode, seed, groups, tap;
    uint32_t x, width, rows, parts, primitives, spans, pixels, words, page_rows, mode_word, opcode;
    uint32_t color_before, depth_before, color_hash, depth_hash, changed_color, changed_depth;
    uint32_t command_hash, prefix_hash, primer_hash, current, end, status, raw_mi, ack, ri_before, ri_after;
    uint32_t initial[2], settled[2];
};

struct cost_packet {
    uint32_t magic, version, complete, count, errors, stride, list, color, depth, texture, code;
    uint32_t pitch, y, slot_words, group_words, texture_hash, status_before, status_timed;
    struct cost_devices before, after;
    struct cost_row rows[SLOT_VISITS][COST_VISITS];
};
#define cost_report (*(struct cost_packet *)r0e_report)
static volatile uint32_t *const cost_mi_mask = (void *)0xa430000c;
static volatile const uint32_t *const cost_ri = (void *)0xa4700010;

extern const uint32_t accu_rdp_quiet_irq[], accu_rdp_quiet_irq_end[];

_Static_assert(COST_LONG * COST_GROUP + 4 <= UPPER_WORDS + LOWER_WORDS &&
               sizeof cost_report + R0E_PACKET_OFFSET + 64 <= ACCU_probe_packet_BYTES &&
               sizeof(struct cost_row) == 256 && offsetof(struct cost_packet, rows) == 168 &&
               WIDTH % 4 == 0 && COST_Y + 32 <= HEIGHT, "SPX1 packet and surface placement");

static inline uint32_t cost_cause(void)
{
    uint32_t v;
    __asm__ volatile("mfc0 %0,$13" : "=r"(v) :: "memory");
    return v;
}

static COST_CODE void cost_state(struct cost_devices *d)
{
    *d = (struct cost_devices){vi[0], vi[9], vi[10], vi[4], *cost_ri, *sp, ai[1],
                              ai[3], *pi, *si, *cost_mi_mask, cost_cause()};
}

static COST_CODE void cost_mask(uint32_t mask)
{
    uint32_t command = COST_CLEAR_MASK;
    for (unsigned i = 0; i < 6; ++i)
        if (mask & (1u << i))
            command ^= 3u << (2 * i);
    *cost_mi_mask = command;
    sync_bus();
}

static COST_CODE void cost_plan(struct cost_row *r, unsigned key)
{
    struct cost_case c;
    unsigned index;
    if (key < COST_MATRIX) {
        index = key / COST_EDGES;
        c = index < COST_SHAPES * 2 ?
            (struct cost_case){index / 2, index & 1 ? COST_LONG : COST_SHORT, COST_BASE, COST_FAR} :
            cost_extra[index - COST_SHAPES * 2];
        r->clock.observer = cost_observers[key % COST_EDGES];
        r->clock.age = 128;
    } else {
        index = key - COST_MATRIX;
        c = cost_publication[index / COST_BLOCK];
        const unsigned cut = index % COST_BLOCK;
        if (cut < COST_EDGES) {
            r->clock.observer = cost_observers[cut];
            r->clock.age = 128;
        } else if (cut < COST_EDGES + COST_TUPLES) {
            r->clock.observer = SLOT_TUPLE;
            r->clock.age = cut == COST_EDGES ? 128 : 384;
        } else {
            const unsigned pixel = cut - COST_EDGES - COST_TUPLES;
            r->clock.observer = SLOT_QWORD;
            r->tap = pixel / COST_AGES;
            const uint16_t *const ages = r->tap == SPAN_ENTRY ? cost_entry_ages : cost_ages;
            r->clock.age = ages[pixel % COST_AGES];
        }
    }
    const struct cost_shape *const g = &cost_shapes[c.shape];
    r->shape = c.shape;
    r->mode = c.mode;
    r->seed = c.seed;
    r->groups = c.groups;
    r->x = g->x;
    r->width = g->width;
    r->rows = g->rows;
    r->parts = g->parts;
    r->primitives = g->parts * c.groups;
    r->spans = g->rows * c.groups;
    r->pixels = r->spans * g->width;
    r->words = r->spans * ((g->x % 4 + g->width + 3) / 4);
    r->mode_word = cost_modes[c.mode];
    const bool z = r->mode_word & 0x10, textured = c.mode >= COST_TEXTURE;
    r->opcode = c.shape ? 0x0c + (textured ? 2 : 0) + z : 0;
    r->clock.start = cost_report.list;
    r->clock.final = r->clock.initial = cost_report.list + (c.groups * COST_GROUP + 2) * 4;
    if (r->clock.observer == SLOT_QWORD) {
        const unsigned offset = r->tap == SPAN_MIDDLE ? r->width / 2 :
                                r->tap == SPAN_FAR ? r->width - 4 : 0;
        const unsigned y = COST_Y + (r->tap == SPAN_SECOND);
        r->clock.pixel = (uintptr_t)UncachedAddr(arena.color + GUARDS + y * WIDTH + r->x + offset);
    }
    if (g->width)
        for (unsigned y = COST_Y; y < COST_Y + g->rows; ++y) {
            const unsigned address = cost_report.color + 2 * (y * WIDTH + g->x);
            r->page_rows += (address >> 11) != ((address + 2 * g->width - 1) >> 11);
        }
    r->page_rows *= r->groups;
}

static COST_CODE bool cost_near(const struct cost_row *r, unsigned row)
{
    return r->seed == COST_NEAR ||
           (r->seed == COST_CLUSTERED && row < r->rows / 2) ||
           (r->seed == COST_ALTERNATE && (row & 1));
}

static COST_CODE void cost_draw(uint32_t *out, const struct cost_row *r, unsigned group, unsigned part)
{
    const bool textured = r->mode >= COST_TEXTURE;
    const unsigned height = r->rows / r->parts, top = (COST_Y + part * height) * 4;
    const unsigned bottom = top + height * 4, right = (r->x + r->width) << 16;
    out[0] = (r->opcode << 24) | 0x800000 | bottom;
    out[1] = (bottom << 16) | top;
    out[2] = out[6] = right;
    out[4] = r->x << 16;
    out[8] = out[9] = 0x00ff00ff;
    if (textured)
        out[25] = 0x40000000;
    if (r->mode_word & 0x10)
        out[textured ? 40 : 24] = (0x4e00u - group * 0x40) << 16;
}

static COST_CODE void cost_build(struct cost_row *r)
{
    const unsigned body = r->groups * COST_GROUP;
    memset(arena.upper, 0, (body + 2) * sizeof(uint32_t));
    for (unsigned group = 0; group < r->groups; ++group)
        for (unsigned part = 0; part < r->parts; ++part)
            cost_draw(arena.upper + group * COST_GROUP + part * COST_SLOT, r, group, part);
    arena.upper[body] = 0xe9000000;
    arena.upper[body + 2] = CREDIT_GUARD;
    data_cache_hit_writeback(arena.upper, (body + 3) * sizeof(uint32_t));
    sync_bus();
    r->command_hash = hash(UncachedAddr(arena.upper), (body + 2) * 2);
    r->prefix_hash = hash(UncachedAddr(arena.upper), COST_GROUP * 2);
}

static COST_CODE bool cost_drain(uint32_t end)
{
    const uint32_t start = TICKS_READ();
    do {
        /* Either public endpoint can arrive first. This wait runs outside
           the sampler, after its last captured read. */
        if ((*mi & MI_DP) && dp[CURRENT] == end && !(dp[STATUS] & (BUSY | FREEZE)))
            return true;
    } while (TICKS_READ() - start < LIMIT);
    return false;
}

static COST_CODE bool cost_prime(struct cost_row *r)
{
    const unsigned extent = (((WIDTH - 1) * 4) << 12) | (HEIGHT - 1) * 4;
    const uint32_t clear[] = {
        0xe7000000, 0, 0xed000000, (WIDTH * 4 << 12) | HEIGHT * 4,
        0xef300000, 0, 0xff100000 | (WIDTH - 1), cost_report.depth,
        0xf7000000, (FAR_Z << 16) | FAR_Z, 0xf6000000 | extent, 0,
        0xe7000000, 0, 0xff100000 | (WIDTH - 1), cost_report.color,
        0xf7000000, (BG << 16) | BG, 0xf6000000 | extent, 0,
        0xe7000000, 0, 0xfe000000, cost_report.depth,
    };
    data_cache_hit_writeback_invalidate(arena.color, sizeof arena.color);
    data_cache_hit_writeback_invalidate(arena.depth, sizeof arena.depth);
    volatile uint16_t *const color = UncachedAddr(arena.color);
    volatile uint16_t *const depth = UncachedAddr(arena.depth);
    for (unsigned i = 0; i < GUARDS; ++i) {
        const unsigned tail = GUARDS + WIDTH * HEIGHT + i;
        color[i] = color[tail] = depth[i] = depth[tail] = GUARD;
    }
    memcpy(arena.prime, clear, sizeof clear);
    uint32_t *out = arena.prime + sizeof clear / sizeof *clear;
    const uint64_t combiner = r->mode >= COST_TEXTURE ? RDPQ_COMBINER_TEX_SHADE : RDPQ_COMBINER_SHADE;
    command(&out, R0E_MODE_HIGH, r->mode_word);
    command(&out, 0xfc000000 | ((combiner >> 32) & 0xffffff), (uint32_t)combiner);
    command(&out, 0xf5100400, 0x00080200);
    command(&out, 0xf2000000, (28 << 12) | 28);
    r0e_upload(&out);  /* Same completed setup even for untextured draws. */
    command(&out, 0xe9000000, 0);
    data_cache_hit_writeback(arena.prime, (out - arena.prime) * sizeof *out);
    sync_bus();
    r->primer_hash = hash(UncachedAddr(arena.prime), (out - arena.prime) * 2);
    dp[START] = PhysicalAddr(arena.prime);
    sync_bus();
    dp[END] = PhysicalAddr(out);
    sync_bus();
    if (!cost_drain(PhysicalAddr(out))) {
        r->current = dp[CURRENT];
        r->end = dp[END];
        r->status = dp[STATUS];
        r->raw_mi = *mi;
        return false;
    }
    ack_dp();
    volatile uint16_t *const z = depth + GUARDS;
    for (unsigned y = 0; y < r->rows; ++y) {
        const uint16_t seed = cost_near(r, y) ? 0 : FAR_Z;
        for (unsigned x = 0; x < r->width; ++x)
            z[(COST_Y + y) * WIDTH + r->x + x] = seed;
    }
    sync_bus();
    return quiet();
}

static COST_CODE void cost_surface(struct cost_row *r, bool before)
{
    const volatile uint16_t *c = UncachedAddr(arena.color + GUARDS);
    const volatile uint16_t *z = UncachedAddr(arena.depth + GUARDS);
    uint32_t color = 2166136261u, depth = 2166136261u;
    for (unsigned y = 0; y < HEIGHT; ++y) {
        const bool in_rows = y >= COST_Y && y < COST_Y + r->rows;
        const bool near = in_rows && cost_near(r, y - COST_Y);
        for (unsigned x = 0; x < WIDTH; ++x) {
            const bool covered = in_rows && x >= r->x && x < r->x + r->width;
            const uint16_t cv = *c++, zv = *z++;
            const uint16_t seed = covered && near ? 0 : FAR_Z;
            const bool pass = covered && !near && !before;
            const bool written_z = pass && (r->mode_word & 0x20);
            if ((cv != BG) != pass || (zv != seed) != written_z)
                r->errors |= SLOT_BAD_PIXELS;
            if (!before) {
                r->changed_color += cv != BG;
                r->changed_depth += zv != seed;
            }
            color = (color ^ cv) * 16777619u;
            depth = (depth ^ zv) * 16777619u;
        }
    }
    const volatile uint16_t *const gc = UncachedAddr(arena.color), *const gz = UncachedAddr(arena.depth);
    for (unsigned i = 0; i < GUARDS; ++i) {
        const unsigned tail = GUARDS + WIDTH * HEIGHT + i;
        if (gc[i] != GUARD || gz[i] != GUARD || gc[tail] != GUARD || gz[tail] != GUARD)
            r->errors |= SLOT_BAD_PIXELS;
    }
    if (before) {
        r->color_before = color;
        r->depth_before = depth;
    } else {
        r->color_hash = color;
        r->depth_hash = depth;
    }
}

static COST_CODE unsigned cost_check_observer(const struct cost_row *r)
{
    const struct slot_clock *const s = &r->clock;
    const struct r0e_word *const hit = &s->reads[0], *const old = &s->reads[1];
    if (s->observer <= SLOT_IRQ)
        return slot_check(&(struct slot_row){.clock = *s});
    if (!hit->hi ||
        !accu_timing_at_most(s->offer.lo - s->gate, 16) ||
        !accu_timing_at_most(s->offer.hi - s->offer.lo, 128) ||
        !accu_timing_at_most(hit->hi - hit->lo, 128))
        return SLOT_BAD_TIMING;
    if (s->observer == SLOT_CAUSE)
        return !(hit->value & COST_IP2) || (old->value & COST_IP2) ? COST_BAD_STATE : 0;
    if (!accu_timing_at_most(hit->lo - s->gate - s->age, 32))
        return SLOT_BAD_TIMING;
    const uint32_t observed[2] = {hit->value, old->value};
    for (unsigned i = 0; i < 2; ++i) {
        if (r->initial[i] != ((BG << 16) | BG) || r->settled[i] == r->initial[i])
            return SLOT_BAD_PIXELS;
        for (unsigned shift = 0; shift < 32; shift += 16) {
            const uint16_t pixel = observed[i] >> shift;
            if (pixel != BG && pixel != (uint16_t)(r->settled[i] >> shift))
                return SLOT_BAD_PIXELS;
        }
    }
    return 0;
}

static COST_CODE bool cost_visit(struct cost_row *r, bool *installed, bool *has_image)
{
    cost_build(r);
    if (!cost_prime(r)) {
        r->errors |= SLOT_BAD_SETUP;
        return false;
    }
    cost_surface(r, true);
    const bool quiet_clock = r->clock.observer >= SLOT_CAUSE;
    if (!*has_image || quiet_clock != *installed) {
        const uint32_t *const code = quiet_clock ? accu_rdp_quiet_irq : accu_rdp_slot_observer;
        const uint32_t *const end = quiet_clock ? accu_rdp_quiet_irq_end : accu_rdp_slot_observer_end;
        if ((uintptr_t)end - (uintptr_t)code > ACCU_rdp_0e_code_BYTES) {
            r->errors |= SLOT_BAD_SETUP;
            return false;
        }
        accu_install_code(ACCU_SCRATCH(rdp_0e_code), code, (uintptr_t)end - (uintptr_t)code);
        *installed = quiet_clock;
        *has_image = true;
    }
    volatile const uint32_t *const pixel = (void *)(uintptr_t)r->clock.pixel;
    if (r->clock.observer == SLOT_QWORD) {
        r->initial[0] = pixel[0];
        r->initial[1] = pixel[1];
    }
    r->ri_before = *cost_ri;
    if (!quiet() || (cost_cause() & COST_IP2)) {
        r->errors |= COST_BAD_STATE;
        return false;
    }
    slot_live = r->clock;
    ((void (*)(struct slot_clock *))ACCU_SCRATCH(rdp_0e_code))(&slot_live);
    r->clock = slot_live;
    const bool drained = cost_drain(r->clock.final);
    r->raw_mi = *mi;
    r->current = dp[CURRENT];
    r->end = dp[END];
    r->status = dp[STATUS];
    if (!drained || !(r->raw_mi & MI_DP) || r->current != r->clock.final || r->end != r->clock.final ||
        (r->status & (BUSY | FREEZE))) {
        r->errors |= SLOT_BAD_DP;
        return false;
    }
    ack_dp();
    r->ack = *mi;
    r->ri_after = *cost_ri;
    if ((r->ack & MI_DP) || !quiet() || (cost_cause() & COST_IP2) ||
        *cost_mi_mask != MI_DP || vi[0] || vi[9] || vi[10] != R0E_EMPTY_V)
        r->errors |= COST_BAD_STATE;
    if (r->clock.observer == SLOT_QWORD) {
        r->settled[0] = pixel[0];
        r->settled[1] = pixel[1];
    }
    cost_surface(r, false);
    const unsigned words = (r->clock.final - r->clock.start) / 4;
    volatile const uint32_t *const list = UncachedAddr(arena.upper);
    if (list[words] != CREDIT_GUARD ||
        hash((volatile const uint16_t *)list, words * 2) != r->command_hash ||
        hash(UncachedAddr(arena.texture[0]), TILE_TEXELS) != cost_report.texture_hash)
        r->errors |= SLOT_BAD_INPUT;
    r->errors |= cost_check_observer(r);
    return true;
}

static COST_CODE unsigned cost_pairs(void)
{
    unsigned flags = 0;
    for (unsigned v = 0; v < SLOT_VISITS; ++v)
        for (unsigned i = 0; i < COST_VISITS; ++i) {
            const struct cost_row *const r = &cost_report.rows[v][i];
            const unsigned group = i < COST_MATRIX ? i - i % COST_EDGES :
                                   i - (i - COST_MATRIX) % COST_BLOCK;
            const struct cost_row *const ref = &cost_report.rows[0][group];
            if (r->command_hash != ref->command_hash || r->primer_hash != ref->primer_hash ||
                r->color_before != ref->color_before || r->depth_before != ref->depth_before ||
                r->color_hash != ref->color_hash || r->depth_hash != ref->depth_hash)
                flags |= SLOT_BAD_INPUT;
            if (r->mode == COST_BASE) {
                const struct cost_row *const short_row = &cost_report.rows[0][r->shape * 2 * COST_EDGES];
                if (r->prefix_hash != short_row->prefix_hash ||
                    (r->shape == COST_SPLIT &&
                     r->color_hash != cost_report.rows[0][(COST_W8 * 2 + (r->groups == COST_LONG)) * COST_EDGES].color_hash))
                    flags |= SLOT_BAD_INPUT;
            }
        }
    return flags;
}

static COST_CODE int32_t cost_lower_delta(const struct cost_row *a, const struct cost_row *b)
{
    const struct slot_clock *const ac = &a->clock, *const bc = &b->clock;
    const uint32_t a_lo = ac->reads[1].hi ? ac->reads[1].lo : ac->offer.lo;
    return (int32_t)(a_lo - ac->offer.hi) - (int32_t)(bc->reads[0].hi - bc->offer.lo);
}

static COST_CODE void cost_grade(void)
{
    const unsigned extras = COST_SHAPES * 2;
    for (unsigned i = 0; i < SLOT_VISITS; ++i) {
        const struct cost_row *const row = cost_report.rows[i];
        /* Use only the resolved directions from the physical scout.
           Keep the absolute coefficients and other signed contrasts raw. */
        (void)accu_timing_at_least(cost_lower_delta(&row[(2 * COST_TALL + 1) * COST_EDGES],
                                                 &row[(2 * COST_W8 + 1) * COST_EDGES]), 1);
        (void)accu_timing_at_least(cost_lower_delta(&row[(extras + COST_EXTRA_UPDATE_FAR) * COST_EDGES],
                                                 &row[(extras + COST_EXTRA_COMPARE_FAR) * COST_EDGES]), 1);
    }
}

static COST_CODE void rdp_span_cost_scope(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_rdp_claim(result) || !accu_probe_claim_ai_video(result))
        return;
    accu_on_cleanup(r0e_restore);
    FIXTURE_CLEAR(PROBE_WORKSPACE);
    struct cost_packet *const p = &cost_report;
    memset(p, 0, sizeof *p);
    p->magic = COST_MAGIC;
    p->version = 1;
    p->count = SLOT_VISITS * COST_VISITS;
    p->stride = sizeof(struct cost_row);
    p->list = PhysicalAddr(arena.upper);
    p->color = report.framebuffer = PhysicalAddr(arena.color + GUARDS);
    p->depth = report.depth = PhysicalAddr(arena.depth + GUARDS);
    p->texture = PhysicalAddr(arena.texture[0]);
    p->code = (uintptr_t)ACCU_SCRATCH(rdp_0e_code);
    p->pitch = WIDTH;
    p->y = COST_Y;
    p->slot_words = COST_SLOT;
    p->group_words = COST_GROUP;
    p->status_before = C0_STATUS();
    const uint32_t mask = *cost_mi_mask;
    bool has_image = false, installed = false;
    disable_interrupts();
    p->status_timed = C0_STATUS();
    cost_mask(MI_DP);
    if (!prepare_ai() || !quiet() || !latch_stop_video() || (p->status_timed & 1)) {
        p->errors = SLOT_BAD_SETUP;
        goto export;
    }
    cost_state(&p->before);
    for (unsigned i = 0; i < TILE_TEXELS; ++i)
        arena.texture[0][i] = texel[0];
    data_cache_hit_writeback(arena.texture, sizeof arena.texture);
    p->texture_hash = hash(UncachedAddr(arena.texture[0]), TILE_TEXELS);
    for (unsigned v = 0; v < SLOT_VISITS; ++v)
        for (unsigned i = 0; i < COST_VISITS; ++i) {
            const unsigned key = v ? COST_VISITS - i - 1 : i;
            struct cost_row *const r = &p->rows[v][key];
            r->visit = v;
            r->sequence = ++p->complete;
            cost_plan(r, key);
            const bool done = cost_visit(r, &installed, &has_image);
            p->errors |= r->errors;
            if (!done)
                goto export;
        }
    p->errors |= cost_pairs();
    if (!p->errors)
        cost_grade();
export:
    cost_state(&p->after);
    cost_mask(mask);
    enable_interrupts();
    data_cache_hit_writeback(p, sizeof *p);
    accu_probe_capture(PROBE_ID, p, sizeof *p);
    accu_exact_scored(result, p->errors, SLOT_BAD_TIMING);
}
