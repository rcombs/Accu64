#include "si_word_edges_layout.h"

enum {
    SWE_FORWARD = 0x10, SWE_REVERSE, SWE_MAGIC = 0x53574531, /* SWE1 */
    SWE_EPOCH = 16800, SWE_EARLY = 1700, SWE_REGISTER_GUARD = 2600, SWE_LATE_CUT = 4300,
    SWE_SETTLED = 5376, SWE_BEFORE_STEP = 94, SWE_AFTER_STEP = 96, SWE_LATE_SLOT = 114,
    SWE_INTERIOR = 1900, SWE_PRIOR_RETURN = 13440, SWE_PERIOD = 96,
    SWE_TAP_OFFSET = 7, SWE_REPLY_FLOOR = 5568 - (SWE_EARLY + SWE_TAP_OFFSET),
};
enum { SWE_STATUS, SWE_MI, SWE_REPLY, SWE_NO_STORE, SWE_NO_READ, SWE_STORE_CUT_ARM };

/* Programmed CPU clocks. The prior read offer is held fixed when the
   store is translated. Each history move is an integral PIF period. */
static const uint16_t swe_histories[] = {SWE_SETTLED, 2688, 2304, SWE_SETTLED};
static const uint8_t swe_slots[] = {SWE_BEFORE_STEP, SWE_AFTER_STEP, SWE_LATE_SLOT};
static const uint16_t swe_register_cuts[][16] = {
    /* Settled, before and after the access-phase step. */
    {SWE_EARLY, 1840, 1868, 1870, 1872, 1888, 1890, 1892,
     1898, SWE_INTERIOR, 1902, 1918, 1928, 1930, 1960, SWE_REGISTER_GUARD},
    {SWE_EARLY, SWE_INTERIOR, 1920, 1930, 1932, 1934, 1936, 1938,
     1940, 1942, 1944, 1946, 1948, 1960, 2020, SWE_REGISTER_GUARD},
    /* Move the previous dependent read through the recovery window. */
    {SWE_EARLY, 1970, 1990, 2018, 2020, 2022, 2038, 2040,
     2042, 2048, 2050, 2052, 2068, 2070, 2100, SWE_REGISTER_GUARD},
    {SWE_EARLY, 2170, 2200, 2228, 2230, 2232, 2258, 2260,
     2262, 2278, 2280, 2282, 2298, 2320, 2360, SWE_REGISTER_GUARD},
};
static const uint16_t swe_read_cuts[] = {
    SWE_EARLY, 1930, 2140, 3180, 3350, 3490, 3630, 3920, SWE_LATE_CUT,
};
enum {
    SWE_REG_CELLS = 2 * sizeof swe_register_cuts[0] / sizeof swe_register_cuts[0][0],
    SWE_READ_CELLS = 2 * sizeof swe_read_cuts / sizeof swe_read_cuts[0],
    SWE_CELLS = SWE_REG_CELLS + SWE_READ_CELLS + 2,
    SWE_ROWS = sizeof swe_histories / sizeof swe_histories[0] * sizeof swe_slots * SWE_CELLS,
};

struct swe_extra {
    uint32_t prior_value, store_cut, open_middle, open_last, close_middle, close_last, late;
};
struct swe_row {
    uint32_t history, slot, cut, arm, flags, ri_before, ri_after, done_status, done_mi, ack_status, ack_mi;
    struct slr_trace t;
    struct swe_extra extra;
};
struct swe_packet {
    uint32_t magic, version, parameter, origin, count, flags, elapsed;
    uint32_t sw_pc, tap_pc, starting_status, tag, saved[WORDS];
    struct swe_row rows[SWE_ROWS];
};

extern const uint32_t swe_worker[], swe_end[], swe_store[], swe_read[];
extern const uint32_t swe_status[], swe_mi[], swe_sham[], swe_cut[], slr_cached_size[];

_Static_assert(SLR_CALLER >= ACCU_SCRATCH_BASE + ACCU_probe_packet_OFFSET + sizeof(struct swe_packet) &&
               sizeof(struct slr_trace) == SWE_PRIOR_VALUE &&
               offsetof(struct swe_row, extra) - offsetof(struct swe_row, t) == SWE_PRIOR_VALUE &&
               offsetof(struct swe_extra, late) + SWE_PRIOR_VALUE == SWE_LATE,
               "SWE1 rows and trace fit below the warmed caller");

static bool swe_posts(unsigned arm)
{
    return arm != SWE_NO_STORE && arm != SWE_STORE_CUT_ARM;
}

static bool swe_prepare_fixture(struct accu_result *result, uint32_t *origin,
                                uint32_t *starting_status, uint32_t saved[WORDS],
                                unsigned imem_bytes, unsigned bytes)
{
    if (bytes > SLR_CACHED - SLR_CALLER) {
        accu_exact(result, BAD_SETUP, 0);
        return false;
    }
    if (!slr_prepare(result, origin, starting_status, saved, imem_bytes, false))
        return false;
    /* The cold neutral packet begins with an end marker. Both data
       words and the command byte have the values used by SLP2. */
    if (saved[0] != 0xfe000000 || saved[1] || saved[2]) {
        accu_exact(result, BAD_SETUP, 0);
        return false;
    }
    uint32_t image[0x400 / sizeof(uint32_t)];
    memcpy(image, slp_worker, imem_bytes);
    image[slp_poll - slp_worker] = *slp_skip;
    image[slp_mask - slp_worker] = 0;
    volatile uint32_t *const imem = (void *)SLR_IMEM;
    for (unsigned i = 0; i < imem_bytes / 4; ++i)
        imem[i] = image[i];
    __asm__ volatile("sync" ::: "memory");
    return true;
}

static void swe_install_caller(const uint32_t *start, const uint32_t *end,
                               const uint32_t *size, unsigned bytes)
{
    uint32_t caller[(SLR_CACHED - SLR_CALLER) / sizeof(uint32_t)];
    const unsigned caller_bytes = 4 * (end - start);
    memcpy(caller, start, caller_bytes);
    /* The shared caller fills the installed cached image before BANK. */
    const unsigned size_slot = size - start;
    caller[size_slot] = (caller[size_slot] & 0xffff0000u) | bytes;
    accu_install_code((void *)SLR_CALLER, caller, caller_bytes);
}

static bool swe_prepare(struct accu_result *result, struct swe_packet *p, unsigned imem_bytes, unsigned bytes)
{
    if (!swe_prepare_fixture(result, &p->origin, &p->starting_status, p->saved, imem_bytes, bytes))
        return false;
    swe_install_caller(slr_caller, slr_caller_end, slr_cached_size, bytes);
    return true;
}

static void swe_install(unsigned arm)
{
    uint32_t image[0x400 / sizeof(uint32_t)];
    const unsigned bytes = 4 * (swe_end - swe_worker);
    memcpy(image, swe_worker, bytes);
    if (!swe_posts(arm))
        image[swe_store - swe_worker] = arm == SWE_NO_STORE ? 0 : *swe_cut;
    const uint32_t *sample = arm == SWE_STATUS ? swe_status : arm == SWE_MI ? swe_mi :
                             arm == SWE_NO_READ || arm == SWE_STORE_CUT_ARM ? swe_sham : swe_read;
    image[swe_read - swe_worker] = *sample;
    accu_install_code((void *)SLR_CACHED, image, bytes);
}

static int swe_half(uint32_t first, uint32_t middle, uint32_t last)
{
    const uint32_t hop = middle - first;
    return last - first == 3 && (hop == 1 || hop == 2) ? (int)hop - 1 : -1;
}

static unsigned swe_finish_visit(struct swe_row *r, bool posted, uint32_t tag,
                                 uint32_t starting_status, const uint32_t saved[WORDS])
{
    const struct slr_trace *const t = &r->t;
    if (!drain())
        return BAD_SETUP;
    r->done_status = *si_status;
    r->done_mi = *mi;
    unsigned flags = 0;
    const uint32_t expected = posted ? tag : saved[1];
    for (unsigned i = 0; i < WORDS; ++i)
        if (pif[i] != (i == 1 ? expected : saved[i]))
            flags |= BAD_WORD;
    if ((r->done_status & (DMA_BUSY | IO_BUSY)) ||
        ((r->done_status ^ starting_status) & SI_ERROR) || *si_dram != owner.dram ||
        !!(r->done_status & SI_IRQ) != posted || !!(r->done_mi & MI_SI) != posted)
        flags |= BAD_STATUS;
    if (r->arm == SWE_STATUS) {
        const bool busy = t->value & IO_BUSY;
        /* The in-flight direct-write status encodes serializer state in
           the low fields, including the bit labelled DMA_BUSY at idle. */
        if ((!busy && ((t->value ^ starting_status) & SI_ERROR)) ||
            (r->cut == SWE_EARLY && !busy) || (r->cut == SWE_REGISTER_GUARD && busy))
            flags |= BAD_STATUS;
    }
    if (r->arm == SWE_MI &&
        ((r->cut == SWE_EARLY && (t->value & MI_SI)) ||
         (r->cut == SWE_REGISTER_GUARD && !(t->value & MI_SI))))
        flags |= BAD_IRQ;
    if (r->arm == SWE_REPLY && t->value != tag && t->value != saved[1])
        flags |= BAD_WORD;
    if ((r->arm == SWE_NO_STORE || (r->arm == SWE_REPLY && r->cut == SWE_LATE_CUT)) &&
        t->value != expected)
        flags |= BAD_WORD;
    if (!restore_word())
        flags |= BAD_RESTORE;
    r->ack_status = *si_status;
    r->ack_mi = *mi;
    if ((r->ack_status ^ starting_status) & SI_ERROR)
        flags |= BAD_STATUS;
    return flags;
}

static unsigned swe_sample_visit(struct swe_row *r, bool posted, uint32_t tag,
                                 uint32_t starting_status, const uint32_t saved[WORDS])
{
    struct slr_trace *const t = &r->t;
    t->worker = SLR_CACHED;
    t->train = SWE_EPOCH + r->slot;
    t->age = (SWE_EPOCH - r->history) / 2;
    t->old = SWE_EPOCH + r->cut;
    t->tag = tag;
    r->ri_before = *ri;
    if ((*si_status & (DMA_BUSY | IO_BUSY | SI_IRQ)) || (*mi & MI_SI))
        return BAD_SETUP;
    owner.changed = posted;
    const unsigned error = ((unsigned (*)(struct slr_trace *))SLR_CALLER)(t);
    r->ri_after = *ri;
    if (error)
        return BAD_SETUP;
    unsigned flags = swe_finish_visit(r, posted, tag, starting_status, saved);
    if (r->extra.late)
        return flags | BAD_PHASE;
    if (t->marker != saved[2] || r->extra.prior_value != saved[2])
        flags |= BAD_WORD;
    if (!(t->bank & RI_BANK) || !(r->ri_before & RI_ENABLE) ||
        ((r->ri_before ^ r->ri_after) & ~RI_BANK) || t->edge[1] - t->edge[0] > 128 ||
        t->reference[0] - t->edge[1] < 160 || t->reference[0] - t->edge[1] > 2000)
        flags |= BAD_SETUP;
    const int ref_half = swe_half(t->reference[0], t->reference[1], t->reference[2]);
    const int open_half = swe_half(t->reply_open, r->extra.open_middle, r->extra.open_last);
    const int close_half = swe_half(t->reply_close, r->extra.close_middle, r->extra.close_last);
    const int prior_open = 2 * (int)(t->after_offer - t->reference[0]) - ref_half;
    const int prior_gate = SWE_EPOCH - (int)r->history;
    /* The prior opener uses one Count word. The first gate takes the
       shared branch path into this worker, leaving the two measured
       projected openings across reference halves. The following load
       gate has its own exact three-stamp clock check. */
    if (ref_half < 0 || open_half < 0 || close_half < 0 ||
        prior_open < prior_gate + 4 || prior_open > prior_gate + 5 ||
        t->offer - t->idle > 10000 ||
        2 * (t->reply_open - t->reference[0]) + open_half - ref_half != SWE_EPOCH + r->cut ||
        t->offer - t->reference[0] < (SWE_EPOCH + r->slot) / 2 ||
        t->offer - t->reference[0] > (SWE_EPOCH + r->slot) / 2 + 3)
        flags |= BAD_PHASE;
    return flags;
}

static unsigned swe_sample(struct swe_packet *p, struct swe_row *r, bool posted)
{
    return swe_sample_visit(r, posted, p->tag, p->starting_status, p->saved);
}

static bool swe_interior(const struct swe_row *r)
{
    return r->history == SWE_SETTLED && r->slot >= SWE_AFTER_STEP &&
           ((r->cut == SWE_INTERIOR && (r->arm == SWE_STATUS || r->arm == SWE_MI)) ||
            (r->cut == SWE_EARLY && (r->arm == SWE_REPLY || r->arm == SWE_NO_STORE)));
}

static bool swe_settled_opening(const struct swe_row *r, uint32_t origin)
{
    const struct slr_trace *const t = &r->t;
    const unsigned half = reference_phase(t, origin) & 1;
    const unsigned open = 2 * (t->after_offer - t->reference[0]);
    const unsigned returned = 2 * (t->idle - t->reference[0]);
    const unsigned before_store = 2 * (t->offer - t->reference[0]);
    /* The two Count halves project the settled PIF origin to the same
       serializer phase. An eligibility deferral can move the prior reply
       one period. Both returns precede the separate SW gate by >3300 CPU
       clocks, and both gates still use the original PIF reference. */
    return open == SWE_EPOCH - SWE_SETTLED + 4 + 2 * half &&
           (returned == SWE_PRIOR_RETURN || returned == SWE_PRIOR_RETURN + SWE_PERIOD) &&
           before_store == SWE_EPOCH + r->slot + 2;
}

static void swe_grade(struct accu_result *result, struct swe_packet *p)
{
    for (unsigned i = 0; i < p->count; ++i) {
        struct swe_row *const r = &p->rows[i];
        const struct slr_trace *const t = &r->t;
        int floor = 1957;
        if (swe_interior(r)) {
            const unsigned side = p->parameter == SWE_REVERSE ? 0 : SWE_CELLS - 1;
            const struct swe_row *const cut = &p->rows[i / SWE_CELLS * SWE_CELLS + side];
            const uint32_t sw_delay = cut->extra.store_cut - cut->t.offer;
            const unsigned phase = reference_phase(t, p->origin);
            const unsigned cut_phase = reference_phase(&cut->t, p->origin);
            /* At 96, the two resolved late-side residues place the SW-PC
               substitution at +157 or +158 CPU clocks. At 114 even the
               earlier Count half and 29-tick cut put it at +173, clear
               of the step and within the same serial service period. */
            const bool late_side = r->slot == SWE_LATE_SLOT ||
                                   ((phase == 0 || phase == 3) && phase == cut_phase && sw_delay == 30);
            /* The SW-PC substitution has its own check on every group.
               Attribute misses to SI only when that control reaches the
               measured interior at this slot. */
            if (late_side && (sw_delay == 29 || sw_delay == 30)) {
                if (!swe_settled_opening(r, p->origin) || !swe_settled_opening(cut, p->origin))
                    r->flags |= BAD_PHASE;
                else if (r->arm == SWE_STATUS && !(t->value & IO_BUSY))
                    r->flags |= BAD_STATUS;
                else if (r->arm == SWE_MI && (t->value & MI_SI))
                    r->flags |= BAD_IRQ;
                else if (r->arm == SWE_REPLY)
                    floor = SWE_REPLY_FLOOR;
            }
        }
        if (r->arm == SWE_STORE_CUT_ARM) {
            /* Same cached delay slot and IMEM target as SLP2/SPS1. */
            accu_timing_check(result, r->extra.store_cut - t->offer, 29, 30);
        } else if (r->arm == SWE_REPLY || r->arm == SWE_NO_STORE) {
            const int open_half = r->extra.open_middle - t->reply_open - 1;
            const int close_half = r->extra.close_middle - t->reply_close - 1;
            const int clocks = 2 * (int)(t->reply_close - t->reply_open) + close_half - open_half - SWE_TAP_OFFSET;
            /* The original PUR1 read floor includes the dependent use.
               Eligibility delays can move the return a whole period. */
            accu_timing_check(result, clocks, floor, 10000);
        }
        p->flags |= r->flags;
    }
    if (p->flags)
        accu_exact(result, p->flags, 0);
}

static void swe_sweep(struct accu_result *result, unsigned parameter)
{
    struct swe_packet *const p = (void *)ACCU_SCRATCH(probe_packet);
    *p = (struct swe_packet){.magic = SWE_MAGIC, .version = 1, .parameter = parameter};
    const unsigned imem_bytes = slp_offset(slp_worker_end);
    if (!swe_prepare(result, p, imem_bytes, 4 * (swe_end - swe_worker)))
        return;
    p->sw_pc = SLR_CACHED + 4 * (swe_store - swe_worker);
    p->tap_pc = SLR_CACHED + 4 * (swe_read - swe_worker);
    p->tag = p->saved[1] ^ SI_POSTED_TAG;
    const uint32_t start = TICKS_READ();
    for (unsigned i = 0; i < SWE_ROWS; ++i) {
        const unsigned cell = (parameter == SWE_REVERSE ? SWE_ROWS - i - 1 : i);
        const unsigned group = cell / SWE_CELLS;
        const unsigned item = cell % SWE_CELLS;
        struct swe_row *const r = &p->rows[p->count++];
        const unsigned slot = group % sizeof swe_slots;
        const unsigned history = group / sizeof swe_slots;
        r->slot = swe_slots[slot];
        r->history = swe_histories[history];
        if (item < SWE_REG_CELLS) {
            unsigned sweep = slot != 0;
            if (history == 1 || history == 2)
                sweep = history + 1;
            r->cut = swe_register_cuts[sweep][item / 2];
            r->arm = SWE_STATUS + item % 2;
        } else if (item < SWE_REG_CELLS + SWE_READ_CELLS) {
            r->cut = swe_read_cuts[(item - SWE_REG_CELLS) / 2];
            r->arm = SWE_REPLY + item % 2;
        } else {
            r->cut = SWE_LATE_CUT;
            r->arm = SWE_NO_READ + item % 2;
        }
        swe_install(r->arm);
        r->flags = swe_sample(p, r, swe_posts(r->arm));
        p->flags |= r->flags;
        if (r->flags & (BAD_SETUP | BAD_RESTORE))
            break;
    }
    p->flags |= slr_restore(p->saved, imem_bytes);
    p->elapsed = TICKS_READ() - start;
    accu_exact(result, p->flags, 0);
    if (!p->flags)
        swe_grade(result, p);
    accu_probe_capture(SLR_ID, p, offsetof(struct swe_packet, rows) + p->count * sizeof p->rows[0]);
}
