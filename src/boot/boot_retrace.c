#include "accu64.h"
#include "boot_probe.h"
#include "probe_capture.h"
#include "rdp/rdp_vi.h"
#include "vi/vi_clock_ratio.h"

#include <rdk.h>
#include <stdint.h>

enum {
    MAGIC = 0x42565231, TRIALS = 3, VI_EVENTS = 4, FIELDS = 14,
    MI_SI = 2, MI_VI = 8, MI_VI_SI_MASK = 0x599,
    VI_LINE = 2, VI_MODE = 0x13016, LIMIT = 2800000, SI_LIMIT = 240000,
};
enum { CONTROL, ORIGIN, WIDTH, INTR, CURRENT, BURST, V_SYNC, H_SYNC,
       LEAP, H_START, V_START, V_BURST, X_SCALE, Y_SCALE };
enum { BAD_IDLE = 1, BAD_PHASE = 2, BAD_SI = 4, BAD_RECEIVE = 8 };

static volatile uint32_t *const vi = (void *)0xa4400000u, *const si = (void *)0xa4800000u;
static volatile uint32_t *const mi = (void *)0xa4300008u;
static volatile const uint32_t *const sp = (void *)0xa4040010u, *const dp = (void *)0xa410000cu;
static volatile const uint32_t *const ai = (void *)0xa4500000u, *const pi = (void *)0xa4600010u;

struct bracket { uint32_t lo, hi; };
struct entry {
    uint32_t lo, hi, current, control, intr, vsync, hsync, burst, leap, mi, cp0_status, metadata;
};
struct sample { struct bracket count; uint32_t beam, mi, token; };
struct vi_event {
    struct bracket raw, ack, post;
    uint32_t beam, mi, after_ack, before, after, posted, dropped, registered;
};
struct si_event { struct bracket issue, raw, ack; uint32_t mi, status, after_ack; };
struct read {
    struct sample request, complete;
    struct si_event wr, rd;
    uint32_t connected;
    uint8_t packet[64];
};
struct receive { struct sample enter, exit; uint32_t token; };
struct trial {
    uint32_t failed, epoch, register_at, request_at, mask, events;
    struct sample inherited, before_enable, after_enable;
    struct bracket enable, registration;
    struct sample line_before, line_after, wrap_before, wrap_after;
    struct read reads[2];
    struct receive takes[2];
    struct vi_event fields[VI_EVENTS];
};

static struct entry capture_elf(void)
{
    enum {
#define BOOT_WORD(slot, name, operation, address) entry_##name = slot,
#include "boot_fields.inc"
#undef BOOT_WORD
    };
    extern volatile uint32_t accu_boot_entry_words[];
    const volatile uint32_t *const w = UncachedAddr(accu_boot_entry_words);
    return (struct entry){
        .lo = w[entry_count_begin], .hi = w[entry_count_end],
        .current = w[entry_vi_current], .control = w[entry_vi_control], .intr = w[entry_vi_intr],
        .vsync = w[entry_vi_v_sync], .hsync = w[entry_vi_h_sync], .burst = w[entry_vi_burst],
        .leap = w[entry_vi_leap], .mi = w[entry_mi_intr], .cp0_status = w[entry_cp0_status],
        .metadata = w[entry_flags_metadata],
    };
}

static _Alignas(64) uint32_t framebuffer[320 * 240 / 2] ACCU_BOOT_PACKET;
static _Alignas(64) uint8_t pif_page[64] ACCU_BOOT_PACKET;
static _Alignas(16) struct {
    uint32_t magic, version, ready, failed, tv, complete;
    struct entry elf;
    uint32_t config[FIELDS];
    struct trial trials[TRIALS];
} report ACCU_BOOT_PACKET;
_Static_assert(sizeof(struct trial) == 852 && sizeof report == 2684, "Retrace USB layout");

struct observer {
    struct trial *trial;
    uint32_t last_vi_clear, last_si_clear, token;
    struct sample last;
    struct si_event *si;
    bool registered;
    bool sdk_vi;
};

enum { PHASE_MAGIC = 0x42504831, PHASE_SHORT_FIELDS = 8, PHASE_FULL_FIELDS = 4352, PHASE_ANCHORS = 12 };
enum { PHASE_SHORT_VERSION = 3, PHASE_FULL_VERSION = 4 };
static const unsigned poll_fields[PHASE_ANCHORS] = {0, 0, 3, 4, 5, 7, 64, 256, 1024, 2048, 4096, 4336};
struct phase_anchor { uint32_t field; struct read transfer; };
static struct phase_report {
    uint32_t magic, version, ready, failed, tv, fields, anchors, irq_line;
    struct entry elf;
    uint32_t epoch;
    struct sample before_enable, after_enable, line_before, line_after, wrap_before, wrap_after;
    struct bracket first_vi, tail_wrap;
    uint32_t first_vi_mi;
    struct phase_anchor anchor[PHASE_ANCHORS];
    uint32_t callbacks[PHASE_FULL_FIELDS];
} phase ACCU_BOOT_PACKET;
_Static_assert(sizeof phase == 19840, "Integrated VI phase USB layout");
static _Alignas(16) uint8_t short_phase[offsetof(struct phase_report, callbacks) +
                                       PHASE_SHORT_FIELDS * sizeof(uint32_t)] ACCU_BOOT_PACKET;
static volatile unsigned callbacks;
static unsigned callback_limit;
static bool cadence_registered;

static void phase_callback(void)
{
    unsigned count = callbacks;
    if (count < callback_limit) {
        phase.callbacks[count] = TICKS_READ() - phase.epoch;
        callbacks = count + 1;
    }
}

static void sync_bus(void)
{
    __asm__ volatile("sync" ::: "memory");
}

static uint32_t now(const struct observer *o)
{
    return TICKS_READ() - o->trial->epoch;
}

static struct sample snapshot(const struct observer *o)
{
    struct sample s;
    s.count.lo = now(o);
    s.beam = vi[CURRENT];
    s.mi = mi[0];
    s.token = o->token;
    s.count.hi = now(o);
    return s;
}

static void service_vi(struct observer *o, struct sample s)
{
    struct trial *t = o->trial;
    struct vi_event *event = t->events < VI_EVENTS ? &t->fields[t->events] : NULL;
    ++t->events;
    const uint32_t begin = now(o);
    vi[CURRENT] = 0;
    sync_bus();
    const uint32_t after_ack = mi[0];

    if (!event)
        return;
    event->raw = (struct bracket){o->last_vi_clear, s.count.hi};
    event->ack = (struct bracket){begin, now(o)};
    event->beam = s.beam;
    event->mi = s.mi;
    event->after_ack = after_ack;
    event->before = o->token;
    event->registered = o->registered;

    if (o->registered) {
        event->post.lo = now(o);
        if (o->token)
            event->dropped = t->events;
        else
            o->token = event->posted = t->events;
        event->post.hi = now(o);
    }
    event->after = o->token;
}

static void service_si(struct observer *o, struct sample s)
{
    struct si_event *const e = o->si;
    e->raw = (struct bracket){o->last_si_clear, s.count.hi};
    e->mi = s.mi;
    e->ack.lo = now(o);
    e->status = si[6];
    si[6] = 0;
    sync_bus();
    e->after_ack = mi[0];
    e->ack.hi = now(o);
    o->si = NULL;
}

static void observe(struct observer *o)
{
    struct trial *t = o->trial;
    const struct sample s = snapshot(o);
    const unsigned from = o->last.beam & 0x3fe, to = s.beam & 0x3fe;
    if (!t->line_after.count.hi && from != to) {
        t->line_before = o->last;
        t->line_after = s;
    }

    if (!t->wrap_after.count.hi && from >= 516 && to <= 4) {
        t->wrap_before = o->last;
        t->wrap_after = s;
    }
    if (!o->sdk_vi) {
        if (s.mi & MI_VI)
            service_vi(o, s);
        else
            o->last_vi_clear = s.count.lo;
    }

    if (s.mi & MI_SI) {
        if (o->si)
            service_si(o, s);
    } else {
        o->last_si_clear = s.count.lo;
    }
    o->last = s;
}

static void wait_until(struct observer *o, uint32_t tick)
{
    while (now(o) < tick)
        observe(o);
}

static bool transfer(struct observer *o, struct si_event *e, unsigned reg)
{
    if ((si[6] & 3) || (mi[0] & MI_SI))
        return false;
    o->si = e;
    si[0] = PhysicalAddr(pif_page);
    sync_bus();
    e->issue.lo = now(o);
    o->last_si_clear = e->issue.lo;
    si[reg] = 0x1fc007c0;
    sync_bus();
    e->issue.hi = now(o);

    while (o->si && now(o) - e->issue.lo < SI_LIMIT)
        observe(o);
    return !o->si && !(e->after_ack & MI_SI);
}

static bool read_controllers(struct observer *o, struct read *r)
{
    r->request = snapshot(o);
    volatile uint8_t *const page = UncachedAddr(pif_page);
    for (unsigned port = 0; port < 4; ++port) {
        unsigned at = 7 * port;
        page[at] = 1;
        page[at + 1] = 4;
        page[at + 2] = 1;

        for (unsigned i = 3; i < 7; ++i)
            page[at + i] = 0xa0 + at + i;
    }
    page[28] = 0xfe;
    for (unsigned i = 29; i < 63; ++i)
        page[i] = 0;
    page[63] = 1;
    sync_bus();
    if (!transfer(o, &r->wr, 4) || !transfer(o, &r->rd, 1))
        return false;
    r->complete = snapshot(o);

    for (unsigned i = 0; i < sizeof r->packet; ++i)
        r->packet[i] = page[i];
    for (unsigned port = 0; port < 4; ++port)
        if (!(r->packet[7 * port + 1] & 0xc0))
            r->connected |= 1 << port;
    if ((r->wr.status & 0x1003) != 0x1000 || (r->rd.status & 0x1003) != 0x1000 ||
        r->packet[28] != 0xfe)
        return false;
    for (unsigned i = 0; i < 28; i += 7)
        if (r->packet[i] != 1 || (r->packet[i + 1] & 0x3f) != 4 || r->packet[i + 2] != 1)
            return false;
    return true;
}

static bool take_vi(struct observer *o, struct receive *r)
{
    r->enter = snapshot(o);
    while (!o->token && now(o) < LIMIT)
        observe(o);
    r->token = o->token;
    o->token = 0;
    r->exit = snapshot(o);
    return r->token != 0;
}

static bool quiet(void)
{
    return (*sp & 0xd) == 1 && !(*dp & 0x742) && !ai[1] &&
           !(ai[3] & 0x80000000u) && !(si[6] & 3) && !(*pi & 3);
}

static bool wait_field(unsigned field)
{
    uint32_t progress = TICKS_READ();
    unsigned seen = callbacks;
    while (seen < field) {
        const unsigned count = callbacks;
        if (count != seen) {
            seen = count;
            progress = TICKS_READ();
        } else if (TICKS_READ() - progress >= LIMIT) {
            return false;
        }
    }
    return true;
}

static void stop_cadence(void)
{
    C0_WRITE_STATUS(C0_STATUS() & ~C0_STATUS_IE);
    if (cadence_registered) {
        set_VI_interrupt(0, VI_LINE);
        unregister_VI_handler(phase_callback);
        cadence_registered = false;
    }
}

static void capture_cadence(struct observer *o, unsigned goal)
{
    const struct trial *const t = o->trial;
    phase.epoch = t->epoch;
    phase.before_enable = t->before_enable;
    phase.after_enable = t->after_enable;
    phase.line_before = t->line_before;
    phase.line_after = t->line_after;
    phase.wrap_before = t->wrap_before;
    phase.wrap_after = t->wrap_after;
    phase.first_vi = t->fields[0].raw;
    phase.first_vi_mi = t->fields[0].mi;
    phase.anchor[0].transfer = t->reads[0];
    phase.anchor[1].transfer = t->reads[1];
    phase.anchors = 2;

    /* Keep this arm's VI running while the SDK handles subsequent edges. */
    o->sdk_vi = true;
    callbacks = 0;
    callback_limit = goal;
    set_SI_interrupt(0);
    cadence_registered = true;
    register_VI_handler(phase_callback);
    set_VI_interrupt(1, VI_LINE);
    C0_WRITE_STATUS(C0_STATUS() | C0_STATUS_IE);
    for (unsigned i = 2; i < PHASE_ANCHORS && poll_fields[i] < goal; ++i) {
        struct phase_anchor *const anchor = &phase.anchor[i];
        anchor->field = poll_fields[i];

        if (!wait_field(anchor->field) || !read_controllers(o, &anchor->transfer)) {
            phase.failed = BAD_SI;
            break;
        }
        ++phase.anchors;
    }
    if (!phase.failed) {
        if (wait_field(goal)) {
            struct sample previous = snapshot(o);
            const uint32_t start = previous.count.lo;
            while (now(o) - start < LIMIT) {
                const struct sample current = snapshot(o);
                if ((previous.beam & 0x3fe) >= 516 && (current.beam & 0x3fe) <= 4) {
                    phase.tail_wrap = (struct bracket){previous.count.lo, current.count.hi};
                    break;
                }
                previous = current;
            }
        }

        if (!phase.tail_wrap.hi)
            phase.failed = BAD_PHASE;
    }
    stop_cadence();
    phase.fields = callbacks;
}

static void run(struct trial *t, unsigned arm, unsigned cadence_fields)
{
    struct observer o = {.trial = t};
    t->epoch = TICKS_READ();
    t->inherited = snapshot(&o);
    t->register_at = arm == 2 ? 24000 : 1024;
    t->request_at = arm == 1 ? 2048 : 260000;
    vi[CONTROL] = 0;
    vi[CURRENT] = 0;
    si[6] = 0;

    for (unsigned i = 1; i < FIELDS; ++i)
        if (i != CURRENT)
            vi[i] = report.config[i];
    mi[1] = MI_VI_SI_MASK;
    sync_bus();
    t->mask = mi[1];
    if (!quiet() || (mi[0] & (MI_SI | MI_VI))) {
        t->failed = BAD_IDLE;
        return;
    }
    t->before_enable = snapshot(&o);
    t->enable.lo = now(&o);
    vi[CONTROL] = report.config[CONTROL];
    sync_bus();
    t->enable.hi = now(&o);
    t->after_enable = snapshot(&o);
    o.last = t->after_enable;
    o.last_vi_clear = t->before_enable.count.lo;
    wait_until(&o, t->enable.hi + t->register_at);
    t->registration.lo = now(&o);
    o.registered = true;
    t->registration.hi = now(&o);
    wait_until(&o, t->enable.hi + t->request_at);

    if (!read_controllers(&o, &t->reads[0])) {
        t->failed = BAD_SI;
        return;
    }
    if (!take_vi(&o, &t->takes[0])) {
        t->failed = BAD_RECEIVE;
        return;
    }
    /* A fixed, small pre-receive CPU interval. No graphics are submitted. */
    wait_until(&o, now(&o) + 4096);
    if (!take_vi(&o, &t->takes[1])) {
        t->failed = BAD_RECEIVE;
        return;
    }
    if (!read_controllers(&o, &t->reads[1])) {
        t->failed = BAD_SI;
        return;
    }

    if (!t->line_after.count.hi || !t->wrap_after.count.hi)
        t->failed = BAD_PHASE;
    if (cadence_fields && !t->failed)
        capture_cadence(&o, cadence_fields);
}

struct retrace_devices {
    uint32_t vi[FIELDS], mask, cpu;
};

static void save_devices(struct retrace_devices *state)
{
    state->cpu = C0_STATUS();
    C0_WRITE_STATUS(state->cpu & ~C0_STATUS_IE);
    for (unsigned i = 0; i < FIELDS; ++i)
        state->vi[i] = vi[i];
    state->mask = mi[1];
}

static void restore_devices(const struct retrace_devices *state)
{
    stop_cadence();
    mi[1] = 0x44;  /* Mask VI and SI while their programmed state is restored. */
    vi[CURRENT] = 0;
    si[6] = 0;
    sync_bus();
    accu_vi_stop_scanout();
    for (unsigned i = 1; i < FIELDS; ++i)
        vi[i] = i == CURRENT ? 0 : state->vi[i];
    vi[CONTROL] = state->vi[CONTROL];
    uint32_t restore_mask = 0;
    for (unsigned i = 0; i < 6; ++i)
        restore_mask |= (state->mask & (1u << i) ? 2u : 1u) << (2 * i);
    mi[1] = restore_mask;
    sync_bus();

    C0_WRITE_STATUS(state->cpu);
}

static void prepare_phase(unsigned version)
{
    phase.magic = PHASE_MAGIC;
    phase.version = version;
    phase.tv = get_tv_type();
    phase.elf = report.elf;
    phase.irq_line = VI_LINE;
}

static struct retrace_devices full_saved;

static void restore_full(void)
{
    restore_devices(&full_saved);
}

/* The full cadence run temporarily owns VI. Collect counter transitions before
 * restoring display state so delays introduced by the menu cannot enter the field
 * measurements. */
void accu_vi_cadence_full(struct accu_result *result)
{
    if (report.tv != TV_NTSC && report.tv != TV_PAL) {
        accu_skip(result, ACCU_SKIP_BOOT_FIXTURE);
        return;
    }
    save_devices(&full_saved);
    accu_on_cleanup(restore_full);
    memset(&phase, 0, sizeof phase);
    prepare_phase(PHASE_FULL_VERSION);

    struct trial trial = {0};
    run(&trial, 0, PHASE_FULL_FIELDS);
    phase.failed |= trial.failed;
    phase.ready = 1;
    data_cache_hit_writeback(&phase, sizeof phase);
    accu_probe_capture(ACCU_VI_CADENCE_FULL, &phase, sizeof phase);
    accu_exact(result, phase.failed, 0);
}

void accu_boot_retrace_capture(void)
{
    report.magic = MAGIC;
    report.version = 1;
    report.elf = capture_elf();
    report.tv = get_tv_type();
    if (report.tv != TV_NTSC && report.tv != TV_PAL) {
        accu_boot_probe_skip(ACCU_BOOT_RETRACE_SI);
        accu_boot_probe_skip(ACCU_BOOT_PHASE);
        return;
    }
    prepare_phase(PHASE_SHORT_VERSION);

    struct retrace_devices inherited;
    save_devices(&inherited);
    /* Both regions run this progressive fixture. Even on the faster PAL
     * video clock a field lasts over 760000 Count ticks. The registration
     * and first read offsets fit within one field on either console. */
    const uint32_t mode[FIELDS] = {
        VI_MODE, PhysicalAddr(framebuffer), 320, VI_LINE, 0, 0x03e52239,
        525, 3093, 0x0c150c15, 0x006c02ec, 0x002501ff, 0x000e0204, 0x200, 0x400,
    };
    memcpy(report.config, mode, sizeof mode);
    for (unsigned arm = 0; arm < TRIALS; ++arm) {
        if (arm) {
            vi[CONTROL] = 0;
            sync_bus();
            const uint32_t start = TICKS_READ();
            while (TICKS_READ() - start < 94000) {}
        }
        run(&report.trials[arm], arm, arm ? 0 : PHASE_SHORT_FIELDS);
        report.failed |= report.trials[arm].failed;
        report.complete += !report.trials[arm].failed;
    }
    restore_devices(&inherited);
    report.ready = 1;

    data_cache_hit_writeback(&report, sizeof report);
    accu_boot_probe_record(ACCU_BOOT_RETRACE_SI, report.failed, &report, sizeof report);
    phase.failed |= report.trials[0].failed;
    phase.ready = 1;
    memcpy(short_phase, &phase, sizeof short_phase);
    data_cache_hit_writeback(short_phase, sizeof short_phase);
    accu_boot_probe_record(ACCU_BOOT_PHASE, phase.failed, short_phase, sizeof short_phase);
}

/* Reuse the cold arm. No extra polls, interrupts or VI configuration during
 * boot. Later full cadence runs replace phase but never report or short_phase. */
void accu_boot_clock_ratio(struct accu_result *out)
{
    if (report.tv != TV_NTSC && report.tv != TV_PAL) {
        accu_skip(out, ACCU_SKIP_TV_REGION);
        return;
    }
    const struct trial *t = &report.trials[0];
    uint32_t failed, fields_seen;
    struct bracket tail;
    memcpy(&failed, short_phase + offsetof(struct phase_report, failed), sizeof failed);
    memcpy(&fields_seen, short_phase + offsetof(struct phase_report, fields), sizeof fields_seen);
    memcpy(&tail, short_phase + offsetof(struct phase_report, tail_wrap), sizeof tail);
    if (!report.ready || failed || fields_seen != PHASE_SHORT_FIELDS ||
        t->failed || t->events < 2 || t->events > VI_EVENTS ||
        !t->wrap_after.count.hi || tail.lo <= t->wrap_after.count.hi || tail.hi < tail.lo) {
        accu_exact(out, 1, 0);
        return;
    }

    /* VI_INTR=2 occurs once per field, just after wrap. Count only the
     * mailbox events after the first wrap, then all eight SDK callbacks.
     * The final wrap closes the field containing the last callback. */
    unsigned fields = PHASE_SHORT_FIELDS;
    for (unsigned i = 0; i < t->events; ++i)
        fields += t->fields[i].ack.lo >= t->wrap_after.count.hi;
    const uint32_t vi_hz = report.tv == TV_PAL ? CLOCK_PAL_HZ : CLOCK_NTSC_HZ;
    clock_ratio(out, vi_hz, fields, tail.lo - t->wrap_after.count.hi - 1,
                tail.hi - t->wrap_before.count.lo + 1);
}
