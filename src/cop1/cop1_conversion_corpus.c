#include "cpu/semantic_cases.h"
#include "probe_capture.h"
#include "rdram_fixtures.h"
#include <string.h>

/* VR4300 UM ch. 17 CVT.S/CVT.W (pp. 577–580), FCSR 7.4, and Appendix D.
 * FS=0; NaNs, infinities, subnormal inputs and word overflow take the
 * unimplemented path rather than a host IEEE conversion's default result.
 * nemu64-test 4e5d72c randomized.rs identifies the missing conversion
 * families. These fixed vectors use an independent integer/rational oracle.
 * No expected result is computed by the FPU being tested. */
struct cop1_conversion_vector { uint64_t input, output; uint32_t fcsr, trap; };
#include "cop1_conversion_vectors.inc"
enum { FIRST = 2290, ROWS = 2 };
static struct semantic_log logs[ROWS];
struct sample {
    uint64_t input, expected, actual, source_after;
    uint32_t expected_fcsr, actual_fcsr, delay, alias;
    struct semantic_trap trap;
};
struct packet {
    uint32_t magic, version, id, count, stride, complete;
    struct semantic_log log;
    struct sample samples[COP1_CONVERSION_CASES];
};
#define PACKET ((struct packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof(struct sample) == 112 && sizeof(struct packet) <= ACCU_probe_packet_BYTES,
               "CVC1 packet ABI and capacity");

static void test(struct accu_result *r, unsigned row)
{
    struct semantic_log *l = &logs[row];
    semantic_reset(l, FIRST + row);
    if (!semantic_cpu_begin(r)) return;
    memset(PACKET, 0, sizeof *PACKET);
    PACKET->magic = 0x43564331; PACKET->version = 1;
    PACKET->id = FIRST + row; PACKET->stride = sizeof(struct sample);
    for (unsigned arm = 0; arm < COP1_CONVERSION_CASES; ++arm) {
        const struct cop1_conversion_vector *v = &cop1_conversion[row][arm];
        const bool delay = arm & 4, alias = arm & 8;
        struct semantic_cpu s = semantic_cpu_init();
        s.fcsr = arm & 3;
        s.fp[0] = v->input;
        s.fp[1] = UINT64_C(0x0123456789abcdef);
        s.fp[2] = SEM_SENTINEL;
        s.fp[3] = UINT64_C(0xfedcba9876543210);
        const unsigned fd = alias ? 0 : 4;
        const uint32_t op = SEM_COP1(row ? 16 : 20, 0, 0, fd, row ? 0x24 : 0x20);
        const uint32_t code[] = {delay ? SEM_I(4, 0, 0, 1) : op, delay ? op : 0, 0, 0};
        semantic_cpu_run(&s, code, 4);

        const struct semantic_trap trap = *semantic_cpu_trap();
        const uint64_t expected = v->trap ? (alias ? v->input : SEM_SENTINEL) : v->output;
        const uint64_t actual = s.fp[alias ? 0 : 2];
        const uint32_t fcsr = v->trap ? trap.fcsr : s.fcsr;
        unsigned before = l->failures;
        semantic_frame(l, arm, &s, v->trap ? 15 : 0, 0, SEM_CODE, delay);
        semantic_check(l, arm, 8, actual, expected);
        semantic_check(l, arm, 9, fcsr, v->fcsr);
        semantic_check(l, arm, 10, s.fp[0], alias ? expected : v->input);
        semantic_check(l, arm, 11, s.fp[1], UINT64_C(0x0123456789abcdef));
        semantic_check(l, arm, 12, s.fp[3], UINT64_C(0xfedcba9876543210));
        if (alias) semantic_check(l, arm, 13, s.fp[2], SEM_SENTINEL);
        if (v->trap) semantic_check(l, arm, 14, trap.vector, 2);
        if (!before && l->failures) {
            l->cause = trap.cause; l->epc = trap.epc; l->status = trap.status; l->fcsr = fcsr;
        }
        PACKET->samples[PACKET->count++] = (struct sample){
            .input=v->input,.expected=expected,.actual=actual,.source_after=s.fp[0],
            .expected_fcsr=v->fcsr,.actual_fcsr=fcsr,.delay=delay,.alias=alias,.trap=trap,
        };
    }
    semantic_cpu_end(); semantic_finish(r, l);
    PACKET->log = *l; PACKET->complete = 1;
    accu_probe_capture(FIRST + row, PACKET, sizeof *PACKET);
}
static void single_from_word(struct accu_result *r) { test(r, 0); }
static void word_from_single(struct accu_result *r) { test(r, 1); }
void accu_cop1_conversion_emit(unsigned id, const struct accu_result *r, struct text_chunk *c,
                                accu_text_line emit)
{
    if (r->kind != ACCU_SKIPPED && r->kind != ACCU_PENDING && id >= FIRST && id < FIRST + ROWS)
        semantic_emit(id, &logs[id - FIRST], c, emit);
}
ACCU_TEST_TABLE(accu_cop1_conversion_tests) = {
    {2290,"cop1.corpus.cvt-s-w",single_from_word,.emit=accu_cop1_conversion_emit,.flags=ACCU_TEST_QUIET},
    {2291,"cop1.corpus.cvt-w-s",word_from_single,.emit=accu_cop1_conversion_emit,.flags=ACCU_TEST_QUIET},
    {0},
};
