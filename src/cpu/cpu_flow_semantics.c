#include "rdram_fixtures.h"
#include "scratch_code.h"
#include "semantic_cases.h"
#include <string.h>

enum { FIRST = 2320, ROWS = 6 };
static struct semantic_log logs[ROWS];

/* A transfer in a delay slot leaves two candidate destinations. The code at each
 * destination must be distinguishable to tell which path supplied the next
 * instruction. */
static void nested(struct accu_result *r)
{
    struct semantic_log *l = &logs[0];
    semantic_reset(l, FIRST);
    if (!semantic_cpu_begin(r))
        return;
    unsigned arm = 0;
    for (unsigned outer = 0; outer < 4; ++outer)
        for (unsigned inner = 0; inner < 6; ++inner) {
            struct semantic_cpu s = semantic_cpu_init();
            s.gpr[0] = (int32_t)(SEM_CODE + 32);
            s.gpr[1] = (int32_t)(SEM_CODE + 64);
            s.gpr[2] = 0;
            s.gpr[3] = 0x314159;
            uint32_t code[24] = {SEM_R(11, 0, 31, 0, 0x25)};
            code[1] = outer < 2 ? semantic_jump(outer ? 3 : 2, SEM_CODE + 32)
                                : SEM_R(8, 0, outer == 3 ? 31 : 0, 0, outer == 3 ? 9 : 8);
            code[2] = inner < 2   ? semantic_jump(inner ? 3 : 2, SEM_CODE + 64)
                      : inner < 4 ? SEM_R(9, 0, inner == 3 ? 9 : 0, 0, inner == 3 ? 9 : 8)
                                  : SEM_I(inner == 4 ? 4 : 5, 0, 0, 7);
            code[3] = SEM_R(15, 0, 0, 0, 8);
            code[8] = SEM_I(13, 10, 10, 1);
            code[9] = semantic_jump(2, SEM_CODE + 80);
            /* A relative branch in the outer delay slot uses the outer target
             * as its PC base. The wrong original-PC base reaches the +4
             * marker instead, and both paths capture the link at the tail. */
            code[12] = SEM_I(13, 10, 10, 4);
            code[13] = semantic_jump(2, SEM_CODE + 80);
            code[16] = SEM_I(13, 10, 10, 2);
            code[17] = semantic_jump(2, SEM_CODE + 80);
            code[20] = SEM_R(31, 0, 11, 0, 0x25);
            semantic_cpu_run(&s, code, 24);
            semantic_frame(l, arm, &s, 0, 0, SEM_CODE, false);
            semantic_check(l, arm, 8, s.gpr[2], inner == 5 ? 1 : 3);
            uint64_t link = inner == 1                 ? (uint64_t)(int64_t)(int32_t)(SEM_CODE + 36)
                            : outer == 1 || outer == 3 ? (uint64_t)(int64_t)(int32_t)(SEM_CODE + 12)
                                                       : 0x314159;
            semantic_check(l, arm, 9, s.gpr[3], link);
            semantic_check(l, arm++, 10, s.gpr[1],
                           inner == 3 ? (uint64_t)(int64_t)(int32_t)(SEM_CODE + 36)
                                      : (uint64_t)(int64_t)(int32_t)(SEM_CODE + 64));
        }

    semantic_cpu_end();
    semantic_finish(r, l);
}

static void indirect(struct accu_result *r)
{
    struct semantic_log *l = &logs[1];
    semantic_reset(l, FIRST + 1);
    if (!semantic_cpu_begin(r))
        return;

    unsigned arm = 0;
    for (unsigned link = 0; link < 2; ++link)
        for (unsigned change = 0; change < 3; ++change) {
            struct semantic_cpu s = semantic_cpu_init();
            s.gpr[0] = (int32_t)(SEM_CODE + 32);
            s.gpr[2] = 0;
            uint32_t code[16] = {SEM_R(8, 0, link ? 11 : 0, 0, link ? 9 : 8)};
            code[1] = change == 0   ? SEM_I(9, 8, 8, 4)
                      : change == 1 ? SEM_I(9, 0, link ? 11 : 8, 0x1234)
                                    : SEM_R(11, 0, 9, 0, 0x25);
            code[2] = SEM_R(15, 0, 0, 0, 8);
            code[8] = SEM_I(13, 10, 10, 1);
            code[9] = SEM_I(13, 10, 10, 2);
            semantic_cpu_run(&s, code, 16);
            semantic_frame(l, arm, &s, 0, 0, SEM_CODE, false);
            semantic_check(l, arm, 8, s.gpr[2], 3);
            if (link)
                semantic_check(l, arm, 9, s.gpr[3],
                               change == 1 ? 0x1234 : (uint64_t)(int64_t)(int32_t)(SEM_CODE + 8));
            if (link && change == 2)
                semantic_check(l, arm, 10, s.gpr[1], s.gpr[3]);
            ++arm;
        }

    semantic_cpu_end();
    semantic_finish(r, l);
}

/* Check the link register even on the untaken path. A correct destination PC
 * alone says nothing about whether the branch wrote its return address. */
static void conditional_links(struct accu_result *r)
{
    struct semantic_log *l = &logs[2];
    semantic_reset(l, FIRST + 2);
    if (!semantic_cpu_begin(r))
        return;
    unsigned arm = 0;
    for (unsigned likely = 0; likely < 2; ++likely)
        for (unsigned ge = 0; ge < 2; ++ge)
            for (unsigned negative = 0; negative < 2; ++negative)
                for (unsigned alias = 0; alias < 2; ++alias) {
                    struct semantic_cpu s = semantic_cpu_init();
                    s.gpr[0] = s.gpr[1] = negative ? UINT64_MAX : 1;
                    s.gpr[2] = 0;
                    uint32_t code[] = {SEM_R(9, 0, 31, 0, 0x25),
                                       SEM_I(1, alias ? 31 : 8, 16 + ge + likely * 2, 4),
                                       SEM_I(13, 10, 10, 1),
                                       SEM_I(13, 10, 10, 2),
                                       semantic_jump(2, SEM_CODE + 32),
                                       0,
                                       SEM_I(13, 10, 10, 4),
                                       0,
                                       SEM_R(31, 0, 11, 0, 0x25)};
                    semantic_cpu_run(&s, code, 9);
                    semantic_frame(l, arm, &s, 0, 0, SEM_CODE, false);
                    bool taken = ge ? !negative : negative;
                    semantic_check(l, arm, 8, s.gpr[2], taken ? 5 : likely ? 2 : 3);
                    semantic_check(l, arm++, 9, s.gpr[3],
                                   (uint64_t)(int64_t)(int32_t)(SEM_CODE + 12));
                }

    semantic_cpu_end();
    semantic_finish(r, l);
}

/* Put the control transfer near a page edge so fetching a delay slot can require
 * a translation separate from the branch. */
static void cross_page(struct accu_result *r, unsigned row)
{
    struct semantic_log *l = &logs[row];
    semantic_reset(l, FIRST + row);
    if (!semantic_tlb_begin(r))
        return;
    /* Two pages separated by a private, unmapped physical guard page. */
    ACCU_SCRATCH_CHECK(semantic_flow_pages, 0x3000, 4096);
    uint32_t *a = (void *)ACCU_SCRATCH(semantic_flow_pages), *b = a + 0x2000 / 4;
    const uint64_t va = row == 4 ? UINT64_C(0x0000000204000000) : 0x04400000;
    unsigned arm = 0;
    for (unsigned cached = 0; cached < 2; ++cached)
        for (unsigned kind = 0; kind < 5; ++kind) {
            volatile uint32_t *guard = a + 0x1000 / 4;
            for (unsigned i = 0; i < 1024; ++i)
                guard[i] = 0xdbdbdbdbu;
            uint32_t image[1024] = {0};
            image[1022] = SEM_I(13, 10, 10, 1);
            image[1023] = kind == 0   ? SEM_I(13, 10, 10, 2)
                          : kind == 1 ? SEM_I(4, 0, 0, 16)
                                      : SEM_R(9, 0, 0, 0, 8);
            if (kind == 3)
                image[1022] = SEM_R(9, 0, 0, 0, 8);
            accu_install_code(a, image, sizeof image);
            memset(image, 0, sizeof image);
            image[0] = SEM_I(13, 10, 10, 4);
            image[1] = SEM_I(13, 10, 10, 8);
            image[2] = SEM_R(15, 0, 0, 0, 8);
            image[16] = SEM_I(13, 10, 10, 16);
            image[17] = SEM_R(15, 0, 0, 0, 8);
            image[32] = SEM_I(13, 10, 10, 32);
            image[33] = SEM_R(15, 0, 0, 0, 8);
            if (kind == 3) {
                /* Outer jump at page end-8, the inner jump redirects after the first outer-target
                 * instruction. */
                volatile uint32_t *u = UncachedAddr(a);
                u[1023] = SEM_R(8, 0, 0, 0, 8);
            } else if (kind == 4)
                image[0] = SEM_R(8, 0, 0, 0, 8);
            accu_install_code(b, image, sizeof image);
            inst_cache_invalidate_all();
            semantic_tlb_write((struct semantic_tlb_entry){
                .index = 7,
                .hi = va,
                .lo0 = (PhysicalAddr(a) >> 6) | (cached ? 0x1e : 0x16),
                .lo1 = (PhysicalAddr(b) >> 6) | (cached ? 0x1e : 0x16)});
            struct semantic_cpu s = semantic_cpu_init();
            if (row == 4)
                s.status |= 0x80;
            s.gpr[0] = va + 0x1080;
            s.gpr[1] = va + 0x1040;
            s.gpr[2] = 0;
            uint32_t enter[] = {SEM_R(12, 0, 0, 0, 8), 0};
            /* t4 is not an output of the common harness; form the full entry explicitly. */
            uint32_t code[12];
            unsigned n = 0;
            semantic_li64(code, &n, 12, va + 0xff8);
            code[n++] = enter[0];
            code[n++] = 0;
            semantic_cpu_run(&s, code, n);
            semantic_frame(l, arm, &s, 0, 0, SEM_CODE, false);
            uint32_t expected = kind == 0 ? 15 : kind == 1 ? 21 : kind == 2 ? 21 : 48;
            /* With a jump at ffc and another at 1000, the first jump wins and
               its delay instruction's control transfer is ignored. */
            if (kind == 4)
                expected = 49;
            semantic_check(l, arm++, 8, s.gpr[2], expected);
            for (unsigned i = 0; i < 1024; ++i)
                semantic_check(l, arm - 1, 32 + i, guard[i], 0xdbdbdbdbu);
        }
    semantic_tlb_end();
    semantic_finish(r, l);
}

static void cross32(struct accu_result *r) { cross_page(r, 3); }
static void cross64(struct accu_result *r) { cross_page(r, 4); }
static void hilo_reverse(struct accu_result *r)
{
    struct semantic_log *l = &logs[5];
    semantic_reset(l, FIRST + 5);

    if (!semantic_cpu_begin(r))
        return;
    const unsigned ops[] = {0x18, 0x19, 0x1c, 0x1d, 0x1a, 0x1b, 0x1e, 0x1f};
    unsigned arm = 0;
    for (unsigned op = 0; op < 8; ++op)
        for (unsigned gap = 0; gap < 4; ++gap)
            for (unsigned order = 0; order < 2; ++order) {
                struct semantic_cpu s = semantic_cpu_init();
                s.gpr[0] = 5;
                s.gpr[1] = 3;
                s.hi = UINT64_C(0x1234567887654321);
                s.lo = UINT64_C(0xfedcba9876543210);
                uint64_t hi = s.hi, lo = s.lo;
                uint32_t code[12] = {SEM_R(0, 0, order ? 11 : 10, 0, order ? 0x12 : 0x10),
                                     SEM_R(0, 0, order ? 10 : 11, 0, order ? 0x10 : 0x12)};
                code[2 + gap] = SEM_R(8, 9, 0, 0, ops[op]);
                semantic_cpu_run(&s, code, 8);
                semantic_frame(l, arm, &s, 0, 0, SEM_CODE, false);
                semantic_check(l, arm, 8, s.gpr[2], hi);
                semantic_check(l, arm, 9, s.gpr[3], lo);
                semantic_check(l, arm, 10, s.hi, op < 4 ? 0 : 2);
                semantic_check(l, arm++, 11, s.lo, op < 4 ? 15 : 1);
            }

    semantic_cpu_end();
    semantic_finish(r, l);
}

void accu_cpu_flow_emit(unsigned id, const struct accu_result *r, struct text_chunk *c,
                        accu_text_line emit)
{
    if (r->kind != ACCU_SKIPPED && r->kind != ACCU_PENDING && id >= FIRST && id < FIRST + ROWS)
        semantic_emit(id, &logs[id - FIRST], c, emit);
}

#define ROW(n, name, fn)                                                                           \
    {FIRST + n, "cpu.flow." name, fn, .emit = accu_cpu_flow_emit, .flags = ACCU_TEST_QUIET}
ACCU_TEST_TABLE(accu_cpu_flow_tests) = {ROW(0, "nested-control-transfers", nested),
                                        ROW(1, "indirect-delay-writes", indirect),
                                        ROW(2, "conditional-link-aliases", conditional_links),
                                        ROW(3, "cross-page32", cross32),
                                        ROW(4, "cross-page64", cross64),
                                        ROW(5, "hilo-read-before-operation", hilo_reverse),
                                        {0}};
