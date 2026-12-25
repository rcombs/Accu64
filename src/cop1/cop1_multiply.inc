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

/* Reports run after measurement and may reload this overlay. Only the current
 * capture or an archived packet owns valid samples; overlay BSS is not storage
 * for reports that must survive another test. */
void accu_cop1_multiply_emit(unsigned id, const struct accu_result *r, struct text_chunk *c,
                            accu_text_line emit)
{
    if (r->kind == ACCU_SKIPPED || r->kind == ACCU_PENDING)
        return;
    size_t bytes = 0;
    const struct multiply_report *report = accu_probe_data(id, &bytes);
    if (!report) {
        const struct accu_saved_trace *saved = accu_saved_trace_latest(id, true);
        if (saved) {
            report = (const void *)saved->data;
            bytes = saved->bytes;
        }
    }
    if (!report || bytes != sizeof *report || report->magic != 0x4d554c31 || report->version != 3 ||
        report->count != MUL_ARMS || report->stride != sizeof report->sample[0] ||
        report->vectors != MUL_VECTORS || report->shapes != MUL_SHAPES || report->log.id != id) {
        emit(c, "ACCU64/1 MUL_UNAVAILABLE %u no complete retained capture\n", id);
        return;
    }
    semantic_emit(id, &report->log, c, emit);
    emit(c, "ACCU64/1 MUL_BEGIN %u PRId=%08" PRIx32 " model=1.2 vectors=%u arms=%u differing=%" PRIu32 "\n",
         id, report->prid, MUL_VECTORS, MUL_ARMS, report->corrupt);
    static const char *const ops[] = {"MUL.S", "MUL.D", "MULT", "MULTU", "DMULT", "DMULTU"};
    static const char *const shapes[] = {"nop-separated", "adjacent", "branch-target"};
    static const char *const deps[] = {"read-fs", "read-ft", "independent", "write-alias"};
    for (unsigned arm = 0; arm < MUL_ARMS; ++arm) {
        const unsigned vector = arm / MUL_SHAPES, shape = arm % MUL_SHAPES;
        const struct multiply_vector *v = &multiply_vectors[vector];
        const struct multiply_sample *s = &report->sample[arm];
        const bool early = report->prid == 0xb10 && shape != MUL_SPACED;
        emit(c, "ACCU64/1 MUL_ARM %u %u vector=%u %s producer=%s a=%016" PRIx64 " b=%016" PRIx64
                " repeat=%" PRIu32 " dependency=%s follower=%s x=%016" PRIx64 " y=%016" PRIx64
                " lo=%016" PRIx64 " hi=%016" PRIx64 " expected_lo=%016" PRIx64
                " expected_hi=%016" PRIx64 " fcsr=%08" PRIx32 " traps=%" PRIu32 "\n",
             id, arm, vector, shapes[shape], ops[v->fmt], v->a, v->b, v->repeat,
             v->repeat == 1 ? "none" : deps[v->dependency], ops[v->op], v->x, v->y,
             s->result, s->hi, early ? v->early_lo : v->normal_lo,
             early ? v->early_hi : v->normal_hi, s->fcsr, s->traps);
    }
    emit(c, "ACCU64/1 MUL_END %u %u\n", id, MUL_ARMS);
}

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
