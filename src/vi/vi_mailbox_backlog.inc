#define FIXTURE_BUFFER(name) ACCU_PROBE_BUFFER(name)
#define FIXTURE_CLEAR(name) ACCU_PROBE_CLEAR_BUFFERS(name)

#include "probe_devices.h"
#include "probe_capture.h"
#include "rdram_fixtures.h"

#include <rdk.h>
#include <stdint.h>

enum {
    MAGIC = 0x564d5231, VISITS = 2, PHASES = 2, ARMS = 2, OFFERS = 3, FIELDS = 3,
    WIDTH = 320, HEIGHT = 64, SCAN_HEIGHT = 240, GUARDS = 16, PADDING = 4096,
    DRAW_COUNT = 32, LIST_WORDS = 5 + DRAW_COUNT + PADDING + 4,
    MI_SP = 1, MI_VI = 8, MI_DP = 0x20, PENDING = 0x600, DPC_ACTIVE = 0x742,
    YIELD_AT = 1024, RESUME_AT = 8000, EARLY_GATE = 16000, LATE_GATE = 4096,
    RECEIVE_AT = 705000, STEP = 512,
    MAIN_COLOR = 0x6be1, MARKER_COLOR = 0xd20b, BG = 0x296b, GUARD = 0xa758,
};
enum { START, END, CURRENT, STATUS };
enum { BEFORE_RELEASE, BEFORE_RESUME, RECEIVE, SECOND_VI, TERMINAL, SETTLED, STATES };
enum { RELEASE, REQUEST, RESUME, FINAL_GATE, GFX_POST, GFX_TAKE, FIRST_TAKE, SECOND_TAKE, EVENTS };
enum { RAW_YIELD, RAW_FINAL_SP, RAW_DP, IRQS };
enum {
    BAD_SETUP = 1, BAD_TIMEOUT = 2, BAD_RENDER = 4,
    BAD_SP = 8, BAD_OFFER = 16, BAD_DP = 32, BAD_QUEUE = 64,
};

static const unsigned releases[PHASES] = {445000, 620000};
static volatile uint32_t *const dp = (void *)0xa4100000, *const vi = (void *)0xa4400000;
static volatile uint32_t *const mi_mode = (void *)0xa4300000, *const mi_mask = (void *)0xa430000c;
static volatile uint32_t *const ai = (void *)0xa4500000;
static volatile uint32_t *const sp = (void *)0xa4040010, *const pc = (void *)0xa4080000;
static volatile uint32_t *const dmem = (void *)0xa4000000, *const imem = (void *)0xa4001000;
static volatile const uint32_t *const mi = (void *)0xa4300008, *const pi = (void *)0xa4600010;
static volatile const uint32_t *const si = (void *)0xa4800018;
extern const uint32_t tutorial_producer[], tutorial_producer_end[], tutorial_yield_pc[], tutorial_done_pc[];

static _Alignas(2048) uint64_t commands[LIST_WORDS] FIXTURE_BUFFER(PROBE_WORKSPACE);
static _Alignas(2048) uint16_t image[WIDTH * HEIGHT + 2 * GUARDS] FIXTURE_BUFFER(PROBE_WORKSPACE);
static _Alignas(2048) uint16_t scan[WIDTH * SCAN_HEIGHT] FIXTURE_BUFFER(PROBE_WORKSPACE);

struct bracket { uint32_t lo, hi; };
struct state {
    struct bracket tick;
    uint32_t raw_before, start, end, current, status, sp, issued, beam, raw_after;
};
struct irq {
    struct bracket raw, ack;
    uint32_t mi, after_ack, status, pc;
};
struct field {
    struct bracket raw, ack, post;
    uint32_t mi, after_ack, beam, before, offered, after, waiting, owner, graphics_depth;
};
struct offer {
    struct bracket before, issued;
    struct state accepted;
};
struct row {
    uint32_t visit, phase, deferred, sequence, error, epoch, launch_beam, anchor, mi_mask;
    uint32_t first_token, second_token, ready_at_receive, surface_hash, guard_errors, pixel_errors;
    struct bracket event[EVENTS], last_nonterminal;
    struct state state[STATES], pre_dp;
    struct irq irq[IRQS];
    struct field field[FIELDS];
    struct offer offer[OFFERS];
};
struct vi_mailbox_backlog_report {
    uint32_t magic, version, ready, error, tv, count, start, ends[OFFERS], list_hash;
    uint32_t yield_pc, done_pc, color, scan;
    struct row rows[VISITS * PHASES * ARMS];
};
#define report (*(struct vi_mailbox_backlog_report *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof report <= ACCU_probe_packet_BYTES, "Probe packet scratch capacity");
_Static_assert(sizeof(struct row) == 896 && sizeof report == 7228, "USB backlog report layout");

struct observer {
    struct row *row;
    uint32_t epoch, last_mi, next_sample, fields, vi_token;
    bool owner, graphics_token;
};

static void fence(void)
{
    __asm__ volatile("sync" ::: "memory");
}

static uint32_t now(const struct observer *o)
{
    return TICKS_READ() - o->epoch;
}

static bool wait_line(unsigned line)
{
    const uint32_t until = TICKS_READ();
    do {
        if ((vi[4] & 0x3fe) == line)
            return true;
    } while (TICKS_READ() - until < TICKS_FROM_MS(40));
    return false;
}

static bool quiet(void)
{
    if ((*sp & 0xf) != 1 || (dp[STATUS] & DPC_ACTIVE) || ((*pi | *si) & 3) ||
        ai[1] || (ai[3] & 0x80000000))
        return false;

    /* Same idle AI preparation as the VI mailbox deadline fixture. */
    ai[4] = 0x5f0;
    ai[2] = 1;
    const uint32_t start = TICKS_READ();
    while (ai[3] & 0xc0000000) {
        if (TICKS_READ() - start >= TICKS_FROM_MS(10)) {
            ai[2] = 0;
            return false;
        }
    }
    ai[2] = 0;
    ai[3] = 0;
    return true;
}

static uint32_t hash(uint32_t previous, uint32_t value)
{
    return (previous ^ value) * 16777619u;
}

static void emit(unsigned *index, uint32_t hi, uint32_t lo)
{
    commands[(*index)++] = (uint64_t)hi << 32 | lo;
    report.list_hash = hash(hash(report.list_hash, hi), lo);
}

static void prepare(void)
{
    unsigned index = 0;
    report.start = PhysicalAddr(commands);
    report.color = PhysicalAddr(image + GUARDS);
    report.scan = PhysicalAddr(scan);
    report.list_hash = 2166136261u;
    emit(&index, 0xe7000000, 0);
    emit(&index, 0xff100000 | (WIDTH - 1), report.color);
    emit(&index, 0xed000000, (WIDTH * 4 << 12) | HEIGHT * 4);
    emit(&index, 0xef300000, 0);
    emit(&index, 0xf7000000, MAIN_COLOR * 0x10001u);

    for (unsigned i = 1; i <= DRAW_COUNT; ++i) {
        emit(&index, 0xf6000000 | (317 * 4 << 12) | 62 * 4, 0);
        if (i == 2 || i == 4)
            report.ends[i / 2 - 1] = report.start + index * sizeof *commands;
    }
    for (unsigned i = 0; i < PADDING; ++i)
        emit(&index, 0, 0);
    emit(&index, 0xe7000000, 0);
    emit(&index, 0xf7000000, MARKER_COLOR * 0x10001u);
    emit(&index, 0xf6000000 | (4 << 12) | 63 * 4, 63 * 4);
    emit(&index, 0xe9000000, 0);
    report.ends[2] = report.start + index * sizeof *commands;
    report.yield_pc = (tutorial_yield_pc - tutorial_producer) * 4;
    report.done_pc = (tutorial_done_pc - tutorial_producer) * 4;

    data_cache_hit_writeback(commands, sizeof commands);
    for (unsigned i = 0; i < WIDTH * SCAN_HEIGHT; ++i)
        scan[i] = BG;
    data_cache_hit_writeback(scan, sizeof scan);
    for (unsigned i = 0; i < tutorial_producer_end - tutorial_producer; ++i)
        imem[i] = tutorial_producer[i];
    dmem[0] = report.start;
    for (unsigned i = 0; i < OFFERS; ++i)
        dmem[i + 1] = report.ends[i];
    dp[STATUS] = 0x15;
    fence();
}

static struct state snapshot(const struct observer *o)
{
    struct state s;
    s.tick.lo = now(o);
    s.raw_before = *mi;
    s.start = dp[START];
    s.end = dp[END];
    s.current = dp[CURRENT];
    s.status = dp[STATUS];
    s.sp = *sp;
    s.issued = dmem[4];
    s.beam = vi[4];
    s.raw_after = *mi;
    s.tick.hi = now(o);
    return s;
}

static void record_progress(struct row *r, const struct state *s)
{
    for (unsigned i = 0; i < OFFERS; ++i) {
        struct offer *const offer = &r->offer[i];
        if (s->issued < 2 * i + 1)
            offer->before = s->tick;
        if (s->issued >= 2 * i + 2 && !offer->issued.hi)
            offer->issued = s->tick;
        if (s->issued >= 2 * i + 1 && s->start == report.start && s->end == report.ends[i] &&
            !(s->status & PENDING) && !offer->accepted.tick.hi)
            offer->accepted = *s;
    }

    if (!r->state[TERMINAL].tick.hi) {
        if (s->issued >= 5 && s->current == report.ends[2] && s->end == report.ends[2] &&
            !(s->status & PENDING))
            r->state[TERMINAL] = *s;
        else
            r->last_nonterminal = s->tick;
    }
}

static void command_sp(const struct observer *o, struct bracket *time, uint32_t command)
{
    time->lo = now(o);
    *sp = command;
    fence();
    time->hi = now(o);
}

static void service(struct observer *o)
{
    struct row *const r = o->row;
    const uint32_t lo = now(o);
    const uint32_t raw = *mi;
    const struct bracket edge = {o->last_mi, now(o)};
    o->last_mi = lo;

    if ((raw & MI_VI) && o->fields == 1)
        r->state[SECOND_VI] = snapshot(o);

    if (raw & MI_SP) {
        struct irq *const irq = &r->irq[r->event[RESUME].hi ? RAW_FINAL_SP : RAW_YIELD];
        irq->raw = edge;
        irq->mi = raw;
        irq->status = *sp;
        irq->pc = *pc;
        irq->ack.lo = now(o);
        *sp = SP_WSTATUS_CLEAR_INTR;
        fence();
        irq->after_ack = *mi;
        irq->ack.hi = now(o);
    }

    if ((raw & MI_DP) && !r->irq[RAW_DP].raw.hi) {
        struct irq *const irq = &r->irq[RAW_DP];
        irq->raw = edge;
        irq->mi = raw;
        r->pre_dp = snapshot(o);
        record_progress(r, &r->pre_dp);
        irq->status = r->pre_dp.status;
        irq->ack.lo = now(o);
        *mi_mode = 0x800;
        fence();
        irq->after_ack = *mi;
        irq->ack.hi = now(o);
    }

    if ((raw & MI_VI) && o->fields < FIELDS) {
        struct field *const f = &r->field[o->fields++];
        f->raw = edge;
        f->mi = raw;
        f->beam = vi[4];
        f->waiting = r->event[GFX_TAKE].hi == 0 && r->state[RECEIVE].tick.hi && !o->graphics_token;
        f->owner = o->owner;
        f->graphics_depth = o->graphics_token;
        f->ack.lo = now(o);
        vi[4] = 0;
        fence();
        f->after_ack = *mi;
        f->ack.hi = now(o);
        f->post.lo = now(o);
        f->before = o->vi_token;

        if (!o->vi_token)
            f->offered = o->vi_token = o->fields;
        f->after = o->vi_token;
        f->post.hi = now(o);
    }
    if (o->owner && r->irq[RAW_DP].ack.hi && r->irq[RAW_FINAL_SP].ack.hi) {
        r->event[GFX_POST].lo = now(o);
        o->graphics_token = true;
        o->owner = false;
        r->event[GFX_POST].hi = now(o);
    }
}

/* Consuming the mailbox frees space for another retrace. Keep the token value to
 * tell which publication survived the RSP backlog. */
static unsigned take_vi(struct observer *o, struct bracket *time)
{
    time->lo = now(o);
    const unsigned token = o->vi_token;
    o->vi_token = 0;
    time->hi = now(o);
    return token;
}

static void check_surface(struct row *r)
{
    const volatile uint16_t *const pixels = UncachedAddr(image + GUARDS);
    r->surface_hash = 2166136261u;
    for (unsigned y = 0; y < HEIGHT; ++y)
        for (unsigned x = 0; x < WIDTH; ++x) {
            const uint16_t observed = pixels[y * WIDTH + x];
            const uint16_t expected = y < 63 && x < 318 ? MAIN_COLOR :
                                      y == 63 && x < 2 ? MARKER_COLOR : BG;
            r->surface_hash = hash(r->surface_hash, observed);
            r->pixel_errors += observed != expected;
        }

    for (int i = 0; i < GUARDS; ++i)
        r->guard_errors += pixels[i - GUARDS] != GUARD || pixels[WIDTH * HEIGHT + i] != GUARD;
}

static bool trial(struct row *r)
{
    volatile uint16_t *const pixels = UncachedAddr(image);
    for (unsigned i = 0; i < WIDTH * HEIGHT + 2 * GUARDS; ++i)
        pixels[i] = i >= GUARDS && i < WIDTH * HEIGHT + GUARDS ? BG : GUARD;
    dmem[4] = 0;
    *sp = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR |
          SP_WSTATUS_CLEAR_SIG0 | SP_WSTATUS_CLEAR_SIG1 | SP_WSTATUS_CLEAR_SIG2 |
          SP_WSTATUS_CLEAR_SIG3 | SP_WSTATUS_CLEAR_SSTEP;
    *pc = 0;
    fence();

    if (!wait_line(190) || !wait_line(192))
        return false;
    vi[4] = 0;
    fence();
    r->epoch = TICKS_READ();
    r->launch_beam = vi[4];
    r->mi_mask = *mi_mask;
    struct observer o = {.row = r, .epoch = r->epoch};
    const unsigned release_at = releases[r->phase];

    const unsigned release = SP_WSTATUS_CLEAR_HALT | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_SET_INTR_BREAK;

    while (now(&o) < TICKS_FROM_MS(85)) {
        service(&o);
        if (!o.fields)
            continue;
        r->anchor = r->field[0].raw.hi;
        const uint32_t tick = now(&o) - r->anchor;
        if (!r->event[RELEASE].hi && tick >= release_at) {
            r->state[BEFORE_RELEASE] = snapshot(&o);
            record_progress(r, &r->state[BEFORE_RELEASE]);
            o.owner = true;
            command_sp(&o, &r->event[RELEASE], release);
        }

        if (!r->event[REQUEST].hi && tick >= release_at + YIELD_AT)
            command_sp(&o, &r->event[REQUEST], SP_WSTATUS_SET_SIG0);
        if (!r->event[RESUME].hi && r->irq[RAW_YIELD].ack.hi && tick >= release_at + RESUME_AT) {
            r->state[BEFORE_RESUME] = snapshot(&o);
            record_progress(r, &r->state[BEFORE_RESUME]);
            command_sp(&o, &r->event[RESUME], release | SP_WSTATUS_CLEAR_SIG0 | SP_WSTATUS_CLEAR_SIG1);
        }
        if (!r->event[FINAL_GATE].hi && r->event[RESUME].hi &&
            (r->deferred ? o.fields >= 2 && now(&o) >= r->field[1].post.hi + LATE_GATE
                         : tick >= release_at + EARLY_GATE))
            command_sp(&o, &r->event[FINAL_GATE], SP_WSTATUS_SET_SIG3);

        if (!r->state[RECEIVE].tick.hi && tick >= RECEIVE_AT) {
            r->state[RECEIVE] = snapshot(&o);
            r->ready_at_receive = o.graphics_token;
        }
        if (r->state[RECEIVE].tick.hi && o.graphics_token) {
            r->event[GFX_TAKE].lo = now(&o);
            o.graphics_token = false;
            r->event[GFX_TAKE].hi = now(&o);
            r->first_token = take_vi(&o, &r->event[FIRST_TAKE]);
        }

        if (r->first_token && !r->second_token && o.vi_token)
            r->second_token = take_vi(&o, &r->event[SECOND_TAKE]);

        if (r->event[RELEASE].hi && !r->state[TERMINAL].tick.hi && now(&o) >= o.next_sample) {
            const struct state s = snapshot(&o);
            record_progress(r, &s);
            o.next_sample = s.tick.lo + STEP;
        }
        if (r->second_token && o.fields == FIELDS && r->event[GFX_TAKE].hi) {
            r->state[SETTLED] = snapshot(&o);
            check_surface(r);
            return true;
        }

        const uint32_t start = now(&o);
        while (now(&o) - start < 128) {}
    }
    return false;
}

static bool ordered(struct bracket a, struct bracket b)
{
    return a.lo && a.lo <= a.hi && a.hi <= b.lo && b.lo <= b.hi;
}

__attribute__((cold, noinline)) static unsigned score_row(const struct row *r)
{
    const struct bracket *const e = r->event;
    const struct state *const s = r->state;
    const struct field *const fields = r->field;
    const uint32_t end = report.ends[OFFERS - 1];
    const uint32_t cut_end = r->deferred ? report.ends[1] : end;
    unsigned failed = 0;
    if (r->pixel_errors || r->guard_errors)
        failed |= BAD_RENDER;

    if ((r->launch_beam & 0x3fe) != 192 || (r->mi_mask & (MI_SP | MI_VI | MI_DP)) != (MI_SP | MI_VI | MI_DP) ||
        e[RELEASE].lo - r->anchor < releases[r->phase] || s[RECEIVE].tick.lo - r->anchor < RECEIVE_AT ||
        (s[BEFORE_RELEASE].status & DPC_ACTIVE))
        failed |= BAD_SETUP;

    const struct irq *const yield = &r->irq[RAW_YIELD], *const done = &r->irq[RAW_FINAL_SP];
    if (!(yield->mi & MI_SP) || (yield->after_ack & MI_SP) || yield->pc != report.yield_pc ||
        (yield->status & 0x34f) != 0x143 || yield->raw.hi < e[REQUEST].lo ||
        !ordered(yield->raw, yield->ack) || !ordered(yield->ack, e[RESUME]) ||
        !(done->mi & MI_SP) || (done->after_ack & MI_SP) || done->pc != report.done_pc ||
        (done->status & 0x34f) != 0x243 || done->raw.hi < e[FINAL_GATE].lo ||
        !ordered(done->raw, done->ack) || !ordered(done->ack, e[GFX_POST]) ||
        !ordered(e[RELEASE], e[REQUEST]) || !ordered(e[RESUME], e[FINAL_GATE]))
        failed |= BAD_SP;

    for (unsigned i = 0; i < OFFERS; ++i) {
        const struct offer *const o = &r->offer[i];
        const struct state *const a = &o->accepted;
        if (!ordered(o->before, o->issued) || !a->tick.hi || a->start != report.start ||
            a->end != report.ends[i] || (a->status & PENDING) || a->issued < 2 * i + 1)
            failed |= BAD_OFFER;
    }
    if (s[BEFORE_RESUME].start != report.start || s[BEFORE_RESUME].end != report.ends[0] ||
        (s[BEFORE_RESUME].status & PENDING) ||
        (r->deferred ? !ordered(fields[1].post, e[FINAL_GATE]) : !ordered(e[FINAL_GATE], s[RECEIVE].tick)))
        failed |= BAD_OFFER;

    const unsigned cuts[] = {RECEIVE, SECOND_VI};
    for (unsigned i = 0; i < sizeof cuts / sizeof *cuts; ++i) {
        const struct state *const cut = &s[cuts[i]];
        if (cut->start != report.start || cut->end != cut_end || (cut->status & PENDING) ||
            cut->issued != (r->deferred ? 4 : 6))
            failed |= BAD_OFFER;
    }

    const struct irq *const dp_irq = &r->irq[RAW_DP];
    if (!(dp_irq->mi & MI_DP) || (dp_irq->after_ack & MI_DP) ||
        !ordered(dp_irq->raw, dp_irq->ack) || !ordered(dp_irq->ack, e[GFX_POST]) ||
        s[TERMINAL].current != end || r->pre_dp.current != end || s[SETTLED].current != end ||
        (s[SETTLED].raw_after & (MI_DP | MI_SP)) || (s[SETTLED].status & DPC_ACTIVE))
        failed |= BAD_DP;
    if (!ordered(e[GFX_POST], e[GFX_TAKE]) || !ordered(s[RECEIVE].tick, e[GFX_TAKE]) ||
        !ordered(e[GFX_TAKE], e[FIRST_TAKE]) || !ordered(e[FIRST_TAKE], e[SECOND_TAKE]))
        failed |= BAD_QUEUE;

    for (unsigned i = 0; i < FIELDS; ++i) {
        const struct field *const f = fields + i;
        const unsigned token = f->before ? 0 : i + 1;
        if (!(f->mi & MI_VI) || (f->after_ack & MI_VI) || !ordered(f->raw, f->ack) ||
            !ordered(f->ack, f->post) || f->offered != token || f->after != (f->before ? f->before : token))
            failed |= BAD_QUEUE;
    }
    const struct field *const second = fields + 1;
    if (r->first_token != 1 || (r->second_token != 2 && r->second_token != 3) ||
        second->before != (r->second_token == 3 ? 1 : 0) ||
        second->offered != (r->second_token == 3 ? 0 : 2) ||
        (second->waiting && (!second->owner || second->graphics_depth)))
        failed |= BAD_QUEUE;
    return failed;
}

static void test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    FIXTURE_CLEAR(PROBE_WORKSPACE);

    memset(&report, 0, sizeof report);
    const uint32_t mode[] = {
        0x13016, 0, WIDTH, 2, 0, 0x03e52239, 525, 3093, 0x0c150c15, 0x006c02ec,
        0x002501ff, 0x000e0204, 0x200, 0x400,
    };
    report.magic = MAGIC;
    report.version = 1;
    report.tv = get_tv_type();
    C0_WRITE_STATUS(C0_STATUS() & ~1u);

    if (report.tv != TV_NTSC || !quiet())
        report.error = BAD_SETUP;
    else {
        prepare();
        *mi_mask = 0x882;  /* Set SP, VI and DP masks. CPU IRQ delivery remains masked. */
        vi[0] = 0;
        for (unsigned i = 1; i < sizeof mode / sizeof *mode; ++i)
            if (i != 4)
                vi[i] = mode[i];
        vi[1] = report.scan;
        vi[0] = mode[0];
        fence();
        if (!wait_line(0) || !wait_line(2) || !wait_line(0))
            report.error = BAD_SETUP;

        for (unsigned visit = 0; visit < VISITS && !report.error; ++visit)
            for (unsigned seq = 0; seq < PHASES * ARMS; ++seq) {
                const unsigned slot = visit ? PHASES * ARMS - 1 - seq : seq;
                struct row *const r = &report.rows[visit * PHASES * ARMS + seq];
                r->visit = visit;
                r->phase = slot / ARMS;
                r->deferred = slot % ARMS;
                r->sequence = seq;
                if (!trial(r)) {
                    r->error |= BAD_TIMEOUT;
                    report.error |= r->error;
                    break;
                }
                ++report.count;
            }
    }
    vi[4] = 0;
    *sp = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_INTR_BREAK;
    *mi_mode = 0x800;
    *mi_mask = 0x441;
    fence();

    for (unsigned i = 0; i < report.count; ++i) {
        struct row *const r = &report.rows[i];
        r->error |= score_row(r);
        report.error |= r->error;
    }
    report.ready = 1;
    data_cache_hit_writeback(&report, sizeof report);
    data_cache_hit_writeback(&report, sizeof report);
    accu_probe_capture(PROBE_ID, &report, sizeof report);

    accu_exact(result, report.error, 0);
}
