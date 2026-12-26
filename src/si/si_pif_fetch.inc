#define PFR_CODE __attribute__((noinline, section(".text.accu64.after_scopes.final.200.si_pif_fetch")))
#define PFR_DATA __attribute__((section(".rodata.accu64.after_scopes.final.200.si_pif_fetch")))

_Static_assert((2 * PFR_IDLE_AGE) % 96 == 0, "PFR1 launch delay preserves serial phase");

enum {
    PFR_MAGIC = 0x50465231, /* PFR1 */
    PFR_PLACES = 3, PFR_PHASES = 6, PFR_VARIANTS = 16,
    PFR_ROWS = PFR_PLACES * PFR_PHASES * PFR_VARIANTS,
    PFR_SETUP = 1, PFR_PHASE = 2, PFR_DATA_GUARD = 4, PFR_DEVICE = 8, PFR_CACHE = 16, PFR_APERTURE = 32,
    PFR_PERIOD = 96, PFR_REFRESH_BANK = 0x10000,
};

static const uint32_t pfr_pc[PFR_PLACES] PFR_DATA = {
    PFR_CALLER + PFR_WORKER_OFF, PFR_DMEM, PFR_IMEM,
};
extern const uint32_t pfr_caller[], pfr_caller_end[], pfr_return[];
extern const uint32_t pfr_workers[PFR_VARIANTS][8];

struct pfr_sample {
    uint32_t reference[3], open[3], close[3], entry, value, use, before_tag, after_tag, origin, ref_value;
    uint32_t edge[2], bank;
};
struct pfr_row {
    uint32_t phase, place, variant, flags;
    struct pfr_sample sample;
    uint32_t status[2], mi[2], ri[2];
};
struct pfr_packet {
    uint32_t magic, version, profile, count, flags, return_pc, original, origin;
    uint32_t ri[2], sp[2], vi[2];
    struct pfr_row rows[PFR_ROWS];
};
struct pfr_sp_save {
    uint32_t words[2][8];
    bool active;
};

_Static_assert(offsetof(struct pfr_sample, open) == PFR_OPEN &&
               offsetof(struct pfr_sample, close) == PFR_CLOSE &&
               offsetof(struct pfr_sample, entry) == PFR_ENTRY &&
               offsetof(struct pfr_sample, before_tag) == PFR_TAG_BEFORE &&
               offsetof(struct pfr_sample, origin) == PFR_ORIGIN &&
               offsetof(struct pfr_sample, edge) == PFR_EDGE &&
               sizeof(struct pfr_sample) == PFR_SAMPLE_BYTES &&
               sizeof(struct pfr_packet) + sizeof(struct pfr_sp_save) <= ACCU_probe_packet_BYTES &&
               PFR_WORKER_OFF + sizeof pfr_workers[0] <= ACCU_si_stream_code_BYTES,
               "PFR1 trace and copied worker layout");

typedef unsigned pfr_run(volatile struct pfr_sample *, uint32_t, uint32_t, unsigned);

static PFR_CODE volatile struct pfr_sp_save *pfr_saved_sp(void)
{
    return UncachedAddr(ACCU_SCRATCH(probe_packet) + ACCU_probe_packet_BYTES - sizeof(struct pfr_sp_save));
}

static PFR_CODE bool pfr_restore_sp(void)
{
    volatile struct pfr_sp_save *const save = pfr_saved_sp();
    if (!save->active)
        return true;
    bool restored = true;
    for (unsigned place = 1; place < PFR_PLACES; ++place) {
        volatile uint32_t *const code = (void *)(uintptr_t)pfr_pc[place];
        for (unsigned i = 0; i < 8; ++i)
            code[i] = save->words[place - 1][i];
        fence();
        for (unsigned i = 0; i < 8; ++i)
            restored &= code[i] == save->words[place - 1][i];
    }
    save->active = !restored;
    return restored;
}

static PFR_CODE void pfr_release(void)
{
    pfr_restore_sp();
    release_si_and_restore_video();
}

static PFR_CODE bool pfr_install(unsigned place, unsigned variant)
{
    const uint32_t *const image = pfr_workers[variant];
    void *const pc = (void *)(uintptr_t)pfr_pc[place];
    if (!place) {
        accu_install_code(pc, image, sizeof pfr_workers[0]);
        return true;
    }
    volatile uint32_t *const slot = pc;
    for (unsigned i = 0; i < 8; ++i)
        slot[i] = image[i];
    fence();
    for (unsigned i = 0; i < 8; ++i)
        if (slot[i] != image[i])
            return false;
    return true;
}

static inline int pfr_half(const volatile uint32_t stamp[3])
{
    const uint32_t first = stamp[1] - stamp[0];
    return stamp[2] - stamp[0] == 3 && (first == 1 || first == 2) ? (int)first - 1 : -1;
}

static PFR_CODE unsigned pfr_check(const volatile struct pfr_row *row,
                                  const volatile struct pfr_packet *packet)
{
    const volatile struct pfr_sample *const s = &row->sample;
    unsigned flags = 0;
    const int ref = pfr_half(s->reference), open = pfr_half(s->open), close = pfr_half(s->close);
    const unsigned phase = (2 * ((s->open[0] - s->origin) % 3) + (unsigned)open) % 6;
    const uint32_t age = 2 * (s->open[0] - s->reference[0]) + (unsigned)(open - ref);
    if (ref < 0 || open < 0 || close < 0 || phase != row->phase ||
        age < 2 * PFR_IDLE_AGE || age >= 2 * PFR_IDLE_AGE + PFR_PHASES ||
        s->entry - s->open[2] > 128 || s->close[0] - s->entry > 4096)
        flags |= PFR_PHASE;
    if (s->value != packet->original || s->use != packet->original || s->ref_value != packet->original)
        flags |= PFR_DATA_GUARD;
    const uint32_t tag = ((packet->return_pc & 0x1ffff000u) >> 4) | 0x80;
    if ((s->before_tag & 0xffffffc0u) != tag || (s->after_tag & 0xffffffc0u) != tag)
        flags |= PFR_CACHE;
    if (row->status[0] != row->status[1] || (row->status[0] & (SI_BUSY | SI_INTERRUPT)) ||
        ((row->mi[0] | row->mi[1]) & MI_SI) ||
        ((row->ri[0] ^ row->ri[1]) & ~PFR_REFRESH_BANK))
        flags |= PFR_DEVICE;
    if (!(s->bank & PFR_REFRESH_BANK) || s->edge[1] - s->edge[0] > 96 ||
        s->reference[0] - s->edge[1] < PFR_BANK_SETTLE ||
        s->open[0] - s->edge[1] < 9200 || s->close[2] - s->edge[0] >= 11300)
        flags |= PFR_APERTURE;
    return flags;
}

static PFR_CODE void pfr_score(struct accu_result *result, volatile struct pfr_packet *p)
{
    /* A serial-period slip is retained in the packet. It cannot turn a
       wrong return position inside that period into a match. */
    for (unsigned i = 0; i < p->count; ++i) {
        volatile struct pfr_row *const row = &p->rows[i];
        const volatile struct pfr_sample *const s = &row->sample;
        const int ref = pfr_half(s->reference), open = pfr_half(s->open), close = pfr_half(s->close);
        const int spacing = (row->variant >> 1) & 3u;
        const bool dependent = row->variant & 8u;
        const int open_to_close = 2 * (int)(s->close[0] - s->open[0]) + close - open;
        if (!(row->variant & 1u)) {
            if (row->place) {
                /* Entry is a single MFC0, so its half remains ambiguous.
                   Reference the fixed remaining SP instructions to it. */
                const int tail = 2 * (int)(s->close[0] - s->entry) + close - 30 * spacing;
                accu_timing_check(result, tail, 63, 64);
            } else {
                accu_timing_check(result, open_to_close - spacing, 21, 21);
            }
            continue;
        }

        const unsigned reference_slot = (2 * ((s->reference[0] - s->origin) % 3) + (unsigned)ref) % 3;
        const int opening_age = 2 * (int)(s->open[0] - s->reference[0]) + open - ref;
        int residue;
        if (!row->place) {
            residue = 1 + dependent + spacing;
        } else {
            /* The SP return slots are three CPU clocks apart. The
               independent path catches the slot at 57–59 from the
               reference. The dependent path catches the one at 59–61. */
            const int base = 59 - (int)reference_slot + (dependent && reference_slot ? 3 : 0);
            residue = base + 30 * spacing;
        }
        /* Grade the elapsed return from this actual opening against the
           remaining time from the warmed serial anchor. */
        const int expected_from_open = residue - (opening_age - 2 * PFR_IDLE_AGE);
        const int delta = (open_to_close - expected_from_open) % PFR_PERIOD;
        const int error = (delta + 3 * PFR_PERIOD / 2) % PFR_PERIOD - PFR_PERIOD / 2;
        accu_timing_check(result, error, 0, 0);
    }
}

static PFR_CODE void pfr_collect(volatile struct pfr_packet *p, bool reverse)
{
    volatile const uint32_t *const ri = (void *)0xa4700010u;
    for (unsigned visit = 0; visit < PFR_ROWS; ++visit) {
        const unsigned cell = reverse ? PFR_ROWS - 1 - visit : visit;
        const unsigned pair = cell / 2;
        const unsigned phase = pair % PFR_PHASES;
        const unsigned place = pair / PFR_PHASES / (PFR_VARIANTS / 2);
        /* Alternate controls across the forward sweep and reverse every pair. */
        const unsigned variant = 2 * (pair / PFR_PHASES % (PFR_VARIANTS / 2)) +
                                 ((cell ^ pair) & 1u);
        volatile struct pfr_row *const row = &p->rows[visit];
        row->phase = phase;
        row->place = place;
        row->variant = variant;
        row->sample.origin = p->origin;
        if (!pfr_install(place, variant)) {
            p->flags |= PFR_SETUP;
            break;
        }
        row->status[0] = si[SI_STATUS];
        row->mi[0] = *mi_irq;
        row->ri[0] = *ri;
        row->flags = ((pfr_run *)(uintptr_t)PFR_CALLER)(&row->sample, pfr_pc[place], p->original, phase)
                         ? PFR_SETUP : 0;
        row->ri[1] = *ri;
        row->status[1] = si[SI_STATUS];
        row->mi[1] = *mi_irq;
        row->flags |= pfr_check(row, p);
        p->flags |= row->flags;
        ++p->count;
    }
}

static PFR_CODE void si_pif_fetch_scope(struct accu_result *result, unsigned profile)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    if (!claim_si(result))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    volatile struct pfr_sp_save *const save = pfr_saved_sp();
    data_cache_hit_writeback_invalidate(CachedAddr((const void *)save), sizeof *save);
    save->active = false;
    accu_probe_save_video();
    accu_on_cleanup(pfr_release);

    volatile struct pfr_packet *const p = UncachedAddr(ACCU_SCRATCH(probe_packet));
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(probe_packet), sizeof *p);
    memset((void *)p, 0, sizeof *p);
    p->magic = PFR_MAGIC;
    p->version = 2;
    p->profile = profile;
    p->return_pc = PFR_CALLER + 4 * (pfr_return - pfr_caller);
    volatile const uint32_t *const saved = uncached_scratch()->saved;
    p->original = saved[(PFR_WORD - 0xbfc007c0u) / 4];
    volatile const uint32_t *const ri = (void *)0xa4700010u;
    volatile const uint32_t *const sp = (void *)0xa4040010u;
    volatile const uint32_t *const vi = (void *)0xa4400000u;
    const size_t caller_bytes = 4 * (pfr_caller_end - pfr_caller);
    uint32_t origin;
    p->ri[0] = *ri;
    p->sp[0] = *sp;
    if (caller_bytes > PFR_WORKER_OFF || !(p->ri[0] & SIR_RI_ENABLE) ||
        (p->sp[0] & 0xdu) != 1u || accu_refresh_devices_busy() ||
        !accu_probe_quiet_ntsc_video() || !accu_rdp_entry_phase(&origin)) {
        p->flags = PFR_SETUP;
    } else {
        p->origin = origin;
        p->vi[0] = vi[0];
        p->vi[1] = vi[9];
        for (unsigned place = 1; place < PFR_PLACES; ++place) {
            volatile const uint32_t *const code = (void *)(uintptr_t)pfr_pc[place];
            for (unsigned i = 0; i < 8; ++i)
                save->words[place - 1][i] = code[i];
        }
        save->active = true;
        accu_install_code((void *)PFR_CALLER, pfr_caller, caller_bytes);
        pfr_collect(p, profile == PFR_REVERSE);
        if (!pfr_restore_sp())
            p->flags |= PFR_DATA_GUARD;
        for (unsigned i = 0; i < WORDS; ++i)
            if (pif_ram[i] != saved[i])
                p->flags |= PFR_DATA_GUARD;
    }
    p->sp[1] = *sp;
    p->ri[1] = *ri;
    if (p->sp[0] != p->sp[1] || ((p->ri[0] ^ p->ri[1]) & ~PFR_REFRESH_BANK) ||
        (*mi_irq & MI_SI) || p->count != PFR_ROWS)
        p->flags |= PFR_DEVICE;
    accu_exact(result, p->flags, 0);
    if (!p->flags)
        pfr_score(result, p);
    accu_probe_capture(SI_COMPLETION_OWNER, ACCU_SCRATCH(probe_packet),
                       offsetof(struct pfr_packet, rows) + p->count * sizeof p->rows[0]);
}
