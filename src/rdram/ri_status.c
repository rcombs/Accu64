#include "probe_capture.h"
#include "probe_devices.h"
#include "rdram_fixtures.h"
#include "refresh.h"
#include "ri_status_layout.h"
#include "scratch_code.h"

#include <rdk.h>
#include <stddef.h>

enum {
    READ_ID = 2407, ACTIVE_ID = 2408, MAGIC = 0x52494531, /* RIE1 */
    RI = 0xa4700000u, VI = 0xa4400000u, MI_VERSION_PORT = 0xa4300004u, PI_LAT = 0xa4600014u,
    MODE = 0, CONFIG, CURRENT, SELECT, REFRESH, LATENCY, ERROR, BANK_STATUS, REGISTERS,
    STOP_T = 4, STOP_R = 8, REFRESH_ENABLE = 0x20000, REFRESH_BANK = 0x10000,
    /* #1494 qualifies this installed word and its out-of-range sibling. */
    CANARY = 0x3e0804, ABSENT = CANARY + 0x800000,
    UNTOUCHED = UINT32_MAX,
    SHAM = 0, INSTALLED, MISSING, TARGETS,
    VISITS = 2, CLEARS = 2, SNAPSHOTS = 4, MODES = 4,
    ARMS = MODES * TARGETS * CLEARS, ROWS = VISITS * (ARMS + MODES),
    BAD_SETUP = 1, BAD_READ = 2, BAD_MODE = 4, BAD_DATA = 8, BAD_LATCH = 16, BAD_STAMP = 32,
    BAD_CURRENT = 64, BAD_BANK = 128, BAD_RANGE = 256,
};
enum {
#define BOOT_WORD(slot, name, operation, address) ENTRY_##name = slot,
#include "boot/boot_fields.inc"
#undef BOOT_WORD
};

struct snap {
    uint32_t lo, hi, first_prev, last_prev, words[REGISTERS];
};
struct snapshot {
    uint32_t predecessor, reverse, vi_before, vi_after;
    struct snap sample;
};
struct trial {
    uint32_t error_before, current_before, load_lo, value, load_hi;
    uint32_t error_after, current_after, error_repeat, current_repeat;
    uint32_t mode_original, mode_applied, error_mode, current_mode;
    uint32_t clear_lo, clear_hi, error_clear, current_clear, mode_restored;
};
struct row {
    uint32_t visit, target, address, mode_requested, clear_word;
    uint32_t beam_before, beam_after, refresh_before, refresh_after, failed;
    struct trial sample;
};
struct packet {
    uint32_t magic, version, id, snapshots, count, expected, stride, failed;
    uint32_t entry_stamp, entry_begin, entry_end, entry_metadata, entry_refresh;
    uint32_t mi_version, reset_type, tv_type, memory;
    uint32_t code, read_pc, load_pc, clear_pc;
    uint32_t vi_control, vi_h_start, vi_v_start, initial_mode;
    uint32_t restored_mode, restored_config, restored_select, restored_refresh;
    uint32_t restored_vi_control, restored_vi_h_start, restored_vi_v_start;
    uint32_t saved_canary[3], cleanup_armed, active_ready;
    struct snapshot snapshots_data[SNAPSHOTS];
    struct row rows[ROWS];
};

#define TRACE (*(struct packet *)ACCU_SCRATCH(probe_packet))
#define PC(sym) (RIS_CODE + 4 * ((sym) - accu_ris_image))

extern volatile uint32_t accu_boot_entry_words[];
extern const uint32_t accu_ris_image[], accu_ris_end[], accu_ris_snapshot[], accu_ris_access[];
extern const uint32_t accu_ris_load[], accu_ris_clear[];

_Static_assert(offsetof(struct snap, words) == RIS_SNAP_WORDS && sizeof(struct snap) == 48 &&
               offsetof(struct trial, load_lo) == RIS_LOAD_LO &&
               offsetof(struct trial, error_repeat) == RIS_ERROR_REPEAT &&
               offsetof(struct trial, mode_original) == RIS_MODE_ORIGINAL &&
               offsetof(struct trial, clear_lo) == RIS_CLEAR_LO &&
               offsetof(struct trial, mode_restored) == RIS_MODE_RESTORED && sizeof(struct trial) == 72 &&
               sizeof(struct row) == 112 && offsetof(struct packet, snapshots_data) == 148 &&
               offsetof(struct packet, rows) == 404 && sizeof(TRACE) + 64 <= ACCU_probe_packet_BYTES,
               "RI packet matches the fixed sampler layout");
_Static_assert(RIS_CODE == ACCU_SCRATCH_BASE + ACCU_cache_pressure_code_OFFSET &&
               RIS_CODE_BYTES <= ACCU_cache_pressure_code_BYTES && (RIS_CODE & 31) == 0 &&
               CANARY - 4 >= ACCU_EXPANSION_FIXTURE_BASE &&
               CANARY + 8 < ACCU_BASE_RAM_BYTES - 0x10000, "RI sampler and guarded RDRAM address");

static volatile uint32_t *const ri = (void *)RI;
static volatile const uint32_t *const vi = (void *)VI;
static volatile uint32_t *const backing = (void *)(0xa0000000u | CANARY);
static const uint32_t canary[] = {0x35cb821e, 0xac721b3d, 0xf5836107};

static void fence(void)
{
    __asm__ volatile("sync" ::: "memory");
}

static uint32_t snap_word(const struct snapshot *s, unsigned reg)
{
    return s->sample.words[s->reverse ? REGISTERS - 1 - reg : reg];
}

static bool current_matches(uint32_t word, uint32_t mode, uint32_t select, uint32_t error)
{
    /* The cold direct-SC64 crossover in docs/memory.md exercises
     * ERROR bit 0 and STOP_R separately with SELECT held at 0x14. */
    return (word & 0x1f) == (0x06 | (mode & STOP_R) | (select & 0x10) | (error & 1));
}

static void begin(unsigned id)
{
    const volatile uint32_t *const entry = UncachedAddr(accu_boot_entry_words);
    TRACE = (struct packet){
        .magic = MAGIC, .version = 1, .id = id, .stride = sizeof(struct row),
        .expected = id == ACTIVE_ID ? ROWS : 0,
        .entry_stamp = entry[ACCU_BOOT_ENTRY_WORDS],
        .entry_begin = entry[ENTRY_count_begin], .entry_end = entry[ENTRY_count_end],
        .entry_metadata = entry[ENTRY_flags_metadata], .entry_refresh = entry[ENTRY_ri_refresh],
        .mi_version = *(volatile const uint32_t *)MI_VERSION_PORT,
        .reset_type = sys_reset_type(), .tv_type = get_tv_type(), .memory = get_memory_size(),
        .code = RIS_CODE, .read_pc = PC(accu_ris_snapshot), .load_pc = PC(accu_ris_load), .clear_pc = PC(accu_ris_clear),
        .vi_control = vi[0], .vi_h_start = vi[9], .vi_v_start = vi[10],
    };

    if ((accu_ris_end - accu_ris_image) * 4 != RIS_CODE_BYTES) {
        TRACE.failed |= BAD_SETUP;
        return;
    }
    accu_install_code((void *)RIS_CODE, accu_ris_image, RIS_CODE_BYTES);
    const uint32_t status = C0_STATUS();
    C0_WRITE_STATUS(status & ~1u);
    static const uint32_t predecessors[] = {MI_VERSION_PORT, PI_LAT, PI_LAT, MI_VERSION_PORT};
    for (unsigned i = 0; i < SNAPSHOTS; ++i) {
        struct snapshot *const s = &TRACE.snapshots_data[i];
        s->predecessor = predecessors[i];
        s->reverse = i & 1;
        s->vi_before = vi[4];
        ((void (*)(struct snap *, unsigned, unsigned))PC(accu_ris_snapshot))(&s->sample, s->predecessor, s->reverse);
        s->vi_after = vi[4];
        ++TRACE.snapshots;
    }

    C0_WRITE_STATUS(status);

    const struct snapshot *const initial = &TRACE.snapshots_data[0];
    TRACE.initial_mode = snap_word(initial, MODE);
    const uint32_t pi_latency = TRACE.snapshots_data[1].sample.first_prev;
    if (pi_latency == TRACE.mi_version)
        TRACE.failed |= BAD_READ;
    for (unsigned i = 0; i < SNAPSHOTS; ++i) {
        const struct snapshot *const s = &TRACE.snapshots_data[i];
        const uint32_t previous = s->predecessor == MI_VERSION_PORT ? TRACE.mi_version : pi_latency;
        if (s->sample.first_prev != previous || s->sample.last_prev != previous ||
            snap_word(s, MODE) != TRACE.initial_mode ||
            snap_word(s, CONFIG) != snap_word(initial, CONFIG) ||
            snap_word(s, SELECT) != snap_word(initial, SELECT) ||
            snap_word(s, LATENCY) != snap_word(initial, LATENCY) ||
            snap_word(s, ERROR) != snap_word(initial, ERROR) ||
            ((snap_word(s, REFRESH) ^ snap_word(initial, REFRESH)) & ~REFRESH_BANK))
            TRACE.failed |= BAD_READ;

        if (s->sample.hi - s->sample.lo >= 512)
            TRACE.failed |= BAD_STAMP;
        if (TRACE.tv_type == TV_NTSC && TRACE.memory == 0x800000u &&
            TRACE.mi_version == 0x02020102u && snap_word(s, SELECT) == 0x14) {
            if (!current_matches(snap_word(s, CURRENT), snap_word(s, MODE), snap_word(s, SELECT), snap_word(s, ERROR)))
                TRACE.failed |= BAD_CURRENT;
            if ((snap_word(s, BANK_STATUS) & 0xff) != 0xff)
                TRACE.failed |= BAD_BANK;
        }
    }
}

static void export(struct accu_result *result)
{
    if (TRACE.failed && result->kind != ACCU_FAULT)
        accu_exact(result, TRACE.failed, 0);
    accu_probe_capture(TRACE.id, &TRACE, offsetof(struct packet, rows) + TRACE.count * sizeof(struct row));
}

/* Read the live status under the selected load. The value returned and the time
 * spent waiting for RI describe different effects of that load. */
static void read_status(struct accu_result *result)
{
    begin(READ_ID);
    accu_exact(result, TRACE.failed, 0);
    export(result);
}

static void restore(void)
{
    if (ri[MODE] != TRACE.initial_mode) {
        ri[MODE] = TRACE.initial_mode;
        fence();
    }
    TRACE.restored_mode = ri[MODE];
    TRACE.restored_config = ri[CONFIG];
    TRACE.restored_select = ri[SELECT];
    TRACE.restored_refresh = ri[REFRESH];

    if (TRACE.cleanup_armed)
        for (unsigned i = 0; i < 3; ++i)
            backing[(int)i - 1] = TRACE.saved_canary[i];
    accu_probe_restore_video();
    TRACE.restored_vi_control = vi[0];
    TRACE.restored_vi_h_start = vi[9];
    TRACE.restored_vi_v_start = vi[10];

    const struct snapshot *const initial = &TRACE.snapshots_data[0];
    if (TRACE.restored_mode != TRACE.initial_mode ||
        TRACE.restored_config != snap_word(initial, CONFIG) ||
        TRACE.restored_select != snap_word(initial, SELECT) ||
        ((TRACE.restored_refresh ^ snap_word(initial, REFRESH)) & ~REFRESH_BANK) ||
        TRACE.restored_vi_control != TRACE.vi_control ||
        TRACE.restored_vi_h_start != TRACE.vi_h_start || TRACE.restored_vi_v_start != TRACE.vi_v_start)
        TRACE.failed |= BAD_SETUP;
}

static void measure(unsigned visit, unsigned target, unsigned clock_clear, uint32_t clear_word)
{
    static const uint32_t addresses[] = {MI_VERSION_PORT, 0xa0000000u | CANARY, 0xa0000000u | ABSENT};
    struct row *const r = &TRACE.rows[TRACE.count];
    *r = (struct row){
        .visit = visit, .target = target, .address = addresses[target],
        .mode_requested = TRACE.initial_mode & ~clock_clear, .clear_word = clear_word,
        .beam_before = vi[4], .refresh_before = ri[REFRESH],
    };
    ((void (*)(struct trial *, unsigned, unsigned, uint32_t))PC(accu_ris_access))(
        &r->sample, r->address, r->mode_requested, r->clear_word);
    r->beam_after = vi[4];
    r->refresh_after = ri[REFRESH];

    const struct trial *const s = &r->sample;
    if (s->mode_original != TRACE.initial_mode || s->mode_applied != r->mode_requested ||
        s->mode_restored != TRACE.initial_mode)
        r->failed |= BAD_MODE;
    if ((target == SHAM && s->value != TRACE.mi_version) || (target == INSTALLED && s->value != canary[1]))
        r->failed |= BAD_DATA;
    if (s->error_repeat != s->error_after ||
        s->error_mode != s->error_after || (target != MISSING && s->error_before != s->error_after))
        r->failed |= BAD_LATCH;

    if ((clear_word != UNTOUCHED && (s->error_before || s->error_clear)) ||
        (clear_word == UNTOUCHED && s->error_clear != s->error_before))
        r->failed |= BAD_LATCH;
    if (target == MISSING && (s->value != 0 || (s->error_after & 7) != 5))
        r->failed |= BAD_RANGE;
    const uint32_t select = snap_word(&TRACE.snapshots_data[0], SELECT);
    if (select == 0x14 &&
        (!current_matches(s->current_before, s->mode_original, select, s->error_before) ||
         !current_matches(s->current_after, s->mode_original, select, s->error_after) ||
         !current_matches(s->current_repeat, s->mode_original, select, s->error_repeat) ||
         !current_matches(s->current_mode, s->mode_applied, select, s->error_mode) ||
         !current_matches(s->current_clear, s->mode_applied, select, s->error_clear)))
        r->failed |= BAD_CURRENT;

    if (!(r->refresh_before & REFRESH_ENABLE) || ((r->refresh_before ^ r->refresh_after) & ~REFRESH_BANK))
        r->failed |= BAD_SETUP;
    if (s->load_hi - s->load_lo >= 4096 || s->clear_hi - s->clear_lo >= 512)
        r->failed |= BAD_STAMP;
    for (unsigned i = 0; i < 3; ++i)
        if (backing[(int)i - 1] != canary[i])
            r->failed |= BAD_DATA;
    TRACE.failed |= r->failed;
    ++TRACE.count;
}

static void score_timing(struct accu_result *result)
{
    for (unsigned i = 0; i < TRACE.count; ++i) {
        const struct row *const r = &TRACE.rows[i];
        const struct trial *const s = &r->sample;
        /* Both cold scouts had a 25-Count installed read in a
         * bank-transition visit. Permit that service class only there. */
        const bool bank_changed = (r->refresh_before ^ r->refresh_after) & REFRESH_BANK;
        const unsigned lo = r->target == SHAM ? 6 : 16;
        const unsigned hi = r->target == SHAM ? 9 : r->target == INSTALLED && bank_changed ? 27 : 20;
        accu_timing_check(result, s->load_hi - s->load_lo, lo, hi);
        if (r->clear_word != UNTOUCHED)
            accu_timing_check(result, s->clear_hi - s->clear_lo, 2, 4);
    }
}

static void run_active(struct accu_result *result)
{
    begin(ACTIVE_ID);
    accu_after_cleanup(export);
    if (TRACE.failed & BAD_SETUP) {
        accu_exact(result, TRACE.failed, 0);
        return;
    }
    if (TRACE.tv_type != TV_NTSC || TRACE.memory != 0x800000u) {
        accu_skip(result, TRACE.tv_type != TV_NTSC ? ACCU_SKIP_TV_REGION : ACCU_SKIP_EXPANSION);
        return;
    }

    if ((TRACE.initial_mode & 3) != 2 || TRACE.mi_version != 0x02020102u ||
        !(ri[REFRESH] & REFRESH_ENABLE) || accu_refresh_devices_busy()) {
        TRACE.failed |= BAD_SETUP;
        return;
    }
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    accu_probe_save_video();
    accu_on_cleanup(restore);
    if (!accu_probe_quiet_ntsc_video() || accu_refresh_devices_busy() || vi[0] || vi[9]) {
        TRACE.failed |= BAD_SETUP;
        return;
    }

    data_cache_hit_writeback_invalidate((void *)(0x80000000u | (CANARY - 4)), 12);
    for (unsigned i = 0; i < 3; ++i)
        TRACE.saved_canary[i] = backing[(int)i - 1];
    TRACE.cleanup_armed = 1;
    for (unsigned i = 0; i < 3; ++i)
        backing[(int)i - 1] = canary[i];
    fence();
    TRACE.active_ready = 1;
    static const uint32_t stop_bits[] = {0, STOP_T, STOP_R, STOP_T | STOP_R};

    for (unsigned v = 0; v < VISITS; ++v)
        for (unsigned i = 0; i < MODES && !(TRACE.failed & (BAD_SETUP | BAD_MODE)); ++i)
            measure(v, SHAM, stop_bits[v ? MODES - 1 - i : i], UNTOUCHED);
    for (unsigned v = 0; v < VISITS; ++v) {
        for (unsigned i = 0; i < ARMS && !(TRACE.failed & (BAD_SETUP | BAD_MODE)); ++i) {
            const unsigned n = v ? ARMS - 1 - i : i;
            measure(v, n / CLEARS % TARGETS, stop_bits[n / (CLEARS * TARGETS)], n % CLEARS);
        }
    }

    if (TRACE.count != TRACE.expected)
        TRACE.failed |= BAD_SETUP;
    accu_exact(result, TRACE.failed, 0);
    if (!TRACE.failed)
        score_timing(result);
}

ACCU_TEST_TABLE(accu_ri_status_tests) = {
    {READ_ID, "ri.status-readback", read_status},
    {ACTIVE_ID, "ri.error-latch", run_active, .on_demand = 1, .expansion = 1,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI},
    {0},
};
