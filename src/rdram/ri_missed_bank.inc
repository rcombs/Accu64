#include "ri_bank_status_layout.h"
#include "scope_mailbox.h"

enum {
    RMB_ID = 4004, RMB_MAGIC = 0x524d4231, /* RMB1 */
    RMB_REFRESH = 0, RMB_SELECT, RMB_STATUS, RMB_VI, RMB_MI, RMB_SHAM, RMB_ARMS,
    RMB_FORWARD = 0, RMB_RECIPROCAL, RMB_RAM_FIRST, RMB_RAM_LAST = RMB_RAM_FIRST + 3,
    RMB_OBSERVER = RMB_RAM_LAST + 1, RMB_NEXT = RMB_OBSERVER + 1,
    RMB_EARLY = -480, RMB_LATE = 160, RMB_FIRST = -28, RMB_LAST = 20, RMB_STEP = 4,
    RMB_OFFSETS = 3 + (RMB_LAST - RMB_FIRST) / RMB_STEP,
    RMB_ROWS = RMB_OFFSETS * 2 * ROS_PHASES * RMB_ARMS,
    RMB_BAD_RELATION = 1 << 5,
    RMB_NORMAL_REFRESH = 0x7e3634,
    RMB_BANK_FIRST = 8, RMB_BANK_LAST = 15, RMB_BANK_ARMS = 5,
    RMB_BANK_GUARD = 0x216cd947,
};
static const uintptr_t rmb_placements[] = {RMB_RAM_PORT, 0xa04a6200u, 0xa05a6200u, 0xa06a6200u};
static const int16_t rmb_bank_offsets[] = {
    RMB_EARLY, -32, -26, -22, -19, -16, -13, -10, -7, -4, -1, 2, 5, 10, 20, RMB_LATE,
};
static const int16_t rmb_marker_offsets[] = {
    RMB_EARLY, -20, -16, -12, -10, -8, -6, -4, -2, 0, 2, 4, 6, 8, 10, RMB_LATE,
};
enum { RMB_BANK_ROWS = ARRAY_COUNT(rmb_bank_offsets) * 2 * ROS_PHASES * RMB_BANK_ARMS };
struct rmb_device { uint32_t type, id, select, maker; };
struct rmb_map_edge {
    uint32_t start, before_ri, store, before_status, end, after_ri, after_status;
};
struct rmb_placement {
    uint32_t target, other, bit, ri[2], water[2], prime, guard;
    struct read clean, dirty, cleared, opened;
    struct rmb_device original, expansion;
    struct rmb_map_edge direction[2];
};
struct rmb_release_evidence {
    uint32_t marker_train, marker_holdout, train[2][3], holdout[2][3];
    int32_t rate[2], endpoints[2][3][2];
};
struct rmb_visit {
    struct demand_visit demand;
    uint32_t period, entry, ram_stamp[3], ram_word, ram_clocks;
};
struct rmb_packet {
    uint32_t magic, version, profile, count, complete, flags, elapsed, stride;
    uint32_t origin, code, slot, ram_slot, ri, ri_after, select, status, mi;
    uint32_t control, horizontal, vertical, leap, h_start, v_start;
    uint32_t saved[6], restored[6], runway, short_poll;
    struct rmb_visit rows[RMB_ROWS];
    struct rmb_placement placement;
    struct rmb_release_evidence release;
};
struct rmb_cell {
    unsigned arm, bank, phase;
    int offset;
    bool marker;
};

extern const uint32_t rmb_sampler[], rmb_end[], rmb_register_lw[], rmb_register_sham[];
extern const uint32_t rmb_ram_lw[], rmb_ram_sham[], rmb_poll_pad[], rmb_short_poll[];
extern const uint32_t rmb_next_gate[], rmb_next_store[], rmb_begin_next[];
extern const uint32_t rmb_ram_address[];

#define RMB_PACKET ((struct rmb_packet *)PACKET)

_Static_assert(RMB_CODE_BYTES <= ACCU_grant_release_code_BYTES &&
               offsetof(struct rmb_visit, period) == RMB_PERIOD &&
               offsetof(struct rmb_visit, entry) == RMB_MEM_ENTRY &&
               offsetof(struct rmb_visit, ram_stamp) == RMB_MEM_STAMP &&
               offsetof(struct rmb_visit, ram_word) == RMB_MEM_VALUE &&
               sizeof(struct rmb_visit) == 236 && offsetof(struct rmb_packet, rows) == 148 &&
               (unsigned)RMB_BANK_ROWS < (unsigned)RMB_ROWS && sizeof(struct rmb_placement) == 172 &&
               sizeof(struct rmb_release_evidence) == 112 &&
               sizeof(struct rmb_packet) <= ACCU_probe_packet_BYTES,
               "RMB1 fixed code and packet ABI");

static struct rmb_cell rmb_plan(unsigned i, bool reverse)
{
    const unsigned cell = reverse ? RMB_ROWS - 1 - i : i;
    const unsigned slot = cell / (RMB_ARMS * ROS_PHASES * 2);
    return (struct rmb_cell){
        .arm = cell % RMB_ARMS,
        .phase = (cell / RMB_ARMS) % ROS_PHASES,
        .bank = (cell / (RMB_ARMS * ROS_PHASES)) % 2,
        .offset = slot == 0 ? RMB_EARLY : slot == RMB_OFFSETS - 1 ? RMB_LATE :
                  RMB_FIRST + ((int)slot - 1) * RMB_STEP,
    };
}

static bool rmb_bank_profile(unsigned profile)
{
    return profile >= RMB_BANK_FIRST && profile <= RMB_BANK_LAST;
}

static struct rmb_cell rmb_coordinates(unsigned i, unsigned profile)
{
    if (!rmb_bank_profile(profile))
        return rmb_plan(i, profile == RMB_RECIPROCAL);
    static const unsigned arms[] = {RMB_REFRESH, RMB_VI, RMB_MI, RMB_SHAM, RMB_VI};
    const unsigned cell = profile & 1 ? RMB_BANK_ROWS - 1 - i : i;
    const unsigned arm = cell % RMB_BANK_ARMS;
    const unsigned section = cell / RMB_BANK_ARMS;
    const unsigned slot = section / (2 * ROS_PHASES);
    const bool marker = arm == RMB_BANK_ARMS - 1;
    return (struct rmb_cell){
        .arm = arms[arm], .bank = section / ROS_PHASES % 2, .phase = section % ROS_PHASES,
        .offset = marker ? rmb_marker_offsets[slot] : rmb_bank_offsets[slot], .marker = marker,
    };
}

static void rmb_video(volatile uint32_t out[6])
{
    out[0] = rbh_vi[0];
    for (unsigned i = 0; i < 5; ++i)
        out[i + 1] = rbh_vi[6 + i];
}

static void rmb_restore(void)
{
    accu_probe_restore_video();
    volatile struct rmb_packet *const p = UncachedAddr(RMB_PACKET);
    rmb_video(p->restored);
}

static bool rmb_reads_ram(unsigned profile)
{
    return (profile >= RMB_RAM_FIRST && profile <= RMB_RAM_LAST) || rmb_bank_profile(profile);
}

static unsigned rmb_register_base(unsigned phase)
{
    return 25 + (phase % 3 == 1);
}

static unsigned rmb_ram_base(unsigned phase)
{
    return 34 + (phase % 3 != 2);
}

static unsigned rmb_grade(volatile struct rmb_packet *p, volatile struct rmb_visit *v,
                          const struct rmb_cell *cell)
{
    const volatile struct demand_trace *const s = &v->demand.trace;
    if (!s->stage)
        return BAD_TRACE;
    unsigned flags = 0;
    const uint32_t tag = ((RBH_DATA & 0x1ffff000u) >> 4) | 0xc0;
    if ((s->tag_before & 0x0fffffc0u) != tag || s->tag_after != s->tag_before)
        flags |= BAD_TAG;

    const struct read confirm = s->confirm[0];
    const unsigned next = p->profile == RMB_NEXT;
    if (s->prime.value != RCD_PRIME_WORD || (s->pre[0].value & BANK) != s->bank ||
        !demand_edge(&v->demand, p->ri, v->period, next) ||
        (s->post[0].value ^ s->confirm[next].value) != BANK ||
        s->prime.lo - (s->edge - ROS_PRIME_LEAD) > 12 || s->prime.hi - s->prime.lo > 32 ||
        s->stamp[0] - s->prime.hi < 250 || s->stamp[0] - s->prime.hi > 720 ||
        !ri_metadata(confirm.value, p->ri) || confirm.lo - (s->edge + RCS_CONFIRM_AGE) > 16 ||
        confirm.hi == confirm.lo || confirm.hi - confirm.lo > 32)
        flags |= BAD_TRACE;
    if (next) {
        const struct read later = s->confirm[1];
        if (!ri_metadata(later.value, p->ri) ||
            later.lo - (s->edge + RCS_CONFIRM_AGE + v->period) > 16 ||
            later.hi == later.lo || later.hi - later.lo > 32)
            flags |= BAD_TRACE;
    }

    const uint32_t expected[] = {p->ri, p->select, 0, p->control, p->mi, RCD_PRIME_WORD};
    if (cell->arm == RMB_REFRESH) {
        if (!ri_metadata(s->value, p->ri) ||
            (cell->offset == RMB_EARLY && ((s->value ^ s->pre[3].value) & BANK)))
            flags |= BAD_VALUE;
    } else if (cell->arm != RMB_STATUS && s->value != expected[cell->arm]) {
        flags |= BAD_VALUE;
    }
    if (v->ram_word != (rmb_reads_ram(p->profile) && !cell->marker ? RCD_PRIME_WORD : 0))
        flags |= BAD_VALUE;

    uint32_t clocks;
    const uint32_t half = s->stamp[1] - s->stamp[0] - 1;
    const uint32_t phase = (2 * ((s->stamp[0] - p->origin) % 3) + half + ROS_ISSUE) % ROS_PHASES;
    const int32_t issue = 2 * (int32_t)(s->stamp[0] - s->edge) + (int32_t)half + ROS_ISSUE;
    const uint32_t ram_half = v->ram_stamp[1] - v->ram_stamp[0] - 1;
    const uint32_t close_half = s->stamp[4] - s->stamp[3] - 1;
    const uint32_t ram_elapsed = v->ram_stamp[0] - s->stamp[5];
    const int32_t ram_cost = 2 * (int32_t)ram_elapsed + (int32_t)ram_half - (int32_t)close_half -
                             RMB_GAP_FROM_CLOSE - (int32_t)p->runway;
    if (!accu_count_phase_cycles(s->stamp, &clocks) || clocks > 192 ||
        phase != cell->phase || (unsigned)(issue - cell->offset) > 5 ||
        ram_half > 1 || v->ram_stamp[2] - v->ram_stamp[0] != 3 ||
        ram_elapsed > 150 || ram_cost <= 0) {
        flags |= BAD_PHASE;
    } else {
        v->demand.clocks = clocks;
        v->ram_clocks = ram_cost;
        const bool retained = !((confirm.value ^ s->pre[3].value) & BANK);
        const bool plus_three = clocks == rmb_register_base(phase) + 3;
        const bool read_old = !((s->value ^ s->pre[3].value) & BANK);
        if ((retained && (cell->arm > RMB_STATUS || !plus_three)) ||
            (cell->arm == RMB_REFRESH && plus_three && read_old != retained))
            flags |= RMB_BAD_RELATION;

        /* A matching VI +3 return at the shortest spacing still has
           RAM blocked. The long runway moves the request beyond it. */
        const unsigned ram_phase = (phase + clocks + 8 + p->runway) % ROS_PHASES;
        if (p->profile == RMB_RAM_FIRST && cell->arm == RMB_VI && plus_three &&
            (unsigned)ram_cost <= rmb_ram_base(ram_phase))
            flags |= RMB_BAD_RELATION;
    }
    return flags;
}

#include "ri_missed_bank_release.inc"

static void rmb_capture(struct accu_result *result)
{
    volatile struct rmb_packet *const p = UncachedAddr(RMB_PACKET);
    p->elapsed = TICKS_READ() - p->elapsed;
    for (unsigned i = 0; i < ARRAY_COUNT(p->saved); ++i)
        if (p->saved[i] != p->restored[i])
            p->flags |= BAD_SETUP;

    if (result->kind != ACCU_FAULT) {
        if (!p->flags && rmb_bank_profile(p->profile) && !rmb_score_release(p))
            p->flags |= RMB_BAD_RELATION;
        accu_exact(result, p->flags, 0);
        for (unsigned i = 0; !p->flags && i < p->complete; ++i) {
            const struct rmb_cell cell = rmb_coordinates(i, p->profile);
            const volatile struct rmb_visit *const v = &p->rows[i];
            const bool quiet = cell.offset == RMB_EARLY || cell.offset == RMB_LATE;
            const bool retained = !((v->demand.trace.confirm[0].value ^ v->demand.trace.pre[3].value) & BANK);
            const bool after_blackout = p->profile == RMB_RAM_LAST && cell.arm == RMB_VI &&
                                       v->demand.clocks == rmb_register_base(cell.phase) + 3;
            if (!rmb_reads_ram(p->profile) || cell.marker) {
                accu_timing_check(result, v->ram_clocks, 2, 2);
            } else if (quiet || retained || after_blackout) {
                const unsigned phase = (cell.phase + v->demand.clocks + 8 + p->runway) % ROS_PHASES;
                const unsigned ram = rmb_ram_base(phase);
                accu_timing_check(result, v->ram_clocks, ram, ram);
            }
            unsigned clocks;
            if (cell.arm == RMB_SHAM)
                clocks = 3;
            else if (cell.arm == RMB_MI)
                clocks = 15 - (cell.phase % 3 == 2);
            else if (quiet)
                clocks = rmb_register_base(cell.phase);
            else
                continue;
            accu_timing_check(result, v->demand.clocks, clocks, clocks);
        }
    }

    size_t bytes = offsetof(struct rmb_packet, rows) + p->complete * sizeof(struct rmb_visit);
    if (rmb_bank_profile(p->profile)) {
        memcpy((uint8_t *)p + bytes, (const void *)&p->placement, sizeof p->placement);
        bytes += sizeof p->placement;
        memcpy((uint8_t *)p + bytes, (const void *)&p->release, sizeof p->release);
        bytes += sizeof p->release;
    }
    accu_probe_capture(RMB_ID, (const void *)p, bytes);
}

#include "ri_missed_bank_placement.inc"

/* All four RAM profiles reuse the same physical target and RAM PCs.
   The uncached witness is on the priming word, so both operations use
   the same RDRAM placement and payload. Register-only profiles patch
   one LW to a sham at the RAM PC. Two register-only controls use a
   shorter BANK polling loop, once in each ordering. */
static void rmb_test(struct accu_result *result)
{
    static const unsigned pads[] = {0, 12, 32, RMB_PAD_MAX};
    static const uintptr_t ports[] = {
        RI_REFRESH, RI_SELECT, RBS_PORT, 0xa4400000u, ROS_MI_VERSION, RBH_DATA,
    };
    const unsigned profile = accu_test_argument();
    struct accu_scope_selection selection;
    if (!accu_scope_read_selection(&selection) || selection.version != ACCU_SCOPE_CONFIG_VERSION ||
        selection.id != RMB_ID || selection.parameter != profile || profile > RMB_BANK_LAST ||
        sys_reset_type() != RESET_COLD) {
        accu_skip(result, ACCU_SKIP_BOOT_FIXTURE);
        return;
    }
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }

    const uint32_t start = TICKS_READ();
    const bool read_ram = rmb_reads_ram(profile);
    const bool placement = rmb_bank_profile(profile);
    const bool reverse = profile == RMB_RECIPROCAL;
    const bool short_poll = reverse || profile == RMB_OBSERVER;
    accu_probe_clear_buffers(RMB_PACKET, sizeof *RMB_PACKET);
    volatile struct rmb_packet *const p = UncachedAddr(RMB_PACKET);
    p->magic = RMB_MAGIC;
    p->version = placement ? 4 : 1;
    p->profile = profile;
    p->count = placement ? RMB_BANK_ROWS : RMB_ROWS;
    p->stride = sizeof(struct rmb_visit);
    p->elapsed = start;
    p->short_poll = short_poll;
    p->runway = read_ram && !placement ? pads[profile - RMB_RAM_FIRST] : 0;
    p->code = (uintptr_t)CODE;
    p->slot = p->code + 4 * (rmb_register_lw - rmb_sampler);
    p->ram_slot = p->code + 4 * (rmb_ram_lw - rmb_sampler);
    p->ri = refresh_read(RI_REFRESH);
    p->select = refresh_read(RI_SELECT);
    p->status = refresh_read(RBS_PORT);
    p->mi = refresh_read(ROS_MI_VERSION);

    accu_probe_save_video();
    rmb_video(p->saved);
    accu_on_cleanup(rmb_restore);
    accu_after_cleanup(rmb_capture);
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    uint32_t origin;
    if (!ri_metadata(p->ri, RMB_NORMAL_REFRESH) || accu_refresh_devices_busy() ||
        !accu_probe_quiet_ntsc_video() || !accu_rdp_entry_phase(&origin) ||
        !ros_park_and_stop(3093) || (rmb_end - rmb_sampler) * 4 > RMB_CODE_BYTES) {
        p->flags = BAD_SETUP;
        return;
    }
    p->origin = origin;
    p->control = rbh_vi[0];
    p->horizontal = rbh_vi[7];
    p->vertical = rbh_vi[6];
    p->leap = rbh_vi[8];
    p->h_start = rbh_vi[9];
    p->v_start = rbh_vi[10];
    if (p->control || p->horizontal != 3093 || p->vertical != 525 ||
        p->leap != 0x0c150c15 || p->h_start || p->v_start != RBH_EMPTY) {
        p->flags = BAD_SETUP;
        return;
    }

    const uintptr_t target = placement ? rmb_placements[(profile - RMB_BANK_FIRST) / 2] : RMB_RAM_PORT;
    if (placement && target != RMB_RAM_PORT &&
        (!accu_expansion_workspace(target & 0x1fffffffu, 16) ||
         !accu_expansion_workspace((target ^ 0x800u) & 0x1fffffffu, 16))) {
        p->flags = BAD_SETUP;
        return;
    }
    data_cache_hit_writeback_invalidate((void *)(RBH_DATA & ~15u), 16);
    data_cache_hit_writeback_invalidate(CachedAddr((void *)target), 16);
    refresh_write(RBH_DATA | 0x20000000, DATA_WORD);
    refresh_write(target, RCD_PRIME_WORD);
    accu_install_code(CODE, rmb_sampler, 4 * (rmb_end - rmb_sampler));
    if (placement && !rmb_prepare_placement(p, target)) {
        p->flags = BAD_SETUP;
        return;
    }
    if (short_poll)
        accu_install_code((void *)(uintptr_t)(p->code + 4 * (rmb_poll_pad - rmb_sampler)),
                          rmb_short_poll, 4);
    if (!read_ram)
        accu_install_code((void *)(uintptr_t)p->ram_slot, rmb_ram_sham, 4);
    if (profile == RMB_NEXT) {
        accu_install_code((void *)(uintptr_t)(p->code + 4 * (rmb_next_gate - rmb_sampler)),
                          rmb_begin_next, 4);
        accu_install_code((void *)(uintptr_t)(p->code + 4 * (rmb_next_store - rmb_sampler)),
                          rmb_begin_next, 4);
    }

    bool previous_sham = false, previous_marker = false;
    for (unsigned i = 0; i < p->count; ++i) {
        const struct rmb_cell cell = rmb_coordinates(i, profile);
        const bool sham = cell.arm == RMB_SHAM;
        if (sham != previous_sham)
            accu_install_code((void *)(uintptr_t)p->slot, sham ? rmb_register_sham : rmb_register_lw, 4);
        previous_sham = sham;
        if (cell.marker != previous_marker)
            accu_install_code((void *)(uintptr_t)p->ram_slot, cell.marker ? rmb_ram_sham : rmb_ram_lw, 4);
        previous_marker = cell.marker;

        volatile struct rmb_visit *const v = &p->rows[p->complete++];
        prepare_demand(&v->demand.trace, origin, RCD_HIT, cell.bank, cell.offset, cell.phase, target);
        v->demand.trace.port = ports[cell.arm];
        v->period = RCS_PERIOD;
        v->entry = p->ram_slot - 4 * p->runway;
        ((void (*)(volatile struct demand_trace *, void *))CODE)(&v->demand.trace, CODE);
        v->demand.errors = rmb_grade(p, v, &cell);
        p->flags |= v->demand.errors;
        if (!v->demand.trace.stage)
            break;
    }
    p->ri_after = refresh_read(RI_REFRESH);
    if (placement && (refresh_read(target) != RCD_PRIME_WORD || refresh_read(target + 4) != RMB_BANK_GUARD))
        p->flags |= BAD_VALUE;
    if (p->complete != p->count || !ri_metadata(p->ri, p->ri_after) ||
        p->select != refresh_read(RI_SELECT) || accu_refresh_devices_busy())
        p->flags |= BAD_SETUP;
}

static const struct accu_parameter_range rmb_ranges[] = {
    {RMB_FORWARD, RMB_RECIPROCAL, 1, "Register only, reciprocal BANK observer cadence"},
    {RMB_RAM_FIRST, RMB_RAM_LAST, 1, "Uncached RAM successor, increasing issue separation"},
    {RMB_OBSERVER, RMB_OBSERVER, 1, "Register only, short BANK observer cadence in forward order"},
    {RMB_NEXT, RMB_NEXT, 1, "Register only, independent confirmations across two opportunities"},
    {RMB_BANK_FIRST, RMB_BANK_LAST, 1, "Successor bank placement, forward and reverse pairs"},
};
static const struct accu_parameters rmb_parameters = {
    .ranges = rmb_ranges, .range_count = ARRAY_COUNT(rmb_ranges),
};
const struct accu_test_meta accu_meta_4004 = {.parameters = &rmb_parameters};
ACCU_TEST_TABLE(accu_ri_missed_bank_tests) = {
    ACCU_ON_DEMAND(RMB_ID, "ri.missed-bank-ram-effect (CPU clocks)", rmb_test,
                   .expansion = true, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI,
                   .meta = &accu_meta_4004),
    {0},
};
