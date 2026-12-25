/* Two separate visits use the same dependent SI_STATUS instruction at
   the same CPU/RCP phase and opening. Only one visit reads SI before it. */
enum {
    WRH_MAGIC = 0x57524831, /* WRH1 */
    WRH_PREFIX_CLOCK = WRF_HISTORY_KIND,
    WRH_STATUS_CLOSE, WRH_CURSOR_CLOSE,
    WRH_STATUS_CLOCK, WRH_STATUS_SAMPLE, WRH_STATUS_SHAM_CLOCK, WRH_STATUS_SHAM,
    WRH_CURSOR_CLOCK, WRH_CURSOR_SAMPLE, WRH_CURSOR_SHAM_CLOCK, WRH_CURSOR_SHAM,
    WRH_SOLO_CLOCK, WRH_SOLO_CURSOR,
    WRH_FIRST = 4, WRH_PREFIX_SLOTS = 2,
    WRH_EDGE_FIRST = 31, WRH_EDGE_LAST = 37,
    WRH_CURSOR_FIRST = 30, WRH_CURSOR_LAST = 33,
    WRH_GROUP_ROWS = 3 + 8 * (WRH_EDGE_LAST - WRH_EDGE_FIRST + 1) +
                       2 * (WRH_CURSOR_LAST - WRH_CURSOR_FIRST + 1),
    WRH_MAX_ROWS = WRH_GROUP_ROWS * 12,
};
_Static_assert((unsigned)WRH_MAX_ROWS <= WRF_ROWS, "WRH1 packet capacity");

extern const uint32_t wrh_status_prefix[], wrh_cursor_prefix[], wrh_sham_prefix[];
extern const uint32_t wrh_delay_end[], wrh_record_slot[], wrh_record_prefix[];

static WRF_TEXT void wrh_branch(uint32_t *pc, const uint32_t *target)
{
    /* BEQ zero,zero with a displacement relative to the delay slot. */
    const uint32_t branch = UINT32_C(0x10000000) | (uint16_t)(target - (pc + 1));
    accu_install_code(pc, &branch, sizeof branch);
}

static WRF_TEXT volatile struct wrf_row *wrh_visit(volatile struct wrf_report *p,
        volatile struct si_scratch *work, unsigned group, unsigned kind, int tap, int slot,
        const uint32_t *prefix, const uint32_t *sample)
{
    uint32_t *const offer = (uint32_t *)WRF_CODE + (wrf_offer - wrf_image);
    uint32_t *const delay_end = (uint32_t *)WRF_CODE + (wrh_delay_end - wrf_image);
    const size_t size = 4 * (wrf_return_end - wrf_return_status);
    /* Reset the runway outside the worker. All paths then fill the same
       I-cache lines and retain GPRs through the final dependent use. */
    accu_install_code(offer + 1, wrf_offer + 1, 4 * WRH_EDGE_LAST + size);
    accu_install_code(offer + 1, wrf_return_sync, 4 * (wrf_return_sync_end - wrf_return_sync));
    if (prefix)
        accu_install_code(offer + WRH_FIRST, prefix, 4 * WRH_PREFIX_SLOTS);
    if (prefix == wrh_sham_prefix) {
        /* Two two-clock branches plus two clocks following WR64B's
           prefix cut leave tap - 8 register-only NOPs in the veneer.
           The real path issues the second read at this same PC. */
        wrh_branch(offer + WRH_FIRST, delay_end - (tap - 8));
        wrh_branch(delay_end, offer + slot);
    }
    accu_install_code(offer + slot, sample, size);

    volatile struct wrf_row *const r = &p->row[p->count++];
    r->offset = -WRF_QUIET_OFFSET;
    r->tap = tap;
    r->phase = group >> 1;
    r->bank = group & 1;
    r->kind = kind;
    r->flags = wrf_visit(r, work, p->ri, p->origin, NULL, 0, false);
    /* WRH1 reuses these input words after the worker returns. */
    r->trace.mark_address = slot;
    if (!r->flags)
        r->flags = wrf_grade(r);
    p->flags |= r->flags;
    return r;
}

static inline int wrh_time(volatile const struct wrf_row *r)
{
    return wrf_since(r->trace.sample, r->trace.offer) - 7;
}

static WRF_TEXT void wrh_check(volatile struct wrf_report *p, volatile struct wrf_row *r, unsigned flags)
{
    r->flags |= flags;
    p->flags |= flags;
}

static inline uint32_t wrh_first_value(volatile const struct wrf_report *p,
                                      volatile const struct wrf_row *r, bool cursor)
{
    return cursor ? p->source : 0x561 | (r->pre_status & SI_ERROR);
}

static WRF_TEXT void wrh_pair(volatile struct wrf_report *p, volatile struct si_scratch *work,
        unsigned group, unsigned phase, bool cursor, bool reverse, int tap, int earliest)
{
    const unsigned kind = cursor ? WRH_CURSOR_CLOCK : WRH_STATUS_CLOCK;
    const uint32_t *const prefix = cursor ? wrh_cursor_prefix : wrh_status_prefix;
    const int slot = WRH_FIRST + WRH_PREFIX_SLOTS + tap - earliest;
    volatile struct wrf_row *row[4];
    for (unsigned i = 0; i < 4; ++i) {
        const unsigned arm = reverse ? 3 - i : i;
        row[arm] = wrh_visit(p, work, group, kind + arm, tap, slot,
                            arm < 2 ? prefix : wrh_sham_prefix,
                            arm & 1 ? wrf_return_status : wrf_return_clock);
    }
    for (unsigned arm = 0; arm < 4; ++arm) {
        volatile struct wrf_row *const r = row[arm];
        if (wrf_return_phase(&r->trace, p->origin) != phase)
            wrh_check(p, r, WRF_OPEN_BAD);
        if (arm & 1) {
            const uint32_t first = r->trace.mark_value;
            const uint32_t expected_first = wrh_first_value(p, r, cursor);
            const uint32_t second = r->trace.value;
            const uint32_t state = second & ~SI_ERROR;
            /* At the qualified residues +33 still samples 671.
               The settled +36/+37 control is 681 at every phase. */
            const bool qualified_cut = phase % 3 != 1 || tap >= 36;
            const bool expected_state = qualified_cut ? state == (tap == 33 ? 0x671 : 0x681) :
                state == 0x561 || state == 0x661 || state == 0x671 || state == 0x681;
            if (first != (arm < 2 ? expected_first : 0) ||
                (second & SI_ERROR) != (r->pre_status & SI_ERROR) || !expected_state)
                wrh_check(p, r, WRF_STATE_BAD);
            const int clocks = wrh_time(r) - wrh_time(row[arm - 1]);
            if (clocks < 24 || clocks > 25)
                wrh_check(p, r, WRF_TIMING_BAD);
        } else if (wrh_time(r) != tap) {
            wrh_check(p, r, WRF_OPEN_BAD);
        }
    }
    if ((row[1]->trace.value ^ row[3]->trace.value) & ~SI_ERROR)
        wrh_check(p, row[1], WRF_STATE_BAD);
    if (wrh_time(row[1]) != wrh_time(row[3]))
        wrh_check(p, row[1], WRF_TIMING_BAD);
}

static WRF_TEXT void wrh_collect(volatile struct wrf_report *p, volatile struct si_scratch *work)
{
    const bool reverse = p->profile == WRF_HISTORY_REVERSE;
    const unsigned groups = p->profile == WRF_HISTORY_COMPACT ? 1 : 12;
    p->expected = 0;
    accu_install_code((uint32_t *)WRF_CODE + (wrh_record_slot - wrf_image),
                      wrh_record_prefix, sizeof(uint32_t));
    for (unsigned i = 0; i < groups; ++i) {
        const unsigned group = reverse ? groups - 1 - i : i;
        p->expected += 3;
        volatile struct wrf_row *const clock = wrh_visit(p, work, group, WRH_PREFIX_CLOCK, WRH_FIRST,
                                                         WRH_FIRST, NULL, wrf_return_clock);
        const unsigned phase = wrf_return_phase(&clock->trace, p->origin);
        if (wrh_time(clock) != WRH_FIRST)
            wrh_check(p, clock, WRF_OPEN_BAD);

        for (unsigned prefix = 0; prefix < 2; ++prefix) {
            const bool cursor = (prefix != 0) != reverse;
            const uint32_t *const image = cursor ? wrh_cursor_prefix : wrh_status_prefix;
            volatile struct wrf_row *const close = wrh_visit(p, work, group,
                cursor ? WRH_CURSOR_CLOSE : WRH_STATUS_CLOSE, WRH_FIRST,
                WRH_FIRST + WRH_PREFIX_SLOTS, image, wrf_return_clock);
            const int earliest = wrh_time(close);
            if (wrf_return_phase(&close->trace, p->origin) != phase ||
                earliest < WRH_EDGE_FIRST || earliest > WRH_EDGE_LAST) {
                wrh_check(p, close, WRF_OPEN_BAD);
                continue;
            }
            if (close->trace.mark_value != wrh_first_value(p, close, cursor))
                wrh_check(p, close, WRF_STATE_BAD);
            if (phase % 3 != 1 && earliest != (phase % 3 == 0 ? 33 : 34))
                wrh_check(p, close, WRF_TIMING_BAD);
            p->expected += 4 * (WRH_EDGE_LAST - earliest + 1);
            for (int tap = earliest; tap <= WRH_EDGE_LAST; ++tap) {
                const int age = reverse ? WRH_EDGE_LAST + earliest - tap : tap;
                wrh_pair(p, work, group, phase, cursor, reverse, age, earliest);
            }
        }

        p->expected += 2 * (WRH_CURSOR_LAST - WRH_CURSOR_FIRST + 1);
        for (int tap = WRH_CURSOR_FIRST; tap <= WRH_CURSOR_LAST; ++tap) {
            const int age = reverse ? WRH_CURSOR_LAST + WRH_CURSOR_FIRST - tap : tap;
            volatile struct wrf_row *const opening =
                wrh_visit(p, work, group, WRH_SOLO_CLOCK, age, age, NULL, wrf_return_clock);
            volatile struct wrf_row *const cursor =
                wrh_visit(p, work, group, WRH_SOLO_CURSOR, age, age, NULL, wrf_return_cursor);
            if (wrh_time(opening) != age || wrf_return_phase(&opening->trace, p->origin) != phase ||
                wrf_return_phase(&cursor->trace, p->origin) != phase)
                wrh_check(p, cursor, WRF_OPEN_BAD);
            const uint32_t addr = cursor->trace.value;
            const bool between_controls = age > WRH_CURSOR_FIRST && age < WRH_CURSOR_LAST;
            const int transition = phase == 3 ? 31 : 32;
            const unsigned advance = age >= transition ? 8 : 0;
            const bool expected = between_controls && phase != 3 && phase != 5 ?
                addr == p->source || addr == p->source + 8 : addr == p->source + advance;
            if (!expected)
                wrh_check(p, cursor, WRF_STATE_BAD);
        }
        if (p->flags)
            break;
    }
}
