#include "count_phase.h"
#include "fault.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdram_fixtures.h"
#include "refresh.h"
#include "scratch_code.h"
#include "test_policy.h"
#include "uncached_timer_layout.h"

#include <rdk.h>
#include <string.h>

enum {
    SP_ID = 4175, CACHE_ID = 4176, RDRAM_ID = 4177, MAGIC = 0x55545231, /* UTR1 */
    SP_STREAM = 0, CACHED_STREAM, RDRAM_STREAM, PHASES = 6, MAX_ROWS = 798,
    COMPACT_CUTS = 4, CUT_VISITS = 3,
    STATUS_IM_IE = 0xff01, EXL = 2, STATUS_REJECT = 0x0040001e, CAUSE_TRAP = 0x8000007c,
    EVEN_BITS = 0x5555, ODD_BITS = 0xaaaa, BANK = 0x10000, RI_ENABLE = 0x20000,
    RI_CONFIG = 0x007e3634, BANK_MAX = 2400, PAUSED_BANK_MAX = 6144,
    BAD_SETUP = 1, BAD_PHASE = 2, BAD_FRAME = 4, BAD_PREFIX = 8, BAD_RESUME = 16,
    BAD_RESTORE = 32, BAD_RETIRE = 64, BAD_ENTRY_CLOCK = 128, BAD_CONTROL_CLOCK = 256,
};

struct sample {
    uint32_t bank[2], ri_before, ri_after, ri_end;
    uint32_t goal, compare, readback, arm_cause, open[3], entry[3];
    uint32_t epc, cause, status, retire[2], hit;
    uint32_t exit[3], final_work[2], final_status, final_cause, ack_cause, done;
};

struct live {
    uint64_t registers[6];
    uint32_t origin, ticks;
    struct sample sample;
};

struct row {
    uint32_t phase, ticks, masked, flags, retired, entry_clocks, exit_clocks;
    struct sample time;
};

struct packet {
    uint32_t magic, version, id, profile, count, expected, flags, origin, stream;
    uint32_t status, compare, restored_status, restored_compare;
    struct row row[MAX_ROWS];
};

struct saved_state {
    uint32_t epc, taglo, taghi, vector[UTR_VECTOR_BYTES / 4], sp[UTR_STREAM_BYTES / 4];
    bool vector_installed, sp_installed;
};

extern const uint32_t utr_image[], utr_vector[];
static struct saved_state saved;
static volatile uint32_t *const sp = (void *)0xa4040000u;
static volatile uint32_t *const sp_image = (void *)UTR_SP;
static volatile const uint32_t *const ri = (void *)0xa4700010u;
#define VECTOR ((void *)UTR_VECTOR)
#define LIVE (*(struct live *)UTR_LIVE)
#define PACKET (*(struct packet *)ACCU_SCRATCH(probe_packet))

_Static_assert(UTR_CODE == ACCU_SCRATCH_BASE + ACCU_cache_pressure_code_OFFSET &&
               UTR_LIVE == ACCU_SCRATCH_BASE + ACCU_cache_pressure_live_OFFSET &&
               (UTR_CODE & 0x3fff) == 0x2000 && UTR_CODE_BYTES <= ACCU_cache_pressure_code_BYTES &&
               UTR_LIVE_BYTES <= ACCU_cache_pressure_live_BYTES, "Disjoint warm I-cache lines and fixed data");
_Static_assert(offsetof(struct live, origin) == UTR_ORIGIN && offsetof(struct live, sample) == UTR_SAMPLE &&
               offsetof(struct live, sample.open) == UTR_OPEN && offsetof(struct live, sample.entry) == UTR_ENTRY &&
               offsetof(struct live, sample.done) == UTR_DONE && sizeof(struct live) == UTR_LIVE_BYTES &&
               offsetof(struct packet, row) == 52 && sizeof(struct row) == 148 &&
               sizeof(struct packet) <= ACCU_probe_packet_BYTES, "UTR1 capture layout");

static unsigned restore_timer(uint32_t status, uint32_t compare, uint32_t *restored_status, uint32_t *restored_compare)
{
    if (!saved.vector_installed)
        return 0;
    C0_WRITE_STATUS(status & ~STATUS_IM_IE);
    accu_install_code(VECTOR, saved.vector, sizeof saved.vector);
    C0_WRITE_COMPARE(compare);
    __asm__ volatile("mtc0 %0,$14; mtc0 %1,$28; mtc0 %2,$29; nop; nop; nop"
                     :: "r"(saved.epc), "r"(saved.taglo), "r"(saved.taghi) : "memory");
    const bool vector_restored = !memcmp(VECTOR, saved.vector, sizeof saved.vector);
    *restored_compare = C0_COMPARE();
    C0_WRITE_STATUS(status);
    *restored_status = C0_STATUS();
    return vector_restored && *restored_compare == compare && *restored_status == status ? 0 : BAD_RESTORE;
}

static void cleanup(void)
{
    struct packet *const p = &PACKET;
    p->flags |= restore_timer(p->status, p->compare, &p->restored_status, &p->restored_compare);
    accu_probe_restore_sp_video();
    if (saved.sp_installed)
        for (unsigned i = 0; i < sizeof saved.sp / sizeof *saved.sp; ++i)
            if (sp_image[i] != saved.sp[i])
                p->flags |= BAD_RESTORE;
}

static bool interval(const uint32_t pre[3], const uint32_t post[3], uint32_t *clocks)
{
    const uint32_t stamps[] = {pre[0], pre[1], pre[2], post[0], post[1], post[2]};
    return accu_count_phase_cycles(stamps, clocks);
}

/* The two launch halves at each DPC phase give the same return
   schedule. A pending IP7 vectors five clocks after the scheduled
   return when the instruction whose fetch was blocked cannot retire.
   Match at the cutoff or later lets that word retire. */
static unsigned first_return(unsigned source, unsigned phase)
{
    static const uint8_t sp_clocks[] = {60, 59, 61};
    static const uint8_t rdram_clocks[] = {67, 69, 68};
    return (source == SP_STREAM ? sp_clocks : rdram_clocks)[phase % 3];
}

static unsigned word_period(unsigned source)
{
    return source == SP_STREAM ? 30 : 33;
}

static unsigned grade_timing(const struct packet *p, const struct row *r)
{
    const unsigned source = p->id == SP_ID ? SP_STREAM : p->id == CACHE_ID ? CACHED_STREAM : RDRAM_STREAM;
    const unsigned match = 2 * r->ticks - (r->phase & 1);
    const unsigned first = source == CACHED_STREAM ? 0 : first_return(source, r->phase);
    const unsigned period = word_period(source);
    if (r->masked) {
        const unsigned expected = source == CACHED_STREAM ? 21 : first + (source == SP_STREAM ? 482 : 530);
        return r->exit_clocks == expected ? 0 : BAD_CONTROL_CLOCK;
    }
    const unsigned retired = source == CACHED_STREAM ? match - 2 :
                             match < first ? 0 : 1 + (match - first) / period;
    const unsigned entry = source == CACHED_STREAM ? match + 6 : first + 5 + retired * period;
    return (r->retired == retired ? 0 : BAD_RETIRE) |
           (r->entry_clocks == entry ? 0 : BAD_ENTRY_CLOCK);
}

static unsigned inspect(const struct packet *p, struct row *r)
{
    const struct sample *const s = &r->time;
    const unsigned open_half = s->open[1] - s->open[0] - 1;
    const uint32_t masked = p->status & ~STATUS_IM_IE;
    const bool paused = p->id == RDRAM_ID;
    const unsigned bank_age = UTR_BANK_AGE + (p->profile == 2 ? UTR_AGE_STEP : 0) +
                              (paused ? UTR_PAUSE_LEAD : 0);
    const uint32_t expected_ri = paused ? RI_CONFIG & ~RI_ENABLE : RI_CONFIG;
    unsigned flags = 0;
    if (!interval(s->open, s->exit, &r->exit_clocks) ||
        accu_count_phase_elapsed(s->open[2], p->origin, open_half) != r->phase ||
        s->open[2] != s->goal || s->compare - s->open[2] != r->ticks ||
        s->compare != s->readback || (s->arm_cause & UTR_IP7) ||
        s->bank[1] - s->bank[0] > 96 || s->open[2] - s->bank[1] - bank_age > 2 ||
        (s->ri_before & ~BANK) != expected_ri || (!paused && !(s->ri_before & BANK)) ||
        s->ri_after != s->ri_before ||
        s->ri_end - s->bank[0] >= (paused ? PAUSED_BANK_MAX : BANK_MAX))
        flags |= BAD_PHASE;
    const uint32_t resume_status = r->masked ? masked : masked | UTR_IP7 | 1;
    if (s->done != 1 || s->final_work[0] != EVEN_BITS || s->final_work[1] != ODD_BITS ||
        s->final_status != (s->hit ? masked : resume_status) || (s->ack_cause & UTR_IP7))
        flags |= BAD_RESUME;
    if (r->masked) {
        if (s->hit || !(s->final_cause & UTR_IP7))
            flags |= BAD_FRAME;
        return flags ? flags : grade_timing(p, r);
    }
    if (s->hit != 1 || (s->cause & (CAUSE_TRAP | UTR_IP7)) != UTR_IP7 ||
        s->status != (resume_status | EXL) || s->final_cause & UTR_IP7 ||
        !interval(s->open, s->entry, &r->entry_clocks))
        flags |= BAD_FRAME;

    /* A prefix of unique bits independently identifies the number of
       retired words. EPC should name the next word in that stream. */
    const uint32_t work = s->retire[0] | s->retire[1];
    while (r->retired < UTR_WORDS && (work & (1u << r->retired)))
        ++r->retired;
    const unsigned prefix = (1u << r->retired) - 1;
    if (s->retire[0] != (prefix & EVEN_BITS) || s->retire[1] != (prefix & ODD_BITS) ||
        s->epc != p->stream + 4 * r->retired)
        flags |= BAD_PREFIX;
    return flags ? flags : grade_timing(p, r);
}

static void finish(struct accu_result *result)
{
    const struct packet *const p = &PACKET;
    if (result->kind != ACCU_FAULT)
        accu_exact(result, p->flags | (p->count == p->expected ? 0 : BAD_SETUP), 0);
    accu_probe_capture(p->id, p, offsetof(struct packet, row) + p->count * sizeof(struct row));
}

static unsigned compact_deadline(unsigned source, unsigned phase, unsigned visit)
{
    if (source == CACHED_STREAM)
        return 3 + 2 * visit;
    /* Visit the last tick before each transition, the first tick after
       it, and the middle of the new plateau. Use both Count halves at
       each of the three DPC-relative phases. */
    static const int8_t offsets[] = {-1, 0, 6};
    const unsigned cutoff = first_return(source, phase) + (visit / CUT_VISITS) * word_period(source);
    return (cutoff + (phase & 1) + 1) / 2 + offsets[visit % CUT_VISITS];
}

/* The warmed launcher and vector are shared by the three execution
   sources. Only the address of the identical marker stream changes.
   The handler samples the two retirement registers before acknowledging
   IP7, then ERET uses the observed EPC and checks the completed work. */
static void run(struct accu_result *result, unsigned source, unsigned id)
{
    static const unsigned first[] = {18, 3, 19};
    static const unsigned last[] = {100, 9, 150};
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    struct packet *const p = &PACKET;
    memset(p, 0, offsetof(struct packet, row));
    p->magic = MAGIC;
    p->version = 1;
    p->id = id;
    p->profile = accu_test_argument();
    p->stream = source == SP_STREAM ? UTR_SP :
                (UTR_CODE + UTR_STREAM_OFFSET) | (source == RDRAM_STREAM ? 0x20000000 : 0);
    const unsigned visits = p->profile ? last[source] - first[source] + 1 :
                            source == CACHED_STREAM ? COMPACT_CUTS : COMPACT_CUTS * CUT_VISITS;
    p->expected = PHASES * (visits + 1);
    if (!accu_probe_claim_sp_video(result))
        return;
    saved.vector_installed = saved.sp_installed = false;
    accu_on_cleanup(cleanup);
    accu_after_cleanup(finish);
    p->status = C0_STATUS();
    if ((p->status & STATUS_REJECT) || !accu_guard_rcp_origin(&p->origin) ||
        !accu_probe_quiet_ntsc_video() || (*ri & ~BANK) != RI_CONFIG ||
        (sp[4] & 0xd) != 1 || sp[5] || sp[6]) {
        p->flags = BAD_SETUP;
        return;
    }

    C0_WRITE_STATUS(p->status & ~STATUS_IM_IE);
    /* On RDRAM the automatic refresh aperture moves the restart point
       even when the DPC phase and Compare match are fixed. Use the
       shared guard's short, drained pause for that scored holdout. */
    const bool paused = source == RDRAM_STREAM;
    if (paused && !accu_refresh_begin_horizontal(result, 3093)) {
        p->flags = BAD_SETUP;
        return;
    }
    p->compare = C0_COMPARE();
    memcpy(saved.vector, VECTOR, sizeof saved.vector);
    __asm__ volatile("mfc0 %0,$14; mfc0 %1,$28; mfc0 %2,$29"
                     : "=r"(saved.epc), "=r"(saved.taglo), "=r"(saved.taghi));
    if (source == SP_STREAM) {
        for (unsigned i = 0; i < sizeof saved.sp / sizeof *saved.sp; ++i) {
            saved.sp[i] = sp_image[i];
            sp_image[i] = utr_image[UTR_STREAM_OFFSET / 4 + i];
        }
        saved.sp_installed = true;
        __asm__ volatile("sync" ::: "memory");
    }
    accu_install_code((void *)UTR_CODE, utr_image, UTR_CODE_BYTES);
    accu_install_code(VECTOR, utr_vector, UTR_VECTOR_BYTES);
    saved.vector_installed = true;

    void (*const worker)(struct live *, uint32_t, uintptr_t, unsigned) = (void *)UTR_CODE;
    for (unsigned i = 0; i < p->expected; ++i) {
        struct row *const r = &p->row[p->count++];
        const unsigned cell = p->profile == 2 ? p->expected - 1 - i : i;
        r->phase = cell % PHASES;
        r->masked = cell / PHASES == visits;
        const unsigned visit = r->masked ? 0 : cell / PHASES;
        r->ticks = p->profile ? first[source] + visit : compact_deadline(source, r->phase, visit);
        r->flags = r->retired = r->entry_clocks = r->exit_clocks = 0;
        LIVE.origin = p->origin;
        LIVE.ticks = r->ticks;
        memset(&LIVE.sample, 0, sizeof LIVE.sample);
        if (paused) {
            struct accu_refresh_edge edge;
            if (!accu_refresh_rising_window(result, false, &edge)) {
                p->flags |= BAD_SETUP;
                break;
            }
            LIVE.sample.bank[0] = edge.lower;
            LIVE.sample.bank[1] = edge.upper;
        }
        const unsigned control = r->phase | (r->masked ? UTR_MASKED : 0) |
                                 (p->profile == 2 ? UTR_LATE_BANK : 0) | (paused ? UTR_PAUSED : 0);
        worker(&LIVE, p->status & ~STATUS_IM_IE, p->stream, control);
        const bool resumed = !paused || accu_refresh_resume(result);
        r->time = LIVE.sample;
        r->flags = inspect(p, r);
        p->flags |= r->flags;
        if (!resumed) {
            p->flags |= BAD_RESTORE;
            break;
        }
    }
}

static void sp_stream(struct accu_result *result) { run(result, SP_STREAM, SP_ID); }
static void cached_stream(struct accu_result *result) { run(result, CACHED_STREAM, CACHE_ID); }
static void rdram_stream(struct accu_result *result) { run(result, RDRAM_STREAM, RDRAM_ID); }

static const struct accu_parameter_range ranges[] = {{1, 2, 1, "Expanded forward or reverse Compare sweep"}};
static const struct accu_parameters params = {.ranges = ranges, .range_count = 1};
const struct accu_test_meta accu_meta_4175 = {.parameters = &params};
const struct accu_test_meta accu_meta_4176 = {.parameters = &params};
const struct accu_test_meta accu_meta_4177 = {.parameters = &params};

ACCU_TEST_TABLE(accu_uncached_timer_tests) = {
    {SP_ID, "cpu.ip7.retirement-sp", sp_stream, .flags = ACCU_TEST_RCP_PHASE_ENTRY | ACCU_TEST_CLEAR_PI,
     .meta = &accu_meta_4175},
    {CACHE_ID, "cpu.ip7.retirement-cached", cached_stream, .flags = ACCU_TEST_RCP_PHASE_ENTRY | ACCU_TEST_CLEAR_PI,
     .meta = &accu_meta_4176},
    {RDRAM_ID, "cpu.ip7.retirement-uncached-rdram", rdram_stream, .flags = ACCU_TEST_RCP_PHASE_ENTRY | ACCU_TEST_CLEAR_PI,
     .meta = &accu_meta_4177},
    {0},
};

#include "uncached_timer_redirect.inc"

#include "uncached_timer_first_redirect.inc"

#include "hot_sync_redirect.inc"

#include "first_fetch_without_vector.inc"

#include "redirect_fault_stage.inc"
