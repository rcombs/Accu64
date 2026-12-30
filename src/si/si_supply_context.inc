enum { SCX_FORWARD = 0x16, SCX_REVERSE, SCX_MAGIC = 0x53435831 }; /* SCX1 */
enum { SCX_SLOT = 102, SCX_SHIFT_COUNT = 8 * SWE_PERIOD / 2 };
enum { SCX_ANCHOR_FLOOR = 1956, SCX_LW_FLOOR = 1957 };

static const struct {
    uint8_t route, supply;
} scx_paths[] = {
    {SUL_DELAY, SUL_WARM}, {SUL_DELAY, SUL_SECOND_COLD}, {SUL_BEFORE, SUL_SECOND_COLD},
};

#define SCX_REPLY_PAIR(cut) {cut, SWE_REPLY, true}, {cut, SWE_NO_STORE, false}
#define SCX_REG_PAIR(cut, posted) {cut, SWE_STATUS, posted}, {cut, SWE_MI, posted}
static const struct rsc_arm scx_arms[] = {
    {SWE_LATE_CUT, SWE_STORE_CUT_ARM, false},
    {SWE_INTERIOR, SWE_NO_READ, true}, {3490, SWE_NO_READ, true},
    SCX_REPLY_PAIR(SWE_EARLY), SCX_REPLY_PAIR(3180), SCX_REPLY_PAIR(3300),
    SCX_REPLY_PAIR(3350), SCX_REPLY_PAIR(3374), SCX_REPLY_PAIR(3398),
    SCX_REPLY_PAIR(3422), SCX_REPLY_PAIR(3446), SCX_REPLY_PAIR(3470),
    SCX_REPLY_PAIR(3490), SCX_REPLY_PAIR(3496), SCX_REPLY_PAIR(3502),
    SCX_REPLY_PAIR(3508), SCX_REPLY_PAIR(3514), SCX_REPLY_PAIR(3538),
    SCX_REPLY_PAIR(3562), SCX_REPLY_PAIR(3586), SCX_REPLY_PAIR(3610),
    SCX_REPLY_PAIR(3634), SCX_REPLY_PAIR(3658), SCX_REPLY_PAIR(3706),
    SCX_REPLY_PAIR(3802), SCX_REPLY_PAIR(3920), SCX_REPLY_PAIR(SWE_LATE_CUT),
    SCX_REG_PAIR(SWE_INTERIOR, false), SCX_REG_PAIR(3490, false),
    SCX_REG_PAIR(1840, true), SCX_REG_PAIR(1880, true), SCX_REG_PAIR(SWE_INTERIOR, true),
    SCX_REG_PAIR(1916, true), SCX_REG_PAIR(1932, true), SCX_REG_PAIR(1948, true),
    SCX_REG_PAIR(1960, true), SCX_REG_PAIR(1976, true), SCX_REG_PAIR(1992, true),
    SCX_REG_PAIR(2020, true), SCX_REG_PAIR(SWE_REGISTER_GUARD, true),
    SCX_REG_PAIR(3350, true), SCX_REG_PAIR(3490, true), SCX_REG_PAIR(3634, true),
};
#undef SCX_REPLY_PAIR
#undef SCX_REG_PAIR

enum {
    SCX_ARMS = sizeof scx_arms / sizeof scx_arms[0],
    SCX_PATHS = sizeof scx_paths / sizeof scx_paths[0],
    SCX_ROWS = 2 * SCX_PATHS * SCX_ARMS,
};

struct scx_row {
    struct sul_row base;
    uint32_t shift, anchor_first, anchor_taps;
};

struct scx_packet {
    uint32_t magic, version, parameter, origin, count, flags, elapsed;
    uint32_t sw_pc, tap_pc, starting_status, tag, saved[WORDS];
    struct scx_row rows[SCX_ROWS];
};

extern const uint32_t scx_caller[], scx_caller_end[], scx_cached_size[];

_Static_assert(SLR_CALLER >= ACCU_SCRATCH_BASE + ACCU_probe_packet_OFFSET + sizeof(struct scx_packet) &&
               offsetof(struct scx_row, shift) - offsetof(struct sul_row, sample.t) == SCX_SHIFT &&
               offsetof(struct scx_row, anchor_first) - offsetof(struct sul_row, sample.t) == SCX_ANCHOR_OPEN &&
               offsetof(struct scx_row, anchor_taps) - offsetof(struct sul_row, sample.t) == SCX_ANCHOR_TAPS,
               "SCX1 fits below the warmed caller");

static unsigned scx_grade(const struct scx_row *row, const struct rsc_arm *arm,
                          unsigned route, uint32_t origin)
{
    const struct swe_row *const r = &row->base.sample;
    const struct slr_trace *const t = &r->t;
    const int anchor_half = swe_half(0, row->anchor_taps & 0xff, row->anchor_taps >> 8);
    const unsigned anchor_age = row->anchor_first - t->edge[1];
    if (anchor_half < 0 || anchor_age < 160 + row->shift || anchor_age > 416 + row->shift)
        return BAD_PHASE;
    const unsigned failed = sul_check_tags(&row->base) | sul_check_opening(&row->base, route, origin);
    if (failed)
        return failed;

    const int half = reference_phase(t, origin) & 1;
    const int anchor_duration = 2 * (int32_t)(t->reference[0] - row->anchor_first) +
                                half - anchor_half - SWE_TAP_OFFSET;
    if (!accu_timing_in_range(anchor_duration, SCX_ANCHOR_FLOOR, 10000))
        return SUL_BAD_TIMING;
    if (!arm->post && r->arm == SWE_STATUS && (t->value & (IO_BUSY | SI_IRQ)))
        return BAD_STATUS;
    if (!arm->post && r->arm == SWE_MI && (t->value & MI_SI))
        return BAD_IRQ;

    const int close_half = swe_half(t->reply_close, r->extra.close_middle, r->extra.close_last);
    const int close = 2 * (int32_t)(t->reply_close - t->reference[0]) + close_half - half - SWE_EPOCH;
    const int duration = close - (int)r->cut - SWE_TAP_OFFSET;
    if (r->arm == SWE_STORE_CUT_ARM)
        return sul_grade(&row->base, arm, route, origin);
    if (r->arm == SWE_NO_READ) {
        if (t->value)
            return BAD_WORD;
        return accu_timing_in_range(duration, 2, 2) ? 0 : SUL_BAD_TIMING;
    }
    if (r->arm == SWE_REPLY || r->arm == SWE_NO_STORE) {
        /* Whole-period deferrals are legal at either opening. The
           observer does not prove when SI admitted this read. */
        return accu_timing_in_range(duration, SCX_LW_FLOOR, 10000) &&
               accu_timing_in_range(close % SWE_PERIOD, 0, 0) ? 0 : SUL_BAD_TIMING;
    }
    return 0;
}

static void scx_sweep(struct accu_result *result, unsigned parameter)
{
    struct scx_packet *const p = (void *)ACCU_SCRATCH(probe_packet);
    *p = (struct scx_packet){.magic = SCX_MAGIC, .version = 1, .parameter = parameter};
    const unsigned imem_bytes = slp_offset(slp_worker_end);
    const unsigned bytes = 4 * (sul_end - sul_worker);
    if (4 * (scx_caller_end - scx_caller) > (SUL_LINE & 0x3fff) ||
        sul_target_image_end - sul_target_image != 16) {
        accu_exact(result, BAD_SETUP, 0);
        return;
    }
    if (!swe_prepare_fixture(result, &p->origin, &p->starting_status, p->saved, imem_bytes, bytes))
        return;
    swe_install_caller(scx_caller, scx_caller_end, scx_cached_size, bytes);
    accu_install_code((void *)SUL_LINE, sul_target_image, 64);
    p->sw_pc = SLR_CACHED + 4 * (sul_store - sul_worker);
    p->tap_pc = SLR_CACHED + 4 * (sul_read - sul_worker);
    p->tag = p->saved[1] ^ SI_POSTED_TAG;
    const uint32_t start = TICKS_READ();
    for (unsigned i = 0; i < SCX_ROWS; ++i) {
        const unsigned visit = parameter == SCX_REVERSE ? SCX_ROWS - 1 - i : i;
        const unsigned cell = visit / SCX_ARMS;
        const unsigned path = cell % SCX_PATHS;
        const unsigned route = scx_paths[path].route;
        const struct rsc_arm *const arm = &scx_arms[visit % SCX_ARMS];
        struct scx_row *const row = &p->rows[p->count++];
        struct swe_row *const r = &row->base.sample;
        r->history = SWE_SETTLED;
        r->slot = SCX_SLOT;
        r->cut = arm->cut;
        r->arm = arm->arm;
        row->base.state = scx_paths[path].supply;
        row->shift = cell / SCX_PATHS * SCX_SHIFT_COUNT;
        sul_install(route, arm, bytes);
        r->flags = swe_sample_visit(r, arm->post, p->tag, p->starting_status, p->saved);
        if (!r->flags)
            r->flags = scx_grade(row, arm, route, p->origin);
        p->flags |= r->flags;
        if (r->flags & (BAD_SETUP | BAD_RESTORE))
            break;
    }
    p->flags |= slr_restore(p->saved, imem_bytes);
    p->elapsed = TICKS_READ() - start;
    accu_exact_scored(result, p->flags, SUL_BAD_TIMING);
    accu_probe_capture(SLR_ID, p, offsetof(struct scx_packet, rows) + p->count * sizeof p->rows[0]);
}
