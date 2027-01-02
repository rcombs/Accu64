/* TRF1 uses the TRD1 capture header and timing witnesses. Its row order
   identifies the number of leading markers and the synchronous arms. */
enum {
    TRF_HOT_ID = 4186, TRF_IMEM_ID = 4187, TRF_DMEM_ID = 4188, TRF_RDRAM_ID = 4189,
    TRF_HOT = 0, TRF_IMEM, TRF_DMEM, TRF_RDRAM,
    TRF_MAGIC = 0x54524631, /* TRF1 */
    TRF_LEADS = 3, TRF_WINDOW = 5, TRF_CUTS = 3,
    TRF_TIMER = 0, TRF_MASK, TRF_SYSCALL_FIRST, TRF_SYSCALL_NEXT,
    TRF_DMEM_TARGET = UTRD_SP_TARGET - 0x1000,
    TRF_TARGET_WORDS = UTRD_TARGET_WORDS + 2,
    TRF_SYSCALL = 0x0000000c,
    TRF_SYSCALL_COMPARE = 512,
    TRF_EXTRA_EVEN = 0x4000, TRF_EXTRA_ODD = 0x8000,
};

struct first_case {
    unsigned lead, phase, kind, ticks;
};

extern const uint32_t utrf_image[];
static uint32_t first_dmem_saved[TRF_TARGET_WORDS];
static bool first_dmem_installed;

static unsigned first_timer_visits(unsigned route, unsigned profile)
{
    if (route == TRF_HOT)
        return 4;
    if (profile)
        return TRF_CUTS * TRF_WINDOW;
    return route == TRF_RDRAM ? 2 : 6;
}

struct first_clocks {
    uint8_t first, next, exit;
};

/* Count from the hot opening with the leading markers removed.
   All three apertures select on phase at the same fixed JR. The first
   two entries are calibrated by masked syscalls at the corresponding
   destination words, independently of the timer sweep. */
static struct first_clocks first_clocks(unsigned route, unsigned phase)
{
    static const struct first_clocks sp[] = {{45, 74, 191}, {46, 76, 193}, {45, 75, 192}};
    static const struct first_clocks dram[] = {{50, 84, 213}, {50, 83, 212}, {49, 82, 211}};
    if (route == TRF_HOT)
        return (struct first_clocks){17, 18, 19};
    return (route == TRF_RDRAM ? dram : sp)[phase % 3];
}

static struct first_case first_visit(unsigned route, unsigned profile, unsigned cell)
{
    const unsigned timer = first_timer_visits(route, profile) * TRF_LEADS * PHASES;
    const unsigned controls = (profile ? TRF_LEADS : 1) * PHASES;
    if (cell >= timer) {
        const unsigned offset = cell - timer;
        const unsigned kind = TRF_MASK + offset / controls;
        return (struct first_case){
            .lead = (offset % controls) / PHASES,
            .phase = offset % PHASES,
            .kind = kind,
            .ticks = kind == TRF_MASK ? 1 : TRF_SYSCALL_COMPARE,
        };
    }
    const unsigned lead = cell / PHASES % TRF_LEADS;
    const unsigned phase = cell % PHASES;
    const unsigned visit = cell / (TRF_LEADS * PHASES);
    unsigned ticks;
    if (route == TRF_HOT) {
        ticks = compare_at_or_after(8 + lead, phase) + visit;
    } else {
        const struct first_clocks clocks = first_clocks(route, phase + lead);
        const unsigned centers[] = {11, clocks.first - 5, clocks.next - 5};
        if (profile)
            ticks = compare_at_or_after(centers[visit / TRF_WINDOW] + lead, phase) +
                    visit % TRF_WINDOW - 2;
        else {
            const unsigned cut = route == TRF_RDRAM ? 1 : visit / 2;
            ticks = compare_at_or_after(centers[cut] + lead, phase) - 1 + (visit & 1);
        }
    }
    return (struct first_case){.lead = lead, .phase = phase, .kind = TRF_TIMER, .ticks = ticks};
}

static void first_cleanup(void)
{
    struct redirect_packet *const p = &REDIRECT_PACKET;
    redirect_cleanup();
    if (first_dmem_installed) {
        const volatile uint32_t *const target = (void *)TRF_DMEM_TARGET;
        for (unsigned i = 0; i < TRF_TARGET_WORDS; ++i)
            if (target[i] != first_dmem_saved[i])
                p->flags |= BAD_RESTORE;
    }
}

static bool first_write_target(uintptr_t pc, const uint32_t *image, bool sp_target)
{
    if (sp_target) {
        volatile uint32_t *const target = (void *)pc;
        for (unsigned i = 0; i < TRF_TARGET_WORDS; ++i)
            target[i] = image[i];
        __asm__ volatile("sync" ::: "memory");
        for (unsigned i = 0; i < TRF_TARGET_WORDS; ++i)
            if (target[i] != image[i])
                return false;
    } else {
        accu_install_code((void *)(UTR_CODE + UTRD_TARGET_OFFSET), image, TRF_TARGET_WORDS * sizeof *image);
    }
    return true;
}

static bool first_install_target(unsigned route, unsigned kind, uintptr_t pc)
{
    const uint32_t *const code = utrf_image + UTRD_TARGET_OFFSET / 4;
    uint32_t image[TRF_TARGET_WORDS];
    memcpy(image, code, sizeof image);
    if (kind == TRF_SYSCALL_FIRST || kind == TRF_SYSCALL_NEXT)
        image[kind - TRF_SYSCALL_FIRST] = TRF_SYSCALL;

    return first_write_target(pc, image, route == TRF_IMEM || route == TRF_DMEM);
}

static unsigned first_timing(unsigned route, const struct row *r, struct first_case cell)
{
    const struct first_clocks clocks = first_clocks(route, cell.phase + cell.lead);
    if (cell.kind == TRF_MASK)
        return r->exit_clocks == clocks.exit + cell.lead ? 0 : BAD_CONTROL_CLOCK;
    if (cell.kind >= TRF_SYSCALL_FIRST) {
        const unsigned entry = cell.kind == TRF_SYSCALL_FIRST ? clocks.first : clocks.next;
        return r->entry_clocks == entry + cell.lead ? 0 : BAD_ENTRY_CLOCK;
    }

    /* The timed opening uses the original Count half. Subtract the
       added hot slots for the deadline relative to the fixed body.
       Five clocks separate each cold cutoff from its vector tap. */
    const unsigned match = 2 * r->ticks - (cell.phase & 1) - cell.lead;
    unsigned retired, entry;
    bool bd;
    if (route == TRF_HOT || match < 11) {
        retired = match - (match < 11 ? 2 : 3);
        entry = match + 6;
        bd = match == 11;
    } else if (match < clocks.first - 5u) {
        retired = UTRD_BODY_WORDS;
        entry = clocks.first;
        bd = true;
    } else if (match < clocks.next - 5u) {
        retired = UTRD_BODY_WORDS + 1;
        entry = clocks.next;
        bd = false;
    } else {
        retired = UTRD_BODY_WORDS + 2;
        entry = clocks.next + (route == TRF_RDRAM ? 33 : 30);
        bd = false;
    }
    return (r->retired == retired && !!(r->time.cause & TRD_BD) == bd ? 0 : BAD_RETIRE) |
           (r->entry_clocks == entry + cell.lead ? 0 : BAD_ENTRY_CLOCK);
}

static unsigned first_inspect(const struct redirect_packet *p, struct row *r, struct first_case cell,
                              bool paused)
{
    const struct sample *const s = &r->time;
    const uint32_t masked = p->status & ~STATUS_IM_IE;
    const uint32_t active = masked | UTR_IP7 | 1;
    const unsigned even = cell.lead == 2 ? TRF_EXTRA_EVEN : 0;
    const unsigned odd = cell.lead ? TRF_EXTRA_ODD : 0;
    const bool syscall = cell.kind >= TRF_SYSCALL_FIRST;
    const unsigned syscall_word = cell.kind == TRF_SYSCALL_NEXT;
    const unsigned final_markers = syscall ? UTRD_BODY_WORDS + 1 + syscall_word : UTRD_MARKERS;
    const unsigned final_mask = (1u << final_markers) - 1;
    unsigned flags = redirect_opening(p, s, r->phase, r->ticks, &r->exit_clocks, paused);
    if (s->done != 1 || s->final_work[0] != ((final_mask & EVEN_BITS) | even) ||
        s->final_work[1] != ((final_mask & ODD_BITS) | odd) ||
        s->final_status != masked || (s->ack_cause & UTR_IP7))
        flags |= BAD_RESUME;

    if (cell.kind == TRF_MASK)
        return flags | (s->hit || !(s->final_cause & UTR_IP7) ? BAD_FRAME : 0);

    const unsigned exception = syscall ? 8 << 2 : UTR_IP7;
    const uint32_t status = (syscall ? masked : active) | EXL;
    if (s->hit != 1 || (s->cause & (0x7c | UTR_IP7)) != exception ||
        s->status != status || (s->final_cause & UTR_IP7) ||
        !interval(s->open, s->entry, &r->entry_clocks))
        flags |= BAD_FRAME;

    /* Leading markers occupy separate bits. The original body, slot
       and destination markers and their restart addresses still agree. */
    const uint32_t work = (s->retire[0] | s->retire[1]) & TRD_MARK_MASK;
    while (r->retired < UTRD_MARKERS && (work & (1u << r->retired)))
        ++r->retired;
    const unsigned prefix = (1u << r->retired) - 1;
    const uint32_t pc = r->retired <= UTRD_BODY_WORDS ? p->source + 4 * r->retired :
                        p->target + 4 * (r->retired - UTRD_BODY_WORDS - 1);
    if (s->retire[0] != ((prefix & EVEN_BITS) | even) ||
        s->retire[1] != ((prefix & ODD_BITS) | odd) || s->epc != pc ||
        (syscall && ((s->cause & TRD_BD) || r->retired != final_markers)))
        flags |= BAD_PREFIX;
    return flags;
}

static void first_run(struct accu_result *result, unsigned route, unsigned id)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    struct redirect_packet *const p = &REDIRECT_PACKET;
    memset(p, 0, offsetof(struct redirect_packet, row));
    p->magic = TRF_MAGIC;
    p->version = 1;
    p->id = id;
    p->profile = accu_test_argument();
    const bool paused = route == TRF_RDRAM;
    p->source = UTR_CODE + UTR_STREAM_OFFSET;
    p->target = route == TRF_IMEM ? UTRD_SP_TARGET : route == TRF_DMEM ? TRF_DMEM_TARGET :
                (UTR_CODE + UTRD_TARGET_OFFSET) | (paused ? 0x20000000u : 0);
    p->expected = first_timer_visits(route, p->profile) * TRF_LEADS * PHASES +
                  3 * (p->profile ? TRF_LEADS : 1) * PHASES;
    first_dmem_installed = false;
    if (!redirect_prepare(result, p, utrf_image, route == TRF_IMEM, paused, first_cleanup))
        return;

    if (route == TRF_DMEM) {
        const volatile uint32_t *const target = (void *)p->target;
        for (unsigned i = 0; i < TRF_TARGET_WORDS; ++i)
            first_dmem_saved[i] = target[i];
        first_dmem_installed = true;
    }

    void (*const worker)(struct redirect_live *, uint32_t, uintptr_t, unsigned) = (void *)UTR_CODE;
    unsigned installed = TRF_MASK + 3;
    for (unsigned i = 0; i < p->expected; ++i) {
        const unsigned index = p->profile == 2 ? p->expected - 1 - i : i;
        const struct first_case cell = first_visit(route, p->profile, index);
        const unsigned target = cell.kind >= TRF_SYSCALL_FIRST ? cell.kind : TRF_TIMER;
        if (target != installed && !first_install_target(route, target, p->target)) {
            p->flags |= BAD_SETUP;
            break;
        }
        installed = target;
        struct row *const r = &p->row[p->count++];
        *r = (struct row){.phase = cell.phase, .ticks = cell.ticks, .masked = cell.kind != TRF_TIMER};
        REDIRECT_LIVE.target = p->target;
        LIVE.origin = p->origin;
        LIVE.ticks = r->ticks;
        memset(&LIVE.sample, 0, sizeof LIVE.sample);
        if (paused) {
            struct accu_refresh_edge edge;
            if (!accu_refresh_rising_window(result, false, &edge)) {
                p->flags |= BAD_SETUP;
                break;
            }
            LIVE.sample.bank[0] = edge.lower;
            LIVE.sample.bank[1] = edge.upper;
        }
        const unsigned control = r->phase | (r->masked ? UTR_MASKED : 0) |
                                 (p->profile == 2 ? UTR_LATE_BANK : 0) | (paused ? UTR_PAUSED : 0);
        worker(&REDIRECT_LIVE, p->status & ~STATUS_IM_IE, p->source - 4 * cell.lead, control);
        const bool resumed = !paused || accu_refresh_resume(result);
        r->time = LIVE.sample;
        r->flags = first_inspect(p, r, cell, paused);
        if (!r->flags)
            r->flags = first_timing(route, r, cell);
        p->flags |= r->flags;
        if (!resumed) {
            p->flags |= BAD_RESTORE;
            break;
        }
    }
}

static void first_hot(struct accu_result *r) { first_run(r, TRF_HOT, TRF_HOT_ID); }
static void first_imem(struct accu_result *r) { first_run(r, TRF_IMEM, TRF_IMEM_ID); }
static void first_dmem(struct accu_result *r) { first_run(r, TRF_DMEM, TRF_DMEM_ID); }
static void first_rdram(struct accu_result *r) { first_run(r, TRF_RDRAM, TRF_RDRAM_ID); }

ACCU_TEST_TABLE(accu_timer_first_redirect_tests) = {
    {TRF_HOT_ID, "cpu.ip7.first-redirect-hot", first_hot,
     .flags = ACCU_TEST_RCP_PHASE_ENTRY | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_4175},
    {TRF_IMEM_ID, "cpu.ip7.first-redirect-imem", first_imem,
     .flags = ACCU_TEST_RCP_PHASE_ENTRY | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_4175},
    {TRF_DMEM_ID, "cpu.ip7.first-redirect-dmem", first_dmem,
     .flags = ACCU_TEST_RCP_PHASE_ENTRY | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_4175},
    {TRF_RDRAM_ID, "cpu.ip7.first-redirect-uncached-dram", first_rdram,
     .flags = ACCU_TEST_RCP_PHASE_ENTRY | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_4175},
    {0},
};
