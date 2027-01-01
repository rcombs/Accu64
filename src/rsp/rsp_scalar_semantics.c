#include "rsp_scalar_model.h"
#include "rsp_semantic.h"
#include "rsp_memory_layout.h"
#include <string.h>

enum { FIRST = 2380, ROWS = 10 };
static struct semantic_log logs[ROWS];
static void li(unsigned *n, unsigned reg, uint32_t value)
{
    rsp_code[(*n)++] = SEM_I(15, 0, reg, value >> 16);
    rsp_code[(*n)++] = SEM_I(13, reg, reg, value);
}
/* Spill r8 through r10 and the hardwired zero register into a guarded
 * DMEM window. A stopped program alone cannot distinguish the expected
 * result from a skipped write or a store to the wrong word. */
static bool outputs(struct semantic_log *l, unsigned arm, unsigned n, const uint32_t expected[4])
{
    for (unsigned i = 0; i < 16; ++i)
        semantic_dmem[0xc0 + i] = 0x5a987654u + i;
    for (unsigned i = 0; i < 4; ++i)
        rsp_code[n++] = SEM_I(0x2b, 0, i == 3 ? 0 : 8 + i, 0x310 + i * 4);
    bool done = rsp_semantic_run(n);
    semantic_check(l, arm, 0, done, 1);
    if (!done)
        return false;

    for (unsigned i = 0; i < 16; ++i)
        semantic_check(l, arm, 16 + i, semantic_dmem[0xc0 + i],
                       i >= 4 && i < 8 ? expected[i - 4] : 0x5a987654u + i);
    return true;
}

static void arithmetic(struct accu_result *r, unsigned row)
{
    struct semantic_log *l = &logs[row];
    semantic_reset(l, FIRST + row);

    if (!rsp_semantic_begin(r))
        return;
    static const unsigned sets[][4] = {{0x20, 0x21, 0x22, 0x23},
                                       {0x24, 0x25, 0x26, 0x27},
                                       {0x2a, 0x2b, 0x2a, 0x2b},
                                       {8, 9, 12, 13},
                                       {0, 2, 3, 0},
                                       {4, 6, 7, 4}};
    const uint32_t values[] = {0,          1,          0xffffffff, 0x80000000, 0x7fffffff,
                               0x12345678, 0x87654321, 31,         32,         63};

    unsigned arm = 0;
    for (unsigned op = 0; op < (row == 2 ? 2 : row >= 4 ? 3 : 4); ++op)
        for (unsigned i = 0; i < 10; ++i)
            for (unsigned j = 0; j < 10; ++j)
                for (unsigned alias = 0; alias < 4; ++alias) {
                    unsigned n = 0,
                             rd = alias == 0   ? 10
                                  : alias == 1 ? 8
                                  : alias == 2 ? 9
                                               : 0,
                             fn = sets[row][op];
                    uint32_t a = values[i], b = values[j], expect[4] = {a, b, 0x5aa5a55a, 0};
                    li(&n, 8, a);
                    li(&n, 9, b);
                    li(&n, 10, expect[2]);
                    uint32_t out;
                    if (row == 3) {
                        uint16_t imm = b;
                        out = fn == 8 || fn == 9 ? a + (int16_t)imm : fn == 12 ? a & imm : a | imm;
                        rsp_code[n++] = SEM_I(fn, 8, rd, imm);
                    } else if (row == 4) {
                        out = rsp_scalar_result(fn, a, b);
                        rsp_code[n++] = SEM_R(0, 8, rd, b & 31, fn);
                    } else {
                        out = rsp_scalar_result(fn, a, b);
                        rsp_code[n++] = row == 5 ? SEM_R(9, 8, rd, 0, fn) : SEM_R(8, 9, rd, 0, fn);
                    }
                    rsp_code[n++] = 0;
                    rsp_code[n++] = 0;
                    if (rd)
                        expect[rd - 8] = out;
                    if (!outputs(l, arm++, n, expect))
                        goto end;
                }
    /* XORI, LUI, SLTI and SLTIU: negative immediates and ignored upper operand bits. */
    if (row == 3)
        for (unsigned k = 0; k < 4; ++k)
            for (unsigned i = 0; i < 10; ++i)
                for (unsigned j = 0; j < 10; ++j) {
                    unsigned fn = (unsigned[]){14, 15, 10, 11}[k], n = 0;
                    uint32_t a = values[i];
                    uint16_t imm = values[j];
                    uint32_t expect[4] = {a, 0x31415926, 0, 0};
                    li(&n, 8, a);
                    li(&n, 9, expect[1]);
                    rsp_code[n++] = SEM_I(fn, fn == 15 ? 0 : 8, 10, imm);
                    expect[2] = k == 0   ? a ^ imm
                                : k == 1 ? (uint32_t)imm << 16
                                : k == 2 ? (int32_t)a < (int16_t)imm
                                         : a < (uint32_t)(int32_t)(int16_t)imm;
                    if (!outputs(l, arm++, n, expect))
                        goto end;
                }
end:
    rsp_semantic_end();

    semantic_finish(r, l);
}

/* Both images are temporary. Share the vector fixture's image slot
 * during this row and leave its retained capture alone. */
#define image ACCU_SCRATCH_ARRAY(rsp_memory_image, uint8_t)
#define expected_memory ACCU_SCRATCH_ARRAY(rsp_scalar_expected, uint8_t)
ACCU_SCRATCH_CHECK(rsp_memory_image, 4096, 16);
ACCU_SCRATCH_CHECK(rsp_scalar_expected, 4096, 16);
ACCU_SCRATCH_BEFORE(semantic_rsp_code, rsp_memory_image);
ACCU_SCRATCH_BEFORE(rsp_memory_image, rsp_scalar_expected);
ACCU_SCRATCH_BEFORE(rsp_scalar_expected, probe_packet);
static void memory(struct accu_result *r, unsigned row)
{
    struct semantic_log *l = &logs[row];
    semantic_reset(l, FIRST + row);
    if (!rsp_semantic_begin(r))
        return;

    const unsigned loads[] = {0x20, 0x24, 0x21, 0x25, 0x23, 0x27}, stores[] = {0x28, 0x29, 0x2b};
    unsigned arm = 0;
    for (unsigned op = 0; op < (row == 6 ? 6 : 3); ++op)
        for (unsigned pos = 0; pos < 32; ++pos)
            for (unsigned zero = 0; zero < 2; ++zero) {
                for (unsigned i = 0; i < 4096; ++i)
                    image[i] = (i * 73u + (i >> 4) * 19u + 0x81u) & 255;
                memcpy(expected_memory, image, sizeof image);
                rsp_semantic_write(0, image, sizeof image);
                unsigned address = pos < 16 ? pos : 0xff0 + pos - 16, n = 0;
                unsigned width = row == 6 ? (op < 2 ? 1 : op < 4 ? 2 : 4) : 1u << op;
                uint32_t value = 0;
                for (unsigned i = 0; i < width; ++i)
                    value = (value << 8) | image[(address + i) & 4095];
                if (row == 6) {
                    if (op == 0)
                        value = (int8_t)value;
                    else if (op == 2)
                        value = (int16_t)value;
                    li(&n, 8, 0xdead0000u | address);
                    li(&n, 10, 0x12345678);
                    rsp_code[n++] = SEM_I(loads[op], 8, zero ? 0 : 10, 0);
                    rsp_code[n++] = 0;
                    rsp_code[n++] = 0;
                    rsp_code[n++] = SEM_I(0x2b, 0, 10, 0x300);
                    rsp_code[n++] = SEM_I(0x2b, 0, 0, 0x304);
                    uint32_t out = zero ? 0x12345678 : value;
                    for (unsigned i = 0; i < 4; ++i) {
                        expected_memory[0x300 + i] = out >> (24 - i * 8);
                        expected_memory[0x304 + i] = 0;
                    }
                } else {
                    li(&n, 8, 0x89abcdef);
                    li(&n, 9, 0x12340000u | address);
                    rsp_code[n++] = SEM_I(stores[op], 9, zero ? 0 : 8, 0);
                    for (unsigned i = 0; i < width; ++i)
                        expected_memory[(address + i) & 4095] =
                            zero ? 0 : 0x89abcdefu >> ((width - 1 - i) * 8);
                }
                bool done = rsp_semantic_run(n);
                semantic_check(l, arm, 0, done, 1);
                if (!done)
                    break;
                rsp_semantic_read(0, image, sizeof image);
                for (unsigned i = 0; i < 4096; ++i)
                    semantic_check(l, arm, i + 16, image[i], expected_memory[i]);
                ++arm;
            }
    rsp_semantic_end();

    semantic_finish(r, l);
}

/* Encode the path in r10 and preserve r31 separately. A branch can choose the
 * correct path and still get the link wrong. */
static void branches(struct accu_result *r)
{
    struct semantic_log *l = &logs[8];
    semantic_reset(l, FIRST + 8);
    if (!rsp_semantic_begin(r))
        return;
    unsigned arm = 0;
    const uint32_t values[] = {0, 1, 0xffffffff, 0x80000000, 0x7fffffff};
    for (unsigned kind = 0; kind < 8; ++kind)
        for (unsigned i = 0; i < 5; ++i) {
            uint32_t a = values[i];
            unsigned n = 0;
            li(&n, 8, a);
            li(&n, 9, 1);
            li(&n, 10, 0);
            li(&n, 31, 0x12345678);
            unsigned branch = n;
            bool taken;

            /* Predict the branch on the CPU. The first pair compares registers,
             * the next pair compares against zero, and the REGIMM forms also
             * include the two link variants. */
            if (kind < 2) {
                rsp_code[n++] = SEM_I(4 + kind, 8, 9, 3);
                taken = kind == 0 ? a == 1 : a != 1;
            } else if (kind < 4) {
                rsp_code[n++] = SEM_I(4 + kind, 8, 0, 3);
                taken = kind == 2 ? (int32_t)a <= 0 : (int32_t)a > 0;
            } else {
                rsp_code[n++] = SEM_I(1, 8, kind - 4 < 2 ? kind - 4 : kind - 4 + 14, 3);
                taken = (kind & 1) ? (int32_t)a >= 0 : (int32_t)a < 0;
            }

            /* Bit 0 marks the delay slot. Only fallthrough sets bit 1. Both paths
             * execute the OR of bit 2, either as the target or as the second
             * branch's delay slot. Expect 5 when taken and 7 otherwise. */
            rsp_code[n++] = SEM_I(13, 10, 10, 1);
            rsp_code[n++] = SEM_I(13, 10, 10, 2);
            rsp_code[n++] = SEM_I(4, 0, 0, 1);
            rsp_code[n++] = SEM_I(13, 10, 10, 4);
            rsp_code[n++] = SEM_I(0x2b, 0, 10, 0x300);
            rsp_code[n++] = SEM_I(0x2b, 0, 31, 0x304);
            bool done = rsp_semantic_run(n);
            semantic_check(l, arm, 0, done, 1);
            if (!done)
                break;
            semantic_check(l, arm, 8, semantic_dmem[0xc0], taken ? 5 : 7);
            semantic_check(l, arm++, 9, semantic_dmem[0xc1],
                           kind >= 6 ? (branch + 2) * 4 : 0x12345678);
        }
    rsp_semantic_end();

    semantic_finish(r, l);
}

/* JR and JALR must take the target from the original r8. Try writing the link to
 * r31, back to r8, or to the zero register. The delay slot then adds four to r8. */
static void jumps(struct accu_result *r)
{
    struct semantic_log *l = &logs[9];
    semantic_reset(l, FIRST + 9);
    if (!rsp_semantic_begin(r))
        return;
    unsigned arm = 0;
    for (unsigned link = 0; link < 2; ++link)
        for (unsigned alias = 0; alias < 3; ++alias)
            for (unsigned dirty = 0; dirty < 2; ++dirty) {
                unsigned n = 0;

                /* Both addresses should land at byte 0x80 (word 32). The extra
                 * high bits and low alignment bits must not change that
                 * destination. */
                li(&n, 8, (dirty ? 0xdead0003u : 0) | 0x80);
                li(&n, 10, 0);
                li(&n, 31, 0x12345678);
                unsigned at = n, rd = alias == 0 ? 31 : alias == 1 ? 8 : 0;
                rsp_code[n++] = SEM_R(8, 0, link ? rd : 0, 0, link ? 9 : 8);
                rsp_code[n++] = SEM_I(9, 8, 8, 4);
                rsp_code[n++] = SEM_I(13, 10, 10, 1);
                rsp_code[n++] = SEM_I(2, 0, 0, 40);
                rsp_code[n++] = 0;

                /* A jump to word 32 sets just bit 2. Landing early at word 24
                 * also sets bit 1. Falling through the jump sets bit 0 and skips
                 * both markers. */
                while (n < 24)
                    rsp_code[n++] = 0;
                rsp_code[n++] = SEM_I(13, 10, 10, 2);
                while (n < 32)
                    rsp_code[n++] = 0;
                rsp_code[n++] = SEM_I(13, 10, 10, 4);
                while (n < 40)
                    rsp_code[n++] = 0;
                rsp_code[n++] = SEM_I(0x2b, 0, 10, 0x300);
                rsp_code[n++] = SEM_I(0x2b, 0, 31, 0x304);
                rsp_code[n++] = SEM_I(0x2b, 0, 0, 0x308);
                rsp_code[n++] = SEM_I(0x2b, 0, 8, 0x30c);
                bool done = rsp_semantic_run(n);
                semantic_check(l, arm, 0, done, 1);
                if (!done)
                    break;
                semantic_check(l, arm, 8, semantic_dmem[0xc0], 4);
                semantic_check(l, arm, 9, semantic_dmem[0xc1],
                               link && rd == 31 ? (at + 2) * 4 : 0x12345678);
                semantic_check(l, arm, 10, semantic_dmem[0xc2], 0);
                semantic_check(l, arm++, 11, semantic_dmem[0xc3],
                               link && rd == 8 ? (at + 2) * 4 + 4
                                               : ((dirty ? 0xdead0003u : 0) | 0x80) + 4);
            }
    rsp_semantic_end();

    semantic_finish(r, l);
}

#define WRAP(n, name)                                                                              \
    static void name(struct accu_result *r) { arithmetic(r, n); }
WRAP(0, addsub)
WRAP(1, logic) WRAP(2, compare) WRAP(3, immediate) WRAP(4, shift)
    WRAP(5, variable) static void loads(struct accu_result *r)
{
    memory(r, 6);
}

static void stores(struct accu_result *r) { memory(r, 7); }
void accu_rsp_scalar_emit(unsigned id, const struct accu_result *r, struct text_chunk *c,
                          accu_text_line emit)
{
    if (r->kind != ACCU_SKIPPED && r->kind != ACCU_PENDING && id >= FIRST && id < FIRST + ROWS)
        semantic_emit(id, &logs[id - FIRST], c, emit);
}

#define ROW(n, name, fn)                                                                           \
    {FIRST + n, "rsp.scalar." name, fn, .emit = accu_rsp_scalar_emit, .flags = ACCU_TEST_QUIET}
ACCU_TEST_TABLE(accu_rsp_scalar_tests) = {ROW(0, "add-sub-aliases", addsub),
                                          ROW(1, "logical-aliases", logic),
                                          ROW(2, "signed-unsigned-compare", compare),
                                          ROW(3, "immediates", immediate),
                                          ROW(4, "fixed-shifts", shift),
                                          ROW(5, "variable-shifts", variable),
                                          ROW(6, "loads-wrap-and-extend", loads),
                                          ROW(7, "stores-wrap-and-guards", stores),
                                          ROW(8, "conditional-links", branches),
                                          ROW(9, "indirect-delay-aliases", jumps),
                                          {0}};
