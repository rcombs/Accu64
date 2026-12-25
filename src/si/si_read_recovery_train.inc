/* The first reply supplies the physical PIF reference. Every later
   opening uses a programmed gap from the last dependent reply,
   without an intervening bus transaction. */
#define SIR_TRAIN_TEXT __attribute__((noipa, section(".text.accu64.after_scopes.final.147.si_read_recovery_train")))
#define SIR_TRAIN_DATA __attribute__((section(".rodata.accu64.after_scopes.final.147.si_read_recovery_train")))

enum { SIR_TRAIN_MAGIC = 0x53495452, SIR_MIDDLE_MAGIC = 0x53494d31, SIR_FIXED_MAGIC = 0x5349464f,
       SIR_TRAIN_REPEAT = 12, SIR_TRAIN_LEAD = 8237,
       SIR_TRAIN_MAX_SPAN = 100000, SIR_FIXED_REPEAT = 48, SIR_FIXED_ARMS = 4 };
enum { SIR_HALF_MAGIC = 0x53494845, SIR_HALF_WIDTH = 9, SIR_HALF_ARMS = 3 * SIR_HALF_WIDTH,
       SIR_HALF_REPEAT = 8, SIR_HALF_ROWS = 2 * SIR_HALF_REPEAT * SIR_HALF_ARMS,
       SIR_HALF_PERIOD = 2 * SIR_PERIOD, SIR_HALF_MIN_READ = 1957 };
enum { SIR_MIXED_MAGIC = 0x53494d54, /* SIMT */
       SIR_MIXED_REPEAT = 32, SIR_MIXED_LEAD = 2 * SIR_TRAIN_LEAD, SIR_MIXED_BASE = 1018 };
static const uint16_t sir_half_start[] SIR_TRAIN_DATA = {1015, 16471, 16471 + 2 * SIR_PERIOD};
static const uint16_t sir_train_gaps[] SIR_TRAIN_DATA = {509, 510, 557, 558, 8237};
/* Periods to a prompt close on the same residue. The gap is shorter
   by the established opening-to-reply floor, rounded to that slot. */
static const uint8_t sir_mixed_periods[][2] SIR_TRAIN_DATA = {
    {31, 31}, {32, 32}, {33, 33}, {34, 34}, {35, 35}, {31, 32}, {32, 31},
};
/* The prompt middle closes 32 periods after the reference for both
   short gaps. The direct visits reproduce its target opening. */
static const uint16_t sir_middle_gaps[] SIR_TRAIN_DATA = {
    510, SIR_MIDDLE_OMIT_MIN, 557, SIR_FIXED_OFFSET + 557,
    64 * SIR_PERIOD + 510, 96 * SIR_PERIOD + 510,
};
enum { SIR_MIDDLE_ARMS = sizeof sir_middle_gaps / sizeof *sir_middle_gaps,
       SIR_MIDDLE_READS = 4,
       SIR_MIXED_ARMS = sizeof sir_mixed_periods / sizeof *sir_mixed_periods,
       SIR_TRAIN_ARMS = sizeof sir_train_gaps / sizeof *sir_train_gaps };

struct sir_train_bus { uint32_t status, mi, ri; };
struct sir_train_live {
    uint64_t time[SIR_TRAIN_READS];
    uint32_t value[SIR_TRAIN_READS];
    uint32_t epoch, end;
    struct sir_train_bus before, after;
};
struct sir_train_read { uint32_t issue[3], close[3], value; };
struct sir_train_row {
    /* SIMT stores the first and alternate continuation gaps in the
       low and high halves, respectively. Other packets use one gap. */
    uint32_t gap, lead, reverse, flags;
    struct accu_refresh_edge edge;
    uint32_t epoch, end;
    struct sir_train_bus before, after;
    struct sir_train_read read[SIR_TRAIN_READS];
};
struct sir_train_packet {
    uint32_t magic, version, flags, complete, expected, stride, automatic, elapsed;
    uint32_t code, pc, address, initial_status, initial_mi, final_status, final_mi;
    uint32_t before[WORDS], after[WORDS];
};
struct sir_half_header {
    struct sir_train_packet train;
    uint32_t phase_origin;
};

#define SIR_TRAIN_LIVE (*(struct sir_train_live *)ACCU_SCRATCH(cop1_zero_live))
#define SIR_TRAIN_PACKET (*(struct sir_train_packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof SIR_TRAIN_LIVE == SIR_TRAIN_BYTES && sizeof SIR_TRAIN_LIVE <= ACCU_cop1_zero_live_BYTES &&
               offsetof(struct sir_train_live, value) == SIR_TRAIN_VALUES &&
               offsetof(struct sir_train_live, epoch) == SIR_TRAIN_EPOCH &&
               offsetof(struct sir_train_live, end) == SIR_TRAIN_END &&
               offsetof(struct sir_train_live, before) == SIR_TRAIN_BEFORE &&
               offsetof(struct sir_train_live, after) == SIR_TRAIN_AFTER &&
               sizeof(struct sir_train_row) == 280 && sizeof(struct sir_train_packet) == 188 &&
               sizeof(struct sir_half_header) == 192 &&
               2 * SIR_TRAIN_REPEAT * SIR_TRAIN_ARMS <= SIR_HALF_ROWS &&
               2 * SIR_TRAIN_REPEAT * SIR_MIDDLE_ARMS <= SIR_HALF_ROWS &&
               2 * SIR_FIXED_REPEAT * SIR_FIXED_ARMS <= SIR_HALF_ROWS &&
               sizeof(struct sir_half_header) + SIR_HALF_ROWS * sizeof(struct sir_train_row) <=
                   ACCU_probe_packet_BYTES &&
               sizeof(struct sir_half_header) + 2 * SIR_MIXED_REPEAT * SIR_MIXED_ARMS *
                   sizeof(struct sir_train_row) <= ACCU_probe_packet_BYTES, "PIF train worker and packet layout");
extern const uint32_t sir_train_image[], sir_train_load[], sir_train_end[];
typedef void sir_train_runner(struct sir_train_live *, uint32_t, uint32_t, uint32_t);

static inline void sir_train_unpack(uint32_t taps[3], uint32_t first, uint32_t offsets)
{
    taps[0] = first;
    taps[1] = first + (offsets & 15);
    taps[2] = first + ((offsets >> 4) & 15);
}

static inline unsigned sir_train_gap(const struct sir_train_row *r, unsigned i)
{
    if (i == 1)
        return r->lead;
    return (i & 1) && (r->gap >> 16) ? r->gap >> 16 : r->gap & 0xffff;
}

static inline bool sir_train_cpu_gaps(const struct sir_train_packet *p)
{
    return p->magic == SIR_HALF_MAGIC || p->magic == SIR_MIXED_MAGIC;
}

static inline unsigned sir_fixed_age(unsigned gap)
{
    return gap < SIR_MIDDLE_OMIT_MIN ? SIR_FIXED_OFFSET + gap : gap;
}

static SIR_TRAIN_TEXT unsigned sir_train_check(struct sir_train_row *r, const struct sir_train_packet *p)
{
    const struct sir_train_live *const live = &SIR_TRAIN_LIVE;
    r->before = live->before;
    r->after = live->after;
    r->epoch = live->epoch;
    r->end = live->end;
    unsigned flags = 0;
    const uint32_t span = r->end - r->epoch;
    if (!span || span > SIR_TRAIN_MAX_SPAN)
        return SIL_TIMEBASE;
    if (!sil_idle(r->before.status, r->before.mi) || !sil_idle(r->after.status, r->after.mi) ||
        ((r->before.status ^ p->initial_status) & SI_ERROR) ||
        ((r->after.status ^ p->initial_status) & SI_ERROR) ||
        r->before.mi != p->initial_mi || r->after.mi != p->initial_mi)
        flags |= SIL_STATE;
    if ((r->before.ri & SIR_RI_ENABLE) != (p->automatic ? SIR_RI_ENABLE : 0) ||
        ((r->before.ri ^ r->after.ri) & ~(p->automatic ? SIR_RI_BANK : 0)) ||
        r->edge.upper - r->edge.lower > 128)
        flags |= SIR_BAD_REFRESH;

    const bool fixed = p->magic == SIR_FIXED_MAGIC;
    const bool matrix = p->magic == SIR_MIDDLE_MAGIC || fixed;
    const bool omit = matrix && r->gap >= SIR_MIDDLE_OMIT_MIN;
    const unsigned reads = matrix ? SIR_MIDDLE_READS : SIR_TRAIN_READS;
    unsigned previous = 0;
    for (unsigned i = 0; i < reads; ++i) {
        if (omit && i == 2)
            continue;
        struct sir_train_read *const s = &r->read[i];
        const uint64_t time = live->time[i];
        const uint32_t open = (time >> 36) & 0xfffff, close = (time >> 16) & 0xfffff;
        sir_train_unpack(s->issue, r->epoch + open, time);
        sir_train_unpack(s->close, r->epoch + close, time >> 8);
        s->value = live->value[i];
        if (time >> 56 || open >= close || close + 3 > span ||
            !sir_taps(s->issue) || !sir_taps(s->close) || close - open > 4096)
            flags |= SIL_TIMEBASE;
        if (s->value != p->before[WORDS - 1])
            flags |= SIL_VALUE;
        if (!i) {
            if (open + 3 < SIR_QUIET_COUNT || open + 3 > SIR_QUIET_COUNT + 12)
                flags |= SIL_TIMEBASE;
            continue;
        }
        const bool fixed_target = fixed && i == 3;
        const unsigned gap = fixed_target ? sir_fixed_age(r->gap) : sir_train_gap(r, i);
        const unsigned gap_clocks = sir_train_cpu_gaps(p) ? gap : 2 * gap;
        const unsigned anchor = fixed_target ? 1 : previous;
        if (sir_clocks(r->read[anchor].close, 0, s->issue, 2) != (int)gap_clocks)
            flags |= SIL_TIMEBASE;
        previous = i;
    }
    return flags;
}

/* Work in CPU clocks measured from the settled reply. Snap the load
   service floor to the lattice for an on-grid reference. A displaced
   reference keeps the unrounded latency floor. Charge 31 recovery
   periods from the middle's observed slot. Use the preceding grid
   point as a conservative recovery origin for a displaced middle. */
static inline int sir_fixed_floor(const struct sir_train_row *r, bool omit)
{
    const uint32_t *const initial = r->read[0].close;
    const int reference = sir_clocks(initial, 0, r->read[1].close, 0);
    const int issue = 2 * sir_fixed_age(r->gap);
    const int ready = issue + SIR_HALF_MIN_READ;
    int earliest = reference % SIR_HALF_PERIOD ? ready
        : (ready + SIR_HALF_PERIOD - 1) / SIR_HALF_PERIOD * SIR_HALF_PERIOD;
    if (!omit) {
        const int middle = sir_clocks(initial, 0, r->read[2].close, 0);
        const int recovery = middle / SIR_HALF_PERIOD * SIR_HALF_PERIOD + 2 * SIR_RECOVERY - reference;
        if (earliest < recovery)
            earliest = recovery;
    }
    return earliest;
}

static SIR_TRAIN_TEXT void sir_train_score(struct accu_result *result, const struct sir_train_packet *p,
                                          const struct sir_train_row *rows)
{
    const bool cpu_gaps = sir_train_cpu_gaps(p);
    const bool fixed = p->magic == SIR_FIXED_MAGIC;
    const bool matrix = p->magic == SIR_MIDDLE_MAGIC || fixed;
    const unsigned reads = matrix ? SIR_MIDDLE_READS : SIR_TRAIN_READS;
    for (unsigned j = 0; j < p->complete; ++j) {
        const struct sir_train_row *const r = &rows[j];
        const bool omit = matrix && r->gap >= SIR_MIDDLE_OMIT_MIN;
        const uint32_t *reference = r->read[0].close;
        int earliest = 0;
        for (unsigned i = 0; i < reads; ++i) {
            if (omit && i == 2)
                continue;
            const struct sir_train_read *const s = &r->read[i];
            if (cpu_gaps) {
                const int latency = sir_clocks(s->issue, 2, s->close, 0);
                accu_timing_check(result, latency < SIR_HALF_MIN_READ ? latency - SIR_HALF_MIN_READ : 0, 0, 0);
            }
            if (!i)
                continue;
            if (fixed && i == 3) {
                const int clocks = sir_clocks(r->read[1].close, 0, s->close, 0);
                const int margin = clocks - sir_fixed_floor(r, omit);
                accu_timing_check(result, margin < 0 ? margin : 0, 0, 0);
                continue;
            }
            const unsigned gap = sir_train_gap(r, i);
            if (cpu_gaps) {
                /* The reply cannot precede either recovery or the load's
                   CPU-clock floor. Round up to the PIF reply lattice. */
                const unsigned ready = gap + SIR_HALF_MIN_READ;
                const unsigned recovery = 2 * SIR_RECOVERY;
                const unsigned earliest_ready = ready > recovery ? ready : recovery;
                earliest += (earliest_ready + SIR_HALF_PERIOD - 1) / SIR_HALF_PERIOD * SIR_HALF_PERIOD;
            } else {
                earliest += sir_first_edge(gap);
            }
            const int clocks = sir_clocks(reference, 0, s->close, 0);
            const int margin = clocks - earliest;
            accu_timing_check(result, margin < 0 ? margin : 0, 0, 0);
            /* A shifted close can be followed by a short interval as
               the replies rejoin the original lattice. Carry the floor
               from the last on-grid close through that excursion. */
            if (clocks % SIR_HALF_PERIOD == 0) {
                reference = s->close;
                earliest = 0;
            }
        }
    }
}

static SIR_TRAIN_TEXT void sir_train_capture(struct accu_result *result)
{
    struct sir_train_packet *const p = &SIR_TRAIN_PACKET;
    if (result->kind == ACCU_FAULT)
        p->flags |= SIL_SETUP;
    p->elapsed = count_now() - p->elapsed;
    const size_t header = sir_train_cpu_gaps(p) ? sizeof(struct sir_half_header) : sizeof *p;
    accu_probe_capture(SI_COMPLETION_OWNER, p, header + p->complete * sizeof(struct sir_train_row));
}

static SIR_TRAIN_TEXT void si_read_recovery_train(struct accu_result *result, unsigned scope)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    const bool fixed = scope == SIR_FIXED_PAUSED || scope == SIR_FIXED_ENABLED;
    const bool matrix = scope == SIR_MIDDLE_PAUSED || scope == SIR_MIDDLE_ENABLED || fixed;
    const bool half_edge = scope == SIR_HALF_PAUSED || scope == SIR_HALF_ENABLED;
    const bool mixed = scope == SIR_MIXED_PAUSED || scope == SIR_MIXED_ENABLED;
    const bool cpu_gaps = half_edge || mixed;
    const bool automatic = scope == SIR_TRAIN_ENABLED || scope == SIR_HALF_ENABLED ||
                           scope == SIR_MIDDLE_ENABLED || scope == SIR_MIXED_ENABLED || scope == SIR_FIXED_ENABLED;
    const unsigned arms = mixed ? SIR_MIXED_ARMS : half_edge ? SIR_HALF_ARMS :
                          fixed ? SIR_FIXED_ARMS : matrix ? SIR_MIDDLE_ARMS : SIR_TRAIN_ARMS;
    const uint16_t *const gaps = matrix ? sir_middle_gaps : sir_train_gaps;
    const unsigned repeats = mixed ? SIR_MIXED_REPEAT : half_edge ? SIR_HALF_REPEAT : fixed ? SIR_FIXED_REPEAT : SIR_TRAIN_REPEAT;
    /* The gate takes CPU clocks. Keep gaps in each packet's original units. */
    const unsigned scale = cpu_gaps ? 1 : 2;
    struct sir_train_packet *const p = &SIR_TRAIN_PACKET;
    struct sir_half_header *const half = (void *)ACCU_SCRATCH(probe_packet);
    struct sir_train_row *const rows =
        (struct sir_train_row *)((uint8_t *)p + (cpu_gaps ? sizeof *half : sizeof *p));
    *p = (struct sir_train_packet){
        .magic = mixed ? SIR_MIXED_MAGIC : half_edge ? SIR_HALF_MAGIC : fixed ? SIR_FIXED_MAGIC
                       : matrix ? SIR_MIDDLE_MAGIC : SIR_TRAIN_MAGIC,
        .version = 1, .expected = 2 * repeats * arms, .stride = sizeof *rows,
        .automatic = automatic, .elapsed = count_now(), .code = SIL_RUNNER,
        .pc = SIL_RUNNER + 4 * (sir_train_load - sir_train_image), .address = SIL_FINAL,
    };
    accu_after_cleanup(sir_train_capture);
    accu_probe_save_video();
    accu_on_cleanup(accu_probe_restore_video);

    const size_t bytes = 4 * (sir_train_end - sir_train_image);
    if (cpu_gaps)
        half->phase_origin = 0;
    if (!sil_idle(si[SI_STATUS], *mi_irq) || bytes > SIR_CODE_BYTES ||
        !accu_probe_quiet_ntsc_video() ||
        (cpu_gaps && !accu_rdp_entry_phase(&half->phase_origin)) || !accu_refresh_begin(result)) {
        p->flags |= SIL_SETUP;
        goto finish;
    }
    p->initial_status = si[SI_STATUS];
    p->initial_mi = *mi_irq;
    if (!sil_idle(p->initial_status, p->initial_mi)) {
        p->flags |= SIL_SETUP;
        goto finish;
    }
    for (unsigned i = 0; i < WORDS; ++i)
        p->before[i] = pif_ram[i];
    accu_install_code(ACCU_SCRATCH(si_stream_code), sir_train_image, bytes);

    for (unsigned run = 0; run < 2 * repeats; ++run) {
        const bool reverse = run & 1;
        for (unsigned i = 0; i < arms; ++i) {
            const unsigned slot = reverse ? arms - 1 - i : i;
            unsigned gap, alternate = 0;
            if (mixed) {
                gap = SIR_MIXED_BASE + (sir_mixed_periods[slot][0] - 31) * SIR_HALF_PERIOD;
                alternate = SIR_MIXED_BASE + (sir_mixed_periods[slot][1] - 31) * SIR_HALF_PERIOD;
            } else {
                gap = half_edge ? sir_half_start[slot / SIR_HALF_WIDTH] + slot % SIR_HALF_WIDTH : gaps[slot];
            }
            const unsigned lead = mixed ? SIR_MIXED_LEAD : half_edge ? gap :
                                  SIR_TRAIN_LEAD + ((run / 2 + reverse) & 1) * SIR_PERIOD;
            struct sir_train_row *const r = &rows[p->complete++];
            *r = (struct sir_train_row){.gap = alternate << 16 | gap, .lead = lead, .reverse = reverse};
            if (!accu_refresh_rising_window(result, automatic, &r->edge)) {
                p->flags |= SIR_BAD_REFRESH;
                goto finish;
            }
            ((sir_train_runner *)ACCU_SCRATCH(si_stream_code))(&SIR_TRAIN_LIVE, scale * gap, scale * lead,
                                                              mixed ? alternate : fixed ? SIR_FIXED_MODE : matrix);
            if (!accu_refresh_resume(result)) {
                p->flags |= SIR_BAD_REFRESH;
                goto finish;
            }
            r->flags = sir_train_check(r, p);
            p->flags |= r->flags;
            if (r->flags & (SIL_SETUP | SIL_STATE | SIR_BAD_REFRESH))
                goto finish;
        }
    }

    for (unsigned i = 0; i < WORDS; ++i) {
        p->after[i] = pif_ram[i];
        if (p->before[i] != p->after[i])
            p->flags |= SIL_CHANGED;
    }
    p->final_status = si[SI_STATUS];
    p->final_mi = *mi_irq;
    if (!sil_idle(p->final_status, p->final_mi) ||
        ((p->final_status ^ p->initial_status) & SI_ERROR) || p->final_mi != p->initial_mi)
        p->flags |= SIL_STATE;
finish:
    accu_refresh_cleanup(result);
    if (p->complete != p->expected)
        p->flags |= SIL_SETUP;
    if (result->kind == ACCU_DIFFERENT)
        p->flags |= SIR_BAD_REFRESH;
    accu_exact(result, p->flags, 0);
    if (!p->flags) {
        sir_train_score(result, p, rows);
        if (accu_outside(result))
            p->flags |= SIL_TIMING;
    }
}

#undef SIR_TRAIN_TEXT
#undef SIR_TRAIN_DATA
