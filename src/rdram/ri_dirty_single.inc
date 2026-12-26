#include "ri_dirty_single_layout.h"

enum {
    DSW_VERSION = 12,
    DSW_FIRST = 1926, DSW_LAST = 1980,
    DSW_DENSE = DSW_QUIET_PHASES + 1,
    DSW_LEADS = DSW_DENSE + 1 + DSW_LAST - DSW_FIRST,
    DSW_ONLY = 0, DSW_PAIR_SHORT, DSW_PAIR_32, DSW_PAIR_64, DSW_KINDS,
    DSW_ROWS = DSW_LEADS * DSW_KINDS * 4,
};

struct dsw_transition {
    struct edge previous, next;
};

struct dsw_sample {
    uint32_t lead, dirty, kind, falling, goal, primer_count, primer_value, stage;
    uint32_t open[3], close[3];
    struct dsw_transition pre[DSW_EDGES];
    struct edge initial;
    struct dsw_transition post[DSW_EDGES];
    uint32_t before_tags[2], after_tags[3], cached[2], backing[4];
};

struct dsw_row {
    struct dsw_sample sample;
    uint32_t flags, clocks;
};

struct dsw_packet {
    uint32_t magic, version, parameter, flags, complete, expected, stride, elapsed;
    uint32_t code, store, target, victim, primer, origin, stamp, boot_horizontal, boot_vertical;
    uint32_t initial_ri, final_ri, busy_before, busy_after;
    uint32_t saved[RFH_VI_WORDS], before[RFH_VI_WORDS], after[RFH_VI_WORDS], restored[RFH_VI_WORDS];
    struct dsw_row rows[DSW_ROWS];
};

enum {
    ACCU_dsw_live_OFFSET = ACCU_dsr_live_OFFSET, ACCU_dsw_live_BYTES = DSW_WORK_BYTES,
};

#define DSW_PACKET (*(struct dsw_packet *)ACCU_SCRATCH(probe_packet))
#define DSW_WORK ((volatile struct dsw_sample *)UncachedAddr(ACCU_SCRATCH(dsw_live)))

extern const uint32_t dsw_image[], dsw_follow[], dsw_finish[];
extern const uint32_t dsw_tail_read[], dsw_tail_close[], dsw_tail_jump[], dsw_tail_end[];

ACCU_SCRATCH_CHECK(dsw_live, DSW_WORK_BYTES, 8);
ACCU_SCRATCH_BEFORE(dsr_code, dsw_live);
_Static_assert(DSR_TARGET - DSW_VICTIM == DSR_CACHE &&
               (DSR_TARGET >> 20) == (DSW_VICTIM >> 20) &&
               (DSR_TARGET >> 12) == (DSW_PRIMER >> 12) &&
               DSW_PRIMER - DSR_TARGET >= 48,
               "DSR1 single-dirty congruent victims and disjoint same-page primer");
_Static_assert(sizeof(struct dsw_sample) == DSW_SAMPLE_BYTES &&
               offsetof(struct dsw_sample, open) == DSW_OPEN &&
               offsetof(struct dsw_sample, close) == DSW_CLOSE &&
               offsetof(struct dsw_sample, pre) == DSW_PRE &&
               offsetof(struct dsw_sample, post) == DSW_POST &&
               offsetof(struct dsw_sample, before_tags) == DSW_BEFORE_TAGS &&
               offsetof(struct dsw_sample, backing) == DSW_BACKING &&
               DSW_SAVED == DSW_SAMPLE_BYTES && DSW_TAG_SAVE == DSW_SAVED + 72 &&
               DSW_WORK_BYTES <= DSW_VICTIM - DSW_CODE - DSW_CODE_BYTES - 16 &&
               sizeof(struct dsw_transition) == DSW_BRACKET_BYTES &&
               offsetof(struct dsw_packet, rows) == 212 &&
               sizeof(DSW_PACKET) <= 0x40000u && sizeof(DSW_PACKET) <= ACCU_probe_packet_BYTES,
               "DSR1 single-dirty packet and scratch layout");

static void dsw_install(unsigned kind)
{
    uint32_t image[DSW_CODE_BYTES / 4];
    memcpy(image, dsw_image, sizeof image);
    uint32_t *tail = image + (dsw_follow - dsw_image);
    if (kind != DSW_ONLY) {
        /* Zero words in the image are NOPs. Put the successor after
           two independent slots or after an additional 32/64 clocks. */
        tail += DSW_SHORT_GAP + (kind - 1) * 32;
        *tail++ = dsw_tail_read[0];
    }
    memcpy(tail, dsw_tail_close, (dsw_tail_end - dsw_tail_close) * sizeof *tail);
    const uintptr_t dest = DSW_CODE + (dsw_finish - dsw_image) * sizeof *tail;
    tail[dsw_tail_jump - dsw_tail_close] = 0x08000000u | ((dest >> 2) & 0x03ffffffu);
    accu_install_code(ACCU_SCRATCH(dsr_code), image, sizeof image);
}

static bool dsw_edge_valid(const struct edge *e, uint32_t ri)
{
    return rfh_ri(e->ri, ri) && e->count.hi - e->count.lo <= 128;
}

static bool dsw_chain_valid(const struct dsw_transition chain[DSW_EDGES], uint32_t ri)
{
    for (unsigned n = 0; n < DSW_EDGES; ++n) {
        const struct dsw_transition *const t = &chain[n];
        if (!dsw_edge_valid(&t->previous, ri) || !dsw_edge_valid(&t->next, ri) ||
            (t->previous.ri ^ t->next.ri) != BANK ||
            t->next.count.hi - t->previous.count.lo > 256 ||
            (n && ((t->previous.ri ^ chain[n - 1].next.ri) != 0 ||
                   t->next.count.hi - chain[n - 1].next.count.hi > 4096)))
            return false;
    }
    return true;
}

static unsigned dsw_words(const struct dsw_sample *s)
{
    const bool pair = s->kind != DSW_ONLY;
    const uint32_t victim = s->dirty ? DSR_DIRTY : dsr_seed(DSW_VICTIM + 12);
    const uint32_t successor = dsr_seed(DSW_VICTIM + 28);
    if (s->primer_value != dsr_seed(DSW_PRIMER) || s->cached[0] != DSR_MARK ||
        s->cached[1] != (pair ? DSR_MARK : successor) ||
        s->backing[0] != victim || s->backing[1] != successor ||
        s->backing[2] != dsr_seed(DSR_TARGET) || s->backing[3] != dsr_seed(DSR_TARGET + 16))
        return DSR_BAD_WORDS;

    const volatile uint32_t *const target = (void *)(DSR_TARGET | 0x20000000u);
    const volatile uint32_t *const old = (void *)(DSW_VICTIM | 0x20000000u);
    for (int i = -4; i < 12; ++i) {
        const uint32_t target_want = i == 0 || (i == 4 && pair) ? DSR_MARK :
                                     dsr_seed(DSR_TARGET + 4 * (intptr_t)i);
        const uint32_t old_want = i == 3 ? victim : dsr_seed(DSW_VICTIM + 4 * (intptr_t)i);
        if (target[i] != target_want || old[i] != old_want)
            return DSR_BAD_WORDS;
    }
    return 0;
}

static unsigned dsw_check(struct dsw_row *r, const struct dsw_packet *p)
{
    const struct dsw_sample *const s = &r->sample;
    if (s->stage != 2)
        return BAD_PROGRESS;
    r->clocks = dsr_clocks(s->open, s->close);
    const struct dsw_transition *const anchor = &s->pre[DSW_EDGES - 1];
    const uint32_t middle = anchor->previous.count.lo +
                            (anchor->next.count.hi - anchor->previous.count.lo) / 2;
    uint32_t goal = middle + s->lead;
    if (s->lead < DSW_QUIET + DSW_QUIET_PHASES) {
        const unsigned phase = s->lead - DSW_QUIET;
        goal += (phase + 3 - (goal - p->origin) % 3) % 3;
    }
    unsigned flags = 0;
    if (!dsr_taps(s->open, 4) || !dsr_taps(s->close, 3) ||
        s->open[2] != s->goal || dsr_count_half(s->open) != 0 || s->goal != goal ||
        s->goal - s->primer_count < 48 || s->goal - s->primer_count > DSW_PRIMER_LEAD ||
        r->clocks > 512 || s->initial.count.lo - s->close[2] > 32)
        flags |= BAD_TRACE;

    if (!dsw_chain_valid(s->pre, p->initial_ri) || !dsw_chain_valid(s->post, p->initial_ri) ||
        !dsw_edge_valid(&s->initial, p->initial_ri) ||
        !!(anchor->next.ri & BANK) != s->falling ||
        s->post[0].previous.ri != s->initial.ri ||
        s->post[0].previous.count.lo - s->initial.count.lo > 4096)
        flags |= BAD_TRACE;

    const unsigned successor = (s->kind == DSW_ONLY ? DSW_VICTIM : DSR_TARGET) + 16;
    if (!rfh_tag(s->before_tags[0], DSW_VICTIM, 0x0fffffc0, 0xc0) ||
        !rfh_tag(s->before_tags[1], DSW_VICTIM + 16, 0x0fffffc0, 0xc0) ||
        !rfh_tag(s->after_tags[0], DSR_TARGET, 0x0fffffc0, 0xc0) ||
        !rfh_tag(s->after_tags[1], successor, 0x0fffffc0, 0xc0) ||
        !rfh_tag(s->after_tags[2], DSW_PRIMER, 0x0fffffc0, 0xc0))
        flags |= DSR_BAD_TAGS;
    return flags | dsw_words(s);
}

/* Bound the first opportunity from both local edge chains. Count
   gaps identify the opportunity index, including skipped toggles.
   The period interval comes from these brackets alone. The fixed
   scale rounds all bounds outward. */
static bool dsw_edge_floor(const struct dsw_sample *s, int *floor)
{
    enum { SCALE = 16, BRACKETS = 2 * DSW_EDGES };
    struct { int line, lo, hi; } samples[BRACKETS];
    const uint32_t zero = s->pre[DSW_EDGES - 1].next.count.hi;
    int period_lo = 0, period_hi = INT32_MAX;
    for (unsigned i = 0; i < BRACKETS; ++i) {
        const struct dsw_transition *const e = i < DSW_EDGES ? &s->pre[i] : &s->post[i - DSW_EDGES];
        const int lo = (int32_t)(e->previous.count.lo - zero);
        const int hi = (int32_t)(e->next.count.hi - zero) + 1;
        const int mid = (lo + hi) / 2;
        const int index = (mid + (mid < 0 ? -DSR_BANK_PERIOD / 2 : DSR_BANK_PERIOD / 2)) / DSR_BANK_PERIOD;
        if (abs(mid - index * DSR_BANK_PERIOD) > 256)
            return false;
        samples[i].line = index;
        samples[i].lo = lo;
        samples[i].hi = hi;
        for (unsigned j = 0; j < i; ++j) {
            const int steps = index - samples[j].line;
            if (steps <= 0)
                return false;
            const int lower = (lo - samples[j].hi) * SCALE / steps;
            const int upper = ((hi - samples[j].lo) * SCALE + steps - 1) / steps;
            period_lo = lower > period_lo ? lower : period_lo;
            period_hi = upper < period_hi ? upper : period_hi;
        }
    }
    if (period_lo > period_hi)
        return false;
    int lo = INT32_MIN, hi = INT32_MAX;
    for (unsigned i = 0; i < BRACKETS; ++i) {
        const int steps = 1 - samples[i].line;
        const int lower = samples[i].lo * SCALE + steps * (steps >= 0 ? period_lo : period_hi);
        const int upper = samples[i].hi * SCALE + steps * (steps >= 0 ? period_hi : period_lo);
        lo = lower > lo ? lower : lo;
        hi = upper < hi ? upper : hi;
    }
    if (lo > hi)
        return false;
    const int opening = (int32_t)(s->open[2] - zero);
    /* The first SW follows the final opening stamp by one clock.
       Return the whole-clock lower bound, rounded down. */
    const int from_open = lo - opening * SCALE;
    *floor = (from_open - (from_open < 0 ? SCALE / 2 - 1 : 0)) / (SCALE / 2) - 1;
    return true;
}

static void dsw_score(struct accu_result *result, struct dsw_packet *p)
{
    static const uint8_t quiet[DSW_KINDS][2][DSW_QUIET_PHASES] = {
        [DSW_ONLY]       = {{ 40,  39,  39}, { 40,  39,  39}},
        [DSW_PAIR_SHORT] = {{ 80,  80,  79}, {110, 110, 109}},
        [DSW_PAIR_32]    = {{112, 111, 111}, {122, 122, 121}},
        [DSW_PAIR_64]    = {{145, 143, 144}, {155, 153, 154}},
    };
    for (unsigned i = 0; i < p->complete; ++i) {
        struct dsw_row *const r = &p->rows[i];
        const struct dsw_sample *const s = &r->sample;
        const unsigned phase = (s->open[2] - p->origin) % 3;
        const int expected = quiet[s->kind][s->dirty][phase];
        if (s->lead < DSW_QUIET + DSW_QUIET_PHASES) {
            accu_timing_check(result, r->clocks, expected, expected);
            continue;
        }
        /* Score the exact late plateau once the whole possible BANK
           aperture is past the quiet closing. The separate late
           control must reach that plateau for every arm. */
        int edge_floor;
        const bool late = dsw_edge_floor(s, &edge_floor) && edge_floor >= expected + 8;
        if (s->lead == DSW_LATE && !late) {
            r->flags |= BAD_TRACE;
            p->flags |= BAD_TRACE;
        }
        if (late)
            accu_timing_check(result, r->clocks, expected, expected);
    }
}

static void dsw_restore(void)
{
    for (unsigned i = 1; i < VI_REGS; ++i)
        if (refresh_read(regs[i]) != DSW_PACKET.saved[i])
            refresh_write(regs[i], DSW_PACKET.saved[i]);
}

static void dsw_capture(struct accu_result *result)
{
    struct dsw_packet *const p = &DSW_PACKET;
    p->elapsed = refresh_count() - p->elapsed;
    p->final_ri = refresh_read(RI_REFRESH);
    p->busy_after = accu_refresh_devices_busy();
    rfh_vi(p->restored);
    for (unsigned i = 0; i < VI_REGS; ++i)
        if (p->saved[i] != p->restored[i])
            p->flags |= BAD_RESTORE;
    if (!rfh_ri(p->initial_ri, p->final_ri) || p->busy_before != p->busy_after)
        p->flags |= BAD_RESTORE;
    if (p->flags && result->kind != ACCU_FAULT)
        accu_exact(result, p->flags, 0);
    accu_probe_capture(RFH_ID, p, offsetof(struct dsw_packet, rows) + p->complete * sizeof(struct dsw_row));
}

static void dsw_run(struct accu_result *result, unsigned parameter)
{
    struct accu_scope_selection selection;
    if (!accu_scope_read_selection(&selection) || selection.version != ACCU_SCOPE_CONFIG_VERSION ||
        selection.id != RFH_ID || selection.parameter != parameter || sys_reset_type() != RESET_COLD) {
        accu_skip(result, ACCU_SKIP_BOOT_FIXTURE);
        return;
    }
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }

    struct dsw_packet *const p = &DSW_PACKET;
    const volatile uint32_t *const boot = UncachedAddr(accu_boot_entry_words);
    memset(p, 0, offsetof(struct dsw_packet, rows));
    p->magic = DSR_MAGIC;
    p->version = DSW_VERSION;
    p->parameter = parameter;
    p->expected = DSW_ROWS;
    p->stride = sizeof(struct dsw_row);
    p->elapsed = refresh_count();
    p->code = DSW_CODE;
    p->store = DSW_CODE + DSW_STORE_OFF;
    p->target = DSR_TARGET;
    p->victim = DSW_VICTIM;
    p->primer = DSW_PRIMER;
    p->stamp = boot[ACCU_BOOT_ENTRY_WORDS];
    p->boot_vertical = boot[boot_word_vi_v_sync];
    p->boot_horizontal = boot[boot_word_vi_h_sync];
    p->initial_ri = refresh_read(RI_REFRESH);
    p->busy_before = accu_refresh_devices_busy();
    rfh_vi(p->saved);
    accu_after_cleanup(dsw_capture);
    if (p->stamp != ACCU_BOOT_ENTRY_STAMP || p->boot_vertical ||
        p->boot_horizontal != RFH_HORIZONTAL || p->saved[CONTROL] || p->saved[V_TOTAL] ||
        p->saved[H_TOTAL] != p->boot_horizontal || p->saved[LEAP] != boot[boot_word_vi_leap] ||
        p->busy_before || !(p->initial_ri & ENABLE)) {
        p->flags = BAD_ENTRY;
        return;
    }

    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    accu_on_cleanup(dsw_restore);
    refresh_write(regs[H_START], 0);
    refresh_write(regs[V_START], 0x03ff0000);
    refresh_write(regs[INTR], 1023);
    rfh_vi(p->before);
    const bool video_ok = !p->before[CONTROL] && !p->before[V_TOTAL] && !p->before[H_START] &&
                          !p->before[VI_REGS] && p->before[H_TOTAL] == RFH_HORIZONTAL &&
                          p->before[LEAP] == p->saved[LEAP] && p->before[V_START] == 0x03ff0000 &&
                          p->before[INTR] == 1023;
    if (!video_ok || !accu_rdp_entry_phase(&p->origin)) {
        p->flags = BAD_CONFIG;
        return;
    }

    const bool reverse = parameter == DSW_REVERSE;
    unsigned installed = DSW_KINDS;
    /* VI is programmed once. The RI oscillator's absolute Count is
       retained across reseeding, image changes and all visits. */
    for (unsigned n = 0; n < DSW_ROWS; ++n) {
        const unsigned cell = reverse ? DSW_ROWS - 1 - n : n;
        const unsigned kind = cell / (DSW_LEADS * 4);
        const unsigned index = (cell / 4) % DSW_LEADS;
        if (kind != installed) {
            dsw_install(kind);
            installed = kind;
        }
        dsr_seed_words(DSW_VICTIM, 8);
        dsr_seed_words(DSR_TARGET, 8);
        dsr_seed_words(DSW_PRIMER, 4);
        memset((void *)UncachedAddr(ACCU_SCRATCH(dsw_live)), 0, DSW_SAMPLE_BYTES);
        DSW_WORK->kind = kind;
        DSW_WORK->falling = (cell >> 1) & 1;
        DSW_WORK->dirty = cell & 1;
        DSW_WORK->lead = index < DSW_QUIET_PHASES ? DSW_QUIET + index :
                         index == DSW_QUIET_PHASES ? DSW_LATE : DSW_FIRST + index - DSW_DENSE;
        ((void (*)(volatile struct dsw_sample *, uint32_t))DSW_CODE)(DSW_WORK, p->origin);
        struct dsw_row *const r = &p->rows[p->complete++];
        r->sample = *DSW_WORK;
        r->clocks = 0;
        r->flags = dsw_check(r, p);
        p->flags |= r->flags;
    }

    rfh_vi(p->after);
    if (memcmp(p->before, p->after, sizeof p->before))
        p->flags |= BAD_CONFIG;
    accu_exact(result, p->flags, 0);
    if (!p->flags)
        dsw_score(result, p);
}
