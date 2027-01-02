#include "count_phase.h"
#include "fault.h"
#include "irq_vector_clock_layout.h"
#include "probe_capture.h"
#include "rdram_fixtures.h"
#include "scratch_code.h"
#include "test_policy.h"

#include <rdk.h>
#include <string.h>

enum {
    ID = 4174, MAGIC = 0x49505631, /* IPV1 */
    STATUS_IM_IE = 0xff01, STATUS_EXL = 2, STATUS_BEV_ERL_EXL_KSU = 0x0040001e,
    CAUSE_EXCEPTION = 0x8000007c, /* BD and ExcCode */
    DIRECT = 0, INTEGER = 1, VECTORS = 3,
    FIRST_AGE = 20, COMPACT_AGES = 2, EXPANDED_AGES = 4,
    MAX_ROWS = EXPANDED_AGES * VECTORS * 2 * 2,
    BAD_SETUP = 1, BAD_PHASE = 2, BAD_FRAME = 4, BAD_WORK = 8,
    BAD_CONTROL = 16, BAD_ACK = 32, BAD_RESTORE = 64, BAD_ELIGIBILITY = 128,
    BAD_REDIRECT = 256,
};

struct sample {
    uint32_t stamps[6];
    uint32_t base_lo, base_hi, compare, compare_read, arm_cause;
    uint32_t cause, epc, status, work, marker, resume_status, resume_cause, complete;
};

struct row {
    uint32_t vector, masked, half, age;
    struct sample sample;
    uint32_t match_slot, entry_after_match, after_work, flags;
};

struct packet {
    uint32_t magic, version, count, rows, flags, runway, arm_lead;
    uint32_t status_before, status_after, compare_before, compare_after;
    struct row row[MAX_ROWS];
};

struct saved_state {
    uint32_t epc, taglo, taghi, vector[IRQV_VECTOR_BYTES / 4];
};

static struct saved_state saved;
#define LIVE (*(struct sample *)IRQV_LIVE)
#define PACKET (*(struct packet *)ACCU_SCRATCH(probe_packet))
#define VECTOR ((void *)IRQV_VECTOR)
extern const uint32_t irqv_image[], irqv_runway[];
extern const uint32_t irqv_direct_vector[], irqv_integer_vector[], irqv_jump_vector[];
typedef void irqv_worker(struct sample *, uint32_t, unsigned, unsigned);

_Static_assert(IRQV_CODE == ACCU_SCRATCH_BASE + ACCU_cache_pressure_code_OFFSET &&
               IRQV_LIVE == ACCU_SCRATCH_BASE + ACCU_cache_pressure_live_OFFSET &&
               (IRQV_CODE & 0x3fff) == 0x2000 && IRQV_CODE_BYTES <= 0x1000 &&
               IRQV_CODE_BYTES <= ACCU_cache_pressure_code_BYTES &&
               !(IRQV_LIVE & 15) && IRQV_SAMPLE_BYTES <= ACCU_cache_pressure_live_BYTES,
               "scratch image and vector use disjoint I-cache indices");
_Static_assert(sizeof(struct sample) == IRQV_SAMPLE_BYTES &&
               offsetof(struct sample, stamps) == IRQV_STAMPS &&
               offsetof(struct sample, base_lo) == IRQV_BASE_LO &&
               offsetof(struct sample, cause) == IRQV_CAUSE &&
               offsetof(struct sample, complete) == IRQV_COMPLETE &&
               sizeof(struct row) == 108 && offsetof(struct packet, row) == 44 &&
               sizeof(struct packet) <= ACCU_probe_packet_BYTES, "IPV1 capture layout");

static uint32_t status_read(void)
{
    uint32_t status;
    __asm__ volatile("mfc0 %0,$12" : "=r"(status) :: "memory");
    return status;
}

static void status_write(uint32_t status)
{
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(status) : "memory");
}

static void restore(void)
{
    struct packet *const p = &PACKET;
    status_write(p->status_before & ~STATUS_IM_IE);
    accu_install_code(VECTOR, saved.vector, sizeof saved.vector);
    __asm__ volatile("mtc0 %0,$14; mtc0 %1,$28; mtc0 %2,$29; nop; nop; nop"
                     :: "r"(saved.epc), "r"(saved.taglo), "r"(saved.taghi) : "memory");
    C0_WRITE_COMPARE(p->compare_before);
    p->compare_after = C0_COMPARE();
    if (p->compare_after != p->compare_before ||
        memcmp(VECTOR, saved.vector, sizeof saved.vector))
        p->flags |= BAD_RESTORE;
    status_write(p->status_before);
    p->status_after = status_read();
    if (p->status_after != p->status_before)
        p->flags |= BAD_RESTORE;
}

static unsigned inspect(const struct packet *p, struct row *r)
{
    const struct sample *const s = &r->sample;
    const uint32_t masked_status = p->status_before & ~STATUS_IM_IE;
    const unsigned offset = r->vector != DIRECT;
    const unsigned base_delta = s->base_hi - s->base_lo;
    const unsigned open_half = s->stamps[1] - s->stamps[0] - 1;
    const unsigned to_match = 2 * (s->compare - s->stamps[2]) - open_half;
    const unsigned expected_match = 2 * r->age - r->half - 1;
    uint32_t clocks = 0;
    unsigned flags = 0;

    r->match_slot = to_match - 1; /* Slot zero immediately follows the opening read. */
    /* Eight-clock poll visits put the late base pair within eight
       Count ticks of the poll target. The opening itself is exact. */
    const bool phase_ok = accu_count_phase_cycles(s->stamps, &clocks) &&
                          base_delta - 1 <= 1 && open_half == r->half &&
                          s->compare - s->base_hi - r->age - (IRQV_GATE_LEAD - 8) <= 8 &&
                          s->compare_read == s->compare && !(s->arm_cause & IRQV_IP7) &&
                          r->match_slot == expected_match && expected_match < IRQV_RUNWAY_SLOTS;
    if (!phase_ok)
        flags |= BAD_PHASE;

    /* Compare and retirement provide independent origins. Offset is the
       first stamp's instruction slot relative to cached vector entry. */
    r->entry_after_match = clocks - to_match - offset;
    r->after_work = clocks - s->work - offset;
    if (s->complete != 1 || s->marker != (r->vector == INTEGER) ||
        !(s->cause & IRQV_IP7) ||
        s->status != (r->masked ? masked_status : masked_status | IRQV_IP7 | 1 | STATUS_EXL))
        flags |= BAD_FRAME;
    if (s->resume_status != masked_status || s->resume_cause & IRQV_IP7)
        flags |= BAD_ACK;

    if (r->masked) {
        if (s->work != IRQV_RUNWAY_SLOTS || (phase_ok && r->after_work != 3))
            flags |= BAD_CONTROL;
    } else {
        if ((s->cause & CAUSE_EXCEPTION) || s->work >= IRQV_RUNWAY_SLOTS ||
            s->epc != p->runway + 4 * s->work)
            flags |= BAD_WORK;
        if (phase_ok && s->work != r->match_slot + 1)
            flags |= BAD_ELIGIBILITY;
        /* The match slot itself retires. Five unused issue slots
           then separate that instruction from the first vector slot. */
        if (phase_ok && r->after_work != 6)
            flags |= BAD_REDIRECT;
    }
    return flags;
}

static void finish(struct accu_result *result)
{
    const struct packet *const p = &PACKET;
    if (result->kind != ACCU_FAULT) {
        unsigned flags = p->flags;
        if (p->count != p->rows)
            flags |= BAD_SETUP;
        for (unsigned i = 0; i < p->count; ++i)
            flags |= p->row[i].flags;
        accu_exact(result, flags, 0);
    }
    accu_probe_capture(ID, p, offsetof(struct packet, row) + p->count * sizeof(struct row));
}

/* The locally armed IP7 match interrupts a warmed integer runway. EPC
   and the accumulator locate the retirement boundary independently.
   A masked visit runs all the way to the same warm vector in each form,
   so the no-exception branch path checks both MFC0 spacing and the one
   slot charged for the integer prefix or the jump delay slot. */
static void test(struct accu_result *result)
{
    static const uint32_t *const vector[VECTORS] = {
        irqv_direct_vector, irqv_integer_vector, irqv_jump_vector,
    };
    struct packet *const p = &PACKET;
    memset(p, 0, sizeof *p);
    p->magic = MAGIC;
    p->version = 2;
    const unsigned parameter = accu_test_argument();
    p->rows = (parameter ? EXPANDED_AGES : COMPACT_AGES) * VECTORS * 2 * 2;
    p->runway = IRQV_CODE + 4 * (irqv_runway - irqv_image);
    p->arm_lead = IRQV_ARM_LEAD;
    accu_after_cleanup(finish);

    p->status_before = status_read();
    if (p->status_before & STATUS_BEV_ERL_EXL_KSU) {
        p->flags |= BAD_SETUP;
        return;
    }
    status_write(p->status_before & ~STATUS_IM_IE);
    p->compare_before = C0_COMPARE();
    memcpy(saved.vector, VECTOR, sizeof saved.vector);
    __asm__ volatile("mfc0 %0,$14; mfc0 %1,$28; mfc0 %2,$29"
                     : "=r"(saved.epc), "=r"(saved.taglo), "=r"(saved.taghi));
    accu_on_cleanup(restore);
    accu_install_code((void *)IRQV_CODE, irqv_image, IRQV_CODE_BYTES);

    irqv_worker *const run = (void *)IRQV_CODE;
    for (unsigned i = 0; i < p->rows; ++i) {
        struct row *const r = &p->row[p->count++];
        const unsigned cell = parameter == 2 ? p->rows - 1 - i : i;
        r->masked = cell & 1;
        r->half = (cell >> 1) & 1;
        r->vector = (cell >> 2) % VECTORS;
        r->age = FIRST_AGE + cell / (4 * VECTORS);
        accu_install_code(VECTOR, vector[r->vector], IRQV_VECTOR_BYTES);
        memset(&LIVE, 0, sizeof LIVE);
        run(&LIVE, p->status_before & ~STATUS_IM_IE, r->age,
            r->half | (r->masked ? IRQV_MASKED_ARM : 0));
        r->sample = LIVE;
        r->flags = inspect(p, r);
    }
}

static const struct accu_parameter_range ranges[] = {
    {1, 2, 1, "Expanded match slots, forward or reverse"},
};
static const struct accu_parameters parameters = {
    .ranges = ranges, .range_count = sizeof ranges / sizeof *ranges,
};
const struct accu_test_meta accu_meta_4174 = {.parameters = &parameters};

ACCU_TEST_TABLE(accu_irq_vector_clock_tests) = {
    {ID, "cpu.ip7.vector-clock", test, .flags = ACCU_TEST_QUIET, .meta = &accu_meta_4174},
    {0},
};
