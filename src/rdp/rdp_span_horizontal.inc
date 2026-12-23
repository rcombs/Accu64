/* SRA2 keeps the SRA1 timed image. Only the selected color word and
 * Set Color Image address change between matched visits. */
enum { H_FORWARD = 2, H_REVERSE = 3, H_MAGIC = 0x53524132 }; /* SRA2 */
enum { H_NARROW, H_WIDE, H_SHIFTED, H_LAYOUTS };
enum { H_ROW = 32, H_SHIFT = 8, H_WIDTH = 96, H_WORDS = H_WIDTH * TRI_ROWS / 2, H_FINE = 4 };
struct horizontal_row {
    struct row row;
    uint32_t witnesses[5];
};
struct horizontal_reference {
    uint32_t profile;
    uint32_t surface[H_LAYOUTS][H_WORDS];
};
struct horizontal_cell {
    uint8_t x, layout;
    uint16_t repeat, store[H_FINE], load[H_FINE];
};
static const struct horizontal_cell h_cells[] = {
    /* Refine the transitions bracketed by the sparse cuts. Each
       readback repeat has a matching standalone store. */
    {24, H_NARROW, 2528, {2416, 2440, 2544, 2568}, {2544, 2560, 2576, 2584}},
    {22, H_WIDE, 4088, {4040, 4064, 4104, 4128}, {4104, 4120, 4136, 4144}},
    {24, H_WIDE, 4088, {4040, 4064, 4104, 4128}, {4104, 4120, 4136, 4144}},
    {30, H_WIDE, 4088, {4040, 4064, 4104, 4128}, {4104, 4120, 4136, 4144}},
    {32, H_WIDE, 4116, {4100, 4116, 4132, 4144}, {4104, 4120, 4136, 4144}},
    {62, H_WIDE, 4152, {4104, 4128, 4168, 4192}, {4168, 4184, 4200, 4208}},
    {64, H_WIDE, 4152, {4104, 4128, 4168, 4192}, {4168, 4184, 4200, 4208}},
    {94, H_WIDE, 4216, {4104, 4128, 4232, 4256}, {4232, 4248, 4264, 4272}},
    {96, H_WIDE, 4216, {4168, 4192, 4232, 4256}, {4232, 4248, 4264, 4272}},
    {106, H_WIDE, 4216, {4168, 4192, 4232, 4256}, {4232, 4248, 4264, 4272}},
    {108, H_WIDE, 4216, {4168, 4192, 4232, 4256}, {4232, 4248, 4264, 4272}},
    {22, H_SHIFTED, 3960, {3912, 3936, 3976, 4000}, {3976, 3992, 4008, 4016}},
    {24, H_SHIFTED, 3960, {3912, 3936, 3976, 4000}, {3976, 3992, 4008, 4016}},
    {62, H_SHIFTED, 4024, {3976, 4000, 4040, 4064}, {4040, 4056, 4072, 4080}},
    {64, H_SHIFTED, 4024, {3976, 4000, 4040, 4064}, {4040, 4056, 4072, 4080}},
    {94, H_SHIFTED, 4088, {4040, 4064, 4104, 4128}, {4104, 4120, 4136, 4144}},
    {96, H_SHIFTED, 4088, {4040, 4064, 4104, 4128}, {4104, 4120, 4136, 4144}},
};
static const uint16_t h_coarse[][10] = {
    {2336, 2400, 2464, 2528, 2592, 2656, 2720},
    {3800, 3896, 3960, 4024, 4088, 4152, 4216, 4280, 4344, 4408},
};
enum { H_MAX_PLAN = LEN(h_cells) * (PER_MARK + 2 * LEN(h_coarse[0]) + 2 * H_FINE + 2) };
_Static_assert(sizeof(struct horizontal_row) == 192 && X + H_WIDTH == 112 &&
               (COLOR & 31) == 0 && H_SHIFT % 8 == 0 &&
               COLOR + H_SHIFT + PIXELS * 2 + 64 < TEXTURE &&
               sizeof PACKET + (H_LAYOUTS + 2 * H_MAX_PLAN) * sizeof(struct horizontal_row) +
               sizeof(struct horizontal_reference) + 64 <= ACCU_probe_packet_BYTES,
               "Horizontal capture packet and aligned color image");

static const uint8_t h_reference_x[] = {24, 22, 22};

static struct horizontal_row *horizontal_rows(struct packet *p)
{
    return (void *)p->rows;
}

static struct horizontal_reference *horizontal_reference(struct packet *p)
{
    return (void *)(horizontal_rows(p) + p->count);
}

static uint32_t h_location(unsigned layout, unsigned x)
{
    return (layout << 8) | x;
}

static void h_capture(struct packet *p, unsigned visit, unsigned location, unsigned kind, unsigned age)
{
    struct horizontal_row *const h = &horizontal_rows(p)[p->complete++];
    struct row *const r = &h->row;
    const unsigned layout = location >> 8, x = location & 255;
    *h = (struct horizontal_row){.row = {
        .visit = visit, .shape = layout != H_NARROW, .marker = location, .kind = kind, .gate = age,
    }};
    const struct surface s = {
        .color = COLOR + (layout == H_SHIFTED ? H_SHIFT : 0), .pixel = H_ROW * WIDTH + x,
        .reference = horizontal_reference(p)->surface[layout], .witnesses = h->witnesses,
        .save_reference = visit == UINT32_MAX,
    };
    capture(r, &s);
    if (!(r->prior.value & 0x20000u) || ((r->prior.value ^ r->ri_post) & ~0x10000u) ||
        r->prior.lo - r->edge_hi > 64 || r->prior.hi - r->prior.lo > 96 ||
        r->offer_lo - r->prior.hi > QDR_END_AGE + 32)
        r->flags |= BAD_WINDOW;
    p->flags |= r->flags;
}

static unsigned horizontal_plan(struct plan plan[H_MAX_PLAN])
{
    struct plan *end = plan;
    for (unsigned i = 0; i < LEN(h_cells); ++i) {
        const struct horizontal_cell *const c = &h_cells[i];
        const unsigned shape = c->layout != H_NARROW;
        *end++ = (struct plan){EARLY, shape, i, DRY};
        *end++ = (struct plan){EARLY, shape, i, PRESEED};
        *end++ = (struct plan){LATE, shape, i, LATE_STORE};
        for (unsigned k = 0; k < LEN(h_coarse[0]) && h_coarse[shape][k]; ++k) {
            const unsigned age = h_coarse[shape][k];
            *end++ = (struct plan){age, shape, i, STORE};
            *end++ = (struct plan){age, shape, i, READ};
        }
        for (unsigned k = 0; k < H_FINE; ++k) {
            *end++ = (struct plan){c->store[k], shape, i, STORE};
            *end++ = (struct plan){c->load[k], shape, i, READ};
        }
        *end++ = (struct plan){c->repeat, shape, i, STORE_READ};
    }
    return end - plan;
}

static void horizontal_controls(struct packet *p, unsigned visit, bool reverse)
{
    struct horizontal_row *const rows = horizontal_rows(p) + H_LAYOUTS + visit * p->per_visit;
    const struct row *base[LEN(h_cells)][PER_MARK] = {0};
    unsigned cell = reverse ? LEN(h_cells) - 1 : 0;
    uint32_t lo = 0, hi = UINT32_MAX;
    for (unsigned i = 0; i < p->per_visit; ++i) {
        const struct row *const r = &rows[i].row;
        if (r->marker != h_location(h_cells[cell].layout, h_cells[cell].x)) {
            if (reverse)
                --cell;
            else
                ++cell;
        }
        if (r->kind <= LATE_STORE)
            base[cell][r->kind] = r;
        const uint32_t age_lo = r->offer_lo - r->edge_hi, age_hi = r->offer_hi - r->edge_lo;
        if (age_lo > lo)
            lo = age_lo;
        if (age_hi < hi)
            hi = age_hi;
    }
    if (lo > hi)
        p->flags |= BAD_WINDOW;
    for (unsigned i = 0; i < LEN(h_cells); ++i) {
        const struct row *const dry = base[i][DRY], *const early = base[i][PRESEED], *const late = base[i][LATE_STORE];
        if (!dry || !early || !late || late->value != WORD(REPLACE) || early->value == dry->value ||
            early->value == late->value || dry->value == late->value)
            p->flags |= BAD_CONTROL;
    }
    if (p->flags)
        return;

    /* Score the separated endpoints per lane. Leave cuts in the
       transition windows in the raw trace for comparison. */
    cell = reverse ? LEN(h_cells) - 1 : 0;
    for (unsigned i = 0; i < p->per_visit; ++i) {
        struct row *const r = &rows[i].row;
        if (r->marker != h_location(h_cells[cell].layout, h_cells[cell].x))
            cell = reverse ? cell - 1 : cell + 1;
        const bool before = r->gate == h_coarse[r->shape][0];
        const bool after = r->gate == h_coarse[r->shape][r->shape ? LEN(h_coarse[0]) - 1 : 6];
        if ((r->kind == STORE && ((before && r->value != base[cell][PRESEED]->value) ||
                                 (after && r->value != WORD(REPLACE)))) ||
            (r->kind == READ && ((before && r->observed.value != WORD(BG)) ||
                                (after && r->observed.value != base[cell][DRY]->value)))) {
            r->flags |= BAD_CONTROL;
            p->flags |= BAD_CONTROL;
        }
    }
}

static void capture_horizontal(struct packet *p, unsigned profile)
{
    struct plan plan[H_MAX_PLAN];
    p->first_row = H_ROW;
    p->per_visit = horizontal_plan(plan);
    p->count = H_LAYOUTS + 2 * p->per_visit;
    struct horizontal_reference *const ref = horizontal_reference(p);
    *ref = (struct horizontal_reference){.profile = profile};
    for (unsigned i = 0; i < H_LAYOUTS; ++i) {
        h_capture(p, UINT32_MAX, h_location(i, h_reference_x[i]), DRY, EARLY);
        if (p->flags)
            return;
    }
    for (unsigned visit = 0; visit < 2; ++visit)
        for (unsigned i = 0; i < p->per_visit; ++i) {
            const bool reverse = (visit != 0) != (profile == H_REVERSE);
            const struct plan *const a = &plan[reverse ? p->per_visit - 1 - i : i];
            const struct horizontal_cell *const c = &h_cells[a->marker];
            h_capture(p, visit, h_location(c->layout, c->x), a->kind, a->age);
            if (p->flags)
                return;
        }
    for (unsigned visit = 0; visit < 2; ++visit)
        horizontal_controls(p, visit, (visit != 0) != (profile == H_REVERSE));
}

static size_t finish_horizontal(struct packet *p, size_t bytes)
{
    if (!p->complete)
        return bytes;
    memmove((uint8_t *)p + bytes, horizontal_reference(p), sizeof(struct horizontal_reference));
    return bytes + sizeof(struct horizontal_reference);
}
