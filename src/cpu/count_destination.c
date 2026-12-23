#include "count_destination_layout.h"
#include "cpu/count_phase.h"
#include "probe_capture.h"
#include "rdram_fixtures.h"
#include "scratch_code.h"
#include "test_policy.h"

#include <rdk.h>
#include <string.h>

/* Compare WAW on a pair of MFC0 instructions independently of GPR
 * consumers. VR4300 User's Manual ch. 16 documents delayed GPR
 * publication, §5.4.5 defines the read-only PRId control. */
enum { CDI_ID = 2842, CDI_MAGIC = 0x43444931 };
enum { INLINE, NOT_TAKEN, TAKEN, ROUTES };
enum { COUNT, PRID, SOURCES };
enum { GAPS = 2, DESTINATIONS = 2, PHASES = 6, VISITS = 2,
       CASES = ROUTES * SOURCES * GAPS * DESTINATIONS,
       ROWS = VISITS * CASES * PHASES };
enum { BAD_PHASE = 1, BAD_VALUE = 2, BAD_GAP = 4 };

struct cdi_stamps {
    uint32_t time[6], second, other, marker;
};
struct cdi_row {
    struct cdi_stamps sample;
    uint32_t visit, phase, route, source, gap, distinct, cycles, flags;
};
struct cdi_packet {
    uint32_t magic, version, id, count, flags, origin, prid, opening, second, closing;
    struct cdi_row row[ROWS];
};

extern const uint32_t cdi_image[], cdi_open[], cdi_slots[], cdi_second[], cdi_close[];
typedef void cdi_worker(struct cdi_stamps *, uint32_t, void *, unsigned);
ACCU_SCRATCH_CHECK(semantic_phase_code, CDI_CODE_BYTES, 32);
ACCU_SCRATCH_BEFORE(semantic_phase_code, probe_packet);
_Static_assert(offsetof(struct cdi_stamps, second) == 24 && offsetof(struct cdi_stamps, marker) == 32 &&
               sizeof(struct cdi_row) == 68 && offsetof(struct cdi_packet, row) == 40 &&
               sizeof(struct cdi_packet) <= ACCU_probe_packet_BYTES, "CDI1 clock and packet layout");

static uint32_t mfc0(unsigned rt, unsigned rd)
{
    return 0x40000000u | (rt << 16) | (rd << 11);
}

static void install(void *entry, unsigned route, unsigned source, unsigned gap, bool distinct)
{
    static const uint32_t branch[ROUTES] = {0, 0x14000001, 0x10000001};
    const unsigned rd = source == COUNT ? 9 : 15;
    uint32_t image[CDI_CODE_BYTES / 4];
    memcpy(image, cdi_image, sizeof image);
    uint32_t *const slots = image + (cdi_slots - cdi_image);
    const unsigned first = 2 - gap;
    slots[first - 1] = branch[route];
    slots[first] = mfc0(distinct ? CDI_OTHER_RT : CDI_SECOND_RT, rd);
    if (gap)
        slots[2] = 0x24060000u | CDI_GAP_MARK; /* ADDIU a2,zero,marker */
    image[cdi_second - cdi_image] = mfc0(CDI_SECOND_RT, rd);
    accu_install_code(entry, image, sizeof image);
}

static void check(struct cdi_row *r, uint32_t origin, uint32_t prid)
{
    const struct cdi_stamps *s = &r->sample;
    const uint32_t *t = s->time;
    const unsigned opening_half = t[1] - t[0] - 1;
    const unsigned closing_half = t[4] - t[3] - 1;
    if (!accu_count_phase_cycles(t, &r->cycles) || 2 * ((t[2] - origin) % 3) + opening_half != r->phase)
        r->flags |= BAD_PHASE;
    if (s->marker != (r->gap ? CDI_GAP_MARK : CDI_BEFORE))
        r->flags |= BAD_GAP;
    if ((!r->distinct && s->other != CDI_OTHER) ||
        (r->source == PRID && (s->second != prid || (r->distinct && s->other != prid))))
        r->flags |= BAD_VALUE;
    if (r->source == COUNT && !(r->flags & BAD_PHASE)) {
        /* The first read is four or five clocks from the opening,
           before any destination stall. The second is three clocks
           before the closing stamp, after the possible stall. */
        const uint32_t first = t[2] + (opening_half + 5 - r->gap) / 2;
        const uint32_t second = t[3] - (4 - closing_half) / 2;
        if (s->second != second || (r->distinct && s->other != first))
            r->flags |= BAD_VALUE;
    }
}

static void count_destination(struct accu_result *result)
{
    struct cdi_packet *const p = (void *)ACCU_SCRATCH(probe_packet);
    void *const entry = ACCU_SCRATCH(semantic_phase_code);
    uint32_t prid;
    __asm__ volatile("mfc0 %0,$15" : "=r"(prid));
    *p = (struct cdi_packet){
        .magic = CDI_MAGIC, .version = 1, .id = CDI_ID, .origin = TICKS_READ(), .prid = prid,
        .opening = (uintptr_t)entry + 4 * (cdi_open - cdi_image),
        .second = (uintptr_t)entry + 4 * (cdi_second - cdi_image),
        .closing = (uintptr_t)entry + 4 * (cdi_close - cdi_image),
    };

    const uint32_t status = C0_STATUS();
    C0_WRITE_STATUS(status & ~1u);
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned i = 0; i < CASES; ++i) {
            const unsigned cell = visit ? CASES - 1 - i : i;
            const unsigned route = cell / (SOURCES * GAPS * DESTINATIONS);
            const unsigned source = cell / (GAPS * DESTINATIONS) % SOURCES;
            const unsigned gap = cell / DESTINATIONS % GAPS;
            const bool distinct = cell % DESTINATIONS;
            install(entry, route, source, gap, distinct);
            for (unsigned k = 0; k < PHASES; ++k) {
                struct cdi_row *r = &p->row[p->count++];
                *r = (struct cdi_row){.visit = visit, .phase = visit ? PHASES - 1 - k : k,
                                     .route = route, .source = source, .gap = gap, .distinct = distinct};
                ((cdi_worker *)entry)(&r->sample, p->origin, entry, r->phase);
            }
        }
    C0_WRITE_STATUS(status);

    for (unsigned i = 0; i < p->count; ++i) {
        check(&p->row[i], p->origin, p->prid);
        p->flags |= p->row[i].flags;
    }
    accu_exact(result, p->flags, 0);
    if (!p->flags)
        for (unsigned i = 0; i < p->count; ++i) {
            const struct cdi_row *r = &p->row[i];
            /* All original-console phases add one clock for the
               adjacent same destination, for either CP0 source. */
            const int expected = 9 + (!r->gap && !r->distinct);
            accu_timing_check(result, r->cycles, expected, expected);
        }
    accu_probe_capture(CDI_ID, p, offsetof(struct cdi_packet, row) + p->count * sizeof(struct cdi_row));
}

ACCU_TEST_TABLE(accu_count_destination_tests) = {
    {CDI_ID, "cpu.cp0.move-same-destination", count_destination, .flags = ACCU_TEST_QUIET},
    {0},
};
