#include "count_phase.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdram_fixtures.h"
#include "refresh.h"
#include "scratch_code.h"
#include "single_refill_layout.h"

#include <libdragon.h>

enum { ID = 1579, MAGIC = 0x53525531, PASSES = 8, HALVES = 2, STATES = 2 };
enum { LW_INDEPENDENT, LW_IMMEDIATE, LW_SPACED, LWC_INDEPENDENT, LWC_IMMEDIATE, LWC_SPACED,
       MOVE_BEFORE, MOVE_AFTER, MUL_BEFORE, MUL_AFTER, PATHS };
enum { CELLS = HALVES * STATES * PATHS, ROWS = PASSES * CELLS, WORDS = 12, TARGET_WORD = 4 };
enum { BAD_SETUP = 1, BAD_TAG = 2, BAD_VALUE = 4, BAD_CLOCK = 8, BAD_DEVICE = 16, BAD_ANCHOR = 32 };
enum { LOAD_SLOT = 1, BEFORE_SLOT = 0, AFTER_SLOT = 2 };

struct live {
    uint32_t stamp[6], ordered, ri[2], gpr[3], fpr[5], fcsr;
    uint32_t i_pre[SRU_I_LINES], i_post[SRU_I_LINES], d_pre, d_post, saved_tag[2];
    uint32_t edge[2], prime, anchored;
};
struct row {
    uint32_t pass, path, half, cold, flags, clocks, phase, backing;
    struct live live;
};
struct packet {
    uint32_t magic, version, stride, expected, complete, flags, elapsed;
    uint32_t code, body, demand, scratch, fcsr, vi_control, vi_h, vi_v, before, after;
    uint32_t phase_origin;
    struct row rows[ROWS];
};
#define LIVE (*(struct live *)ACCU_SCRATCH(cop1_zero_live))
#define PACKET (*(struct packet *)ACCU_SCRATCH(probe_packet))
ACCU_SCRATCH_BEFORE(cop1_zero_code, cop1_zero_live);
_Static_assert(SRU_CODE == ACCU_SCRATCH_BASE + ACCU_cop1_zero_code_OFFSET &&
               SRU_CODE_BYTES <= ACCU_cop1_zero_code_BYTES && (SRU_CODE & 31) == 0 &&
               SRU_LIVE == ACCU_SCRATCH_BASE + ACCU_cop1_zero_live_OFFSET &&
               SRU_LIVE_BYTES <= ACCU_cop1_zero_live_BYTES && (SRU_LIVE & 15) == 0 &&
               SRU_DEMAND >= ACCU_SCRATCH_BASE + ACCU_cop1_cache_window_OFFSET + 16 &&
               SRU_DEMAND + 32 <= ACCU_SCRATCH_BASE + ACCU_cop1_cache_window_OFFSET + ACCU_cop1_cache_window_BYTES &&
               (SRU_DEMAND & 15) == 0 && (SRU_LIVE & 0x1fff) != (SRU_DEMAND & 0x1fff) &&
               SRU_CLOSE_OFF + 9 * 4 <= SRU_FIRST_I_LINE + 32 * SRU_I_LINES &&
               sizeof(struct live) == SRU_LIVE_BYTES && offsetof(struct live, gpr) == SRU_GPR &&
               offsetof(struct live, i_pre) == SRU_IPRE && offsetof(struct live, saved_tag) == SRU_SAVED_TAG &&
               offsetof(struct live, edge) == SRU_EDGE && offsetof(struct live, anchored) == SRU_ANCHORED &&
               sizeof(struct row) == 176 && offsetof(struct packet, rows) == 72 &&
               sizeof PACKET <= ACCU_probe_packet_BYTES, "Single-refill scratch and packet layout");

extern const uint32_t sru_image[];
static volatile const uint32_t *const vi = (void *)0xa4400000u;
static uint32_t *const seed_line = (void *)(SRU_DEMAND - TARGET_WORD * sizeof(uint32_t));

static bool is_fp_load(unsigned path)
{
    return path >= LWC_INDEPENDENT && path <= LWC_SPACED;
}

static uint32_t seed(unsigned i)
{
    return i == TARGET_WORD ? SRU_WORD : 0xc21880d1u ^ (0x01030507u * i);
}

static void install_slots(unsigned path)
{
    uint32_t slots[SRU_SLOTS] = {0};
    slots[LOAD_SLOT] = is_fp_load(path) ? 0xc4840000u : 0x8c880000u; /* LWC1 f4 or LW t0,0(a0). */
    switch (path) {
    case LW_INDEPENDENT: slots[2] = 0x252a0007u; break; /* ADDIU t2,t1,7 */
    case LW_IMMEDIATE:   slots[2] = 0x250a0007u; break; /* ADDIU t2,t0,7 */
    case LW_SPACED:      slots[3] = 0x250a0007u; break;
    case LWC_INDEPENDENT: slots[2] = 0x440a6000u; break; /* MFC1 t2,f12 */
    case LWC_IMMEDIATE:   slots[2] = 0x440a2000u; break; /* MFC1 t2,f4 */
    case LWC_SPACED:      slots[3] = 0x440a2000u; break;
    case MOVE_BEFORE: slots[BEFORE_SLOT] = 0x46007186u; break; /* MOV.S f6,f14 */
    case MOVE_AFTER:  slots[AFTER_SLOT]  = 0x46007186u; break;
    case MUL_BEFORE:  slots[BEFORE_SLOT] = 0x460a4182u; break; /* MUL.S f6,f8,f10 */
    case MUL_AFTER:   slots[AFTER_SLOT]  = 0x460a4182u; break;
    }
    uint32_t *const body = (void *)(SRU_CODE + SRU_BODY_OFF);
    volatile uint32_t *const ram = UncachedAddr(body);
    for (unsigned i = 0; i < SRU_SLOTS; ++i)
        ram[i] = slots[i];
    __asm__ volatile("sync" ::: "memory");
    inst_cache_hit_invalidate(body, 32);
}

static bool tag_is(uint32_t raw, uintptr_t address, uint32_t state)
{
    return (raw & 0x0fffffc0u) == (((address & 0x1ffff000u) >> 4) | state);
}

static unsigned inspect(struct row *r, uint32_t phase_origin)
{
    const struct live *const s = &r->live;
    const bool fp = is_fp_load(r->path), arithmetic = r->path >= MOVE_BEFORE;
    const uint32_t consumed = arithmetic ? SRU_POISON : fp ? SRU_WORD : SRU_WORD + 7;
    unsigned flags = 0;
    for (unsigned i = 0; i < SRU_I_LINES; ++i) {
        const uintptr_t address = SRU_CODE + SRU_FIRST_I_LINE + i * 32;
        if (!tag_is(s->i_pre[i], address, 0x80) || !tag_is(s->i_post[i], address, 0x80))
            flags |= BAD_TAG;
    }
    if ((r->cold ? (s->d_pre & 0xc0) != 0 : !tag_is(s->d_pre, SRU_DEMAND, 0xc0)) ||
        !tag_is(s->d_post, SRU_DEMAND, 0xc0))
        flags |= BAD_TAG;
    if (s->gpr[0] != (fp ? SRU_POISON : SRU_WORD) || s->gpr[1] != SRU_WORD || s->gpr[2] != consumed ||
        s->fpr[0] != (fp ? SRU_WORD : SRU_POISON) || s->fpr[1] != (arithmetic ? SRU_PRODUCT : SRU_POISON) ||
        s->fpr[2] != SRU_LEFT || s->fpr[3] != SRU_RIGHT || s->fpr[4] != SRU_WORD || s->fcsr || s->prime != SRU_WORD)
        flags |= BAD_VALUE;
    const volatile uint32_t *const backing = UncachedAddr(seed_line);
    r->backing = backing[TARGET_WORD];
    for (unsigned i = 0; i < WORDS; ++i)
        if (backing[i] != seed(i))
            flags |= BAD_VALUE;
    if (!accu_count_phase_cycles(s->stamp, &r->clocks) ||
        s->stamp[1] - s->stamp[0] != 1 + r->half || s->ordered - s->stamp[5] > 32)
        flags |= BAD_CLOCK;
    if (!(s->ri[0] & 0x20000u) || ((s->ri[0] ^ s->ri[1]) & ~0x10000u))
        flags |= BAD_DEVICE;
    if (!s->anchored || s->stamp[2] - s->edge[1] < SRU_EDGE_AGE)
        flags |= BAD_ANCHOR;
    r->phase = accu_count_phase_unwrap(2 * (s->stamp[2] % 3) + r->half,
                                      s->stamp[2], phase_origin) % 3;
    return flags;
}

static void measure(struct row *r, unsigned pass, unsigned cell, uint32_t phase_origin)
{
    r->pass = pass;
    r->path = cell / (STATES * HALVES);
    r->half = cell % HALVES;
    r->cold = cell / HALVES % STATES;
    r->clocks = 0;
    if (cell % (STATES * HALVES) == (pass & 1 ? STATES * HALVES - 1 : 0))
        install_slots(r->path);
    ((void (*)(const uint32_t *, struct live *, unsigned, unsigned))SRU_CODE)
        ((void *)SRU_DEMAND, &LIVE, r->cold, r->half);
    r->live = LIVE;
    r->flags = inspect(r, phase_origin);
}

static const struct row *cell_at(unsigned pass, unsigned path, unsigned cold, unsigned half)
{
    const unsigned index = (path * STATES + cold) * HALVES + half;
    return &PACKET.rows[pass * CELLS + (pass & 1 ? CELLS - 1 - index : index)];
}

static const struct row *matching_control(const struct row *sample, unsigned control)
{
    /* Prefer the reciprocal visit. Other repeats can supply a control
     * with the same Count half and overlapping RI age. When multiply
     * precedes LW, its four extra warm clocks shift LW's issue phase. */
    const unsigned issue_delay = sample->path == MUL_BEFORE ? 4 : 0;
    const unsigned demand_phase = (sample->phase + issue_delay) % 3;
    for (unsigned i = 0; i < PASSES; ++i) {
        const struct row *const ref = cell_at((sample->pass + i) % PASSES, control, 1, sample->half);
        if (ref->flags || ref->phase != demand_phase)
            continue;
        const struct live *const a = &sample->live, *const b = &ref->live;
        if (a->stamp[2] - a->edge[1] + issue_delay / 2 <= b->stamp[2] - b->edge[0] &&
            b->stamp[2] - b->edge[1] <= a->stamp[2] - a->edge[0] + issue_delay / 2)
            return ref;
    }
    return NULL;
}

static void score(struct accu_result *result)
{
    static const unsigned controls[PATHS] = {
        LW_INDEPENDENT, LW_INDEPENDENT, LW_INDEPENDENT,
        LWC_INDEPENDENT, LWC_INDEPENDENT, LWC_INDEPENDENT,
        MOVE_BEFORE, MOVE_AFTER, MOVE_BEFORE, MOVE_AFTER,
    };
    for (unsigned path = 0; path < PATHS; ++path) {
        for (unsigned half = 0; half < HALVES; ++half) {
            bool matched = false;
            for (unsigned pass = 0; pass < PASSES; ++pass) {
                const struct row *const hot = cell_at(pass, path, 0, half);
                const struct row *const cold = cell_at(pass, path, 1, half);
                /* U10504EJ7V0UM00 §4.6.5 and Figure 4-17 predict one extra
                 * clock for an immediate use after DC service, on either a hit
                 * or a miss. Table 7-14 gives five clocks for the MUL.S.
                 * The hardware cold brackets measure the overlap allowed by §4.6.4. */
                const bool use = path == LW_IMMEDIATE || path == LWC_IMMEDIATE;
                const int32_t hot_expected = 2 + SRU_SLOTS + use + (path >= MUL_BEFORE ? 4 : 0);
                accu_timing_check(result, hot->clocks, hot_expected, hot_expected);
                const int32_t cold_min = 41 + use + (path == MUL_BEFORE ? 4 : 0);
                accu_timing_check(result, cold->clocks, cold_min, cold_min + 1);
                if (path == controls[path])
                    continue;
                const struct row *const ref = matching_control(cold, controls[path]);
                if (!ref)
                    continue;
                matched = true;
                const int32_t delta = (int32_t)cold->clocks - (int32_t)ref->clocks;
                const int32_t min = path == MUL_BEFORE ? 4 : use;
                accu_timing_check(result, delta, min, min);
            }
            if (path != controls[path] && !matched)
                accu_exact(result, BAD_ANCHOR, 0);
        }
    }
}

static void restore(void)
{
    C0_WRITE_STATUS((C0_STATUS() | 0x24000000u) & ~1u);
    __asm__ volatile("ctc1 %0,$31\n\tnop\n\tnop\n\tnop" :: "r"(PACKET.fcsr) : "memory");
    accu_probe_restore_video();
}

static void capture(struct accu_result *result)
{
    (void)result;
    PACKET.elapsed = TICKS_READ() - PACKET.elapsed;
    accu_probe_capture(ID, &PACKET, offsetof(struct packet, rows) + PACKET.complete * sizeof(struct row));
}

static void test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    const uint32_t start = TICKS_READ();
    memset(&PACKET, 0, offsetof(struct packet, rows));
    PACKET.magic = MAGIC;
    PACKET.version = 3;
    PACKET.stride = sizeof(struct row);
    PACKET.expected = ROWS;
    PACKET.elapsed = start;
    PACKET.phase_origin = start;
    PACKET.code = SRU_CODE;
    PACKET.body = SRU_CODE + SRU_BODY_OFF;
    PACKET.demand = SRU_DEMAND;
    PACKET.scratch = SRU_LIVE;
    C0_WRITE_STATUS((C0_STATUS() | 0x24000000u) & ~1u);
    __asm__ volatile("cfc1 %0,$31\n\tnop\n\tnop" : "=r"(PACKET.fcsr));
    accu_probe_save_video();
    accu_on_cleanup(restore);
    accu_after_cleanup(capture);
    const bool quiet = accu_probe_quiet_ntsc_video();
    PACKET.vi_control = vi[0];
    PACKET.vi_h = vi[9];
    PACKET.vi_v = vi[10];
    PACKET.before = accu_refresh_devices_busy();
    if (!quiet || PACKET.vi_control || PACKET.vi_h || PACKET.vi_v != 0x03ff0000 || PACKET.before) {
        PACKET.flags = BAD_SETUP;
    } else {
        accu_install_code((void *)SRU_CODE, sru_image, SRU_CODE_BYTES);
        data_cache_hit_writeback_invalidate(seed_line, WORDS * sizeof *seed_line);
        volatile uint32_t *const backing = UncachedAddr(seed_line);
        for (unsigned i = 0; i < WORDS; ++i)
            backing[i] = seed(i);
        __asm__ volatile("sync" ::: "memory");
        for (unsigned pass = 0; pass < PASSES; ++pass) {
            for (unsigned i = 0; i < CELLS; ++i) {
                struct row *const r = &PACKET.rows[PACKET.complete++];
                measure(r, pass, pass & 1 ? CELLS - 1 - i : i, start);
                PACKET.flags |= r->flags;
            }
        }
        PACKET.after = accu_refresh_devices_busy();
        if (PACKET.after)
            PACKET.flags |= BAD_DEVICE;
    }
    accu_exact(result, PACKET.flags, 0);
    if (!PACKET.flags)
        score(result);
}

ACCU_TEST_TABLE(accu_single_refill_tests) = {
    {ID, "cpu.single-refill-use-overlap (CPU clocks)", test, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI},
    {0},
};
