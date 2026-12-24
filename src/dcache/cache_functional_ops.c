#include "cpu/semantic_cases.h"
#include "probe_capture.h"
#include "rdram_fixtures.h"
#include <string.h>

/* VR4300 UM ch. 16 CACHE, pp. 402–405: line selection ignores byte
 * offsets above bit 1, CDE replaces dirty conflicts without fetching the new line,
 * and I Hit Writeback publishes a matching valid line unconditionally.
 * Table 19-1 governs TagLo hazards; eight independent slots separate writes.
 * Appendix D's conversion restrictions do not apply. nemu64-test 4e5d72c
 * supplies the coverage questions, not the expected instruction results.
 * Every operation and its observations run in one generated assembly image.
 * C only prepares private backing pages and grades the captured values. */
enum { FIRST = 1665, ROWS = 3, MAX_SAMPLES = 304,
       ACCU_cfo_pages_OFFSET = 0x9000, ACCU_cfo_pages_BYTES = 0x6000 };
ACCU_SCRATCH_CHECK(cfo_pages, 0x6000, 0x1000);
ACCU_SCRATCH_BEFORE(semantic_trap, cfo_pages);
ACCU_SCRATCH_BEFORE(cfo_pages, probe_packet);
#define TARGET (ACCU_SCRATCH_BASE + ACCU_cfo_pages_OFFSET + 0x40)
_Static_assert((TARGET & 0x3fff) == 0x1040 && (SEM_CODE & 0x3fff) == 0,
               "Guest issuer and observed I-cache lines have distinct indices");

struct sample {
    uint32_t state, offset, op, normal, hits, cause, tag_before, tag_after;
    uint32_t observed[16], marker, reserved[3];
    struct semantic_trap trap;
};
struct packet {
    uint32_t magic, version, id, count, stride, complete;
    struct semantic_log log;
    struct sample samples[MAX_SAMPLES];
};
#define PACKET ((struct packet *)UncachedAddr(ACCU_SCRATCH(probe_packet)))
_Static_assert(sizeof(struct sample) == 176 && sizeof(struct packet) <= ACCU_probe_packet_BYTES,
               "CFO1 capture ABI and capacity");
static struct semantic_log logs[ROWS];
static uint32_t saved_lo, saved_hi;
static bool claimed;

static void cleanup(void)
{
    if (!claimed)
        return;
    /* Preserve any C spill that reused the D index after the guest returned. */
    __asm__ volatile("cache 0x01,0(%0); cache 0x00,0(%0); mtc0 %1,$28; mtc0 %2,$29;"
                     "nop; nop; nop; nop; nop; nop; nop; nop"
                     :: "r"(TARGET), "r"(saved_lo), "r"(saved_hi) : "memory");
    uint32_t lo, hi;
    __asm__ volatile("mfc0 %0,$28; mfc0 %1,$29" : "=r"(lo), "=r"(hi));
    semantic_cleanup_check(0xff40, lo, saved_lo);
    semantic_cleanup_check(0xff41, hi, saved_hi);
    claimed = false;
    semantic_cpu_end();
}

/* Runtime helpers below emit inline instructions; none execute in the guest. */
struct image { uint32_t words[SEM_CODE_BYTES / 4]; unsigned n; };
static void w(struct image *c, uint32_t word) { assert(c->n + 4 < SEM_CODE_BYTES / 4); c->words[c->n++] = word; }
static void li(struct image *c, unsigned reg, uint32_t value)
{
    w(c, SEM_I(15, 0, reg, value >> 16));
    w(c, SEM_I(13, reg, reg, value));
}
static void cache(struct image *c, unsigned op, unsigned offset) { w(c, SEM_I(0x2f, 8, op, offset)); }
static void tag(struct image *c, bool data, unsigned out)
{
    cache(c, data ? 5 : 4, 0);
    w(c, 0); w(c, 0);
    w(c, 0x400ce000); /* MFC0 t4,TagLo. */
    w(c, 0); w(c, 0);
    w(c, SEM_I(0x2b, 10, 12, out));
}
static void set_tag(struct image *c, uint32_t value)
{
    li(c, 12, value);
    w(c, 0x408ce000); /* MTC0 t4,TagLo. */
    for (unsigned i = 0; i < 8; ++i) w(c, 0);
}
static void read_words(struct image *c, unsigned base, unsigned in, unsigned out, unsigned words)
{
    w(c, 15); /* SYNC drains earlier uncached writes and cache writebacks. */
    for (unsigned i = 0; i < words; ++i) {
        w(c, SEM_I(0x23, base, 12, in + i * 4));
        w(c, 0);
        w(c, SEM_I(0x2b, 10, 12, 32 + out * 4 + i * 4));
    }
}
static uint32_t pattern(unsigned kind, unsigned word) { return 0x12340000u + kind * 0x11110000u + word * 0x101u; }
static uint32_t itext(unsigned kind, unsigned word)
{
    return word == 0 ? SEM_I(13, 0, 11, 0x4444 + kind * 0x1111)
                    : word == 1 ? SEM_R(14, 0, 0, 0, 8) : 0;
}
static uint32_t ptag(uint32_t addr, bool data) { return ((addr & 0x1fffffff) >> 12 << 8) | (data ? 0xc0 : 0x80); }

static void prepare(bool instructions)
{
    data_cache_hit_writeback_invalidate((void *)TARGET, 32);
    data_cache_hit_writeback_invalidate((void *)(TARGET + 0x2000), 32);
    data_cache_hit_writeback_invalidate((void *)(TARGET + 0x4000), 32);
    volatile uint32_t *ram = (void *)(TARGET | 0x20000000u);
    for (unsigned page = 0; page < 3; ++page) {
        volatile uint32_t *line = ram + page * 0x800;
        for (int i = -8; i < 16; ++i)
            line[i] = i >= 0 && i < 8 ?
                (instructions ? itext(page, i) : pattern(page, i)) : 0x789abcde;
    }
    __asm__ volatile("sync" ::: "memory");
}
static void run(struct image *c, struct sample *a, struct semantic_log *l, unsigned arm,
                bool fault, bool delay)
{
    struct semantic_cpu s = semantic_cpu_init();
    s.gpr[0] = (int64_t)(int32_t)TARGET;
    s.gpr[1] = (int64_t)(int32_t)(TARGET | 0x20000000u);
    s.gpr[2] = (int64_t)(int32_t)(uintptr_t)a;
    s.gpr[3] = SEM_SENTINEL;
    semantic_cpu_run(&s, c->words, c->n);
    a->normal = s.normal; a->hits = semantic_cpu_trap()->hits; a->cause = semantic_cpu_trap()->cause;
    a->trap = *semantic_cpu_trap();
    semantic_frame(l, arm, &s, fault ? 4 : 0, 0, SEM_CODE, delay);
    if (fault) {
        semantic_check(l, arm, 7, a->trap.badvaddr,
                       (uint64_t)(int64_t)(int32_t)(TARGET + a->offset));
        semantic_check(l, arm, 8, s.gpr[3], SEM_SENTINEL);
        semantic_check(l, arm, 9, a->trap.vector, 2);
    }
    volatile const uint32_t *ram = (void *)(TARGET | 0x20000000u);
    for (unsigned p = 0; p < 3; ++p) {
        volatile const uint32_t *line = ram + p * 0x800;
        for (int i = -8; i < 16; ++i)
            if (i < 0 || i >= 8)
                semantic_check(l, arm, 100 + p * 32 + i + 8, line[i], 0x789abcde);
    }
}

static void cde(struct sample *a, struct semantic_log *l, unsigned arm)
{
    prepare(false);
    struct image c = {0};
    cache(&c, 1, 0);
    /* 0 invalid; 1 clean hit; 2 dirty hit; 3 dirty conflict. */
    if (a->state) {
        unsigned offset = a->state == 3 ? 0x2000 : 0;
        w(&c, SEM_I(0x23, 8, 12, offset));
        if (a->state >= 2) {
            li(&c, 12, pattern(3, 0));
            w(&c, SEM_I(0x2b, 8, 12, offset));
        }
    }
    tag(&c, true, 24);
    cache(&c, 0x0d, a->offset);
    tag(&c, true, 28);
    read_words(&c, 9, 0x2000, 0, 4);
    /* The silicon retains hidden clean/dirty state on a CDE hit, despite
       publishing PState=3. A changed backing image exposes that distinction. */
    for (unsigned i = 0; i < 4; ++i) {
        li(&c, 12, pattern(4, i)); w(&c, SEM_I(0x2b, 9, 12, i * 4));
    }
    if (a->state == 1 || a->state == 2) cache(&c, 0x19, a->offset);
    read_words(&c, 9, 0, 4, 4);
    /* CDE does not define fresh line contents. Overwrite the whole line
       before publishing it; no expected result uses uninitialized data. */
    for (unsigned i = 0; i < 4; ++i) {
        li(&c, 12, pattern(5, i)); w(&c, SEM_I(0x2b, 8, 12, i * 4));
    }
    cache(&c, 0x19, a->offset);
    read_words(&c, 9, 0, 8, 4);
    read_words(&c, 8, 0, 12, 4);
    run(&c, a, l, arm, false, false);
    semantic_check(l, arm, 8, a->tag_after & 0x0fffffc0, ptag(TARGET, true));
    for (unsigned i = 0; i < 4; ++i) {
        semantic_check(l, arm, 10+i, a->observed[i], a->state == 3 && !i ? pattern(3, 0) : pattern(1, i));
        semantic_check(l, arm, 14+i, a->observed[4+i], a->state == 2 ?
                       (!i ? pattern(3, 0) : pattern(0, i)) : pattern(4, i));
        semantic_check(l, arm, 18+i, a->observed[8+i], pattern(5, i));
        semantic_check(l, arm, 22+i, a->observed[12+i], pattern(5, i));
    }
}

static void iwriteback(struct sample *a, struct semantic_log *l, unsigned arm)
{
    prepare(true);
    struct image c = {0};
    cache(&c, 0, 0); cache(&c, 0x14, 0);
    if (a->state == 1) cache(&c, 0, 0);
    if (a->state == 2) cache(&c, 0x14, 0x4000);
    tag(&c, false, 24);
    for (unsigned i = 0; i < 8; ++i) {
        li(&c, 12, itext(1, i)); w(&c, SEM_I(0x2b, 9, 12, i * 4));
    }
    read_words(&c, 9, 0, 0, 8);
    cache(&c, 0x18, a->offset + (a->state == 3 ? 0x4000 : 0));
    tag(&c, false, 28);
    read_words(&c, 9, 0, 8, 8);
    /* Execute the same target after writeback. It must still be resident
       on a hit, while invalid/conflict controls refill the patched code. */
    w(&c, SEM_R(8, 0, 14, 0, 9)); w(&c, 0);
    w(&c, SEM_I(0x2b, 10, 11, 96));
    cache(&c, 0, 0);
    run(&c, a, l, arm, false, false);
    uint32_t expected_tag = ptag(TARGET + (a->state == 2 ? 0x4000 : 0), false);
    if (a->state == 1) expected_tag &= ~0xc0u;
    semantic_check(l, arm, 8, a->tag_before & 0x0fffffc0, expected_tag);
    semantic_check(l, arm, 9, a->tag_after & 0x0fffffc0, expected_tag);
    semantic_check(l, arm, 10, a->marker, a->state == 1 || a->state == 2 ? 0x5555 : 0x4444);
    for (unsigned i = 0; i < 8; ++i) {
        semantic_check(l, arm, 12+i, a->observed[i], itext(1, i));
        semantic_check(l, arm, 20+i, a->observed[8+i], itext(a->state == 0 ? 0 : 1, i));
    }
}

static void alignment(struct sample *a, struct semantic_log *l, unsigned arm)
{
    const bool data = a->op & 1;
    prepare(false);
    struct image c = {0};
    if (a->offset & 3) {
        /* CACHE requires a word-aligned effective address. Cover direct
           faults and branch-slot EPC/BD at every other low-bit shape. */
        bool delay = a->offset & 2;
        if (delay) w(&c, SEM_I(4, 0, 0, 3));
        cache(&c, a->op, a->offset);
        w(&c, SEM_I(13, 0, 11, 0xbad));
        w(&c, SEM_R(15, 0, 0, 0, 8)); w(&c, 0);
        w(&c, SEM_I(13, 0, 11, 0xbad));
        run(&c, a, l, arm, true, delay);
        return;
    }
    cache(&c, data ? 1 : 0, 0);
    if (data) {
        w(&c, SEM_I(0x23, 8, 12, 0));
        li(&c, 12, pattern(3, 0)); w(&c, SEM_I(0x2b, 8, 12, 0));
    } else cache(&c, 0x14, 0);
    tag(&c, data, 24);
    li(&c, 12, pattern(4, 0)); w(&c, SEM_I(0x2b, 9, 12, 0));
    w(&c, 15);
    set_tag(&c, ptag(TARGET + 0x4000, data));
    cache(&c, a->op, a->offset);
    if (a->op == 4 || a->op == 5) {
        w(&c, 0); w(&c, 0); w(&c, 0x400ce000); w(&c, 0); w(&c, 0);
        w(&c, SEM_I(0x2b, 10, 12, 28));
    } else tag(&c, data, 28);
    read_words(&c, 9, 0, 0, 8);
    /* All retagged data still names private RAM. Drain it before C resumes. */
    cache(&c, data ? 1 : 0, 0);
    run(&c, a, l, arm, false, false);
    uint32_t expected = ptag(TARGET, data);
    if (a->op == 0 || a->op == 1 || a->op == 16 || a->op == 17 || a->op == 21)
        expected &= ~0xc0u;
    if (a->op == 8 || a->op == 9) expected = ptag(TARGET + 0x4000, data);
    semantic_check(l, arm, 8, a->tag_before & 0x0fffffc0, ptag(TARGET, data));
    semantic_check(l, arm, 9, a->tag_after & 0x0fffffc0, expected);
    bool wb = a->op == 1 || a->op == 21 || a->op == 25;
    for (unsigned i = 0; i < 8; ++i)
        semantic_check(l, arm, 12+i, a->observed[i], !i ?
                       pattern(a->op == 24 ? 0 : wb ? 3 : 4, 0) : pattern(0, i));
}

static void test(struct accu_result *r, unsigned row)
{
    semantic_reset(&logs[row], FIRST + row);
    if (!semantic_cpu_begin(r)) return;
    __asm__ volatile("mfc0 %0,$28; mfc0 %1,$29" : "=r"(saved_lo), "=r"(saved_hi));
    claimed = true; accu_on_cleanup(cleanup);
    memset(PACKET, 0, sizeof *PACKET);
    PACKET->magic = 0x43464f31; PACKET->version = 2;
    PACKET->id = FIRST + row; PACKET->stride = sizeof(struct sample);
    static const unsigned ops[] = {0,1,4,5,8,9,13,16,17,20,21,24,25};
    for (unsigned variant = 0; variant < (row == 2 ? sizeof ops / sizeof *ops : 4); ++variant) {
        unsigned op = row == 2 ? ops[variant] : row ? 0x18 : 0x0d;
        for (unsigned offset = 0; offset < (op & 1 ? 16 : 32); offset += row == 2 ? 1 : 4) {
            unsigned arm = PACKET->count++;
            assert(arm < MAX_SAMPLES);
            struct sample *a = &PACKET->samples[arm];
            a->state = variant; a->offset = offset; a->op = op;
            if (!row) cde(a, &logs[row], arm);
            else if (row == 1) iwriteback(a, &logs[row], arm);
            else alignment(a, &logs[row], arm);
        }
    }
    cleanup(); semantic_finish(r, &logs[row]);
    PACKET->log = logs[row]; PACKET->complete = 1;
    accu_probe_capture(FIRST + row, PACKET,
                       offsetof(struct packet, samples) + PACKET->count * sizeof(struct sample));
}
static void create_dirty(struct accu_result *r) { test(r, 0); }
static void instruction_writeback(struct accu_result *r) { test(r, 1); }
static void byte_offsets(struct accu_result *r) { test(r, 2); }
#include "cache_zero_load.inc"

void accu_cache_functional_emit(unsigned id, const struct accu_result *r, struct text_chunk *c,
                                accu_text_line emit)
{
    if (r->kind != ACCU_SKIPPED && r->kind != ACCU_PENDING && id >= FIRST && id < FIRST + ROWS)
        semantic_emit(id, &logs[id - FIRST], c, emit);
}
#define ROW(id, name, fn) {id, name, fn, .emit=accu_cache_functional_emit, .flags=ACCU_TEST_QUIET}
ACCU_TEST_TABLE(accu_cache_functional_tests) = {
    ROW(1665, "cache.create-dirty-exclusive.functional", create_dirty),
    ROW(1666, "cache.icache-hit-writeback.functional", instruction_writeback),
    ROW(1667, "cache.byte-offset-selection", byte_offsets),
    {ZLA_ID, "cache.gpr-zero-load", zero_load_allocation, .flags = ACCU_TEST_QUIET},
    {0},
};
