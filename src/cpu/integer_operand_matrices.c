#include "semantic_cases.h"
#include "probe_capture.h"
#include "rdram_fixtures.h"
#include <string.h>

/* VR4300 UM ch. 16: immediate ALU and fixed SLL/SRL/SRA/DS* forms;
 * Appendix D contains no applicable integer restriction. Signed immediates
 * remain signed for SLTIU before unsigned comparison; logical immediates
 * are zero-extended. ADDIU and word shifts sign-extend their low-word result.
 * Noncanonical word inputs deliberately check VR4300 silicon behavior,
 * including SRA reading high source bits, beyond portable MIPS assumptions.
 * Dillonb/n64-tests bffe242e supplies the coverage questions and independent
 * ADDIU oracle checks. Our fixed expectations are generated on the host.
 * The critical instructions run in the shared copied semantic image. */
struct integer_matrix_vector { uint64_t input, output; uint32_t instruction, operand; };
#include "integer_operand_vectors.inc"
enum { FIRST = 1670, ROWS = 5, MAX_SAMPLES = INTEGER_SHIFT_CASES * 2 + 3 * 32 };
static struct semantic_log logs[ROWS];
struct sample {
    uint32_t instruction, operand, form, delay;
    uint64_t input, expected, actual, gpr[4], hi, lo;
    struct semantic_trap trap;
};
struct packet {
    uint32_t magic, version, id, count, stride, complete;
    struct semantic_log log;
    struct sample samples[MAX_SAMPLES];
};
#define PACKET ((struct packet *)ACCU_SCRATCH(probe_packet))
#define MARKER UINT64_C(0x0123456789abcdef)
#define GUARD UINT64_C(0xfedcba9876543210)
_Static_assert(sizeof(struct sample) == 152 && sizeof(struct packet) <= ACCU_probe_packet_BYTES &&
               INTEGER_IMMEDIATE_CASES * 3 <= MAX_SAMPLES,
               "IOM1 packet ABI and capacity");

static void test(struct accu_result *r, unsigned row)
{
    struct semantic_log *l = &logs[row];
    semantic_reset(l, FIRST + row);
    if (!semantic_cpu_begin(r)) return;
    memset(PACKET, 0, sizeof *PACKET);
    PACKET->magic = 0x494f4d31; PACKET->version = 1;
    PACKET->id = FIRST + row; PACKET->stride = sizeof(struct sample);
    const bool immediate = row < 2;
    const unsigned count = immediate ? INTEGER_IMMEDIATE_CASES : INTEGER_SHIFT_CASES;
    for (unsigned i = 0; i < count; ++i) {
        const struct integer_matrix_vector *v = immediate ? &immediate_vectors[row][i] : &fixed_vectors[row-2][i];
        /* Zero-destination shifts use all ones: every tested shift amount
           would produce a nonzero result if register zero were writable. */
        const unsigned forms = immediate || v->input == UINT64_MAX ? 3 : 2;
        for (unsigned form = 0; form < forms; ++form) {
            const unsigned arm = PACKET->count;
            assert(arm < MAX_SAMPLES);
            const bool delay = arm & 2;
            const unsigned rd = form == 0 ? 9 : form == 1 ? 8 : 0;
            const unsigned shift = immediate ? 16 : 11;
            const uint32_t op = (v->instruction & ~(31u << shift)) | (rd << shift);
            struct semantic_cpu s = semantic_cpu_init();
            s.gpr[0] = v->input; s.gpr[1] = SEM_SENTINEL;
            s.gpr[2] = MARKER; s.gpr[3] = GUARD; s.hi = MARKER; s.lo = GUARD;
            const uint32_t code[] = {delay ? SEM_I(4,0,0,1) : op, delay ? op : 0,
                                     form == 2 ? SEM_R(0,0,10,0,0x25) : 0, 0};
            semantic_cpu_run(&s, code, 4);
            const struct semantic_trap trap = *semantic_cpu_trap();
            unsigned before = l->failures;
            semantic_frame(l, arm, &s, 0, 0, SEM_CODE, delay);
            semantic_check(l, arm, 8, s.gpr[0], form == 1 ? v->output : v->input);
            semantic_check(l, arm, 9, s.gpr[1], form == 0 ? v->output : SEM_SENTINEL);
            semantic_check(l, arm, 10, s.gpr[2], form == 2 ? 0 : MARKER);
            semantic_check(l, arm, 11, s.gpr[3], GUARD);
            semantic_check(l, arm, 12, s.hi, MARKER);
            semantic_check(l, arm, 13, s.lo, GUARD);
            if (!before && l->failures) {
                l->cause = trap.cause; l->epc = trap.epc; l->status = trap.status; l->fcsr = trap.fcsr;
            }
            struct sample *a = &PACKET->samples[PACKET->count++];
            *a = (struct sample){.instruction=op,.operand=v->operand,.form=form,.delay=delay,
                .input=v->input,.expected=form == 2 ? 0 : v->output,
                .actual=s.gpr[form == 0 ? 1 : form == 1 ? 0 : 2],.hi=s.hi,.lo=s.lo,.trap=trap};
            memcpy(a->gpr, s.gpr, sizeof a->gpr);
        }
    }
    semantic_check(l, 0xffff, 0xffff, PACKET->count,
                   immediate ? INTEGER_IMMEDIATE_CASES * 3 : MAX_SAMPLES);
    semantic_cpu_end(); semantic_finish(r, l);
    PACKET->log = *l; PACKET->complete = 1;
    accu_probe_capture(FIRST + row, PACKET,
                       offsetof(struct packet, samples) + PACKET->count * sizeof(struct sample));
}
static void arithmetic(struct accu_result *r) { test(r, 0); }
static void logical(struct accu_result *r) { test(r, 1); }
static void word_shifts(struct accu_result *r) { test(r, 2); }
static void double_shifts(struct accu_result *r) { test(r, 3); }
static void upper_shifts(struct accu_result *r) { test(r, 4); }
void accu_integer_matrix_emit(unsigned id, const struct accu_result *r, struct text_chunk *c,
                               accu_text_line emit)
{
    if (r->kind != ACCU_SKIPPED && r->kind != ACCU_PENDING && id >= FIRST && id < FIRST + ROWS)
        semantic_emit(id, &logs[id-FIRST], c, emit);
}
#define ROW(id,name,fn) {id,name,fn,.emit=accu_integer_matrix_emit,.flags=ACCU_TEST_QUIET}
ACCU_TEST_TABLE(accu_integer_matrix_tests) = {
    ROW(1670,"cpu.immediate.arithmetic-matrix",arithmetic),
    ROW(1671,"cpu.immediate.logical-matrix",logical),
    ROW(1672,"cpu.shift.fixed-word-matrix",word_shifts),
    ROW(1673,"cpu.shift.fixed-double-matrix",double_shifts),
    ROW(1674,"cpu.shift.fixed-upper-matrix",upper_shifts),
    {0},
};
