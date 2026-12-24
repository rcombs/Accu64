#include "icache_index_restart_layout.h"

enum {
    IRP_ID = 2473, IRP_MAGIC = 0x49525031, /* IRP1 */
    IRP_FULL = 1, IRP_MAX_ROWS = 8 * VISITS * PHASES * PRIMES * 3,
    IRP_EARLY = 12, IRP_TWO_LEFT = 20, IRP_ONE_LEFT = 24, IRP_LAST = 28,
    IRP_BODY_BYTES = 96, IRP_BRIDGE_BYTES = 64,
};
enum { IRP_SHAM, IRP_DISJOINT_OP, IRP_SELF, IRP_OPS };
enum { IRP_DIRECT, IRP_CACHED, IRP_UNCACHED };
enum { IRP_BAD_RI = 64, IRP_BAD_PAIR = 128 };

struct irp_shape {
    uint8_t position, route, stopped;
};

static const struct irp_shape irp_shapes[] = {
    {IRP_EARLY, IRP_DIRECT, 0}, {IRP_TWO_LEFT, IRP_DIRECT, 0},
    {IRP_ONE_LEFT, IRP_DIRECT, 0}, {IRP_LAST, IRP_DIRECT, 0},
    {IRP_EARLY, IRP_CACHED, 0}, {IRP_EARLY, IRP_UNCACHED, 0},
    {IRP_EARLY, IRP_DIRECT, 1}, {IRP_LAST, IRP_DIRECT, 1},
};

struct irp_sample {
    uint32_t prime_addr, operand, bridge, origin;
    uint32_t edge[2], ri[2], beam[2];
    uint32_t prime_stamp[3], prime_return, prime_data;
    uint32_t stamp[6], redirect[2], before[3], after[3], marker;
    uint32_t prime_next, redirect_prev, redirect_next;
};
struct irp_live {
    struct irp_sample sample;
    uint32_t saved_tags[2];
    uint64_t saved_epc, saved_regs[8];
    uint32_t saved_return;
    uint64_t saved_fp;
};
struct irp_row {
    uint32_t visit, shape, prime, phase, op, cycles, flags;
    struct irp_sample sample;
};
struct irp_packet {
    uint32_t magic, version, stride, expected, complete, flags, elapsed, phases;
    uint32_t runner, offer, close, helper, disjoint, bridge, prime[PRIMES];
    struct video video[VISITS][2];
    struct irp_row rows[IRP_MAX_ROWS];
};
#define IRP_LIVE (*(struct irp_live *)ACCU_SCRATCH(ivp_live))
#define IRP_PACKET (*(struct irp_packet *)ACCU_SCRATCH(probe_packet))

enum {
    ACCU_irp_code_OFFSET = IRP_CODE - ACCU_SCRATCH_BASE, ACCU_irp_code_BYTES = IRP_PHASE_BYTES,
};
ACCU_SCRATCH_CHECK(irp_code, IRP_PHASE_BYTES, 32);
ACCU_SCRATCH_BEFORE(irp_code, ivp_live);
_Static_assert(IRP_TARGET + IRP_BODY_BYTES <= IVP_PAGE_PRIME &&
               IVP_PAGE_PRIME + 16 <= IRP_BRIDGE_LINE &&
               IRP_BRIDGE_LINE + IRP_BRIDGE_BYTES <= IVP_OTHER_PRIME &&
               IRP_BRIDGE_LINE + IRP_BRIDGE_BYTES < IRP_CODE &&
               (IRP_BRIDGE_LINE & INDEX_MASK) + IRP_BRIDGE_BYTES <= (IRP_CODE & INDEX_MASK) &&
               (IRP_CODE & INDEX_MASK) + IRP_PHASE_BYTES <= INDEX_MASK + 1 &&
               sizeof IRP_LIVE <= ACCU_cop1_zero_live_BYTES, "IRP1 disjoint I-cache indices and work area");
_Static_assert(offsetof(struct irp_sample, stamp) == IRP_STAMP &&
               offsetof(struct irp_sample, before) == IRP_TAG_BEFORE &&
               offsetof(struct irp_sample, after) == IRP_TAG_AFTER &&
               offsetof(struct irp_sample, prime_next) == IRP_PRIME_NEXT &&
               offsetof(struct irp_sample, redirect_prev) == IRP_REDIRECT_PREV &&
               offsetof(struct irp_sample, redirect_next) == IRP_REDIRECT_NEXT &&
               sizeof(struct irp_sample) == IRP_SAMPLE_BYTES &&
               offsetof(struct irp_live, saved_epc) == IRP_SAVED_EPC &&
               offsetof(struct irp_live, saved_regs) == IRP_SAVED_REGS &&
               offsetof(struct irp_live, saved_return) == IRP_SAVED_RETURN &&
               offsetof(struct irp_live, saved_fp) == IRP_SAVED_FP &&
               sizeof IRP_LIVE == IRP_WORK_BYTES && sizeof(struct irp_row) == 160 &&
               offsetof(struct irp_packet, rows) == 240 && sizeof IRP_PACKET <= ACCU_probe_packet_BYTES,
               "IRP1 assembly and packet layout");

extern const uint32_t irp_helper[], irp_bridge[];
extern const uint32_t irp_phase_image[], irp_phase_offer[], irp_phase_return[];
extern const uint32_t irp_cache[], irp_sham[];

static bool irp_video_ok(const struct video *v, bool stopped, uint32_t origin)
{
    return stopped ? !v->control && !v->h_start && v->v_start == DSC_EMPTY && !v->busy :
                     video_ok(v, origin);
}

static void irp_install(unsigned position, unsigned op)
{
    uint32_t image[IRP_BODY_BYTES / 4];
    memcpy(image, irp_helper, sizeof image);
    image[position / 4] = op == IRP_SHAM ? *irp_sham : *irp_cache;
    accu_install_code((void *)IRP_TARGET, image, sizeof image);
}

static unsigned irp_phase(const uint32_t *stamps, uint32_t origin)
{
    const unsigned half = stamps[1] - stamps[0] - 1;
    return (2 * ((stamps[2] - origin) % 3) + half) % PHASES;
}

static unsigned irp_prime_cycles(const struct irp_sample *s)
{
    const unsigned start_half = s->prime_stamp[1] - s->prime_stamp[0] - 1;
    const unsigned end_half = s->prime_next - s->prime_return;
    return 2 * (s->prime_return - s->prime_stamp[2]) + end_half - start_half;
}

static unsigned irp_redirect_cycles(const struct irp_sample *s)
{
    const unsigned start_half = 1 - (s->redirect[0] - s->redirect_prev);
    const unsigned end_half = s->redirect_next - s->redirect[1];
    return 2 * (s->redirect[1] - s->redirect[0]) + end_half - start_half;
}

/* A restart can fetch from a different page. Keep the address of the resumed
 * instruction distinct from the cache index selected for maintenance. */
static bool irp_restarts(unsigned shape, unsigned op)
{
    return op == IRP_SELF && irp_shapes[shape].position <= IRP_TWO_LEFT;
}

static unsigned irp_inspect(struct irp_row *r)
{
    const struct irp_sample *const s = &r->sample;
    const struct irp_shape shape = irp_shapes[r->shape];
    unsigned flags = 0;
    for (unsigned line = 0; line < 3; ++line)
        if ((s->before[line] & 0xffffffc0u) != tag(IRP_TARGET + 32 * line))
            flags |= BAD_TAG;
    if ((s->after[1] & 0xffffffc0u) != tag(IRP_TARGET + 32) ||
        (r->op == IRP_DISJOINT_OP ? (s->after[2] & 0xc0) != 0 :
         (s->after[2] & 0xffffffc0u) != tag(IRP_DISJOINT)) ||
        (r->op == IRP_SELF && !irp_restarts(r->shape, r->op) ? (s->after[0] & 0xc0) != 0 :
         (s->after[0] & 0xffffffc0u) != tag(IRP_TARGET)))
        flags |= BAD_TAG;

    if (s->marker != IRP_SEED + 54 || s->prime_data != SEED)
        flags |= BAD_RESULT;
    if (!accu_count_phase_cycles(s->stamp, &r->cycles) ||
        s->prime_stamp[1] - s->prime_stamp[0] - 1 > 1 || s->prime_stamp[2] - s->prime_stamp[0] != 4 ||
        irp_phase(s->prime_stamp, s->origin) != r->phase ||
        irp_phase(s->stamp, s->origin) != r->phase ||
        s->prime_return - s->prime_stamp[2] > 128 || s->prime_next - s->prime_return > 1)
        flags |= BAD_PHASE;
    if (shape.route == IRP_DIRECT ? s->redirect[0] || s->redirect[1] || s->redirect_prev || s->redirect_next :
        s->redirect[0] - s->prime_return > 32 || s->redirect[1] - s->redirect[0] > 128 ||
        s->stamp[2] - s->redirect[1] > 64 ||
        s->redirect[0] - s->redirect_prev > 1 || s->redirect_next - s->redirect[1] > 1)
        flags |= BAD_PHASE;

    if (shape.stopped ? s->beam[0] || s->beam[1] : s->beam[0] > 524 || s->beam[1] > 524)
        flags |= BAD_BEAM;
    const uint32_t age = s->prime_stamp[2] - s->edge[1];
    if (!(s->ri[0] & RI_ENABLE) || s->ri[0] != s->ri[1] || !(s->ri[0] & RI_BANK) ||
        !((s->edge[1] - s->edge[0]) && s->edge[1] - s->edge[0] <= 128) ||
        age < IRP_EDGE_AGE || age > IRP_EDGE_AGE + 96)
        flags |= IRP_BAD_RI;
    return flags;
}

static void irp_capture(struct accu_result *result)
{
    (void)result;
    IRP_PACKET.elapsed = TICKS_READ() - IRP_PACKET.elapsed;
    accu_probe_capture(IRP_ID, &IRP_PACKET,
                       offsetof(struct irp_packet, rows) + IRP_PACKET.complete * sizeof(struct irp_row));
}

static bool irp_match(const struct irp_sample *a, const struct irp_sample *b)
{
    const uint32_t alo = a->stamp[2] - a->edge[1], ahi = a->stamp[2] - a->edge[0];
    const uint32_t blo = b->stamp[2] - b->edge[1], bhi = b->stamp[2] - b->edge[0];
    return irp_phase(a->stamp, a->origin) == irp_phase(b->stamp, b->origin) &&
           a->ri[0] == b->ri[0] && alo <= bhi && blo <= ahi;
}

static unsigned irp_expected(const struct irp_row *r)
{
    const struct irp_shape shape = irp_shapes[r->shape];
    /* Resident call and return, plus five clocks for Index Invalidate. */
    unsigned clocks = r->op == IRP_SHAM ? 15 : 20;
    if (irp_restarts(r->shape, r->op)) {
        const bool page_miss = r->prime || shape.route == IRP_UNCACHED;
        const unsigned request = r->phase + 2 + (shape.position - IRP_EARLY) / 4;
        clocks += dsc_fill(request, page_miss);
    }
    return clocks;
}

static void irp_score(struct accu_result *result, struct irp_packet *p)
{
    const unsigned shapes = sizeof irp_shapes / sizeof *irp_shapes;
    const struct irp_row *arms[VISITS][sizeof irp_shapes / sizeof *irp_shapes][PRIMES][IRP_OPS][PHASES] = {0};
    for (unsigned i = 0; i < p->complete; ++i) {
        const struct irp_row *const r = &p->rows[i];
        const struct irp_shape shape = irp_shapes[r->shape];
        const struct irp_sample *const s = &r->sample;
        arms[r->visit][r->shape][r->prime][r->op][r->phase] = r;
        const unsigned expected = irp_expected(r);
        accu_timing_check(result, r->cycles, expected, expected);
        const unsigned residue = r->phase % 3;
        const unsigned prime = r->prime ? 43 + (residue == 0) : 35 + (residue != 1);
        accu_timing_check(result, irp_prime_cycles(s), prime, prime);

        if (shape.route != IRP_DIRECT) {
            const unsigned half = 1 - (s->redirect[0] - s->redirect_prev);
            const unsigned prime_end_half = s->prime_next - s->prime_return;
            const unsigned to_redirect = 2 * (s->redirect[0] - s->prime_return) + half - prime_end_half;
            accu_timing_check(result, to_redirect, 13, 13);
            const unsigned launch = (r->phase + prime + 13) % 3;
            const unsigned redirect = shape.route == IRP_CACHED ? 5 :
                                      r->prime ? 37 + (launch != 0) : 45;
            accu_timing_check(result, irp_redirect_cycles(s), redirect, redirect);
        }
    }

    for (unsigned shape = 0; shape < shapes; ++shape)
        for (unsigned prime = 0; prime < PRIMES; ++prime)
            for (unsigned op = IRP_DISJOINT_OP; op < IRP_OPS; ++op) {
                bool paired = false;
                for (unsigned visit = 0; visit < VISITS; ++visit)
                    for (unsigned i = 0; i < PHASES; ++i) {
                        const struct irp_row *const r = arms[visit][shape][prime][op][i];
                        const struct irp_row *const base = arms[visit][shape][prime][op - 1][i];
                        if (!r || !base || !irp_match(&r->sample, &base->sample))
                            continue;
                        paired = true;
                        const int32_t delta = (int32_t)r->cycles - (int32_t)base->cycles;
                        const int32_t expected = (int32_t)irp_expected(r) - (int32_t)irp_expected(base);
                        accu_timing_check(result, delta, expected, expected);
                    }
                if (!paired)
                    p->flags |= IRP_BAD_PAIR;
            }
}

static void irp_test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    const bool full = accu_test_argument() == IRP_FULL;
    const unsigned phases = full ? PHASES : PHASES / VISITS;
    const uint32_t *const worker = irp_phase_image;
    const unsigned worker_bytes = IRP_PHASE_BYTES;
    struct irp_packet *const p = &IRP_PACKET;
    const uint32_t origin = PhysicalAddr(ACCU_SCRATCH(timed_scanout));
    *p = (struct irp_packet){
        .magic = IRP_MAGIC, .version = 4, .stride = sizeof p->rows[0], .elapsed = TICKS_READ(),
        .expected = VISITS * (sizeof irp_shapes / sizeof *irp_shapes) * phases * PRIMES * IRP_OPS,
        .phases = phases, .runner = IRP_CODE, .helper = IRP_TARGET, .disjoint = IRP_DISJOINT, .bridge = IRP_BRIDGE,
        .offer = IRP_CODE + (uintptr_t)irp_phase_offer - (uintptr_t)worker,
        .close = IRP_CODE + (uintptr_t)irp_phase_return - (uintptr_t)worker,
        .prime = {IVP_PAGE_PRIME, IVP_OTHER_PRIME},
    };

    if (C0_STATUS() & 6) {
        accu_exact(result, BAD_DEVICE, 0);
        return;
    }
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    accu_probe_save_video();
    accu_on_cleanup(accu_probe_restore_video);
    accu_after_cleanup(irp_capture);
    uint32_t phase_origin;

    if (!accu_rdp_entry_phase(&phase_origin)) {
        p->flags = BAD_PHASE;
        goto finish;
    }
    accu_install_code((void *)IRP_CODE, worker, worker_bytes);
    accu_install_code((void *)IRP_BRIDGE_LINE, irp_bridge, IRP_BRIDGE_BYTES);
    for (unsigned i = 0; i < PRIMES; ++i)
        set_prime(prime_addresses[i]);
    __asm__ volatile("sync" ::: "memory");

    const unsigned shapes = sizeof irp_shapes / sizeof *irp_shapes;
    const unsigned schedule = PRIMES * phases;
    const unsigned cells = IRP_OPS * schedule;
    int stopped = -1;
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned i = 0; i < shapes; ++i) {
            const unsigned shape = visit ? shapes - 1 - i : i;
            const struct irp_shape form = irp_shapes[shape];
            if (stopped != form.stopped) {
                if (!prepare_video(origin, form.stopped ? DSC_EMPTY : WINDOW_V)) {
                    p->flags |= BAD_DEVICE;
                    goto finish;
                }
                stopped = form.stopped;
                if (stopped)
                    accu_vi_stop_scanout();
            }
            snapshot(&p->video[visit][stopped]);
            if (!irp_video_ok(&p->video[visit][stopped], stopped, origin)) {
                p->flags |= BAD_DEVICE;
                goto finish;
            }
            for (unsigned j = 0; j < cells; ++j) {
                const unsigned cell = visit ? cells - 1 - j : j;
                const unsigned op = cell / schedule, prime = cell / phases % PRIMES;
                const unsigned phase = cell % phases + (full ? 0 : visit * phases);
                if (j % schedule == 0)
                    irp_install(form.position, op);
                IRP_LIVE.sample = (struct irp_sample){
                    .prime_addr = (uintptr_t)UncachedAddr((void *)prime_addresses[prime]),
                    .operand = op == IRP_DISJOINT_OP ? IRP_DISJOINT : IRP_TARGET,
                    .bridge = form.route == IRP_DIRECT ? 0 : IRP_BRIDGE | (form.route == IRP_UNCACHED ? 0x20000000u : 0),
                    .origin = phase_origin,
                };
                struct irp_row *const r = &p->rows[p->complete++];
                *r = (struct irp_row){.visit = visit, .shape = shape, .prime = prime, .phase = phase, .op = op};
                ((void (*)(uintptr_t, unsigned, struct irp_live *, unsigned))IRP_CODE)(IRP_TARGET, 0, &IRP_LIVE, phase);
                r->sample = IRP_LIVE.sample;
                r->flags = irp_inspect(r);
                p->flags |= r->flags;
            }
        }

    struct video after;
    snapshot(&after);
    if (!irp_video_ok(&after, stopped, origin))
        p->flags |= BAD_DEVICE;
    if (!image_intact(IRP_CODE, worker, worker_bytes) ||
        !image_intact(IRP_BRIDGE_LINE, irp_bridge, IRP_BRIDGE_BYTES))
        p->flags |= BAD_CODE;
    for (unsigned i = 0; i < PRIMES; ++i)
        if (!prime_intact(prime_addresses[i]))
            p->flags |= BAD_CODE;
finish:
    if (p->complete != p->expected)
        p->flags |= BAD_RESULT;

    accu_exact(result, p->flags, 0);
    if (!p->flags) {
        irp_score(result, p);
        if (p->flags)
            accu_exact(result, p->flags, 0);
    }
}

static const struct accu_parameter_range irp_ranges[] = {{IRP_FULL, IRP_FULL, 1, "Six CPU issue phases"}};
static const struct accu_parameters irp_parameters = {.ranges = irp_ranges, .range_count = 1};
const struct accu_test_meta accu_meta_2473 = {.parameters = &irp_parameters};
