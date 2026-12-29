#include "absent_load_pause_layout.h"
#include "fault.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdram_fixtures.h"
#include "refresh.h"
#include "refresh_hw.h"
#include "scope_mailbox.h"
#include "scratch_code.h"
#include "test_policy.h"

enum {
    ID = 4011, MAGIC = 0x414c5031, /* ALP1 */
    FORWARD = 1, REVERSE = 2,
    PHASES = 6, LOADS = 3, VARIANTS = 4, ROWS = 2 * VARIANTS * LOADS * PHASES,
    INSTALLED = 0xa03e0804u, RI_REFRESH = 0xa4700010u, MI = 0xa4300000u,
    ENABLE = 0x20000, BANK = 0x10000, GUARD = 0x11747a39,
    LAUNCH_AGE = 1450, MAX_AGE = 1870, MAX_GATE_SKEW = 40,
    CHECKSUM = ((0x749 + 23) ^ 0x31a2) + 7,
    BAD_SETUP = 1, BAD_DATA = 2, BAD_PHASE = 4, BAD_WINDOW = 8, BAD_DEVICE = 16,
};

enum { ALU_ADJACENT, ALU_FOURTH, BRANCH_DEPENDENT, BRANCH_INDEPENDENT };

struct sample {
    uint32_t open[3], close[3], word[2], checksum, gate;
};
struct row {
    uint32_t phase, variant, loads, paused, flags;
    uint32_t bank_lo, bank_hi, entered, ready, resume_lo, resume_hi;
    uint32_t ri_before, ri_at_open, ri_after, mi_before[2], mi_after[2];
    struct sample sample;
    uint32_t canary[3];
};
struct packet {
    uint32_t magic, version, parameter, stride, complete, flags, origin, runner;
    uint32_t code, address, installed, age, ri_initial, ri_final, saved[3], restored[3];
    struct row rows[ROWS];
};

static const uint32_t canary[] = {0x35cb821e, 0xac721b3d, 0xf5836107};
static volatile uint32_t *const installed = (void *)INSTALLED;
static volatile uint32_t *const code = (void *)ALP_CODE;
static bool restore_canary;
extern const uint32_t alp_runner[], alp_alu_adjacent[], alp_alu_fourth[], alp_body_end[];
/* Unsized assembly labels keep overlay words out of GP-relative small data. */
extern const uint32_t alp_branch_dependent[], alp_branch_independent[], alp_sham[];

#define PACKET (*(struct packet *)ACCU_SCRATCH(probe_packet))
#define RUNNER ACCU_SCRATCH(semantic_code)
ACCU_SCRATCH_CHECK(semantic_code, 0x400, 32);
_Static_assert(ALP_RUNNER_BYTES <= ACCU_semantic_code_BYTES, "ALP1 runner fits the shared scratch image");
_Static_assert(offsetof(struct sample, open) == ALP_OPEN &&
               offsetof(struct sample, close) == ALP_CLOSE &&
               offsetof(struct sample, word) == ALP_WORDS &&
               offsetof(struct sample, checksum) == ALP_CHECKSUM &&
               offsetof(struct sample, gate) == ALP_GATE &&
               sizeof(struct row) == 124 && offsetof(struct packet, rows) == 80 &&
               sizeof(struct packet) <= ACCU_probe_packet_BYTES, "ALP1 assembly and packet layout");
_Static_assert(ALP_ABSENT == INSTALLED + 0x800000 &&
               (INSTALLED & 0x1fffffff) - 4 >= ACCU_EXPANSION_FIXTURE_BASE &&
               (INSTALLED & 0x1fffffff) + 8 < ACCU_BASE_RAM_BYTES - 0x10000,
               "Absent probe and installed mirror canaries");

static void restore(void)
{
    if (restore_canary) {
        for (int i = 0; i < 3; ++i)
            installed[i - 1] = PACKET.saved[i];
        __asm__ volatile("sync" ::: "memory");
        restore_canary = false;
    }
    accu_probe_restore_sp_video();
}

static unsigned install(unsigned variant, unsigned loads)
{
    static const uint32_t *const bodies[] = {
        alp_alu_adjacent, alp_alu_fourth, alp_branch_dependent, alp_branch_independent,
    };
    const unsigned words = alp_body_end - alp_alu_adjacent;
    code[-1] = GUARD;
    code[words] = GUARD;
    for (unsigned i = 0; i < words; ++i)
        code[i] = bodies[variant][i];
    if (!loads)
        code[1] = alp_sham[0];
    if (loads < 2)
        code[8] = alp_sham[1];
    __asm__ volatile("sync" ::: "memory");
    return words;
}

static void snapshot_mi(uint32_t state[2])
{
    state[0] = refresh_read(MI);
    state[1] = refresh_read(MI + 8);
}

static bool valid_taps(const uint32_t t[3])
{
    return t[1] - t[0] - 1 < 2 && t[2] - t[0] == 3;
}

static int clocks(const struct sample *s)
{
    return 2 * (int)(s->close[0] - s->open[0]) +
           (int)(s->close[1] - s->close[0]) - (int)(s->open[1] - s->open[0]);
}

static void measure(struct accu_result *result, struct row *r)
{
    const unsigned words = install(r->variant, r->loads);
    r->ri_before = refresh_read(RI_REFRESH);
    snapshot_mi(r->mi_before);
    r->entered = TICKS_READ();
    struct accu_refresh_edge edge;
    if (!accu_refresh_rising_window(result, !r->paused, &edge)) {
        r->flags = BAD_WINDOW;
        return;
    }
    r->ready = TICKS_READ();
    r->ri_at_open = refresh_read(RI_REFRESH);
    /* FAST_TOTAL 1023 has a BANK change about every 970 Count.
       The shared guard opens on the first quiet portion. Let the
       launcher warm and measure well inside the next enabled interval. */
    r->sample.gate = edge.upper + LAUNCH_AGE;
    r->bank_lo = edge.lower;
    r->bank_hi = edge.upper;
    ((void (*)(struct sample *, uint32_t, void *, unsigned))RUNNER)(
        &r->sample, PACKET.origin, RUNNER, r->phase);
    r->resume_lo = TICKS_READ();
    const bool resumed = accu_refresh_resume(result);
    r->resume_hi = TICKS_READ();
    r->ri_after = refresh_read(RI_REFRESH);
    snapshot_mi(r->mi_after);

    const struct sample *const s = &r->sample;
    if (!valid_taps(s->open) || !valid_taps(s->close) ||
        (2 * ((s->open[0] - PACKET.origin) % 3) + s->open[1] - s->open[0] - 1) != r->phase)
        r->flags |= BAD_PHASE;
    const uint32_t expected = r->paused ? r->ri_before & ~ENABLE : r->ri_before;
    if (!resumed || !(r->ri_before & ENABLE) ||
        ((expected ^ r->ri_at_open) & ~BANK) || ((r->ri_before ^ r->ri_after) & ~BANK) ||
        r->bank_hi - r->bank_lo >= 128 || r->ready - r->bank_hi >= LAUNCH_AGE ||
        s->open[0] - s->gate >= MAX_GATE_SKEW ||
        s->close[2] - r->bank_lo >= MAX_AGE || r->resume_hi - r->ready >= TICKS_FROM_US(100))
        r->flags |= BAD_WINDOW;
    if (r->mi_before[0] != r->mi_after[0] || ((r->mi_before[1] ^ r->mi_after[1]) & ~8u))
        r->flags |= BAD_DEVICE;
    for (int i = 0; i < 3; ++i) {
        r->canary[i] = installed[i - 1];
        if (r->canary[i] != canary[i])
            r->flags |= BAD_DATA;
    }
    if (s->word[0] || s->word[1] || s->checksum != CHECKSUM || code[-1] != GUARD || code[words] != GUARD)
        r->flags |= BAD_DATA;
}

static void score(struct accu_result *result)
{
    /* The fixed sham trajectory has three CPU/RCP residues. Both
       matched cold orders retain the same trajectory with either
       refresh setting. An independent absent read adds 30 clocks,
       and one immediate consumer adds another three once per body. */
    static const int sham[] = {368, 367, 369};
    for (unsigned i = 0; i < ROWS; ++i) {
        const struct row *const r = &PACKET.rows[i];
        const bool adjacent = r->variant == ALU_ADJACENT || r->variant == BRANCH_DEPENDENT;
        const int expected = sham[r->phase % 3] + 30 * r->loads + (adjacent && r->loads ? 3 : 0);
        accu_timing_check(result, clocks(&r->sample), expected, expected);
    }
}

static void finish(struct accu_result *result)
{
    PACKET.ri_final = refresh_read(RI_REFRESH);
    if (((PACKET.ri_initial ^ PACKET.ri_final) & ~BANK) != 0)
        PACKET.flags |= BAD_WINDOW;
    for (int i = 0; i < 3; ++i) {
        PACKET.restored[i] = installed[i - 1];
        if (PACKET.restored[i] != PACKET.saved[i])
            PACKET.flags |= BAD_DATA;
    }
    if (result->kind != ACCU_FAULT)
        accu_exact(result, PACKET.flags | (PACKET.complete != ROWS ? BAD_SETUP : 0), 0);
    if (!PACKET.flags && PACKET.complete == ROWS)
        score(result);
    accu_probe_capture(ID, &PACKET, offsetof(struct packet, rows) + PACKET.complete * sizeof(struct row));
}

static void test(struct accu_result *result)
{
    const unsigned parameter = accu_test_argument();
    struct accu_scope_selection selection;
    if (sys_reset_type() != RESET_COLD || !accu_scope_read_selection(&selection) ||
        selection.version != ACCU_SCOPE_CONFIG_VERSION || selection.id != ID ||
        selection.parameter != parameter || (parameter != FORWARD && parameter != REVERSE)) {
        accu_skip(result, ACCU_SKIP_BOOT_FIXTURE);
        return;
    }
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000u) {
        accu_skip(result, get_tv_type() != TV_NTSC ? ACCU_SKIP_TV_REGION : ACCU_SKIP_EXPANSION);
        return;
    }
    if (!accu_probe_claim_sp_video(result))
        return;
    PACKET = (struct packet){
        .magic = MAGIC, .version = 1, .parameter = parameter, .stride = sizeof(struct row),
        .runner = (uintptr_t)RUNNER, .code = ALP_CODE, .address = ALP_ABSENT,
        .installed = INSTALLED, .age = LAUNCH_AGE, .ri_initial = refresh_read(RI_REFRESH),
    };
    for (int i = 0; i < 3; ++i)
        PACKET.saved[i] = installed[i - 1];
    restore_canary = true;
    accu_on_cleanup(restore);
    accu_after_cleanup(finish);
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    if (refresh_read(MI + 4) != 0x02020102u || !accu_guard_rcp_origin(&PACKET.origin) ||
        !accu_probe_quiet_ntsc_video() || !accu_refresh_begin(result)) {
        PACKET.flags = BAD_SETUP;
        return;
    }
    for (int i = 0; i < 3; ++i)
        installed[i - 1] = canary[i];
    accu_install_code(RUNNER, alp_runner, ALP_RUNNER_BYTES);
    for (unsigned i = 0; i < ROWS; ++i) {
        const unsigned index = parameter == REVERSE ? ROWS - 1 - i : i;
        struct row *const r = &PACKET.rows[PACKET.complete++];
        r->paused = index % 2;
        r->phase = index / 2 % PHASES;
        r->loads = index / (2 * PHASES) % LOADS;
        r->variant = index / (2 * PHASES * LOADS);
        measure(result, r);
        PACKET.flags |= r->flags;
        if (r->flags & ~BAD_PHASE)
            break;
    }
    if (accu_refresh_devices_busy())
        PACKET.flags |= BAD_DEVICE;
}

static const uint32_t values[] = {FORWARD, REVERSE};
static const struct accu_parameters parameters = {.values = values, .value_count = 2};
const struct accu_test_meta accu_meta_4011 = {.parameters = &parameters};

ACCU_TEST_TABLE(accu_absent_load_pause_tests) = {
    ACCU_ON_DEMAND(ID, "sp.absent-load-refresh-pause", test,
                   .flags = ACCU_TEST_COLD | ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI | ACCU_TEST_RCP_PHASE_ENTRY,
                   .meta = &accu_meta_4011),
    {0},
};
