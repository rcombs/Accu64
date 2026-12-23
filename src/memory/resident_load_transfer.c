#include "cpu/count_phase.h"
#include "fault.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdram_fixtures.h"
#include "resident_load_transfer_layout.h"
#include "scratch_code.h"
#include "test_policy.h"

#include <rdk.h>
#include <stddef.h>
#include <string.h>

enum { ID = 2848, MAGIC = 0x524c5431, PHASES = 6 };
enum { BEQ, BNE, ADDU, MTHI, MTLO, MTC0, MFHI, LD_LW, LW_LD };
enum { NO_LOAD, INDEPENDENT, DEPENDENT };
enum { BAD_SETUP = 1, BAD_DATA = 2, BAD_PHASE = 4, BAD_TAG = 8, BAD_RESTORE = 16 };
enum { ZERO_TEST = 0, NONZERO = 0x81234580, SECOND_WORD = 0x9fedc980 };
#define FIRST64 UINT64_C(0x92345678abcdef01)
#define SECOND64 UINT64_C(0xc26479ace1358871)
#define OTHER64 UINT64_C(0x2a763a82777eee80)
#define LOAD_SEED UINT64_C(0x3f569687d3a55c80)
#define HI_SEED UINT64_C(0x1d2c53abc24d3180)
#define LO_SEED UINT64_C(0x2af08765b135a680)
#define TAGLO_MASK UINT32_C(0x0fffffc0)

struct arm { uint8_t op, use, gap, taken; };

#define CONTROL(op, taken) {op, NO_LOAD, 0, taken}, {op, INDEPENDENT, 0, taken}, {op, INDEPENDENT, 1, taken}
#define DEPENDENCIES(op, taken) CONTROL(op, taken), {op, DEPENDENT, 0, taken}, {op, DEPENDENT, 1, taken}
static const struct arm arms[] = {
    DEPENDENCIES(BEQ, 0), DEPENDENCIES(BEQ, 1), DEPENDENCIES(BNE, 0), DEPENDENCIES(BNE, 1),
    DEPENDENCIES(ADDU, 0), DEPENDENCIES(MTHI, 0), DEPENDENCIES(MTLO, 0), DEPENDENCIES(MTC0, 0),
    CONTROL(MFHI, 0), CONTROL(LD_LW, 0), CONTROL(LW_LD, 0),
};
#undef DEPENDENCIES
#undef CONTROL
enum { ARMS = sizeof arms / sizeof *arms, ROWS = ARMS * PHASES };

struct operands {
    uint64_t first64;
    uint32_t first32, reserved0;
    uint64_t second64;
    uint32_t second32, reserved1;
    uint64_t independent, load_seed, hi_seed, lo_seed;
};

struct trace {
    uint32_t stamp[6], path, taglo, tags[4], saved_tags[2], restored_tags[2];
    uint64_t loaded, value, hi, lo, saved_hi, saved_lo, restored_hi, restored_lo;
};

struct row {
    uint32_t index, op, use, gap, taken, phase, flags, clocks;
    struct trace trace;
};

struct packet {
    uint32_t magic, version, parameter, count, expected, flags, origin, elapsed;
    uint32_t code, consumer, close, frame, live, stride, video, reserved;
    struct row row[ROWS];
};

#define REPORT (*(struct packet *)ACCU_SCRATCH(probe_packet))
static volatile const uint32_t *const vi = (void *)0xa4400000;
static bool video_saved;
static uint64_t caller_hi, caller_lo;
static uint32_t caller_taglo, caller_taghi;

extern const uint32_t accu_rlt_image[], accu_rlt_end[], accu_rlt_body[];

_Static_assert(sizeof(struct operands) == 64 && offsetof(struct operands, first32) == RLT_FIRST32 &&
               offsetof(struct operands, second32) == RLT_SECOND32 &&
               offsetof(struct operands, independent) == RLT_INDEPENDENT &&
               sizeof(struct trace) == RLT_TRACE_BYTES && offsetof(struct trace, tags) == RLT_TAGS &&
               offsetof(struct trace, loaded) == RLT_LOADED &&
               offsetof(struct trace, restored_lo) == RLT_RESTORED_LO &&
               sizeof(struct row) == 160 && offsetof(struct packet, row) == 64 &&
               sizeof REPORT <= ACCU_probe_packet_BYTES, "Resident transfer packet and scratch layout");
_Static_assert((RLT_CODE & 31) == 0 && RLT_CODE_MAX <= RLJ_CODE_MAX &&
               (RLT_FRAME & 0x1fff) == 0x800 && (RLT_LIVE & 0x1fff) == 0x1c00 &&
               sizeof(struct operands) <= CLR_FRAME_BYTES &&
               RLT_LIVE + RLT_TRACE_BYTES < ACCU_SCRATCH_BASE + ACCU_PROBE_PACKET_OFFSET,
               "Worker, cache-resident operands and output use separate scratch indices");

static void restore(void)
{
    if (!video_saved)
        return;
    video_saved = false;
    accu_probe_restore_video();
    __asm__ volatile("mthi %0; nop; nop; mtlo %1; mtc0 %2,$28; mtc0 %3,$29; nop; nop"
                     :: "r"(caller_hi), "r"(caller_lo), "r"(caller_taglo), "r"(caller_taghi) : "memory");
}

static uint32_t iword(unsigned op, unsigned rs, unsigned rt, unsigned imm)
{
    return (op << 26) | (rs << 21) | (rt << 16) | imm;
}

static bool long_producer(unsigned op)
{
    return op == MTHI || op == MTLO || op == LD_LW;
}

static void install(const struct arm *a, size_t bytes)
{
    enum { V0 = 2, V1 = 3, A2 = 6, S0 = 16, S1 = 17, LW = 0x23, LD = 0x37 };
    uint32_t image[RLT_CODE_MAX / 4];
    memcpy(image, accu_rlt_image, bytes);
    uint32_t *const slot = image + (accu_rlt_body - accu_rlt_image);
    if (a->use != NO_LOAD) {
        const bool wide = long_producer(a->op);
        slot[1 - a->gap] = iword(wide ? LD : LW, S0, V0, wide ? RLT_FIRST64 : RLT_FIRST32);
    }
    const unsigned source = a->use == DEPENDENT ? V0 : S1;
    switch (a->op) {
    case BEQ: slot[2] = iword(4, source, 0, 3); break;
    case BNE: slot[2] = iword(5, source, 0, 3); break;
    case ADDU: slot[2] = (source << 21) | (V1 << 16) | (A2 << 11) | 0x21; break;
    case MTHI: slot[2] = (source << 21) | 0x11; break;
    case MTLO: slot[2] = (source << 21) | 0x13; break;
    case MTC0: slot[2] = iword(0x10, 4, source, 28 << 11); break; /* TagLo only */
    case MFHI: slot[2] = (A2 << 11) | 0x10; break;
    case LD_LW: slot[2] = iword(LW, S0, A2, RLT_SECOND32); break;
    case LW_LD: slot[2] = iword(LD, S0, A2, RLT_SECOND64); break;
    }
    accu_install_code((void *)RLT_CODE, image, bytes);
}

static uint64_t sign_extend(uint32_t value)
{
    return (uint64_t)(int64_t)(int32_t)value;
}

static struct operands operands(const struct arm *a)
{
    struct operands f = {
        .first64 = FIRST64, .first32 = NONZERO, .second64 = SECOND64, .second32 = SECOND_WORD,
        .independent = (long_producer(a->op) ? OTHER64 : sign_extend(0x00123480)),
        .load_seed = LOAD_SEED, .hi_seed = HI_SEED, .lo_seed = LO_SEED,
    };
    if (a->op == MTC0)
        f.first32 = 0x00abc180;
    if (a->op <= BNE) {
        const bool zero = a->taken == (a->op == BEQ);
        const uint32_t compared = zero ? ZERO_TEST : NONZERO;
        const uint32_t opposite = zero ? NONZERO : ZERO_TEST;
        f.first32 = a->use == DEPENDENT ? compared : opposite;
        f.independent = sign_extend(compared);
        f.load_seed = a->use == INDEPENDENT ? LOAD_SEED : sign_extend(opposite);
    }
    return f;
}

static bool resident(uint32_t tag, uint32_t address)
{
    return (tag & 0x0fffff80) == (((address & 0x1ffff000) >> 4) | 0x80);
}

static unsigned grade(struct row *r, const struct operands *f)
{
    const struct arm *a = &arms[r->index];
    const struct trace *t = &r->trace;
    const uint64_t loaded = a->use == NO_LOAD ? f->load_seed :
        long_producer(a->op) ? f->first64 : sign_extend(f->first32);
    const uint64_t source = a->use == DEPENDENT ? loaded : f->independent;
    uint64_t result = 0;
    switch (a->op) {
    case ADDU: result = sign_extend((uint32_t)source + RLT_ADDEND); break;
    case MFHI: result = HI_SEED; break;
    case LD_LW: result = sign_extend(SECOND_WORD); break;
    case LW_LD: result = SECOND64; break;
    }

    unsigned flags = 0;
    if (t->loaded != loaded || t->path != 1u + a->taken || t->value != result ||
            t->hi != (a->op == MTHI ? source : HI_SEED) ||
            t->lo != (a->op == MTLO ? source : LO_SEED) ||
            t->taglo != (a->op == MTC0 ? (uint32_t)source & TAGLO_MASK : 0))
        flags |= BAD_DATA;
    if (!resident(t->tags[0], RLT_CODE + RLT_BODY) || !resident(t->tags[1], RLT_CODE + RLT_CLOSE) ||
            !resident(t->tags[2], RLT_FRAME) || !resident(t->tags[3], RLT_FRAME + 16))
        flags |= BAD_TAG;
    if (t->saved_hi != t->restored_hi || t->saved_lo != t->restored_lo ||
            t->saved_tags[0] != t->restored_tags[0] || t->saved_tags[1] != t->restored_tags[1])
        flags |= BAD_RESTORE;
    if (!accu_count_phase_cycles(t->stamp, &r->clocks) ||
            2 * ((t->stamp[2] - REPORT.origin) % 3) + t->stamp[1] - t->stamp[0] - 1 != r->phase)
        flags |= BAD_PHASE;
    return flags;
}

static unsigned expected_clocks(const struct row *r)
{
    /* The opening Count and six issued slots give seven clocks.
       VR4300 UM §§4.2–4.3 describes the delay slot and load-use
       interlock. Hardware calibration adds one issue clock for
       MTC0 TagLo even in its no-load control. */
    return 7 + (r->op == MTC0) + (r->use == DEPENDENT && !r->gap);
}

static void resident_load_transfer(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    struct packet *const p = &REPORT;
    const uint32_t started = TICKS_READ();
    memset(p, 0, sizeof *p);
    p->magic = MAGIC;
    p->version = 1;
    p->parameter = accu_test_argument();
    p->expected = ROWS;
    p->code = RLT_CODE;
    p->consumer = RLT_CODE + RLT_BODY + 8;
    p->close = RLT_CODE + RLT_CLOSE;
    p->frame = RLT_FRAME;
    p->live = RLT_LIVE;
    p->stride = sizeof(struct row);
    const size_t bytes = 4 * (accu_rlt_end - accu_rlt_image);
    __asm__ volatile("mfhi %0; mflo %1; mfc0 %2,$28; mfc0 %3,$29"
                     : "=r"(caller_hi), "=r"(caller_lo), "=r"(caller_taglo), "=r"(caller_taghi));
    accu_probe_save_video();
    video_saved = true;
    accu_on_cleanup(restore);
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    if (bytes > RLT_CODE_MAX || !accu_guard_rcp_origin(&p->origin) || !accu_probe_quiet_ntsc_video()) {
        p->flags = BAD_SETUP;
        goto done;
    }
    p->video = vi[0];
    if (p->video) {
        p->flags = BAD_SETUP;
        goto done;
    }
    for (unsigned i = 0; i < ARMS; ++i) {
        const unsigned index = p->parameter ? ARMS - 1 - i : i;
        const struct arm *a = &arms[index];
        const struct operands f = operands(a);
        install(a, bytes);
        *(struct operands *)RLT_FRAME = f;

        for (unsigned j = 0; j < PHASES; ++j) {
            const unsigned phase = p->parameter ? PHASES - 1 - j : j;
            struct row *r = &p->row[p->count++];
            r->index = index;
            r->op = a->op;
            r->use = a->use;
            r->gap = a->gap;
            r->taken = a->taken;
            r->phase = phase;
            ((void (*)(void *, uint32_t, unsigned))RLT_CODE)((void *)RLT_LIVE, p->origin, phase);
            r->trace = *(const struct trace *)RLT_LIVE;
            r->flags = grade(r, &f);
            p->flags |= r->flags;
        }
    }

done:
    p->elapsed = TICKS_READ() - started;
    accu_probe_capture(ID, p, offsetof(struct packet, row) + p->count * sizeof *p->row);
    accu_exact(result, p->flags, 0);
    if (!p->flags)
        for (unsigned i = 0; i < p->count; ++i) {
            const unsigned expected = expected_clocks(&p->row[i]);
            accu_timing_check(result, p->row[i].clocks, expected, expected);
        }
}

static const struct accu_parameter_range ranges[] = {{1, 1, 1, "Reverse the complete warm-transfer matrix"}};
static const struct accu_parameters parameters = {.ranges = ranges, .range_count = 1};
const struct accu_test_meta accu_meta_2848 = {.parameters = &parameters};

ACCU_TEST_TABLE(accu_resident_load_transfer_tests) = {
    {ID, "cpu.resident-load-transfer (CPU clocks)", resident_load_transfer,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_RCP_PHASE_ENTRY, .meta = &accu_meta_2848},
    {0},
};
