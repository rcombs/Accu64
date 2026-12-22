#include "si_idle_read_layout.h"
#include "report.h"

#define SIL_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.4.si_idle_read")))

enum {
    SIL_MAGIC = 0x53494c31, /* SIL1 */
    SIL_FIRST = 0xbfc007c0u, SIL_PENULTIMATE = 0xbfc007f8u, SIL_FINAL = 0xbfc007fcu,
    SIL_HISTORY = 0xbfc007c4u, SIL_STATUS = 0xa4800018u,
    SIL_VISITS = 2, SIL_EARLY = 8192, SIL_LATE = 32768,
    SIL_SETUP = 1, SIL_STATE = 2, SIL_TIMEBASE = 4, SIL_VALUE = 8, SIL_CHANGED = 16, SIL_TIMING = 32,
};

enum {
    SIL_IDLE_FIRST, SIL_IDLE_PENULTIMATE, SIL_IDLE_FINAL,
    SIL_READ_FIRST, SIL_READ_PENULTIMATE, SIL_READ_FINAL,
    SIL_ONLY_STATUS, SIL_STATUS_FINAL, SIL_SHORT_GAP, SIL_LONG_GAP, SIL_ARMS,
};
static const struct { uint32_t target, prior, gap; } sil_arms[SIL_ARMS] = {
    [SIL_IDLE_FIRST] = {SIL_FIRST, 0, 0},
    [SIL_IDLE_PENULTIMATE] = {SIL_PENULTIMATE, 0, 0},
    [SIL_IDLE_FINAL] = {SIL_FINAL, 0, 0},
    [SIL_READ_FIRST] = {SIL_FIRST, SIL_HISTORY, 0},
    [SIL_READ_PENULTIMATE] = {SIL_PENULTIMATE, SIL_HISTORY, 0},
    [SIL_READ_FINAL] = {SIL_FINAL, SIL_HISTORY, 0},
    [SIL_ONLY_STATUS] = {SIL_STATUS, 0, 0},
    [SIL_STATUS_FINAL] = {SIL_FINAL, SIL_STATUS, 0},
    [SIL_SHORT_GAP] = {SIL_FINAL, SIL_HISTORY, 256},
    [SIL_LONG_GAP] = {SIL_FINAL, SIL_HISTORY, SIL_EARLY},
};
enum { SIL_ROWS = SIL_VISITS * 2 * SIL_ARMS };

struct sil_trace {
    uint32_t pre_lo, pre_hi, pre_status, pre_mi, quiet_start;
    uint32_t prior_lo, prior_hi, prior_value, read_lo, read_hi, read_value;
    uint32_t post_status, post_mi, post_hi;
};
struct sil_row {
    uint32_t visit, quiet, arm, target, prior, gap, flags;
    struct sil_trace trace;
};
struct sil_packet {
    uint32_t magic, version, flags, completed, expected, stride, tv, code, load_pc;
    uint32_t initial_status, initial_mi, final_status, final_mi;
    uint32_t before[WORDS], after[WORDS];
    struct sil_row rows[SIL_ROWS];
};

extern const uint32_t accu_si_idle_read[], accu_si_idle_read_end[];
typedef void sil_runner(struct sil_trace *, uint32_t, uint32_t, uint32_t);

#define SIL_PACKET (*(struct sil_packet *)(void *)ACCU_SCRATCH(probe_packet))
ACCU_SCRATCH_CHECK(si_stream_code, SIL_CODE_BYTES, 32);
ACCU_SCRATCH_BEFORE(si_stream_code, probe_packet);
_Static_assert(sizeof(struct sil_trace) == SIL_TRACE_BYTES && offsetof(struct sil_trace, read_lo) == SIL_READ_LO &&
               offsetof(struct sil_trace, prior_value) == SIL_PRIOR_VALUE &&
               offsetof(struct sil_trace, post_hi) == SIL_POST_HI &&
               sizeof(struct sil_row) == 84 && offsetof(struct sil_packet, rows) == 180 &&
               sizeof SIL_PACKET <= ACCU_probe_packet_BYTES, "SIL1 sampler and packet layout");

static bool sil_idle(uint32_t status, uint32_t mi)
{
    return !(status & (SI_BUSY | SI_INTERRUPT)) && !(mi & MI_SI);
}

static bool sil_value(const struct sil_packet *p, uint32_t address, uint32_t value)
{
    if (address == SIL_STATUS)
        return sil_idle(value, 0) && !((value ^ p->initial_status) & SI_ERROR);
    if (!address)
        return !value;
    return value == p->before[(address - SIL_FIRST) / 4];
}

static uint32_t sil_check(const struct sil_packet *p, const struct sil_row *r)
{
    const struct sil_trace *t = &r->trace;
    uint32_t flags = 0;
    if (!sil_idle(t->pre_status, t->pre_mi))
        return SIL_SETUP;
    if (!sil_idle(t->post_status, t->post_mi) ||
        (((t->pre_status ^ p->initial_status) | (t->post_status ^ p->initial_status)) & SI_ERROR))
        flags |= SIL_STATE;
    const uint32_t age = t->prior_lo - t->quiet_start;
    const uint32_t spacing = t->read_lo - t->prior_hi;
    if (t->quiet_start - t->pre_hi > 128 || age < r->quiet || age - r->quiet > 12 ||
        t->prior_hi - t->prior_lo > 4096 || spacing < r->gap || spacing - r->gap > 12 ||
        t->read_hi - t->read_lo > 4096 || t->post_hi - t->read_hi > 128)
        flags |= SIL_TIMEBASE;
    if (!sil_value(p, r->prior, t->prior_value) || !sil_value(p, r->target, t->read_value))
        flags |= SIL_VALUE;
    return flags;
}

static SIL_CODE void sil_score(struct accu_result *result, const struct sil_packet *p)
{
    /* Separate the settled serial transfer from the direct-read
       recovery window. Allow the asynchronous service phase and the
       one-Count uncertainty of the CPU stamps within each condition. */
    enum { SETTLED_LOW = 940, SETTLED_HIGH = 1090, STATUS_LOW = 12, STATUS_HIGH = 14 };
    for (unsigned group = 0; group < SIL_ROWS / SIL_ARMS; ++group) {
        int32_t interval[SIL_ARMS] = {0};
        int32_t from_prior[SIL_ARMS] = {0};
        for (unsigned i = 0; i < SIL_ARMS; ++i) {
            const struct sil_row *const r = &p->rows[group * SIL_ARMS + i];
            const struct sil_trace *t = &r->trace;
            const int32_t prior = t->prior_hi - t->prior_lo;
            if (r->prior == SIL_HISTORY)
                accu_timing_check(result, prior, SETTLED_LOW, SETTLED_HIGH);
            else if (r->prior == SIL_STATUS)
                accu_timing_check(result, prior, STATUS_LOW, STATUS_HIGH);
            else
                accu_timing_check(result, prior, 1, 2);

            const int32_t age = t->read_lo - t->prior_hi;
            if (!r->gap)
                accu_timing_check(result, age, 1, 2);
            const int32_t count = t->read_hi - t->read_lo;
            interval[r->arm] = count;
            from_prior[r->arm] = age + count;
            if (r->arm == SIL_ONLY_STATUS)
                accu_timing_check(result, count, STATUS_LOW, STATUS_HIGH);
            else if (r->prior == SIL_HISTORY && (r->gap < SIL_EARLY))
                accu_timing_check(result, from_prior[r->arm], 1460, 1560);
            else
                accu_timing_check(result, count, SETTLED_LOW, SETTLED_HIGH);
        }

        for (unsigned i = 0; i < 3; ++i)
            accu_timing_check(result, interval[SIL_READ_FIRST + i] - interval[SIL_IDLE_FIRST + i], 395, 600);
        accu_timing_check(result, interval[SIL_IDLE_FINAL] - interval[SIL_IDLE_FIRST], -120, 120);
        accu_timing_check(result, interval[SIL_IDLE_FINAL] - interval[SIL_IDLE_PENULTIMATE], -120, 120);
        accu_timing_check(result, interval[SIL_READ_FINAL] - interval[SIL_READ_FIRST], -120, 120);
        accu_timing_check(result, interval[SIL_READ_FINAL] - interval[SIL_READ_PENULTIMATE], -120, 120);
        accu_timing_check(result, interval[SIL_STATUS_FINAL] - interval[SIL_IDLE_FINAL], -120, 120);
        accu_timing_check(result, interval[SIL_LONG_GAP] - interval[SIL_IDLE_FINAL], -120, 120);
        /* The short gap absorbs part of the wait. Compare the two
           final-word returns from their predecessor's closing stamp. */
        accu_timing_check(result, from_prior[SIL_SHORT_GAP] - from_prior[SIL_READ_FINAL], -64, 64);
    }
}

static SIL_CODE void si_idle_read_scope(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    struct sil_packet *const p = &SIL_PACKET;
    *p = (struct sil_packet){
        .magic = SIL_MAGIC, .version = 2, .expected = SIL_ROWS, .stride = sizeof(struct sil_row),
        .tv = TV_NTSC, .code = SIL_RUNNER, .load_pc = SIL_RUNNER + SIL_TARGET_OFF + 4,
        .initial_status = si[SI_STATUS], .initial_mi = *mi_irq,
    };
    const size_t bytes = (accu_si_idle_read_end - accu_si_idle_read) * sizeof(uint32_t);
    if (!sil_idle(p->initial_status, p->initial_mi) || bytes > SIL_CODE_BYTES) {
        p->flags = SIL_SETUP;
    } else {
        for (unsigned i = 0; i < WORDS; ++i)
            p->before[i] = pif_ram[i];
        accu_install_code(ACCU_SCRATCH(si_stream_code), accu_si_idle_read, bytes);
        const unsigned cells = 2 * SIL_ARMS;
        for (unsigned i = 0; i < SIL_ROWS; ++i) {
            const unsigned visit = i / cells, slot = i % cells;
            const unsigned cell = visit ? cells - 1 - slot : slot;
            const unsigned arm = cell % SIL_ARMS;
            struct sil_row *const r = &p->rows[p->completed++];
            *r = (struct sil_row){.visit = visit, .quiet = cell < SIL_ARMS ? SIL_EARLY : SIL_LATE,
                                  .arm = arm, .target = sil_arms[arm].target, .prior = sil_arms[arm].prior,
                                  .gap = sil_arms[arm].gap};
            ((sil_runner *)ACCU_SCRATCH(si_stream_code))(&r->trace, r->target, r->prior, r->gap << 16 | r->quiet);
            r->flags = sil_check(p, r);
            p->flags |= r->flags;
            if (r->flags & (SIL_SETUP | SIL_STATE))
                break;
        }
        p->final_status = si[SI_STATUS];
        p->final_mi = *mi_irq;
        if (!sil_idle(p->final_status, p->final_mi) ||
            ((p->final_status ^ p->initial_status) & SI_ERROR)) {
            p->flags |= SIL_STATE;
        } else {
            for (unsigned i = 0; i < WORDS; ++i) {
                p->after[i] = pif_ram[i];
                if (p->after[i] != p->before[i])
                    p->flags |= SIL_CHANGED;
            }
            p->final_status = si[SI_STATUS];
            p->final_mi = *mi_irq;
            if (!sil_idle(p->final_status, p->final_mi) ||
                ((p->final_status ^ p->initial_status) & SI_ERROR))
                p->flags |= SIL_STATE;
        }
    }
    accu_exact(result, p->flags, 0);
    if (!p->flags) {
        sil_score(result, p);
        if (accu_has_timing(result) && accu_outside(result))
            p->flags |= SIL_TIMING;
    }
    accu_probe_capture(SI_COMPLETION_OWNER, p,
                       offsetof(struct sil_packet, rows) + p->completed * sizeof(struct sil_row));
}

#undef SIL_CODE
