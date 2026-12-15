#define NCT_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.111.no_z_tall_credit")))
#define NCT_DATA __attribute__((section(".rodata.accu64.after_scopes.final.111.no_z_tall_credit")))

enum {
    NCT_MAGIC = 0x4e435431, /* NCT1 */
    NCT_Y = 16, NCT_LEFT = 160, NCT_RIGHT = 240, NCT_HEIGHT = 144,
    NCT_PIXELS = PTP_PITCH * NCT_HEIGHT, NCT_BYTES = (NCT_PIXELS + 2 * GUARDS) * 2,
    NCT_DRAWS = 3, NCT_LATE_2 = NCC_CREDIT_3 + 1, NCT_LATE_3,
};

static const struct nct_plan {
    unsigned width, rows;
    int32_t shear;
    unsigned tap_x, tap_y;
} nct_plans[] NCT_DATA = {
    {80, 40, 0, 4, 34},
    {25, 128, 0, 0, 108},
    {25, 128, 0x4000, 28, 108}, /* A quarter pixel per row. */
};

static const uint16_t nct_color_ages[] NCT_DATA = {
    12288, 13312, 14336, 15360, 16384, 17408, 18432, 19456, 20480, 21504, 22528, 23552, 24576, 32768,
};
static const struct ncc_cut nct_crossings[] NCT_DATA = {
    {NCC_CREDIT_AGE, NCC_CREDIT_1}, {NCC_CREDIT_AGE, NCC_CREDIT_2}, {NCC_CREDIT_AGE, NCC_CREDIT_3},
    {128, NCC_TERMINAL}, {128, NCC_IRQ},
};

enum {
    NCT_SHAPES = sizeof nct_plans / sizeof *nct_plans,
    NCT_CROSSINGS = sizeof nct_crossings / sizeof *nct_crossings,
    NCT_CUTS = NCT_CROSSINGS + 2 * sizeof nct_color_ages / sizeof *nct_color_ages,
    NCT_COHORT = 1 + NCT_CUTS,
    NCT_ARMS = NCC_VISIBILITY * NCT_SHAPES, NCT_ROWS = NCT_ARMS * VISITS * NCT_COHORT,
};

struct nct_row_units { uint8_t pixels, beats, blocks, phase; };
struct nct_counts { uint32_t rows, pixels, words; };
struct nct_geometry {
    uint32_t width, rows, shear, late[2], color_hash;
    struct nct_counts draw[NCT_DRAWS];
};
struct nct_row { struct ncc_row sample; uint32_t shape; };
struct nct_packet {
    struct ncc_header header;
    uint32_t height, start_y, left, right;
    struct nct_geometry geometry[NCT_SHAPES];
    struct nct_row rows[NCT_ROWS];
};
#define nct_report (*(struct nct_packet *)ACCU_SCRATCH(probe_packet))

_Static_assert(sizeof(struct nct_geometry) == 60 && offsetof(struct nct_packet, rows) == 316 &&
               sizeof(struct nct_row) == 140 && sizeof nct_report <= NARROW_LIVE_OFFSET &&
               PTP_COLOR + NCT_BYTES < FOOTPRINT_COLOR + FOOTPRINT_REGION &&
               NCC_DRAW_X + NCC_SLOPE * (NCC_DRAW_Y + NCC_DRAW_ROWS - NCT_Y) <= NCT_LEFT &&
               NCT_LEFT + 80 <= NCT_RIGHT && NCT_RIGHT + 80 <= PTP_PITCH && NCT_Y + 128 <= NCT_HEIGHT,
               "Tall No-Z visits share the original color base and disjoint successor lanes");

static NCT_CODE uint32_t nct_stage(const struct nct_plan *plan, unsigned left, unsigned right)
{
    memset(COMMANDS, 0, NCC_LIST_BYTES);
    uint32_t *const first = COMMANDS + 2 * NCC_LEADING;
    ncc_draw(first, NCC_DRAW_X, NCC_DRAW_Y, NCC_DRAW_ROWS, 0);
    for (unsigned successor = 0; successor < 2; ++successor) {
        uint32_t *const draw = first + (successor + 1) * PTP_TRIANGLE_WORDS;
        const unsigned x = successor ? right : left;
        ncc_draw(draw, x, NCT_Y, plan->rows, successor + 1);
        draw[5] = (uint32_t)plan->shear;
        draw[6] = (x + plan->width) << 16;
        draw[7] = (uint32_t)(plan->shear - (int32_t)(plan->width * 65536 / plan->rows));
    }
    COMMANDS[NCC_LIST_BYTES / 4 - 2] = 0xe9000000;
    COMMANDS[-1] = COMMANDS[NCC_LIST_BYTES / 4] = NCC_LIST_GUARD;
    data_cache_hit_writeback(COMMANDS - 1, NCC_LIST_BYTES + 8);
    return hash(UncachedAddr(COMMANDS), NCC_LIST_BYTES / 4);
}

struct nct_span { unsigned outer_lo, inner_lo, inner_hi, outer_hi; };

static inline struct nct_span nct_span(const struct nct_plan *plan, unsigned y, unsigned draw, unsigned x)
{
    if (!draw) {
        if (y < NCC_DRAW_Y || y >= NCC_DRAW_Y + NCC_DRAW_ROWS)
            return (struct nct_span){0};
        const unsigned right = NCC_DRAW_X + NCC_SLOPE * (NCC_DRAW_Y + NCC_DRAW_ROWS - y);
        return (struct nct_span){NCC_DRAW_X, NCC_DRAW_X, right, right};
    }
    if (y < NCT_Y || y >= NCT_Y + plan->rows)
        return (struct nct_span){0};
    const unsigned row = y - NCT_Y;
    if (plan->rows == 40) {
        const unsigned right = x + 2 * (plan->rows - row);
        return (struct nct_span){x, x, right, right};
    }

    /* Accept subpixel edge coverage within the rounded envelope.
       Pixels fully inside the following row edges must be written. */
    const int32_t slope = plan->shear - (int32_t)(plan->width * 65536 / plan->rows);
    const unsigned left = x * 65536 + row * plan->shear;
    const unsigned right = (x + plan->width) * 65536 + (int32_t)row * slope;
    const unsigned next_right = right + slope;
    const unsigned right_hi = right > next_right ? right : next_right;
    const unsigned right_lo = right < next_right ? right : next_right;
    return (struct nct_span){left >> 16, (left + plan->shear + 65535) >> 16,
                             right_lo >> 16, (right_hi + 65535) >> 16};
}

static NCT_CODE void nct_measure_color(struct ncc_row *r, const struct nct_plan *plan, unsigned left, unsigned right,
                                       struct nct_counts measured[NCT_DRAWS], struct nct_row_units *units)
{
    const volatile uint16_t *const backing = footprint_surface(PTP_COLOR);
    const volatile uint16_t *const pixels = backing + GUARDS;
    bool correct = true;
    for (unsigned i = 0; i < GUARDS; ++i)
        correct &= backing[i] == GUARD && backing[NCT_PIXELS + GUARDS + i] == GUARD;

    for (unsigned y = 0; y < NCT_HEIGHT; ++y) {
        const volatile uint16_t *const line = pixels + y * PTP_PITCH;
        unsigned x = 0;
        for (unsigned draw = 0; draw < NCT_DRAWS; ++draw) {
            const struct nct_span span = nct_span(plan, y, draw, draw == 1 ? left : right);
            if (!span.outer_hi)
                continue;
            for (; x < span.outer_lo; ++x)
                correct &= line[x] == BG;
            unsigned count = 0, words = 0, last_word = PTP_PITCH;
            unsigned first = 0, last = 0;
            for (; x < span.outer_hi; ++x) {
                const uint16_t value = line[x];
                if (value != BG) {
                    const unsigned channel = 11 - 5 * draw;
                    correct &= x < span.inner_lo || x >= span.inner_hi || ((value >> channel) & 31) >= 24;
                    if (units && draw) {
                        if (!count)
                            first = x;
                        last = x;
                    }
                    ++count;
                    if (x / 2 != last_word) {
                        ++words;
                        last_word = x / 2;
                    }
                } else {
                    correct &= x < span.inner_lo || x >= span.inner_hi;
                }
            }
            if (units && draw) {
                struct nct_row_units *const row = &units[(draw - 1) * plan->rows + y - NCT_Y];
                if (count) {
                    const unsigned lo = PTP_COLOR + (y * PTP_PITCH + first) * 2;
                    const unsigned hi = PTP_COLOR + (y * PTP_PITCH + last) * 2;
                    correct &= count == last - first + 1;
                    *row = (struct nct_row_units){count, hi / 8 - lo / 8 + 1, hi / 64 - lo / 64 + 1, lo % 64};
                } else {
                    *row = (struct nct_row_units){.phase = 0xff};
                }
            }
            measured[draw].pixels += count;
            measured[draw].words += words;
            measured[draw].rows += count != 0;
        }
        for (; x < PTP_PITCH; ++x)
            correct &= line[x] == BG;
    }
    const unsigned area = plan->width * plan->rows / 2;
    correct &= measured[0].pixels == NCC_DRAW_ROWS * (NCC_DRAW_ROWS + 1) && measured[0].rows == NCC_DRAW_ROWS;
    for (unsigned draw = 1; draw < NCT_DRAWS; ++draw)
        correct &= measured[draw].pixels >= area - plan->rows && measured[draw].pixels <= area + plan->rows &&
                   measured[draw].rows + 4 >= plan->rows && measured[draw].rows <= plan->rows;

    r->color_hash = hash((const volatile uint32_t *)backing, NCT_BYTES / 4);
    if (!correct)
        r->flags |= BAD_RENDER;
}

static NCT_CODE void nct_color(struct nct_geometry *geometry, struct ncc_row *r, const struct nct_plan *plan)
{
    struct nct_counts measured[NCT_DRAWS] = {0};
    nct_measure_color(r, plan, NCT_LEFT, NCT_RIGHT, measured, NULL);
    if (!geometry->draw[0].pixels) {
        memcpy(geometry->draw, measured, sizeof measured);
        geometry->color_hash = r->color_hash;
    } else if (memcmp(geometry->draw, measured, sizeof measured) || geometry->color_hash != r->color_hash) {
        r->flags |= BAD_PAIR;
    }
}

static inline struct ncc_cut nct_cut(unsigned key)
{
    if (key < NCT_CROSSINGS)
        return nct_crossings[key];
    key -= NCT_CROSSINGS;
    return (struct ncc_cut){nct_color_ages[key / 2], NCT_LATE_2 + key % 2};
}

static NCT_CODE void raster_no_z_tall_credit(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_video(result))
        return;
    const uint32_t status = C0_STATUS();
    C0_WRITE_STATUS(status & ~1u);
    struct nct_packet *const packet = &nct_report;
    struct ncc_header *const p = &packet->header;
    *p = (struct ncc_header){
        .magic = NCT_MAGIC, .version = 1, .count = NCT_ROWS, .stride = sizeof(struct nct_row),
        .list = PhysicalAddr(COMMANDS), .end = PhysicalAddr(COMMANDS) + NCC_LIST_BYTES,
        .scan = PhysicalAddr(SCAN), .color = PTP_COLOR, .source = PTP_SOURCE, .code = RASTER_CODE,
        .draw_qwords = PTP_TRIANGLE_WORDS / 2, .leading = NCC_LEADING, .phase = RASTER_PHASE,
        .age = RASTER_AGE, .step = NCC_STEP, .mode = MTE_RENDER_MODE, .v_window = V_WINDOW, .h_open = H_OPEN,
        .seed_age = NCC_SEED_AGE, .sp = *sp, .vi_control = VI_CONTROL,
    };
    packet->height = NCT_HEIGHT;
    packet->start_y = NCT_Y;
    packet->left = NCT_LEFT;
    packet->right = NCT_RIGHT;
    for (unsigned i = 0; i < NCT_SHAPES; ++i) {
        const struct nct_plan *const plan = &nct_plans[i];
        const unsigned tap = (NCT_Y + plan->tap_y) * PTP_PITCH + plan->tap_x;
        packet->geometry[i] = (struct nct_geometry){
            .width = plan->width, .rows = plan->rows, .shear = plan->shear,
            .late = {PTP_COLOR + (tap + NCT_LEFT) * 2, PTP_COLOR + (tap + NCT_RIGHT) * 2},
        };
    }
    narrow_seed();
    p->scan_hash = hash(UncachedAddr(SCAN), SCAN_WORDS);
    p->source_hash = ptp_source();
    accu_install_code(ACCU_SCRATCH(narrow_offer_code), accu_no_z_credit_poll, RIGHT_EDGE_CODE_BYTES);
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned i = 0; i < NCT_ARMS; ++i) {
            const unsigned arm = visit ? NCT_ARMS - 1 - i : i;
            const unsigned visible = arm / NCT_SHAPES, shape = arm % NCT_SHAPES;
            struct nct_geometry *const geometry = &packet->geometry[shape];
            const struct nct_plan *const plan = &nct_plans[shape];
            if (!texture_scanout_video(p->scan, visible ? H_OPEN : 0)) {
                p->flags |= BAD_SETUP;
                goto export;
            }
            uint32_t seed = 0;
            for (unsigned j = 0; j < NCT_COHORT; ++j) {
                const struct ncc_cut cut = j ? nct_cut(visit ? NCT_CUTS - j : j - 1) :
                                               (struct ncc_cut){NCC_SEED_AGE, NCC_CURRENT};
                struct nct_row *const row = &packet->rows[p->complete++];
                row->shape = shape;
                struct ncc_row *const r = &row->sample;
                *r = (struct ncc_row){.sequence = p->complete, .visit = visit,
                    .visible = visible, .observer = cut.observer, .age = cut.age};
                const bool word = cut.observer >= NCT_LATE_2;
                const uint32_t address = word ? geometry->late[cut.observer - NCT_LATE_2] : 0;
                if (!word)
                    ncc_target(r, p, seed);
                bool complete = ncc_prime(p, r, NCT_HEIGHT);
                if (complete) {
                    complete = ncc_measure(p, r, address, nct_stage(plan, NCT_LEFT, NCT_RIGHT));
                    nct_color(geometry, r, plan);
                    if (r->sequence > 1 && r->initial != packet->rows[0].sample.initial)
                        r->flags |= BAD_PAIR;
                }
                p->flags |= r->flags;
                if (!complete)
                    goto export;
                if (!j)
                    seed = r->value;
            }
        }
export:
    if (hash(UncachedAddr(SCAN), SCAN_WORDS) != p->scan_hash)
        p->flags |= BAD_RENDER;
    C0_WRITE_STATUS(status);
    const size_t bytes = offsetof(struct nct_packet, rows) + p->complete * sizeof(struct nct_row);
    accu_probe_capture(ACCU_RDP_SECOND_YIELD_PUBLICATION, packet, bytes);
    accu_exact(result, p->flags, 0);
}

#undef nct_report
#undef NCT_DATA
#undef NCT_CODE
