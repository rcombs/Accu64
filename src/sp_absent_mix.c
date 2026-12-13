#include "device_overlap.h"
#include "memory_map.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdram_fixtures.h"
#include "scratch_code.h"
#include "sp_absent_mix_layout.h"

#include <libdragon.h>

#define MIX_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.sp_absent_mix")))
#define MIX_DATA __attribute__((section(".rodata.accu64.after_scopes.final.sp_absent_mix")))
#define CHECKED_WORD UINT32_C(0x23b7ca85)
#define LOCAL_WORD UINT32_C(0x671dfa92)

enum {
    MAGIC = 0x53414d31, /* SAM1 */
    RAM_BYTES = 0x800000, INSTALLED = 0x3e0800, ABSENT = INSTALLED + RAM_BYTES,
    DMEM_PLAN = 0xa4000100, DMEM_CODE = 0xa4000a00,
    REG_BASE = 0xa3f00000, REG_STRIDE = 0x800, INSTALLED_DEVICES = 4,
    FAR_SELECTOR = 0xa3f7fc00, MODE = FAR_SELECTOR + 12,
    MODE_WORD = 0xc6000000, MODE_CURRENT = 0x00c0c0c0,
    REFRESH_ENABLE = 0x20000, REFRESH_BANK = 0x10000,
    VISITS = 1, ISSUERS = 2, LENGTHS = 2, SCHEDULES = 2, ARMS = 4,
};
enum { LOCAL, ABSENT_READ, ABSENT_MODE, ABSENT_READ_MODE };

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

struct interval { uint32_t lo, hi; };
struct timing { uint32_t open, close, ordered, loaded; };
struct plan {
    uint32_t rounds, read, write, mode, command, stack_input, stack_output;
    struct timing timing;
    uint32_t load_sham, stores[3], mode_sham, guard, mi_set, mi_clear;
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
struct mix_report {
    uint32_t magic, version, flags, count, complete, ram, revision, code_bytes, mode_command, profile;
    struct preflight before, after;
    struct state opening, closing;
    struct row rows[VISITS][ARMS];
};
#define report (*(struct mix_report *)ACCU_SCRATCH(probe_packet))
enum { PLAN_WORDS = sizeof(struct plan) / 4, CODE_WORDS = ACCU_sp_absent_mix_code_BYTES / 4 + 2 };
struct recovery {
    uint32_t words[5], mi, plan[PLAN_WORDS], code[CODE_WORDS];
    bool canary_saved, plan_saved, code_saved;
};
#define saved (*(struct recovery *)ACCU_SCRATCH(sp_absent_mix_saved))
ACCU_SCRATCH_CHECK(sp_absent_mix_saved, 0x180, 32);
_Static_assert(sizeof(struct recovery) <= ACCU_sp_absent_mix_saved_BYTES, "Private cleanup storage");
_Static_assert(offsetof(struct plan, timing) == MIX_OPEN && offsetof(struct plan, load_sham) == MIX_BYTES &&
               offsetof(struct plan, mi_set) == MIX_MI_SET && offsetof(struct plan, mi_clear) == MIX_MI_CLEAR,
               "SP mixed-access assembly layout");
_Static_assert(sizeof(struct row) == 112 && offsetof(struct mix_report, rows) == 328 &&
               sizeof report <= ACCU_probe_packet_BYTES, "SAM1 wire and scratch layout");
_Static_assert(INSTALLED - 4 >= ACCU_EXPANSION_FIXTURE_BASE && INSTALLED + 16 < ACCU_BASE_RAM_BYTES - 0x10000 &&
               MODE < 0xa3f80000 && ABSENT >= RAM_BYTES, "Private installed guard and unicast MODE");

static inline void fence(void) { __asm__ volatile("sync" ::: "memory"); }

MIX_CODE static void restore(void)
{
    if (saved.canary_saved) {
        mi[0] = (saved.mi & 0x7f) | MI_WMODE_CLR_UPPER;
        fence();
        for (int i = -1; i < 4; ++i)
            installed[i] = saved.words[i + 1];
        fence();
    }
    if (saved.plan_saved) {
        volatile uint32_t *const plan = (void *)DMEM_PLAN;
        for (unsigned i = 0; i < PLAN_WORDS; ++i) {
            plan[i] = saved.plan[i];
            fence();
        }
    }
    if (saved.code_saved) {
        for (unsigned i = 0; i < CODE_WORDS; ++i) {
            sp_code[(int)i - 1] = saved.code[i];
            fence();
        }
    }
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

MIX_CODE static void install(bool grouped, bool cached)
{
    const uint32_t *const image = grouped ? accu_sp_mix_grouped : accu_sp_mix_interleaved;
    const unsigned words = report.code_bytes / sizeof(uint32_t);
    if (cached) {
        accu_install_code(ACCU_SCRATCH(sp_absent_mix_code), image, report.code_bytes);
    } else {
        sp_code[-1] = sp_code[words] = CHECKED_WORD;
        for (unsigned i = 0; i < words; ++i)
            sp_code[i] = image[i];
        fence();
    }
}

MIX_CODE static bool intact_code(bool grouped, bool cached)
{
    const uint32_t *const image = grouped ? accu_sp_mix_grouped : accu_sp_mix_interleaved;
    volatile const uint32_t *const backing = cached ? UncachedAddr(ACCU_SCRATCH(sp_absent_mix_code)) : sp_code;
    const unsigned words = report.code_bytes / sizeof(uint32_t);
    if (!cached && (sp_code[-1] != CHECKED_WORD || sp_code[words] != CHECKED_WORD))
        return false;
    for (unsigned i = 0; i < words; ++i)
        if (backing[i] != image[i])
            return false;
    return true;
}

MIX_CODE static unsigned run_arm(struct row *r, unsigned length, bool cached, unsigned arm)
{
    const uintptr_t entry = cached ? (uintptr_t)ACCU_SCRATCH(sp_absent_mix_code) : DMEM_CODE;
    const bool read_absent = arm == ABSENT_READ || arm == ABSENT_READ_MODE;
    const bool mode_absent = arm == ABSENT_MODE || arm == ABSENT_READ_MODE;
    /* SP memory only accepts the intended word accesses. An aggregate
       copy through libc can select wider or unaligned transactions. */
    local->rounds = lengths[length];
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
    r->rounds = local->rounds;
    r->entry = entry;
    r->read = local->read;
    r->write = local->write;
    r->mode = local->mode;
    for (int i = -1; i < 4; ++i)
        r->installed_before[i + 1] = installed[i];

    typedef void (*kernel)(volatile struct plan *, unsigned);
    r->outer.lo = TICKS_READ();
    ((kernel)entry)(local, cached);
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
    if (r->time.loaded || r->stack_output != LOCAL_WORD || r->mode_sham != (mode_absent ? 0 : MODE_WORD) ||
        r->stores[0] || r->stores[1] != 1 ||
        r->stores[2])
        errors |= BAD_EXECUTION;
    const uint32_t elapsed = r->time.close - r->time.open;
    const uint32_t outer = r->outer.hi - r->outer.lo;
    if ((!accu_timing_at_least(elapsed, r->rounds * 4) || !accu_timing_at_most(elapsed, outer) ||
         !accu_timing_at_most(outer, (1000000) - 1) || !accu_timing_at_most(r->time.open - r->outer.lo, outer) ||
         !accu_timing_at_most(r->time.ordered - r->outer.lo, outer) ||
         !accu_timing_at_most(r->time.ordered - r->time.close, (512) - 1)))
        errors |= BAD_TIMING;
    return errors;
}

MIX_CODE static void sp_absent_mix(struct accu_result *result, unsigned profile)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != RAM_BYTES) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_overlap_sp_claim(result))
        return;
    accu_probe_save_video();
    saved.canary_saved = saved.plan_saved = saved.code_saved = false;
    accu_on_cleanup(restore);
    memset(&report, 0, sizeof report);
    report.magic = MAGIC;
    report.version = 2;
    report.count = VISITS * ARMS;
    report.profile = profile;
    report.ram = get_memory_size();
    report.revision = mi[1];
    report.mode_command = MODE_WORD;
    report.code_bytes = 4 * (accu_sp_mix_interleaved_end - accu_sp_mix_interleaved);
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    const struct state initial = devices();
    if ((initial.mi & 0x380) || report.revision != 0x02020102u ||
        !report.code_bytes || report.code_bytes > ACCU_sp_absent_mix_code_BYTES ||
        report.code_bytes != 4 * (accu_sp_mix_grouped_end - accu_sp_mix_grouped) ||
        !accu_probe_quiet_ntsc_video()) {
        report.flags = BAD_SETUP;
        goto export;
    }
    saved.mi = initial.mi;
    for (int i = -1; i < 4; ++i)
        saved.words[i + 1] = installed[i];
    saved.canary_saved = true;
    for (int i = -1; i < 4; ++i)
        installed[i] = CHECKED_WORD ^ (unsigned)(i + 1);
    fence();
    if (!snapshot_selectors(&report.before)) {
        report.flags = BAD_ABSENT;
        goto export;
    }
    const unsigned settings = profile - ACCU_SP_ABSENT_MIX_FIRST;
    const unsigned issuer = settings / (LENGTHS * SCHEDULES);
    const unsigned length = settings / SCHEDULES % LENGTHS;
    const unsigned schedule = settings % SCHEDULES;
    report.opening = devices();
    if (!quiet(&report.opening)) {
        report.flags = BAD_DEVICE;
        goto export;
    }
    volatile const uint32_t *const plan = (void *)DMEM_PLAN;
    for (unsigned i = 0; i < PLAN_WORDS; ++i)
        saved.plan[i] = plan[i];
    saved.plan_saved = true;
    if (!issuer) {
        for (unsigned i = 0; i < CODE_WORDS; ++i)
            saved.code[i] = sp_code[(int)i - 1];
        saved.code_saved = true;
    }
    install(schedule, issuer);
    for (unsigned v = 0; v < VISITS; ++v)
        for (unsigned i = 0; i < ARMS; ++i) {
            const unsigned arm = v ? ARMS - i - 1 : i;
            struct row *const r = &report.rows[v][arm];
            r->sequence = v * ARMS + i + 1;
            r->flags = run_arm(r, length, issuer, arm);
            report.flags |= r->flags;
            if (r->flags & (BAD_DEVICE | BAD_GUARD | BAD_EXECUTION))
                goto export;
            ++report.complete;
        }
    report.closing = devices();
    if (!quiet(&report.closing) || report.opening.pc != report.closing.pc ||
        report.opening.mi != report.closing.mi || report.opening.ri_mode != report.closing.ri_mode ||
        report.opening.ri_config != report.closing.ri_config || report.opening.ri_select != report.closing.ri_select ||
        ((report.opening.refresh ^ report.closing.refresh) & ~REFRESH_BANK))
        report.flags |= BAD_DEVICE;
    if (!intact_code(schedule, issuer))
        report.flags |= BAD_GUARD;
    if (!snapshot_selectors(&report.after))
        report.flags |= BAD_ABSENT;
    for (unsigned slot = 0; slot <= INSTALLED_DEVICES + 1; ++slot)
        if (report.before.slots[slot].type != report.after.slots[slot].type ||
            ((report.before.slots[slot].mode ^ report.after.slots[slot].mode) & ~(uint32_t)MODE_CURRENT))
            report.flags |= BAD_DEVICE;
export:
    data_cache_hit_writeback(&report, sizeof report);
    accu_probe_capture(ACCU_SP_RDRAM_ABSENT_SPACING, &report, sizeof report);
    accu_exact_scored(result, report.flags, BAD_TIMING);
}


__attribute__((section(".rodata.accu64.after_scopes.final.sp_absent_spacing")))

extern void (*const accu_sp_absent_spacing_legacy)(struct accu_result *);

MIX_CODE void accu_sp_absent_spacing_profile(struct accu_result *result)
{
    const unsigned profile = accu_memory_map_argument();
    if (profile)
        sp_absent_mix(result, profile);
    else
        accu_sp_absent_spacing_legacy(result);
}
