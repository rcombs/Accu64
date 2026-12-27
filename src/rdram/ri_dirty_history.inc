#include "ri_dirty_history_layout.h"

enum { DSH_VERSION = 17 };
enum { DSH_CLEAN, DSH_EVEN, DSH_ODD, DSH_ARMS };
static const uint16_t dsh_leads[] = {659, 664, 669, 674, 679, 684, 689};
static const uint8_t dsh_cuts[] = {50, 51, 52, 53, 54, 55, 56, 131, 132, 128, 129, 130, 133, 134, 135, DSH_LINES};
static const uint8_t dsh_quiet[] = {1, 2, 39, 40, 41, 49, 50, 51, 52, 53, 54, 55, 56};
static const uint8_t dsh_phases[] = {1, 4};
enum {
    DSH_PHASES = ARRAY_COUNT(dsh_phases), DSH_CUTS = ARRAY_COUNT(dsh_cuts),
    DSH_CELLS = DSH_ARMS * DSH_CUTS,
    DSH_ACTIVE = DSH_PHASES * ARRAY_COUNT(dsh_leads) * DSH_CELLS,
    DSH_GROUP = DSH_ARMS + DSH_PHASES * ARRAY_COUNT(dsh_quiet) + DSH_ACTIVE,
    DSH_ROWS = 2 * DSH_GROUP, DSH_MARKERS = 2 * DSR_CLOCK_MARKERS,
    DSH_BAD_MASK = 512, DSH_BAD_CLOCK = 1024, DSH_BAD_MODEL = 2048,
};
enum { DSH_UNIQUE = 1, DSH_UNRESOLVED, DSH_CONTRADICTION, DSH_NO_CLOCK };

struct dsh_sample {
    uint32_t lead, limit, epoch, control;
    struct edge anchor;
    uint32_t grid, open[3], close[3];
    struct edge post;
    uint32_t mask[3], cache_errors, done;
};
struct dsh_row {
    uint32_t bank, phase, arm, lines, flags, model;
    struct dsh_sample sample;
};
struct dsh_marker {
    uint32_t flags;
    struct dsr_clock_marker sample;
};
struct dsh_packet {
    uint32_t magic, version, parameter, flags, complete, expected, stride, elapsed;
    uint32_t code, store, target, origin, marker_count, initial_ri, final_ri, busy_before, busy_after;
    uint32_t saved[RFH_VI_WORDS], before[RFH_VI_WORDS], restored[RFH_VI_WORDS];
    struct dsh_row rows[DSH_ROWS];
    struct dsh_marker markers[DSH_MARKERS];
};

extern const uint32_t dsh_image[], dsh_store[], dsh_donor_even[], dsh_donor_odd[], dsh_donor_ops[];
#define DSH_PACKET (*(struct dsh_packet *)ACCU_SCRATCH(probe_packet))
#define DSH_WORK ((volatile struct dsh_sample *)UncachedAddr(ACCU_SCRATCH(dsr_live)))
_Static_assert(offsetof(struct dsh_sample, anchor) == DSH_ANCHOR &&
               offsetof(struct dsh_sample, mask) == DSH_MASK &&
               offsetof(struct dsh_sample, done) == DSH_DONE &&
               sizeof(struct dsh_sample) == DSH_SAVED && DSH_WORK_BYTES <= DSR_WORK_BYTES &&
               offsetof(struct dsh_packet, rows) == 164 && sizeof(struct dsh_row) == 112 &&
               sizeof(struct dsh_marker) == 216 && sizeof DSH_PACKET <= ACCU_probe_packet_BYTES,
               "DSR1 two-opportunity scratch and packet layout");
_Static_assert((0x800 - (DSH_TARGET & 0x7ff)) / 16 == 40 && DSH_LINES * 16 < DSR_CACHE &&
               (DSH_TARGET & 0x7ff) + DSH_LINES * 16 < 0x1000,
               "One row crossing after forty unique cache indices");

static void dsh_install(unsigned arm)
{
    uint32_t image[DSH_CODE_BYTES / 4];
    memcpy(image, dsh_image, sizeof image);
    if (arm == DSH_EVEN)
        image[dsh_donor_even - dsh_image] = dsh_donor_ops[0];
    if (arm == DSH_ODD)
        image[dsh_donor_odd - dsh_image] = dsh_donor_ops[1];
    accu_install_code(ACCU_SCRATCH(dsr_code), image, sizeof image);
}

static uint32_t dsh_mask(unsigned arm)
{
    return arm == DSH_EVEN ? RRG_EVEN_BIT : arm == DSH_ODD ? RRG_PEER_BIT : 0;
}

static unsigned dsh_check(const struct dsh_row *r, const struct dsh_packet *p)
{
    const struct dsh_sample *const s = &r->sample;
    if (s->done != (s->control ? 2u : 1u))
        return BAD_PROGRESS;
    if (!rfh_ri(s->anchor.ri, p->initial_ri) || s->anchor.count.hi - s->anchor.count.lo > 96 ||
        !!(s->anchor.ri & BANK) != r->bank)
        return BAD_TRACE;
    if (s->control) {
        const unsigned before = dsh_mask(r->arm);
        const unsigned first = r->bank ? RRG_PEER_BIT : RRG_EVEN_BIT;
        if ((s->mask[0] & 0xff00u) != before || (s->mask[1] & 0xff00u) != (before & ~first) ||
            (s->mask[2] & 0xff00u) || s->open[1] - s->open[0] > 96 ||
            s->close[1] - s->close[0] > 96 ||
            (s->open[2] ^ s->anchor.ri) != BANK || s->close[2] != s->anchor.ri ||
            s->open[0] - s->anchor.count.hi - (DSR_BANK_PERIOD + 224) > 20 ||
            s->close[0] - s->anchor.count.hi - (2 * DSR_BANK_PERIOD + 224) > 20)
            return DSH_BAD_MASK;
        return 0;
    }

    const unsigned half = dsr_count_half(s->open);
    const uint32_t planned = s->grid + s->lead;
    const uint32_t opening = planned + ((r->phase >> 1) + 3 - (planned - p->origin) % 3) % 3;
    if (!dsr_taps(s->open, 4) || !dsr_taps(s->close, 3) ||
        2 * ((s->open[2] - p->origin) % 3) + half != r->phase ||
        !dsr_grid_near(s->grid, s->anchor.count.hi) ||
        (s->epoch && (s->grid - s->epoch) % (3 * DSR_BANK_PERIOD)) ||
        s->open[2] != opening ||
        s->post.count.lo - s->close[2] > 32 || !rfh_ri(s->post.ri, p->initial_ri))
        return BAD_TRACE;
    if (s->cache_errors)
        return DSR_BAD_TAGS;

    const volatile uint32_t *const ram = UncachedAddr((void *)DSH_TARGET);
    for (int i = -4; i < 4 * (DSH_LINES + 1); ++i) {
        const uint32_t want = i >= 0 && i < (int)(4 * r->lines) ? DSR_MARK : DSR_SEED;
        if (ram[i] != want)
            return DSR_BAD_WORDS;
    }
    return 0;
}

static void dsh_visit(struct dsh_packet *p, struct dsh_row *r, unsigned *installed)
{
    if (*installed != r->arm) {
        dsh_install(r->arm);
        *installed = r->arm;
    }
    if (!r->sample.control) {
        volatile uint32_t *const ram = UncachedAddr((void *)DSH_TARGET);
        for (int i = -4; i < 4 * (DSH_LINES + 1); ++i)
            ram[i] = DSR_SEED;
    }
    *DSH_WORK = r->sample;
    ((void (*)(volatile struct dsh_sample *, uint32_t, unsigned, unsigned))DSH_CODE)
        (DSH_WORK, p->origin, r->phase, r->bank);
    r->sample = *DSH_WORK;
    r->flags = dsh_check(r, p);
    p->flags |= r->flags;
}

static void dsh_restore(void)
{
    for (unsigned i = 1; i < VI_REGS; ++i)
        if (refresh_read(regs[i]) != DSH_PACKET.saved[i])
            refresh_write(regs[i], DSH_PACKET.saved[i]);
}

static void dsh_capture(struct accu_result *result)
{
    struct dsh_packet *const p = &DSH_PACKET;
    p->elapsed = refresh_count() - p->elapsed;
    p->final_ri = refresh_read(RI_REFRESH);
    p->busy_after = accu_refresh_devices_busy();
    rfh_vi(p->restored);
    if (memcmp(p->saved, p->restored, sizeof p->saved) ||
        !rfh_ri(p->initial_ri, p->final_ri) || p->busy_before != p->busy_after)
        p->flags |= BAD_RESTORE;
    if (p->flags && result->kind != ACCU_FAULT)
        accu_exact(result, p->flags, 0);
    accu_probe_capture(RFH_ID, p, offsetof(struct dsh_packet, markers) + p->marker_count * sizeof p->markers[0]);
}

#include "ri_dirty_history_model.inc"

static void dsh_run(struct accu_result *result, unsigned parameter)
{
    struct accu_scope_selection selection;
    if (!accu_scope_read_selection(&selection) || selection.version != ACCU_SCOPE_CONFIG_VERSION ||
        selection.id != RFH_ID || selection.parameter != parameter || sys_reset_type() != RESET_COLD) {
        accu_skip(result, ACCU_SKIP_BOOT_FIXTURE);
        return;
    }
    if (get_tv_type() != TV_NTSC || !is_memory_expanded()) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    struct dsh_packet *const p = &DSH_PACKET;
    memset(p, 0, sizeof *p);
    p->magic = DSR_MAGIC;
    p->version = DSH_VERSION;
    p->parameter = parameter;
    p->expected = DSH_ROWS;
    p->stride = sizeof(struct dsh_row);
    p->elapsed = refresh_count();
    p->code = DSH_CODE;
    p->store = DSH_CODE + 4 * (dsh_store - dsh_image);
    p->target = DSH_TARGET;
    p->initial_ri = refresh_read(RI_REFRESH);
    p->busy_before = accu_refresh_devices_busy();
    rfh_vi(p->saved);
    accu_after_cleanup(dsh_capture);
    const volatile uint32_t *const boot = UncachedAddr(accu_boot_entry_words);
    if (boot[ACCU_BOOT_ENTRY_WORDS] != ACCU_BOOT_ENTRY_STAMP ||
        boot[boot_word_vi_v_sync] || boot[boot_word_vi_h_sync] != RFH_HORIZONTAL ||
        p->saved[CONTROL] || p->saved[V_TOTAL] || p->saved[H_TOTAL] != RFH_HORIZONTAL ||
        p->saved[LEAP] != boot[boot_word_vi_leap] || p->busy_before || !(p->initial_ri & ENABLE)) {
        p->flags = BAD_ENTRY;
        return;
    }
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    accu_on_cleanup(dsh_restore);
    refresh_write(regs[H_START], 0);
    refresh_write(regs[V_START], 0x03ff0000);
    refresh_write(regs[INTR], 1023);
    rfh_vi(p->before);
    if (p->before[VI_REGS] || !accu_rdp_entry_phase(&p->origin)) {
        p->flags = BAD_CONFIG;
        return;
    }

    data_cache_hit_writeback_invalidate((void *)(DSH_TARGET - 16), DSH_LINES * 16 + 32);
    refresh_write(RRG_EVEN_WORD, 0);
    refresh_write(RRG_PEER_WORD, 0);
    accu_install_code(ACCU_SCRATCH(grant_release_code), ros_sampler, RCD_BYTES);
    const bool reverse = parameter == DSH_REVERSE;
    unsigned installed = DSH_ARMS;
    unsigned mark = 0;
    uint32_t epoch = 0;
    for (unsigned i = 0; i < DSH_ROWS; ++i) {
        if (i % DSH_GROUP == 0) {
            epoch = 0;
            mark = 0;
        }
        const unsigned cell = reverse ? DSH_ROWS - 1 - i : i;
        const unsigned slot = cell % DSH_GROUP;
        struct dsh_row *const r = &p->rows[p->complete++];
        r->bank = cell / DSH_GROUP;
        if (slot < DSH_ARMS) {
            r->arm = slot;
            r->sample.control = 1;
        } else if (slot < DSH_GROUP - DSH_ACTIVE) {
            const unsigned quiet = slot - DSH_ARMS;
            r->phase = dsh_phases[quiet / ARRAY_COUNT(dsh_quiet)];
            r->lines = dsh_quiet[quiet % ARRAY_COUNT(dsh_quiet)];
            r->sample.lead = DSH_QUIET;
        } else {
            const unsigned active = slot - (DSH_GROUP - DSH_ACTIVE);
            const unsigned plan = active / DSH_CELLS;
            r->phase = dsh_phases[plan / ARRAY_COUNT(dsh_leads)];
            r->lines = dsh_cuts[active / DSH_ARMS % DSH_CUTS];
            r->arm = active % DSH_ARMS;
            r->sample.lead = dsh_leads[plan % ARRAY_COUNT(dsh_leads)];
            if (active % DSH_CELLS == (reverse ? DSH_CELLS - 1 : 0))
                epoch = 0;
            r->sample.epoch = epoch;
        }
        r->sample.limit = DSH_TARGET + 16 * r->lines;
        dsh_visit(p, r, &installed);
        if (!r->sample.epoch)
            epoch = r->sample.anchor.count.hi;

        /* ROS1 markers are independent visits. A subsequent sample
           rebuilds the stream and donor state from scratch. */
        const unsigned emitted = dsh_marks_after(i);
        if (emitted != mark) {
            struct dsh_marker *const m = &p->markers[p->marker_count++];
            m->flags = dsr_clock_mark(&m->sample, p->origin, p->initial_ri, mark++, r->bank);
            p->flags |= m->flags;
        }
    }
    if (refresh_read(RRG_EVEN_WORD) || refresh_read(RRG_PEER_WORD))
        p->flags |= DSR_BAD_WORDS;
    if (!p->flags)
        dsh_score(p);
    accu_exact(result, p->flags, 0);
}
