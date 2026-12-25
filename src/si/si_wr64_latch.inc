/* Match the exact SWS1 second load against isolated observations at the
   same measured opening. Three no-store reads identify the local SI
   return phase independently of the time from the PIF guard to WR64B. */
#define WRL_TEXT __attribute__((noipa, section(".text.accu64.after_scopes.final.301.si_wr64_latch")))
#define WRL_DATA __attribute__((section(".rodata.accu64.after_scopes.final.301.si_wr64_latch")))

enum {
    WRL_MAGIC = 0x57524c31, /* WRL1 */
    WRL_PREFIX_CLOCK = WRH_SOLO_CURSOR + 1, WRL_PREFIX_SAMPLE,
    WRL_FIRST = 29, WRL_LAST = 40, WRL_SETTLED = WRF_SETTLED_GAP + 1,
    WRL_AGES = 9, WRL_RECENT = 2, WRL_GUARD_PHASES = 6,
    WRL_GROUP_ROWS = 2 + 6 + 2 * (WRL_LAST - WRL_FIRST + 2),
    WRL_GROUPS = 2 * WRL_AGES + (WRL_GUARD_PHASES - 1) * WRL_RECENT,
    WRL_MAX_ROWS = WRL_GROUPS * WRL_GROUP_ROWS,
    WRL_PCH8_FIRST = 33, WRL_PCH8_PERIOD = 6, WRL_PCH8_RESIDUE = 4,
};
_Static_assert((unsigned)WRL_MAX_ROWS <= WRF_ROWS, "WRL1 packet capacity");

extern const uint32_t wrl_prefix[], wrl_prefix_end[], wrl_record_prefix[], wrl_record_end[];

/* The archived SWS1 +192 Count groups constrain the SW to two neighboring
   CPU ages. Use two consecutive triplets of settled ages so each shift
   has a same-CPU/RCP-phase comparison three clocks later. The final arm
   uses the first settled age plus one 48-Count serial period. */
static const uint16_t wrl_ages[WRL_AGES] WRL_DATA = {
    393, 394, 16800, 16801, 16802, 16803, 16804, 16805, 16896,
};

static inline unsigned wrl_rows(unsigned profile)
{
    return profile == WRF_LATCH_COMPACT ? WRL_AGES * WRL_GROUP_ROWS : WRL_MAX_ROWS;
}

static WRL_TEXT volatile struct wrf_row *wrl_visit(volatile struct wrf_report *p,
        volatile struct si_scratch *work, struct wrf_patch *previous,
        unsigned bank, unsigned guard, int age, unsigned kind, int opening)
{
    volatile struct wrf_row *const r = &p->row[p->count++];
    r->offset = -WRF_QUIET_OFFSET;
    r->tap = opening - 1;
    r->phase = guard;
    r->bank = bank;
    r->kind = kind;
    const int shift = age - 2 * WRF_SERIAL_AGE - (int)(guard & 1) * SIR_PERIOD_COUNT;
    r->flags = wrf_visit(r, work, p->ri, p->origin, previous, shift, false);
    if (!r->flags && age >= 2 * WRF_SERIAL_AGE)
        r->flags = wrf_grade(r);
    p->flags |= r->flags;
    return r;
}

static WRL_TEXT void wrl_check_pair(volatile struct wrf_report *p,
        volatile struct wrf_row *clock, volatile struct wrf_row *load, unsigned phase,
        int opening, unsigned quiet, uint32_t expected)
{
    if (clock->flags || load->flags)
        return;
    if (wrh_time(clock) != opening || wrf_return_phase(&clock->trace, p->origin) != phase ||
        wrf_return_phase(&load->trace, p->origin) != phase)
        wrh_check(p, load, WRF_OPEN_BAD);
    const int latency = wrh_time(load) - opening;
    if (latency != 24 + (opening % 3 == quiet))
        wrh_check(p, load, WRF_TIMING_BAD);
    if (load->trace.value != (expected | (load->pre_status & SI_ERROR)))
        wrh_check(p, load, WRF_STATE_BAD);
}

static inline uint32_t wrl_status(int opening, unsigned quiet, int pch8)
{
    if (opening == WRL_SETTLED)
        return 0x691;
    /* PCH 6 and 7 follow the local SI reply phase. PCH 8 uses the
       PIF-to-offer age as well, including where the quiet phase repeats. */
    if (opening < (quiet == 2 ? 31 : 30))
        return 0x561;
    if (opening < (quiet == 1 ? 31 : 32))
        return 0x661;
    return opening < pch8 ? 0x671 : 0x681;
}

static WRL_TEXT void wrl_check_prefix(volatile struct wrf_report *p,
                                    volatile struct wrf_row *row, int opening)
{
    const volatile struct wrf_trace *const t = &row->trace;
    const uint32_t base = t->offer[0];
    const unsigned half = wrf_half(t->offer);
    /* The pre-offer triplet starts at -7, then the prefix taps Count
       at +2, +3 and one clock before the second opening. */
    if (t->goal != base + (half + 9) / 2 ||
        t->goal_half != base + (half + 10) / 2 ||
        t->mark_address != base + (half + opening + 6) / 2)
        wrh_check(p, row, WRF_OPEN_BAD);
    if (t->mark_value != (0x561 | (row->pre_status & SI_ERROR)))
        wrh_check(p, row, WRF_STATE_BAD);
}

static WRL_TEXT void wrl_group(volatile struct wrf_report *p, volatile struct si_scratch *work,
                             unsigned bank, unsigned guard, int age, bool reverse)
{
    struct wrf_patch previous = {0};
    uint32_t *const offer = (uint32_t *)WRF_CODE + (wrf_offer - wrf_image);
    uint32_t *const record = (uint32_t *)WRF_CODE + (wrh_record_slot - wrf_image);
    const size_t prefix_bytes = 4 * (wrl_prefix_end - wrl_prefix);
    const size_t record_bytes = 4 * (wrl_record_end - wrl_record_prefix);
    const size_t sample_bytes = 4 * (wrf_return_end - wrf_return_status);
    uint32_t *const sample = offer + 1 + prefix_bytes / sizeof(*offer);
    /* Both arms execute the same prefix through the Count between the
       reads. The only difference is the second slot's clock or load. */
    accu_install_code(offer + 1, wrl_prefix, prefix_bytes);
    accu_install_code(record, wrl_record_prefix, record_bytes);
    accu_install_code(sample, wrf_return_clock, sample_bytes);
    volatile struct wrf_row *const prefix_clock =
        wrl_visit(p, work, &previous, bank, guard, age, WRL_PREFIX_CLOCK, 0);
    const int opening = wrh_time(prefix_clock);
    accu_install_code(sample, wrf_return_status, sample_bytes);
    volatile struct wrf_row *const prefix_load =
        wrl_visit(p, work, &previous, bank, guard, age, WRL_PREFIX_SAMPLE, opening);
    accu_install_code(record, wrh_record_slot, record_bytes);
    previous = (struct wrf_patch){offer + 1, prefix_bytes + sample_bytes};
    const unsigned phase = wrf_return_phase(&prefix_clock->trace, p->origin);

    volatile struct wrf_row *const sham = &p->row[p->count];
    for (int gap = WRL_FIRST; gap < WRL_FIRST + 3; ++gap) {
        wrl_visit(p, work, &previous, bank, guard, age, WRF_RETURN_SHAM_CLOCK, gap);
        wrl_visit(p, work, &previous, bank, guard, age, WRF_RETURN_SHAM, gap);
    }
    const unsigned quiet = wrf_quiet_phase(sham, 6);
    if (quiet == WRF_UNQUALIFIED)
        wrh_check(p, prefix_clock, WRF_TIMING_BAD);
    for (int i = 0; i < 3; ++i)
        wrl_check_pair(p, &sham[2 * i], &sham[2 * i + 1], phase, WRL_FIRST + i, quiet, 0);
    const int residue = (age + WRL_PCH8_FIRST) % WRL_PCH8_PERIOD;
    const int pch8 = WRL_PCH8_FIRST +
        (WRL_PCH8_RESIDUE + WRL_PCH8_PERIOD - residue) % WRL_PCH8_PERIOD;
    if (opening != (quiet == 1 ? 34 : 35))
        wrh_check(p, prefix_clock, WRF_OPEN_BAD);
    if (opening >= WRL_FIRST && opening <= WRL_LAST) {
        wrl_check_prefix(p, prefix_clock, opening);
        wrl_check_prefix(p, prefix_load, opening);
        wrl_check_pair(p, prefix_clock, prefix_load, phase, opening, quiet,
                       wrl_status(opening, quiet, pch8));
    }

    for (int i = WRL_FIRST; i <= WRL_LAST + 1; ++i) {
        const int gap = i > WRL_LAST ? WRL_SETTLED : reverse ? WRL_FIRST + WRL_LAST - i : i;
        volatile struct wrf_row *const clock =
            wrl_visit(p, work, &previous, bank, guard, age, WRF_RETURN_CLOCK, gap);
        volatile struct wrf_row *const load =
            wrl_visit(p, work, &previous, bank, guard, age, WRF_RETURN_STATUS, gap);
        wrl_check_pair(p, clock, load, phase, gap, quiet, wrl_status(gap, quiet, pch8));
        if (gap == opening) {
            if ((load->trace.value ^ prefix_load->trace.value) & ~SI_ERROR)
                wrh_check(p, prefix_load, WRF_STATE_BAD);
            if (wrh_time(load) != wrh_time(prefix_load))
                wrh_check(p, prefix_load, WRF_TIMING_BAD);
        }
    }
    accu_install_code(previous.start, wrf_image + (previous.start - (uint32_t *)WRF_CODE),
                      previous.bytes);
}

static WRL_TEXT void wrl_collect(volatile struct wrf_report *p, volatile struct si_scratch *work)
{
    const bool reverse = p->profile == WRF_LATCH_REVERSE;
    const unsigned banks = p->profile == WRF_LATCH_COMPACT ? 1 : 2;
    const unsigned base_groups = banks * WRL_AGES;
    const unsigned groups = wrl_rows(p->profile) / WRL_GROUP_ROWS;
    for (unsigned i = 0; i < groups; ++i) {
        const unsigned group = reverse ? groups - 1 - i : i;
        if (group < base_groups) {
            wrl_group(p, work, group % banks, 0, wrl_ages[group / banks], reverse);
        } else {
            const unsigned extra = group - base_groups;
            wrl_group(p, work, reverse, 1 + extra / WRL_RECENT, wrl_ages[extra % WRL_RECENT], reverse);
        }
    }
}

#undef WRL_TEXT
#undef WRL_DATA
