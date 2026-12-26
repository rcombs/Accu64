#define SRT_CODE __attribute__((noinline, section(".text.accu64.after_scopes.final.210.si_sp_transition")))
#define SRT_CONST __attribute__((section(".rodata.accu64.after_scopes.final.210.si_sp_transition")))

enum { SRT_ALU, SRT_LIKELY, SRT_STATUS_READ, SRT_MODES };
enum { SRT_SHAM, SRT_ANDI, SRT_OR, SRT_LOADS };
enum {
    SRT_MAGIC = 0x53525431, /* SRT1 */
    SRT_PHASES = 6, SRT_BANKS = 2, SRT_VARIANTS = SRT_MODES * (SRT_LOADS + 1),
    SRT_ROWS = SRT_PHASES * SRT_BANKS * SRT_VARIANTS,
    SRT_BAD_SETUP = 1, SRT_BAD_PHASE = 2, SRT_BAD_DATA = 4, SRT_BAD_DEVICE = 8,
    SRT_BAD_CACHE = 16, SRT_BAD_APERTURE = 32, SRT_BAD_PAIR = 64,
    SRT_PERIOD = 96, SRT_BANK = 0x10000, SRT_MARK = 31, SRT_TIMER = 0x8000,
    SRT_COUNT_CELLS = SRT_PHASES * SRT_BANKS * 2 * 2,
    SRT_COUNT_ROWS = 2 * SRT_COUNT_CELLS, SRT_WRITE_SLOT = 3,
    SRT_SNAPSHOTS = 6,
    SCW_MAGIC = 0x53435731, /* SCW1 */
    SCW_GAPS = 7, SCW_EARLY_READ = 1, SCW_LOCAL_BRANCH = 2,
    SCW_VARIANTS = 2 * SCW_GAPS + 2,
    SCW_PAIRS = SCW_VARIANTS * SRT_PHASES * SRT_BANKS,
    SCW_ROWS = 2 * SCW_PAIRS,
    SNC_MAGIC = 0x534e4331, /* SNC1 */
    SNC_LOAD = 0, SNC_STRAIGHT, SNC_NO_STORE, SNC_FALL, SNC_CHAIN, SNC_EARLY_TAP, SNC_MODES,
    SNC_PAIRS = SNC_MODES * SRT_PHASES * SRT_BANKS,
    SNC_ROWS = 2 * SNC_PAIRS,
    SPP_MAGIC = 0x53505031, /* SPP1 */
    SPP_NOP = 0, SPP_ALU, SPP_COUNT, SPP_COUNT_EARLY, SPP_PREDECESSORS,
    SPP_COPY = 0, SPP_PIF, SPP_STATUS, SPP_ACCESSES,
    SPP_GAPS = 2, SPP_ARMS = SPP_PREDECESSORS * SPP_GAPS * SPP_ACCESSES,
    SPP_ROWS = SPP_ARMS * SRT_BANKS * SRT_PHASES,
};

struct srt_sample {
    uint32_t reference[3], open[3], returned[3], late_open[3], late_close[3];
    uint32_t entry, landing, value, used, direct_status, filtered, marker, first_word, late_word;
    uint32_t tags[2], edge[2], bank, origin, status, worker;
};
struct srt_row {
    uint32_t phase, bank, mode, load, control, flags;
    struct srt_sample sample;
    uint32_t si_after, mi[2], ri[2];
};
struct srt_packet {
    uint32_t magic, version, profile, expected, count, flags, stride, origin;
    uint32_t caller, load, returned, body, destination[SRT_BANKS], original, elapsed;
    uint32_t sp[2][SRT_SNAPSHOTS], refresh[2], video[2];
    struct srt_row rows[];
};
struct srt_backup {
    uint32_t body[SRT_BODY_WORDS], landing[SRT_BANKS][SNC_WORDS];
    uint32_t count, compare, cause;
    unsigned landing_words;
    bool active, reset_epoch, neutral_store;
};
static const uint32_t srt_destination[SRT_BANKS] SRT_CONST = {SRT_RETURN_IMEM, SRT_RETURN_DMEM};
extern const uint32_t srt_caller[], srt_caller_end[], srt_return[], srt_read[], srt_landing[];
extern const uint32_t srt_count_landing[], srt_count_write[];
extern const uint32_t srt_bodies[SRT_MODES * SRT_LOADS][SRT_BODY_WORDS];
typedef unsigned srt_worker(volatile struct srt_sample *, uint32_t, uint32_t, unsigned);

_Static_assert((2 * SRT_IDLE_AGE) % SRT_PERIOD == 0 &&
               sizeof(struct srt_sample) == SRT_SAMPLE_BYTES &&
               offsetof(struct srt_sample, late_close) == SRT_LATE_CLOSE &&
               offsetof(struct srt_sample, filtered) == SRT_FILTERED &&
               offsetof(struct srt_sample, worker) == SRT_WORKER_PC &&
               sizeof(struct srt_row) == 172 && offsetof(struct srt_packet, rows) == 128 &&
               SRT_COUNT_ROWS <= SRT_ROWS && SNC_ROWS <= SCW_ROWS && SPP_ROWS <= SCW_ROWS &&
               SPP_WORDS <= SNC_WORDS &&
               sizeof(struct srt_packet) + SCW_ROWS * sizeof(struct srt_row) +
                   sizeof(struct srt_backup) <= ACCU_probe_packet_BYTES &&
               (SRT_RETURN_IMEM ^ SRT_RETURN_DMEM) == 0x1000 &&
               SRT_BODY + sizeof srt_bodies[0] <= SRT_RETURN_IMEM,
               "SRT1 packet and non-overlapping SP code layout");

static SRT_CODE volatile struct srt_backup *srt_saved(void)
{
    return UncachedAddr(ACCU_SCRATCH(probe_packet) + ACCU_probe_packet_BYTES - sizeof(struct srt_backup));
}

static SRT_CODE bool srt_write(uint32_t address, const volatile uint32_t *words, unsigned count)
{
    volatile uint32_t *const dest = (void *)(uintptr_t)address;
    for (unsigned i = 0; i < count; ++i)
        dest[i] = words[i];
    fence();
    for (unsigned i = 0; i < count; ++i)
        if (dest[i] != words[i])
            return false;
    return true;
}

static SRT_CODE bool srt_restore(void)
{
    volatile struct srt_backup *const save = srt_saved();
    if (!save->active)
        return true;
    bool restored = srt_write(SRT_BODY, save->body, SRT_BODY_WORDS);
    for (unsigned i = 0; i < SRT_BANKS; ++i)
        restored &= srt_write(srt_destination[i], save->landing[i], save->landing_words);
    save->active = !restored;
    return restored;
}

/* SNC1 offers only the saved value of the first data word. A failed
   replay can restore that word directly while SI is still masked.
   Never fall back to writing the packet or triggering Joybus DMA. */
static SRT_CODE bool snc_restore_data(void)
{
    if (!wait_idle())
        return false;
    const uint32_t original = uncached_scratch()->saved[0];
    if (pif_ram[0] != original) {
        acknowledge();
        *(volatile uint32_t *)(uintptr_t)pif_ram = original;
        fence();
        if (!wait_completion())
            return false;
    }
    acknowledge();
    return pif_ram[0] == original && !(si[SI_STATUS] & (SI_BUSY | SI_INTERRUPT)) && !(*mi_irq & MI_SI);
}

static SRT_CODE void srt_cleanup(void)
{
    volatile struct srt_backup *const save = srt_saved();
    srt_restore();
    if (save->neutral_store)
        snc_restore_data();
    accu_probe_restore_video();
    /* Like SCB1, the cold terminal profile saves the original epoch.
       Restore it on normal exit and on an exception. Rewriting
       Compare clears its interrupt (VR4300 UM §6.3.4). */
    if (save->reset_epoch) {
        __asm__ volatile("mtc0 %0,$9; nop; nop; nop" :: "r"(save->count) : "memory");
        if (!(save->cause & SRT_TIMER) && (C0_CAUSE() & SRT_TIMER))
            C0_WRITE_COMPARE(save->compare);
        save->reset_epoch = false;
    }
}

static SRT_CODE bool srt_save_and_install(unsigned landing_words)
{
    volatile struct srt_backup *const save = srt_saved();
    volatile const uint32_t *const body = (const void *)SRT_BODY;
    save->landing_words = landing_words;
    for (unsigned i = 0; i < SRT_BODY_WORDS; ++i)
        save->body[i] = body[i];
    for (unsigned bank = 0; bank < SRT_BANKS; ++bank) {
        volatile const uint32_t *const dest = (const void *)(uintptr_t)srt_destination[bank];
        for (unsigned i = 0; i < save->landing_words; ++i)
            save->landing[bank][i] = dest[i];
    }
    save->active = true;
    if (landing_words == SRT_LANDING_WORDS)
        for (unsigned bank = 0; bank < SRT_BANKS; ++bank)
            if (!srt_write(srt_destination[bank], srt_landing, SRT_LANDING_WORDS))
                return false;
    return true;
}

static SRT_CODE void srt_sp(volatile uint32_t snapshot[SRT_SNAPSHOTS])
{
    volatile const uint32_t *const sp = (const void *)0xa4040000u;
    volatile const uint32_t *const pc = (const void *)0xa4080000u;
    snapshot[0] = sp[4]; /* halted status */
    snapshot[1] = sp[0];
    snapshot[2] = sp[1];
    snapshot[3] = sp[5]; /* DMA full */
    snapshot[4] = sp[6]; /* DMA busy */
    snapshot[5] = *pc;
}

static inline int srt_half(const volatile uint32_t stamps[3])
{
    const unsigned first = stamps[1] - stamps[0];
    return stamps[2] - stamps[0] == 3 && first - 1 <= 1 ? (int)first - 1 : -1;
}

static inline int srt_span(const volatile uint32_t from[3], const volatile uint32_t to[3])
{
    return 2 * (int)(to[0] - from[0]) + srt_half(to) - srt_half(from);
}

static inline unsigned srt_slot(const volatile uint32_t stamps[3], uint32_t origin)
{
    return (2 * ((stamps[0] - origin) % 3) + (unsigned)srt_half(stamps)) % SRT_PHASES;
}

static SRT_CODE unsigned srt_check(const volatile struct srt_packet *p,
                                   const volatile struct srt_row *r, bool reset)
{
    const volatile struct srt_sample *const s = &r->sample;
    const bool predecessor = p->magic == SPP_MAGIC;
    unsigned flags = 0;
    const int age = srt_span(s->reference, s->open);
    if (srt_half(s->reference) < 0 || srt_half(s->open) < 0 || srt_half(s->returned) < 0 ||
        srt_half(s->late_open) < 0 || srt_half(s->late_close) < 0 ||
        srt_slot(s->open, s->origin) != r->phase || age < 2 * SRT_IDLE_AGE ||
        age >= 2 * SRT_IDLE_AGE + SRT_PHASES ||
        s->entry - s->open[2] > (predecessor ? 4096u : 128u) || s->landing - s->entry > 4096 ||
        (reset ? s->returned[0] : s->returned[0] - s->landing) > 256 ||
        s->late_open[0] - s->returned[0] - 8192 > 32 ||
        s->late_close[0] - s->late_open[2] > 4096)
        flags |= SRT_BAD_PHASE;
    const uint32_t value = predecessor && r->load == SPP_STATUS ? s->status : p->original;
    const uint32_t used = !predecessor && r->load == SRT_ANDI ? value & 0xffffu : value;
    if (s->value != value || s->used != used || s->first_word != p->original ||
        s->late_word != p->original || s->marker != SRT_MARK || s->filtered)
        flags |= SRT_BAD_DATA;
    if (s->direct_status != s->status || r->si_after != s->status ||
        (s->status & (SI_BUSY | SI_INTERRUPT)) || ((r->mi[0] | r->mi[1]) & MI_SI) ||
        ((r->ri[0] ^ r->ri[1]) & ~SRT_BANK))
        flags |= SRT_BAD_DEVICE;
    const uint32_t tag = ((p->returned & 0x1ffff000u) >> 4) | 0x80;
    if ((s->tags[0] & 0xffffffc0u) != tag || (s->tags[1] & 0xffffffc0u) != tag)
        flags |= SRT_BAD_CACHE;
    if (!(s->bank & SRT_BANK) || s->edge[1] - s->edge[0] > 96 ||
        s->reference[0] - s->edge[1] < SRT_BANK_SETTLE ||
        s->open[0] - s->edge[1] < 9200 || (reset ? s->landing : s->returned[2]) - s->edge[0] >= 11300)
        flags |= SRT_BAD_APERTURE;
    return flags;
}

static SRT_CODE bool srt_visit(volatile struct srt_packet *p, volatile struct srt_row *r,
                               uint32_t origin, bool extra, bool reset)
{
    volatile const uint32_t *const ri = (const void *)0xa4700010u;
    if (!srt_write(SRT_BODY, srt_bodies[r->mode * SRT_LOADS + r->load], SRT_BODY_WORDS)) {
        p->flags |= SRT_BAD_SETUP;
        return false;
    }
    r->sample.origin = origin;
    r->sample.worker = SRT_BODY + (extra ? 0 : 4);
    r->sample.status = si[SI_STATUS];
    r->mi[0] = *mi_irq;
    r->ri[0] = *ri;
    const unsigned incomplete = ((srt_worker *)(uintptr_t)SRT_CALLER)(
        &r->sample, srt_destination[r->bank], p->original, r->phase);
    r->ri[1] = *ri;
    r->si_after = si[SI_STATUS];
    r->mi[1] = *mi_irq;
    r->flags = incomplete ? SRT_BAD_SETUP : srt_check(p, r, reset);
    p->flags |= r->flags;
    ++p->count;
    return !incomplete;
}

static SRT_CODE void srt_collect(volatile struct srt_packet *p, bool reverse)
{
    for (unsigned i = 0; i < SRT_ROWS; ++i) {
        const unsigned cell = reverse ? SRT_ROWS - 1 - i : i;
        const unsigned pair = cell / SRT_BANKS;
        const unsigned variant = pair / SRT_PHASES;
        const bool extra = variant >= SRT_MODES * SRT_LOADS;
        volatile struct srt_row *const r = &p->rows[i];
        r->phase = pair % SRT_PHASES;
        r->bank = (cell ^ pair) & 1;
        r->mode = extra ? variant - SRT_MODES * SRT_LOADS : variant / SRT_LOADS;
        r->load = extra ? SRT_SHAM : variant % SRT_LOADS;
        r->control = extra;
        if (!srt_visit(p, r, p->origin, extra, false))
            return;
    }
}

static SRT_CODE void srt_collect_count(volatile struct srt_packet *p)
{
    volatile struct srt_backup *const save = srt_saved();
    for (unsigned pass = 0; pass < 2; ++pass) {
        for (unsigned i = 0; i < SRT_COUNT_CELLS; ++i) {
            const unsigned cell = pass ? SRT_COUNT_CELLS - 1 - i : i;
            volatile struct srt_row *const r = &p->rows[p->count];
            r->phase = cell / 2 % SRT_PHASES;
            r->bank = cell / (2 * SRT_PHASES) % SRT_BANKS;
            r->mode = SRT_LIKELY + cell / (2 * SRT_PHASES * SRT_BANKS);
            r->load = SRT_OR;
            r->control = cell & 1;
            uint32_t landing[SRT_LANDING_WORDS];
            memcpy(landing, srt_count_landing, sizeof landing);
            if (r->control)
                landing[SRT_WRITE_SLOT] = *srt_count_write;
            uint32_t origin;
            if (!srt_write(srt_destination[r->bank], landing, SRT_LANDING_WORDS) ||
                !accu_rdp_entry_phase(&origin)) {
                p->flags |= SRT_BAD_SETUP;
                return;
            }
            save->reset_epoch |= r->control != 0;
            if (!srt_visit(p, r, origin, false, r->control))
                return;
        }
    }
}

static inline int srt_serial_error(int clocks)
{
    return (clocks % SRT_PERIOD + 3 * SRT_PERIOD / 2) % SRT_PERIOD - SRT_PERIOD / 2;
}

static inline const volatile struct srt_row *srt_arm(const volatile struct srt_packet *p, unsigned phase,
                                                     unsigned bank, unsigned mode, unsigned load, bool extra)
{
    const unsigned variant = extra ? SRT_MODES * SRT_LOADS + mode : mode * SRT_LOADS + load;
    const unsigned pair = variant * SRT_PHASES + phase;
    const unsigned cell = 2 * pair + (bank ^ (pair & 1u));
    return &p->rows[p->profile == SRT_REVERSE ? SRT_ROWS - 1 - cell : cell];
}

static SRT_CODE void srt_grade_pair(struct accu_result *result, volatile struct srt_packet *p,
                                   const volatile struct srt_row *test, const volatile struct srt_row *control,
                                   int clocks, int entry_counts)
{
    const volatile struct srt_sample *const a = &test->sample, *const b = &control->sample;
    if (srt_slot(a->reference, a->origin) % 3 != srt_slot(b->reference, b->origin) % 3 ||
        srt_span(a->reference, a->open) != srt_span(b->reference, b->open)) {
        p->flags |= SRT_BAD_PAIR;
        return;
    }
    const int entries = (int)(a->entry - a->open[0]) - (int)(b->entry - b->open[0]);
    accu_timing_check(result, 2 * entries, 2 * entry_counts, 2 * entry_counts);
    const int difference = srt_span(a->open, a->returned) - srt_span(b->open, b->returned);
    if (test->load == SRT_SHAM)
        accu_timing_check(result, difference, clocks, clocks);
    else
        accu_timing_check(result, srt_serial_error(difference - clocks), 0, 0);
}

static SRT_CODE void srt_grade(struct accu_result *result, volatile struct srt_packet *p)
{
    for (unsigned i = 0; i < p->count; ++i) {
        const volatile struct srt_row *const r = &p->rows[i];
        const volatile struct srt_sample *const s = &r->sample;
        const unsigned phase = r->phase, bank = r->bank, mode = r->mode, load = r->load;
        const bool extra = r->control;
        const int status = mode == SRT_STATUS_READ ? 21 : 0;
        if (load == SRT_SHAM) {
            const int expected = 464 + (3 - phase % 3) % 3 + 30 * extra + status;
            accu_timing_check(result, srt_span(s->open, s->returned), expected, expected);
        } else {
            /* The dependent PFR1 return is 59, 61 or 60 clocks from
               the serial edge modulo 96. Ten extra SP fetches move it
               by 300 clocks. The status read adds a further 21. */
            const unsigned ref = srt_slot(s->reference, s->origin) % 3;
            const int expected = 71 + (3 - ref) % 3 + status;
            accu_timing_check(result, srt_serial_error(srt_span(s->reference, s->returned) - expected), 0, 0);
        }
        const int tail = 2 * (int)(s->returned[0] - s->landing) + srt_half(s->returned);
        /* The IMEM/DMEM landing records one Count, so the start half
           of the fixed 63-clock tail has two legal encodings. */
        accu_timing_check(result, tail, 63, 64);
        const int late = srt_span(s->late_open, s->late_close) - 6;
        accu_timing_check(result, late, SIR_MIN_READ_CLOCKS, 8192);
        /* In the uninterrupted Count epoch, one extra serial period
           changes the whole time without rotating the reply lattice. */
        accu_timing_check(result, srt_serial_error(srt_span(s->reference, s->late_close)), 0, 0);
        if (bank == 1)
            srt_grade_pair(result, p, r, srt_arm(p, phase, 0, mode, load, extra), 0, 0);
        if (mode != SRT_ALU)
            srt_grade_pair(result, p, r, srt_arm(p, phase, bank, mode - 1, load, extra), status, 0);
        if (load == SRT_ANDI)
            srt_grade_pair(result, p, r, srt_arm(p, phase, bank, mode, SRT_OR, false), 0, 0);
        if (extra)
            srt_grade_pair(result, p, r, srt_arm(p, phase, bank, mode, load, false), 30, 15);
    }
}

static SRT_CODE void srt_grade_count(struct accu_result *result, volatile struct srt_packet *p)
{
    for (unsigned i = 0; i < p->count; i += 2) {
        const bool reverse = i >= SRT_COUNT_CELLS;
        const volatile struct srt_sample *const nop = &p->rows[i + reverse].sample;
        const volatile struct srt_sample *const write = &p->rows[i + !reverse].sample;
        const unsigned ref = srt_slot(nop->reference, nop->origin) % 3;
        if (ref != srt_slot(write->reference, write->origin) % 3 ||
            srt_span(nop->reference, nop->open) % 3 != srt_span(write->reference, write->open) % 3)
            p->flags |= SRT_BAD_PAIR;
        const int status = p->rows[i].mode == SRT_STATUS_READ ? 21 : 0;
        const int retained = 71 + (3 - ref) % 3 + 30 + status;
        accu_timing_check(result, srt_serial_error(srt_span(nop->reference, nop->returned) - retained), 0, 0);
        /* Reacquiring the DPC origin can rotate the six-way label by
           three. Compare the old landing stamps on the serial axis,
           where each single Count stamp leaves its half unobserved. */
        const int nop_landing = 2 * (int)(nop->landing - nop->reference[0]) - srt_half(nop->reference);
        const int write_landing = 2 * (int)(write->landing - write->reference[0]) - srt_half(write->reference);
        accu_timing_check(result, srt_serial_error(write_landing - nop_landing), -1, 1);
        const int new_epoch = 2 * (int)write->returned[0] + srt_half(write->returned);
        accu_timing_check(result, new_epoch, 1, 1);
        accu_timing_check(result, srt_serial_error(srt_span(nop->reference, nop->late_close)), 0, 0);
        const int projected = srt_span(nop->reference, nop->returned) +
                              srt_span(write->returned, write->late_close);
        /* This late-in-SP Count write reaches the cached return with
           a one-clock epoch shift relative to the equal-length NOP.
           Keep the seed check and the carried serial phase independent. */
        accu_timing_check(result, srt_serial_error(projected), -1, -1);
    }
}

#include "si_sp_count_window.inc"
#include "si_sp_neutral_chain.inc"
#include "si_sp_predecessor.inc"

static SRT_CODE void si_sp_transition(struct accu_result *result, unsigned profile)
{
    const bool window = profile == SCW_FORWARD || profile == SCW_REVERSE;
    const bool chain = profile == SNC_FORWARD || profile == SNC_REVERSE;
    const bool predecessor = profile == SPP_FORWARD || profile == SPP_REVERSE;
    const bool count_bridge = profile == SRT_COUNT_BRIDGE || window || chain;
    if (count_bridge || predecessor) {
        struct accu_scope_selection selection;
        if (!accu_scope_read_selection(&selection) || selection.version != ACCU_SCOPE_CONFIG_VERSION ||
            selection.id != SI_COMPLETION_OWNER || selection.parameter != profile || sys_reset_type() != RESET_COLD) {
            accu_skip(result, ACCU_SKIP_BOOT_FIXTURE);
            return;
        }
    }
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    if (!claim_si(result))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    volatile struct srt_backup *const save = srt_saved();
    data_cache_hit_writeback_invalidate(CachedAddr((const void *)save), sizeof *save);
    save->active = false;
    save->reset_epoch = false;
    save->neutral_store = false;
    save->count = C0_COUNT();
    save->compare = C0_COMPARE();
    save->cause = C0_CAUSE();
    accu_probe_save_video();
    accu_on_cleanup(srt_cleanup);

    volatile struct srt_packet *const p = UncachedAddr(ACCU_SCRATCH(probe_packet));
    const unsigned capacity = predecessor ? SPP_ROWS : chain ? SNC_ROWS : window ? SCW_ROWS : SRT_ROWS;
    const size_t packet_bytes = sizeof *p + capacity * sizeof p->rows[0];
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(probe_packet), packet_bytes);
    memset((void *)p, 0, packet_bytes);
    const uint32_t start = C0_COUNT();
    p->magic = predecessor ? SPP_MAGIC : chain ? SNC_MAGIC : window ? SCW_MAGIC : SRT_MAGIC;
    p->version = chain ? 2 : 1;
    p->profile = profile;
    p->expected = profile == SRT_COUNT_BRIDGE ? SRT_COUNT_ROWS : capacity;
    p->stride = sizeof(struct srt_row);
    p->caller = SRT_CALLER;
    p->load = SRT_CALLER + 4 * (srt_read - srt_caller);
    p->returned = SRT_CALLER + 4 * (srt_return - srt_caller);
    p->body = chain || predecessor ? SRT_RETURN_IMEM : SRT_BODY;
    p->destination[0] = srt_destination[0];
    p->destination[1] = srt_destination[1];
    volatile const uint32_t *const saved = uncached_scratch()->saved;
    p->original = saved[(SRT_PIF - 0xbfc007c0u) / 4];
    volatile const uint32_t *const ri = (const void *)0xa4700010u;
    volatile const uint32_t *const video = (const void *)0xa4400000u;
    p->refresh[0] = *ri;
    srt_sp(p->sp[0]);
    const size_t bytes = 4 * (srt_caller_end - srt_caller);
    const unsigned landing_words = predecessor ? SPP_WORDS : chain ? SNC_WORDS : window ? SCW_WORDS : SRT_LANDING_WORDS;
    uint32_t origin;
    if (bytes > ACCU_si_stream_code_BYTES || !(p->refresh[0] & SIR_RI_ENABLE) ||
        (p->sp[0][0] & 0xdu) != 1u || p->sp[0][3] || p->sp[0][4] || accu_refresh_devices_busy() ||
        !accu_probe_quiet_ntsc_video() || !accu_rdp_entry_phase(&origin) || !srt_save_and_install(landing_words)) {
        p->flags |= SRT_BAD_SETUP;
    } else {
        p->origin = origin;
        p->video[0] = video[0];
        p->video[1] = video[9];
        accu_install_code((void *)SRT_CALLER, srt_caller, bytes);
        if (predecessor)
            spp_collect(p, profile == SPP_REVERSE);
        else if (chain)
            snc_collect(p, profile == SNC_REVERSE);
        else if (window)
            scw_collect(p, profile == SCW_REVERSE);
        else if (count_bridge)
            srt_collect_count(p);
        else
            srt_collect(p, profile == SRT_REVERSE);
    }
    if (!srt_restore())
        p->flags |= SRT_BAD_DATA;
    for (unsigned i = 0; i < WORDS; ++i)
        if (pif_ram[i] != saved[i])
            p->flags |= SRT_BAD_DATA;
    srt_sp(p->sp[1]);
    for (unsigned i = 0; i < SRT_SNAPSHOTS; ++i)
        if (p->sp[0][i] != p->sp[1][i])
            p->flags |= SRT_BAD_DEVICE;
    p->refresh[1] = *ri;
    if (((p->refresh[0] ^ p->refresh[1]) & ~SRT_BANK) ||
        (*mi_irq & MI_SI) || p->count != p->expected || accu_refresh_devices_busy())
        p->flags |= SRT_BAD_DEVICE;
    p->elapsed = count_bridge ? 0 : C0_COUNT() - start;
    accu_exact(result, p->flags, 0);
    if (!p->flags) {
        if (predecessor)
            spp_grade(result, p);
        else if (chain)
            snc_grade(result, p, profile == SNC_REVERSE);
        else if (window)
            scw_grade(result, p);
        else if (count_bridge)
            srt_grade_count(result, p);
        else
            srt_grade(result, p);
    }
    if (p->flags)
        accu_exact(result, p->flags, 0);
    accu_probe_capture(SI_COMPLETION_OWNER, ACCU_SCRATCH(probe_packet),
                       offsetof(struct srt_packet, rows) + p->count * sizeof(struct srt_row));
}

#undef SRT_CODE
#undef SRT_CONST
