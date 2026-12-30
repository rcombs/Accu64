#include "si_neutral_turn_layout.h"

enum {
    SCT_ID = 4065, SCT_MAGIC = 0x53435431, /* SCT1 */
    SCT_FORWARD = 4, SCT_REVERSE = 8, SCT_PERIOD = 96, SCT_RETURN_SKEW = 3,
    SCT_PHASES = 21,
};
static const uint16_t sct_gaps[] = {
    64, 1152, 1200, 1248, 1296, 1320, 1344, 1368, 1392, 1416,
    1440, 1464, 1488, 1512, 1536, 1584, 1632, 1728, 1920, 4096,
};
enum {
    SCT_GAPS = sizeof sct_gaps / sizeof sct_gaps[0],
    SCT_ROWS = 2 * SCT_PHASES * SCT_GAPS,
};
struct sct_row {
    uint32_t flags, ri_before, ri_after, ack_status, ack_mi;
    struct snw_trace trace;
};
struct sct_packet {
    uint32_t magic, version, parameter, count, expected, flags, elapsed;
    uint32_t runner, store, read, origin, status, mask, dram, restored;
    uint32_t saved[WORDS];
    struct sct_row rows[SCT_ROWS];
};

extern const uint32_t sct_image[], sct_end[], sct_store[], sct_read[];
typedef unsigned sct_run(volatile struct snw_trace *, uint32_t);

_Static_assert(sizeof(struct snw_trace) == SNW_TRACE_BYTES &&
               offsetof(struct snw_trace, offer) == SNW_OFFER &&
               offsetof(struct snw_trace, read_open) == SNW_READ_OPEN &&
               offsetof(struct snw_trace, post) == SNW_POST &&
               offsetof(struct snw_trace, irq_low) == SNW_IRQ_LOW &&
               sizeof(struct sct_packet) <= ACCU_probe_packet_BYTES &&
               PWC_CODE_BYTES <= ACCU_si_stream_code_BYTES,
               "SCT1 shared cached sampler and trace layout");

static volatile struct sct_packet *sct_packet(void)
{
    return UncachedAddr(ACCU_SCRATCH(probe_packet));
}

/* An unchanged data-word post should leave all 64 bytes untouched. If
   the first word changed, repair that word only. No Joybus DMA or write
   to the command byte is allowed even during cleanup. */
static void sct_cleanup(void)
{
    volatile struct sct_packet *const p = sct_packet();
    const uint32_t status_mask = DMA_BUSY | IO_BUSY | SI_IRQ | SI_ERROR;
    if (drain()) {
        if (pif[0] != p->saved[0]) {
            p->flags |= BAD_RESTORE;
            pif[0] = p->saved[0];
            __asm__ volatile("sync" ::: "memory");
        }
        if (drain()) {
            *si_status = 0;
            *mi_mask = p->mask & MI_SI ? 8u : 4u;
            __asm__ volatile("sync" ::: "memory");
            p->restored = ((*si_status & status_mask) == (p->status & SI_ERROR)) &&
                          !(*mi & MI_SI) && !((*mi_mask ^ p->mask) & MI_SI) &&
                          *si_dram == p->dram;
            for (unsigned i = 0; i < WORDS; ++i)
                p->restored &= pif[i] == p->saved[i];
        }
    }
    if (!p->restored)
        p->flags |= BAD_RESTORE;
    accu_probe_restore_video();
}

/* VR4300 UM §6.3.3: Count increments once per two CPU clocks. The
   middle tap is three clocks after the first and resolves its half. */
static int sct_clocks(const volatile uint32_t stamp[3], const volatile uint32_t base[3])
{
    return 2 * (int32_t)(stamp[0] - base[0]) +
           (int)(stamp[1] - stamp[0]) - (int)(base[1] - base[0]);
}

static unsigned sct_check(volatile struct sct_packet *p, volatile struct sct_row *r)
{
    const volatile struct snw_trace *const t = &r->trace;
    const volatile uint32_t *const stamps[] = {
        t->reference, t->offer, t->store_close, t->read_open, t->read_close,
    };
    unsigned bad = 0;
    for (unsigned i = 0; i < sizeof stamps / sizeof stamps[0]; ++i)
        if (stamps[i][1] - stamps[i][0] - 1 > 1 || stamps[i][2] - stamps[i][0] != 3)
            bad |= BAD_PHASE;
    if (sct_clocks(t->offer, t->reference) != (int)t->age ||
        sct_clocks(t->read_open, t->offer) != 2 * (int)t->gap)
        bad |= BAD_PHASE;
    const uint32_t watched = DMA_BUSY | IO_BUSY | SI_IRQ | SI_ERROR;
    const uint32_t error = p->status & SI_ERROR;
    const uint32_t pending = t->posted ? SI_IRQ : 0;
    if ((t->pre_status & watched) != error || (t->pre_mi & MI_SI) ||
        (t->idle[1] & watched) != (error | pending) ||
        (t->irq[1] & MI_SI) != (t->posted ? MI_SI : 0) ||
        (r->ack_status & watched) != error || (r->ack_mi & MI_SI))
        bad |= BAD_STATUS;
    if (t->reference_value != p->saved[2] || t->read_value != p->saved[0])
        bad |= BAD_WORD;
    if (!(r->ri_before & RI_ENABLE) || ((r->ri_before ^ r->ri_after) & ~RI_BANK))
        bad |= BAD_SETUP;
    return bad;
}

static void sct_finish(struct accu_result *result)
{
    volatile struct sct_packet *const p = sct_packet();
    if (p->count != p->expected)
        p->flags |= BAD_SETUP;
    accu_exact(result, p->flags, 0);
    if (!p->flags) {
        for (unsigned i = 0; i < p->count; ++i) {
            const volatile struct snw_trace *const t = &p->rows[i].trace;
            /* The dependent return stays on the established PIF serial
               lattice. Keep every full-period displacement in the trace. */
            const int closes = sct_clocks(t->read_close, t->reference);
            const int residual = (closes + SCT_PERIOD / 2) % SCT_PERIOD - SCT_PERIOD / 2;
            accu_timing_in_range(residual, -SCT_RETURN_SKEW, SCT_RETURN_SKEW);
            /* VR4300 UM §12.5.4. The single posted SW issues in the
               sham's slot and the first following stamp is one clock later. */
            const int slot = sct_clocks(t->store_close, t->offer) - 7;
            accu_timing_in_range(slot, 1, 1);
            if ((i & 1u) || t->gap > 1152)
                continue;
            /* Both early cuts open before the minimum 27-word store
               service has elapsed (PST1). The held read must acquire a
               later serial return than the identically phased sham.
               Keep the exact number of extra periods observational,
               since the PIF background eligibility can move between visits. */
            const volatile struct snw_trace *const other = &p->rows[i + 1].trace;
            const int other_close = sct_clocks(other->read_close, other->reference);
            const int added = t->posted ? closes - other_close : other_close - closes;
            accu_timing_at_least(added, SCT_PERIOD - 2 * SCT_RETURN_SKEW);
        }
    }
    accu_probe_capture(SCT_ID, ACCU_SCRATCH(probe_packet),
                       offsetof(struct sct_packet, rows) + p->count * sizeof p->rows[0]);
}

static void si_cached_turn(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    const uint32_t initial_status = *si_status;
    if ((initial_status & (DMA_BUSY | IO_BUSY | SI_IRQ)) || (*mi & MI_SI)) {
        accu_skip(result, 1);
        return;
    }
    volatile struct sct_packet *const p = sct_packet();
    const unsigned parameter = accu_test_argument();
    const unsigned bytes = 4 * (sct_end - sct_image);
    const bool compact = !parameter;
    const uint32_t start = TICKS_READ();
    /* Cover the early pending read, a sampled step, the end of the
       overlap, and the settled read. Leave intermediate slots in /4–/8. */
    const unsigned compact_gaps[] = {0, 1, SCT_GAPS - 4, SCT_GAPS - 1};
    const unsigned compact_phases[] = {0, 2, 26, 31, 51, 56};
    const unsigned phases = compact ? sizeof compact_phases / sizeof compact_phases[0] : SCT_PHASES;
    const unsigned gaps = compact ? sizeof compact_gaps / sizeof compact_gaps[0] : SCT_GAPS;
    const unsigned rows = 2 * phases * gaps;
    const size_t packet_size = offsetof(struct sct_packet, rows) + rows * sizeof p->rows[0];
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(probe_packet), packet_size);
    memset((void *)p, 0, packet_size);
    p->magic = SCT_MAGIC;
    p->version = 1;
    p->parameter = parameter;
    p->expected = rows;
    p->status = initial_status;
    p->runner = PWC_CODE;
    p->store = PWC_CODE + 4 * (sct_store - sct_image);
    p->read = PWC_CODE + 4 * (sct_read - sct_image);
    p->mask = *mi_mask;
    p->dram = *si_dram;
    for (unsigned i = 0; i < WORDS; ++i)
        p->saved[i] = pif[i];
    if (p->saved[WORDS - 1] & 0xffu) {
        accu_skip(result, 0x200u | (p->saved[WORDS - 1] & 0xffu));
        return;
    }
    accu_after_cleanup(sct_finish);
    uint32_t origin;
    if (bytes > PWC_CODE_BYTES || !accu_guard_rcp_origin(&origin) || accu_refresh_devices_busy()) {
        p->flags |= BAD_SETUP;
        return;
    }
    p->origin = origin;
    accu_probe_save_video();
    accu_on_cleanup(sct_cleanup);
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    *mi_mask = 4;
    __asm__ volatile("sync" ::: "memory");
    if (!accu_probe_quiet_ntsc_video()) {
        p->flags |= BAD_SETUP;
        return;
    }

    uint32_t image[PWC_CODE_BYTES / 4];
    memcpy(image, sct_image, bytes);
    const unsigned slot = sct_store - sct_image;
    for (unsigned i = 0; i < rows; ++i) {
        const unsigned cell = parameter == SCT_REVERSE ? rows - 1 - i : i;
        const unsigned phase = cell / 2 % phases;
        const unsigned gap = cell / (2 * phases);
        const bool posted = (cell ^ phase ^ gap) & 1u;
        volatile struct sct_row *const r = &p->rows[p->count++];
        volatile struct snw_trace *const t = &r->trace;
        t->write = SLR_PIF;
        t->read = SLR_PIF;
        const unsigned offset = phase < 3 ? phase : 6 + 5 * (phase - 3);
        t->age = 2 * PWC_QUIET_AGE + (compact ? compact_phases[phase] : offset);
        t->gap = sct_gaps[compact ? compact_gaps[gap] : gap];
        t->posted = posted;

        /* Only the store slot changes. The copied caller warms every
           I-cache line after installation. No data memory follows the
           offer until the dependent LW and its return taps finish. */
        image[slot] = posted ? sct_image[slot] : 0;
        accu_install_code((void *)PWC_CODE, image, bytes);
        r->ri_before = *ri;
        const unsigned fault = ((sct_run *)PWC_CODE)(t, p->saved[0]);
        r->ri_after = *ri;
        if (!fault && posted) {
            *si_status = 0;
            __asm__ volatile("sync" ::: "memory");
        }
        r->ack_status = *si_status;
        r->ack_mi = *mi;
        r->flags = fault ? BAD_SETUP : sct_check(p, r);
        p->flags |= r->flags;
        if (fault)
            break;
    }
    p->elapsed = TICKS_READ() - start;
}

static const struct accu_parameter_range sct_ranges[] = {
    {0, 0, 1, "Compact saved-word SW and sham"},
    {SCT_FORWARD, SCT_REVERSE, 4, "Serial phase sweep, reciprocal order"},
};
static const struct accu_parameters sct_parameters = {
    .ranges = sct_ranges, .range_count = sizeof sct_ranges / sizeof sct_ranges[0],
};
const struct accu_test_meta accu_meta_4065 = {.parameters = &sct_parameters};
