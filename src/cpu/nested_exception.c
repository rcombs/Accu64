#include "nested_exception_layout.h"
#include "semantic_cases.h"
#include "scratch_code.h"
#include "probe_capture.h"
#include <string.h>

/* VR4300 UM ch. 16 ERET, and 6.4.10/6.4.11 SYSCALL/BREAK frames.
 * Ordinary branch-likely annulment is specified. The ERET entry explicitly
 * prohibits putting ERET in a branch slot; these rows deliberately check
 * the VR4300 silicon behavior beyond that programming contract. Reference:
 * nemu64-test 4e5d72c, exception_instructions and jumps/delay_slot_exceptions.
 * The three possible paths carry distinct markers and bounded returns.
 * No timing verdict depends on the placement or execution cost of C. */
enum { FIRST = 2326, ROWS = 2, MAX_SAMPLES = 64,
       ACCU_nested_ra_OFFSET = NEC_RA_OFFSET, ACCU_nested_ra_BYTES = 8 };
ACCU_SCRATCH_CHECK(nested_ra, 8, 8);
_Static_assert(sizeof(struct semantic_trap) <= NEC_RA_OFFSET - ACCU_semantic_trap_OFFSET &&
               NEC_RA_OFFSET + 8 <= ACCU_semantic_trap_OFFSET + SEM_TRAP_BYTES,
               "Private guest-link snapshot follows the common exception frame");

static struct semantic_log logs[ROWS];
struct sample {
    uint32_t outer, inner, trap_word, input_status, before_status, after_status, exception, selector;
    uint64_t marker, link;
    struct semantic_trap trap;
};
struct packet {
    uint32_t magic, version, id, count, stride, complete;
    struct semantic_log log;
    struct sample samples[MAX_SAMPLES];
};
#define PACKET ((struct packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof(struct sample) == 112 && sizeof(struct packet) <= ACCU_probe_packet_BYTES,
               "NEC1 capture ABI and capacity");
extern void accu_nested_exception_vector(void);

static bool begin(struct accu_result *result, unsigned row)
{
    semantic_reset(&logs[row], FIRST + row);
    if (!semantic_cpu_begin(result))
        return false;
    memset(PACKET, 0, sizeof *PACKET);
    PACKET->magic = 0x4e454331; /* NEC1 */
    PACKET->version = 1;
    PACKET->id = FIRST + row;
    PACKET->stride = sizeof(struct sample);
    return true;
}

static void finish(struct accu_result *result, unsigned row)
{
    semantic_cpu_end();
    semantic_finish(result, &logs[row]);
    PACKET->log = logs[row];
    PACKET->complete = 1;
    accu_probe_capture(FIRST + row, PACKET,
                       offsetof(struct packet, samples) + PACKET->count * sizeof(struct sample));
}

static void record(const struct semantic_cpu *s, uint32_t outer, uint32_t inner,
                   uint32_t trap_word, uint32_t input, uint32_t before, unsigned exception,
                   unsigned selector, uint64_t link)
{
    assert(PACKET->count < MAX_SAMPLES);
    PACKET->samples[PACKET->count++] = (struct sample){
        .outer = outer, .inner = inner, .trap_word = trap_word, .input_status = input,
        .before_status = before, .after_status = s->status, .exception = exception,
        .selector = selector, .marker = s->gpr[2], .link = link, .trap = *semantic_cpu_trap(),
    };
}

/* ERET, the outstanding branch, and ordinary fallthrough each have their own
 * destination. Swap the two targets so a hard-coded destination cannot pass.
 * An untaken likely branch annuls ERET and must retain EXL; all other slots
 * execute ERET, clear EXL and reach EPC before the branch target can run. */
static void eret_slot(struct accu_result *result)
{
    if (!begin(result, 0))
        return;
    struct semantic_log *l = &logs[0];
    unsigned arm = 0;
    for (unsigned kind = 0; kind < 8; ++kind)
        for (unsigned swap = 0; swap < 2; ++swap, ++arm) {
            const unsigned branch_target = swap ? 36 : 28, epc_target = swap ? 28 : 36;
            struct semantic_cpu s = semantic_cpu_init();
            const uint32_t requested = s.status | 2;
            s.gpr[0] = (int64_t)(int32_t)(SEM_CODE + 4 * epc_target);
            s.gpr[1] = requested;
            s.gpr[2] = 0;
            s.gpr[3] = (int64_t)(int32_t)(SEM_CODE + 4 * branch_target);
            uint32_t code[48] = {0};
            code[0] = SEM_R(0, 0, 31, 0, 0x25);
            code[1] = 0x40887000; /* MTC0 t0,EPC. */
            code[6] = 0x40896000; /* MTC0 t1,Status, then seven independent slots. */
            code[14] = 0x40086000; /* MFC0 t0,Status witnesses EXL before the branch. */
            code[15] = kind < 4 ? SEM_I(kind >= 2 ? 0x14 : 4, kind & 1 ? 0 : 9, 0,
                                        branch_target - 16)
                       : kind == 4 || kind == 6 ? semantic_jump(kind == 6 ? 3 : 2,
                                                              SEM_CODE + 4 * branch_target)
                                               : SEM_R(11, 0, kind == 7 ? 31 : 0, 0,
                                                       kind == 7 ? 9 : 8);
            code[16] = 0x42000018; /* ERET occupies the branch's actual delay slot. */
            const unsigned targets[] = {17, branch_target, epc_target};
            for (unsigned path = 0; path < 3; ++path) {
                unsigned at = targets[path];
                code[at] = SEM_I(13, 0, 10, path == 0 ? 4 : path == 1 ? 2 : 1);
                code[at + 1] = SEM_R(31, 0, 11, 0, 0x25);
                code[at + 2] = SEM_R(15, 0, 0, 0, 8);
            }
            semantic_cpu_run(&s, code, 48);
            semantic_frame(l, arm, &s, 0, 0, SEM_CODE, false);
            const bool annulled = kind == 2;
            semantic_check(l, arm, 8, (uint32_t)s.gpr[0] & 0x1fe, 2);
            semantic_check(l, arm, 9, s.gpr[2], annulled ? 4 : 1);
            semantic_check(l, arm, 10, s.status & 0x1fe, annulled ? 2 : 0);
            semantic_check(l, arm, 11, s.gpr[3], kind >= 6 ?
                           (uint64_t)(int64_t)(int32_t)(SEM_CODE + 68) : 0);
            record(&s, code[15], code[16], 0, requested, s.gpr[0], 0, arm, s.gpr[3]);
        }
    finish(result, 0);
}

/* The outer target is physically distant from the inner jump. Place the trap
 * there: it is the inner transfer's effective delay instruction. EPC must name
 * the inner jump, BD must be set, and a linking inner jump must publish outer
 * target+4. A tiny vector prefix saves RA before ordinary recovery uses it. */
static void nested_fault(struct accu_result *result)
{
    if (!begin(result, 1))
        return;
    struct semantic_log *l = &logs[1];
    const uintptr_t vectors[] = {0x80000000u, 0x80000080u, 0x80000180u};
    for (unsigned i = 0; i < 3; ++i) {
        const uint32_t vector[] = {semantic_jump(2, (uintptr_t)accu_nested_exception_vector),
                                   SEM_I(13, 0, 27, i)};
        accu_install_code((void *)vectors[i], vector, sizeof vector);
    }
    unsigned arm = 0;
    for (unsigned outer = 0; outer < 5; ++outer)
        for (unsigned inner = 0; inner < 4; ++inner)
            for (unsigned breakpoint = 0; breakpoint < 2; ++breakpoint, ++arm) {
                struct semantic_cpu s = semantic_cpu_init();
                const uint32_t requested = s.status;
                s.gpr[0] = (int64_t)(int32_t)(SEM_CODE + 64);
                s.gpr[1] = (int64_t)(int32_t)(SEM_CODE + 96);
                s.gpr[2] = SEM_SENTINEL;
                s.gpr[3] = SEM_SENTINEL;
                uint32_t code[32] = {0};
                code[0] = SEM_R(11, 0, 31, 0, 0x25); /* Seed the guest link independently. */
                code[1] = outer < 2 ? semantic_jump(outer ? 3 : 2, SEM_CODE + 64)
                          : outer < 4 ? SEM_R(8, 0, outer == 3 ? 31 : 0, 0,
                                             outer == 3 ? 9 : 8)
                                      : SEM_I(4, 0, 0, 14);
                code[2] = inner < 2 ? semantic_jump(inner ? 3 : 2, SEM_CODE + 96)
                                      : SEM_R(9, 0, inner == 3 ? 31 : 0, 0, inner == 3 ? 9 : 8);
                code[3] = SEM_I(13, 0, 10, 0x24);
                code[4] = SEM_R(15, 0, 0, 0, 8);
                code[16] = breakpoint ? 0x0000c4cd : 0x03c48fcc; /* BREAK/SYSCALL nonzero code. */
                code[24] = SEM_I(13, 0, 10, 0x42);
                code[25] = SEM_R(15, 0, 0, 0, 8);
                semantic_cpu_run(&s, code, 32);
                const unsigned exception = breakpoint ? 9 : 8;
                semantic_frame(l, arm, &s, exception, 0, SEM_CODE + 8, true);
                const uint64_t link = *(volatile uint64_t *)(uintptr_t)NEC_RA_UNCACHED;
                const uint64_t expected_link = inner & 1 ?
                    (uint64_t)(int64_t)(int32_t)(SEM_CODE + 68) : outer == 1 || outer == 3 ?
                    (uint64_t)(int64_t)(int32_t)(SEM_CODE + 12) : SEM_SENTINEL;
                semantic_check(l, arm, 8, link, expected_link);
                semantic_check(l, arm, 9, s.gpr[2], SEM_SENTINEL);
                semantic_check(l, arm, 10, semantic_cpu_trap()->vector, 2);
                record(&s, code[1], code[2], code[16], requested, 0, exception, arm, link);
            }
    finish(result, 1);
}

void accu_nested_exception_emit(unsigned id, const struct accu_result *r, struct text_chunk *c,
                                accu_text_line emit)
{
    if (r->kind != ACCU_SKIPPED && r->kind != ACCU_PENDING && id >= FIRST && id < FIRST + ROWS)
        semantic_emit(id, &logs[id - FIRST], c, emit);
}

ACCU_TEST_TABLE(accu_nested_exception_tests) = {
    {2326, "cpu.flow.eret-in-delay-slot", eret_slot,
     .emit = accu_nested_exception_emit, .flags = ACCU_TEST_QUIET},
    {2327, "cpu.flow.nested-synchronous-exception", nested_fault,
     .emit = accu_nested_exception_emit, .flags = ACCU_TEST_QUIET},
    {0},
};
