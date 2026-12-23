#include "cp0_read_consumer_layout.h"
#include "count_phase.h"
#include "fault.h"
#include "probe_capture.h"
#include "rdram_fixtures.h"
#include "scratch_code.h"
#include "test_policy.h"

#include <rdk.h>
#include <string.h>

enum { CRU_ID = 2847, CRU_MAGIC = 0x43525531 };
enum { STATUS, PRID, CAUSE, COUNT, SOURCES };
enum { GAPS = 2, PHASES = 6 };
enum { BAD_PHASE = 1, BAD_VALUE = 2, BAD_MARKER = 4 };
enum { OR_VALUE, ADD_VALUE, BRANCH };
enum { V0 = 2, V1 = 3, A2 = 6, T3 = 11, T4 = 12, T9 = 25 };

#define OR(rd, rs, rt) ((rs) << 21 | (rt) << 16 | (rd) << 11 | 0x25u)
#define ADDIU(rt, rs, imm) (0x24000000u | (rs) << 21 | (rt) << 16 | (imm))
#define COND(op, rs) ((op) | (rs) << 21 | T9 << 16 | 2u)

static const struct cru_arm {
    uint32_t instruction;
    unsigned kind;
    bool uses_read, writes_read, taken;
} arms[] = {
    {OR(V0, V1, T4), OR_VALUE},
    {OR(V0, T3, T4), OR_VALUE, .uses_read = true},
    {OR(V0, T4, T3), OR_VALUE, .uses_read = true},
    {OR(T3, T3, T4), OR_VALUE, .uses_read = true, .writes_read = true},
    {OR(T3, V1, T4), OR_VALUE, .writes_read = true},
    {ADDIU(V0, V1, 1), ADD_VALUE},
    {ADDIU(V0, T3, 1), ADD_VALUE, .uses_read = true},
    {COND(0x10000000u, V1), BRANCH},
    {COND(0x10000000u, T3), BRANCH, .uses_read = true},
    {COND(0x14000000u, V1), BRANCH, .taken = true},
    {COND(0x14000000u, T3), BRANCH, .uses_read = true, .taken = true},
};

enum { ARMS = sizeof arms / sizeof arms[0], ROWS = SOURCES * ARMS * GAPS * PHASES };

struct cru_sample {
    uint32_t time[6], read, output, gap_marker, path_marker;
};
struct cru_row {
    struct cru_sample sample;
    uint32_t source, arm, gap, phase, cycles, flags;
};
struct cru_packet {
    uint32_t magic, version, id, count, flags, origin;
    uint32_t status, prid, cause, opening, producer, consumer, closing;
    struct cru_row row[ROWS];
};

extern const uint32_t cru_image[], cru_open[], cru_producer_slots[], cru_consumer[], cru_close[];
typedef void cru_worker(struct cru_sample *, uint32_t, void *, unsigned);
ACCU_SCRATCH_CHECK(semantic_phase_code, CRU_CODE_BYTES, 32);
ACCU_SCRATCH_BEFORE(semantic_phase_code, probe_packet);
_Static_assert(offsetof(struct cru_sample, read) == 24 && offsetof(struct cru_sample, path_marker) == 36 &&
               sizeof(struct cru_row) == 64 && offsetof(struct cru_packet, row) == 52 &&
               sizeof(struct cru_packet) <= ACCU_probe_packet_BYTES, "CRU1 sampler and packet");

static void install(void *entry, unsigned source, const struct cru_arm *arm, unsigned gap)
{
    static const unsigned cp0_register[] = {12, 15, 13, 9};
    const uint32_t producer = 0x40000000u | T3 << 16 | cp0_register[source] << 11;
    uint32_t image[CRU_CODE_BYTES / 4];
    memcpy(image, cru_image, sizeof image);
    uint32_t *const slots = image + (cru_producer_slots - cru_image);
    slots[0] = gap ? producer : 0;
    slots[1] = gap ? ADDIU(A2, 0, CRU_GAP_MARK) : producer;
    image[cru_consumer - cru_image] = arm->instruction;
    accu_install_code(entry, image, sizeof image);
}

static void check(const struct cru_packet *p, struct cru_row *r)
{
    const struct cru_arm *a = &arms[r->arm];
    const struct cru_sample *s = &r->sample;
    const uint32_t *t = s->time;
    const unsigned half = t[1] - t[0] - 1;
    if (!accu_count_phase_cycles(t, &r->cycles) || 2 * ((t[2] - p->origin) % 3) + half != r->phase)
        r->flags |= BAD_PHASE;
    if (s->gap_marker != (r->gap ? CRU_GAP_MARK : CRU_SENTINEL) ||
        s->path_marker != (a->taken ? 1u : 2u))
        r->flags |= BAD_MARKER;
    if (r->flags & BAD_PHASE)
        return;

    /* Count reaches the consumer two or three clocks after the opening
       stamp. In an adjacent dependency, the original console forwards
       that sample but commits the sample one CPU clock later to the GPR.
       The two values differ only when the stall crosses a Count edge. */
    const uint32_t reference[] = {p->status, p->prid, p->cause, t[2] + (half + 3 - r->gap) / 2};
    const uint32_t forwarded = reference[r->source];
    const uint32_t operand = a->uses_read ? forwarded : CRU_INDEPENDENT;
    const bool late_count = r->source == COUNT && a->uses_read && !r->gap && !half;
    const uint32_t committed = forwarded + late_count;
    uint32_t output = CRU_SENTINEL;
    if (a->kind == OR_VALUE)
        output = operand | CRU_OR_BITS;
    if (a->kind == ADD_VALUE)
        output = operand + 1;

    /* Cause.IP can change while IE is clear. Ignore it only in witnesses
       sourced from Cause; the OR and +1 cannot carry into or out of IP. */
    const uint32_t read_mask = r->source == CAUSE ? ~0xff00u : UINT32_MAX;
    const uint32_t output_mask = a->uses_read && a->kind != BRANCH ? read_mask : UINT32_MAX;
    const uint32_t expected_read = a->writes_read ? output : committed;
    const uint32_t expected_output = a->writes_read ? CRU_SENTINEL : output;
    const uint32_t result_mask = a->writes_read ? output_mask : read_mask;
    const uint32_t other_mask = a->writes_read ? UINT32_MAX : output_mask;
    if (((s->read ^ expected_read) & result_mask) || ((s->output ^ expected_output) & other_mask))
        r->flags |= BAD_VALUE;
}

/* Observe the single MFC0 load-use interval (VR4300 User's Manual ch. 16).
   Keep its consumer at the same PC in both gap arms and vary only the
   decoded register use, branch decision, or gap marker. */
static void cp0_read_consumer(struct accu_result *result)
{
    struct cru_packet *const p = (void *)ACCU_SCRATCH(probe_packet);
    void *const entry = ACCU_SCRATCH(semantic_phase_code);
    uint32_t origin;
    if (!accu_guard_rcp_origin(&origin)) {
        accu_exact(result, BAD_PHASE, 0);
        return;
    }
    *p = (struct cru_packet){
        .magic = CRU_MAGIC, .version = 1, .id = CRU_ID, .origin = origin,
        .opening = (uintptr_t)entry + 4 * (cru_open - cru_image),
        .producer = (uintptr_t)entry + 4 * (cru_producer_slots - cru_image),
        .consumer = (uintptr_t)entry + 4 * (cru_consumer - cru_image),
        .closing = (uintptr_t)entry + 4 * (cru_close - cru_image),
    };

    /* Keep CP0 state as inherited. Mask only interrupt entry during the
       sweep, with references read after the Status write has settled. */
    const uint32_t saved_status = C0_STATUS();
    p->status = saved_status & ~1u;
    uint32_t prid, cause;
    __asm__ volatile("mtc0 %2,$12; nop; nop; nop; mfc0 %0,$15; mfc0 %1,$13"
                     : "=r"(prid), "=r"(cause) : "r"(p->status) : "memory");
    p->prid = prid;
    p->cause = cause;
    for (unsigned source = 0; source < SOURCES; ++source)
        for (unsigned arm = 0; arm < ARMS; ++arm)
            for (unsigned gap = 0; gap < GAPS; ++gap) {
                install(entry, source, &arms[arm], gap);
                for (unsigned phase = 0; phase < PHASES; ++phase) {
                    struct cru_row *r = &p->row[p->count++];
                    *r = (struct cru_row){.source = source, .arm = arm, .gap = gap, .phase = phase};
                    ((cru_worker *)entry)(&r->sample, p->origin, entry, phase);
                }
            }
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(saved_status) : "memory");

    for (unsigned i = 0; i < p->count; ++i) {
        check(p, &p->row[i]);
        p->flags |= p->row[i].flags;
    }
    accu_exact(result, p->flags, 0);
    if (!p->flags)
        for (unsigned i = 0; i < p->count; ++i) {
            const struct cru_row *r = &p->row[i];
            const struct cru_arm *a = &arms[r->arm];
            /* One fallthrough word is skipped on the taken route.
               The adjacent GPR read contributes one interlock clock. */
            const int expected = 8 - a->taken + (!r->gap && a->uses_read);
            accu_timing_check(result, r->cycles, expected, expected);
        }
    accu_probe_capture(CRU_ID, p, offsetof(struct cru_packet, row) + p->count * sizeof(struct cru_row));
}

ACCU_TEST_TABLE(accu_cp0_read_consumer_tests) = {
    {CRU_ID, "cpu.cp0.move-first-consumer", cp0_read_consumer,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_RCP_PHASE_ENTRY},
    {0},
};
