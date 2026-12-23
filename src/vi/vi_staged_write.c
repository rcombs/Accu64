#include "cpu/semantic.h"
#include "probe_capture.h"
#include "rdp/rdp_vi.h"
#include "rdram_fixtures.h"
#include "scratch_code.h"
#include "vi_staged_write_layout.h"

#include <string.h>

/* Which CPU writes to VI_STAGED_DATA reach the line buffer? Compare
 * the stopped diagnostic latch with the same transaction while the
 * ordinary RGBA16 replicate program is running. The lane and address
 * map is from N64brew Video Interface rev 5791 and #2708. */
enum {
    TEST_ID = 2720,
    REG_CTRL = 0, REG_ORIGIN, REG_WIDTH, REG_INTR, REG_CURRENT, REG_BURST,
    REG_VSYNC, REG_HSYNC, REG_LEAP, REG_H_VIDEO, REG_V_VIDEO, REG_V_BURST,
    REG_X_SCALE, REG_Y_SCALE, REG_TEST_ADDR, REG_STAGED_DATA,
    DIAGNOSTIC = 0x3880, REPLICATE = 0x3302,
    V_WINDOW = 0x002500a3,       /* Last active progressive line is CURRENT 162. */
    STOP_LIMIT = 45000,          /* Over 15 NTSC lines, safely below a field. */
    SLOTS = 128, SACRIFICE = 120, SOURCE_WORDS = 1024, SOURCE_PAD = 256,
    ACCU_vsw_frame_OFFSET = 0x10000, ACCU_vsw_frame_BYTES = SOURCE_WORDS * 4,
    ACCU_vsw_code_OFFSET = 0x11000, ACCU_vsw_code_BYTES = VSW_IMAGE_BYTES,
};
ACCU_SCRATCH_CHECK(vsw_frame, SOURCE_WORDS * 4, 64);
ACCU_SCRATCH_CHECK(vsw_code, VSW_IMAGE_BYTES, 32);
ACCU_SCRATCH_BEFORE(vsw_frame, vsw_code);
ACCU_SCRATCH_BEFORE(vsw_code, probe_packet);

enum { SHAM, DATA01 = 3, DATA012 = 7, DATA013 = 11, FULL = 15 };
struct arm {
    unsigned beam, mask;
    bool overwrite;
};
static const struct arm arms[] = {
    {0, SHAM}, {0, VSW_ADDRESS_ONLY}, {0, DATA01}, {0, DATA012},
    {0, DATA013}, {0, FULL},
    {VSW_BLANK_BEAM, SHAM}, {VSW_BLANK_BEAM, VSW_ADDRESS_ONLY}, {VSW_BLANK_BEAM, FULL},
    {VSW_ACTIVE_BEAM, SHAM}, {VSW_ACTIVE_BEAM, VSW_ADDRESS_ONLY}, {VSW_ACTIVE_BEAM, FULL},
    {VSW_ACTIVE_BEAM, SHAM, true},
};

struct beam_witness {
    uint32_t edge_lo, edge_hi, before_beam, offer, commit, fence, after_beam, live_ctrl;
    uint32_t stop_beam, stop, stop_ctrl, stopped;
};
_Static_assert(sizeof(struct beam_witness) == 48, "VI staged write witness");
struct arm_capture {
    uint32_t beam, mask, h_start, started, finished, diagnostic_ctrl, diagnostic_count;
    struct beam_witness witness;
    uint32_t slots[SLOTS];
};
struct staged_capture {
    uint32_t magic, version, id, visits;
    struct semantic_log log;
    uint32_t owned, complete;
    uint32_t saved[REG_STAGED_DATA], restored[REG_STAGED_DATA];
    uint32_t original[SLOTS], restored_slots[SLOTS];
    struct arm_capture arm[sizeof arms / sizeof *arms];
};
_Static_assert(sizeof(struct staged_capture) <= ACCU_probe_packet_BYTES, "VSW1 packet");
#define CAPTURE ((struct staged_capture *)ACCU_SCRATCH(probe_packet))

enum { RELEASED, REGISTERS, BUFFER };
static volatile uint32_t *const vi = (void *)0xa4400000;
extern const uint32_t vi_staged_write_image[];
static const uint32_t payload[] = {0xf80107c1, 0x003fffff, 0x96, 0x5aa55aa5};
static const uint32_t sacrificial[] = {0x43444345, 0x43464347, 0x75, 0};

static void read_slots(uint32_t *slots)
{
    for (unsigned i = 0; i < SLOTS; ++i) {
        vi[REG_TEST_ADDR] = i;
        (void)vi[REG_STAGED_DATA];
        slots[i] = vi[REG_STAGED_DATA];
    }
}

static void write_slot(unsigned slot, uint32_t value)
{
    vi[REG_TEST_ADDR] = slot;
    vi[REG_STAGED_DATA] = value;
}

static uint32_t seed(unsigned slot)
{
    if (slot % 4 == 3) return 0;
    if (slot % 4 == 2) return 0x40 + slot / 4;
    return 0xa5005a00u | (slot << 16) | slot;
}

static uint32_t start_slot(const struct arm *arm, unsigned slot)
{
    if (slot >= SACRIFICE && slot < SACRIFICE + 4) return sacrificial[slot - SACRIFICE];
    if (arm->overwrite && slot >= VSW_SLOT && slot < VSW_SLOT + 3) return payload[slot - VSW_SLOT];
    return seed(slot);
}

static void restore(void)
{
    if (!CAPTURE->owned) return;
    accu_vi_stop_scanout();
    if (CAPTURE->owned == BUFFER) {
        vi[REG_CTRL] = DIAGNOSTIC;
        for (unsigned i = 0; i < SLOTS; ++i)
            write_slot(i, CAPTURE->original[i]);
        read_slots(CAPTURE->restored_slots);
    }
    vi[REG_CTRL] = 0;
    for (unsigned i = 1; i < REG_STAGED_DATA; ++i)
        if (i != REG_CURRENT) vi[i] = CAPTURE->saved[i];
    vi[REG_CURRENT] = 0;
    vi[REG_CTRL] = CAPTURE->saved[REG_CTRL];
    for (unsigned i = 0; i < REG_STAGED_DATA; ++i)
        CAPTURE->restored[i] = vi[i];
    CAPTURE->owned = RELEASED;
}

static uint32_t source(unsigned index)
{
    /* Distinct source words with both low bits set to give full coverage. */
    return 0x60010001u | (index << 1);
}

static void check(unsigned arm, unsigned field, uint32_t actual, uint32_t expected)
{
    semantic_check(&CAPTURE->log, arm, field, actual, expected);
}

static void grade_slots(unsigned visit)
{
    const struct arm *arm = &arms[visit];
    for (unsigned slot = 0; slot < SLOTS; ++slot) {
        const unsigned lane = slot % 4;
        uint32_t expected = start_slot(arm, slot);
        if (slot >= VSW_SLOT && slot < VSW_SLOT + 4) {
            if (arm->beam && arm->mask == FULL && lane != 3)
                continue;  /* Retain the live payload and auxiliary byte as observations. */
            if (!arm->beam && (arm->mask & 8)) {
                if (arm->mask == DATA013 && lane == 2)
                    continue;  /* No assertion about a pre-existing auxiliary latch. */
                expected = lane == 3 ? 0 : payload[lane];
            }
        }
        if (arm->beam && (slot >= SLOTS / 2 || arm->overwrite)) {
            /* The #2708 maps put word 0 in the upper bank at H start 127,
             * and words 32 and 64 in the lower and upper banks at 128. */
            const unsigned row = slot < SLOTS / 2 ? 32 : (arm->overwrite ? 64 : 0);
            const unsigned word = row + (slot % (SLOTS / 2)) / 4 * 2;
            expected = lane < 2 ? source(SOURCE_PAD + word + lane) : lane == 2 ? 0xff : 0;
        }
        check(visit, slot, CAPTURE->arm[visit].slots[slot], expected);
    }
}

static void run_arm(unsigned visit)
{
    const struct arm *arm = &arms[visit];
    struct arm_capture *out = &CAPTURE->arm[visit];
    out->beam = arm->beam;
    out->mask = arm->mask;
    out->h_start = 127 + arm->overwrite;

    vi[REG_CTRL] = DIAGNOSTIC;
    for (unsigned slot = 0; slot < SLOTS; ++slot)
        write_slot(slot, arm->overwrite && slot == VSW_SLOT + 3 ? payload[3] : start_slot(arm, slot));
    /* Reset stale staging latches with a complete, independent group
     * after every initial seed, including the overwrite control. */
    for (unsigned lane = 0; lane < 4; ++lane)
        write_slot(SACRIFICE + lane, sacrificial[lane]);
    read_slots(out->slots);
    for (unsigned slot = 0; slot < SLOTS; ++slot)
        check(visit, 0x100 + slot, out->slots[slot], start_slot(arm, slot));

    volatile uint32_t *frame = UncachedAddr(ACCU_SCRATCH(vsw_frame));
    for (unsigned i = 0; i < SOURCE_WORDS; ++i)
        frame[i] = source(i);
    if (arm->beam) {
        const uint32_t program[] = {
            0, PhysicalAddr(ACCU_SCRATCH(vsw_frame)) + SOURCE_PAD * 4, 160, 1023, 0,
            0x03e52239, 525, 3093, 0x0c150c15, 0, 0,
            0x000e0204, 256, 0,
        };
        vi[REG_CTRL] = 0;
        for (unsigned i = 1; i < REG_TEST_ADDR; ++i)
            if (i != REG_CURRENT && i != REG_H_VIDEO && i != REG_V_VIDEO) vi[i] = program[i];
        const unsigned horizontal = (out->h_start << 16) | (out->h_start + 608);
        out->started = accu_vi_start_scanout(REPLICATE, horizontal, V_WINDOW);
    } else {
        out->started = 1;
    }

    typedef unsigned (*transaction)(struct beam_witness *, unsigned, unsigned, const uint32_t *);
    if (out->started)
        out->finished = ((transaction)ACCU_SCRATCH(vsw_code))(&out->witness, arm->beam, arm->mask, payload);
    if (!out->finished)
        accu_vi_stop_scanout();

    /* Leave the tag alone from the final live fence through stop. The
     * diagnostic view is sampled only after this separate transition. */
    vi[REG_CTRL] = DIAGNOSTIC;
    out->diagnostic_ctrl = vi[REG_CTRL];
    out->diagnostic_count = TICKS_READ();
    read_slots(out->slots);

    check(visit, 0x200, out->started, 1);
    check(visit, 0x201, out->finished, 1);
    check(visit, 0x202, out->diagnostic_ctrl, DIAGNOSTIC);
    check(visit, 0x203, out->witness.live_ctrl, arm->beam ? REPLICATE : DIAGNOSTIC);
    if (arm->beam) {
        const struct beam_witness *w = &out->witness;
        check(visit, 0x204, w->before_beam & 1022, arm->beam);
        check(visit, 0x205, w->after_beam & 1022, arm->beam);
        check(visit, 0x206, w->stop_ctrl, 0);
        check(visit, 0x207, w->stop_beam - VSW_STOP_BEAM < 8, 1);
        /* At the supported clock ratio the active H window spans
         * approximately 122..708 Count ticks from the line edge.
         * Use both ends of the measured edge bracket for admission. */
        check(visit, 0x208, w->offer - w->edge_hi >= VSW_DELAY && w->fence - w->edge_lo < 680, 1);
        check(visit, 0x209, w->stopped - w->edge_lo < STOP_LIMIT, 1);
    }
    for (unsigned i = 0; i < SOURCE_WORDS; ++i)
        check(visit, 0x400 + i, frame[i], source(i));
    if (out->started && out->finished)
        grade_slots(visit);
    ++CAPTURE->visits;
}

static void staged_writes(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    memset(CAPTURE, 0, sizeof *CAPTURE);
    CAPTURE->magic = 0x56535731; /* VSW1 */
    CAPTURE->version = 1;
    CAPTURE->id = TEST_ID;
    semantic_reset(&CAPTURE->log, TEST_ID);
    accu_probe_capture(TEST_ID, CAPTURE, sizeof *CAPTURE);

    for (unsigned i = 0; i < REG_STAGED_DATA; ++i)
        CAPTURE->saved[i] = vi[i];
    CAPTURE->owned = REGISTERS;
    accu_on_cleanup(restore);
    accu_vi_stop_scanout();
    vi[REG_CTRL] = DIAGNOSTIC;
    read_slots(CAPTURE->original);
    CAPTURE->owned = BUFFER;
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(vsw_frame), ACCU_vsw_frame_BYTES);
    accu_install_code(ACCU_SCRATCH(vsw_code), vi_staged_write_image, VSW_IMAGE_BYTES);
    for (unsigned visit = 0; visit < sizeof arms / sizeof *arms; ++visit)
        run_arm(visit);

    restore();
    for (unsigned i = 0; i < REG_STAGED_DATA; ++i)
        if (i != REG_CURRENT) check(CAPTURE->visits, i, CAPTURE->restored[i], CAPTURE->saved[i]);
    for (unsigned i = 0; i < SLOTS; ++i)
        check(CAPTURE->visits, 0x100 + i, CAPTURE->restored_slots[i], CAPTURE->original[i]);
    semantic_finish(result, &CAPTURE->log);
    CAPTURE->complete = 1;
    accu_probe_capture(TEST_ID, CAPTURE, sizeof *CAPTURE);
}

ACCU_TEST_TABLE(accu_vi_staged_write_tests) = {
    {TEST_ID, "vi.staged-write.commit", staged_writes, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI},
    {0},
};
