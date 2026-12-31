#include "contention/device_overlap.h"
#include "memory/memory_map.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdram_fixtures.h"
#include "scratch_code.h"
#include "sp_absent_mix_layout.h"

#include <rdk.h>

#define MIX_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.sp_absent_mix")))
#define MIX_DATA __attribute__((section(".rodata.accu64.after_scopes.final.sp_absent_mix")))
#define CHECKED_WORD UINT32_C(0x23b7ca85)
#define LOCAL_WORD UINT32_C(0x671dfa92)
#define ORDER_READ_WORD UINT32_C(0x73589214)
#define ORDER_CENTER_WORD UINT32_C(0x2d5f608a)

enum {
    MAGIC = 0x53414d31, /* SAM1 */
    ORDER_MAGIC = 0x534d4f31, /* SMO1 */
    RAM_BYTES = 0x800000, INSTALLED = 0x3e0800, ABSENT = INSTALLED + RAM_BYTES,
    DMEM_PLAN = 0xa4000100, IMEM_PLAN = 0xa4001100, DMEM_CODE = 0xa4000a00,
    REG_BASE = 0xa3f00000, REG_STRIDE = 0x800, INSTALLED_DEVICES = 4,
    FAR_SELECTOR = 0xa3f7fc00, MODE = FAR_SELECTOR + 12,
    MODE_WORD = 0xc6000000, MODE_CURRENT = 0x00c0c0c0,
    REFRESH_ENABLE = 0x20000, REFRESH_BANK = 0x10000,
    VISITS = 1, ISSUERS = 2, LENGTHS = 2, SCHEDULES = 2, ARMS = 4,
    GATE_VISITS = 4, GATE_ARMS = 3, GATE_ROUNDS = 64,
    ORDER_BANKS = 2, ORDER_STORE = 1, ORDER_LOAD = 2, ORDER_ARMS = 4,
};
enum { LOCAL, ABSENT_READ, ABSENT_MODE, ABSENT_READ_MODE };
enum { GATE_MI, GATE_DMEM, GATE_SHAM };

enum {
    BAD_SETUP = 1, BAD_ABSENT = 2, BAD_DEVICE = 4, BAD_GUARD = 8,
    BAD_EXECUTION = 16, BAD_TIMING = 32,
};
static const unsigned lengths[LENGTHS] MIX_DATA = {64, 256};

static volatile uint32_t *const mi = (void *)0xa4300000;
static volatile const uint32_t *const sp = (void *)0xa4040000, *const pc = (void *)0xa4080000;
static volatile const uint32_t *const ri = (void *)0xa4700000, *const dpc = (void *)0xa410000c;
static volatile const uint32_t *const vi = (void *)0xa4400000, *const ai = (void *)0xa4500000;
static volatile const uint32_t *const pi = (void *)0xa4600010, *const si = (void *)0xa4800018;
static volatile uint32_t *const installed = (void *)(0xa0000000u | INSTALLED);
static volatile const uint32_t *const absent = (void *)(0xa0000000u | ABSENT);
static volatile uint32_t *const sp_code = (void *)DMEM_CODE;
extern const uint32_t accu_sp_mix_interleaved[], accu_sp_mix_interleaved_end[];
extern const uint32_t accu_sp_mix_grouped[], accu_sp_mix_grouped_end[];
extern const uint32_t accu_sp_mix_gate[], accu_sp_mix_gate_end[];
extern const uint32_t accu_sp_mix_gate_set[], accu_sp_mix_gate_clear[], accu_sp_mix_gate_sham[];
extern const uint32_t accu_sp_mix_gate_launch[];
extern const uint32_t accu_sp_mix_order[], accu_sp_mix_order_sham[];
extern const uint32_t accu_sp_mix_order_store[], accu_sp_mix_order_load[];

struct interval { uint32_t lo, hi; };
struct timing { uint32_t open, close, ordered, loaded; };
struct plan {
    uint32_t rounds, read, write, mode, command, stack_input, stack_output;
    struct timing timing;
    uint32_t load_sham, stores[3], mode_sham, guard, mi_set, mi_clear;
    uint32_t gate_set, gate_clear, gate_sink;
};
static volatile struct plan *const local = (void *)DMEM_PLAN;

struct state {
    uint32_t sp, pc, full, busy, dpc, mi, irq, ri_mode, ri_config, ri_select, refresh;
    uint32_t vi, h_start, ai_control, ai_len, ai_status, pi, si;
};
struct selector { uint32_t type, mode; };
struct preflight { struct interval count; uint32_t mi, words[3]; struct selector slots[6]; };
struct row {
    uint32_t sequence, flags, rounds, entry, read, write, mode;
    struct interval outer;
    struct timing time;
    uint32_t installed_before[5], installed_after[5], stack_output, stores[3], mode_sham;
};
struct header {
    uint32_t magic, version, flags, count, complete, ram, revision, code_bytes, mode_command, profile;
    struct preflight before, after;
    struct state opening, closing;
};
struct mix_report {
    struct header h;
    struct row rows[VISITS][ARMS];
};
struct gate_edge { uint32_t lead, lo, hi, bank; };
struct gate_row {
    struct row base;
    uint32_t gate_set, gate_clear, set_value, clear_value;
    struct state before, after;
    struct gate_edge edge;
};
struct gate_report {
    struct header h;
    struct gate_row rows[ISSUERS][GATE_VISITS][GATE_ARMS];
};
struct order_row {
    uint32_t sequence, flags, entry, read, write, center;
    struct interval outer;
    struct timing time;
    uint32_t source, stack_output, sink, store_sink, guard, center_sink;
    struct state before, after;
    struct gate_edge edge;
};
struct order_report {
    uint32_t magic, version, flags, count, complete, profile, rounds, code_bytes;
    uint32_t mi_mask_before, mi_mask_after;
    struct state opening, closing;
    struct order_row rows[ORDER_BANKS][ISSUERS][GATE_VISITS][ORDER_ARMS];
};
#define report (*(struct mix_report *)ACCU_SCRATCH(probe_packet))
#define gates (*(struct gate_report *)ACCU_SCRATCH(probe_packet))
#define order_capture (*(struct order_report *)ACCU_SCRATCH(probe_packet))
static volatile struct gate_edge *const launch_edge = (void *)(0x20000000u | (MIX_GATE_LAUNCH + MIX_GATE_LAUNCH_BYTES));
enum {
    PLAN_WORDS = sizeof(struct plan) / 4, LEGACY_PLAN_WORDS = MIX_GATE_SET_ADDR / 4,
    CODE_WORDS = ACCU_sp_absent_mix_code_BYTES / 4 + 2,
};
struct recovery {
    uint32_t words[5], mi, plan[PLAN_WORDS], code[CODE_WORDS];
    uint32_t plan_address;
    bool canary_saved, code_saved;
    uint8_t plan_words;
};
#define saved (*(struct recovery *)ACCU_SCRATCH(sp_absent_mix_saved))
ACCU_SCRATCH_CHECK(sp_absent_mix_saved, 0x180, 32);
_Static_assert(sizeof(struct recovery) <= ACCU_sp_absent_mix_saved_BYTES, "Private cleanup storage");
_Static_assert(offsetof(struct plan, timing) == MIX_OPEN && offsetof(struct plan, load_sham) == MIX_BYTES &&
               offsetof(struct plan, mi_set) == MIX_MI_SET && offsetof(struct plan, mi_clear) == MIX_MI_CLEAR &&
               offsetof(struct plan, gate_set) == MIX_GATE_SET_ADDR &&
               offsetof(struct plan, gate_clear) == MIX_GATE_CLEAR_ADDR,
               "SP mixed-access assembly layout");
_Static_assert(sizeof(struct row) == 112 && offsetof(struct mix_report, rows) == 328 &&
               sizeof(struct gate_row) == 288 && offsetof(struct gate_report, rows) == 328 &&
               sizeof gates <= ACCU_probe_packet_BYTES, "SAM1 wire and scratch layout");
_Static_assert(sizeof(struct order_row) == 232 && offsetof(struct order_report, rows) == 184 &&
               sizeof order_capture <= ACCU_probe_packet_BYTES, "SMO1 wire and scratch layout");
_Static_assert(offsetof(struct gate_edge, lo) == MIX_GATE_EDGE_LO &&
               offsetof(struct gate_edge, hi) == MIX_GATE_EDGE_HI &&
               offsetof(struct gate_edge, bank) == MIX_GATE_BANK &&
               ACCU_SCRATCH_BASE + ACCU_semantic_code_OFFSET == MIX_GATE_LAUNCH &&
               MIX_GATE_LAUNCH_BYTES + sizeof(struct gate_edge) <= ACCU_semantic_code_BYTES &&
               MIX_GATE_CODE_BYTES == ACCU_sp_absent_mix_code_BYTES &&
               (MIX_GATE_LAUNCH & 0x3fff) + MIX_GATE_LAUNCH_BYTES <=
               ((ACCU_SCRATCH_BASE + ACCU_sp_absent_mix_code_OFFSET) & 0x3fff),
               "SAM1 edge record and disjoint launcher and kernel instruction lines");
_Static_assert(INSTALLED - 4 >= ACCU_EXPANSION_FIXTURE_BASE && INSTALLED + 16 < ACCU_BASE_RAM_BYTES - 0x10000 &&
               MODE < 0xa3f80000 && ABSENT >= RAM_BYTES, "Private installed guard and unicast MODE");

static inline void fence(void) { __asm__ volatile("sync" ::: "memory"); }

MIX_CODE static void restore_plan(void)
{
    volatile uint32_t *const plan = (void *)saved.plan_address;
    for (unsigned i = 0; i < saved.plan_words; ++i) {
        plan[i] = saved.plan[i];
        fence();
    }
    saved.plan_words = 0;
}

MIX_CODE static void restore_sp_code(void)
{
    if (!saved.code_saved)
        return;
    for (unsigned i = 0; i < CODE_WORDS; ++i) {
        sp_code[(int)i - 1] = saved.code[i];
        fence();
    }
}

MIX_CODE static void restore(void)
{
    if (saved.canary_saved) {
        mi[0] = (saved.mi & 0x7f) | MI_WMODE_CLR_UPPER;
        fence();
        for (int i = -1; i < 4; ++i)
            installed[i] = saved.words[i + 1];
        fence();
    }
    restore_plan();
    restore_sp_code();
    accu_overlap_sp_restore();
    accu_probe_restore_video();
}

MIX_CODE static struct state devices(void)
{
    return (struct state){sp[4], *pc, sp[5], sp[6], *dpc, mi[0], mi[2],
                          ri[0], ri[1], ri[3], ri[4], vi[0], vi[9], ai[2], ai[1], ai[3], *pi, *si};
}

static inline __attribute__((always_inline)) bool quiet(const struct state *s)
{
    return (s->sp & 0xd) == 1 && !s->full && !s->busy && !(s->dpc & 0x742) &&
           !(s->mi & 0x380) && !(s->irq & 0x21) && (s->refresh & REFRESH_ENABLE) &&
           !s->vi && !s->h_start && !(s->ai_control & 1) && !s->ai_len &&
           !(s->ai_status & 0xc0000000u) && !((s->pi | s->si) & 3);
}

static inline __attribute__((always_inline))
uint32_t read_register(volatile const uint32_t *address, uint32_t prior)
{
    uint32_t result;
    __asm__ volatile("sw %[select],0(%[mi])\n\tsync\n\t"
                     "lw %[result],0(%[address])\n\t"
                     "sw %[restore],0(%[mi])\n\tsync"
                     : [result] "=&r"(result)
                     : [address] "r"(address), [mi] "r"(mi),
                       [select] "r"(prior | MI_WMODE_SET_UPPER),
                       [restore] "r"(prior | MI_WMODE_CLR_UPPER) : "memory");
    return result;
}

static inline __attribute__((always_inline))
uint32_t read_absent_word(volatile const uint32_t *address)
{
    uint32_t seed, value;
    /* Use the installed-to-unmapped sequence from the memory-map probe. */
    __asm__ volatile("lw %0,0(%2)\n\tlw %1,0(%3)"
                     : "=&r"(seed), "=r"(value) : "r"(installed), "r"(address) : "memory");
    return value;
}

MIX_CODE static bool snapshot_selectors(struct preflight *snap)
{
    snap->count.lo = TICKS_READ();
    const uint32_t prior = mi[0] & 0x7f;
    for (unsigned slot = 0; slot <= INSTALLED_DEVICES; ++slot) {
        volatile const uint32_t *const type = (void *)(REG_BASE + REG_STRIDE * slot);
        snap->slots[slot].type = read_register(type, prior);
        snap->slots[slot].mode = read_register(type + 3, prior);
    }
    snap->slots[INSTALLED_DEVICES + 1].type = read_register((void *)FAR_SELECTOR, prior);
    snap->slots[INSTALLED_DEVICES + 1].mode = read_register((void *)MODE, prior);

    for (unsigned i = 0; i < 3; ++i)
        snap->words[i] = read_absent_word(absent + i);
    snap->mi = mi[0];
    snap->count.hi = TICKS_READ();
    /* Match the established upper-mode readback and mask the live current bits. */
    for (unsigned slot = 0; slot < INSTALLED_DEVICES; ++slot)
        if (!snap->slots[slot].type || !(snap->slots[slot].mode & 0x02000000u))
            return false;
    return snap->mi == prior && !snap->slots[INSTALLED_DEVICES].type &&
           !(snap->slots[INSTALLED_DEVICES].mode & ~(uint32_t)MODE_CURRENT) &&
           !snap->slots[INSTALLED_DEVICES + 1].type &&
           !(snap->slots[INSTALLED_DEVICES + 1].mode & ~(uint32_t)MODE_CURRENT) &&
           !(snap->words[0] | snap->words[1] | snap->words[2]);
}

MIX_CODE static void install(const uint32_t *image, unsigned bytes, bool cached)
{
    const unsigned words = bytes / sizeof(uint32_t);
    if (cached) {
        accu_install_code(ACCU_SCRATCH(sp_absent_mix_code), image, bytes);
    } else {
        sp_code[-1] = sp_code[words] = CHECKED_WORD;
        for (unsigned i = 0; i < words; ++i)
            sp_code[i] = image[i];
        fence();
    }
}

MIX_CODE static bool intact_code(const uint32_t *image, unsigned bytes, bool cached)
{
    volatile const uint32_t *const backing = cached ? UncachedAddr(ACCU_SCRATCH(sp_absent_mix_code)) : sp_code;
    const unsigned words = bytes / sizeof(uint32_t);
    if (!cached && (sp_code[-1] != CHECKED_WORD || sp_code[words] != CHECKED_WORD))
        return false;
    for (unsigned i = 0; i < words; ++i)
        if (backing[i] != image[i])
            return false;
    return true;
}

MIX_CODE static void prepare_arm(unsigned rounds, bool read_absent, bool mode_absent)
{
    /* SP memory only accepts the intended word accesses. An aggregate
       copy through libc can select wider or unaligned transactions. */
    local->rounds = rounds;
    local->read = read_absent ? (uintptr_t)(absent + 1) : (uintptr_t)&local->load_sham;
    local->write = (uintptr_t)local->stores;
    local->mode = mode_absent ? MODE : (uintptr_t)&local->mode_sham;
    local->command = MODE_WORD;
    local->stack_input = LOCAL_WORD;
    local->stack_output = 0;
    local->load_sham = 0;
    local->mode_sham = 0;
    local->guard = CHECKED_WORD;
    local->mi_set = (saved.mi & 0x7f) | MI_WMODE_SET_UPPER;
    local->mi_clear = (saved.mi & 0x7f) | MI_WMODE_CLR_UPPER;

    for (unsigned i = 0; i < 3; ++i)
        local->stores[i] = 0;
}

static void launch_aligned(volatile struct plan *plan, bool cached, uintptr_t entry)
{
    typedef void (*launcher)(volatile struct plan *, unsigned, uintptr_t, volatile struct gate_edge *);
    ((launcher)MIX_GATE_LAUNCH)(plan, cached, entry, launch_edge);
}

MIX_CODE static unsigned run_arm(struct row *r, bool cached, uint32_t last_store, bool align_gate)
{
    const uintptr_t entry = cached ? (uintptr_t)ACCU_SCRATCH(sp_absent_mix_code) : DMEM_CODE;
    r->rounds = local->rounds;
    r->entry = entry;
    r->read = local->read;
    r->write = local->write;
    r->mode = local->mode;
    for (int i = -1; i < 4; ++i)
        r->installed_before[i + 1] = installed[i];

    r->outer.lo = TICKS_READ();
    if (align_gate) {
        launch_aligned(local, cached, entry);
    } else {
        typedef void (*kernel)(volatile struct plan *, unsigned);
        ((kernel)entry)(local, cached);
    }
    r->outer.hi = TICKS_READ();
    r->time.open = local->timing.open;
    r->time.close = local->timing.close;
    r->time.ordered = local->timing.ordered;
    r->time.loaded = local->timing.loaded;
    r->stack_output = local->stack_output;
    r->mode_sham = local->mode_sham;

    for (unsigned i = 0; i < 3; ++i)
        r->stores[i] = local->stores[i];
    unsigned errors = 0;
    if (local->guard != CHECKED_WORD || local->stack_input != LOCAL_WORD)
        errors |= BAD_GUARD;
    for (int i = -1; i < 4; ++i) {
        r->installed_after[i + 1] = installed[i];
        if (r->installed_after[i + 1] != (CHECKED_WORD ^ (unsigned)(i + 1)) ||
            r->installed_before[i + 1] != r->installed_after[i + 1])
            errors |= BAD_GUARD;
    }

    if (r->time.loaded || r->stack_output != LOCAL_WORD || r->mode_sham != (r->mode == MODE ? 0 : MODE_WORD) ||
        r->stores[0] || r->stores[1] != 1 || r->stores[2] != last_store)
        errors |= BAD_EXECUTION;
    return errors;
}

static bool timing_brackets(const struct timing *t, const struct interval *r, unsigned rounds)
{
    const uint32_t elapsed = t->close - t->open;
    const uint32_t outer = r->hi - r->lo;
    return accu_timing_at_least(elapsed, rounds * 4) && accu_timing_at_most(elapsed, outer) &&
           accu_timing_at_most(outer, 999999) && accu_timing_at_most(t->open - r->lo, outer) &&
           accu_timing_at_most(t->ordered - r->lo, outer) &&
           accu_timing_at_most(t->ordered - t->close, 511);
}

MIX_CODE static bool claim_fixture(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != RAM_BYTES) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return false;
    }
    if (!accu_overlap_sp_claim(result))
        return false;
    accu_probe_save_video();
    saved.canary_saved = saved.code_saved = false;
    saved.plan_words = 0;
    accu_on_cleanup(restore);
    return true;
}

MIX_CODE static void save_plan(uintptr_t address, unsigned words)
{
    volatile const uint32_t *const plan = (void *)address;
    for (unsigned i = 0; i < words; ++i)
        saved.plan[i] = plan[i];
    saved.plan_address = address;
    saved.plan_words = words;
}

MIX_CODE static void save_sp_code(void)
{
    for (unsigned i = 0; i < CODE_WORDS; ++i)
        saved.code[i] = sp_code[(int)i - 1];
    saved.code_saved = true;
}

MIX_CODE static unsigned begin_fixture(struct header *h, unsigned plan_words, bool save_code)
{
    h->ram = get_memory_size();
    h->revision = mi[1];
    h->mode_command = MODE_WORD;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    const struct state initial = devices();
    if ((initial.mi & 0x380) || h->revision != 0x02020102u || !accu_probe_quiet_ntsc_video())
        return BAD_SETUP;
    saved.mi = initial.mi;

    for (int i = -1; i < 4; ++i)
        saved.words[i + 1] = installed[i];
    saved.canary_saved = true;
    for (int i = -1; i < 4; ++i)
        installed[i] = CHECKED_WORD ^ (unsigned)(i + 1);
    fence();
    if (!snapshot_selectors(&h->before))
        return BAD_ABSENT;
    h->opening = devices();

    if (!quiet(&h->opening))
        return BAD_DEVICE;
    save_plan(DMEM_PLAN, plan_words);
    if (save_code)
        save_sp_code();
    return 0;
}

static bool same_setup(const struct state *a, const struct state *b)
{
    return quiet(b) && a->pc == b->pc && a->mi == b->mi && a->ri_mode == b->ri_mode &&
           a->ri_config == b->ri_config && a->ri_select == b->ri_select &&
           !((a->refresh ^ b->refresh) & ~REFRESH_BANK);
}

static bool valid_gate_edge(const struct gate_edge *edge, uint32_t refresh, uint32_t opened)
{
    return (edge->bank & REFRESH_BANK) && !((edge->bank ^ refresh) & ~REFRESH_BANK) &&
           edge->hi - edge->lo <= 64 && opened - edge->hi - edge->lead <= 512;
}

MIX_CODE static void finish_fixture(struct header *h)
{
    h->closing = devices();
    if (!same_setup(&h->opening, &h->closing))
        h->flags |= BAD_DEVICE;
    if (!snapshot_selectors(&h->after))
        h->flags |= BAD_ABSENT;
    for (unsigned slot = 0; slot <= INSTALLED_DEVICES + 1; ++slot)
        if (h->before.slots[slot].type != h->after.slots[slot].type ||
            ((h->before.slots[slot].mode ^ h->after.slots[slot].mode) & ~(uint32_t)MODE_CURRENT))
            h->flags |= BAD_DEVICE;
}

MIX_CODE static void sp_absent_mix(struct accu_result *result, unsigned profile)
{
    if (!claim_fixture(result))
        return;
    memset(&report, 0, sizeof report);
    struct header *const h = &report.h;
    h->magic = MAGIC;
    h->version = 2;
    h->count = VISITS * ARMS;
    h->profile = profile;
    h->code_bytes = 4 * (accu_sp_mix_interleaved_end - accu_sp_mix_interleaved);

    if (!h->code_bytes || h->code_bytes > ACCU_sp_absent_mix_code_BYTES ||
        h->code_bytes != 4 * (accu_sp_mix_grouped_end - accu_sp_mix_grouped)) {
        h->flags = BAD_SETUP;
        goto export;
    }
    const unsigned settings = profile - ACCU_SP_ABSENT_MIX_FIRST;
    const unsigned issuer = settings / (LENGTHS * SCHEDULES);
    const unsigned length = settings / SCHEDULES % LENGTHS;
    const unsigned schedule = settings % SCHEDULES;
    h->flags = begin_fixture(h, LEGACY_PLAN_WORDS, !issuer);

    if (h->flags)
        goto export;
    const uint32_t *const image = schedule ? accu_sp_mix_grouped : accu_sp_mix_interleaved;
    install(image, h->code_bytes, issuer);
    for (unsigned v = 0; v < VISITS; ++v)
        for (unsigned i = 0; i < ARMS; ++i) {
            const unsigned arm = v ? ARMS - i - 1 : i;
            struct row *const r = &report.rows[v][arm];
            r->sequence = v * ARMS + i + 1;
            prepare_arm(lengths[length], arm == ABSENT_READ || arm == ABSENT_READ_MODE,
                        arm == ABSENT_MODE || arm == ABSENT_READ_MODE);
            r->flags = run_arm(r, issuer, 0, false);
            if (!timing_brackets(&r->time, &r->outer, r->rounds))
                r->flags |= BAD_TIMING;
            h->flags |= r->flags;
            if (r->flags & (BAD_DEVICE | BAD_GUARD | BAD_EXECUTION))
                goto export;
            ++h->complete;
        }

    if (!intact_code(image, h->code_bytes, issuer))
        h->flags |= BAD_GUARD;
    finish_fixture(h);
export:
    data_cache_hit_writeback(&report, sizeof report);
    accu_probe_capture(ACCU_SP_RDRAM_ABSENT_SPACING, &report, sizeof report);
    accu_exact_scored(result, h->flags, BAD_TIMING);
}

static void score_gates(struct gate_report *p)
{
    /* Absolute loop bands and within-order contrasts in Count per 64
       groups. The two edge-relative leads exercise distinct openings.
       Visits at the same lead still vary by a few Count. */
    static const struct {
        int16_t elapsed[GATE_ARMS][2], extra[2][2], mi_minus_dmem[2], tail;
    } timing[ISSUERS] MIX_DATA = {
        {{{17705, 17718}, {17896, 17916}, {17705, 17718}}, {{-9, 9}, {178, 211}}, {-211, -178}, 60},
        {{{3490, 3500}, {3868, 3877}, {3202, 3212}}, {{282, 296}, {657, 676}}, {-386, -369}, 2},
    };
    for (unsigned issuer = 0; issuer < ISSUERS; ++issuer)
        for (unsigned v = 0; v < GATE_VISITS; ++v) {
            struct gate_row *const rows = p->rows[issuer][v];
            int64_t elapsed[GATE_ARMS];
            const int32_t tail = timing[issuer].tail;
            for (unsigned arm = 0; arm < GATE_ARMS; ++arm) {
                struct row *const r = &rows[arm].base;
                elapsed[arm] = r->time.close - r->time.open;
                bool valid = timing_brackets(&r->time, &r->outer, r->rounds);
                valid &= accu_timing_in_range(elapsed[arm], timing[issuer].elapsed[arm][0],
                                              timing[issuer].elapsed[arm][1]);
                valid &= accu_timing_in_range(r->time.ordered - r->time.close, tail, tail);
                if (!valid)
                    r->flags |= BAD_TIMING;
                p->h.flags |= r->flags;
            }
            for (unsigned arm = GATE_MI; arm <= GATE_DMEM; ++arm) {
                if (!accu_timing_in_range(elapsed[arm] - elapsed[GATE_SHAM],
                                          timing[issuer].extra[arm][0], timing[issuer].extra[arm][1]))
                    rows[arm].base.flags |= BAD_TIMING;
                p->h.flags |= rows[arm].base.flags;
            }
            if (!accu_timing_in_range(elapsed[GATE_MI] - elapsed[GATE_DMEM],
                                      timing[issuer].mi_minus_dmem[0], timing[issuer].mi_minus_dmem[1])) {
                rows[GATE_MI].base.flags |= BAD_TIMING;
                p->h.flags |= BAD_TIMING;
            }
        }
}

MIX_CODE static void sp_gate_posting(struct accu_result *result)
{
    if (!claim_fixture(result))
        return;
    memset(&gates, 0, sizeof gates);
    struct header *const h = &gates.h;
    h->magic = MAGIC;
    h->version = 4;
    h->count = ISSUERS * GATE_VISITS * GATE_ARMS;
    h->profile = MIX_GATE_PROFILE;
    h->code_bytes = 4 * (accu_sp_mix_gate_end - accu_sp_mix_gate);
    h->flags = begin_fixture(h, PLAN_WORDS, true);

    if (h->flags)
        goto export;
    accu_install_code((void *)MIX_GATE_LAUNCH, accu_sp_mix_gate_launch, MIX_GATE_LAUNCH_BYTES);
    for (unsigned issuer = 0; issuer < ISSUERS; ++issuer)
        for (unsigned v = 0; v < GATE_VISITS; ++v)
            for (unsigned i = 0; i < GATE_ARMS; ++i) {
                const unsigned arm = v & 1 ? GATE_ARMS - i - 1 : i;
                struct gate_row *const r = &gates.rows[issuer][v][arm];
                uint32_t image[ACCU_sp_absent_mix_code_BYTES / 4];
                memcpy(image, accu_sp_mix_gate, sizeof image);
                if (arm == GATE_SHAM) {
                    image[accu_sp_mix_gate_set - accu_sp_mix_gate] = accu_sp_mix_gate_sham[0];
                    image[accu_sp_mix_gate_clear - accu_sp_mix_gate] = accu_sp_mix_gate_sham[1];
                }
                install(image, h->code_bytes, issuer);
                prepare_arm(GATE_ROUNDS, false, false);
                local->gate_set = arm == GATE_MI ? (uintptr_t)mi : (uintptr_t)&local->stores[2];
                local->gate_clear = arm == GATE_MI ? (uintptr_t)mi : (uintptr_t)&local->gate_sink;
                local->gate_sink = 0;
                r->gate_set = local->gate_set;
                r->gate_clear = local->gate_clear;
                r->before = devices();
                r->base.sequence = (issuer * GATE_VISITS + v) * GATE_ARMS + i + 1;
                *launch_edge = (struct gate_edge){.lead = v < 2 ? 384 : 1792};
                r->base.flags = run_arm(&r->base, issuer, arm == GATE_DMEM ? local->mi_set : 0, true);
                r->edge = *launch_edge;
                r->after = devices();
                r->set_value = r->base.stores[2];
                r->clear_value = local->gate_sink;
                if (r->clear_value != (arm == GATE_DMEM ? local->mi_clear : 0) ||
                    !intact_code(image, h->code_bytes, issuer))
                    r->base.flags |= BAD_GUARD;
                if (!same_setup(&h->opening, &r->before) || !same_setup(&r->before, &r->after) ||
                    r->before.sp != r->after.sp)
                    r->base.flags |= BAD_DEVICE;
                if (!valid_gate_edge(&r->edge, r->before.refresh, r->base.time.open))
                    r->base.flags |= BAD_SETUP;
                h->flags |= r->base.flags;
                if (r->base.flags)
                    goto export;
                ++h->complete;
            }
    finish_fixture(h);
    score_gates(&gates);
export:
    data_cache_hit_writeback(&gates, sizeof gates);

    accu_probe_capture(ACCU_SP_RDRAM_ABSENT_SPACING, &gates, sizeof gates);
    accu_exact_scored(result, h->flags, BAD_TIMING);
}

/* Replace the store and load independently with their sham instructions. This
 * gives four versions of one instruction stream so score_order can measure the
 * extra cost of issuing both together. */
MIX_CODE static unsigned run_order_arm(struct order_row *r, volatile struct plan *p,
                                       unsigned arm, bool cached, unsigned lead)
{
    uint32_t image[MIX_GATE_CODE_BYTES / 4];
    memcpy(image, accu_sp_mix_order, sizeof image);
    if (!(arm & ORDER_STORE))
        image[accu_sp_mix_order_store - accu_sp_mix_order] = accu_sp_mix_order_sham[0];
    if (!(arm & ORDER_LOAD))
        image[accu_sp_mix_order_load - accu_sp_mix_order] = accu_sp_mix_order_sham[1];
    install(image, sizeof image, cached);

    p->rounds = GATE_ROUNDS;
    p->read = (uintptr_t)&p->load_sham;
    p->write = (uintptr_t)p->stores;
    p->mode = (uintptr_t)&p->mode_sham;
    p->command = ORDER_CENTER_WORD;
    p->stack_input = LOCAL_WORD;
    p->stack_output = 0;
    p->load_sham = ORDER_READ_WORD;
    p->mode_sham = 0;
    p->guard = CHECKED_WORD;
    p->mi_set = 0;
    /* The load sham produces the same word in the measured LW's register. */
    p->mi_clear = ORDER_READ_WORD;
    p->gate_set = p->gate_clear = p->write;
    for (unsigned i = 0; i < 3; ++i)
        p->stores[i] = CHECKED_WORD;

    r->entry = cached ? (uintptr_t)ACCU_SCRATCH(sp_absent_mix_code) : DMEM_CODE;
    r->read = p->read;
    r->write = p->write;
    r->center = p->mode;
    r->before = devices();
    if (!quiet(&r->before))
        return BAD_DEVICE;
    *launch_edge = (struct gate_edge){.lead = lead};
    r->outer.lo = TICKS_READ();
    launch_aligned(p, cached, r->entry);
    r->outer.hi = TICKS_READ();
    r->edge = *launch_edge;
    r->after = devices();
    r->time.open = p->timing.open;
    r->time.close = p->timing.close;
    r->time.ordered = p->timing.ordered;
    r->time.loaded = p->timing.loaded;
    r->source = p->load_sham;
    r->stack_output = p->stack_output;
    r->sink = p->stores[0];
    r->store_sink = p->stores[1];
    r->guard = p->guard;
    r->center_sink = p->mode_sham;

    unsigned errors = 0;
    if (!valid_gate_edge(&r->edge, r->before.refresh, r->time.open))
        errors |= BAD_SETUP;
    if (!same_setup(&r->before, &r->after) || r->before.sp != r->after.sp)
        errors |= BAD_DEVICE;
    if (r->source != ORDER_READ_WORD || r->time.loaded != ORDER_READ_WORD || r->sink != ORDER_READ_WORD ||
        r->stack_output != LOCAL_WORD || r->center_sink != ORDER_CENTER_WORD ||
        r->store_sink != (arm & ORDER_STORE ? 1 : CHECKED_WORD))
        errors |= BAD_EXECUTION;

    if (r->guard != CHECKED_WORD || p->stores[2] != CHECKED_WORD ||
        !intact_code(image, sizeof image, cached))
        errors |= BAD_GUARD;
    return errors;
}

MIX_CODE static void restore_order(void)
{
    restore_plan();
    restore_sp_code();
    accu_probe_restore_video();
}

MIX_CODE static void score_order(struct order_report *p)
{
    /* Count per 64 groups. Keep each bank and issuer separate. The
       final column of contrast bands is pair - store - load + sham. */
    static const struct {
        int16_t elapsed[ORDER_ARMS][2], contrast[ORDER_ARMS][2];
    } limits[ORDER_BANKS][ISSUERS] MIX_DATA = {
        {
            {{{16646, 16665}, {16743, 16759}, {17510, 17530}, {17703, 17722}},
             {{87, 109}, {850, 878}, {1042, 1071}, {84, 111}}},
            {{{2190, 2202}, {2426, 2442}, {3053, 3069}, {3198, 3214}},
             {{226, 248}, {853, 878}, {999, 1019}, {-108, -78}}},
        },
        {
            {{{17414, 17433}, {17701, 17721}, {18277, 18296}, {18565, 18586}},
             {{274, 303}, {850, 879}, {1138, 1166}, {-16, 16}}},
            {{{2285, 2299}, {2567, 2585}, {3147, 3164}, {3485, 3498}},
             {{273, 295}, {849, 877}, {1188, 1210}, {40, 64}}},
        },
    };

    for (unsigned bank = 0; bank < ORDER_BANKS; ++bank)
        for (unsigned issuer = 0; issuer < ISSUERS; ++issuer)
            for (unsigned v = 0; v < GATE_VISITS; ++v) {
                struct order_row *const rows = p->rows[bank][issuer][v];
                int64_t elapsed[ORDER_ARMS];
                const unsigned tail = issuer ? 2 : 60;
                for (unsigned arm = 0; arm < ORDER_ARMS; ++arm) {
                    struct order_row *const r = &rows[arm];
                    elapsed[arm] = r->time.close - r->time.open;
                    bool valid = timing_brackets(&r->time, &r->outer, p->rounds);
                    valid &= accu_timing_in_range(elapsed[arm], limits[bank][issuer].elapsed[arm][0],
                                                  limits[bank][issuer].elapsed[arm][1]);
                    valid &= accu_timing_in_range(r->time.ordered - r->time.close, tail, tail);
                    if (!valid)
                        r->flags |= BAD_TIMING;
                    p->flags |= r->flags;
                }
                const int64_t contrast[] = {
                    elapsed[1] - elapsed[0], elapsed[2] - elapsed[0], elapsed[3] - elapsed[0],
                    elapsed[3] + elapsed[0] - elapsed[1] - elapsed[2],
                };
                for (unsigned i = 0; i < ORDER_ARMS; ++i)
                    if (!accu_timing_in_range(contrast[i], limits[bank][issuer].contrast[i][0],
                                              limits[bank][issuer].contrast[i][1])) {
                        const unsigned arm = i < ORDER_ARMS - 1 ? i + 1 : ORDER_ARMS - 1;
                        rows[arm].flags |= BAD_TIMING;
                        p->flags |= BAD_TIMING;
                    }
            }
}

MIX_CODE static void sp_local_order(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != RAM_BYTES) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    /* The RSP stays halted for this scope. Mask interrupts on the CPU,
       leaving the MI mask and SP control registers untouched. */
    accu_probe_save_video();
    saved.plan_words = 0;
    saved.code_saved = false;
    accu_on_cleanup(restore_order);
    struct order_report *const p = &order_capture;
    memset(p, 0, sizeof *p);
    p->magic = ORDER_MAGIC;
    p->version = 1;
    p->profile = MIX_ORDER_PROFILE;
    p->count = ORDER_BANKS * ISSUERS * GATE_VISITS * ORDER_ARMS;
    p->rounds = GATE_ROUNDS;
    p->code_bytes = MIX_GATE_CODE_BYTES;

    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    p->mi_mask_before = mi[3];
    if (mi[1] != 0x02020102u || !accu_probe_quiet_ntsc_video()) {
        p->flags = BAD_SETUP;
        goto export;
    }
    p->opening = devices();
    if (!quiet(&p->opening)) {
        p->flags = BAD_DEVICE;
        goto export;
    }
    save_sp_code();
    accu_install_code((void *)MIX_GATE_LAUNCH, accu_sp_mix_gate_launch, MIX_GATE_LAUNCH_BYTES);

    for (unsigned bank = 0; bank < ORDER_BANKS; ++bank) {
        const uintptr_t address = bank ? IMEM_PLAN : DMEM_PLAN;
        save_plan(address, PLAN_WORDS);
        for (unsigned issuer = 0; issuer < ISSUERS; ++issuer)
            for (unsigned v = 0; v < GATE_VISITS; ++v)
                for (unsigned i = 0; i < ORDER_ARMS; ++i) {
                    const unsigned arm = v & 1 ? ORDER_ARMS - i - 1 : i;
                    struct order_row *const r = &p->rows[bank][issuer][v][arm];
                    r->sequence = p->complete + 1;
                    r->flags = run_order_arm(r, (void *)address, arm, issuer, v < 2 ? 384 : 1792);
                    p->flags |= r->flags;
                    if (r->flags)
                        goto export;
                    ++p->complete;
                }
        restore_plan();
    }
    p->closing = devices();
    p->mi_mask_after = mi[3];

    if (!same_setup(&p->opening, &p->closing) || p->mi_mask_before != p->mi_mask_after)
        p->flags |= BAD_DEVICE;
    score_order(p);
export:
    data_cache_hit_writeback(p, sizeof *p);
    accu_probe_capture(ACCU_SP_RDRAM_ABSENT_SPACING, p, sizeof *p);
    accu_exact_scored(result, p->flags, BAD_TIMING);
}


#include "sp_absent_fetch_handoff.inc"
#include "sp_absent_store_train.inc"
#include "sp_absent_ri_prefix.inc"
#include "sp_absent_lw_supply.inc"

__attribute__((section(".rodata.accu64.after_scopes.final.sp_absent_spacing")))

extern void (*const accu_sp_absent_spacing_legacy)(struct accu_result *);

MIX_CODE void accu_sp_absent_spacing_profile(struct accu_result *result)
{
    const unsigned profile = accu_test_argument();
    if (profile == MIX_SUPPLY_FORWARD || profile == MIX_SUPPLY_REVERSE)
        sp_lw_supply(result, profile);
    else if (profile == MIX_RI_PREFIX_FORWARD || profile == MIX_RI_PREFIX_REVERSE)
        sp_ri_prefix(result, profile);
    else if (profile == MIX_TRAIN_FORWARD || profile == MIX_TRAIN_REVERSE)
        sp_store_train(result, profile);
    else if (profile == MIX_FETCH_FORWARD || profile == MIX_FETCH_REVERSE)
        sp_fetch_handoff(result, profile);
    else if (profile == MIX_ORDER_PROFILE)
        sp_local_order(result);
    else if (profile == MIX_GATE_PROFILE)
        sp_gate_posting(result);
    else if (profile)
        sp_absent_mix(result, profile);
    else
        accu_sp_absent_spacing_legacy(result);
}
