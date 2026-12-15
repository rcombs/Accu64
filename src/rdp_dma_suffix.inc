#include "memory_map.h"
#include "rdp_dma_suffix_layout.h"
#include "scratch_code.h"

#define SUFFIX_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.3.rdp_dma_suffix")))

enum {
    SUFFIX_MAGIC = 0x44535331, /* DSS1 */
    SUFFIX_VI_MAGIC = 0x44535332, /* DSS2 */
    SUFFIX_RETAINED_MAGIC = 0x44535333, /* DSS3 */
    SUFFIX_CLOSE_MAGIC = 0x44534131, /* DSA1 */
    SUFFIX_DELAY = 800, SUFFIX_EMPTY_V = 0x03ff0000,
    SUFFIX_VISIBLE_V = 0x002501ff, SUFFIX_VISIBLE_H = 0x006c02ec,
    SUFFIX_SCAN_WIDTH = 320, SUFFIX_SCAN_HEIGHT = 240,
    SUFFIX_VISITS = 2, SUFFIX_PLACEHOLDER = 0x1c8846b3, SUFFIX_PIPE_SYNC = 0xe7000000,
    SUFFIX_BAD_EVENTS = 1 << 7,
    SUFFIX_BAD_HISTORY = 1 << 8,
    SUFFIX_BAD_CONTRAST = 1 << 9,
    SUFFIX_CLOSE_LINE = 400, SUFFIX_CLOSE_AGE = 2420, SUFFIX_REWRITE_AGE = 64,
    SUFFIX_TOGGLE_AGE = 768, SUFFIX_TOGGLE_HOLD = 6144,
};
enum { SUFFIX_STOPPED, SUFFIX_CLOSED, SUFFIX_SCANNING, SUFFIX_VIDEO_STATES };
enum {
    SUFFIX_SETTLED_VISIBLE, SUFFIX_SETTLED_CLOSED, SUFFIX_LATE_CLOSE, SUFFIX_LATE_RESET,
    SUFFIX_RETAINED_STATES,
};
enum { SUFFIX_SP, SUFFIX_END, SUFFIX_CURRENT, SUFFIX_WORD, SUFFIX_OBSERVERS, SUFFIX_ARMS = 2 * SUFFIX_OBSERVERS };

struct suffix_bracket { uint32_t lo, hi; };
struct suffix_tap { uint32_t previous, lo, value, hi; };
struct suffix_trace {
    uint32_t deadline, address, mask, stop;
    struct suffix_bracket release;
    struct suffix_tap initial;
    uint32_t used, hit, step;
    struct suffix_tap change[SUFFIX_TRACE_CAPACITY];
};
struct suffix_trial {
    uint32_t visit, dma, observer, flags;
    struct suffix_bracket edge;
    uint32_t line, vi_control, h_start, v_start, beam_after;
    uint32_t initial[2], final[2];
    struct state pre, terminal;
    uint32_t pc, sp_ack, dp_ack, corrupt;
    struct suffix_trace trace;
};
struct suffix_video_trial {
    struct suffix_trial trial;
    uint32_t mode, origin, width, x_scale, y_scale, word_wait;
    uint32_t ri_before, ri_after, ai_before, ai_after, ai_status_before, ai_status_after;
};
struct suffix_vi_write {
    uint32_t lo, hi, ordered, value, beam, h_start;
};
struct suffix_beam_write {
    struct suffix_bracket edge;
    struct suffix_vi_write write;
};
struct suffix_retained_trial {
    struct suffix_video_trial video;
    uint32_t initial_h_start;
    struct suffix_beam_write close, rewrite;
    struct suffix_vi_write disable, restore;
};
enum { CLOSE_REWRITE, CLOSE_RESET, CLOSE_NO_REWRITE };
struct suffix_close_plan { uint32_t before, after, age, control; };
enum { SUFFIX_CLOSE_STATES = 18, SUFFIX_CLOSE_REWRITE_LINE = 402, SUFFIX_CLOSE_REWRITE_AGE = 512 };
struct suffix_header {
    uint32_t magic, stride, total, complete, flags, dmem_bus, imem_bus, old_bus, new_bus, code;
    uint32_t imem_pc, dmem_pc, write_pc, empty_pc, first_pc, release_delay;
    uint32_t short_imem, short_dmem;
};

#define suffix_live (*(struct suffix_trace *)ACCU_SCRATCH(rdp_suffix_plan))
#define suffix_donor ACCU_SCRATCH_ARRAY(rdp_suffix_donor, uint32_t)
#define suffix_scan ACCU_SCRATCH_ARRAY(rdp_suffix_scan, uint16_t)

enum {
    SUFFIX_LEGACY_TOTAL = SUFFIX_VISITS * SUFFIX_ARMS,
    SUFFIX_VIDEO_TOTAL = SUFFIX_LEGACY_TOTAL * SUFFIX_VIDEO_STATES,
    SUFFIX_RETAINED_TOTAL = SUFFIX_LEGACY_TOTAL * SUFFIX_RETAINED_STATES,
    SUFFIX_CLOSE_TOTAL = SUFFIX_VISITS * 2 * SUFFIX_CLOSE_STATES,
};

ACCU_SCRATCH_CHECK(rdp_suffix_code, 0x400, 32);
ACCU_SCRATCH_CHECK(rdp_suffix_plan, 0x400, 16);
ACCU_SCRATCH_CHECK(rdp_suffix_donor, SUFFIX_DMEM_BYTES, 64);
ACCU_SCRATCH_BEFORE(rdp_suffix_code, rdp_suffix_plan);
ACCU_SCRATCH_BEFORE(rdp_suffix_plan, rdp_suffix_donor);
ACCU_SCRATCH_CHECK(rdp_suffix_vi_report, 0xa000, 16);
ACCU_SCRATCH_CHECK(rdp_suffix_retained_report, 0x10000, 16);
ACCU_SCRATCH_CHECK(rdp_suffix_scan, SUFFIX_SCAN_WIDTH * SUFFIX_SCAN_HEIGHT * sizeof(uint16_t), 64);
ACCU_SCRATCH_BEFORE(rdp_suffix_scan, probe_packet);
ACCU_SCRATCH_BEFORE(rdp_suffix_donor, rdp_suffix_vi_report);
ACCU_SCRATCH_BEFORE(rdp_suffix_donor, rdp_suffix_retained_report);
_Static_assert(ACCU_rdp_suffix_vi_report_OFFSET + ACCU_rdp_suffix_vi_report_BYTES <=
               ACCU_probe_packet_OFFSET + ACCU_probe_packet_BYTES &&
               sizeof(struct suffix_header) + SUFFIX_VIDEO_TOTAL * sizeof(struct suffix_video_trial) <=
               ACCU_rdp_suffix_vi_report_BYTES, "Video suffix packet fits past the observer");
_Static_assert(ACCU_rdp_suffix_retained_report_OFFSET + ACCU_rdp_suffix_retained_report_BYTES <=
               ACCU_probe_packet_OFFSET + ACCU_probe_packet_BYTES &&
               sizeof(struct suffix_header) + SUFFIX_RETAINED_TOTAL * sizeof(struct suffix_retained_trial) <=
               ACCU_rdp_suffix_retained_report_BYTES && sizeof(struct suffix_retained_trial) == 900 &&
               offsetof(struct suffix_vi_write, ordered) == 8 &&
               offsetof(struct suffix_beam_write, write.ordered) == 16, "Retained scanout RAW layout");
_Static_assert(sizeof(struct suffix_header) + SUFFIX_CLOSE_TOTAL * sizeof(struct suffix_retained_trial) <=
               ACCU_rdp_suffix_retained_report_BYTES, "Close sweep packet fits retained history scratch");
_Static_assert(ACCU_probe_packet_OFFSET + sizeof(struct suffix_header) +
               SUFFIX_LEGACY_TOTAL * sizeof(struct suffix_trial) <= ACCU_rdp_suffix_code_OFFSET &&
               sizeof suffix_live <= ACCU_rdp_suffix_plan_BYTES &&
               ACCU_rdp_suffix_donor_OFFSET + ACCU_rdp_suffix_donor_BYTES <=
               ACCU_probe_packet_OFFSET + ACCU_probe_packet_BYTES, "Suffix scratch layout");
_Static_assert(offsetof(struct suffix_trace, release) == SUFFIX_RELEASE &&
               offsetof(struct suffix_trace, initial) == SUFFIX_INITIAL &&
               offsetof(struct suffix_trace, used) == SUFFIX_USED &&
               offsetof(struct suffix_trace, hit) == SUFFIX_HITS &&
               offsetof(struct suffix_trace, step) == SUFFIX_STEP &&
               offsetof(struct suffix_trace, change) == SUFFIX_TRACE &&
               sizeof(struct suffix_tap) == 16 && sizeof(struct suffix_trial) == 736 &&
               sizeof(struct suffix_header) == 72 && sizeof(struct suffix_video_trial) == 784, "Suffix RAW layout");

extern const uint32_t accu_rsp_suffix[], accu_rsp_suffix_end[], accu_rsp_suffix_break[];
extern const uint32_t accu_rsp_suffix_imem[], accu_rsp_suffix_dmem[], accu_rsp_suffix_write[];
extern const uint32_t accu_rsp_suffix_empty[], accu_rsp_suffix_first[];
extern const uint32_t accu_cpu_suffix[], accu_cpu_suffix_end[];
extern const uint32_t accu_cpu_suffix_word[], accu_cpu_suffix_word_end[];
extern const uint32_t accu_cpu_suffix_word_hook[], accu_cpu_suffix_word_resume[], accu_cpu_suffix_poll[];
extern void accu_suffix_vi_write(volatile uint32_t *reg, uint32_t value, uint32_t deadline,
                                struct suffix_vi_write *stamps);
extern unsigned accu_suffix_vi_edge(volatile uint32_t *vi, uint32_t value, uint32_t age,
                                   struct suffix_beam_write *stamps);

static volatile const uint32_t *const suffix_ri = (void *)0xa4700010u;

static uint32_t suffix_jump(uintptr_t pc)
{
    return 0x08000000 | ((pc >> 2) & 0x03ffffff);
}

SUFFIX_CODE static bool suffix_install_observer(bool word)
{
    const size_t bytes = 4 * ((word ? accu_cpu_suffix_word_end : accu_cpu_suffix_end) - accu_cpu_suffix);
    if (bytes > ACCU_rdp_suffix_code_BYTES)
        return false;
    uint8_t *const code = ACCU_SCRATCH(rdp_suffix_code);
    if (!word) {
        accu_install_code(code, accu_cpu_suffix, bytes);
        return true;
    }
    uint32_t image[ACCU_rdp_suffix_code_BYTES / 4];
    memcpy(image, accu_cpu_suffix, bytes);
    const size_t hook = accu_cpu_suffix_word_hook - accu_cpu_suffix;
    image[hook + 1] = image[hook];
    image[hook] = suffix_jump((uintptr_t)code + 4 * (accu_cpu_suffix_word - accu_cpu_suffix));
    image[accu_cpu_suffix_word_resume - accu_cpu_suffix] =
        suffix_jump((uintptr_t)code + 4 * (accu_cpu_suffix_poll - accu_cpu_suffix));
    accu_install_code(code, image, bytes);
    return true;
}

static uint32_t suffix_pc(const uint32_t *slot)
{
    return (IMEM_LOCAL & 0xfff) + (slot - accu_rsp_suffix) * 4;
}

SUFFIX_CODE static void suffix_install_producer(bool dma)
{
    const size_t words = accu_rsp_suffix_end - accu_rsp_suffix;
    for (unsigned i = 0; i < words; ++i)
        imem_source[i] = accu_rsp_suffix[i];
    if (!dma) {
        imem_source[accu_rsp_suffix_imem - accu_rsp_suffix] = 0;
        imem_source[accu_rsp_suffix_dmem - accu_rsp_suffix] = 0;
    }
    data_cache_hit_writeback(imem_source, words * 4);
}

SUFFIX_CODE static bool suffix_events(const struct suffix_trial *r)
{
    const struct suffix_trace *const s = &r->trace;
    if (!s->hit || !s->used || s->used > SUFFIX_TRACE_CAPACITY)
        return false;

    if (r->observer == SUFFIX_WORD)
        return s->initial.value == 0 && s->used == 1 && s->change[0].value == SUFFIX_PIPE_SYNC;

    if (r->observer == SUFFIX_SP) {
        const unsigned masks[] = {SP_STATUS_SIG4, SP_STATUS_SIG5, SP_STATUS_SIG6, SP_STATUS_SIG7,
                                  SP_STATUS_SIG7 | SP_STATUS_SIG0, SP_STATUS_SIG7 | SP_STATUS_SIG1};
        unsigned phase = 0;
        if ((s->initial.value & 0x7fcf) != (SP_STATUS_HALTED | SP_STATUS_INTERRUPT_ON_BREAK))
            return false;
        for (unsigned i = 0; i < s->used; ++i) {
            const uint32_t status = s->change[i].value;
            while (phase < sizeof masks / sizeof *masks &&
                   (status & masks[phase]) == (phase < 4 ? masks[phase] : SP_STATUS_SIG7))
                ++phase;
        }
        return phase == sizeof masks / sizeof *masks;
    }

    const uint32_t base = bus(commands), end = base + sizeof commands;
    if (s->initial.value != bus(prior) + sizeof prior)
        return false;
    unsigned phase = 0;
    for (unsigned i = 0; i < s->used; ++i) {
        const uint32_t value = s->change[i].value;
        if (value < base || value > end || (value & 7))
            return false;
        if (phase == 0 && value == base)
            phase = 1;
        if (phase == 1 && value == base + 8)
            phase = 2;
    }
    /* Empty and +8 must both be witnessed by END. CURRENT is permitted
       to advance before its first read and retains the actual sample. */
    return r->observer == SUFFIX_CURRENT || phase == 2;
}

SUFFIX_CODE static unsigned suffix_payload(bool dma)
{
    unsigned errors = dmem[OUTPUT_MARK / 4] != PRODUCER_MARK;
    for (unsigned i = 0; i < DMEM_BYTES / 4; ++i)
        errors += dmem[i] != dmem_source[i];
    for (unsigned i = 0; i < (IMEM_LOCAL & 0xfff) / 4; ++i)
        errors += imem[i] != bootstrap[i];
    for (unsigned i = 0; i < IMEM_LONG / 4; ++i) {
        const unsigned local = i + (IMEM_LOCAL & 0xfff) / 4;
        const unsigned short_word = local - (SUFFIX_IMEM_LOCAL & 0xfff) / 4;
        const uint32_t expected = dma && short_word < SUFFIX_IMEM_BYTES / 4 ?
            imem_source[SUFFIX_IMEM_SOURCE_OFFSET / 4 + short_word] : imem_source[i];
        errors += imem[local] != expected;
    }
    for (unsigned i = 0; i < SUFFIX_DMEM_BYTES / 4; ++i) {
        const uint32_t source = suffix_donor[i];
        errors += dmem[SUFFIX_DMEM_LOCAL / 4 + i] != (dma || i < 2 ? source : ~source);
    }
    errors += dmem[SUFFIX_DMEM_LOCAL / 4 - 1] != guard_local ||
              dmem[(SUFFIX_DMEM_LOCAL + SUFFIX_DMEM_BYTES) / 4] != guard_local;
    volatile const uint32_t *const list = UncachedAddr(commands), *const f = UncachedAddr(frame);
    for (unsigned i = 0; i < sizeof commands / sizeof *commands; ++i)
        errors += list[i] != (i == 0 ? SUFFIX_PIPE_SYNC : i == sizeof commands / 4 - 2 ? 0xe9000000u : 0);
    for (unsigned i = 0; i < 16; ++i)
        errors += (f[i] != frame_guard) + (f[16 + WIDTH * HEIGHT / 2 + i] != frame_guard);
    errors += (f[16 + 3 * WIDTH / 2 + 4] != rgba_red) + (f[16 + 60 * WIDTH / 2 + 60] != rgba_red);
    return errors;
}

SUFFIX_CODE static bool suffix_video_prepare(unsigned mode)
{
    uint32_t lo, hi;
    /* Disabling the pixel type clears inherited horizontal scanout
       state. Then cross an empty field before programming the gates. */
    vi[0] = 0;
    vi[9] = 0;
    vi[10] = SUFFIX_EMPTY_V;
    sync_bus();
    vi[0] = VI_CONTROL;
    sync_bus();
    if (!wait_beam(522, &lo, &hi) || !wait_beam(2, &lo, &hi) || !wait_beam(522, &lo, &hi))
        return false;
    vi[10] = mode == SUFFIX_STOPPED ? SUFFIX_EMPTY_V : SUFFIX_VISIBLE_V;
    vi[9] = mode == SUFFIX_SCANNING ? SUFFIX_VISIBLE_H : 0;
    sync_bus();
    return true;
}

static void suffix_history_echo(struct suffix_vi_write *s, unsigned reg)
{
    s->value = vi[reg];
    s->beam = vi[4];
    s->h_start = vi[9];
}

static bool suffix_history_event(const struct suffix_vi_write *s, uint32_t deadline,
                                 uint32_t value, uint32_t h_start)
{
    return s->lo - deadline <= 24 && s->hi - s->lo <= 128 && s->ordered - s->hi <= 128 &&
           s->value == value && s->h_start == h_start;
}

static bool suffix_long_events(const struct suffix_trace *trace)
{
    /* The first observation of each cumulative signal must occupy a
       distinct slot to give the long DMAs independent duration brackets. */
    unsigned next = SP_STATUS_SIG0;
    for (unsigned i = 0; i < trace->used && i < SUFFIX_TRACE_CAPACITY; ++i) {
        if ((trace->change[i].value & (next | next << 1)) == next) {
            next <<= 1;
            if (next == SP_STATUS_SIG4)
                return true;
        }
    }
    return false;
}

static struct suffix_bracket suffix_event(const struct suffix_trace *trace, uint32_t value, uint32_t mask)
{
    for (unsigned i = 0; i < trace->used && i < SUFFIX_TRACE_CAPACITY; ++i) {
        const struct suffix_tap *const tap = &trace->change[i];
        if ((tap->value & mask) == value) {
            const uint32_t previous = (int32_t)(tap->previous - trace->release.lo) < 0 ?
                trace->release.lo : tap->previous;
            return (struct suffix_bracket){previous, tap->hi};
        }
    }
    return (struct suffix_bracket){trace->release.lo, trace->release.lo};
}

SUFFIX_CODE static unsigned suffix_retained_contrasts(const struct suffix_retained_trial *trials)
{
    for (unsigned visit = 0; visit < SUFFIX_VISITS; ++visit) {
        for (unsigned dma = 0; dma < 2; ++dma) {
            for (unsigned observer = SUFFIX_SP; observer <= SUFFIX_END; ++observer) {
                struct suffix_bracket intervals[SUFFIX_RETAINED_STATES];
                int32_t earliest = 0, latest = INT32_MAX;
                for (unsigned mode = 0; mode < SUFFIX_RETAINED_STATES; ++mode) {
                    const unsigned key = (2 * observer + dma) * SUFFIX_RETAINED_STATES + mode;
                    const unsigned slot = visit ? SUFFIX_RETAINED_TOTAL - 1 - key : key;
                    const struct suffix_trial *const r = &trials[slot].video.trial;
                    if (r->flags)
                        return r->flags | SUFFIX_BAD_EVENTS;
                    const struct suffix_trace *const trace = &r->trace;
                    const int32_t lo = trace->release.lo - r->edge.hi;
                    const int32_t hi = trace->release.hi - r->edge.lo;
                    if (lo > earliest)
                        earliest = lo;
                    if (hi < latest)
                        latest = hi;
                    const struct suffix_bracket start = observer == SUFFIX_SP ?
                        suffix_event(trace, SP_STATUS_SIG2, SP_STATUS_SIG2) : trace->release;
                    const struct suffix_bracket finish = observer == SUFFIX_SP ?
                        suffix_event(trace, SP_STATUS_SIG3, SP_STATUS_SIG3) :
                        suffix_event(trace, bus(commands), UINT32_MAX);
                    if ((int32_t)(finish.lo - start.hi) <= 0)
                        return SUFFIX_BAD_EVENTS;
                    intervals[mode] = (struct suffix_bracket){finish.lo - start.hi, finish.hi - start.lo};
                }
                if (earliest > latest)
                    return BAD_BEAM;
                const struct suffix_bracket visible = intervals[SUFFIX_SETTLED_VISIBLE];
                const struct suffix_bracket late = intervals[SUFFIX_LATE_CLOSE];
                const struct suffix_bracket closed = intervals[SUFFIX_SETTLED_CLOSED];
                const struct suffix_bracket reset = intervals[SUFFIX_LATE_RESET];
                if (!accu_timing_at_least((int32_t)visible.lo - (int32_t)closed.hi, 1) ||
                    !accu_timing_at_least((int32_t)visible.lo - (int32_t)reset.hi, 1) ||
                    !accu_timing_at_least((int32_t)late.lo - (int32_t)closed.hi, 1) ||
                    !accu_timing_at_least((int32_t)late.lo - (int32_t)reset.hi, 1))
                    return SUFFIX_BAD_CONTRAST;
            }
        }
    }
    return 0;
}

SUFFIX_CODE static bool suffix_retained_prepare(struct suffix_retained_trial *r)
{
    const unsigned mode = r->video.mode;
    const uint32_t earlier = mode == SUFFIX_SETTLED_CLOSED ? 0 : SUFFIX_VISIBLE_H;
    const uint32_t later = mode == SUFFIX_SETTLED_VISIBLE ? SUFFIX_VISIBLE_H : 0;
    const uint32_t disabled = mode == SUFFIX_LATE_RESET ? VI_CONTROL & ~3u : VI_CONTROL;
    if (!suffix_video_prepare(earlier ? SUFFIX_SCANNING : SUFFIX_CLOSED))
        return false;
    r->initial_h_start = vi[9];
    if (!accu_suffix_vi_edge(vi, later, SUFFIX_CLOSE_AGE, &r->close))
        return false;
    suffix_history_echo(&r->close.write, 9);
    /* Leave line 400 before looking for its next crossing. */
    uint32_t lo, hi;
    if (!wait_beam(522, &lo, &hi) || !accu_suffix_vi_edge(vi, later, SUFFIX_REWRITE_AGE, &r->rewrite))
        return false;
    suffix_history_echo(&r->rewrite.write, 9);
    const uint32_t next = r->rewrite.edge.hi;
    const uint32_t disable = next + SUFFIX_TOGGLE_AGE, restore = disable + SUFFIX_TOGGLE_HOLD;
    accu_suffix_vi_write(vi, mode == SUFFIX_LATE_RESET ? disabled : UINT32_MAX, disable, &r->disable);
    suffix_history_echo(&r->disable, 0);
    accu_suffix_vi_write(vi, mode == SUFFIX_LATE_RESET ? VI_CONTROL : UINT32_MAX, restore, &r->restore);
    suffix_history_echo(&r->restore, 0);
    if (r->initial_h_start != earlier || r->close.edge.hi - r->close.edge.lo > 128 ||
        r->rewrite.edge.hi - r->rewrite.edge.lo > 128 || next - r->close.edge.hi < 740000 ||
        next - r->close.edge.hi > 820000 || (r->close.write.beam & 0x3fe) != SUFFIX_CLOSE_LINE ||
        (r->rewrite.write.beam & 0x3fe) != SUFFIX_CLOSE_LINE ||
        !suffix_history_event(&r->close.write, r->close.edge.hi + SUFFIX_CLOSE_AGE, later, later) ||
        !suffix_history_event(&r->rewrite.write, next + SUFFIX_REWRITE_AGE, later, later) ||
        !suffix_history_event(&r->disable, disable, disabled, later) ||
        !suffix_history_event(&r->restore, restore, VI_CONTROL, later) ||
        r->restore.lo - r->disable.ordered < 6000)
        r->video.trial.flags |= SUFFIX_BAD_HISTORY;
    return true;
}

#include "rdp_dma_close_aperture.inc"

SUFFIX_CODE static bool suffix_run(struct suffix_trial *r, struct suffix_video_trial *video,
                                   struct suffix_retained_trial *retained,
                                   const struct suffix_close_plan *close_plan)
{
    const uint32_t base = bus(commands), end = base + sizeof commands;
    volatile uint32_t *const list = UncachedAddr(commands);

    suffix_install_producer(r->dma);
    stage(IMEM_LONG);
    sp[4] = SP_WSTATUS_CLEAR_SIG4 | SP_WSTATUS_CLEAR_SIG5 | SP_WSTATUS_CLEAR_SIG6 | SP_WSTATUS_CLEAR_SIG7;
    dmem[SUFFIX_IMEM_INPUT / 4] = bus(imem_source) + SUFFIX_IMEM_SOURCE_OFFSET;
    dmem[SUFFIX_DMEM_INPUT / 4] = bus(suffix_donor);
    for (unsigned i = 0; i < SUFFIX_DMEM_BYTES / 4; ++i) {
        const uint32_t word = suffix_donor[i];
        dmem[SUFFIX_DMEM_LOCAL / 4 + i] = r->dma || i >= 2 ? ~word : word;
    }
    dmem[SUFFIX_DMEM_LOCAL / 4 - 1] = guard_local;
    dmem[(SUFFIX_DMEM_LOCAL + SUFFIX_DMEM_BYTES) / 4] = guard_local;
    list[0] = 0;
    list[1] = SUFFIX_PLACEHOLDER;
    sync_bus();

    struct trial old = {0};
    if (!submit_prior(&old, 0) || !drain_prior(&old)) {
        r->flags = BAD_OLD;
        return false;
    }

    const uint32_t address[] = {(uintptr_t)(sp + 4), (uintptr_t)(dp + 1), (uintptr_t)(dp + 2),
                                (uintptr_t)list};
    const uint32_t stop[] = {SP_STATUS_HALTED | SP_STATUS_BROKE, end, end, SUFFIX_PIPE_SYNC};
    memset(&suffix_live, 0, sizeof suffix_live);
    suffix_live.address = address[r->observer];
    suffix_live.stop = stop[r->observer];
    suffix_live.mask = r->observer == SUFFIX_SP ? stop[SUFFIX_SP] : ~0u;
    suffix_live.step = r->observer == SUFFIX_WORD ? (video ? SUFFIX_WORD_STEP : 64) : 0;
    r->initial[0] = list[0];
    r->initial[1] = list[1];
    r->pre = sample(0);
    uint32_t lo, hi;
    bool ready;
    if (video) {
        ready = close_plan ? suffix_close_prepare(retained, close_plan) :
                retained ? suffix_retained_prepare(retained) : suffix_video_prepare(video->mode);
        video->origin = vi[1];
        video->width = vi[2];
        video->x_scale = vi[12];
        video->y_scale = vi[13];
        video->ri_before = *suffix_ri;
        video->ai_before = ai[1];
        video->ai_status_before = ai[3];
    } else {
        vi[0] = VI_CONTROL;
        sync_bus();
        ready = wait_beam(522, &lo, &hi);
    }
    if (!ready || !wait_beam(ANCHOR, &r->edge.lo, &r->edge.hi)) {
        r->flags = retained && !ready ? SUFFIX_BAD_HISTORY : BAD_BEAM;
        return false;
    }
    r->line = vi[4];
    const bool stopped = !video || (!retained && video->mode == SUFFIX_STOPPED);
    if (stopped)
        vi[0] = 0;
    sync_bus();
    r->vi_control = vi[0];
    r->h_start = vi[9];
    r->v_start = vi[10];
    suffix_live.deadline = r->edge.hi + SUFFIX_DELAY;
    ((void (*)(struct suffix_trace *))ACCU_SCRATCH(rdp_suffix_code))(&suffix_live);
    r->trace = suffix_live;
    r->beam_after = vi[4];

    const bool scanning = video && video->mode == (retained ? SUFFIX_SETTLED_VISIBLE : SUFFIX_SCANNING);
    const uint32_t expected_h = close_plan ? close_plan->after : scanning ? SUFFIX_VISIBLE_H : 0;
    if ((r->line & 0x3fe) != ANCHOR || r->vi_control != (stopped ? 0 : VI_CONTROL) ||
        r->h_start != expected_h ||
        r->v_start != (stopped ? SUFFIX_EMPTY_V : SUFFIX_VISIBLE_V) ||
        r->trace.release.lo - r->trace.deadline > 128 || r->trace.release.hi - r->trace.release.lo > 128)
        r->flags |= BAD_BEAM;
    if (r->pre.start != bus(prior) || r->pre.end != bus(prior) + sizeof prior ||
        r->pre.current != r->pre.end || r->pre.dp & dp_busy || r->pre.mi & (mi_dp | mi_sp))
        r->flags |= BAD_OLD;
    if (!suffix_events(r) || (retained && r->observer == SUFFIX_SP && !suffix_long_events(&r->trace)))
        r->flags |= SUFFIX_BAD_EVENTS;

    const uint32_t bound = TICKS_READ();
    while ((*mi & (mi_dp | mi_sp)) != (mi_dp | mi_sp)) {
        if (TICKS_READ() - bound >= LIMIT) {
            r->flags |= BAD_TERMINAL;
            return false;
        }
    }
    r->terminal = sample(0);
    r->pc = *pc;
    r->final[0] = list[0];
    r->final[1] = list[1];
    sp[4] = SP_WSTATUS_CLEAR_INTR;
    sync_bus();
    r->sp_ack = *mi;
    *mi_mode = 0x800;
    sync_bus();
    r->dp_ack = *mi;
    if ((r->terminal.sp_after & 0x7fcf) != 0x7e43 || r->terminal.start != base ||
        r->terminal.end != end || r->terminal.current != end || r->terminal.dp & dp_busy ||
        r->terminal.mem != SUFFIX_DMEM_LOCAL + 8 || r->terminal.dram != base + 8 ||
        r->pc != suffix_pc(accu_rsp_suffix_break) + 4 ||
        (r->sp_ack & (mi_sp | mi_dp)) != mi_dp || r->dp_ack & (mi_sp | mi_dp))
        r->flags |= BAD_TERMINAL;
    if (video) {
        video->ri_after = *suffix_ri;
        video->ai_after = ai[1];
        video->ai_status_after = ai[3];
        if (video->origin != bus(suffix_scan) || video->width != SUFFIX_SCAN_WIDTH ||
            video->x_scale != 512 || video->y_scale != 1024)
            r->flags |= BAD_BEAM;
        if (!((video->ri_before & video->ri_after) & 0x20000) ||
            ((video->ri_before ^ video->ri_after) & ~0x10000u) ||
            video->ai_before || video->ai_after ||
            ((video->ai_status_before | video->ai_status_after) & 0xc0000000u))
            r->flags |= BAD_CLAIM;
    }
    r->corrupt = suffix_payload(r->dma);
    if (r->corrupt || r->initial[0] || r->initial[1] != SUFFIX_PLACEHOLDER ||
        r->final[0] != SUFFIX_PIPE_SYNC || r->final[1])
        r->flags |= BAD_PAYLOAD;
    return true;
}

SUFFIX_CODE static void suffix_scope(struct accu_result *result, uint32_t scope)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    disable_interrupts();
    configure_vi();
    vi[10] = SUFFIX_EMPTY_V;
    sync_bus();

    const bool video = scope != ACCU_DMA_START_SUFFIX;
    const bool close_sweep = scope == ACCU_DMA_START_CLOSE_APERTURE;
    const bool retained = scope == ACCU_DMA_START_SUFFIX_RETAINED || close_sweep;
    uint8_t *const packet = retained ? ACCU_SCRATCH(rdp_suffix_retained_report) :
                            video ? ACCU_SCRATCH(rdp_suffix_vi_report) : ACCU_SCRATCH(probe_packet);
    const size_t stride = retained ? sizeof(struct suffix_retained_trial) :
                          video ? sizeof(struct suffix_video_trial) : sizeof(struct suffix_trial);
    const unsigned total = close_sweep ? SUFFIX_CLOSE_TOTAL : retained ? SUFFIX_RETAINED_TOTAL :
                           video ? SUFFIX_VIDEO_TOTAL : SUFFIX_LEGACY_TOTAL;
    const size_t packet_bytes = sizeof(struct suffix_header) + total * stride;
    memset(packet, 0, packet_bytes);
    struct suffix_header *const h = (void *)packet;
    h->magic = close_sweep ? SUFFIX_CLOSE_MAGIC : retained ? SUFFIX_RETAINED_MAGIC :
               video ? SUFFIX_VI_MAGIC : SUFFIX_MAGIC;
    h->stride = stride;
    h->total = total;
    h->dmem_bus = bus(dmem_source);
    h->imem_bus = bus(imem_source);
    h->old_bus = bus(prior);
    h->new_bus = bus(commands);
    h->code = (uintptr_t)ACCU_SCRATCH(rdp_suffix_code);
    h->imem_pc = suffix_pc(accu_rsp_suffix_imem);
    h->dmem_pc = suffix_pc(accu_rsp_suffix_dmem);
    h->write_pc = suffix_pc(accu_rsp_suffix_write);
    h->empty_pc = suffix_pc(accu_rsp_suffix_empty);
    h->first_pc = suffix_pc(accu_rsp_suffix_first);
    h->release_delay = SUFFIX_DELAY;
    h->short_imem = bus(imem_source) + SUFFIX_IMEM_SOURCE_OFFSET;
    h->short_dmem = bus(suffix_donor);
    ai[2] = 1;
    if (!suffix_install_observer(false) || !wait_empty_ai() || (*pi_status & 3) || (*si_status & 3)) {
        h->flags = BAD_CLAIM;
    } else {
        ai[2] = 0;
        dp[3] = 0x15;
        FIXTURE_CLEAR(PROBE_WORKSPACE);
        prepare();
        for (unsigned i = 0; i < SUFFIX_DMEM_BYTES / 4; ++i)
            suffix_donor[i] = 0xb3516237u ^ (0x10017u * i);
        suffix_donor[0] = SUFFIX_PIPE_SYNC;
        suffix_donor[1] = 0;
        data_cache_hit_writeback(suffix_donor, sizeof suffix_donor);
        if (video) {
            for (unsigned i = 0; i < SUFFIX_SCAN_WIDTH * SUFFIX_SCAN_HEIGHT; ++i)
                suffix_scan[i] = (i / SUFFIX_SCAN_WIDTH & 8) ? 0x294b : 0x6319;
            data_cache_hit_writeback(suffix_scan, sizeof suffix_scan);
            vi[0] = 0;
            vi[1] = bus(suffix_scan);
            vi[2] = SUFFIX_SCAN_WIDTH;
            vi[3] = 1023;
            sync_bus();
        }
        for (unsigned i = 0; i < total; ++i) {
            void *const slot = packet + sizeof *h + i * stride;
            struct suffix_trial *const r = slot;
            struct suffix_video_trial *const v = video ? slot : NULL;
            struct suffix_retained_trial *const history = retained ? slot : NULL;
            r->visit = i / (total / SUFFIX_VISITS);
            unsigned key = r->visit ? total - i - 1 : i;
            if (v) {
                const unsigned modes = close_sweep ? SUFFIX_CLOSE_STATES :
                                       retained ? SUFFIX_RETAINED_STATES : SUFFIX_VIDEO_STATES;
                v->mode = key % modes;
                key /= modes;
            }
            r->dma = close_sweep ? 1 : key & 1;
            r->observer = close_sweep ? key : key / 2;
            if (v && r->observer == SUFFIX_WORD)
                v->word_wait = SUFFIX_WORD_WAIT + SUFFIX_WORD_STEP;
            const bool installed = !v || suffix_install_observer(r->observer == SUFFIX_WORD);
            if (!installed)
                r->flags |= BAD_CLAIM;
            const bool complete = installed && suffix_run(r, v, history, close_sweep ? &suffix_close_plans[v->mode] : NULL);
            h->flags |= r->flags;
            ++h->complete;
            if (!complete)
                break;
        }
        if (retained && !h->flags) {
            const void *const rows = packet + sizeof *h;
            h->flags |= close_sweep ? suffix_close_apertures(rows) : suffix_retained_contrasts(rows);
        }
    }
    enable_interrupts();
    const size_t used = close_sweep ? sizeof *h + h->complete * stride : packet_bytes;
    data_cache_hit_writeback(packet, used);
    accu_probe_capture(PROBE_ID, packet, used);
    accu_exact_scored(result, h->flags, SUFFIX_BAD_CONTRAST);
}

#include "rdp_dma_late_refill.inc"

SUFFIX_CODE static void start_profile(struct accu_result *result)
{
    const uint32_t scope = accu_test_argument();
    if (scope == ACCU_DMA_START_CLOSE_APERTURE ||
        scope - ACCU_DMA_START_SUFFIX <= ACCU_DMA_START_SUFFIX_RETAINED - ACCU_DMA_START_SUFFIX)
        suffix_scope(result, scope);
    else if (scope - ACCU_DMA_START_LATE_REFILL <= ACCU_DMA_START_REFILL_SINGLE - ACCU_DMA_START_LATE_REFILL)
        late_refill_scope(result, scope);
    else
        test(result);
}
