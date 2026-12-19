enum {
    MST_FIRST_GRANT = 0x4d535436, /* MST6 */
    MST_SEAM_OFFSET = 0x480, MST_GRANT_TARGETS = 2,
    MST_GRANT_CELLS = MST_DIRECTIONS * MST_GRANT_TARGETS,
};

static const uint8_t mst_grant_ages[] = {40, 42, 44, 46, 48, 50, 52, 54, 56, 58, 60, 62, 68};
enum { MST_ROW_128, MST_ROW_256, MST_ROW_2048, MST_ROW_256_SEAM, MST_GRANT_SHAPES };
static const struct mst_grant_shape {
    uint16_t bytes, offset;
} mst_grant_shapes[MST_GRANT_SHAPES] = {
    [MST_ROW_128] = {128, 0}, [MST_ROW_256] = {256, 0},
    [MST_ROW_2048] = {MST_BYTES, 0}, [MST_ROW_256_SEAM] = {256, MST_SEAM_OFFSET},
};

struct mst_grant_row {
    struct mst_page_row visit;
    uint32_t bytes, dma;
};

enum {
    MST_GRANT_COHORT = PSP_COUNT(mst_grant_shapes) * PSP_COUNT(mst_grant_ages) * MST_GRANT_CELLS,
};

_Static_assert((MST_FIRST_PHYSICAL + 16 + MST_SEAM_OFFSET) % 2048 == 2048 - 64 &&
               MST_SEAM_OFFSET + 256 + 8 <= ACCU_dcr_source_BYTES &&
               sizeof(struct mst_page_packet) + 2 * MST_GRANT_COHORT * sizeof(struct mst_grant_row)
                   <= ACCU_probe_packet_BYTES, "MST6 page seam and packet extent");

static bool mst_grant_matched(const struct mst_grant_row *rows, unsigned count)
{
    for (unsigned i = 0; i < count; i += MST_GRANT_CELLS) {
        const struct mst_grant_row *const group = &rows[i];
        const unsigned parked = group[0].visit.row.visit ? MST_GRANT_CELLS - 2 : 1;
        const struct mst_clock *const reference = &group[parked].visit.row.cpu;
        for (unsigned arm = 0; arm < MST_GRANT_CELLS; ++arm)
            if (!mst_matched(reference, &group[arm].visit.row.cpu))
                return false;
    }
    return true;
}

static const struct mst_clock *mst_grant_lw(const struct mst_grant_row *rows, unsigned visit,
                                            unsigned shape, unsigned age, unsigned direction)
{
    const unsigned schedule = shape * PSP_COUNT(mst_grant_ages) + age;
    const unsigned arm = schedule * MST_GRANT_CELLS + direction * MST_GRANT_TARGETS + 1;
    return &rows[visit ? 2 * MST_GRANT_COHORT - 1 - arm : arm].visit.row.cpu;
}

static bool mst_grant_score(struct accu_result *result, const struct mst_grant_row *rows)
{
    /* Score stable cuts across the two reciprocal visits. The intervening
       openings and the late anchor retain their full unrounded samples. */
    static const struct {
        unsigned age;
        int8_t bounds[MST_GRANT_SHAPES][2];
    } cuts[] = {
        {42, {{-2, 2}, {-2, 2}, {-2, 2}, {-2, 2}}},
        {48, {{6, 18}, {6, 18}, {6, 18}, {3, 13}}},
        {56, {{-1, 7}, {10, 24}, {10, 24}, {10, 24}}},
        {62, {{-2, 4}, {6, 19}, {6, 19}, {6, 19}}},
    };
    for (unsigned visit = 0; visit < 2; ++visit) {
        for (unsigned i = 0; i < PSP_COUNT(cuts); ++i) {
            unsigned age = 0;
            while (age < PSP_COUNT(mst_grant_ages) && mst_grant_ages[age] != cuts[i].age)
                ++age;
            if (age == PSP_COUNT(mst_grant_ages))
                return false;
            const struct mst_clock *parked[MST_GRANT_SHAPES];
            for (unsigned shape = 0; shape < MST_GRANT_SHAPES; ++shape)
                parked[shape] = mst_grant_lw(rows, visit, shape, age, MST_QUIET);
            for (unsigned direction = MST_IN; direction <= MST_OUT; ++direction) {
                int32_t extra[MST_GRANT_SHAPES];
                for (unsigned shape = 0; shape < MST_GRANT_SHAPES; ++shape) {
                    const struct mst_clock *const live = mst_grant_lw(rows, visit, shape, age, direction);
                    const int8_t *const bounds = cuts[i].bounds[shape];
                    extra[shape] = (int32_t)live->sum - (int32_t)parked[shape]->sum;
                    accu_timing_check(result, extra[shape], bounds[0], bounds[1]);
                }
                if (cuts[i].age == 56) {
                    const struct mst_clock *const first = mst_grant_lw(rows, visit, MST_ROW_128, age, direction);
                    const struct mst_clock *const second = mst_grant_lw(rows, visit, MST_ROW_256, age, direction);
                    if (!mst_matched(first, second) || !mst_matched(first, parked[MST_ROW_256]) ||
                        !mst_matched(second, parked[MST_ROW_128]) ||
                        !mst_matched(parked[MST_ROW_128], parked[MST_ROW_256]))
                        return false;
                    accu_timing_check(result, extra[MST_ROW_256] - extra[MST_ROW_128], 7, 21);
                }
            }
        }
    }
    return true;
}

static void sp_first_grant(struct accu_result *result)
{
    void *const code = ACCU_SCRATCH(dcr_code);
    volatile uint32_t *const base = BUFFER + 4;
    struct mst_page_packet *const report = (void *)ACCU_SCRATCH(probe_packet);
    struct mst_grant_row *const rows = (void *)report->rows;
    *report = (struct mst_page_packet){
        .magic = MST_FIRST_GRANT, .stride = sizeof *rows, .samples = 1,
        .dma = PhysicalAddr(base), .ram = MST_OTHER_PHYSICAL,
        .access_pc = (uintptr_t)code + 4 * (accu_mst_access - accu_mst_image),
        .rsp_offer_pc = RSP_ENTRY + 4 * (accu_mst_offer - accu_mst_worker),
    };
    if (!mst_prepare_pages(report->addresses, false)) {
        report->flags = MST_SETUP;
        goto export;
    }
    report->video = vi[0];
    report->h = vi[9];
    report->v = vi[10];
    mst_install_pages(code, 1);
    for (unsigned visit = 0; visit < 2; ++visit) {
        for (unsigned i = 0; i < MST_GRANT_COHORT; ++i) {
            const unsigned arm = visit ? MST_GRANT_COHORT - 1 - i : i;
            const unsigned schedule = arm / MST_GRANT_CELLS;
            const struct mst_grant_shape *const shape = &mst_grant_shapes[schedule / PSP_COUNT(mst_grant_ages)];
            volatile uint32_t *const ram = base + shape->offset / 4;
            struct mst_grant_row *const sample = &rows[report->count++];
            *sample = (struct mst_grant_row){
                .visit = {
                    .row = {.visit = visit, .direction = arm / MST_GRANT_TARGETS % MST_DIRECTIONS,
                            .target = arm % MST_GRANT_TARGETS ? PAGE_OTHER : PAGE_DRY,
                            .cpu.phase = psp_phases[0]},
                    .age = mst_grant_ages[schedule % PSP_COUNT(mst_grant_ages)],
                },
                .bytes = shape->bytes, .dma = PhysicalAddr(ram),
            };
            sample->visit.row.flags = mst_page_trial(&sample->visit, ram, sample->bytes, 1);
            report->flags |= sample->visit.row.flags;
            if (sample->visit.row.flags & (MST_SETUP | MST_IRQ))
                goto export;
        }
    }
    if (!report->flags && !mst_grant_matched(rows, report->count))
        report->flags = MST_SAMPLER;
export:
    accu_exact(result, report->flags, 0);
    if (!report->flags && !mst_grant_score(result, rows)) {
        report->flags = MST_SAMPLER;
        accu_exact(result, report->flags, 0);
    }
    const size_t bytes = sizeof *report + report->count * sizeof *rows;
    data_cache_hit_writeback(report, bytes);
    accu_probe_capture(ID, report, bytes);
}
