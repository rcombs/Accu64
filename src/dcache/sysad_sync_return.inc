/* A warmed ordinary syscall enters a fixed return tail. The independent
   SW and SYNC slots test CPU-visible delay without assuming the flush
   buffer drains at either instruction (R4300 specification §5.7). */
enum {
    SSR_ID = 4064, SSR_MAGIC = 0x53535231, /* SSR1 */
    SSR_FORWARD = 1, SSR_REVERSE, SSR_PHASES = 6, SSR_LANDING_WORDS = 8,
    SSR_CODE_MAX = ACCU_cop1_zero_code_BYTES,
    SSR_POST_STORE = 1, SSR_SYNC = 2, SSR_JR = 4, SSR_SP = 8, SSR_READ = 16, SSR_MODES = 32,
    SSR_QUIET_LAST = 752, SSR_RI_NTSC = 0x007e3634, SSR_PHASE_LEAD = 2, SSR_BAD_MATCH = 32,
};
static const uint8_t ssr_gaps[] = {0, 1, 3, 5, 6, 7, 8, 9, 10, 11, SSR_PAD};
static const uint8_t ssr_compact[] = {0, SSR_PAD};
enum { SSR_ROWS = SSR_MODES * SSR_PHASES * sizeof ssr_gaps };

struct ssr_sample {
    uint32_t bank[4], stamp[6], entry, cause, before_sr, after_sr, after_epc;
    uint32_t first, cut, value, route, primer, tags;
};
struct ssr_live {
    struct ssr_sample sample;
    uint32_t origin, phase, trap_epc;
};
struct ssr_row {
    uint32_t gap, mode, phase, flags, trap_epc, sink[3];
    struct ssr_sample sample;
};
struct ssr_packet {
    uint32_t magic, version, profile, count, expected, flags, origin, status;
    uint32_t trap, exit, sync, cached, imem, sink, elapsed;
    uint32_t vector_before[2], vector_after[2], epc_before, epc_after, status_after;
    uint32_t sp_before, sp_after, imem_before[SSR_LANDING_WORDS + 2], imem_after[SSR_LANDING_WORDS + 2];
    struct ssr_row rows[SSR_ROWS];
};

#define SSR_PACKET ((struct ssr_packet *)ACCU_SCRATCH(probe_packet))
#define SSR_HANDLER_PC(sym) (CLR_HANDLER + 4 * ((sym) - accu_ssr_handler))
static volatile uint32_t *const ssr_imem = (void *)SSR_IMEM;
static volatile uint32_t *const ssr_sink = (void *)SSR_SINK;
static volatile const uint32_t *const ssr_sp = (void *)0xa4040010u;
static volatile const uint32_t *const ssr_ri = (void *)SSR_RI;
static volatile const uint32_t *const ssr_vi = (void *)0xa4400000u;
static const uint32_t ssr_old = 0x5632a1d9, ssr_guard = 0x58dacb91;
extern const uint32_t accu_ssr_runner[], accu_ssr_runner_end[], accu_ssr_trap[];
extern const uint32_t accu_ssr_landing[], accu_ssr_landing_end[], accu_ssr_follow[];
extern const uint32_t accu_ssr_handler[], accu_ssr_handler_end[], accu_ssr_sync[], accu_ssr_exit[];
extern const uint32_t accu_ssr_store[], accu_ssr_alu[], accu_ssr_read[], accu_ssr_jr[];

_Static_assert(sizeof(struct ssr_live) == SSR_LIVE_BYTES &&
               offsetof(struct ssr_sample, stamp) == SSR_STAMP &&
               offsetof(struct ssr_sample, first) == SSR_FIRST &&
               offsetof(struct ssr_sample, tags) == SSR_TAGS &&
               offsetof(struct ssr_live, origin) == SSR_ORIGIN && offsetof(struct ssr_live, trap_epc) == SSR_TRAP_EPC &&
               sizeof(struct ssr_row) == 116 && offsetof(struct ssr_packet, rows) == 176 &&
               sizeof(struct ssr_packet) + 64 <= ACCU_probe_packet_BYTES &&
               (SSR_SINK & 0x7ff) + 16 < 0x800 &&
               (SSR_SINK & 0x9fffffffu) - 4 >= ACCU_SCRATCH_BASE &&
               (SSR_SINK & 0x9fffffffu) + 20 < CLR_LIVE,
               "SSR1 fixed images, target row, live state and packet");

static void ssr_install(unsigned mode, unsigned gap)
{
    uint32_t image[SSR_CODE_MAX / sizeof(uint32_t)];
    const size_t runner_bytes = 4 * (accu_ssr_runner_end - accu_ssr_runner);
    const uint32_t follow = mode & SSR_READ ? *accu_ssr_read : *accu_ssr_alu;
    memcpy(image, accu_ssr_runner, runner_bytes);
    image[accu_ssr_follow - accu_ssr_runner] = follow;
    accu_install_code((void *)CLR_RUNNER, image, runner_bytes);
    const uint32_t *const landing = image + (accu_ssr_landing - accu_ssr_runner);
    for (unsigned i = 0; i < SSR_LANDING_WORDS; ++i)
        ssr_imem[i] = landing[i];
    dma_barrier();

    const size_t handler_bytes = 4 * (accu_ssr_handler_end - accu_ssr_handler);
    memcpy(image, accu_ssr_handler, handler_bytes);
    if (mode & SSR_POST_STORE)
        image[accu_ssr_sync - accu_ssr_handler - 1 - gap] = *accu_ssr_store;
    if (mode & SSR_SYNC)
        image[accu_ssr_sync - accu_ssr_handler] = 0x0000000f; /* sync */
    if (mode & SSR_JR)
        image[accu_ssr_exit - accu_ssr_handler] = *accu_ssr_jr;
    accu_install_code((void *)CLR_HANDLER, image, handler_bytes);
}

static unsigned ssr_half(const uint32_t *stamp)
{
    return stamp[1] - stamp[0] - 1;
}

static int ssr_cycles(const struct ssr_sample *s)
{
    return (int)(2 * (s->stamp[3] - s->stamp[0]) + ssr_half(s->stamp + 3) - ssr_half(s->stamp));
}

static unsigned ssr_inspect(const struct ssr_packet *p, const struct ssr_row *r)
{
    const struct ssr_sample *const s = &r->sample;
    const uint32_t quiet = p->status & ~0xff01u;
    const bool jr = r->mode & SSR_JR;
    const uint32_t epc_out = r->mode & SSR_SP ? SSR_IMEM : SSR_CACHED;
    unsigned bad = 0;
    if ((s->cause & 0x8000007cu) != 0x20 || r->trap_epc != p->trap || s->before_sr != (quiet | 2) ||
            s->after_sr != (quiet | (jr ? 2 : 0)) || status() != quiet || s->after_epc != epc_out ||
            s->route != ((SSR_ARRIVED << 8) | (jr ? SSR_DELAY : 0)))
        bad |= BAD_EXCEPTION;
    if (ssr_half(s->stamp) > 1 || ssr_half(s->stamp + 3) > 1 || s->stamp[2] - s->stamp[0] != 3 ||
            s->stamp[5] - s->stamp[3] != 3 ||
            (2 * ((s->stamp[0] - p->origin) % 3) + ssr_half(s->stamp)) % SSR_PHASES != r->phase ||
            s->bank[1] - s->bank[0] > 96 || s->bank[2] != (SSR_RI_NTSC | SSR_BANK) || s->bank[2] != s->bank[3] ||
            s->entry - s->bank[1] < SSR_AGE || s->stamp[5] - s->bank[0] > SSR_QUIET_LAST ||
            s->stamp[0] - s->entry > 128 || s->first - s->stamp[0] > 180 ||
            s->cut - s->first > 100 || s->stamp[3] - s->cut > 100 || ssr_cycles(s) <= 0)
        bad |= BAD_STAMPS;

    if (s->tags || s->primer != SSR_PRIME || s->value != (r->mode & SSR_READ ? 0x02020102u : SSR_ARRIVED) ||
            r->sink[0] != ssr_guard || r->sink[1] != (r->mode & SSR_POST_STORE ? SSR_WORD : ssr_old) ||
            r->sink[2] != ~ssr_guard || ssr_imem[-1] != p->imem_before[0] ||
            ssr_imem[SSR_LANDING_WORDS] != p->imem_before[SSR_LANDING_WORDS + 1])
        bad |= BAD_DATA;
    for (unsigned i = 0; i < SSR_LANDING_WORDS; ++i) {
        uint32_t expected = accu_ssr_landing[i];
        if (i == accu_ssr_follow - accu_ssr_landing && (r->mode & SSR_READ))
            expected = *accu_ssr_read;
        if (ssr_imem[i] != expected)
            bad |= BAD_DATA;
    }
    return bad;
}

static void ssr_visit(struct ssr_packet *p, unsigned gap, unsigned mode, unsigned phase)
{
    struct ssr_row *const r = &p->rows[p->count++];
    *r = (struct ssr_row){.gap = gap, .mode = mode, .phase = phase};
    ssr_sink[-1] = ssr_guard;
    ssr_sink[0] = ssr_old;
    ssr_sink[1] = ~ssr_guard;
    struct ssr_live *const live = (void *)CLR_LIVE;
    /* This gate branches straight to the stamps. Compensate for the
       two runway slots present in the SRW1 opening. */
    *live = (struct ssr_live){.origin = p->origin, .phase = (phase + SSR_PHASE_LEAD) % SSR_PHASES};

    ((void (*)(struct ssr_live *, unsigned))CLR_RUNNER)(live, mode & SSR_SP ? SSR_IMEM : SSR_CACHED);
    r->sample = live->sample;
    r->trap_epc = live->trap_epc;
    for (unsigned i = 0; i < 3; ++i)
        r->sink[i] = (ssr_sink - 1)[i];
    r->flags = ssr_inspect(p, r);
    p->flags |= r->flags;
    if (!(r->flags & BAD_EXCEPTION))
        accu_record_handled_exception();
}

static void ssr_cleanup(void)
{
    accu_probe_restore_sp_video();
    restore();
}

static int ssr_expected(const struct ssr_row *r, int *first)
{
    const int phase = r->phase % 3;
    const int gap = r->gap;
    if (r->mode & SSR_SP) {
        /* Each additional available three-clock fetch phase clears a
           step of older-store delay. The following read costs 12
           clocks once that wait has been paid by the SP landing. */
        const int pending = 9 + phase - gap;
        const int delay = (r->mode & SSR_POST_STORE) && pending > 0 ? pending / 3 * 3 : 0;
        const int alone = 239 - phase + delay;
        *first = alone - 93;
        return alone + (r->mode & SSR_READ ? 12 : 0);
    }

    *first = 59;
    if (!(r->mode & SSR_READ))
        return 65;
    const int isolated = 77 - (phase == 2);
    const int store_phase = (phase + 3 - gap % 3) % 3;
    const int draining = 87 - gap + (store_phase == 1);
    return (r->mode & SSR_POST_STORE) && draining > isolated ? draining : isolated;
}

static void ssr_check_cut(struct accu_result *result, const struct ssr_sample *s, uint32_t stamp, int expected)
{
    /* A single Count read leaves one CPU clock unobserved. Grade its
       lower endpoint against both possibilities for that issue time. */
    const int lo = 2 * (int)(stamp - s->stamp[0]) - (int)ssr_half(s->stamp);
    accu_timing_check(result, lo, expected - 1, expected);
}

static bool ssr_matched(const struct ssr_sample *a, const struct ssr_sample *b)
{
    const int age_a = ssr_half(a->stamp);
    const int age_b = ssr_half(b->stamp);
    const int a_lo = 2 * (a->stamp[0] - a->bank[1]) + age_a - 1;
    const int a_hi = 2 * (a->stamp[0] - a->bank[0]) + age_a;
    const int b_lo = 2 * (b->stamp[0] - b->bank[1]) + age_b - 1;
    const int b_hi = 2 * (b->stamp[0] - b->bank[0]) + age_b;
    return a->bank[2] == b->bank[2] && accu_timing_overlaps(a_lo, a_hi, b_lo, b_hi);
}

static void ssr_score(struct accu_result *result, struct ssr_packet *p)
{
    const bool reverse = p->profile == SSR_REVERSE;
    for (unsigned i = 0; i < p->count; ++i) {
        struct ssr_row *const r = &p->rows[i];
        int first;
        const int expected = ssr_expected(r, &first);
        ssr_check_cut(result, &r->sample, r->sample.first, first);
        ssr_check_cut(result, &r->sample, r->sample.cut, expected - 3);
        const int elapsed = ssr_cycles(&r->sample);
        accu_timing_check(result, elapsed, expected, expected);

        /* Reciprocal schedules are reversed as a whole. Adjacent
           treatment pairs retain the same opening phase and BANK view. */
        for (unsigned bit = SSR_POST_STORE; bit < SSR_MODES; bit <<= 1) {
            if (!(r->mode & bit))
                continue;
            const unsigned step = bit * SSR_PHASES;
            const struct ssr_row *const peer = &p->rows[reverse ? i + step : i - step];
            if (!ssr_matched(&r->sample, &peer->sample)) {
                r->flags |= SSR_BAD_MATCH;
                p->flags |= SSR_BAD_MATCH;
                continue;
            }
            const int difference = expected - ssr_expected(peer, &first);
            accu_timing_check(result, elapsed - ssr_cycles(&peer->sample), difference, difference);
        }
    }
    if (p->flags)
        accu_exact(result, p->flags, 0);
}

static void ssr_finish(struct accu_result *result)
{
    struct ssr_packet *const p = SSR_PACKET;
    p->elapsed = TICKS_READ() - p->elapsed;
    p->status_after = status();
    p->epc_after = epc();
    p->vector_after[0] = vector[0];
    p->vector_after[1] = vector[1];
    p->sp_after = *ssr_sp;
    for (unsigned i = 0; i < SSR_LANDING_WORDS + 2; ++i)
        p->imem_after[i] = (ssr_imem - 1)[i];
    if (p->status_after != p->status || p->epc_after != p->epc_before || p->sp_after != p->sp_before ||
        memcmp(p->vector_before, p->vector_after, sizeof p->vector_before) ||
        memcmp(p->imem_before, p->imem_after, sizeof p->imem_before))
        p->flags |= BAD_RESTORE;
    if (p->count != p->expected)
        p->flags |= BAD_SETUP;
    if (result->kind != ACCU_FAULT) {
        accu_exact(result, p->flags, 0);
        if (!p->flags)
            ssr_score(result, p);
    }
    accu_probe_capture(SSR_ID, p, offsetof(struct ssr_packet, rows) + p->count * sizeof p->rows[0]);
}

static void sysad_sync_return(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    const uint32_t sp_before = *ssr_sp;
    if (!accu_probe_claim_sp_video(result))
        return;
    const unsigned profile = accu_test_argument();
    const unsigned gaps = profile ? sizeof ssr_gaps : sizeof ssr_compact;
    struct ssr_packet *const p = SSR_PACKET;
    *p = (struct ssr_packet){.magic = SSR_MAGIC, .version = 2, .profile = profile,
        .expected = gaps * SSR_MODES * SSR_PHASES, .status = status(), .elapsed = TICKS_READ(),
        .trap = CLR_RUNNER + 4 * (accu_ssr_trap - accu_ssr_runner), .exit = SSR_HANDLER_PC(accu_ssr_exit),
        .sync = SSR_HANDLER_PC(accu_ssr_sync), .cached = SSR_CACHED, .imem = SSR_IMEM, .sink = SSR_SINK,
        .epc_before = epc(), .vector_before = {vector[0], vector[1]}, .sp_before = sp_before};
    for (unsigned i = 0; i < SSR_LANDING_WORDS + 2; ++i)
        p->imem_before[i] = (ssr_imem - 1)[i];
    saved.status = p->status;
    saved.epc = p->epc_before;
    memcpy(saved.vector, p->vector_before, sizeof saved.vector);
    saved.armed = true;
    accu_on_cleanup(ssr_cleanup);
    accu_after_cleanup(ssr_finish);
    if ((p->status & UNSUPPORTED_STATUS) || !accu_guard_rcp_origin(&p->origin) ||
        (*ssr_ri & ~SSR_BANK) != SSR_RI_NTSC || accu_refresh_devices_busy() ||
        accu_ssr_runner_end - accu_ssr_runner > SSR_CODE_MAX / 4 ||
        accu_ssr_handler_end - accu_ssr_handler > CODE_MAX / 4 ||
        accu_ssr_landing_end - accu_ssr_landing != SSR_LANDING_WORDS) {
        p->flags = BAD_SETUP;
        return;
    }
    set_status(saved.status & ~0xff01u);
    if (!accu_probe_quiet_ntsc_video()) {
        p->flags = BAD_SETUP;
        return;
    }
    set_vector(0x08000000u | ((CLR_HANDLER >> 2) & 0x03ffffffu), 0x401b4800u); /* mfc0 k1,Count */
    data_cache_hit_writeback_invalidate((void *)((SSR_SINK & 0x9fffffffu) - 16), 48);
    ssr_sink[4] = SSR_PRIME;
    for (unsigned i = 0; i < p->expected; ++i) {
        const unsigned cell = profile == SSR_REVERSE ? p->expected - 1 - i : i;
        const unsigned phase = cell % SSR_PHASES, mode = cell / SSR_PHASES % SSR_MODES;
        const unsigned gap = (profile ? ssr_gaps : ssr_compact)[cell / (SSR_PHASES * SSR_MODES)];
        if (i % SSR_PHASES == 0)
            ssr_install(mode, gap);
        ssr_visit(p, gap, mode, phase);
        if (p->flags & BAD_EXCEPTION)
            break;
    }
    if (ssr_vi[0] || accu_refresh_devices_busy() || ssr_sink[4] != SSR_PRIME)
        p->flags |= BAD_SETUP;
}

static const struct accu_parameter_range ssr_ranges[] = {
    {SSR_FORWARD, SSR_REVERSE, 1, "Posted SW and SYNC before cached and SP exception return, reciprocal orders"},
};
static const struct accu_parameters ssr_parameters = {.ranges = ssr_ranges, .range_count = 1};
const struct accu_test_meta accu_meta_4064 = {.parameters = &ssr_parameters};
#undef SSR_PACKET
#undef SSR_HANDLER_PC
