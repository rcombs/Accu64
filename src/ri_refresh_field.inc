#include "ri_refresh_field_layout.h"

enum {
    RFH_ID = 2467, RFH_MAGIC = 0x52464831, /* RFH1 */
    RFH_PROFILES = 4, RFH_POLARITIES = 2, RFH_KINDS = 4, RFH_VI_WORDS = VI_REGS + 1,
    RFH_HORIZONTAL = 2047, RFH_VALUE_SEED = 0x16c7953b,
};
enum { RFH_HOT, RFH_INSTRUCTION, RFH_DATA_MISS, RFH_VI };

static const int16_t rfh_ages[] = {
    -96, -80, -64, -56, -48, -40, -36, -34, -32, -30, -28, -26, -24, -22, -20, -18, -16, -8,
    0, 8, 16, 24, 32, 40, 48, 64, 144,
};
enum {
    RFH_AGES = sizeof rfh_ages / sizeof *rfh_ages,
    RFH_CELLS = RFH_POLARITIES * RFH_KINDS * RFH_AGES,
    RFH_ROWS = VISITS * RFH_PROFILES * RFH_CELLS,
};

struct rfh_trace {
    struct edge pre[3], first_post_read, post[2];
    uint32_t gate, open, first, load, close, value;
    uint32_t pre_i, pre_d, post_i, post_d, stage, initial;
};

struct rfh_row {
    uint32_t profile, visit, polarity, kind;
    int32_t offset;
    uint32_t flags;
    struct rfh_trace trace;
};

struct rfh_profile {
    uint32_t horizontal, vertical, period, inherited, before[RFH_VI_WORDS], after[RFH_VI_WORDS];
};

struct rfh_packet {
    uint32_t magic, version, flags, count, expected, stride, elapsed;
    uint32_t code, launch, target, demand, data, alias, data_alias;
    uint32_t stamp, boot_vertical, initial_ri, final_ri, busy_before, busy_after;
    uint32_t saved[RFH_VI_WORDS], restored[RFH_VI_WORDS];
    struct rfh_profile profiles[VISITS][RFH_PROFILES];
    struct rfh_row rows[RFH_ROWS];
};

#define RFH_PACKET (*(struct rfh_packet *)(void *)ACCU_SCRATCH(probe_packet))
#define RFH_WORK (*(struct rfh_trace *)(void *)ACCU_SCRATCH(count_target_live))
#define RFH_TEXT __attribute__((section(".text.accu64.after_scopes.final.5.refresh_field")))

extern const uint32_t accu_rfh_runner[], accu_rfh_runner_end[], accu_rfh_body[];
typedef void rfh_run(struct rfh_trace *, int32_t, uint32_t, uint32_t);

ACCU_SCRATCH_CHECK(refresh_field_code, RFH_CODE_BYTES, 32);
_Static_assert(sizeof(struct rfh_trace) == RFH_TRACE_BYTES && offsetof(struct rfh_trace, gate) == RFH_GATE &&
               offsetof(struct rfh_trace, post) == RFH_POST && offsetof(struct rfh_trace, initial) == RFH_INITIAL &&
               sizeof(struct rfh_row) == 144 && offsetof(struct rfh_packet, rows) == 784 &&
               sizeof(RFH_PACKET) <= ACCU_probe_packet_BYTES, "RFH1 sampler and packet layout");
_Static_assert(RFH_RUNNER == ACCU_SCRATCH_BASE + ACCU_refresh_field_code_OFFSET &&
               (RFH_TARGET & 0x3fff) == (RFH_ALIAS & 0x3fff) &&
               (RFH_TARGET & 0x3fff) + RFH_BODY_BYTES < (RFH_SHAM & 0x3fff) &&
               (RFH_SHAM & 0x3fff) + 32 < (RFH_RUNNER & 0x3fff) &&
               CTR_LIVE + RFH_TRACE_BYTES <= ACCU_SCRATCH_BASE + ACCU_count_target_guard_OFFSET &&
               (RFH_DATA & 0x1fff) == (RFH_DATA_ALIAS & 0x1fff) &&
               (RFH_DATA & 0x1fff) + 16 <= (CTR_LIVE & 0x1fff), "RFH1 disjoint cache lines");

static void rfh_vi(uint32_t values[RFH_VI_WORDS])
{
    for (unsigned i = 0; i < VI_REGS; ++i)
        values[i] = refresh_read(regs[i]);
    values[VI_REGS] = refresh_read(0xa4400010);
}

static bool rfh_vi_matches(const uint32_t values[RFH_VI_WORDS], const struct rfh_profile *p)
{
    const uint32_t leap = p->horizontal == RFH_HORIZONTAL ? RFH_PACKET.saved[LEAP] :
                          p->horizontal << 16 | p->horizontal;
    return !values[CONTROL] && values[V_TOTAL] == p->vertical && values[H_TOTAL] == p->horizontal &&
           values[LEAP] == leap && !values[H_START] &&
           values[V_START] == 0x03ff0000 && values[INTR] == 1023 &&
           (p->vertical ? values[VI_REGS] <= 525 : values[VI_REGS] == 0);
}

static void rfh_restore(void)
{
    for (unsigned i = 1; i < VI_REGS; ++i)
        if (refresh_read(regs[i]) != RFH_PACKET.saved[i])
            refresh_write(regs[i], RFH_PACKET.saved[i]);
}

static bool rfh_tag(uint32_t tag, unsigned address, unsigned mask, unsigned valid)
{
    return (tag & mask) == (((address & 0x1ffff000) >> 4) | valid);
}

static bool rfh_ri(uint32_t value, unsigned baseline)
{
    return ((value ^ baseline) & ~BANK) == 0;
}

static uint32_t rfh_check(const struct rfh_row *r, const struct rfh_profile *p)
{
    const struct rfh_trace *const s = &r->trace;
    if (s->stage != 5)
        return BAD_PROGRESS;
    uint32_t flags = 0;
    if (!rfh_tag(s->pre_i, r->kind == RFH_INSTRUCTION ? RFH_ALIAS : RFH_TARGET, 0x0fffff80, 0x80) ||
        !rfh_tag(s->post_i, RFH_TARGET, 0x0fffff80, 0x80) ||
        !rfh_tag(s->pre_d, r->kind == RFH_DATA_MISS ? RFH_DATA_ALIAS : RFH_DATA, 0x0fffffc0, 0xc0) ||
        !rfh_tag(s->post_d, RFH_DATA, 0x0fffffc0, 0xc0) ||
        (r->kind == RFH_VI ? (p->vertical ? s->value > 525 : s->value != 0) : s->value != RFH_VALUE_SEED))
        flags |= BAD_CONFIG;
    const struct edge *const edges[] = {&s->pre[0], &s->pre[1], &s->pre[2], &s->post[0], &s->post[1]};
    for (unsigned i = 0; i < 5; ++i) {
        if (!rfh_ri(edges[i]->ri, RFH_PACKET.initial_ri) || !(edges[i]->count.hi - edges[i]->count.lo) ||
            (i && (edges[i]->ri ^ edges[i - 1]->ri) != BANK))
            flags |= BAD_TRACE;
    }
    if (!rfh_ri(s->initial, RFH_PACKET.initial_ri) || !rfh_ri(s->first_post_read.ri, RFH_PACKET.initial_ri) ||
        !!(s->post[0].ri & BANK) != r->polarity || (s->pre[2].ri ^ s->post[0].ri) != BANK ||
        s->gate != s->pre[2].count.hi + p->period + r->offset || s->open - s->gate > 12 ||
        s->close - s->open > 256 || s->load - s->open > s->close - s->open ||
        s->first - s->open > s->load - s->open || s->first_post_read.count.lo - s->close > 24)
        flags |= BAD_TRACE;
    return flags;
}

static void rfh_capture(struct accu_result *result)
{
    struct rfh_packet *const p = &RFH_PACKET;
    p->elapsed = refresh_count() - p->elapsed;
    rfh_vi(p->restored);
    for (unsigned i = 0; i < VI_REGS; ++i)
        if (p->restored[i] != p->saved[i])
            p->flags |= BAD_RESTORE;
    p->busy_after = accu_refresh_devices_busy();
    p->final_ri = refresh_read(RI_REFRESH);
    if (p->busy_after != p->busy_before || !rfh_ri(p->final_ri, p->initial_ri))
        p->flags |= BAD_RESTORE;
    if (p->flags && result->kind != ACCU_FAULT)
        accu_exact(result, p->flags, 0);
    accu_probe_capture(RFH_ID, p, offsetof(struct rfh_packet, rows) + p->count * sizeof(struct rfh_row));
}

static bool rfh_witnessed(const struct rfh_trace *s, int32_t period, uint32_t stamp,
                          struct count_bracket *age)
{
    const struct edge *const edges[] = {&s->pre[0], &s->pre[1], &s->pre[2], &s->post[0], &s->post[1]};
    const uint32_t anchor = s->pre[2].count.hi;
    int32_t lo = INT32_MIN, hi = INT32_MAX, prior = INT32_MIN;
    for (unsigned i = 0; i < 5; ++i) {
        const int32_t end = (int32_t)(edges[i]->count.hi - anchor);
        const int32_t index = (end + (end < 0 ? -period / 2 : period / 2)) / period;
        if (index <= prior || (i == 3 && index != 1))
            return false;
        prior = index;
        /* Allow two Count per projected period. A gap can miss an
           opportunity even when the observed BANK samples alternate. */
        const int32_t steps = 1 - index, margin = steps < 0 ? -2 * steps : 2 * steps;
        const int32_t low = (int32_t)(edges[i]->count.lo - anchor) + steps * period - margin;
        const int32_t high = end + steps * period + margin;
        if (low > lo)
            lo = low;
        if (high < hi)
            hi = high;
    }
    if (lo > hi || hi - lo > 64)
        return false;
    const int32_t value = (int32_t)(stamp - anchor);
    *age = (struct count_bracket){value - hi, value - lo};
    return true;
}

struct rfh_band { uint32_t early, late, peak, witnessed; };

static void rfh_score(struct accu_result *result, struct rfh_packet *p)
{
    struct rfh_band bands[VISITS][RFH_PROFILES][RFH_POLARITIES][2] = {0};
    for (unsigned i = 0; i < p->count; ++i) {
        const struct rfh_row *const r = &p->rows[i];
        const struct rfh_trace *const s = &r->trace;
        if (r->kind == RFH_HOT) {
            accu_timing_check(result, s->close - s->open, 5, 5);
            continue;
        }
        if (r->kind == RFH_VI) {
            accu_timing_check(result, s->close - s->load, 12, 15);
            continue;
        }
        const bool instruction = r->kind == RFH_INSTRUCTION;
        const uint32_t open = instruction ? s->open : s->load;
        const uint32_t close = instruction ? s->first : s->close;
        const uint32_t elapsed = close - open;
        if (r->offset <= -64 || r->offset >= 24)
            accu_timing_check(result, elapsed, instruction ? 26 : 22, instruction ? 27 : 23);

        struct rfh_band *const b = &bands[r->visit][r->profile][r->polarity][instruction ? 0 : 1];
        if (r->offset == -96)
            b->early = elapsed;
        if (r->offset == 144)
            b->late = elapsed;
        struct count_bracket age;
        if (!rfh_witnessed(s, p->profiles[r->visit][r->profile].period, open, &age))
            continue;
        if ((int32_t)age.lo <= 24 && (int32_t)age.hi >= -40) {
            ++b->witnessed;
            if (elapsed > b->peak)
                b->peak = elapsed;
        }
    }
    for (unsigned v = 0; v < VISITS; ++v)
        for (unsigned profile = 0; profile < RFH_PROFILES; ++profile)
            for (unsigned polarity = 0; polarity < RFH_POLARITIES; ++polarity)
                for (unsigned data = 0; data < 2; ++data) {
                    const struct rfh_band *const b = &bands[v][profile][polarity][data];
                    if (!b->witnessed || !b->early || !b->late) {
                        p->flags |= BAD_TRACE;
                        continue;
                    }
                    accu_timing_check(result, (int32_t)(b->peak - b->late), data ? 32 : 34, 42);
                    accu_timing_check(result, (int32_t)(b->peak - b->early), data ? 32 : 34, 42);
                }
    if (p->flags)
        accu_exact(result, p->flags, 0);
}

static void RFH_TEXT refresh_field_service(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    struct rfh_packet *const p = &RFH_PACKET;
    const volatile uint32_t *const boot = UncachedAddr(accu_boot_entry_words);
    *p = (struct rfh_packet){
        .magic = RFH_MAGIC, .version = 1, .expected = RFH_ROWS, .stride = sizeof(struct rfh_row),
        .elapsed = refresh_count(), .code = RFH_RUNNER, .launch = RFH_RUNNER + RFH_OPEN_OFF + 4,
        .target = RFH_TARGET, .demand = RFH_TARGET + 16, .data = RFH_DATA, .alias = RFH_ALIAS,
        .data_alias = RFH_DATA_ALIAS, .stamp = boot[ACCU_BOOT_ENTRY_WORDS], .boot_vertical = boot[boot_word_vi_v_sync],
        .initial_ri = refresh_read(RI_REFRESH), .busy_before = accu_refresh_devices_busy(),
    };
    rfh_vi(p->saved);
    accu_after_cleanup(rfh_capture);
    const unsigned bytes = 4 * (accu_rfh_runner_end - accu_rfh_runner);
    if (p->stamp != ACCU_BOOT_ENTRY_STAMP || p->boot_vertical || p->saved[V_TOTAL] || p->saved[CONTROL] ||
        p->busy_before || !(p->initial_ri & ENABLE) || bytes > RFH_CODE_BYTES) {
        p->flags = BAD_ENTRY;
        accu_exact(result, p->flags, 0);
        return;
    }
    accu_on_cleanup(rfh_restore);
    refresh_write(regs[H_START], 0);
    refresh_write(regs[V_START], 0x03ff0000);
    refresh_write(regs[INTR], 1023);
    static const uint32_t inert[8] = {0};
    accu_install_code(ACCU_SCRATCH(refresh_field_code), accu_rfh_runner, bytes);
    accu_install_code((void *)RFH_TARGET, accu_rfh_body, RFH_BODY_BYTES);
    accu_install_code((void *)RFH_ALIAS, inert, sizeof inert);
    accu_install_code((void *)RFH_SHAM, inert, sizeof inert);
    data_cache_hit_writeback_invalidate((void *)RFH_DATA, 16);
    data_cache_hit_writeback_invalidate((void *)RFH_DATA_ALIAS, 16);
    for (unsigned i = 0; i < 4; ++i) {
        ((volatile uint32_t *)(RFH_DATA | 0x20000000u))[i] = RFH_VALUE_SEED + i;
        ((volatile uint32_t *)(RFH_DATA_ALIAS | 0x20000000u))[i] = ~RFH_VALUE_SEED + i;
    }

    bool inherited = true;
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned slot = 0; slot < RFH_PROFILES; ++slot) {
            const unsigned profile = visit ? RFH_PROFILES - 1 - slot : slot;
            struct rfh_profile *const cfg = &p->profiles[visit][profile];
            cfg->horizontal = profile & 2 ? REFRESH_NTSC_TOTAL : RFH_HORIZONTAL;
            cfg->vertical = profile & 1 ? NORMAL_V : 0;
            cfg->period = profile & 2 ? 2979 : 1972;
            /* Preserve the inherited horizontal clock on the startup arm.
               The independent 3093 profile programs matched LEAP values. */
            const uint32_t leap = profile & 2 ? cfg->horizontal << 16 | cfg->horizontal : p->saved[LEAP];
            if (refresh_read(regs[H_TOTAL]) != cfg->horizontal)
                refresh_write(regs[H_TOTAL], cfg->horizontal);
            if (refresh_read(regs[LEAP]) != leap)
                refresh_write(regs[LEAP], leap);
            if (refresh_read(regs[V_TOTAL]) != cfg->vertical) {
                refresh_write(regs[V_TOTAL], cfg->vertical);
                inherited = false;
            }
            cfg->inherited = inherited;
            rfh_vi(cfg->before);
            if (!rfh_vi_matches(cfg->before, cfg))
                p->flags |= BAD_CONFIG;
            for (unsigned i = 0; i < RFH_CELLS; ++i) {
                const unsigned cell = visit ? RFH_CELLS - 1 - i : i;
                const unsigned kind = cell % RFH_KINDS, age = cell / RFH_KINDS % RFH_AGES;
                const unsigned polarity = cell / (RFH_KINDS * RFH_AGES);
                struct rfh_row *const r = &p->rows[p->count++];
                *r = (struct rfh_row){.profile = profile, .visit = visit, .polarity = polarity,
                                     .kind = kind, .offset = rfh_ages[age]};
                memset(&RFH_WORK, 0, sizeof RFH_WORK);
                ((rfh_run *)ACCU_SCRATCH(refresh_field_code))(&RFH_WORK, r->offset, kind | polarity << 2, cfg->period);
                r->trace = RFH_WORK;
                r->flags = rfh_check(r, cfg);
                p->flags |= r->flags;
            }
            rfh_vi(cfg->after);
            if (!rfh_vi_matches(cfg->after, cfg))
                p->flags |= BAD_CONFIG;
        }
    accu_exact(result, p->flags, 0);
    if (!p->flags)
        rfh_score(result, p);
}

#undef RFH_TEXT
