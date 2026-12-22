#include "fault.h"
#include "rdp/rdp_test.h"
#include "test_policy.h"

enum {
    SRG_ID = 2526, SRG_MAGIC = 0x53524731, /* SRG1 */
    SRG_PHASES = 6, SRG_PLACES = 2, SRG_PASSES = 2,
    SRG_ROWS = SRG_PHASES * SRG_PLACES * SRG_PASSES * STATES,
    SRG_FORWARD = 1, SRG_REVERSE = 2,
    SRG_DISPLACED = SRU_DEMAND + 0x800,
    SRG_GUARD = 0x2d31b517,
};

struct guarded_row {
    uint32_t place;
    struct row run;
};
struct guarded_packet {
    uint32_t magic, version, stride, expected, complete, flags, elapsed, profile;
    uint32_t code, body, demand, prime[SRG_PLACES], scratch, fcsr;
    uint32_t vi_control, vi_h, vi_v, origin, reference_after, before, after;
    struct guarded_row rows[SRG_ROWS];
};
#define GUARDED (*(struct guarded_packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof(struct guarded_row) == 180 && offsetof(struct guarded_packet, rows) == 88 &&
               sizeof GUARDED <= ACCU_probe_packet_BYTES, "Guarded SRU1 packet layout");
_Static_assert(SRG_DISPLACED + 8 <= ACCU_SCRATCH_BASE + ACCU_cop1_cache_window_OFFSET +
               ACCU_cop1_cache_window_BYTES, "Displaced prime inside the SRU1 workspace");

extern const uint32_t srg_image[];

static void guarded_restore(void)
{
    C0_WRITE_STATUS((C0_STATUS() | 0x24000000u) & ~1u);
    __asm__ volatile("ctc1 %0,$31\n\tnop\n\tnop\n\tnop" :: "r"(GUARDED.fcsr) : "memory");
    accu_probe_restore_video();
}

static void guarded_capture(struct accu_result *result)
{
    (void)result;
    GUARDED.elapsed = TICKS_READ() - GUARDED.elapsed;
    accu_probe_capture(SRG_ID, &GUARDED, offsetof(struct guarded_packet, rows) +
                       GUARDED.complete * sizeof(struct guarded_row));
}

/* Inspect the state left by the probe before interpreting its return time. A
 * guard failure means the measured path no longer represents the intended single
 * refill. */
static unsigned guarded_inspect(struct row *r, unsigned requested)
{
    const struct live *const s = &r->live;
    unsigned flags = 0;
    for (unsigned i = 0; i < SRU_I_LINES; ++i) {
        const uintptr_t address = SRU_CODE + SRU_FIRST_I_LINE + i * 32;
        if (!tag_is(s->i_pre[i], address, 0x80) || !tag_is(s->i_post[i], address, 0x80))
            flags |= BAD_TAG;
    }

    if ((r->cold ? (s->d_pre & 0xc0) != 0 : !tag_is(s->d_pre, SRU_DEMAND, 0xc0)) ||
        !tag_is(s->d_post, SRU_DEMAND, 0xc0))
        flags |= BAD_TAG;
    if (s->gpr[0] != SRU_WORD || s->gpr[1] != SRU_WORD || s->gpr[2] != SRU_WORD + 7 ||
        s->fpr[0] != SRU_POISON || s->fpr[1] != SRU_POISON || s->fpr[2] != SRU_LEFT ||
        s->fpr[3] != SRU_RIGHT || s->fpr[4] != SRU_WORD || s->fcsr || s->prime != SRU_WORD)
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
    const uint32_t age = s->stamp[2] - s->edge[1];
    r->phase = 2u * ((s->stamp[2] - GUARDED.origin) % 3u) + r->half;

    if (!s->anchored || r->phase != requested || age < SRU_EDGE_AGE || age > SRU_EDGE_AGE + 96 ||
        s->edge[1] - s->edge[0] > 96 || !(s->ri[1] & 0x10000u))
        flags |= BAD_ANCHOR;
    return flags;
}

static void guarded_measure(unsigned order, unsigned place, unsigned phase, unsigned cold)
{
    struct guarded_row *const entry = &GUARDED.rows[GUARDED.complete++];
    struct row *const r = &entry->run;
    entry->place = place;
    *r = (struct row){.pass = order, .path = LW_INDEPENDENT, .half = phase & 1u, .cold = cold};
    LIVE.edge[0] = GUARDED.origin;
    LIVE.prime = GUARDED.prime[place];
    ((void (*)(const uint32_t *, struct live *, unsigned, unsigned))SRU_CODE)
        ((void *)SRU_DEMAND, &LIVE, cold, phase);
    r->live = LIVE;
    r->flags = guarded_inspect(r, phase);
    GUARDED.flags |= r->flags;
}

static void guarded_score(struct accu_result *result)
{
    /* Columns are residues of the opening relative to the guarded
       DPC_STATUS origin. Both Count halves enter each residue. */
    static const uint8_t cold_clocks[SRG_PLACES][3] = {{41, 42, 41}, {49, 49, 48}};
    for (unsigned i = 0; i < GUARDED.complete; ++i) {
        const struct guarded_row *const entry = &GUARDED.rows[i];
        const struct row *const r = &entry->run;
        const unsigned clocks = r->cold ? cold_clocks[entry->place][r->phase % 3u] : 8;
        accu_timing_check(result, r->clocks, clocks, clocks);
    }
}

static void guarded_refill(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    memset(&GUARDED, 0, offsetof(struct guarded_packet, rows));
    GUARDED.magic = SRG_MAGIC;
    GUARDED.version = 1;
    GUARDED.stride = sizeof(struct guarded_row);
    GUARDED.profile = accu_test_argument();

    const unsigned places = GUARDED.profile ? SRG_PLACES : 1;
    const unsigned passes = GUARDED.profile ? SRG_PASSES : 1;
    GUARDED.expected = SRG_PHASES * places * passes * STATES;
    GUARDED.elapsed = TICKS_READ();
    GUARDED.code = SRU_CODE;
    GUARDED.body = SRU_CODE + SRU_BODY_OFF;
    GUARDED.demand = SRU_DEMAND;
    GUARDED.prime[0] = (uintptr_t)UncachedAddr((void *)SRU_DEMAND);
    GUARDED.prime[1] = (uintptr_t)UncachedAddr((void *)SRG_DISPLACED);
    GUARDED.scratch = SRU_LIVE;
    accu_after_cleanup(guarded_capture);

    if (!accu_guard_rcp_origin(&GUARDED.origin)) {
        GUARDED.flags = BAD_ANCHOR;
        accu_exact(result, GUARDED.flags, 0);
        return;
    }
    C0_WRITE_STATUS((C0_STATUS() | 0x24000000u) & ~1u);
    __asm__ volatile("cfc1 %0,$31\n\tnop\n\tnop" : "=r"(GUARDED.fcsr));
    accu_probe_save_video();
    accu_on_cleanup(guarded_restore);

    const bool quiet = accu_probe_quiet_ntsc_video();
    GUARDED.vi_control = vi[0];
    GUARDED.vi_h = vi[9];
    GUARDED.vi_v = vi[10];
    GUARDED.before = accu_refresh_devices_busy();
    if (!quiet || GUARDED.vi_control || GUARDED.vi_h || GUARDED.vi_v != 0x03ff0000 ||
        GUARDED.before) {
        GUARDED.flags = BAD_SETUP;
    } else {
        accu_install_code((void *)SRU_CODE, srg_image, SRU_CODE_BYTES);
        install_slots(LW_INDEPENDENT);

        data_cache_hit_writeback_invalidate(seed_line, WORDS * sizeof *seed_line);
        volatile uint32_t *const backing = UncachedAddr(seed_line);
        for (unsigned i = 0; i < WORDS; ++i)
            backing[i] = seed(i);
        volatile uint32_t *const displaced = (void *)(uintptr_t)GUARDED.prime[1];
        data_cache_hit_writeback_invalidate((void *)(SRG_DISPLACED - 16), 32);
        displaced[-1] = SRG_GUARD;
        displaced[0] = SRU_WORD;
        displaced[1] = ~(uint32_t)SRG_GUARD;
        __asm__ volatile("sync" ::: "memory");

        for (unsigned pass = 0; pass < passes; ++pass) {
            const bool reverse = pass ^ (GUARDED.profile == SRG_REVERSE);
            const unsigned count = places * SRG_PHASES * STATES;
            for (unsigned i = 0; i < count; ++i) {
                const unsigned n = reverse ? count - 1 - i : i;
                guarded_measure(reverse, n / (SRG_PHASES * STATES),
                                n / STATES % SRG_PHASES, n % STATES);
            }
        }
        GUARDED.after = accu_refresh_devices_busy();

        if (GUARDED.after)
            GUARDED.flags |= BAD_DEVICE;
        if (displaced[-1] != SRG_GUARD || displaced[0] != SRU_WORD ||
            displaced[1] != ~(uint32_t)SRG_GUARD)
            GUARDED.flags |= BAD_VALUE;
        if (!accu_rdp_entry_phase(&GUARDED.reference_after) ||
            (GUARDED.reference_after - GUARDED.origin) % 3u)
            GUARDED.flags |= BAD_ANCHOR;
    }

    accu_exact(result, GUARDED.flags, 0);
    if (!GUARDED.flags)
        guarded_score(result);
}

static const struct accu_parameter_range guarded_ranges[] = {
    {SRG_FORWARD, SRG_FORWARD, 1, "Guarded LW phase and displaced row"},
    {SRG_REVERSE, SRG_REVERSE, 1, "Guarded LW phase, reverse first"},
};
static const struct accu_parameters guarded_parameters = {
    .ranges = guarded_ranges, .range_count = sizeof guarded_ranges / sizeof *guarded_ranges,
};
const struct accu_test_meta accu_meta_2526 = {.parameters = &guarded_parameters};
