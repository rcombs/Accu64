#include "si_neutral_turn_layout.h"

#define SNW_TEXT __attribute__((noipa, section(".text.accu64.after_scopes.final.99.si_neutral_turn")))
#define SNW_DATA __attribute__((section(".rodata.accu64.after_scopes.final.99.si_neutral_turn")))

enum {
    SNW_MAGIC = 0x534e5731, /* SNW1 */
    SNW_TURNS = 4, SNW_POLLS = 2, SNW_IDLE_READS = 2, SNW_HISTORIES = 2,
};
static const uint8_t snw_phases[] SNW_DATA = {0, 1, 24, 25, 48, 49, 72, 73};
static const uint16_t snw_delays[] SNW_DATA = {64, 144, 480, 864, 960, 1056, 1152, 1248,
                                             1792, 1920, 2048, 2112, 4096};
static const uint32_t snw_words[] SNW_DATA = {0x3748ba00, 0x51d6a700};
enum {
    SNW_PHASES = sizeof snw_phases / sizeof *snw_phases,
    SNW_DELAYS = sizeof snw_delays / sizeof *snw_delays,
    SNW_CELLS = SNW_TURNS * SNW_DELAYS + SNW_POLLS + SNW_IDLE_READS,
    SNW_ROWS = SNW_HISTORIES * SNW_PHASES * SNW_CELLS,
    SNW_PENULTIMATE = WORDS - 2,
};

struct snw_trace {
    uint32_t write, read, age, gap, posted;
    uint32_t reference[3], offer[3], store_close[3], read_open[3], read_close[3];
    uint32_t reference_value, read_value, pre_status, pre_mi;
    uint32_t post[5], first[3], busy[2], idle[3], irq[3], irq_low[2];
};
struct snw_row {
    uint32_t history, phase, arm, gap, flags, ri_before, ri_after;
    struct snw_trace trace;
    uint32_t done_status, done_mi, ack_status, ack_mi, words[2];
};
struct snw_packet {
    uint32_t magic, version, stride, complete, expected, flags, elapsed, profile;
    uint32_t origin, code, store_pc, read_pc, initial_status, initial_mi, restored;
    uint32_t saved[WORDS];
    struct snw_row row[SNW_ROWS];
};

extern const uint32_t snw_image[], snw_end[], snw_store[], snw_read[];
typedef unsigned snw_worker(volatile struct snw_trace *);

_Static_assert(sizeof(struct snw_trace) == SNW_TRACE_BYTES &&
               offsetof(struct snw_trace, reference) == SNW_REFERENCE &&
               offsetof(struct snw_trace, read_close) == SNW_READ_CLOSE &&
               offsetof(struct snw_trace, first) == SNW_FIRST &&
               offsetof(struct snw_trace, irq_low) == SNW_IRQ_LOW &&
               sizeof(struct snw_row) == 220 && offsetof(struct snw_packet, row) == 124 &&
               sizeof(struct snw_packet) + 64 <= ACCU_probe_packet_BYTES &&
               PWC_CODE_BYTES <= ACCU_si_stream_code_BYTES, "SNW1 sampler and capture layout");

static SNW_TEXT uint32_t snw_seed(unsigned word)
{
    if (word >= SNW_PENULTIMATE)
        return snw_words[word - SNW_PENULTIMATE];
    return word == 2 ? SI_POSTED_GUARD : packet_word(word);
}

static SNW_TEXT bool snw_load(bool posted)
{
    const size_t bytes = (snw_end - snw_image) * sizeof(*snw_image);
    if (bytes > PWC_CODE_BYTES)
        return false;
    uint32_t image[PWC_CODE_BYTES / 4];
    memcpy(image, snw_image, bytes);
    if (!posted)
        image[snw_store - snw_image] = 0;
    accu_install_code((void *)PWC_CODE, image, bytes);
    return true;
}

static SNW_TEXT unsigned snw_check(const volatile struct snw_row *r, uint32_t error)
{
    const volatile struct snw_trace *const t = &r->trace;
    const unsigned written = (t->write - (uintptr_t)pif_ram) / 4;
    const unsigned read = (t->read - (uintptr_t)pif_ram) / 4;
    const uint32_t watched = SI_BUSY | SI_ERROR | SI_INTERRUPT;
    const uint32_t pending = t->posted ? SI_INTERRUPT : 0;
    const uint32_t mi = t->posted ? MI_SI : 0;
    unsigned bad = 0;
    const uint32_t age = 2 * (t->offer[0] - t->reference[0]) +
                         (t->offer[1] - t->offer[0]) - (t->reference[1] - t->reference[0]);
    const unsigned stamps = t->read ? 5 : 3;
    const volatile uint32_t *const times[] = {t->reference, t->offer, t->store_close, t->read_open, t->read_close};
    for (unsigned i = 0; i < stamps; ++i)
        if (times[i][1] - times[i][0] - 1 > 1 || times[i][2] - times[i][0] != 3)
            bad |= OWNER_TIMING;
    if (age != t->age || t->store_close[0] - t->offer[2] > 128 ||
        t->idle[2] - t->offer[0] > 8192 || t->irq[2] - t->offer[0] > 8192)
        bad |= OWNER_TIMING;
    if (t->read &&
        (t->read_open[0] - t->offer[0] != r->gap ||
         t->read_open[1] - t->read_open[0] != t->offer[1] - t->offer[0] ||
         t->read_close[0] - t->read_open[2] > 8192 ||
         t->post[0] - t->read_close[2] > 8 || t->post[4] - t->post[0] > 128))
        bad |= OWNER_TIMING;

    if ((t->pre_status & watched) != error || (t->pre_mi & MI_SI) ||
        (t->first[1] & SI_ERROR) != error || (t->idle[1] & (SI_BUSY | SI_ERROR)) != error ||
        (t->irq[1] & MI_SI) != mi || (r->done_status & watched) != (error | pending) ||
        (r->done_mi & MI_SI) != mi || (r->ack_status & watched) != error || (r->ack_mi & MI_SI) ||
        (t->read && ((t->post[1] & watched) != (error | pending) || (t->post[3] & MI_SI) != mi)) ||
        (!t->read && !(t->first[1] & 2)))
        bad |= OWNER_DIRECT;

    if (t->reference_value != SI_POSTED_GUARD)
        bad |= OWNER_WORDS;
    if (t->read && t->read_value != (t->posted && read == written ? 0 : snw_seed(read)))
        bad |= OWNER_WORDS;
    /* The first measured LW opens at +64 Count. At this aperture and
       later, the offer retains its destination in both crossovers. */
    for (unsigned i = 0; i < 2; ++i)
        if (r->words[i] != (t->posted && written == SNW_PENULTIMATE + i ? 0 : snw_words[i]))
            bad |= OWNER_WORDS;
    if (!(r->ri_before & OWNER_RI_ENABLE) || ((r->ri_before ^ r->ri_after) & ~OWNER_RI_BANK))
        bad |= OWNER_SETUP;
    return bad;
}

/* Half-Count endpoints in CPU clocks relative to the offer's first tap.
   The fixed SW or LW is one instruction after the third tap. */
static int snw_ticks(const volatile uint32_t stamp[3], const volatile uint32_t base[3])
{
    return 2 * (int32_t)(stamp[0] - base[0]) +
           (int)(stamp[1] - stamp[0]) - (int)(base[1] - base[0]);
}

static int snw_poll_bound(const volatile struct snw_trace *t, bool idle)
{
    const uint32_t stamp = idle ? t->idle[2] : t->busy[0];
    return 2 * (int32_t)(stamp - t->offer[0]) - (int)(t->offer[1] - t->offer[0] - 1) + idle;
}

static const volatile struct snw_trace *snw_poll_at(const volatile struct snw_packet *p, unsigned history,
                                                    unsigned target, unsigned phase)
{
    const unsigned i = (history * SNW_CELLS + SNW_TURNS * SNW_DELAYS + target) * SNW_PHASES + phase;
    return &p->row[p->profile == SNW_FORWARD ? i : SNW_ROWS - 1 - i].trace;
}

static SNW_TEXT void snw_score(struct accu_result *result, const volatile struct snw_packet *p)
{
    for (unsigned i = 0; i < SNW_ROWS; ++i) {
        const unsigned cell = p->profile == SNW_FORWARD ? i : SNW_ROWS - 1 - i;
        const volatile struct snw_row *const r = &p->row[i];
        const volatile struct snw_trace *const t = &r->trace;
        const unsigned phase = cell % SNW_PHASES;
        if (t->read) {
            /* PWC1 qualifies a three-CPU-clock dependent-use skew.
               Apply it to the exact 48-Count return grid. */
            const int period = 2 * SIR_PERIOD;
            const int remainder = snw_ticks(t->read_close, t->reference) % period;
            const int residual = remainder < period / 2 ? remainder : remainder - period;
            accu_timing_in_range(residual, -PWC_CLOSE_SKEW, PWC_CLOSE_SKEW);
        }
        if (!t->posted)
            continue;
        if (!t->read) {
            if (r->history) {
                const volatile struct snw_trace *const quiet = snw_poll_at(p, 0, r->arm - SNW_TURNS, phase);
                const int excess = snw_poll_bound(t, false) - snw_poll_bound(quiet, true);
                accu_timing_at_least(excess, 2 * SIR_PERIOD);
            }
            continue;
        }
        const volatile struct snw_trace *const poll = snw_poll_at(p, r->history, r->arm / 2, phase);
        const int issue = snw_ticks(t->read_open, t->offer) + 7;
        const int returned = snw_ticks(t->read_close, t->offer);
        if (r->gap <= 480) {
            accu_timing_at_least(snw_poll_bound(poll, false) - issue, 1);
            accu_timing_at_least(returned - snw_poll_bound(poll, true), 1);
        } else if (r->gap == snw_delays[SNW_DELAYS - 1]) {
            accu_timing_at_least(issue - snw_poll_bound(poll, true), 1);
        }
    }
}

static SNW_TEXT void snw_trial(volatile struct snw_row *r, unsigned position, uint32_t error)
{
    const unsigned slot = position % (SNW_PHASES * SNW_CELLS);
    const unsigned cell = slot / SNW_PHASES;
    const bool turn = cell < SNW_TURNS * SNW_DELAYS;
    const unsigned arm = turn ? cell / SNW_DELAYS : SNW_TURNS + cell - SNW_TURNS * SNW_DELAYS;
    const bool read = arm < SNW_TURNS || arm >= SNW_TURNS + SNW_POLLS;
    const bool posted = arm < SNW_TURNS + SNW_POLLS;
    const unsigned w = turn ? arm / 2 : arm % 2;
    const unsigned q = arm % 2;
    volatile uint32_t *const seed = uncached_scratch()->packet;
    for (unsigned i = 0; i < WORDS; ++i)
        seed[i] = snw_seed(i);
    r->history = position / (SNW_PHASES * SNW_CELLS);
    r->phase = snw_phases[slot % SNW_PHASES];
    r->arm = arm;
    r->gap = turn ? snw_delays[cell % SNW_DELAYS] : read ? snw_delays[SNW_DELAYS - 1] : 0;
    r->trace.write = (uintptr_t)(pif_ram + SNW_PENULTIMATE + w);
    r->trace.read = read ? (uintptr_t)(pif_ram + SNW_PENULTIMATE + q) : 0;
    r->trace.age = 2 * (r->history ? PWC_READ_AGE : PWC_QUIET_AGE) + r->phase;
    r->trace.gap = r->gap;
    r->trace.posted = posted;
    if (!upload_packet()) {
        r->flags = OWNER_SETUP;
        return;
    }
    volatile const uint32_t *const ri = (void *)0xa4700010u;
    r->ri_before = *ri;
    if (((snw_worker *)PWC_CODE)(&r->trace)) {
        r->flags = OWNER_DIRECT;
        return;
    }
    r->ri_after = *ri;
    r->done_status = si[SI_STATUS];
    r->done_mi = *mi_irq;
    if (!(r->done_status & SI_BUSY)) {
        if (posted)
            acknowledge();
        for (unsigned i = 0; i < WORDS; ++i) {
            const uint32_t word = pif_ram[i];
            if (i < SNW_PENULTIMATE) {
                if (word != snw_seed(i))
                    r->flags |= OWNER_WORDS;
            } else {
                r->words[i - SNW_PENULTIMATE] = word;
            }
        }
    }
    r->ack_status = si[SI_STATUS];
    r->ack_mi = *mi_irq;
    r->flags |= snw_check(r, error);
}

static SNW_TEXT void snw_release(void)
{
    accu_probe_restore_video();
    release_control_si();
}

static SNW_TEXT void snw_finish(struct accu_result *result)
{
    volatile struct snw_packet *const p = UncachedAddr(ACCU_SCRATCH(probe_packet));
    const uint32_t watched = SI_BUSY | SI_ERROR | SI_INTERRUPT;
    if ((si[SI_STATUS] & watched) != (p->initial_status & SI_ERROR) || (*mi_irq & MI_SI) ||
        si[SI_DRAM] != saved_dram || ((*mi_mask & MI_SI) != 0) != saved_mask)
        p->flags |= OWNER_WR64B;
    if (!p->flags && p->complete == SNW_ROWS)
        snw_score(result, p);
    accu_probe_capture(SI_COMPLETION_OWNER, ACCU_SCRATCH(probe_packet),
                       offsetof(struct snw_packet, row) + p->complete * p->stride);
    accu_exact(result, p->flags, 0);
}

static SNW_TEXT void si_neutral_word_turn(struct accu_result *result, unsigned profile)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    if (!claim_si(result))
        return;
    accu_probe_save_video();
    accu_on_cleanup(snw_release);
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    volatile struct snw_packet *const p = UncachedAddr(ACCU_SCRATCH(probe_packet));
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(probe_packet), sizeof *p);
    memset((void *)p, 0, sizeof *p);
    const uint32_t start = count_now();
    p->magic = SNW_MAGIC;
    p->version = 2;
    p->stride = sizeof p->row[0];
    p->profile = profile;
    p->expected = SNW_ROWS;
    p->code = PWC_CODE;
    p->store_pc = PWC_CODE + 4 * (snw_store - snw_image);
    p->read_pc = PWC_CODE + 4 * (snw_read - snw_image);
    p->initial_status = si[SI_STATUS];
    p->initial_mi = *mi_irq;
    for (unsigned i = 0; i < WORDS; ++i)
        p->saved[i] = uncached_scratch()->saved[i];
    uint32_t origin;
    if (!accu_probe_quiet_ntsc_video() || !accu_rdp_entry_phase(&origin)) {
        p->flags = OWNER_SETUP;
    } else {
        p->origin = origin;
        unsigned installed = 2;
        for (unsigned i = 0; i < SNW_ROWS; ++i) {
            const unsigned position = profile == SNW_FORWARD ? i : SNW_ROWS - 1 - i;
            const bool posted = position % (SNW_PHASES * SNW_CELLS) <
                                SNW_PHASES * (SNW_CELLS - SNW_IDLE_READS);
            if (installed != posted && !snw_load(posted)) {
                p->flags |= OWNER_SETUP;
                break;
            }
            installed = posted;
            volatile struct snw_row *const r = &p->row[p->complete++];
            snw_trial(r, position, p->initial_status & SI_ERROR);
            p->flags |= r->flags;
            if (r->flags & (OWNER_SETUP | OWNER_DIRECT))
                break;
        }
    }
    p->restored = restore_control_packet();
    if (!p->restored)
        p->flags |= OWNER_WR64B;
    p->elapsed = count_now() - start;
    accu_after_cleanup(snw_finish);
}

#undef SNW_TEXT
#undef SNW_DATA
