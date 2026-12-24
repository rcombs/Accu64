enum {
    PCC_ID = 2867, PCC_REVERSE = 6, PCC_WIDTH_FORWARD = 7, PCC_WIDTH_REVERSE = 8, PCC_MODES = 2,
    PCC_REUSE_FORWARD = 9, PCC_REUSE_REVERSE = 10, PCC_REUSE_RADIUS = 5, PCC_REUSE_COMPACT = 4,
    PCC_MAX_BYTES = 256, PCC_DMEM_WORDS = (PCC_MAX_BYTES + 16) / 4,
    PCC_IRQ_LIMIT = 4096, PCC_EARLY_LIMIT = 15 + PRC_MAX_PAD,
};
enum {
    PCC_SHORT, PCC_FRAME, PCC_EXTRA, PCC_DOUBLE, PCC_OFFSET, PCC_SEAM, PCC_ODD,
    PCC_WIDTH16, PCC_WIDTH32, PCC_WIDTH56, PCC_WIDTH64, PCC_WIDTH72, PCC_WIDTH80, PCC_WIDTH96, PCC_WIDTH112,
    PCC_LEGACY_SHAPES = PCC_WIDTH16,
};
enum { PCC_ALIGNED = 0x001b6500, PCC_ROW_END = 0x001b6800 };

struct pcc_shape { uint32_t source, bytes; };
static const struct pcc_shape pcc_shapes[] = {
    [PCC_SHORT] = {PCC_ALIGNED, 8}, [PCC_FRAME] = {PCC_ALIGNED, 128},
    [PCC_EXTRA] = {PCC_ALIGNED, 136}, [PCC_DOUBLE] = {PCC_ALIGNED, 256},
    [PCC_OFFSET] = {PCC_ALIGNED + 2, 128}, [PCC_SEAM] = {PCC_ROW_END - 8, 128},
    [PCC_ODD] = {PCC_ALIGNED, 129},
    [PCC_WIDTH16] = {PCC_ALIGNED, 16}, [PCC_WIDTH32] = {PCC_ALIGNED, 32},
    [PCC_WIDTH56] = {PCC_ALIGNED, 56}, [PCC_WIDTH64] = {PCC_ALIGNED, 64},
    [PCC_WIDTH72] = {PCC_ALIGNED, 72}, [PCC_WIDTH80] = {PCC_ALIGNED, 80},
    [PCC_WIDTH96] = {PCC_ALIGNED, 96}, [PCC_WIDTH112] = {PCC_ALIGNED, 112},
};
static const struct pcc_width_timing {
    uint8_t shape, load_return[PRC_VISITS];
    uint16_t cause_open, mi_open;
} pcc_widths[] = {
    {PCC_SHORT,    {65, 65},  147,  139},
    {PCC_WIDTH16,  {65, 65},  219,  211},
    {PCC_WIDTH32,  {65, 65},  359,  346},
    {PCC_WIDTH56,  {65, 65},  567,  562},
    {PCC_WIDTH64,  {65, 65},  635,  625},
    {PCC_WIDTH72,  {65, 65},  707,  697},
    {PCC_WIDTH80,  {66, 67},  775,  769},
    {PCC_WIDTH96,  {69, 70},  915,  904},
    {PCC_WIDTH112, {72, 73}, 1055, 1048},
    {PCC_FRAME,    {75, 76}, 1195, 1183},
};
static const uint16_t pcc_width_openings[] = {
    15, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32, 33, 34, 35, 36, 37, 38, 39, 40, 41,
    47, 63, 96, 192, 288, 384, 512, 768, 1024, 1536,
};
static const uint16_t pcc_width_compact[] = {15, 29, 41};
static const uint16_t pcc_openings[] = {
    15, 23, 28, 29, 31, 39, 40, 41, 47, 63, 384, 1024, 2048, 2560, 4736,
};
static const uint16_t pcc_compact[] = {15, 31, 47};
static const uint16_t pcc_compact_edges[][5] = {
    [PCC_SHORT]  = {29, 294, 296, 330, 384},
    [PCC_FRAME]  = {2384, 2388, 2404, 2408, 2416},
    [PCC_EXTRA]  = {2384, 2388, 2396, 2404, 2408},
    [PCC_DOUBLE] = {2384, 2388, 2408, 2412, 2416},
    [PCC_OFFSET] = {2348, 2352, 2356, 2368, 2372},
    [PCC_SEAM]   = {292, 294, 296, 330, 2560},
    [PCC_ODD]    = {2384, 2388, 2396, 2404, 2408},
};
static const struct pcc_reuse_timing {
    uint8_t shape;
    uint16_t onset[PRC_VISITS], steady[PRC_VISITS], load_return[PRC_VISITS];
    uint16_t cause_open, mi_open;
    uint16_t compact[PRC_VISITS][PCC_REUSE_COMPACT];
} pcc_reuse[] = {
    {PCC_SEAM,   {294, 295},   {329, 329},   {372, 373},   1271, 1264,
     {{293, 295, 328, 329}, {293, 295, 328, 329}}},
    {PCC_OFFSET, {2352, 2353}, {2370, 2371}, {2406, 2407}, 1267, 1255,
     {{2351, 2353, 2369, 2370}, {2353, 2354, 2370, 2371}}},
    {PCC_EXTRA,  {2387, 2387}, {2405, 2405}, {2441, 2441}, 1335, 1327,
     {{2386, 2387, 2405, 2406}, {2386, 2387, 2405, 2406}}},
    {PCC_DOUBLE, {2387, 2387}, {2415, 2416}, {2451, 2452}, 2383, 2371,
     {{2386, 2387, 2414, 2415}, {2386, 2387, 2414, 2415}}},
};
enum { PCC_SHAPES = sizeof pcc_shapes / sizeof *pcc_shapes,
       PCC_OPENINGS = sizeof pcc_openings / sizeof *pcc_openings,
       PCC_COMPACT = sizeof pcc_compact / sizeof *pcc_compact,
       PCC_COMPACT_EDGES = sizeof *pcc_compact_edges / sizeof **pcc_compact_edges,
       PCC_SEAM_FIRST = 256, PCC_SEAM_LAST = 352, PCC_SEAM_STEP = 2,
       PCC_FRAME_FIRST = 2256, PCC_FRAME_LAST = 2448, PCC_FRAME_STEP = 4,
       PCC_SEAM_CUTS = (PCC_SEAM_LAST - PCC_SEAM_FIRST) / PCC_SEAM_STEP + 1,
       PCC_FRAME_CUTS = (PCC_FRAME_LAST - PCC_FRAME_FIRST) / PCC_FRAME_STEP + 1,
       PCC_FULL_GROUPS = PCC_LEGACY_SHAPES * (PCC_OPENINGS + 2) + PCC_SEAM_CUTS + 5 * PCC_FRAME_CUTS,
       PCC_WIDTHS = sizeof pcc_widths / sizeof *pcc_widths,
       PCC_WIDTH_OPENINGS = sizeof pcc_width_openings / sizeof *pcc_width_openings,
       PCC_WIDTH_COMPACT = sizeof pcc_width_compact / sizeof *pcc_width_compact,
       PCC_WIDTH_GROUPS = PCC_WIDTHS * (PCC_WIDTH_OPENINGS + 2),
       PCC_BASE_COMPACT_GROUPS = PCC_LEGACY_SHAPES * (PCC_COMPACT + PCC_COMPACT_EDGES + 2),
       PCC_TOTAL_COMPACT_GROUPS = PCC_BASE_COMPACT_GROUPS + (PCC_WIDTHS - 2) * (PCC_WIDTH_COMPACT + 2),
       PCC_REUSE_SHAPES = sizeof pcc_reuse / sizeof *pcc_reuse,
       PCC_FINAL_COMPACT_GROUPS = PCC_TOTAL_COMPACT_GROUPS + PCC_REUSE_SHAPES * PCC_REUSE_COMPACT };

struct pcc_row {
    struct prc_row sample;
    uint32_t shape, opening, cause;
};
struct pcc_report {
    struct prc_header header;
    uint32_t origin, elapsed;
    struct pcc_shape shapes[PCC_SHAPES];
    uint32_t saved[PCC_DMEM_WORDS], restored[PCC_DMEM_WORDS];
    struct pcc_row rows[PRC_VISITS * PCC_FULL_GROUPS * PCC_MODES];
};

#define PCC_REPORT (*(struct pcc_report *)ACCU_SCRATCH(probe_packet))
extern const uint32_t prcc_runway[], prcc_late[], prcc_length[], prcc_irq_limit[];

_Static_assert(sizeof PCC_REPORT <= ACCU_probe_packet_BYTES &&
               PCC_WIDTH_GROUPS <= PCC_FULL_GROUPS && PCC_FINAL_COMPACT_GROUPS <= PCC_FULL_GROUPS &&
               offsetof(struct pcc_report, rows) == 780 && sizeof(struct pcc_row) == 148 &&
               PCC_DMEM_WORDS * 4 >= PCC_MAX_BYTES && PCC_DMEM_WORDS * 4 <= 0x1000 &&
               PI_PROBE_SINK == 0x04000000u && !(PCC_ALIGNED & 127u) && !(PCC_ROW_END & 0x7ff) &&
               PCC_ALIGNED - 16 >= PRC_CPU + 16 &&
               PCC_ROW_END + PCC_MAX_BYTES + 16 < (ACCU_SCRATCH_BASE & 0x1fffffffu) + ACCU_SCRATCH_BYTES,
               "PRC3 packet and protected scratch windows");

static uint32_t pcc_dmem_tag(unsigned i)
{
    return i == 0 ? PI_PROBE_TAG : i == 1 ? ~PI_PROBE_TAG : prc_seed(PI_PROBE_SINK + 4 * i);
}

static void pcc_restore(void)
{
    struct pcc_report *const p = &PCC_REPORT;
    /* Clear and drain the PI operation before returning the whole
       temporary SP window. Preserve the original two-word guard too. */
    pra_restore();
    for (unsigned i = 2; i < PCC_DMEM_WORDS; ++i)
        pi_probe_dmem[i] = p->saved[i];
}

static void pcc_capture(struct accu_result *result)
{
    struct pcc_report *const p = &PCC_REPORT;
    for (unsigned i = 0; i < PCC_DMEM_WORDS; ++i) {
        p->restored[i] = pi_probe_dmem[i];
        if (p->restored[i] != p->saved[i])
            p->header.flags |= PRC_PAYLOAD;
    }
    const unsigned id = p->header.parameter ? PRC_ID : PCC_ID;
    prc_capture_report(result, &p->header, id,
                       offsetof(struct pcc_report, rows) + p->header.count * sizeof p->rows[0]);
}

static bool pcc_configure(struct pcc_report *p)
{
    p->saved[0] = pi_probe_saved_dmem[0];
    p->saved[1] = pi_probe_saved_dmem[1];
    for (unsigned i = 2; i < PCC_DMEM_WORDS; ++i)
        p->saved[i] = pi_probe_dmem[i];
    if (!pra_configure(&p->header, &p->origin))
        return false;
    accu_on_cleanup(pcc_restore);
    for (unsigned i = 2; i < PCC_DMEM_WORDS; ++i)
        pi_probe_dmem[i] = pcc_dmem_tag(i);
    pra_patch(prcc_irq_limit, (*prcc_irq_limit & 0xffff0000u) | PCC_IRQ_LIMIT);
    return true;
}

static void pcc_check(struct pcc_report *p, struct pcc_row *row)
{
    struct prc_row *const r = &row->sample;
    const struct prc_trace *const t = &r->trace;
    const struct pcc_shape *const shape = &p->shapes[row->shape];
    const bool active = r->mode == PRC_RD;
    const unsigned mask = r->irq_only == PRA_CAUSE ? PRA_IP2 : MI_PI;
    if (!prc_launch_valid(t, p->origin) || !(r->ri_after & PRC_ENABLE) ||
        ((r->ri_before ^ r->ri_after) & ~PRC_BANK))
        r->flags |= PRC_PHASE_ERROR;
    if (!r->irq_only) {
        row->opening = pra_opening(t);
        if (!accu_count_phase_cycles(t->tap, &r->clocks) || r->clocks > 256 ||
            row->opening != r->delay)
            r->flags |= PRC_PHASE_ERROR;
    } else if (t->irq[1] - t->irq[0] > 128 || t->irq[1] - t->offer[2] > PCC_IRQ_LIMIT + 128 ||
               !!(t->pending & mask) != active) {
        r->flags |= PRC_DEVICE;
    }
    row->cause = pra_cause();
    const unsigned transferred = active ? (shape->bytes + 1) & ~1u : 0;
    const uintptr_t dram = active ? (shape->source + transferred + 7) & ~7u : shape->source;
    if ((r->status & (PI_DMA_BUSY | IO_BUSY | PI_ERROR)) || !!(r->status & PI_INTERRUPT) != active ||
        !!(r->mi & MI_PI) != active || !!(row->cause & PRA_IP2) != active ||
        r->dram != dram || r->cart != PI_PROBE_SINK + transferred)
        r->flags |= PRC_DEVICE;
    *PI_STATUS = PI_ACK;
    if ((*PI_STATUS & 15u) || (*mi_pending & MI_PI) || (pra_cause() & PRA_IP2))
        r->flags |= PRC_DEVICE;

    if (t->prime != prc_seed(PRC_CPU + 4) || (!t->irq_only && t->word != prc_seed(PRC_CPU)))
        r->flags |= PRC_PAYLOAD;
    for (unsigned i = 0; i < 4; ++i)
        if (prc_ram(PRC_CPU)[i] != prc_seed(PRC_CPU + 4 * i))
            r->flags |= PRC_PAYLOAD;
    for (uintptr_t word = (shape->source & ~15u) - 16;
         word < ((shape->source + shape->bytes + 15) & ~15u) + 16; word += 4)
        if (*prc_ram(word) != prc_seed(word))
            r->flags |= PRC_PAYLOAD;
    for (unsigned i = 0; i < PCC_DMEM_WORDS; ++i)
        if (pi_probe_dmem[i] != pcc_dmem_tag(i))
            r->flags |= PRC_PAYLOAD;
}

static void pcc_visit(struct pcc_report *p, struct pcc_row *row)
{
    struct prc_row *const r = &row->sample;
    const struct pcc_shape *const shape = &p->shapes[row->shape];
    const bool late = r->delay > PCC_EARLY_LIMIT;

    /* Use only the original unmapped PI sink. The entire possible
       256-byte write and trailing guard fit in the saved SP window. */
    if (shape->bytes < 8 || shape->bytes > PCC_MAX_BYTES) {
        r->flags = PRC_SETUP;
        return;
    }
    pra_patch(prc_offer, r->mode == PRC_RD ? *prc_rd_len : 0);
    pra_patch(prcc_length, (*prcc_length & 0xffff0000u) | (shape->bytes - 1));
    pra_patch(prcc_runway, late ? pra_branch(prcc_runway, prcc_late) : *prcc_runway);
    pra_irq_observer(r->irq_only == PRA_CAUSE);
    for (uintptr_t line = (shape->source & ~15u) - 16;
         line < ((shape->source + shape->bytes + 15) & ~15u) + 16; line += 16)
        prc_seed_line(line);
    prc_seed_line(PRC_CPU);
    __asm__ volatile("sync" ::: "memory");
    if (!prc_prepare_cursors(r, shape->source, PI_PROBE_SINK))
        return;
    if (pra_cause() & PRA_IP2) {
        r->flags = PRC_SETUP;
        return;
    }
    PRA_WORK_ORIGIN = p->origin;
    PRC_WORK = (struct prc_trace){
        .pad = late ? r->delay : prc_pc(prc_pad_end) - 4 * (r->delay - 15),
        .phase = r->visit, .irq_only = r->irq_only,
    };
    if (prc_run_worker(r))
        pcc_check(p, row);
    else
        r->flags = PRC_DEVICE;
}

static void pcc_grade_load(struct accu_result *result, const struct pcc_row *pair)
{
    const unsigned shape = pair->shape;
    const struct prc_row *const rd = &pair[pair->sample.visit ? 0 : 1].sample;
    const struct prc_row *const sham = &pair[pair->sample.visit ? 1 : 0].sample;
    const int opening = rd->delay;
    const int delta = (int)rd->clocks - (int)sham->clocks;
    int lo = 0, hi = 0;

    /* The first pulse depends on the first aligned source group.
       An eight-byte row tail follows the short-transfer curve. */
    if (opening <= 40) {
        struct early_band { int opening, lo, hi; };
        static const struct early_band eight[] = {{15, 14, 15}, {23, 6, 6}, {28, 1, 2}};
        static const struct early_band frame[] = {
            {15, 24, 26}, {23, 16, 17}, {28, 11, 13}, {29, 10, 11}, {31, 8, 10}, {39, 0, 2},
        };
        const bool short_group = shape == PCC_SHORT || shape == PCC_SEAM;
        const struct early_band *const bands = short_group ? eight : frame;
        const unsigned count = short_group ? sizeof eight / sizeof *eight : sizeof frame / sizeof *frame;
        for (unsigned i = 0; i < count; ++i) {
            if (opening != bands[i].opening)
                continue;
            lo = bands[i].lo;
            hi = bands[i].hi;
            break;
        }
    }

    /* At the second request the measured CPU response follows the
       remaining service until the old-row demand can return. Test
       the boundary and the declining delay in both launch phases. */
    if (shape == PCC_SEAM && opening >= 294 + 2 * (int)rd->visit) {
        if (opening < 330) {
            lo = 335 - opening;
            hi = 338 - opening;
        } else {
            lo = 7;
            hi = 8;
        }
    }
    if ((shape == PCC_EXTRA || shape == PCC_ODD) && opening >= 2388 && opening <= 2404) {
        lo = 2405 - opening;
        hi = 2407 - opening;
    }
    if (shape == PCC_DOUBLE && opening >= 2388 && opening <= 2412) {
        lo = 2415 - opening;
        hi = 2417 - opening;
    }
    if (shape == PCC_OFFSET && opening >= 2352 + 4 * (int)rd->visit && opening <= 2368) {
        lo = 2370 - opening;
        hi = 2372 - opening;
    }

    accu_timing_check(result, sham->clocks, 35, 36);
    accu_timing_check(result, delta, lo, hi);
}

static void pcc_grade_irq(struct accu_result *result, const struct pcc_row *row)
{
    static const uint16_t cause_lo[] = {
        [PCC_SHORT] = 147, [PCC_FRAME] = 1195, [PCC_EXTRA] = 1335, [PCC_DOUBLE] = 2383,
        [PCC_OFFSET] = 1267, [PCC_SEAM] = 1271, [PCC_ODD] = 1283,
    };
    const struct prc_row *const r = &row->sample;
    const struct prc_trace *const t = &r->trace;
    const int center = cause_lo[row->shape];
    const int margin = r->irq_only == PRA_CAUSE ? 4 : 20;
    const int lo = 2 * (center - margin), hi = 2 * (center + 6 + margin);
    /* Keep the separately observed interrupt interval in the common
       CPU-clock verdict units, allowing the observer's polling cadence. */
    accu_timing_check(result, 2 * (int32_t)(t->irq[0] - t->offer[3]), lo, hi);
    accu_timing_check(result, 2 * (int32_t)(t->irq[1] - t->offer[2]), lo, hi);
}

static void pcc_grade_irq_endpoints(struct accu_result *result, const struct prc_row *rd,
                                    unsigned cause_open, unsigned mi_open)
{
    const bool cause = rd->irq_only == PRA_CAUSE;
    const int lo = 2 * (cause ? cause_open : mi_open + rd->visit);
    const int hi = lo + (cause ? 12 : 32);
    const struct prc_trace *const t = &rd->trace;
    accu_timing_check(result, 2 * (int32_t)(t->irq[0] - t->offer[3]), lo, lo);
    accu_timing_check(result, 2 * (int32_t)(t->irq[1] - t->offer[2]), hi, hi);
}

static void pcc_grade_width(struct accu_result *result, const struct pcc_row *pair)
{
    const unsigned shape = pair->shape;
    const unsigned index = shape == PCC_SHORT ? 0 : shape == PCC_FRAME ? PCC_WIDTHS - 1 : shape - PCC_WIDTH16 + 1;
    const struct pcc_width_timing *const timing = &pcc_widths[index];
    const unsigned phase = pair->sample.visit;
    const struct prc_row *const rd = &pair[phase ? 0 : 1].sample;
    const struct prc_row *const sham = &pair[phase ? 1 : 0].sample;
    if (!rd->irq_only) {
        /* During the initial stall the dependent LW returns at a fixed
           CPU clock for this width and launch phase. Once the sham can
           return on or after that clock, the extra delay is zero. */
        const int remaining = (int)timing->load_return[phase] - (int)rd->delay - (int)sham->clocks;
        const int expected = remaining > 0 ? remaining : 0;
        const int extra = (int)rd->clocks - (int)sham->clocks;
        accu_timing_check(result, sham->clocks, 35, 36);
        accu_timing_check(result, extra, expected, expected);
    } else {
        pcc_grade_irq_endpoints(result, rd, timing->cause_open, timing->mi_open);
    }
}

struct pcc_open_window { unsigned first, count; };

static struct pcc_open_window pcc_reuse_window(const uint16_t edge[PRC_VISITS])
{
    const unsigned first = edge[0] < edge[1] ? edge[0] : edge[1];
    return (struct pcc_open_window){first - PCC_REUSE_RADIUS, abs(edge[0] - edge[1]) + 2 * PCC_REUSE_RADIUS + 1};
}

static const struct pcc_reuse_timing *pcc_reuse_case(const struct pcc_row *row, bool full)
{
    for (unsigned i = 0; i < PCC_REUSE_SHAPES; ++i) {
        const struct pcc_reuse_timing *const timing = &pcc_reuse[i];
        if (row->shape != timing->shape)
            continue;
        const unsigned opening = row->sample.delay;
        const struct pcc_open_window onset = pcc_reuse_window(timing->onset);
        const struct pcc_open_window release = pcc_reuse_window(timing->steady);
        const bool dense = opening - onset.first < onset.count || opening - release.first < release.count;
        return full || (!row->sample.irq_only && dense) ? timing : NULL;
    }
    return NULL;
}

static void pcc_grade_reuse(struct accu_result *result, const struct pcc_row *pair,
                            const struct pcc_reuse_timing *timing)
{
    const bool phase = pair->sample.visit;
    const struct prc_row *const rd = &pair[phase ? 0 : 1].sample;
    const struct prc_row *const sham = &pair[phase ? 1 : 0].sample;
    if (rd->irq_only) {
        pcc_grade_irq_endpoints(result, rd, timing->cause_open, timing->mi_open);
        return;
    }
    accu_timing_check(result, sham->clocks, 35, 36);
    const unsigned opening = rd->delay;
    int duration = sham->clocks;
    if (opening >= timing->onset[phase]) {
        /* The clipped source changes the open RDRAM row at reuse. Once
           its transient clears, the dependent read still pays the row
           turn at its CPU/RCP residue. The other three settle to sham. */
        if (timing->shape == PCC_SEAM)
            duration = (opening + phase) % 3 == 0 ? 44 : 43;
        const int held = (int)timing->load_return[phase] - (int)opening;
        if (held > duration)
            duration = held;
    }
    const int expected = duration - (int)sham->clocks;
    accu_timing_check(result, (int)rd->clocks - (int)sham->clocks, expected, expected);
}

static void pcc_grade(struct accu_result *result, struct pcc_report *p)
{
    struct prc_header *const h = &p->header;
    for (unsigned i = 0; i < h->count; i += PCC_MODES) {
        struct pcc_row *const pair = &p->rows[i];
        const struct prc_trace *const a = &pair[0].sample.trace, *const b = &pair[1].sample.trace;
        if (a->offer[2] - a->edge[1] > b->offer[3] - b->edge[0] ||
            b->offer[2] - b->edge[1] > a->offer[3] - a->edge[0]) {
            pair[0].sample.flags |= PRC_PHASE_ERROR;
            h->flags |= PRC_PHASE_ERROR;
        }
    }
    accu_exact(result, h->flags, 0);
    if (h->flags)
        return;
    for (unsigned i = 0; i < h->count; i += PCC_MODES) {
        const struct pcc_row *const pair = &p->rows[i];
        if (h->parameter >= PCC_REUSE_FORWARD || !h->parameter) {
            const struct pcc_reuse_timing *const timing = pcc_reuse_case(pair, h->parameter != 0);
            if (timing) {
                pcc_grade_reuse(result, pair, timing);
                continue;
            }
        }
        if (h->parameter == PCC_WIDTH_FORWARD || h->parameter == PCC_WIDTH_REVERSE || pair->shape >= PCC_LEGACY_SHAPES) {
            pcc_grade_width(result, pair);
            continue;
        }
        if (!pair->sample.irq_only)
            pcc_grade_load(result, pair);
        else
            pcc_grade_irq(result, &pair[pair->sample.visit ? 0 : 1]);
    }
}

static unsigned pcc_reuse_cells(void)
{
    unsigned groups = 0;
    for (unsigned i = 0; i < PCC_REUSE_SHAPES; ++i)
        groups += pcc_reuse_window(pcc_reuse[i].onset).count + pcc_reuse_window(pcc_reuse[i].steady).count + 2;
    return PCC_MODES * groups;
}

static void pcc_reuse_cell(struct pcc_row *row, unsigned slot, unsigned visit, bool full)
{
    const struct pcc_reuse_timing *timing = pcc_reuse;
    unsigned cut = slot / PCC_MODES;
    unsigned irq = PRA_LOAD, opening;
    if (full) {
        struct pcc_open_window onset = pcc_reuse_window(timing->onset);
        struct pcc_open_window release = pcc_reuse_window(timing->steady);
        unsigned ages = onset.count + release.count;
        while (cut >= ages + 2) {
            cut -= ages + 2;
            ++timing;
            onset = pcc_reuse_window(timing->onset);
            release = pcc_reuse_window(timing->steady);
            ages = onset.count + release.count;
        }
        if (cut >= ages)
            irq = PRA_MI + cut - ages;
        opening = irq ? 15 : cut < onset.count ? onset.first + cut : release.first + cut - onset.count;
    } else {
        timing += cut / PCC_REUSE_COMPACT;
        opening = timing->compact[visit][cut % PCC_REUSE_COMPACT];
    }
    *row = (struct pcc_row){.sample = {.visit = visit, .mode = slot % PCC_MODES,
        .delay = opening, .irq_only = irq}, .shape = timing->shape};
}

static void pcc_width_cell(struct pcc_row *row, unsigned slot, unsigned visit, bool full)
{
    const unsigned ages = full ? PCC_WIDTH_OPENINGS : PCC_WIDTH_COMPACT;
    const unsigned group = slot / PCC_MODES;
    const unsigned shape = pcc_widths[group / (ages + 2) + !full].shape;
    const unsigned cut = group % (ages + 2);
    const unsigned irq = cut < ages ? PRA_LOAD : PRA_MI + cut - ages;
    const unsigned opening = irq ? 15 : (full ? pcc_width_openings : pcc_width_compact)[cut];
    *row = (struct pcc_row){.sample = {.visit = visit, .mode = slot % PCC_MODES,
        .delay = opening, .irq_only = irq}, .shape = shape};
}

static unsigned pcc_dense_count(unsigned shape)
{
    return shape == PCC_SHORT ? 0 : shape == PCC_SEAM ? PCC_SEAM_CUTS : PCC_FRAME_CUTS;
}

static void pcc_cell(struct pcc_row *row, unsigned slot, unsigned visit, bool full)
{
    const unsigned shared = full ? PCC_OPENINGS : PCC_COMPACT;
    const unsigned mode = slot % PCC_MODES;
    unsigned cut = slot / PCC_MODES, shape = 0;
    unsigned ages = shared + (full ? pcc_dense_count(shape) : PCC_COMPACT_EDGES);
    while (cut >= ages + 2) {
        cut -= ages + 2;
        ++shape;
        ages = shared + (full ? pcc_dense_count(shape) : PCC_COMPACT_EDGES);
    }
    const unsigned irq = cut < ages ? PRA_LOAD : PRA_MI + cut - ages;
    unsigned opening = 15;
    if (!irq) {
        if (cut < shared)
            opening = (full ? pcc_openings : pcc_compact)[cut];
        else if (!full)
            opening = pcc_compact_edges[shape][cut - shared];
        else if (shape == PCC_SEAM)
            opening = PCC_SEAM_FIRST + PCC_SEAM_STEP * (cut - shared);
        else
            opening = PCC_FRAME_FIRST + PCC_FRAME_STEP * (cut - shared);
    }
    *row = (struct pcc_row){.sample = {.visit = visit, .mode = mode,
        .delay = opening, .irq_only = irq}, .shape = shape};
}

static void prc_chunk_run(struct accu_result *result, unsigned argument)
{
    if (!claim_pi_probe(result))
        return;
    const bool reuse = argument >= PCC_REUSE_FORWARD;
    const bool widths = !reuse && argument >= PCC_WIDTH_FORWARD;
    const unsigned cells = reuse ? pcc_reuse_cells() : PCC_MODES * (widths ? PCC_WIDTH_GROUPS :
                                       argument ? PCC_FULL_GROUPS : PCC_FINAL_COMPACT_GROUPS);
    const uint32_t start = TICKS_READ();
    struct pcc_report *const p = &PCC_REPORT;
    struct prc_header *const h = &p->header;
    *h = prc_header(argument, PRC_VISITS * cells, sizeof(struct pcc_row));
    h->magic = 0x50524333; /* PRC3 */
    h->version = 2;
    p->origin = 0;
    memcpy(p->shapes, pcc_shapes, sizeof pcc_shapes);
    accu_after_cleanup(pcc_capture);
    if (!pcc_configure(p)) {
        h->flags = PRC_SETUP;
        goto finish;
    }

    for (unsigned pass = 0; pass < PRC_VISITS; ++pass) {
        const unsigned visit = pass ^ (argument == PCC_REVERSE || argument == PCC_WIDTH_REVERSE || argument == PCC_REUSE_REVERSE);
        for (unsigned i = 0; i < cells; ++i) {
            const unsigned slot = visit ? cells - 1 - i : i;
            struct pcc_row *const row = &p->rows[h->count++];
            if (reuse)
                pcc_reuse_cell(row, slot, visit, true);
            else if (widths)
                pcc_width_cell(row, slot, visit, true);
            else if (!argument && slot >= PCC_MODES * PCC_TOTAL_COMPACT_GROUPS)
                pcc_reuse_cell(row, slot - PCC_MODES * PCC_TOTAL_COMPACT_GROUPS, visit, false);
            else if (!argument && slot >= PCC_MODES * PCC_BASE_COMPACT_GROUPS)
                pcc_width_cell(row, slot - PCC_MODES * PCC_BASE_COMPACT_GROUPS, visit, false);
            else
                pcc_cell(row, slot, visit, argument != 0);
            pcc_visit(p, row);
            h->flags |= row->sample.flags;
            if (row->sample.flags & (PRC_SETUP | PRC_DEVICE | PRC_PAYLOAD))
                goto finish;
        }
    }
finish:
    h->final_ri = *prc_refresh;
    p->elapsed = TICKS_READ() - start;
    if (h->count != h->expected || ((h->initial_ri ^ h->final_ri) & ~PRC_BANK))
        h->flags |= PRC_SETUP;
    if (h->flags)
        accu_exact(result, h->flags, 0);
    else
        pcc_grade(result, p);
}

static void pcc_default(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    prc_chunk_run(result, 0);
}
