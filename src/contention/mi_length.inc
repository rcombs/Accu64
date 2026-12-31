#include "mi_length_score.h"

enum {
    MI_LENGTH_FORWARD = 5, MI_LENGTH_REVERSE = 6,
    MI_LENGTH_MAGIC = 0x4d494c31, /* MIL1 */
    MI_LENGTH_FILL_OFFSET = 0x1800,
    MI_LENGTH_FILL_BYTES = 256,
    MI_LENGTH_DMEM = 0x200 / sizeof(uint32_t),
    MI_LENGTH_SAMPLE_WORDS = sizeof(struct mi_length_sample) / sizeof(uint32_t),
};

static const struct { uint8_t start, other; } mi_lengths[] = {
    {0, 7}, {7, 15}, {15, 31}, {31, 7},
};
static const uint16_t mi_length_commands[] = {
    0, MI_ACK_DP, MI_SET_RDRAM, MI_CLEAR_RDRAM, MI_ACK_DP | MI_SET_RDRAM, MI_CLEAR_INIT,
};
enum {
    MI_LENGTH_COMMANDS = sizeof mi_length_commands / sizeof *mi_length_commands,
    MI_LENGTH_CASES = sizeof mi_lengths / sizeof *mi_lengths * 2 * MI_LENGTH_COMMANDS,
};

struct mi_length_report {
    uint32_t magic, version, reverse, original, completed, failed;
    struct mi_length_row rows[MI_LENGTH_CASES];
};

_Static_assert(sizeof report <= MI_LENGTH_FILL_OFFSET - 4 &&
               sizeof(struct mi_length_report) <= MI_LENGTH_FILL_OFFSET - 4 &&
               MI_LENGTH_FILL_OFFSET + MI_LENGTH_FILL_BYTES + 4 <= ACCU_probe_packet_BYTES &&
               (ACCU_PROBE_PACKET_OFFSET + MI_LENGTH_FILL_OFFSET) % 128 == 0,
               "MI repeat fill occupies private aligned scratch");
_Static_assert(sizeof(struct mi_length_sample) == 20 && sizeof(struct mi_length_row) == 56,
               "IMEM samples and MIL1 wire layout");

extern const uint32_t accu_mi_length_probe[], accu_mi_length_probe_end[];

static void mi_length_prime(volatile uint32_t *fill, unsigned length)
{
    const unsigned bytes = length + 1;
    /* RDK mi_memset.S uses CPU byte stores below seven bytes. A second
       chunk reaches those repeat counts inside the same private page. */
    sys_hw_memset((void *)fill, 0, bytes < 7 ? 128 + bytes : bytes);
}

static unsigned mi_length_run(struct mi_length_report *packet, bool reverse)
{
    const struct quiet original = state();
    if (packet) {
        packet->magic = MI_LENGTH_MAGIC;
        packet->version = 1;
        packet->reverse = reverse;
        packet->original = original.mode;
    }
    if (!idle(original) || (original.mode & ~MI_LENGTH_MASK))
        return MI_LENGTH_BAD_SETUP;

    const size_t words = accu_mi_length_probe_end - accu_mi_length_probe;
    if (!words || words > 0x1000 / sizeof(uint32_t))
        return MI_LENGTH_BAD_SETUP;
    for (unsigned i = 0; i < words; ++i)
        imem[i] = accu_mi_length_probe[i];
    fence();
    for (unsigned i = 0; i < words; ++i)
        if (imem[i] != accu_mi_length_probe[i])
            return MI_LENGTH_BAD_SETUP;

    volatile uint32_t *const fill = UncachedAddr(ACCU_SCRATCH(probe_packet) + MI_LENGTH_FILL_OFFSET);
    volatile struct mi_length_sample *const out = (void *)(dmem + MI_LENGTH_DMEM);
    typedef void (*mi_length_kernel)(uint32_t, uint32_t, uint32_t, volatile struct mi_length_sample *);
    const mi_length_kernel kernel = (mi_length_kernel)(uintptr_t)imem;
    unsigned failed = 0;

    /* SET_INIT is only used by the SDK scratch fill. The register-only
       contrasts begin with the resulting length, with INIT already clear. */
    for (unsigned i = 0; i < MI_LENGTH_CASES; ++i) {
        const unsigned arm = reverse ? MI_LENGTH_CASES - 1 - i : i;
        const unsigned group = arm / (2 * MI_LENGTH_COMMANDS);
        const unsigned operation = arm % (2 * MI_LENGTH_COMMANDS);
        struct mi_length_row row;
        row.start = mi_lengths[group].start;
        row.command = mi_length_commands[operation % MI_LENGTH_COMMANDS];
        if (operation >= MI_LENGTH_COMMANDS)
            row.command |= mi_lengths[group].other;

        fill[-1] = fill[MI_LENGTH_FILL_BYTES / sizeof(uint32_t)] = CANARY;
        dmem[MI_LENGTH_DMEM - 1] = dmem[MI_LENGTH_DMEM + MI_LENGTH_SAMPLE_WORDS] = CANARY;
        row.incoming = mi[0];
        mi_length_prime(fill, row.start);
        row.primed = mi[0];

        const uint32_t prearm = row.command & MI_CLEAR_RDRAM ? MI_SET_RDRAM | row.start : 0;
        kernel(row.command, prearm, MI_CLEAR_RDRAM | MI_CLEAR_INIT | original.mode, out);
        /* The SP local CPU port requires individual word loads. */
        row.sample = (struct mi_length_sample){out->armed, out->immediate, out->stable,
                                               out->close_first, out->closed};
        if (row.sample.closed != original.mode)
            mi_length_prime(fill, original.mode);
        row.restored = mi[0];
        row.settled = mi[0];
        row.irq = mi[2];
        row.guard_errors = (fill[-1] != CANARY) +
                           (fill[MI_LENGTH_FILL_BYTES / sizeof(uint32_t)] != CANARY) +
                           (dmem[MI_LENGTH_DMEM - 1] != CANARY) +
                           (dmem[MI_LENGTH_DMEM + MI_LENGTH_SAMPLE_WORDS] != CANARY);
        row.failed = mi_length_grade(&row, original.mode);
        failed |= row.failed;
        if (packet) {
            packet->rows[i] = row;
            ++packet->completed;
        }
    }

    const struct quiet after = state();
    if (!idle(after) || after.sp_pc != original.sp_pc)
        failed |= MI_LENGTH_BAD_SETUP;
    return failed;
}

static bool mi_length_default(void)
{
    const unsigned forward = mi_length_run(NULL, false);
    const unsigned reverse = mi_length_run(NULL, true);
    return (forward | reverse) == 0;
}

static void mi_length(struct accu_result *result, bool reverse)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_sp_video(result))
        return;
    struct mi_length_report *const packet = (void *)ACCU_SCRATCH(probe_packet);
    memset(packet, 0, sizeof *packet);
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    packet->failed = mi_length_run(packet, reverse);
    data_cache_hit_writeback(packet, sizeof *packet);
    accu_probe_capture(PROBE_ID, packet, sizeof *packet);
    accu_exact(result, packet->failed, 0);
}
