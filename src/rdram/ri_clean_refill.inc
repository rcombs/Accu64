#include "ri_clean_refill_layout.h"
#include "cpu/count_phase.h"

enum { CFR_MAGIC = 0x43465231, CFR_Q = 256 }; /* CFR1 */
static const uint16_t cfr_quiet_cuts[] = {1, 4, 5, 8};
static const uint16_t cfr_cold_cuts[] = {1, 2, 3, 4, 5, 8, 31, 32, 33, 34, 35, 36, 96, 256};
static const uint16_t cfr_warm_cuts[] = {1, 4, 256};
static const uint8_t cfr_same_steps[] = {0, 6, 12, 18, 24};
static const uint8_t cfr_tap_lines[] = {1, 2, 3, 32, 33, 34};
enum {
    CFR_STEPS = 25, CFR_FIRST = CFR_PERIOD - 69, CFR_INCREMENT = 3,
    CFR_QUIET_CELLS = 6 * 2 * 2 * ARRAY_COUNT(cfr_quiet_cuts),
    CFR_COLD_CELLS = CFR_STEPS * ARRAY_COUNT(cfr_cold_cuts),
    CFR_WARM_CELLS = CFR_STEPS * ARRAY_COUNT(cfr_warm_cuts),
    CFR_SAME_CELLS = 2 * ARRAY_COUNT(cfr_same_steps) * ARRAY_COUNT(cfr_quiet_cuts),
    CFR_PLAIN_CELLS = CFR_QUIET_CELLS + CFR_COLD_CELLS + CFR_WARM_CELLS + CFR_SAME_CELLS,
    CFR_OBS_QUIET = 12, CFR_OBS_CELLS = CFR_OBS_QUIET + CFR_STEPS,
    CFR_BANK_CELLS = CFR_PLAIN_CELLS + CFR_OBS_CELLS,
    CFR_ROWS = 2 * CFR_BANK_CELLS,
};

struct cfr_sample {
    uint32_t data, end, lead, warm, bank, phase, origin;
    struct edge pre[3], post[3];
    uint32_t stamps[6], prime_count, prime_word, before_tag, after_tag, before_errors, after_errors;
    uint32_t sum, last, goal, done, taps[ARRAY_COUNT(cfr_tap_lines)];
};
struct cfr_row {
    uint32_t cell, flags, clocks;
    int32_t next[2], period[2];
    struct cfr_sample s;
};
struct cfr_packet {
    uint32_t magic, version, profile, flags, complete, expected, stride, elapsed;
    uint32_t code, stream, origin, boot_stamp, boot_ri, initial_ri, final_ri, busy_before, busy_after;
    uint32_t saved[RFH_VI_WORDS], before[RFH_VI_WORDS], restored[RFH_VI_WORDS];
    struct cfr_row rows[CFR_ROWS];
};

enum {
    ACCU_cfr_code_OFFSET = ACCU_dsr_code_OFFSET, ACCU_cfr_code_BYTES = CFR_CODE_BYTES,
    ACCU_cfr_live_OFFSET = ACCU_dsr_live_OFFSET, ACCU_cfr_live_BYTES = CFR_WORK_BYTES,
};
#define CFR_PACKET (*(struct cfr_packet *)ACCU_SCRATCH(probe_packet))
#define CFR_LIVE (*(volatile struct cfr_sample *)UncachedAddr(ACCU_SCRATCH(cfr_live)))
ACCU_SCRATCH_CHECK(cfr_code, CFR_CODE_BYTES, 32);
ACCU_SCRATCH_CHECK(cfr_live, CFR_WORK_BYTES, 8);
ACCU_SCRATCH_BEFORE(cfr_code, cfr_live);
ACCU_SCRATCH_BEFORE(cfr_live, grant_release_code);
_Static_assert(CFR_CODE == ACCU_SCRATCH_BASE + ACCU_cfr_code_OFFSET &&
               (CFR_ROW ^ (CFR_PRIMER & ~0x20000000u)) < 0x800 &&
               (CFR_CROSS ^ (CFR_PRIMER & ~0x20000000u)) < 0x800 &&
               (CFR_ROW & 0x1fff) + CFR_LINES * 16 <= 0x2000 &&
               (CFR_CROSS & 0x1fff) + CFR_LINES * 16 <= 0x2000 &&
               CFR_CROSS + CFR_LINES * 16 + 16 < ACCU_SCRATCH_BASE + ACCU_PROBE_PACKET_OFFSET,
               "CFR1 fixed code, distinct cache indices and same-row primer");
_Static_assert(offsetof(struct cfr_sample, pre) == CFR_PRE && offsetof(struct cfr_sample, post) == CFR_POST &&
               offsetof(struct cfr_sample, stamps) == CFR_OPEN && offsetof(struct cfr_sample, done) == CFR_DONE &&
               offsetof(struct cfr_sample, taps) == CFR_TAPS && sizeof(struct cfr_sample) <= CFR_SAVED &&
               sizeof(struct cfr_row) == 216 &&
               offsetof(struct cfr_packet, rows) == 164 && sizeof CFR_PACKET <= ACCU_probe_packet_BYTES,
               "CFR1 capture and live record layout");

extern const uint32_t cfr_image[], cfr_stream[], cfr_first_gap[], cfr_second_gap[];
extern const uint32_t cfr_observe_first[], cfr_observe_second[], cfr_observe_end[];

static bool cfr_observed(unsigned cell)
{
    return cell % CFR_BANK_CELLS >= CFR_PLAIN_CELLS;
}

static bool cfr_install(bool observed)
{
    if (!observed) {
        accu_install_code(ACCU_SCRATCH(cfr_code), cfr_image, CFR_CODE_BYTES);
        return true;
    }
    const size_t gap = cfr_second_gap - cfr_first_gap - 2;
    if (gap != (size_t)(cfr_observe_second - cfr_observe_first) ||
        gap != (size_t)(cfr_observe_end - cfr_observe_second))
        return false;
    uint32_t image[CFR_CODE_BYTES / 4];
    memcpy(image, cfr_image, sizeof image);
    memcpy(image + (cfr_first_gap - cfr_image), cfr_observe_first, gap * sizeof *image);
    memcpy(image + (cfr_second_gap - cfr_image), cfr_observe_second, gap * sizeof *image);
    accu_install_code(ACCU_SCRATCH(cfr_code), image, sizeof image);
    return true;
}

static uint32_t cfr_word(uint32_t address)
{
    return 0x71bd326au ^ ((address & 0x1fffffffu) * 0x23u);
}

static struct cfr_sample cfr_plan(unsigned cell, uint32_t origin)
{
    const unsigned bank = cell / CFR_BANK_CELLS;
    const unsigned i = cell % CFR_BANK_CELLS;
    unsigned step = 0, lines, warm, addr = CFR_CROSS, phase, lead;
    if (cfr_observed(cell) && i < CFR_PLAIN_CELLS + CFR_OBS_QUIET) {
        const unsigned obs = i - CFR_PLAIN_CELLS;
        lines = 8;
        phase = obs / 2;
        warm = obs & 1;
        lead = CFR_QUIET;
    } else if (cfr_observed(cell)) {
        step = i - CFR_PLAIN_CELLS - CFR_OBS_QUIET;
        phase = 2 + 3 * (step & 1);
        lead = CFR_FIRST + step * CFR_INCREMENT;
        lines = CFR_LINES;
        warm = 0;
    } else if (i < CFR_QUIET_CELLS) {
        const unsigned group = i / ARRAY_COUNT(cfr_quiet_cuts);
        lines = cfr_quiet_cuts[i % ARRAY_COUNT(cfr_quiet_cuts)];
        phase = group / 4;
        warm = group & 1;
        addr = group & 2 ? CFR_CROSS : CFR_ROW;
        lead = CFR_QUIET;
    } else {
        const unsigned active = i - CFR_QUIET_CELLS;
        if (active < CFR_COLD_CELLS) {
            step = active / ARRAY_COUNT(cfr_cold_cuts);
            lines = cfr_cold_cuts[active % ARRAY_COUNT(cfr_cold_cuts)];
            warm = 0;
        } else if (active < CFR_COLD_CELLS + CFR_WARM_CELLS) {
            const unsigned local = active - CFR_COLD_CELLS;
            step = local / ARRAY_COUNT(cfr_warm_cuts);
            lines = cfr_warm_cuts[local % ARRAY_COUNT(cfr_warm_cuts)];
            warm = 1;
        } else {
            const unsigned local = active - CFR_COLD_CELLS - CFR_WARM_CELLS;
            step = cfr_same_steps[local / (2 * ARRAY_COUNT(cfr_quiet_cuts))];
            lines = cfr_quiet_cuts[local / 2 % ARRAY_COUNT(cfr_quiet_cuts)];
            warm = local & 1;
            addr = CFR_ROW;
        }
        phase = 2 + 3 * (step & 1);
        lead = CFR_FIRST + step * CFR_INCREMENT;
    }
    return (struct cfr_sample){.data = addr, .end = addr + lines * 16, .lead = lead,
                               .warm = warm, .bank = bank, .phase = phase, .origin = origin};
}

static bool cfr_period_fit(const struct edge *const edges[6], const int slots[6],
                           unsigned count, int32_t period[2])
{
    for (unsigned i = 0; i < count; ++i)
        for (unsigned j = i + 1; j < count; ++j) {
            const int steps = slots[j] - slots[i];
            const int low = (int32_t)(edges[j]->count.lo - edges[i]->count.hi) * CFR_Q / steps;
            const int high = ((int32_t)(edges[j]->count.hi - edges[i]->count.lo) * CFR_Q + steps - 1) / steps;
            if (low > period[0])
                period[0] = low;
            if (high < period[1])
                period[1] = high;
        }
    return period[0] <= period[1];
}

static bool cfr_fit(struct cfr_row *r, uint32_t ri)
{
    const struct cfr_sample *const s = &r->s;
    const struct edge *const edges[] = {&s->pre[0], &s->pre[1], &s->pre[2],
                                       &s->post[0], &s->post[1], &s->post[2]};
    int slots[6] = {0};
    for (unsigned i = 0; i < ARRAY_COUNT(edges); ++i) {
        const struct edge *const e = edges[i];
        const uint32_t width = e->count.hi - e->count.lo;
        if (!rfh_ri(e->ri, ri) || !width || width > 128)
            return false;
        if (i) {
            const uint32_t gap = e->count.hi - edges[i - 1]->count.hi;
            const unsigned steps = (gap + CFR_PERIOD / 2) / CFR_PERIOD;
            if (!steps || steps > 15)
                return false;
            slots[i] = slots[i - 1] + steps;
        }
    }
    if (!!(s->pre[2].ri & BANK) != s->bank)
        return false;
    r->period[0] = (CFR_PERIOD - 16) * CFR_Q;
    r->period[1] = (CFR_PERIOD + 16) * CFR_Q;
    if (!cfr_period_fit(edges, slots, 5, r->period))
        return false;
    /* Withhold the last post-close transition from the retained fit. */
    int32_t held[] = {r->period[0], r->period[1]};
    if (!cfr_period_fit(edges, slots, 6, held))
        return false;
    int32_t lo = INT32_MIN, hi = INT32_MAX;
    for (unsigned i = 0; i < 5; ++i) {
        const int steps = slots[2] + 1 - slots[i];
        const int low = (int32_t)(edges[i]->count.lo - s->stamps[2]) * CFR_Q +
                        steps * r->period[steps < 0];
        const int high = (int32_t)(edges[i]->count.hi - s->stamps[2]) * CFR_Q +
                         steps * r->period[steps >= 0];
        if (low > lo)
            lo = low;
        if (high < hi)
            hi = high;
    }
    /* Rounding includes the full Count tick at both event boundaries.
       next[] is in CPU clocks relative to the final opening stamp. */
    const int half = s->stamps[1] - s->stamps[0] - 1;
    r->next[0] = lo / (CFR_Q / 2) - (lo < 0) - half;
    r->next[1] = hi / (CFR_Q / 2) + (hi > 0) + 2 - half;
    return lo <= hi;
}

static int32_t cfr_tap_clocks(const struct cfr_sample *s, unsigned tap)
{
    const unsigned opening_half = s->stamps[1] - s->stamps[0] - 1;
    const uint32_t elapsed = (s->taps[tap] - s->stamps[2]) & 0x7fffffffu;
    return 2 * (int64_t)elapsed + (s->taps[tap] >> 31) - opening_half;
}

static void cfr_visit(struct cfr_packet *p, struct cfr_row *r)
{
    CFR_LIVE = cfr_plan(r->cell, p->origin);
    ((void (*)(volatile struct cfr_sample *))CFR_CODE)(&CFR_LIVE);
    r->s = CFR_LIVE;
    const struct cfr_sample *const s = &r->s;
    if (!s->done) {
        r->flags |= BAD_PROGRESS;
        return;
    }
    const uint32_t *const t = s->stamps;
    const unsigned half = t[1] - t[0] - 1;
    if (!accu_count_phase_cycles(t, &r->clocks) || t[2] != s->goal ||
        2 * ((t[2] - p->origin) % 3) + half != s->phase ||
        s->prime_count - (s->goal - CFR_PRIME_LEAD) > 80)
        r->flags |= BAD_TRACE;
    if (!cfr_fit(r, p->initial_ri))
        r->flags |= BAD_TRACE;
    if (s->before_errors || s->after_errors)
        r->flags |= BAD_CONFIG;
    if (cfr_observed(r->cell)) {
        const unsigned lines = (s->end - s->data) / 16;
        int32_t prev = 0;
        for (unsigned i = 0; i < ARRAY_COUNT(cfr_tap_lines); ++i) {
            if (cfr_tap_lines[i] > lines) {
                if (s->taps[i])
                    r->flags |= BAD_TRACE;
            } else {
                const int32_t tap = cfr_tap_clocks(s, i);
                if (tap <= prev || tap >= (int32_t)r->clocks)
                    r->flags |= BAD_TRACE;
                prev = tap;
            }
        }
    }
    uint32_t sum = 0;
    for (uint32_t addr = s->data - 16; addr < s->end + 16; addr += 4) {
        const uint32_t value = cfr_word(addr);
        if (refresh_read(addr | 0x20000000u) != value)
            r->flags |= BAD_CONFIG;
        if (addr >= s->data && addr < s->end)
            sum += value;
    }
    if (sum != s->sum || s->last != cfr_word(s->end - 4) || s->prime_word != cfr_word(CFR_PRIMER))
        r->flags |= BAD_CONFIG;
}

static void cfr_score(struct accu_result *result, const struct cfr_packet *p)
{
    static const uint16_t quiet[2][3][4] = {
        {{123, 487, 609, 973}, {122, 486, 608, 972}, {122, 487, 608, 973}},
        {{123, 487, 616, 981}, {122, 486, 615, 980}, {122, 487, 616, 980}},
    };
    static const uint16_t quiet_taps[3][3] = {{36, 157, 279}, {35, 156, 278}, {35, 157, 278}};
    for (unsigned i = 0; i < p->complete; ++i) {
        const struct cfr_row *const r = &p->rows[i];
        const unsigned lines = (r->s.end - r->s.data) / 16;
        if (cfr_observed(r->cell) && r->s.lead == CFR_QUIET) {
            for (unsigned tap = 0; tap < 3; ++tap) {
                const int want = r->s.warm ? 2 + 88 * tap : quiet_taps[r->s.phase % 3][tap];
                accu_timing_check(result, cfr_tap_clocks(&r->s, tap), want, want);
            }
        }
        if (r->s.warm) {
            accu_timing_check(result, r->clocks, 88 * lines + 1, 88 * lines + 1);
            continue;
        }
        for (unsigned k = 0; k < ARRAY_COUNT(cfr_quiet_cuts); ++k) {
            if (lines != cfr_quiet_cuts[k])
                continue;
            const int expected = quiet[r->s.data == CFR_CROSS][r->s.phase % 3][k];
            /* The early closure must precede even the lower edge
               bound. The explicit quiet controls always satisfy it. */
            if (r->s.lead == CFR_QUIET)
                accu_timing_check(result, r->next[0] >= expected + 16, 1, 1);
            if (r->next[0] >= expected + 16)
                accu_timing_check(result, r->clocks, expected, expected);
        }
    }
}

static void cfr_restore(void)
{
    for (unsigned i = 1; i < VI_REGS; ++i)
        if (refresh_read(regs[i]) != CFR_PACKET.saved[i])
            refresh_write(regs[i], CFR_PACKET.saved[i]);
}

static void cfr_capture(struct accu_result *result)
{
    struct cfr_packet *const p = &CFR_PACKET;
    p->elapsed = refresh_count() - p->elapsed;
    p->final_ri = refresh_read(RI_REFRESH);
    p->busy_after = accu_refresh_devices_busy();
    rfh_vi(p->restored);
    if (memcmp(p->saved, p->restored, sizeof p->saved) ||
        !rfh_ri(p->initial_ri, p->final_ri) || p->busy_before != p->busy_after)
        p->flags |= BAD_RESTORE;
    if (p->flags && result->kind != ACCU_FAULT)
        accu_exact(result, p->flags, 0);
    accu_probe_capture(RFH_ID, p, offsetof(struct cfr_packet, rows) + p->complete * sizeof *p->rows);
}

static void cfr_run(struct accu_result *result, unsigned profile)
{
    struct accu_scope_selection selection;
    if (!accu_scope_read_selection(&selection) || selection.version != ACCU_SCOPE_CONFIG_VERSION ||
        selection.id != RFH_ID || selection.parameter != profile || sys_reset_type() != RESET_COLD) {
        accu_skip(result, ACCU_SKIP_BOOT_FIXTURE);
        return;
    }
    if (get_tv_type() != TV_NTSC || !is_memory_expanded()) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    struct cfr_packet *const p = &CFR_PACKET;
    memset(p, 0, offsetof(struct cfr_packet, rows));
    p->magic = CFR_MAGIC;
    p->version = 3;
    p->profile = profile;
    p->expected = CFR_ROWS;
    p->stride = sizeof *p->rows;
    p->elapsed = refresh_count();
    p->code = CFR_CODE;
    p->stream = CFR_CODE + 4 * (cfr_stream - cfr_image);
    const volatile uint32_t *const boot = UncachedAddr(accu_boot_entry_words);
    p->boot_stamp = boot[ACCU_BOOT_ENTRY_WORDS];
    p->boot_ri = boot[boot_word_ri_refresh];
    p->initial_ri = refresh_read(RI_REFRESH);
    p->busy_before = accu_refresh_devices_busy();
    rfh_vi(p->saved);
    accu_after_cleanup(cfr_capture);
    if (p->boot_stamp != ACCU_BOOT_ENTRY_STAMP || boot[boot_word_vi_v_sync] ||
        boot[boot_word_vi_h_sync] != RFH_HORIZONTAL || p->saved[CONTROL] || p->saved[V_TOTAL] ||
        p->saved[H_TOTAL] != RFH_HORIZONTAL || p->saved[LEAP] != boot[boot_word_vi_leap] ||
        p->busy_before || !(p->initial_ri & ENABLE) || !rfh_ri(p->initial_ri, p->boot_ri)) {
        p->flags = BAD_ENTRY;
        return;
    }
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    accu_on_cleanup(cfr_restore);
    refresh_write(regs[H_START], 0);
    refresh_write(regs[V_START], 0x03ff0000);
    refresh_write(regs[INTR], 1023);
    rfh_vi(p->before);
    if (!vsc_video(p->before, p->saved[LEAP]) || !accu_rdp_entry_phase(&p->origin)) {
        p->flags |= BAD_CONFIG;
        return;
    }
    const unsigned start = CFR_PRIMER & ~0x20000000u;
    const unsigned end = CFR_CROSS + CFR_LINES * 16 + 16;
    data_cache_hit_writeback_invalidate((void *)start, end - start);
    for (unsigned addr = start; addr < end; addr += 4)
        *(volatile uint32_t *)(addr | 0x20000000u) = cfr_word(addr);
    __asm__ volatile("sync" ::: "memory");
    bool installed = profile != CFR_REVERSE;
    for (unsigned i = 0; i < CFR_ROWS; ++i) {
        struct cfr_row *const r = &p->rows[p->complete];
        r->cell = profile == CFR_REVERSE ? CFR_ROWS - 1 - i : i;
        const bool observed = cfr_observed(r->cell);
        if (installed != observed) {
            if (!cfr_install(observed)) {
                p->flags |= BAD_CONFIG;
                break;
            }
            installed = observed;
        }
        ++p->complete;
        cfr_visit(p, r);
        p->flags |= r->flags;
    }
    if (accu_refresh_devices_busy())
        p->flags |= BAD_RESTORE;
    accu_exact(result, p->flags, 0);
    if (!p->flags)
        cfr_score(result, p);
}
