#include "contention/device_overlap.h"
#include "fault.h"
#include "probe_devices.h"
#include "probe_capture.h"
#include "rdram_fixtures.h"

#include <rdk.h>
#include "../../tests/cached_word_pair/byte-layout.h"

enum {
    VISITS = 4, SINGLE_VISITS = 8, SPACING = 2, LANES = 4,
    WORDS = 16, STACK_WORD = 8, ALIAS = 0x2000 / 4,
    VI_REGS = 14, VI_CONTROL = 0x13016, TLB_SLOT = 31,
};
enum { WARM, COLD_CLEAN, COLD_DIRTY, RESIDENCIES };
#define FIRST_WORD UINT32_C(0xa52e39c6)
#define NEXT_WORD UINT32_C(0xb4d51f82)
#define STACK_TAG UINT32_C(0x1d6f38ae)
#define BYTE_TAG UINT32_C(0x6b)
#define VICTIM_TAG UINT32_C(0xe637a592)
#define GUARD(i) (UINT32_C(0x70bce625) ^ (i))

struct repeated { uint32_t start, end, first, second; };
struct single { uint32_t open[3], close[3], loaded, consumed; };
typedef void repeat_fn(volatile void *, uint32_t, volatile struct repeated *, uintptr_t);
typedef void single_fn(volatile void *, uint32_t, volatile struct single *, uintptr_t);

#define DECLARE(name) extern repeat_fn name##_adjacent, name##_spaced;
DECLARE(integer)
DECLARE(lw_lw_split)
DECLARE(sw_lw_split)
DECLARE(lb_same_byte)
DECLARE(lb_same_word)
DECLARE(lb_same_line)
DECLARE(lb_split)
DECLARE(lb_dependent)
DECLARE(warm_byte_store)
#undef DECLARE

extern const uint8_t single_byte_adjacent[], single_byte_adjacent_end[];
extern const uint8_t single_byte_spaced[], single_byte_spaced_end[];

static const struct body { const uint8_t *start, *end; } single_bodies[SPACING] = {
    {single_byte_adjacent, single_byte_adjacent_end}, {single_byte_spaced, single_byte_spaced_end},
};

#define REPEAT(name) {name##_adjacent, name##_spaced}
static const struct repeat_case {
    repeat_fn *body[SPACING];
    uintptr_t base;
    uint32_t final_word;
} repeats[] = {
    {REPEAT(integer), BYTE_ARENA, FIRST_WORD},
    {REPEAT(lw_lw_split), BYTE_ARENA, FIRST_WORD},
    {REPEAT(sw_lw_split), BYTE_ARENA, BYTE_TAG},
    {REPEAT(lb_same_byte), BYTE_ARENA, FIRST_WORD},
    {REPEAT(lb_same_word), BYTE_ARENA, FIRST_WORD},
    {REPEAT(lb_same_line), BYTE_ARENA, FIRST_WORD},
    {REPEAT(lb_split), BYTE_ARENA, FIRST_WORD},
    {REPEAT(lb_split), BYTE_TLB_DATA, FIRST_WORD},
    {REPEAT(lb_dependent), BYTE_TLB_DATA, FIRST_WORD},
    {REPEAT(warm_byte_store), BYTE_ARENA + 0, 0x6b2e39c6},
    {REPEAT(warm_byte_store), BYTE_ARENA + 1, 0xa56b39c6},
    {REPEAT(warm_byte_store), BYTE_ARENA + 2, 0xa52e6bc6},
    {REPEAT(warm_byte_store), BYTE_ARENA + 3, 0xa52e396b},
};
#undef REPEAT
enum { REPEATS = sizeof repeats / sizeof *repeats, BYTE_STORES = 9 };

#define arena (*(volatile uint32_t (*)[ALIAS + WORDS])(uintptr_t)BYTE_ARENA)
#define code (*(uint8_t (*)[160])(uintptr_t)BYTE_CODE)
#define framebuffer (*(uint16_t (*)[320 * 240])(accu_scratch + 0x40000))
static volatile uint32_t *const vi = (void *)0xa4400000u, *const ai = (void *)0xa4500000u;
static volatile uint32_t *const dp = (void *)0xa4100000u;
static volatile const uint32_t *const sp = (void *)0xa4040010u, *const mi = (void *)0xa4300008u;
static volatile const uint32_t *const pi = (void *)0xa4600010u, *const si = (void *)0xa4800018u;
struct devices {
    uint32_t sp, dpc, start, end, current, clock, busy, pipe, ai_len, ai_status, pi, si, mi;
};
#include "../../tests/dcache_zero_vi/quiet-vi.inc"

struct repeat_row {
    uint32_t sequence;
    struct repeated clock;
    uint32_t destination, stack, data_errors;
};
struct single_row {
    uint32_t sequence;
    struct single clock;
    uint32_t tags_before[2], tags_after[2];
    uint32_t old_victim, published_victim, destination, stack, data_errors;
};
struct packet {
    uint32_t magic, version, ready, failures, tv, memory, complete_repeat, complete_single;
    uint32_t arena_bus, stack, alias, translated, code_bus, video[3], tlb[4];
    struct devices before, after;
    struct repeat_row repeat[VISITS][REPEATS][SPACING];
    struct single_row single[SINGLE_VISITS][RESIDENCIES][LANES][SPACING];
};
#define storage (*(struct packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof(struct repeat_row) == 32 && sizeof(struct single_row) == 72, "Byte pair row layout");
_Static_assert(sizeof storage == 17336, "Byte pair packet layout");

struct tlb_state { uint64_t hi; uint32_t index, mask, even, odd; };

static struct tlb_state tlb_read(void)
{
    struct tlb_state s;
    __asm__ volatile("dmfc0 %0,$10" : "=r"(s.hi));
    s.index = C0_INDEX();
    s.mask = C0_PAGEMASK();
    s.even = C0_ENTRYLO0();
    s.odd = C0_ENTRYLO1();
    return s;
}

static void tlb_write(struct tlb_state s)
{
    __asm__ volatile("dmtc0 %0,$10; nop; nop; nop" :: "r"(s.hi) : "memory");
    C0_WRITE_INDEX(s.index);
    C0_WRITE_PAGEMASK(s.mask);
    C0_WRITE_ENTRYLO0(s.even);
    C0_WRITE_ENTRYLO1(s.odd);
}

static struct tlb_state saved_tlb, saved_slot;
static bool alias_installed;

static void restore(void)
{
    if (alias_installed) {
        tlb_write(saved_slot);
        C0_TLBWI();
        alias_installed = false;
    }
    tlb_write(saved_tlb);
    accu_overlap_ai_restore();
    accu_probe_restore_video();
}

static bool install_alias(volatile struct packet *r, struct tlb_state caller, struct tlb_state *old)
{
    if (C0_WIRED() > TLB_SLOT)
        return false;
    /* A cached 4 KiB odd page preserves every D-cache index bit. */
    const struct tlb_state map = {
        .hi = BYTE_TLB_BASE | (caller.hi & 0xff), .index = TLB_SLOT,
        .odd = ((PhysicalAddr(arena) >> 12) << 6) | (3 << 3) | 2,
    };
    tlb_write(map);
    C0_TLBP();
    if (!(C0_INDEX() & C0_INDEX_PROBE_FAILED))
        return false;
    C0_WRITE_INDEX(TLB_SLOT);
    C0_TLBR();
    *old = tlb_read();
    tlb_write(map);
    C0_TLBWI();
    C0_TLBR();

    const struct tlb_state readback = tlb_read();
    r->tlb[0] = readback.hi;
    r->tlb[1] = readback.mask;
    r->tlb[2] = readback.even;
    r->tlb[3] = readback.odd;
    return true;
}

static uint32_t tag(volatile const uint32_t *address)
{
    uint32_t result;
    __asm__ volatile("cache 0x05,0(%1); nop; nop; nop; mfc0 %0,$28; nop"
                     : "=r"(result) : "r"(address) : "memory");
    return result;
}

static uint32_t initial(unsigned word)
{
    if (word == 0)
        return FIRST_WORD;
    if (word == 1)
        return NEXT_WORD;
    if (word == STACK_WORD)
        return STACK_TAG;
    return GUARD(word);
}

static void prepare(unsigned state)
{
    data_cache_hit_writeback_invalidate((void *)arena, WORDS * 4);
    data_cache_hit_writeback_invalidate((void *)(arena + ALIAS), WORDS * 4);
    volatile uint32_t *const ram = UncachedAddr(arena);
    for (unsigned i = 0; i < WORDS; ++i) {
        ram[i] = initial(i);
        ram[ALIAS + i] = GUARD(ALIAS + i);
    }
    fence();
    (void)arena[STACK_WORD];

    if (state == WARM)
        (void)arena[0];
    else if (state == COLD_CLEAN)
        (void)arena[ALIAS];
    else
        arena[ALIAS] = VICTIM_TAG;
    fence();
}

static unsigned check_backing(uint32_t first, unsigned state)
{
    data_cache_hit_writeback_invalidate((void *)arena, WORDS * 4);
    fence();
    volatile const uint32_t *const ram = UncachedAddr(arena);
    unsigned errors = 0;
    for (unsigned i = 0; i < WORDS; ++i) {
        errors += ram[i] != (i == 0 ? first : initial(i));
        errors += ram[ALIAS + i] != (state == COLD_DIRTY && i == 0 ? VICTIM_TAG : GUARD(ALIAS + i));
    }
    return errors;
}

static void repeat_arm(const struct repeat_case *test, unsigned spacing, volatile struct repeat_row *row)
{
    prepare(WARM);
    test->body[spacing]((void *)test->base, BYTE_TAG, &row->clock, (uintptr_t)&arena[STACK_WORD]);
    row->destination = arena[0];
    row->stack = arena[STACK_WORD];
    row->data_errors = check_backing(test->final_word, WARM);
}

static void single_arm(unsigned state, unsigned lane, unsigned spacing, volatile struct single_row *row)
{
    const struct body *const body = &single_bodies[spacing];
    const size_t bytes = (uintptr_t)body->end - (uintptr_t)body->start;
    if (bytes > sizeof code) {
        row->data_errors = 1;
        return;
    }
    memcpy(code, body->start, bytes);

    data_cache_hit_writeback(code, bytes);
    inst_cache_hit_invalidate(code, bytes);
    prepare(state);
    volatile const uint32_t *const ram = UncachedAddr(arena);
    row->old_victim = ram[ALIAS];
    row->tags_before[0] = tag(arena);
    row->tags_before[1] = tag(arena + STACK_WORD);
    ((single_fn *)(uintptr_t)code)((volatile uint8_t *)arena + lane, BYTE_TAG, &row->clock,
                                 (uintptr_t)&arena[STACK_WORD]);
    row->tags_after[0] = tag(arena);
    row->tags_after[1] = tag(arena + STACK_WORD);
    row->published_victim = ram[ALIAS];
    row->destination = arena[0];
    row->stack = arena[STACK_WORD];
    row->data_errors = check_backing(repeats[BYTE_STORES + lane].final_word, state);
}

/* Use the individual accesses as controls for the pair. A second access in the
 * same line can use the first allocation even if it selects a different byte. */
static void sweep(volatile struct packet *r)
{
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned i = 0; i < REPEATS * SPACING; ++i) {
            const unsigned cell = visit & 1 ? REPEATS * SPACING - i - 1 : i;
            const unsigned kind = cell / SPACING, mode = cell % SPACING;
            volatile struct repeat_row *const row = &r->repeat[visit][kind][mode];
            row->sequence = ++r->complete_repeat;
            repeat_arm(&repeats[kind], mode, row);
            if (row->data_errors)
                r->failures |= 4;
        }

    const unsigned cells = RESIDENCIES * LANES * SPACING;
    for (unsigned visit = 0; visit < SINGLE_VISITS; ++visit)
        for (unsigned i = 0; i < cells; ++i) {
            const unsigned cell = visit & 1 ? cells - i - 1 : i;
            const unsigned state = cell / (LANES * SPACING), lane = cell / SPACING % LANES, mode = cell % SPACING;
            volatile struct single_row *const row = &r->single[visit][state][lane][mode];
            row->sequence = ++r->complete_single;
            single_arm(state, lane, mode, row);
            if (row->data_errors)
                r->failures |= 8;
        }
}

static void test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (get_memory_size() != 0x800000u) {
        accu_skip(result, ACCU_SKIP_EXPANSION);
        return;
    }

    if (!accu_probe_claim_ai_video(result))
        return;
    memset(&storage, 0, sizeof storage);
    data_cache_hit_writeback_invalidate(&storage, sizeof storage);
    volatile struct packet *const r = UncachedAddr(&storage);
    r->magic = 0x43425031;
    r->version = 1;
    r->tv = get_tv_type();
    r->memory = get_memory_size();
    r->arena_bus = (uintptr_t)arena;
    r->stack = (uintptr_t)(arena + STACK_WORD);
    r->alias = (uintptr_t)(arena + ALIAS);
    r->translated = BYTE_TLB_DATA;
    r->code_bus = (uintptr_t)code;

    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    uint32_t blank[VI_REGS];
    saved_tlb = tlb_read();
    accu_on_cleanup(restore);
    if (r->tv != TV_NTSC || r->memory != 0x800000 || !drain_empty_ai() || !configure_vi(blank)) {
        r->failures = 1;
    } else {
        vi[10] = 0x03ff0000;
        fence();

        if (!wait_line(2) || !wait_line(0) || !wait_line(2) || !wait_line(0)) {
            r->failures = 1;
        } else {
            vi[0] = 0;
            fence();
            r->video[0] = vi[0];
            r->video[1] = vi[9];
            r->video[2] = vi[10];
            sample_devices(&r->before);
            if (quiet(&r->before))
                alias_installed = install_alias(r, saved_tlb, &saved_slot);
            if (alias_installed)
                sweep(r);
            else
                r->failures = 2;
            sample_devices(&r->after);
            if (!quiet(&r->after))
                r->failures |= 2;
        }
    }

    r->ready = 1;
    fence();
    accu_probe_capture(ACCU_CACHED_BYTE_PAIR, &storage, sizeof storage);
    accu_exact(result, r->failures, 0);
}

ACCU_TEST_TABLE(accu_cached_byte_pair_tests) = {
    ACCU_EXPANSION_TEST(ACCU_CACHED_BYTE_PAIR, "cpu.cached-byte-pair", test, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI),
    {0},
};
