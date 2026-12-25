/* The first reply supplies the physical PIF reference. The next read
   has a settled lead-in, optionally extended by one whole PIF period.
   All six later gaps use the same programmed distance from the last
   dependent reply, without an intervening transaction. */
#define SIR_TRAIN_TEXT __attribute__((noipa, section(".text.accu64.after_scopes.final.147.si_read_recovery_train")))
#define SIR_TRAIN_DATA __attribute__((section(".rodata.accu64.after_scopes.final.147.si_read_recovery_train")))

enum { SIR_TRAIN_MAGIC = 0x53495452, SIR_TRAIN_REPEAT = 12, SIR_TRAIN_LEAD = 8237,
       SIR_TRAIN_MAX_SPAN = 100000 };
static const uint16_t sir_train_gaps[] SIR_TRAIN_DATA = {509, 510, 557, 558, 8237};
enum { SIR_TRAIN_ARMS = sizeof sir_train_gaps / sizeof *sir_train_gaps,
       SIR_TRAIN_ROWS = 2 * SIR_TRAIN_REPEAT * SIR_TRAIN_ARMS };

struct sir_train_bus { uint32_t status, mi, ri; };
struct sir_train_live {
    uint64_t time[SIR_TRAIN_READS];
    uint32_t value[SIR_TRAIN_READS];
    uint32_t epoch, end;
    struct sir_train_bus before, after;
};
struct sir_train_read { uint32_t issue[3], close[3], value; };
struct sir_train_row {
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
    struct sir_train_row row[SIR_TRAIN_ROWS];
};

#define SIR_TRAIN_LIVE (*(struct sir_train_live *)ACCU_SCRATCH(cop1_zero_live))
#define SIR_TRAIN_PACKET (*(struct sir_train_packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof SIR_TRAIN_LIVE == SIR_TRAIN_BYTES && sizeof SIR_TRAIN_LIVE <= ACCU_cop1_zero_live_BYTES &&
               offsetof(struct sir_train_live, value) == SIR_TRAIN_VALUES &&
               offsetof(struct sir_train_live, epoch) == SIR_TRAIN_EPOCH &&
               offsetof(struct sir_train_live, end) == SIR_TRAIN_END &&
               offsetof(struct sir_train_live, before) == SIR_TRAIN_BEFORE &&
               offsetof(struct sir_train_live, after) == SIR_TRAIN_AFTER &&
               sizeof(struct sir_train_row) == 280 && offsetof(struct sir_train_packet, row) == 188 &&
               sizeof SIR_TRAIN_PACKET <= ACCU_probe_packet_BYTES, "SITR worker and packet layout");
extern const uint32_t sir_train_image[], sir_train_load[], sir_train_end[];
typedef void sir_train_runner(struct sir_train_live *, uint32_t, uint32_t);

static inline void sir_train_unpack(uint32_t taps[3], uint32_t first, uint32_t offsets)
{
    taps[0] = first;
    taps[1] = first + (offsets & 15);
    taps[2] = first + ((offsets >> 4) & 15);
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

    for (unsigned i = 0; i < SIR_TRAIN_READS; ++i) {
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
        const unsigned gap = i == 1 ? r->lead : r->gap;
        if (sir_clocks(r->read[i - 1].close, 0, s->issue, 2) != 2 * (int)gap)
            flags |= SIL_TIMEBASE;
    }
    return flags;
}

static SIR_TRAIN_TEXT void sir_train_score(struct accu_result *result, const struct sir_train_packet *p)
{
    for (unsigned j = 0; j < p->complete; ++j) {
        const struct sir_train_row *const r = &p->row[j];
        const uint32_t *reference = r->read[0].close;
        int earliest = 0;
        for (unsigned i = 1; i < SIR_TRAIN_READS; ++i) {
            const struct sir_train_read *const s = &r->read[i];
            const unsigned gap = i == 1 ? r->lead : r->gap;
            earliest += sir_first_edge(gap);
            const int clocks = sir_clocks(reference, 0, s->close, 0);
            const int margin = clocks - earliest;
            accu_timing_check(result, margin < 0 ? margin : 0, 0, 0);
            /* A shifted close can be followed by a short interval as
               the replies rejoin the original lattice. Carry the floor
               from the last on-grid close through that excursion. */
            if (clocks % (2 * SIR_PERIOD) == 0) {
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
    accu_probe_capture(SI_COMPLETION_OWNER, p,
                       offsetof(struct sir_train_packet, row) + p->complete * sizeof p->row[0]);
}

static SIR_TRAIN_TEXT void si_read_recovery_train(struct accu_result *result, bool automatic)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    struct sir_train_packet *const p = &SIR_TRAIN_PACKET;
    *p = (struct sir_train_packet){
        .magic = SIR_TRAIN_MAGIC, .version = 1, .expected = SIR_TRAIN_ROWS, .stride = sizeof p->row[0],
        .automatic = automatic, .elapsed = count_now(), .code = SIL_RUNNER,
        .pc = SIL_RUNNER + 4 * (sir_train_load - sir_train_image), .address = SIL_FINAL,
    };
    accu_after_cleanup(sir_train_capture);
    accu_probe_save_video();
    accu_on_cleanup(accu_probe_restore_video);

    const size_t bytes = 4 * (sir_train_end - sir_train_image);
    if (!sil_idle(si[SI_STATUS], *mi_irq) || bytes > SIR_CODE_BYTES ||
        !accu_probe_quiet_ntsc_video() || !accu_refresh_begin(result)) {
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

    for (unsigned run = 0; run < 2 * SIR_TRAIN_REPEAT; ++run) {
        const bool reverse = run & 1;
        const unsigned lead = SIR_TRAIN_LEAD + ((run / 2 + reverse) & 1) * SIR_PERIOD;
        for (unsigned i = 0; i < SIR_TRAIN_ARMS; ++i) {
            const unsigned gap = sir_train_gaps[reverse ? SIR_TRAIN_ARMS - 1 - i : i];
            struct sir_train_row *const r = &p->row[p->complete++];
            *r = (struct sir_train_row){.gap = gap, .lead = lead, .reverse = reverse};
            if (!accu_refresh_rising_window(result, automatic, &r->edge)) {
                p->flags |= SIR_BAD_REFRESH;
                goto finish;
            }
            ((sir_train_runner *)ACCU_SCRATCH(si_stream_code))(&SIR_TRAIN_LIVE, gap, lead);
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
        sir_train_score(result, p);
        if (accu_outside(result))
            p->flags |= SIL_TIMING;
    }
}

#undef SIR_TRAIN_TEXT
#undef SIR_TRAIN_DATA
