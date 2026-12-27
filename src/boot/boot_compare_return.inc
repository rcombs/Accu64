#include "boot_compare_return_layout.h"
#include "probe_devices.h"
#include "rdp/rdp_test.h"
#include "refresh.h"
#include "scratch_code.h"

/* Owning #1355 scope. The default suite and the early divider diagnostic
   use their own Count paths. Each cut gets a newly measured DPC origin
   because the preceding Count arm may have changed the Count epoch. */
enum {
    BCT_MAGIC = 0x42435431, /* BCT1 */
    BCT_SETUP = 1, BCT_GATE = 2, BCT_STATE = 4, BCT_COMPARE = 8, BCT_RESET = 16,
    BCT_RETURN = 32, BCT_STORE = 64,
    BCT_ROWS = BCT_PHASES * BCT_ARMS,
    BCT_STORE_VARIANTS = 6, BCT_STORE_ARMS = 2 * BCT_STORE_VARIANTS,
    BCT_STORE_ROWS = BCT_PHASES * BCT_STORE_ARMS,
    BCT_RETURN_RESIDUE_ZERO = 480, BCT_REGISTER_RESIDUE_ZERO = 453,
    BCT_GUARD_BEFORE = 0x37184af2, BCT_GUARD_AFTER = 0x924de763,
};

struct bct_row {
    uint32_t open[3], close[3], stamps[4];
    uint32_t phase, arm, origin, flags, sp_before[3], sp_after[3], ri[2], edge[2];
};

struct bct_store_row {
    struct bct_row timing;
    uint32_t address, mask, stored[4], guards[2];
};

struct bct_packet {
    uint32_t magic, version, profile, count, flags, entry, runner;
    uint32_t vi[3], dp[2];
    union {
        struct bct_row rows[BCT_ROWS];
        struct bct_store_row stores[BCT_STORE_ROWS];
    };
};

#define BCT_PACKET ((struct bct_packet *)ACCU_SCRATCH(probe_packet))
#define BCT_RUNNER ACCU_SCRATCH(grant_release_code)

extern const uint32_t bct_runner[], bct_runner_end[];
extern const uint32_t bct_tail_runner[], bct_tail_runner_end[];
extern const uint32_t bct_imem[], bct_imem_end[], bct_write_slot[], bct_count_write[];
extern const uint32_t bct_stores[], bct_register_slot[];

_Static_assert(offsetof(struct bct_row, open) == BCT_OPEN && offsetof(struct bct_row, close) == BCT_CLOSE &&
               offsetof(struct bct_row, stamps) == BCT_STAMPS &&
               offsetof(struct bct_row, edge) == BCT_EDGE && offsetof(struct bct_row, ri) == BCT_RI &&
               sizeof(struct bct_row) == 96 && sizeof(struct bct_store_row) == 128 &&
               sizeof(struct bct_packet) <= ACCU_probe_packet_BYTES,
               "BCT1 runner and packet layout");

static void bct_read_sp(uint32_t state[3])
{
    const volatile uint32_t *const sp = (void *)0xa4040010u;
    state[0] = sp[0];
    state[1] = sp[1];
    state[2] = sp[2];
}

static bool bct_sp_quiet(const uint32_t state[3])
{
    return (state[0] & 0xf) == 1 && !state[1] && !state[2];
}

static unsigned bct_half(const uint32_t stamp[3])
{
    return stamp[1] - stamp[0] - 1;
}

static unsigned bct_score(const struct bct_row *r, bool reset, bool stores)
{
    const unsigned half = bct_half(r->open);
    const unsigned close_half = bct_half(r->close);
    const unsigned actual_phase = (2 * ((r->open[0] - r->origin) % 3) + half + BCT_ISSUE) % BCT_PHASES;
    unsigned flags = 0;
    if (!r->edge[1] || r->edge[1] - r->edge[0] > 96 || r->open[0] - r->edge[1] - BCT_BANK_LEAD > 64 ||
        !(r->ri[0] & ACCU_IPL3_REFRESH_BANK) || half > 1 || close_half > 1 ||
        r->open[2] - r->open[0] != 4 || r->close[2] - r->close[0] != 4 || actual_phase != r->phase)
        flags |= BCT_GATE;
    const uint32_t *const stamp = r->stamps;
    const unsigned before = stamp[1] - stamp[0];
    const unsigned after = stamp[3] - stamp[2];
    if (reset) {
        if (before != 15 || stamp[2] != 0 || after != 14)
            flags |= BCT_RESET;
    } else if (before != 15 || stamp[2] - stamp[1] != 30 || after != 15) {
        flags |= BCT_COMPARE;
    }

    /* VR4300 UM §6.3.3. The independent cached stamps share one
       Count epoch on Compare, including the halves of the two taps.
       The measured interval starts at the last tap before JALR. */
    if (!reset && !(flags & BCT_GATE)) {
        /* Same-phase clocks beyond the register-only arm. Omitting the
           last SW leaves the observed return unchanged in either bank. */
        static const uint8_t store_clocks[2][BCT_STORE_VARIANTS] = {
            {10, 7, 7, 6, 10, 0}, /* DMEM */
            {27, 18, 18, 18, 27, 0}, /* IMEM */
        };
        const unsigned at_zero = stores ? BCT_REGISTER_RESIDUE_ZERO +
            store_clocks[r->arm / BCT_STORE_VARIANTS][r->arm % BCT_STORE_VARIANTS] :
            BCT_RETURN_RESIDUE_ZERO;
        const unsigned elapsed = 2 * (r->close[0] - r->open[2]) + close_half - half;
        if (elapsed != at_zero - actual_phase % 3)
            flags |= BCT_RETURN;
    }
    return flags;
}

static volatile uint32_t *bct_destination(unsigned arm)
{
    /* Use the original Stage 1 scratch slots for all three cuts. */
    volatile struct accu_ipl3_divider *const imem = (void *)ACCU_IPL3_DIVIDER_IMEM;
    if (arm == 0)
        return imem->compare_first;
    return arm == 1 ? imem->compare : imem->reset;
}

static unsigned bct_store_mask(unsigned arm)
{
    const unsigned variant = arm % BCT_STORE_VARIANTS;
    if (!variant)
        return 15;
    if (variant == BCT_STORE_VARIANTS - 1)
        return 0;
    return 15 ^ (1u << (variant - 1));
}

static unsigned bct_visit(struct bct_row *r, struct bct_store_row *stores)
{
    if (!accu_rdp_entry_phase(&r->origin))
        return BCT_SETUP;
    const volatile uint32_t *const ri = (void *)0xa4700010u;
    volatile uint32_t *const insn = (void *)ACCU_IPL3_DIVIDER_RESET;
    const bool reset = !stores && r->arm == 2;
    volatile uint32_t *target = bct_destination(r->arm);
    bct_read_sp(r->sp_before);
    if (!bct_sp_quiet(r->sp_before))
        return BCT_STATE;
    insn[bct_write_slot - bct_imem] = reset ? *bct_count_write : *bct_write_slot;
    if (stores) {
        /* Match low SP address bits across DMEM and IMEM. Change only
           the four slots after the fourth tap, before warming the runner. */
        const uintptr_t bank = r->arm < BCT_STORE_VARIANTS ? 0x1000u : 0;
        target = (void *)((uintptr_t)bct_destination(0) ^ bank);
        stores->address = (uintptr_t)target;
        stores->mask = bct_store_mask(r->arm);
        target[-1] = BCT_GUARD_BEFORE;
        target[4] = BCT_GUARD_AFTER;
        for (unsigned i = 0; i < 4; ++i)
            insn[bct_stores - bct_imem + i] = stores->mask & (1u << i) ? bct_stores[i] : *bct_register_slot;
    }
    for (unsigned i = 0; i < 4; ++i)
        target[i] = UINT32_MAX;
    __asm__ volatile("sync" ::: "memory");

    const unsigned gate = (r->phase + 2 * BCT_PHASES - BCT_ISSUE + BCT_GATE_ADJUST) % BCT_PHASES;
    ((void (*)(struct bct_row *, uint32_t, volatile uint32_t *, unsigned))BCT_RUNNER)(r, r->origin, target, gate);

    /* The Count arm starts a new epoch. Bridge at the pair straddling
       the write before taking another phase reference on the caller's
       clock. This restoration is outside all recorded timings. */
    unsigned flags = 0;
    if (stores) {
        stores->guards[0] = target[-1];
        stores->guards[1] = target[4];
        if (stores->guards[0] != BCT_GUARD_BEFORE || stores->guards[1] != BCT_GUARD_AFTER)
            flags |= BCT_STORE;
        for (unsigned i = 0; i < 4; ++i) {
            stores->stored[i] = target[i];
            if (stores->stored[i] != (stores->mask & (1u << i) ? r->stamps[i] : UINT32_MAX))
                flags |= BCT_STORE;
        }
    } else {
        for (unsigned i = 0; i < 4; ++i)
            r->stamps[i] = target[i];
    }
    if (reset && r->stamps[1] != UINT32_MAX) {
        const uint32_t offset = r->stamps[1] + 30 - r->stamps[2];
        write_count(C0_COUNT() + offset);
    }
    r->ri[1] = *ri;
    bct_read_sp(r->sp_after);
    flags |= bct_score(r, reset, stores != NULL);
    if (!bct_sp_quiet(r->sp_after) || r->sp_before[0] != r->sp_after[0] || r->ri[0] != r->ri[1])
        flags |= BCT_STATE;
    for (unsigned i = 0; i < 4; ++i)
        if (r->stamps[i] == UINT32_MAX)
            flags |= BCT_STATE;
    return flags;
}

static void count_compare_return_result(struct accu_result *result, unsigned profile)
{
    if (!selected_cold_profile(profile)) {
        accu_skip(result, ACCU_SKIP_BOOT_FIXTURE);
        return;
    }
    struct bct_packet *const p = BCT_PACKET;
    const bool stores = profile == BCT_STORES_FORWARD || profile == BCT_STORES_REVERSE;
    const bool reverse = profile == BCT_REVERSE || profile == BCT_STORES_REVERSE;
    const unsigned arms = stores ? BCT_STORE_ARMS : BCT_ARMS;
    const unsigned rows = stores ? BCT_STORE_ROWS : BCT_ROWS;
    const size_t row_bytes = stores ? sizeof p->stores[0] : sizeof p->rows[0];
    const size_t header_bytes = offsetof(struct bct_packet, rows);
    accu_probe_clear_buffers(p, header_bytes + rows * row_bytes);
    p->magic = BCT_MAGIC;
    p->version = stores ? 2 : 1;
    p->profile = profile;
    p->entry = ACCU_IPL3_DIVIDER_RESET;
    p->runner = (uintptr_t)BCT_RUNNER;
    const uint32_t *const runner = stores ? bct_tail_runner : bct_runner;
    const size_t runner_bytes = ((stores ? bct_tail_runner_end : bct_runner_end) - runner) * sizeof(uint32_t);
    const size_t imem_words = bct_imem_end - bct_imem;
    const uint32_t status = C0_STATUS();
    const uint32_t compare = C0_COMPARE();
    C0_WRITE_STATUS(status & ~1u);
    if ((C0_CAUSE() & TIMER_IRQ) || accu_refresh_devices_busy() ||
        !accu_probe_claim_rdp_sp_video(result) || !accu_probe_quiet_ntsc_video() ||
        runner_bytes > ACCU_grant_release_code_BYTES || imem_words * sizeof(uint32_t) > 0x400) {
        p->flags = BCT_SETUP;
    } else {
        const volatile uint32_t *const vi = (void *)0xa4400000u;
        const volatile uint32_t *const dpc = (void *)0xa4100008u;
        volatile uint32_t *const imem = (void *)ACCU_IPL3_DIVIDER_RESET;
        for (unsigned i = 0; i < imem_words; ++i)
            imem[i] = bct_imem[i];
        __asm__ volatile("sync" ::: "memory");
        accu_install_code(BCT_RUNNER, runner, runner_bytes);
        p->vi[0] = vi[0];
        p->vi[1] = vi[9];
        p->vi[2] = vi[10];
        p->dp[0] = *dpc;
        for (unsigned i = 0; i < rows; ++i) {
            const unsigned cell = reverse ? rows - 1 - i : i;
            struct bct_store_row *const store_row = stores ? &p->stores[i] : NULL;
            struct bct_row *const r = stores ? &store_row->timing : &p->rows[i];
            ++p->count;
            r->phase = cell / arms;
            r->arm = cell % arms;
            r->flags = bct_visit(r, store_row);
            p->flags |= r->flags;
        }
        p->dp[1] = *dpc;
        C0_WRITE_COMPARE(compare);
        if (p->vi[0] || p->vi[1] || p->vi[2] != 0x03ff0000 || p->dp[0] != p->dp[1] || accu_refresh_devices_busy())
            p->flags |= BCT_STATE;
    }
    C0_WRITE_STATUS(status);
    const size_t bytes = header_bytes + p->count * row_bytes;
    data_cache_hit_writeback(p, bytes);
    accu_boot_probe_record(ACCU_BOOT_COUNT, p->flags, p, bytes);
    accu_exact(result, p->flags, 0);
}
