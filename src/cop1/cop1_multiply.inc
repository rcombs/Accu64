/* PureMetal Labs, The N64's multiplication bug v1.2 (2026-12-24), sections 2-3.2:
 * a special MUL.S/D producer leaves deterministic OLD/STEP state in rev 1.0.
 * Check every product against the host-generated bit-exact rule. A finite
 * producer and a single intervening NOP retain the ordinary result on all
 * steppings. Interrupts are masked throughout each installed guest image.
 * No call, sample access or other instruction crosses an adjacent pair. */
enum multiply_shape { MUL_SPACED, MUL_ADJACENT, MUL_BRANCH, MUL_SHAPES };
enum multiply_dependency { MUL_READ_FS, MUL_READ_FT, MUL_INDEPENDENT, MUL_WRITE_ALIAS };

struct multiply_vector {
    uint64_t a, b, first_out, x, y, normal_lo, normal_hi, early_lo, early_hi;
    uint32_t fmt, op, repeat, dependency;
};
#include "cop1_multiply_vectors.inc"
enum { MUL_ARMS = MUL_VECTORS * MUL_SHAPES };

struct multiply_sample {
    uint64_t result, hi;
    uint32_t fcsr, traps;
};
struct multiply_report {
    uint32_t magic, version, prid, count, stride, vectors, shapes, corrupt;
    struct semantic_log log;
    struct multiply_sample sample[MUL_ARMS];
};
_Static_assert(sizeof(struct multiply_sample) == 24 &&
               offsetof(struct multiply_report, sample) == 96 &&
               sizeof(struct multiply_report) <= ACCU_probe_packet_BYTES, "Multiply capture layout");

static void multiply_pair(struct semantic_log *l, struct multiply_sample *sample, unsigned arm,
                          const struct multiply_vector *v, enum multiply_shape shape, bool early)
{
    const bool integer = v->op >= 2, wide_fp = v->op == 1, wide_integer = v->op >= 4;
    struct semantic_cpu s = init();
    s.fp[0] = v->a;
    s.fp[1] = v->b;
    s.fp[2] = s.gpr[0] = v->x;
    s.fp[3] = s.gpr[1] = v->y;
    s.hi = s.lo = SEM_SENTINEL;

    const unsigned first_fd = v->dependency == MUL_READ_FT ? 2 :
                              v->dependency >= MUL_INDEPENDENT ? 8 : 0;
    const unsigned next_fd = v->dependency == MUL_WRITE_ALIAS ? 8 : 0;
    const uint32_t first = SEM_COP1(16 + v->fmt, 2, 0, first_fd, 2);
    const uint32_t next = SEM_COP1(16 + v->fmt, 2, 0, next_fd, 2);
    const uint32_t readback = v->dependency == MUL_WRITE_ALIAS ? SEM_COP1(16 + v->fmt, 0, 8, 0, 6) : 0;
    const uint32_t second = integer ? SEM_R(8, 9, 0, 0, (wide_integer ? 0x1c : 0x18) + (v->op & 1))
                                    : SEM_COP1(16 + wide_fp, 6, 4, 4, 2);
    /* With two producers, zero/Inf times a positive finite operand permits
     * independent writes or a dependency through either fs or ft. Reading
     * the earlier result clears its state; writing the same destination
     * without reading it does not. The write-only alias uses f8 for both
     * destinations and copies it to f0 after the scored follower.
     * In the branch shape the first producer is in the delay slot, followed
     * by either the consumer or the repeated producer at the taken target. */
    const uint32_t code[2][MUL_SHAPES][8] = {
        {
            [MUL_SPACED] = {first, 0, second},
            [MUL_ADJACENT] = {first, second},
            [MUL_BRANCH] = {SEM_I(4, 0, 0, 2), first, 13, second},
        },
        {
            [MUL_SPACED] = {first, 0, next, 0, second, readback},
            [MUL_ADJACENT] = {first, next, second, readback},
            [MUL_BRANCH] = {SEM_I(4, 0, 0, 2), first, 13, next, second, readback},
        },
    };
    semantic_cpu_run(&s, code[v->repeat - 1][shape], 8);
    *sample = (struct multiply_sample){
        .result = integer ? s.lo : pick(wide_fp, (uint32_t)s.fp[2], s.fp[2]),
        .hi = integer ? s.hi : 0,
        .fcsr = s.fcsr,
        .traps = semantic_cpu_trap()->hits,
    };
    semantic_check(l, arm, 0, sample->traps, 0);
    semantic_check(l, arm, 1, s.normal, 1);
    semantic_check(l, arm, 2, pick(v->fmt, (uint32_t)s.fp[0], s.fp[0]), v->first_out);
    const bool affected = early && shape != MUL_SPACED;
    semantic_check(l, arm, 3, sample->result, affected ? v->early_lo : v->normal_lo);
    semantic_check(l, arm, 4, sample->hi, affected ? v->early_hi : v->normal_hi);
}

static void adjacent_multiply(struct accu_result *r)
{
    struct semantic_log *l = &logs[9];
    semantic_reset(l, FIRST + 9);
    if (!semantic_cpu_begin(r))
        return;
    struct multiply_report *const report = (void *)ACCU_SCRATCH(probe_packet);
    *report = (struct multiply_report){
        .magic = 0x4d554c31, .version = 3, .prid = accu_cpu_prid(),
        .stride = sizeof report->sample[0], .vectors = MUL_VECTORS, .shapes = MUL_SHAPES,
    };
    const bool early = report->prid == 0x00000b10;
    for (unsigned i = 0; i < MUL_VECTORS; ++i) {
        const struct multiply_vector *v = &multiply_vectors[i];
        for (enum multiply_shape shape = MUL_SPACED; shape < MUL_SHAPES; ++shape) {
            const unsigned arm = report->count++;
            multiply_pair(l, &report->sample[arm], arm, v, shape, early);
            /* Diagnostic count only: each arm above must match exactly. */
            report->corrupt += report->sample[arm].result != v->normal_lo ||
                               report->sample[arm].hi != v->normal_hi;
        }
    }
    semantic_cpu_end();
    semantic_finish(r, l);
    report->log = *l;
    accu_probe_capture(l->id, report, sizeof *report);
}
