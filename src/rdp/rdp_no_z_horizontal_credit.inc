#define NCH_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.112.no_z_horizontal_credit")))
#define NCH_DATA __attribute__((section(".rodata.accu64.after_scopes.final.112.no_z_horizontal_credit")))

enum {
    NCH_MAGIC = 0x4e434831, /* NCH1 */
    NCH_HEIGHT = 128, NCH_PHASES = 8, NCH_STEP = 4,
    NCH_WIDE = 33, NCH_NARROW = 25, NCH_REVERSE = 4,
    NCH_PLACEMENTS = 2 * NCH_PHASES + 2, NCH_ARMS = NCH_PLACEMENTS + 2,
    NCH_COHORT = 1 + NCT_CROSSINGS, NCH_ROWS = NCH_ARMS * VISITS * NCH_COHORT,
};

static const uint8_t nch_visible[] NCH_DATA = {0, NCH_REVERSE};

struct nch_placement {
    uint32_t width, left, right, color_hash, command_hash;
    struct nct_counts draw[NCT_DRAWS];
    struct nct_row_units units[2 * NCH_HEIGHT];
};

struct nch_packet {
    struct ncc_header header;
    uint32_t height, start_y, draw_rows, pitch, placements;
    struct nch_placement geometry[NCH_PLACEMENTS];
    struct nct_row rows[NCH_ROWS];
};
#define nch_report (*(struct nch_packet *)ACCU_SCRATCH(probe_packet))

_Static_assert(sizeof(struct nct_row_units) == 4 && sizeof(struct nch_placement) == 1080 &&
               offsetof(struct nch_packet, rows) == 19580 && sizeof nch_report <= NARROW_LIVE_OFFSET &&
               NCT_RIGHT + (NCH_PHASES - 1) * NCH_STEP + NCH_WIDE <= PTP_PITCH &&
               NCT_RIGHT + 32 + NCH_NARROW <= PTP_PITCH &&
               NCT_Y + NCH_HEIGHT == NCT_HEIGHT && PTP_PITCH * 2 % 64 == 0,
               "NCH1 fixed pitch, guarded lanes and separate live sampler");

static NCH_CODE void nch_place(struct nch_placement *g, unsigned index)
{
    const bool same = index >= 2 * NCH_PHASES;
    const unsigned shift = NCH_STEP * (same ? (index % 2) * NCH_REVERSE : index % NCH_PHASES);
    *g = (struct nch_placement){
        .width = !same && index >= NCH_PHASES ? NCH_WIDE : NCH_NARROW,
        .left = NCT_LEFT + shift,
        .right = NCT_RIGHT + shift + (same ? 16 : 0),
    };
}

static NCH_CODE void nch_color(struct nch_placement *g, struct ncc_row *r, const struct nct_plan *plan)
{
    struct nct_counts measured[NCT_DRAWS] = {0};
    struct nct_row_units units[2 * NCH_HEIGHT];
    nct_measure_color(r, plan, g->left, g->right, measured, units);
    if (!g->draw[0].pixels) {
        memcpy(g->draw, measured, sizeof measured);
        memcpy(g->units, units, sizeof units);
        g->color_hash = r->color_hash;
        g->command_hash = r->command_hash;
    } else if (g->color_hash != r->color_hash || g->command_hash != r->command_hash ||
               memcmp(g->draw, measured, sizeof measured) || memcmp(g->units, units, sizeof units)) {
        r->flags |= BAD_PAIR;
    }
}

static NCH_CODE void raster_no_z_horizontal_credit(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_video(result))
        return;
    const uint32_t status = C0_STATUS();
    C0_WRITE_STATUS(status & ~1u);
    struct nch_packet *const packet = &nch_report;
    struct ncc_header *const p = &packet->header;
    *p = (struct ncc_header){
        .magic = NCH_MAGIC, .version = 1, .count = NCH_ROWS, .stride = sizeof(struct nct_row),
        .list = PhysicalAddr(COMMANDS), .end = PhysicalAddr(COMMANDS) + NCC_LIST_BYTES,
        .scan = PhysicalAddr(SCAN), .color = PTP_COLOR, .source = PTP_SOURCE, .code = RASTER_CODE,
        .draw_qwords = PTP_TRIANGLE_WORDS / 2, .leading = NCC_LEADING, .phase = RASTER_PHASE,
        .age = RASTER_AGE, .step = NCC_STEP, .mode = MTE_RENDER_MODE, .v_window = V_WINDOW, .h_open = H_OPEN,
        .seed_age = NCC_SEED_AGE, .sp = *sp, .vi_control = VI_CONTROL,
    };
    packet->height = NCT_HEIGHT;
    packet->start_y = NCT_Y;
    packet->draw_rows = NCH_HEIGHT;
    packet->pitch = PTP_PITCH;
    packet->placements = NCH_PLACEMENTS;
    for (unsigned i = 0; i < NCH_PLACEMENTS; ++i)
        nch_place(&packet->geometry[i], i);
    narrow_seed();
    p->scan_hash = hash(UncachedAddr(SCAN), SCAN_WORDS);
    p->source_hash = ptp_source();
    accu_install_code(ACCU_SCRATCH(narrow_offer_code), accu_no_z_credit_poll, RIGHT_EDGE_CODE_BYTES);
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned i = 0; i < NCH_ARMS; ++i) {
            const unsigned arm = visit ? NCH_ARMS - 1 - i : i;
            const bool visible = arm >= NCH_PLACEMENTS;
            const unsigned placement = visible ? nch_visible[arm - NCH_PLACEMENTS] : arm;
            struct nch_placement *const geometry = &packet->geometry[placement];
            const struct nct_plan plan = {.width = geometry->width, .rows = NCH_HEIGHT};
            if (!texture_scanout_video(p->scan, visible ? H_OPEN : 0)) {
                p->flags |= BAD_SETUP;
                goto export;
            }
            uint32_t seed = 0;
            for (unsigned j = 0; j < NCH_COHORT; ++j) {
                const struct ncc_cut cut = j ? nct_crossings[visit ? NCT_CROSSINGS - j : j - 1] :
                                               (struct ncc_cut){NCC_SEED_AGE, NCC_CURRENT};
                struct nct_row *const row = &packet->rows[p->complete++];
                row->shape = placement;
                struct ncc_row *const r = &row->sample;
                *r = (struct ncc_row){.sequence = p->complete, .visit = visit,
                    .visible = visible, .observer = cut.observer, .age = cut.age};
                ncc_target(r, p, seed);
                bool complete = ncc_prime(p, r, NCT_HEIGHT);
                if (complete) {
                    const uint32_t commands = nct_stage(&plan, geometry->left, geometry->right);
                    complete = ncc_measure(p, r, 0, commands);
                    nch_color(geometry, r, &plan);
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
    const size_t bytes = offsetof(struct nch_packet, rows) + p->complete * sizeof(struct nct_row);
    accu_probe_capture(ACCU_RDP_SECOND_YIELD_PUBLICATION, packet, bytes);
    accu_exact(result, p->flags, 0);
}

#undef nch_report
#undef NCH_DATA
#undef NCH_CODE
