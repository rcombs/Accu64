#include "probe_capture.h"
#include "probe_devices.h"
#include "rdram_fixtures.h"
#include "scratch_code.h"
#include "sp_absent_mix_layout.h"
#include "sp_ram_turnaround_layout.h"

#include <rdk.h>
#include <stddef.h>

enum {
    SRT_ID = 2503, MAGIC = 0x53525431, /* SRT1 */
    VISITS = 2, ISSUERS = 2, LENGTHS = 2, PEERS = 2, GAPS = 3, ARMS = 6, WORDS = 5,
    CODE_WORDS = SRT_CODE_BYTES / 4, LEAD = 384, ONE_GAP_LEAD = 381,
    REFINED_TRAIN_LEAD = 396, REFINED_ZERO_GAP_LEAD = 399,
    RI_ENABLE = 0x20000, RI_BANK = 0x10000,
    BAD_SETUP = 1, BAD_STATE = 2, BAD_CODE = 4, BAD_VALUE = 8, BAD_EDGE = 16, BAD_TIMING = 32,
};
enum { SHAM, LOAD, STORE, PAIR, STORES, QUARTET };
enum { SHAM_STORE, FIRST_STORE, SHAM_LOAD, SAME_LOAD, OTHER_LOAD, SHAM_TAIL_FIRST, TAIL_FIRST,
       SHAM_TAIL_LAST, TAIL_LAST, MOVE_ALU };

static const unsigned lengths[LENGTHS] = {1, 32};
static const unsigned gaps[GAPS] = {0, 1, SRT_GAP_SLOTS};
static const uintptr_t entries[ISSUERS] = {SRT_DMEM, SRT_IMEM};
static const uint32_t seed[WORDS] = {0x9e6c43a1, 0x11122334, 0x21436587, 0x31425364, 0x481ef57b};
static volatile uint32_t *const data = (void *)SRT_DATA;
static volatile const uint32_t *const sp = (void *)0xa4040000u, *const sp_pc = (void *)0xa4080000u;
static volatile const uint32_t *const dp = (void *)0xa4100000u, *const vi = (void *)0xa4400000u;
static volatile const uint32_t *const ri = (void *)0xa4700000u, *const ai = (void *)0xa4500000u;
static volatile const uint32_t *const mi = (void *)0xa4300000u, *const pi = (void *)0xa4600010u;
static volatile const uint32_t *const si = (void *)0xa4800018u;
extern const uint32_t srt_body[CODE_WORDS], srt_templates[];
extern const uint32_t accu_sp_mix_gate_launch[];
extern const uint32_t srt_phase_launch[];

struct sample { uint32_t open, close, synced, drained, last, mismatch, moved, drain_word; };
struct plan { uint32_t rounds, expected; struct sample sample; uint32_t gate_out; };
struct edge { uint32_t lead, lo, hi, bank; };
struct edge_witness { uint32_t lo, hi, bank; };
struct launch_state {
    struct edge edge;
    struct edge_witness trace[SRT_TRACE_COUNT];
};
struct state {
    uint32_t vi_control, vi_h, vi_v, sp_status, sp_pc, sp_full, sp_busy, dp_status, dp_current,
             ai_status, ai_len, pi_status, si_status, ri_mode, ri_config, ri_select, ri_refresh,
             mi_irq, mi_mask;
};
struct row {
    struct sample sample;
    struct edge edge;
    uint32_t flags, unmatched_edge, data[WORDS];
};
struct packet {
    uint32_t magic, version, stride, complete, flags, data, code[ISSUERS];
    struct state before, after;
    struct row rows[VISITS][ISSUERS][LENGTHS][PEERS][GAPS][ARMS];
    struct edge_witness trace[VISITS][ISSUERS][PEERS][GAPS][ARMS][SRT_TRACE_COUNT];
    uint32_t gate_out[VISITS][ISSUERS][PEERS][GAPS][ARMS];
};
struct recovery {
    uint32_t code[ISSUERS][CODE_WORDS], plan[sizeof(struct plan) / 4],
             edge[sizeof(struct launch_state) / 4], data[WORDS];
};

enum {
    ACCU_srt_saved_OFFSET = 0x2a800, ACCU_srt_saved_BYTES = sizeof(struct recovery),
    ACCU_srt_data_OFFSET = SRT_DATA_OFFSET - 4, ACCU_srt_data_BYTES = sizeof seed,
};
ACCU_SCRATCH_CHECK(srt_saved, sizeof(struct recovery), 16);
ACCU_SCRATCH_CHECK(srt_data, sizeof seed, 4);
ACCU_SCRATCH_BEFORE(srt_saved, srt_data);
ACCU_SCRATCH_BEFORE(srt_data, probe_packet);
_Static_assert(offsetof(struct plan, sample) == SRT_OPEN &&
               offsetof(struct plan, sample.drain_word) == SRT_DRAIN_WORD &&
               offsetof(struct plan, gate_out) == SRT_GATE_OUT &&
               sizeof(struct plan) <= SRT_EDGE - SRT_PLAN && SRT_EDGE + sizeof(struct launch_state) <= SRT_DMEM &&
               offsetof(struct edge, lo) == MIX_GATE_EDGE_LO && offsetof(struct edge, hi) == MIX_GATE_EDGE_HI &&
               offsetof(struct edge, bank) == MIX_GATE_BANK &&
               offsetof(struct edge, lo) == SRT_EDGE_LO && offsetof(struct edge, hi) == SRT_EDGE_HI &&
               offsetof(struct edge, bank) == SRT_EDGE_BANK &&
               offsetof(struct launch_state, trace) == SRT_EDGE_TRACE && sizeof(struct edge_witness) == 12 &&
               SRT_PHASE_LAUNCH == MIX_GATE_LAUNCH + MIX_GATE_LAUNCH_BYTES &&
               MIX_GATE_LAUNCH_BYTES + SRT_PHASE_LAUNCH_BYTES <= ACCU_semantic_code_BYTES &&
               (SRT_DATA & 0x1fffffffu) + 16 <= 0x400000u &&
               SRT_DATA % 8 == 0 && SRT_DATA % 0x800 >= 4 && SRT_DATA % 0x800 + 16 <= 0x800 &&
               offsetof(struct packet, rows) == 184 && sizeof(struct row) == 76 &&
               sizeof(struct packet) <= ACCU_probe_packet_BYTES, "SRT1 fixed scratch and packet layout");

#define REPORT ((volatile struct packet *)UncachedAddr(ACCU_SCRATCH(probe_packet)))
#define SAVED ((struct recovery *)ACCU_SCRATCH(srt_saved))
static volatile struct plan *const local = (void *)SRT_PLAN;
static volatile struct edge *const launch_edge = (void *)SRT_EDGE;
static volatile struct launch_state *const launch_state = (void *)SRT_EDGE;

static inline void fence(void) { __asm__ volatile("sync" ::: "memory"); }

static struct state observe(void)
{
    return (struct state){vi[0], vi[9], vi[10], sp[4], *sp_pc, sp[5], sp[6], dp[3], dp[2],
                          ai[3], ai[1], *pi, *si, ri[0], ri[1], ri[3], ri[4], mi[2], mi[3]};
}

static bool quiet(const struct state *s)
{
    return !s->vi_control && !s->vi_h && s->vi_v == 0x03ff0000 &&
           (s->sp_status & 0xd) == 1 && !s->sp_full && !s->sp_busy &&
           !(s->dp_status & 0x742) && !(s->ai_status & 0xc0000000) && !s->ai_len &&
           !((s->pi_status | s->si_status) & 3) && (s->ri_refresh & RI_ENABLE);
}

static void save_words(uint32_t *out, volatile const uint32_t *in, unsigned size)
{
    for (unsigned i = 0; i < size / 4; ++i)
        out[i] = in[i];
}

static void write_words(volatile uint32_t *out, const uint32_t *in, unsigned size)
{
    /* SP CPU accesses use word stores, including the snapshot restore. */
    for (unsigned i = 0; i < size / 4; ++i)
        out[i] = in[i];
}

static void restore(void)
{
    for (unsigned i = 0; i < ISSUERS; ++i)
        write_words((void *)entries[i], SAVED->code[i], SRT_CODE_BYTES);
    write_words((void *)SRT_PLAN, SAVED->plan, sizeof SAVED->plan);
    write_words((void *)SRT_EDGE, SAVED->edge, sizeof SAVED->edge);
    write_words(data - 1, SAVED->data, sizeof SAVED->data);
    fence();
    accu_probe_restore_video();
}

static bool first_store(unsigned arm) { return arm >= STORE; }
static bool tail_stores(unsigned arm) { return arm >= STORES; }
static bool group_load(unsigned arm) { return arm == LOAD || arm == PAIR || arm == QUARTET; }

static void run_row(volatile struct row *r, unsigned issuer, unsigned rounds, bool peer, unsigned gap,
                    unsigned arm, bool refined)
{
    uint32_t image[CODE_WORDS];
    uint32_t *const slots = image + SRT_LOOP / 4;
    memcpy(image, srt_body, sizeof image);
    for (unsigned i = 1; i < 4 + SRT_GAP_SLOTS; ++i)
        slots[i] = srt_templates[MOVE_ALU];
    slots[0] = srt_templates[first_store(arm) ? FIRST_STORE : SHAM_STORE];
    slots[1 + gap] = srt_templates[group_load(arm) ? (peer ? OTHER_LOAD : SAME_LOAD) : SHAM_LOAD];
    slots[2 + gap] = srt_templates[tail_stores(arm) ? TAIL_FIRST : SHAM_TAIL_FIRST];
    slots[3 + gap] = srt_templates[tail_stores(arm) ? TAIL_LAST : SHAM_TAIL_LAST];

    for (unsigned i = 0; i < ISSUERS; ++i)
        write_words((void *)entries[i], image, sizeof image);

    const uint32_t expected = !group_load(arm) ? SRT_ALU_WORD : peer ? seed[3] :
                              first_store(arm) ? SRT_START_WORD : seed[2];
    local->rounds = rounds;
    local->expected = expected;
    local->sample.moved = 0;
    /* Zero-gap trains use the interior of their measured launch window. */
    if (refined)
        launch_edge->lead = gap ? REFINED_TRAIN_LEAD : REFINED_ZERO_GAP_LEAD;
    else
        launch_edge->lead = gap == 1 ? ONE_GAP_LEAD : LEAD;
    launch_edge->bank = 0;
    launch_edge->lo = 0;
    launch_edge->hi = 0;
    write_words(data - 1, seed, sizeof seed);
    fence();

    if (data[2] != seed[3])
        r->flags |= BAD_VALUE;

    typedef void (*launcher)(volatile struct plan *, unsigned, uintptr_t, volatile struct edge *);
    const uintptr_t launch = refined ? SRT_PHASE_LAUNCH : MIX_GATE_LAUNCH;
    ((launcher)launch)(local, 0, entries[issuer], launch_edge);
    if (!(launch_edge->bank & RI_BANK)) {
        /* Static BANK models can still exercise the functional arms. */
        r->unmatched_edge = 1;
        ((void (*)(volatile struct plan *))entries[issuer])(local);
    }
    /* Each SP-local input is read as one word. */
    r->sample = (struct sample){local->sample.open, local->sample.close, local->sample.synced,
                               local->sample.drained, local->sample.last, local->sample.mismatch,
                               local->sample.moved, local->sample.drain_word};
    r->edge = (struct edge){launch_edge->lead, launch_edge->lo, launch_edge->hi, launch_edge->bank};
    const uint32_t final_first = first_store(arm) ? SRT_START_WORD : seed[2];
    for (unsigned i = 0; i < WORDS; ++i) {
        r->data[i] = (data - 1)[i];
        const uint32_t want = i == 1 && tail_stores(arm) ? SRT_TAIL_LAST : i == 2 ? final_first : seed[i];
        if (r->data[i] != want)
            r->flags |= BAD_VALUE;
    }

    if (r->sample.mismatch || r->sample.last != expected || r->sample.moved != rounds * SRT_GAP_SLOTS ||
        r->sample.drain_word != final_first)
        r->flags |= BAD_VALUE;
    const volatile uint32_t *const installed = (void *)entries[issuer];
    for (unsigned i = 0; i < CODE_WORDS; ++i)
        if (installed[i] != image[i])
            r->flags |= BAD_CODE;
}

/* Compare the two directions at a common starting phase. Different launch ages
 * can otherwise turn a refresh delay into an apparent turnaround cost. */
static bool common_opening(volatile struct row rows[ARMS], uint32_t refresh)
{
    uint32_t lower = 0, upper = UINT32_MAX;
    unsigned failed = 0;
    for (unsigned arm = 0; arm < ARMS; ++arm) {
        volatile struct row *const r = &rows[arm];
        const uint32_t width = r->edge.hi - r->edge.lo;
        const uint32_t age = r->sample.open - r->edge.hi - r->edge.lead;
        if (r->unmatched_edge || !width || width > 64 || age > 512 ||
            !(r->edge.bank & RI_BANK) || ((r->edge.bank ^ refresh) & ~RI_BANK)) {
            r->flags |= BAD_EDGE;
            failed = BAD_EDGE;
        } else {
            if (age > lower)
                lower = age;
            if (age + width < upper)
                upper = age + width;
        }
    }

    if (lower > upper) {
        rows[SHAM].flags |= BAD_EDGE;
        failed = BAD_EDGE;
    }
    return !failed;
}

struct band { int lo, hi; };

static void time_check(struct accu_result *result, volatile struct row *row, int32_t count, struct band bound)
{
    accu_timing_check(result, count, bound.lo, bound.hi);
    if (count < bound.lo || count > bound.hi)
        row->flags |= BAD_TIMING;
}

static void time_group(struct accu_result *result, volatile struct row rows[ARMS], bool train, unsigned gap)
{
    /* SRT1 console scout. Allow the Count rounding of four independently
       timed arms and the observed refresh sensitivity over the train. */
    static const struct {
        struct band load, pair, full, ordered_pair, ordered_full;
    } train_bands[GAPS] = {
        {{503, 525}, {  4, 28}, { 8, 46}, {  8, 28}, { 12, 46}},
        {{488, 511}, { 16, 42}, {33, 62}, { 19, 43}, { 35, 64}},
        {{477, 499}, {-17,  9}, { 3, 39}, {-14,  9}, {  5, 42}},
    };
    int32_t loop[ARMS], ordered[ARMS];
    for (unsigned arm = 0; arm < ARMS; ++arm) {
        volatile struct row *const r = &rows[arm];
        loop[arm] = (int32_t)(r->sample.close - r->sample.open);
        ordered[arm] = (int32_t)(r->sample.drained - r->sample.open);
        time_check(result, r, (int32_t)(r->sample.synced - r->sample.close), (struct band){30, 30});
        time_check(result, r, (int32_t)(r->sample.drained - r->sample.synced), (struct band){60, 66});
    }
    time_check(result, &rows[SHAM], loop[SHAM], train ? (struct band){6268, 6274} : (struct band){225, 225});
    time_check(result, &rows[STORE], loop[STORE] - loop[SHAM], train ? (struct band){141, 157} : (struct band){8, 10});
    time_check(result, &rows[LOAD], loop[LOAD] - loop[SHAM], train ? train_bands[gap].load : (struct band){17, 22});

    if (train) {
        const int32_t isolated = loop[LOAD] - loop[SHAM];
        const int32_t ordered_isolated = ordered[LOAD] - ordered[SHAM];
        time_check(result, &rows[PAIR], loop[PAIR] - loop[STORE] - isolated, train_bands[gap].pair);
        time_check(result, &rows[QUARTET], loop[QUARTET] - loop[STORES] - isolated, train_bands[gap].full);
        time_check(result, &rows[PAIR], ordered[PAIR] - ordered[STORE] - ordered_isolated,
                   train_bands[gap].ordered_pair);
        time_check(result, &rows[QUARTET], ordered[QUARTET] - ordered[STORES] - ordered_isolated,
                   train_bands[gap].ordered_full);
    }
}

static __attribute__((noinline, section(".text.accu64.after_timing.sp_ram_turnaround_grade")))
void grade(volatile struct packet *p, struct accu_result *result)
{
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned issuer = 0; issuer < ISSUERS; ++issuer)
            for (unsigned length = 0; length < LENGTHS; ++length)
                for (unsigned peer = 0; peer < PEERS; ++peer)
                    for (unsigned gap = 0; gap < GAPS; ++gap) {
                        volatile struct row *const rows = p->rows[visit][issuer][length][peer][gap];
                        if (!common_opening(rows, p->before.ri_refresh))
                            p->flags |= BAD_EDGE;
                        else
                            time_group(result, rows, length != 0, gap);
                        for (unsigned arm = 0; arm < ARMS; ++arm)
                            p->flags |= rows[arm].flags;
                    }

    if (p->flags & BAD_EDGE)
        accu_exact(result, BAD_EDGE, 0);
}

static void test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(probe_packet), sizeof *REPORT);
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(srt_data), sizeof seed);
    volatile struct packet *const p = REPORT;

    memset((void *)p, 0, sizeof *p);
    p->magic = MAGIC;
    p->version = 6;
    p->stride = sizeof(struct row);
    p->data = SRT_DATA;
    p->code[0] = SRT_DMEM;
    p->code[1] = SRT_IMEM;
    accu_probe_capture(SRT_ID, (const void *)p, sizeof *p);

    if ((sp[4] & 0xd) != 1 || sp[5] || sp[6]) {
        p->flags = BAD_SETUP;
        accu_exact(result, p->flags, 0);
        return;
    }
    for (unsigned i = 0; i < ISSUERS; ++i)
        save_words(SAVED->code[i], (const void *)entries[i], SRT_CODE_BYTES);
    save_words(SAVED->plan, (const void *)SRT_PLAN, sizeof SAVED->plan);
    save_words(SAVED->edge, (const void *)SRT_EDGE, sizeof SAVED->edge);
    save_words(SAVED->data, data - 1, sizeof seed);
    accu_probe_save_video();
    accu_on_cleanup(restore);

    if (!accu_probe_quiet_ntsc_video()) {
        p->flags = BAD_SETUP;
        accu_exact(result, p->flags, 0);
        return;
    }
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    const struct state before = observe();
    p->before = before;
    if (!quiet(&before)) {
        p->flags = BAD_STATE;

        accu_exact(result, p->flags, 0);
        return;
    }
    accu_install_code((void *)MIX_GATE_LAUNCH, accu_sp_mix_gate_launch, MIX_GATE_LAUNCH_BYTES);
    accu_install_code((void *)SRT_PHASE_LAUNCH, srt_phase_launch, SRT_PHASE_LAUNCH_BYTES);
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned issuer = 0; issuer < ISSUERS; ++issuer)
            for (unsigned length = 0; length < LENGTHS; ++length)
                for (unsigned peer = 0; peer < PEERS; ++peer)
                    for (unsigned gap = 0; gap < GAPS; ++gap)
                        for (unsigned i = 0; i < ARMS; ++i) {
                            const unsigned arm = visit ? ARMS - 1 - i : i;
                            volatile struct row *const r = &p->rows[visit][issuer][length][peer][gap][arm];
                            /* The narrow quartet bands need a refined launch
                               for the one-gap, DMEM peer, and zero-gap same-address trains. */
                            const bool refined = length == 1 &&
                                (gap == 1 || (!issuer && peer) || (!peer && !gap));
                            if (refined && !i) {
                                /* Exercise the complete copied dispatch before
                                   scoring its first opening. */
                                struct row warm = {0};
                                run_row(&warm, issuer, lengths[length], peer, gaps[gap], SHAM, refined);
                                p->flags |= warm.flags;
                                if (warm.unmatched_edge)
                                    p->flags |= BAD_EDGE;
                            }
                            run_row(r, issuer, lengths[length], peer, gaps[gap], arm, refined);
                            if (refined) {
                                p->gate_out[visit][issuer][peer][gap][arm] = local->gate_out;
                                for (unsigned edge = 0; edge < SRT_TRACE_COUNT; ++edge)
                                    p->trace[visit][issuer][peer][gap][arm][edge] = (struct edge_witness){
                                        launch_state->trace[edge].lo, launch_state->trace[edge].hi,
                                        launch_state->trace[edge].bank
                                    };
                            }
                            p->flags |= r->flags;
                            ++p->complete;
                        }

    const struct state after = observe();
    p->after = after;
    if (!quiet(&after) || before.sp_pc != after.sp_pc || before.dp_current != after.dp_current ||
        before.ri_mode != after.ri_mode || before.ri_config != after.ri_config || before.ri_select != after.ri_select ||
        ((before.ri_refresh ^ after.ri_refresh) & ~RI_BANK) || before.mi_mask != after.mi_mask)
        p->flags |= BAD_STATE;
    accu_exact(result, p->flags, 0);
    if (!p->flags)
        grade(p, result);
}

ACCU_TEST_TABLE(accu_sp_ram_turnaround_tests) = {
    {SRT_ID, "cpu.sp-installed-ram-turnaround", test, .flags = ACCU_TEST_QUIET},
    {0},
};
