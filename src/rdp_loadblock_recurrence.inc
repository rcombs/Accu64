#define LPR_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.109.loadblock_recurrence")))
#define LPR_DATA __attribute__((section(".rodata.accu64.after_scopes.final.109.loadblock_recurrence")))

enum {
    LPR_MAGIC = 0x4c505231, /* LPR1 */
    LPR_PHASES = 2, LPR_SOURCES = 2, LPR_LATE_AGE = RASTER_AGE + 512,
};
static const uint16_t lpr_masks[] LPR_DATA = {
    0, 0x0001, 0x0003, 0x000f, 0x00ff, 0xffff, 0x8421, /* Spread visits slots 0, 5, 10 and 15. */
};
enum {
    LPR_CASES = sizeof lpr_masks / sizeof *lpr_masks,
    LPR_COHORT = LPR_SOURCES * LPR_CASES * RIGHT_OBSERVERS,
    LPR_ARMS = LPR_PHASES * LPR_COHORT, LPR_ROWS = VISITS * LPR_ARMS,
};

struct lpr_row {
    struct lpo_row lpo;
    uint32_t mask, age;
};
struct lpr_packet {
    uint32_t magic, version, completed, errors, count, stride, command, scan, primer_texture, sampler;
    uint32_t phase, age, step, cut1, cut2, group_bytes, repeated_groups, scan_hash, late_age;
    struct lpr_row rows[LPR_ROWS];
};
#define lpr_report (*(struct lpr_packet *)ACCU_SCRATCH(probe_packet))
extern const uint32_t accu_right_edge_launch_age[];

_Static_assert(offsetof(struct lpr_packet, rows) == 76 && sizeof(struct lpr_row) == 320 &&
               sizeof lpr_report <= NARROW_LIVE_OFFSET &&
               LPO_REPEATS == 16 && LPR_LATE_AGE <= INT16_MAX,
               "Recurrence masks, capture and sampler use the LPO1 layout");

static LPR_CODE bool lpr_install(unsigned age)
{
    uint32_t image[RIGHT_EDGE_CODE_BYTES / 4];
    const size_t slot = accu_right_edge_launch_age - accu_raster_right_edge_poll;
    const uint32_t addiu = 0x25680000u; /* addiu t0,t3,age */
    memcpy(image, accu_raster_right_edge_poll, sizeof image);
    if (slot >= sizeof image / sizeof *image || image[slot] != (addiu | RASTER_AGE))
        return false;
    image[slot] = addiu | age;
    accu_install_code(ACCU_SCRATCH(narrow_offer_code), image, sizeof image);
    return true;
}

static LPR_CODE void lpr_pairs(struct lpr_packet *p)
{
    struct count_window common[VISITS][LPR_PHASES] = {
        {{0, INT32_MAX}, {0, INT32_MAX}}, {{0, INT32_MAX}, {0, INT32_MAX}},
    };
    const struct lpr_row *const first = &p->rows[0];
    for (unsigned i = 0; i < p->completed; ++i) {
        struct lpr_row *const row = &p->rows[i];
        struct footprint_result *const r = &row->lpo.load.sample.run;
        const unsigned source = row->lpo.load.shape.source == LB_PAGE + LPO_PHASE8;
        const unsigned index = (source * LPR_CASES + r->arm) * RIGHT_OBSERVERS;
        const struct lpo_row *const list = &p->rows[index].lpo;
        const struct footprint_result *const witness = &first->lpo.load.sample.run;
        if (r->command_hash != list->load.sample.run.command_hash || row->lpo.group_hash != list->group_hash ||
            row->lpo.load.source_hash != first->lpo.load.source_hash ||
            r->prefix_hash != witness->prefix_hash || r->texture_hash != witness->texture_hash ||
            r->color_hash != witness->color_hash || r->depth_hash != witness->depth_hash)
            r->errors |= BAD_PAIR;
        const struct raster_sample *const s = &r->sample.endpoints;
        struct count_window *const w = &common[r->visit][row->age == LPR_LATE_AGE];
        const int32_t lo = s->offer_lo - s->edge_hi, hi = s->offer_hi - s->edge_lo;
        if (lo > w->lo)
            w->lo = lo;
        if (hi < w->hi)
            w->hi = hi;
        p->errors |= r->errors;
    }
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned phase = 0; phase < LPR_PHASES; ++phase)
            if (common[visit][phase].lo > common[visit][phase].hi)
                p->errors |= BAD_PHASE;
}

static LPR_CODE void raster_loadblock_recurrence(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_video(result))
        return;
    const uint32_t status = C0_STATUS();
    C0_WRITE_STATUS(status & ~1u);

    struct lpr_packet *const p = &lpr_report;
    *p = (struct lpr_packet){
        .magic = LPR_MAGIC, .version = 1, .count = LPR_ROWS, .stride = sizeof(struct lpr_row),
        .command = PhysicalAddr(COMMANDS), .scan = PhysicalAddr(SCAN),
        .primer_texture = FOOTPRINT_TEXELS, .sampler = RASTER_CODE,
        .phase = RASTER_PHASE, .age = RASTER_AGE, .step = RIGHT_EDGE_STEP, .cut1 = RIGHT_EDGE_CUT_1,
        .cut2 = RIGHT_EDGE_CUT_2, .group_bytes = LPO_GROUP_WORDS * 4, .repeated_groups = LPO_REPEATS,
        .late_age = LPR_LATE_AGE,
    };
    p->scan_hash = lpo_seed();

    unsigned installed_age = 0;
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned i = 0; i < LPR_ARMS; ++i) {
            const unsigned index = visit ? LPR_ARMS - 1 - i : i;
            const unsigned age = index / LPR_COHORT ? LPR_LATE_AGE : RASTER_AGE;
            const unsigned treatment = index / RIGHT_OBSERVERS % LPR_CASES;
            const unsigned source = index / (RIGHT_OBSERVERS * LPR_CASES) % LPR_SOURCES;
            if (installed_age != age) {
                if (!lpr_install(age)) {
                    p->errors |= BAD_SETUP;
                    goto done;
                }
                installed_age = age;
            }
            struct lpr_row *const row = &p->rows[p->completed++];
            row->age = age;
            row->mask = lpr_masks[treatment];
            row->lpo.load.shape = (struct load_clock_shape){
                LB_PAGE + lpo_offsets[source], LB_SHORT_BYTES, LB_SHORT_DXT,
            };
            row->lpo.load.sample.observer = index % RIGHT_OBSERVERS;
            struct footprint_result *const r = &row->lpo.load.sample.run;
            *r = (struct footprint_result){
                .sequence = p->completed, .visit = visit, .arm = treatment,
                .color = FOOTPRINT_COLOR + 2 * GUARDS, .depth = FOOTPRINT_DEPTH + 2 * GUARDS,
                .clear = FAR_Z, .mode = MTE_RENDER_MODE, .width = 1, .groups = LPO_REPEATS,
            };
            lpo_trial(&row->lpo, row->mask, age);
            p->errors |= r->errors;
            if (r->errors & (BAD_SETUP | BAD_DMA | BAD_IRQ) || !r->sample.endpoints.offer_hi)
                goto done;
        }
    lpr_pairs(p);
done:
    if (hash(UncachedAddr(SCAN), SCAN_WORDS) != p->scan_hash)
        p->errors |= BAD_RENDER;
    C0_WRITE_STATUS(status);
    const size_t bytes = offsetof(struct lpr_packet, rows) + p->completed * sizeof(struct lpr_row);
    data_cache_hit_writeback(p, bytes);
    accu_probe_capture(ACCU_RDP_SECOND_YIELD_PUBLICATION, p, bytes);
    accu_exact(result, p->errors, 0);
}

#undef LPR_DATA
#undef LPR_CODE
