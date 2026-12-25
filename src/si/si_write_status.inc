/* Follow the raw write-side state and the sticky error through distinct
   direct-PIF and WR64B transactions. #559's SOW1 remains the timing control. */
#define SWS_HELPER __attribute__((section(".text.accu64.after_scopes.final.16.si_write_status")))

enum {
    SWS_SHAM, SWS_WRITE, SWS_SINGLE, SWS_SPACED, SWS_PAIR,
    SWS_PHASES = 6,
    SWS_SETUP = 1, SWS_DATA = 2, SWS_DEVICE = 4, SWS_ERROR = 8,
    SWS_APERTURE = 16, SWS_STATE = 32,
    SWS_OPEN_AGE = 4 * SIR_PERIOD_COUNT,
    SWS_REFRESH_SETTLE = 256,
};
static const uint16_t sws_gaps[] __attribute__((section(".rodata.accu64.after_scopes.final.16.si_write_status"))) =
    {0, 8, 24, 48, 96, 192, 512, 832, 880, 904, 928, 952, 976, 1024, 1120};
enum { SWS_GAPS = sizeof sws_gaps / sizeof *sws_gaps, SWS_ROWS = 4 * SWS_PHASES + SWS_GAPS + 3 };

struct sws_direct {
    uint32_t first[3], early, second[3], late, mi;
};
struct sws_train {
    uint32_t reference, offer[2], stamp[SWS_SAMPLES + 1], status[SWS_SAMPLES];
    uint32_t ready, guard_open;
};
struct sws_finish {
    struct owner_sample pending, ack;
};
struct sws_row {
    uint32_t mode, gate, failed, wrong;
    struct owner_sample before;
    struct sws_direct direct;
    struct sws_finish first, second;
    uint32_t direct_words[2];
    struct sws_train wr;
    struct sws_finish end;
    struct owner_sample quiet;
    uint32_t dram;
    struct wrf_edge prior_bank, bank;
};
struct sws_packet {
    uint32_t magic, version, profile, complete, flags, code, stride, kick;
    struct owner_sample initial, write_error, dwell;
    struct sws_finish read;
    uint32_t read_wrong;
    struct sws_row rows[SWS_ROWS];
};
extern const uint32_t sws_image[];
typedef void sws_wr_worker(struct sws_train *, unsigned, bool, uint32_t);
typedef void sws_direct_worker(struct sws_direct *, uintptr_t, unsigned);

ACCU_SCRATCH_CHECK(si_stream_code, SWS_CODE_BYTES, 32);
_Static_assert(sizeof(struct sws_direct) == SWS_DIRECT_BYTES &&
               offsetof(struct sws_direct, second) == SWS_DIRECT_SECOND &&
               offsetof(struct sws_direct, mi) == SWS_DIRECT_MI &&
               sizeof(struct sws_train) == SWS_TRAIN_BYTES &&
               offsetof(struct sws_train, stamp) == SWS_STAMPS &&
               offsetof(struct sws_train, status) == SWS_STATUS &&
               offsetof(struct sws_train, ready) == SWS_READY &&
               offsetof(struct sws_train, guard_open) == SWS_GUARD_OPEN &&
               sizeof(struct sws_packet) <= ACCU_probe_packet_BYTES, "SWS1 worker and packet layout");

static inline uint32_t sws_target(const struct sws_row *r)
{
    return r->bank.next.hi + WRF_PERIOD + SWS_REFRESH_SETTLE;
}

static SWS_HELPER bool sws_finish(struct sws_finish *finish)
{
    if (!wait_completion())
        return false;
    finish->pending = owner_sample(0);
    acknowledge();
    finish->ack = owner_sample(0);
    return !(finish->pending.status & SI_BUSY) && (finish->pending.status & SI_INTERRUPT) &&
           (finish->pending.mi & MI_SI) && !(finish->ack.status & (SI_BUSY | SI_INTERRUPT)) &&
           !(finish->ack.mi & MI_SI);
}

static SWS_HELPER void sws_dwell(void)
{
    const uint32_t start = count_now();
    while (count_now() - start < QUIET_COUNT) {}
}

static SWS_HELPER bool sws_seed(void)
{
    volatile struct si_scratch *const work = uncached_scratch();
    for (unsigned i = 0; i < WORDS; ++i)
        work->packet[i] = packet_word(i);
    work->packet[1] = SI_POSTED_GUARD;
    return upload_packet();
}

static SWS_HELPER void sws_direct_case(struct sws_row *r)
{
    volatile uint32_t *const word1 = (void *)((uintptr_t)pif_ram + 4);
    ((sws_direct_worker *)(SWS_CODE + SWS_DIRECT_ENTRY))
        (&r->direct, r->mode == SWS_PAIR ? (uintptr_t)word1 : 0, r->gate);
    if (!sws_finish(&r->first)) {
        r->failed |= SWS_DEVICE;
        return;
    }
    if (r->mode == SWS_SPACED) {
        /* This visit separates completions, including the first ACK.
           Bracket the second store itself with no polling in its path. */
        r->direct.second[0] = count_now();
        *word1 = ~(uint32_t)SI_POSTED_GUARD;
        r->direct.second[1] = count_now();
        if (!sws_finish(&r->second)) {
            r->failed |= SWS_DEVICE;
            return;
        }
    }
    sws_dwell();
    if ((*mi_irq & MI_SI) || (si[SI_STATUS] & (SI_BUSY | SI_INTERRUPT))) {
        r->failed |= SWS_DEVICE;
        return;
    }
    for (unsigned i = 0; i < WORDS; ++i) {
        const uint32_t value = pif_ram[i];
        if (i < 2)
            r->direct_words[i] = value;
        const uint32_t expected = i ? packet_word(i) : SI_POSTED_TAG;
        const bool matches = i == 1 ? value == SI_POSTED_GUARD || value == ~(uint32_t)SI_POSTED_GUARD :
                                     value == expected;
        if (!matches)
            r->wrong |= 1u << i;
    }
}

static SWS_HELPER void sws_case(struct sws_packet *p, unsigned mode, unsigned gate)
{
    struct sws_row *const r = &p->rows[p->complete++];
    r->mode = mode;
    r->gate = gate;
    if (!sws_seed()) {
        p->flags |= r->failed = SWS_SETUP;
        return;
    }
    r->before = owner_sample(0);
    if (mode >= SWS_SINGLE)
        sws_direct_case(r);
    if (r->failed) {
        p->flags |= r->failed;
        return;
    }

    volatile struct si_scratch *const work = uncached_scratch();
    si[SI_DRAM] = physical(work->saved);
    fence();
    volatile const uint32_t *const ri = (void *)WRF_RI;
    const uint32_t refresh = *ri;
    if (!(refresh & WRF_ENABLE)) {
        p->flags |= r->failed = SWS_SETUP;
        return;
    }
    wrf_prime_observer(refresh);
    if (!wrf_edge(&r->prior_bank, -1, refresh) ||
        !wrf_edge(&r->bank, !(r->prior_bank.next.value & WRF_BANK), refresh)) {
        p->flags |= r->failed = SWS_SETUP;
        return;
    }
    /* Warm before the projected next opportunity, then gate the PIF
       reference beyond it in the worker. The completion loop uses no RI. */
    ((sws_wr_worker *)SWS_CODE)(&r->wr, mode >= SWS_SINGLE ? SWS_OPEN_AGE : gate,
                              mode != SWS_SHAM, sws_target(r));
    if (mode != SWS_SHAM && !sws_finish(&r->end))
        r->failed |= SWS_DEVICE;
    r->dram = si[SI_DRAM];
    sws_dwell();
    r->quiet = owner_sample(0);
    if ((r->quiet.status & (SI_BUSY | SI_INTERRUPT)) || (r->quiet.mi & MI_SI))
        r->failed |= SWS_DEVICE;
    if (!r->failed) {
        for (unsigned i = 0; i < WORDS; ++i) {
            const uint32_t expected = mode == SWS_SHAM ? work->packet[i] : work->saved[i];
            if (pif_ram[i] != expected)
                r->wrong |= 1u << i;
        }
        if (r->wrong)
            r->failed |= SWS_DATA;
    }
    p->flags |= r->failed;
}

static SWS_HELPER void sws_sweep(struct sws_packet *p, bool reverse)
{
    for (unsigned i = 0; i < 2 * SWS_PHASES && !p->flags; ++i) {
        const unsigned cell = reverse ? 2 * SWS_PHASES - 1 - i : i;
        sws_case(p, cell % 2, SWS_OPEN_AGE + 8 * (cell / 2));
    }
}

static SWS_HELPER void sws_read_control(struct sws_packet *p)
{
    volatile struct si_scratch *const work = uncached_scratch();
    if (!sws_seed()) {
        p->flags |= SWS_SETUP;
        return;
    }
    for (unsigned i = 0; i < WORDS; ++i)
        work->right[i] = ~work->packet[i];
    start_dma(SI_READ, physical(work->right), true);
    if (!sws_finish(&p->read)) {
        p->flags |= SWS_DEVICE;
        return;
    }
    for (unsigned i = 0; i < WORDS; ++i)
        if (work->right[i] != work->packet[i])
            p->read_wrong |= 1u << i;
    if (p->read_wrong)
        p->flags |= SWS_DATA;
}

static SWS_HELPER void sws_grade_train(struct sws_row *r, uint32_t error)
{
    /* Count ages bracket each load against the separate WR64B store
       bracket. The quiet train has seven distinct opening windows.
       Allow the Count half and CPU/RCP phase at the endpoints. */
    static const struct {
        uint8_t open_min, open_max, close_min, close_max;
        uint16_t status;
    } cuts[SWS_SAMPLES] __attribute__((section(".rodata.accu64.after_scopes.final.16.si_write_status"))) = {
        { 0,  1, 17, 18, 0x561},
        {15, 17, 29, 31, 0x671},
        {28, 30, 41, 44, 0x681},
        {40, 43, 54, 57, 0x681},
        {53, 56, 67, 70, 0x691},
        {66, 68, 79, 83, 0x691},
        {79, 82, 92, 96, 0x691},
    };
    const struct sws_train *const w = &r->wr;
    const unsigned delay = r->mode >= SWS_SINGLE ? SWS_OPEN_AGE : r->gate;
    const uint32_t period = r->bank.next.hi - r->prior_bank.next.hi;
    /* A refresh opportunity can pass without an observed BANK toggle.
       The latest edge still anchors the next opportunity. Check the two
       brackets against the cadence with the missed opportunities counted. */
    const unsigned lines = (period + WRF_PERIOD / 2) / WRF_PERIOD;
    const int32_t drift = (int32_t)(period - lines * WRF_PERIOD);
    const uint32_t target = sws_target(r);
    if (w->offer[0] - w->reference - delay > 8 || w->offer[1] - w->offer[0] > 8 ||
        w->stamp[0] - w->offer[1] > 8 ||
        !lines || lines > 5 || drift < -96 || drift > 96 ||
        target - w->ready > WRF_PERIOD || w->guard_open - target > 12 ||
        w->stamp[SWS_SAMPLES] - (r->bank.old.lo + WRF_PERIOD) > WRF_PERIOD - SWS_REFRESH_SETTLE)
        r->failed |= SWS_APERTURE;

    for (unsigned i = 0; i < SWS_SAMPLES; ++i) {
        const unsigned width = w->stamp[i + 1] - w->stamp[i];
        if (!width || width > 32)
            r->failed |= SWS_APERTURE;
        const uint32_t status = w->status[i];
        if ((status & SI_ERROR) != error)
            r->failed |= SWS_ERROR;
        if (r->mode == SWS_SHAM) {
            if (status & (SI_INTERRUPT | 0x7f0 | SI_BUSY))
                r->failed |= SWS_STATE;
            continue;
        }
        const uint32_t open = w->stamp[i] - w->offer[1];
        const uint32_t close = w->stamp[i + 1] - w->offer[0];
        if (open < cuts[i].open_min || open > cuts[i].open_max ||
            close < cuts[i].close_min || close > cuts[i].close_max)
            r->failed |= SWS_APERTURE;
        else if ((status & ~SI_ERROR) != cuts[i].status)
            r->failed |= SWS_STATE;
    }
}

static SWS_HELPER void sws_grade(struct sws_packet *p, bool fresh)
{
    uint32_t sticky = p->initial.status & SI_ERROR;
    if (fresh && sticky)
        p->flags |= SWS_SETUP;
    for (unsigned i = 0; i < p->complete; ++i) {
        struct sws_row *const r = &p->rows[i];
        if ((r->before.status & SI_ERROR) != sticky)
            r->failed |= SWS_ERROR;
        if (r->mode >= SWS_SINGLE) {
            const bool accepted = r->direct_words[1] != SI_POSTED_GUARD;
            if ((r->mode == SWS_SPACED && !accepted) ||
                (r->mode == SWS_SINGLE && accepted) ||
                (r->mode == SWS_PAIR && r->gate <= 512 && accepted))
                r->failed |= SWS_DATA;
            if ((r->direct.early & SI_ERROR) != sticky || (r->direct.early & SI_BUSY) != SI_BUSY)
                r->failed |= SWS_ERROR;
            if (r->mode == SWS_PAIR && !accepted)
                sticky |= SI_ERROR;
            if ((r->direct.late & SI_ERROR) != sticky ||
                (r->first.pending.status & SI_ERROR) != sticky ||
                (r->first.ack.status & SI_ERROR) != sticky ||
                (r->mode == SWS_SPACED &&
                 ((r->second.pending.status & SI_ERROR) != sticky || (r->second.ack.status & SI_ERROR) != sticky)))
                r->failed |= SWS_ERROR;
        }
        sws_grade_train(r, sticky);
        if ((r->quiet.status & SI_ERROR) != sticky ||
            (r->mode != SWS_SHAM &&
             ((r->end.pending.status & SI_ERROR) != sticky || (r->end.ack.status & SI_ERROR) != sticky)))
            r->failed |= SWS_ERROR;
        p->flags |= r->failed;
    }
    if ((p->write_error.status & (SI_ERROR | SI_INTERRUPT | SI_BUSY)) != SI_ERROR ||
        (p->dwell.status & (SI_ERROR | SI_INTERRUPT | SI_BUSY)) != SI_ERROR ||
        ((p->write_error.mi | p->dwell.mi) & MI_SI) ||
        (p->read.pending.status & SI_ERROR) != SI_ERROR || (p->read.ack.status & SI_ERROR) != SI_ERROR)
        p->flags |= SWS_ERROR;
}

SWS_HELPER __attribute__((noinline))
static void si_write_status(struct accu_result *result, unsigned profile)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    if (!claim_si(result))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    accu_probe_save_video();
    accu_on_cleanup(release_si_and_restore_video);
    if (!accu_probe_quiet_ntsc_video()) {
        accu_exact(result, SWS_SETUP, 0);
        return;
    }
    accu_install_code(ACCU_SCRATCH(si_stream_code), sws_image, SWS_CODE_BYTES);
    struct sws_packet *const p = (void *)ACCU_SCRATCH(probe_packet);
    memset(p, 0, sizeof *p);
    p->magic = 0x53575331; /* SWS1 */
    p->version = 3;
    p->profile = profile;
    p->code = SWS_CODE;
    p->stride = sizeof p->rows[0];
    p->initial = owner_sample(0);

    const bool reverse = profile == SWS_REVERSE;
    sws_sweep(p, reverse);
    if (!p->flags)
        sws_case(p, SWS_SINGLE, 0);
    if (!p->flags)
        sws_case(p, SWS_SPACED, 0);
    if (!p->flags) {
        p->kick = p->complete;
        sws_case(p, SWS_PAIR, sws_gaps[reverse]);
        si[SI_STATUS] = SI_ERROR;
        fence();
        p->write_error = owner_sample(0);
        sws_dwell();
        p->dwell = owner_sample(0);
    }
    for (unsigned i = 0; i < SWS_GAPS && !p->flags; ++i) {
        const unsigned j = reverse ? SWS_GAPS - 1 - i : i;
        sws_case(p, SWS_PAIR, sws_gaps[j]);
    }
    sws_sweep(p, !reverse);
    if (!p->flags)
        sws_read_control(p);
    if (!p->flags) {
        struct accu_scope_selection selection;
        const bool fresh = accu_scope_read_selection(&selection) && selection.id == SI_COMPLETION_OWNER &&
                           selection.parameter == profile && sys_reset_type() == RESET_COLD;
        sws_grade(p, fresh);
    }
    accu_probe_capture(SI_COMPLETION_OWNER, p, offsetof(struct sws_packet, rows) + p->complete * sizeof p->rows[0]);
    accu_exact(result, p->flags, 0);
}

#undef SWS_HELPER
