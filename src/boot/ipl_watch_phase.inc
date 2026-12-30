/* Portable half-phase crossover for the short, post-boot Watch return.
 * Only the external observations are diagnostic. The ROM checks the
 * actual gate, exception path, data, publication and restored state. */
enum { PHASE_MAGIC = 0x49575031, PHASE_BANK = 1u << 16, PHASE_REFRESH = 1u << 17 };
enum { PHASE_SHAM, PHASE_HOT, PHASE_IMEM, PHASE_HOT_WATCH, PHASE_IMEM_WATCH, PHASE_PATHS };
enum { PHASE_EDGES = 3, PHASE_COUNT_CLASSES = 6, PHASE_LINE = 2979 };
static const int16_t phase_openings[] = {
    -280, -232, -208, -192, -176, -160, -144, -128, -112, -96, -80, -64, -32, 0,
};

struct wrt_phase_bank {
    uint32_t old_open, old_close, new_open, new_close, old_word, new_word;
};

struct wrt_phase_timed {
    uint32_t open, open_next, entry, second, cause, epc, second_cause, second_epc;
    uint32_t pre_close, close_reg, mark, final, value, aborted;
};

struct wrt_phase_row {
    uint32_t path, write, phase, opening, seed, stored, close, failed;
    uint32_t watchlo, target, guard, second_target, ri_before, ri_after;
    struct wrt_phase_bank edges[PHASE_EDGES];
    struct wrt_phase_timed timed;
};

enum {
    PHASE_OPENINGS = sizeof phase_openings / sizeof phase_openings[0],
    PHASE_ROWS = PHASE_OPENINGS * PHASE_PATHS * 2 * PHASE_COUNT_CLASSES,
};

struct wrt_phase_packet {
    uint32_t magic, version, id, origin, parameter, count, failed, h_sync, leap, vi_control;
    struct wrt_phase_row row[PHASE_ROWS];
};

struct wrt_phase_config {
    uint32_t target, destination, record, phase, origin, publication;
    uint32_t trigger, next_watch, watch, deadline;
};

_Static_assert(sizeof(struct wrt_phase_packet) <= ACCU_probe_packet_BYTES &&
               sizeof(struct wrt_phase_config) == 40 &&
               sizeof(struct wrt_phase_timed) == IWR_PHASE_ABORTED + 4 &&
               offsetof(struct wrt_phase_timed, pre_close) == IWR_PHASE_PRE_CLOSE &&
               offsetof(struct wrt_phase_timed, close_reg) == IWR_PHASE_CLOSE_REG,
               "Portable Watch packet and scratch layout");

extern const uint32_t iwr_phase_vector[], iwr_phase_vector_end[];
extern const uint32_t iwr_phase_worker[], iwr_phase_worker_end[], iwr_phase_store[], iwr_phase_return[];
extern const uint32_t iwr_phase_register_slot[], iwr_phase_jump[];
extern const uint32_t iwr_phase_launch[], iwr_phase_launch_end[];
extern const uint32_t iwr_phase_body[], iwr_phase_body_end[], iwr_phase_read[];

static volatile struct wrt_phase_timed *const phase_timed = (void *)IWR_SAMPLE;
static volatile struct wrt_phase_config *const phase_config = (void *)0xa01a5200u;

/* Poll only outside the timed visit. Record both MMIO apertures and
 * levels. A nominal line period chooses a launch; these brackets bound
 * the realized BANK phase independently of that schedule. */
static bool phase_bank_edge(struct wrt_phase_bank *b)
{
    b->old_open = C0_COUNT();
    b->old_word = *ri_refresh;
    b->old_close = C0_COUNT();
    const uint32_t start = b->old_open;
    do {
        b->new_open = C0_COUNT();
        b->new_word = *ri_refresh;
        b->new_close = C0_COUNT();
        if ((b->old_word ^ b->new_word) & PHASE_BANK)
            return (b->old_word & b->new_word & PHASE_REFRESH) != 0;
        b->old_open = b->new_open;
        b->old_close = b->new_close;
        b->old_word = b->new_word;
    } while (b->new_close - start < TICKS_FROM_US(500));
    return false;
}

static void install_phase(bool sham, bool store, bool in_imem, bool two)
{
    uint32_t handler[96], leaf[32];
    const unsigned handler_words = image_words(iwr_phase_worker, iwr_phase_worker_end);
    const unsigned leaf_words = image_words(iwr_phase_body, iwr_phase_body_end);
    memcpy(handler, iwr_phase_worker, handler_words * 4);
    memcpy(leaf, iwr_phase_body, leaf_words * 4);
    if (!store)
        handler[iwr_phase_store - iwr_phase_worker] = *iwr_phase_register_slot;
    if (sham)
        handler[iwr_phase_return - iwr_phase_worker] = *iwr_phase_jump;
    accu_install_code((void *)IWR_HANDLER, handler, handler_words * 4);
    if (two)
        leaf[0] = *iwr_phase_read;
    accu_install_code((void *)IWR_RAM, leaf, leaf_words * 4);
    if (in_imem) {
        for (unsigned i = 0; i < leaf_words; ++i)
            imem[i] = leaf[i];
        __asm__ volatile("sync" ::: "memory");
    }
}

static unsigned check_phase(const struct wrt_phase_row *r, uint32_t origin, uint32_t destination)
{
    const struct wrt_phase_timed *t = &r->timed;
    const bool sham = r->path == PHASE_SHAM;
    const bool two = r->path >= PHASE_HOT_WATCH;
    const uint32_t elapsed = t->final - t->open;
    const uint32_t halves = t->open_next - t->open;
    const uint32_t opening_phase = (2 * ((t->open - origin) % 3) + halves - 1) % 6;
    const uint32_t marker = two ? t->second : t->mark;
    const uint32_t previous = sham ? t->open_next : t->entry;
    unsigned bad = 0;
    if (halves < 1 || halves > 2 || opening_phase != r->phase ||
        !(r->ri_before & r->ri_after & PHASE_REFRESH))
        bad |= BAD_SETUP;
    if (t->aborted || elapsed > TICKS_FROM_US(50) || r->watchlo ||
        previous - t->open >= r->close - t->open ||
        r->close - t->open >= marker - t->open || marker - t->open >= elapsed ||
        r->close - t->pre_close < 1 || r->close - t->pre_close > 2)
        bad |= BAD_WATCH;
    if (sham ? (t->entry || t->cause || t->epc)
             : ((t->cause & 0x8000007cu) != 0x5cu || t->epc != IWR_PHASE_TRIGGER))
        bad |= BAD_WATCH;
    if (two ? ((t->second_cause & 0x8000007cu) != 0x5cu ||
               t->second_epc != destination || t->mark != replacement || t->value != replacement)
            : (t->second || t->second_cause || t->second_epc || t->value != r->close))
        bad |= BAD_WATCH;
    if (r->target != original || r->guard != guard || r->second_target != replacement)
        bad |= BAD_VALUE;
    if (r->write ? (r->stored != r->close || t->close_reg != (uintptr_t)publication)
                 : (r->stored != r->seed || t->close_reg != r->close))
        bad |= BAD_PUBLISH;
    return bad;
}

static bool run_phase_visit(struct wrt_phase_row *r, uint32_t origin)
{
    const bool sham = r->path == PHASE_SHAM;
    const bool two = r->path >= PHASE_HOT_WATCH;
    const bool in_imem = r->path == PHASE_IMEM || r->path == PHASE_IMEM_WATCH;
    const uint32_t destination = in_imem ? IWR_IMEM : IWR_RAM;
    const uint32_t physical = IWR_TARGET & 0x1fffffffu;
    install_phase(sham, r->write, in_imem, two);
    data_cache_hit_writeback_invalidate((void *)IWR_TARGET, 16);
    data_cache_hit_writeback_invalidate((void *)IWR_PUBLICATION, 64);
    r->seed = C0_COUNT() ^ 0x80000000u;
    target[0] = original;
    target[1] = guard;
    target[2] = replacement;
    publication[0] = r->seed;
    *phase_timed = (struct wrt_phase_timed){0};
    *phase_config = (struct wrt_phase_config){
        .target = IWR_TARGET, .destination = destination, .record = IWR_SAMPLE,
        /* This runway reaches the opening pair four clocks later modulo
         * six than the gate's phase. Check the realized pair on return. */
        .phase = (r->phase + 2) % PHASE_COUNT_CLASSES,
        .origin = origin, .publication = (uintptr_t)publication,
        .trigger = sham ? 0 : IWR_PHASE_TRIGGER,
        .next_watch = two ? (physical + 8) | WATCH_R : 0,
        .watch = sham ? 0 : physical | WATCH_R,
    };
    __asm__ volatile("sync" ::: "memory");

    if (!phase_bank_edge(&r->edges[0]) || !phase_bank_edge(&r->edges[1]))
        return false;
    r->ri_before = r->edges[1].new_word;
    phase_config->deadline = r->edges[1].new_close + PHASE_LINE + r->opening;
    ((void (*)(volatile struct wrt_phase_config *))IWR_LAUNCH)(phase_config);
    const bool edge = phase_bank_edge(&r->edges[2]);
    r->ri_after = r->edges[2].new_word;
    r->watchlo = C0_WATCHLO();
    write_watch(0, 0);
    r->timed = *phase_timed;
    r->stored = publication[0];
    r->close = r->write ? r->stored : r->timed.close_reg;
    r->target = target[0];
    r->guard = target[1];
    r->second_target = target[2];
    r->failed = check_phase(r, origin, destination);
    return edge;
}

static unsigned check_wrt_restore(const volatile uint32_t *vector)
{
    unsigned bad = saved.restore_failed || C0_STATUS() != saved.status ? BAD_RESTORE : 0;
    for (unsigned i = 0; i < sizeof saved.vector / sizeof *saved.vector; ++i)
        if (saved.vector[i] != vector[i])
            bad |= BAD_RESTORE;
    for (unsigned i = 0; i < sizeof saved.imem / sizeof *saved.imem; ++i)
        if (saved.imem[i] != imem[i])
            bad |= BAD_RESTORE;
    return bad;
}

static void ipl_watch_phase(struct accu_result *result, uint32_t origin, unsigned parameter,
                            const volatile uint32_t *vector)
{
    struct wrt_phase_packet *p = (void *)ACCU_SCRATCH(probe_packet);
    *p = (struct wrt_phase_packet){.magic = PHASE_MAGIC, .version = 1, .id = IWR_ID,
                                  .origin = origin, .parameter = parameter};
    if (!accu_probe_quiet_ntsc_video() ||
        image_words(iwr_phase_vector, iwr_phase_vector_end) > 8 ||
        image_words(iwr_phase_worker, iwr_phase_worker_end) > 64 ||
        image_words(iwr_phase_body, iwr_phase_body_end) > 32 ||
        image_words(iwr_phase_launch, iwr_phase_launch_end) * 4 > IWR_RAM - IWR_LAUNCH) {
        p->failed = BAD_SETUP;
    } else {
        p->h_sync = refresh_read(0xa440001cu);
        p->leap = refresh_read(0xa4400020u);
        p->vi_control = refresh_read(0xa4400000u);
        write_watch(0, 0);
        accu_install_code((void *)IWR_VECTOR, iwr_phase_vector, 4 * image_words(iwr_phase_vector, iwr_phase_vector_end));
        accu_install_code((void *)IWR_LAUNCH, iwr_phase_launch, 4 * image_words(iwr_phase_launch, iwr_phase_launch_end));
        for (unsigned visit = 0; visit < PHASE_ROWS; ++visit) {
            unsigned i = parameter & 1 ? PHASE_ROWS - 1 - visit : visit;
            struct wrt_phase_row *r = &p->row[p->count++];
            r->write = i % 2;
            i /= 2;
            r->path = i % PHASE_PATHS;
            i /= PHASE_PATHS;
            r->phase = i % PHASE_COUNT_CLASSES;
            r->opening = phase_openings[i / PHASE_COUNT_CLASSES];
            if (!run_phase_visit(r, origin))
                r->failed |= BAD_SETUP;
            p->failed |= r->failed;
        }
    }
    restore_fixture();
    p->failed |= check_wrt_restore(vector);
    accu_exact(result, p->failed, 0);
    accu_probe_capture(IWR_ID, p, offsetof(struct wrt_phase_packet, row) + p->count * sizeof p->row[0]);
}
