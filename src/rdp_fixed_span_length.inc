#define FSL_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.117.fixed_span_length")))
#define FSL_DATA __attribute__((section(".rodata.accu64.after_scopes.final.117.fixed_span_length")))

enum {
    FSL_MAGIC = 0x46534c31, /* FSL1 */
    FSL_FIRST_X = NCT_LEFT, FSL_SECOND_X = NCT_RIGHT + 16,
    FSL_PHASES = NCH_PHASES, FSL_STEP = NCH_STEP, FSL_ROWS = NCH_HEIGHT,
    FSL_MODE_HIGH = 0xef882c3f, FSL_WIDTH_CLASSES = 4,
    FSL_PLACEMENTS = FSL_WIDTH_CLASSES * FSL_PHASES,
    FSL_COHORT = NCH_COHORT, FSL_VISITS = FSL_PLACEMENTS * VISITS * FSL_COHORT,
};
static const uint8_t fsl_widths[FSL_WIDTH_CLASSES] FSL_DATA = {4, 8, 16, 32};

struct fsl_extent {
    uint16_t first, end;
    uint8_t qwords, blocks;
};
struct fsl_geometry {
    uint32_t width, left, right, color_hash, command_hash;
    struct nct_counts draw[NCT_DRAWS];
    struct fsl_extent spans[2][FSL_ROWS];
};
struct fsl_packet {
    struct ncc_header header;
    uint32_t height, start_y, span_rows, pitch, placements, mode_high, phase_step;
    struct fsl_geometry geometry[FSL_PLACEMENTS];
    struct nct_row rows[FSL_VISITS];
};
#define fsl_report (*(struct fsl_packet *)ACCU_SCRATCH(probe_packet))

_Static_assert(sizeof(struct fsl_extent) == 6 && sizeof(struct fsl_geometry) == 1592 &&
               offsetof(struct fsl_packet, rows) == 51092 &&
               sizeof fsl_report <= NARROW_LIVE_OFFSET &&
               (FSL_SECOND_X - FSL_FIRST_X) * 2 % 64 == 0 && PTP_PITCH * 2 % 64 == 0 &&
               FSL_FIRST_X + (FSL_PHASES - 1) * FSL_STEP + 32 < FSL_SECOND_X &&
               FSL_SECOND_X + (FSL_PHASES - 1) * FSL_STEP + 32 <= PTP_PITCH &&
               NCC_DRAW_X + NCC_SLOPE * (NCC_DRAW_Y + NCC_DRAW_ROWS - NCT_Y) <= FSL_FIRST_X &&
               NCT_Y + FSL_ROWS == NCT_HEIGHT && 2 * FSL_STEP == 8,
               "FSL1 unaliased flat spans, early cursor and packet layout");

static FSL_CODE void fsl_place(struct fsl_geometry *g, unsigned index)
{
    const unsigned shift = index % FSL_PHASES * FSL_STEP;
    *g = (struct fsl_geometry){
        .width = fsl_widths[index / FSL_PHASES], .left = FSL_FIRST_X + shift, .right = FSL_SECOND_X + shift,
    };
}

static FSL_CODE uint32_t fsl_stage(const struct fsl_geometry *g)
{
    memset(COMMANDS, 0, NCC_LIST_BYTES);
    uint32_t *const first = COMMANDS + 2 * NCC_LEADING;
    ncc_draw(first, NCC_DRAW_X, NCC_DRAW_Y, NCC_DRAW_ROWS, 0);
    for (unsigned lane = 0; lane < 2; ++lane) {
        uint32_t *const draw = first + (lane + 1) * PTP_TRIANGLE_WORDS;
        const unsigned x = lane ? g->right : g->left;
        ncc_draw(draw, x, NCT_Y, FSL_ROWS, lane + 1);
        /* The split is on the bottom edge. XH is the left major edge
           and XM is the right edge for the entire populated Y range. */
        draw[2] = (x + g->width) << 16;
        draw[6] = draw[2];
        draw[7] = 0;
    }
    COMMANDS[NCC_LIST_BYTES / 4 - 2] = 0xe9000000;
    COMMANDS[-1] = COMMANDS[NCC_LIST_BYTES / 4] = NCC_LIST_GUARD;
    data_cache_hit_writeback(COMMANDS - 1, NCC_LIST_BYTES + 8);
    return hash(UncachedAddr(COMMANDS), NCC_LIST_BYTES / 4);
}

static FSL_CODE void fsl_color(struct fsl_geometry *g, struct ncc_row *r)
{
    struct nct_counts counts[NCT_DRAWS] = {0};
    const volatile uint16_t *const backing = footprint_surface(PTP_COLOR);
    const volatile uint16_t *const pixels = backing + GUARDS;
    const bool first = !g->draw[0].pixels;
    bool valid = true, stable = true;
    for (unsigned i = 0; i < GUARDS; ++i)
        valid &= backing[i] == GUARD && backing[NCT_PIXELS + GUARDS + i] == GUARD;

    for (unsigned y = 0; y < NCT_HEIGHT; ++y) {
        const struct nct_span predecessor = nct_span(NULL, y, 0, 0);
        const unsigned start[] = {predecessor.inner_lo, g->left, g->right};
        const bool spans = y >= NCT_Y && y < NCT_Y + FSL_ROWS;
        const unsigned end[] = {
            predecessor.inner_hi, spans ? g->left + g->width : g->left, spans ? g->right + g->width : g->right,
        };
        /* Rows above the successors still belong to the first draw,
           whose top edge extends farther right than the first lane. */
        const unsigned limit[] = {spans ? g->left : PTP_PITCH, spans ? g->right : PTP_PITCH, PTP_PITCH};
        unsigned x = 0;
        for (unsigned draw = 0; draw < NCT_DRAWS; ++draw) {
            unsigned left = 0, right = 0, changed = 0;
            for (; x < limit[draw]; ++x) {
                const uint16_t value = pixels[y * PTP_PITCH + x];
                const bool painted = value != BG;
                valid &= painted == (x >= start[draw] && x < end[draw]);
                if (painted) {
                    const unsigned channel = 11 - 5 * draw;
                    valid &= ((value >> channel) & 31) >= 24;
                    if (!changed)
                        left = x;
                    right = x + 1;
                    ++changed;
                }
            }
            counts[draw].pixels += changed;
            counts[draw].rows += changed != 0;
            if (changed)
                counts[draw].words += (right - 1) / 2 - left / 2 + 1;
            if (draw && spans) {
                struct fsl_extent *const row = &g->spans[draw - 1][y - NCT_Y];
                const unsigned lo = PTP_COLOR + (y * PTP_PITCH + left) * 2;
                const unsigned hi = PTP_COLOR + (y * PTP_PITCH + right) * 2 - 1;
                const struct fsl_extent seen = {
                    .first = left, .end = right,
                    .qwords = changed ? hi / 8 - lo / 8 + 1 : 0,
                    .blocks = changed ? hi / 64 - lo / 64 + 1 : 0,
                };
                valid &= right - left == changed;
                if (first)
                    *row = seen;
                else
                    stable &= row->first == seen.first && row->end == seen.end &&
                              row->qwords == seen.qwords && row->blocks == seen.blocks;
            }
        }
    }
    r->color_hash = hash((const volatile uint32_t *)backing, NCT_BYTES / 4);
    if (!valid)
        r->flags |= BAD_RENDER;
    if (first) {
        memcpy(g->draw, counts, sizeof counts);
        g->color_hash = r->color_hash;
        g->command_hash = r->command_hash;
    } else if (!stable || memcmp(g->draw, counts, sizeof counts) ||
               g->color_hash != r->color_hash || g->command_hash != r->command_hash) {
        r->flags |= BAD_PAIR;
    }
}

static FSL_CODE void raster_fixed_span_length(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_video(result))
        return;
    const uint32_t status = C0_STATUS();
    C0_WRITE_STATUS(status & ~1u);

    struct fsl_packet *const packet = &fsl_report;
    struct ncc_header *const p = &packet->header;
    *p = (struct ncc_header){
        .magic = FSL_MAGIC, .version = 1, .count = FSL_VISITS, .stride = sizeof(struct nct_row),
        .list = PhysicalAddr(COMMANDS), .end = PhysicalAddr(COMMANDS) + NCC_LIST_BYTES,
        .scan = PhysicalAddr(SCAN), .color = PTP_COLOR, .source = PTP_SOURCE, .code = RASTER_CODE,
        .draw_qwords = PTP_TRIANGLE_WORDS / 2, .leading = NCC_LEADING, .phase = RASTER_PHASE,
        .age = RASTER_AGE, .step = NCC_STEP, .mode = MTE_RENDER_MODE, .v_window = V_WINDOW, .h_open = H_OPEN,
        .seed_age = NCC_SEED_AGE, .sp = *sp, .vi_control = VI_CONTROL,
    };
    packet->height = NCT_HEIGHT;
    packet->start_y = NCT_Y;
    packet->span_rows = FSL_ROWS;
    packet->pitch = PTP_PITCH;
    packet->placements = FSL_PLACEMENTS;
    packet->mode_high = FSL_MODE_HIGH;
    packet->phase_step = FSL_STEP;
    for (unsigned i = 0; i < FSL_PLACEMENTS; ++i)
        fsl_place(&packet->geometry[i], i);
    narrow_seed();
    p->scan_hash = hash(UncachedAddr(SCAN), SCAN_WORDS);
    p->source_hash = ptp_source();
    accu_install_code(ACCU_SCRATCH(narrow_offer_code), accu_no_z_credit_poll, RIGHT_EDGE_CODE_BYTES);
    if (!texture_scanout_video(p->scan, 0)) {
        p->flags |= BAD_SETUP;
        goto export;
    }
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned i = 0; i < FSL_PLACEMENTS; ++i) {
            const unsigned placement = visit ? FSL_PLACEMENTS - 1 - i : i;
            struct fsl_geometry *const g = &packet->geometry[placement];
            uint32_t seed = 0;
            for (unsigned j = 0; j < FSL_COHORT; ++j) {
                const struct ncc_cut cut = j ? nct_crossings[visit ? NCT_CROSSINGS - j : j - 1] :
                                               (struct ncc_cut){NCC_SEED_AGE, NCC_CURRENT};
                struct nct_row *const row = &packet->rows[p->complete++];
                row->shape = placement;
                struct ncc_row *const r = &row->sample;
                *r = (struct ncc_row){.sequence = p->complete, .visit = visit,
                    .observer = cut.observer, .age = cut.age};
                ncc_target(r, p, seed);
                bool complete = ncc_prime(p, r, NCT_HEIGHT);
                if (complete) {
                    const uint32_t commands = fsl_stage(g);
                    complete = ncc_measure(p, r, 0, commands);
                    fsl_color(g, r);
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
    const size_t bytes = offsetof(struct fsl_packet, rows) + p->complete * sizeof(struct nct_row);
    accu_probe_capture(ACCU_RDP_SECOND_YIELD_PUBLICATION, packet, bytes);
    accu_exact(result, p->flags, 0);
    if (!p->flags)
        accu_exact(result, p->complete, p->count);
}

#undef fsl_report
#undef FSL_DATA
#undef FSL_CODE
