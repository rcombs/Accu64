#include "mi_init_delay_layout.h"

enum {
    DELAY_MAGIC = 0x4d494432, DELAY_VISITS = 4,
    DELAY_TRANSITION = 3, DELAY_REPRESENTATION = 4,
    DELAY_BAD_SETUP = 1, DELAY_BAD_STAGE = 2, DELAY_BAD_PRIME = 4,
    DELAY_BAD_INIT = 8, DELAY_BAD_LENGTH = 16, DELAY_BAD_SELECTOR = 32,
    DELAY_BAD_RAW = 64, DELAY_BAD_MASKED = 128, DELAY_BAD_RESTORE = 256,
    DELAY_BAD_LOCAL = 512, DELAY_BAD_DRAIN = 1024,
};

struct delay_sample {
    uint32_t prime, launch_count, immediate, immediate_count;
    uint32_t unselected, unselected_count, selected, selected_count;
    uint32_t value_lo, observed, value_hi, closed, closed_count;
    uint32_t staged[DELAY_CHIPS], restored[DELAY_CHIPS], final_mode, recovery, trailing_words;
};

struct delay_row {
    uint32_t arm, failed, masked;
    struct delay_sample sample;
};

struct delay_report {
    uint32_t magic, scope, failed, complete;
    uint32_t mi_version, ri_mode, ri_config, ri_select, ri_refresh, code_words;
    uint32_t wire, mask, expected, staged, prepared, vi_quiet;
    struct quiet before, after;
    struct delay_sample survey;
    struct delay_row row[DELAY_VISITS][2];
};
#define delay_report (*(struct delay_report *)ACCU_SCRATCH(probe_packet))
enum { DELAY_DRAIN_OFFSET = 0x800, DELAY_DRAIN_GUARD = 32 };
_Static_assert(sizeof delay_report <= DELAY_DRAIN_OFFSET &&
               DELAY_DRAIN_OFFSET + 4 * (DELAY_DRAIN_WORDS + 2 * DELAY_DRAIN_GUARD) <= ACCU_probe_packet_BYTES,
               "DELAY packet and repeat drain fit in separate scratch areas");
_Static_assert(offsetof(struct delay_sample, staged) == DELAY_STAGED &&
               offsetof(struct delay_sample, restored) == DELAY_RESTORED &&
               offsetof(struct delay_sample, recovery) == DELAY_RECOVERY &&
               offsetof(struct delay_sample, trailing_words) == DELAY_TRAILING_WORDS &&
               sizeof(struct delay_sample) == DELAY_SAMPLE_BYTES, "DELAY assembly packet layout");

extern const uint32_t accu_mi_delay_code[], accu_mi_delay_code_end[];
static volatile const uint32_t *const delay_ri = (void *)0xa4700000u;

static bool delay_code_matches(volatile const uint32_t *code, unsigned words)
{
    for (unsigned i = 0; i < words; ++i)
        if (code[i] != accu_mi_delay_code[i])
            return false;
    return true;
}

static bool delay_call(struct delay_sample *sample, unsigned arm, volatile uint32_t *code)
{
    volatile uint32_t *const local = dmem + 0x340 / 4;
    const unsigned words = sizeof *sample / 4;
    enum { SINK_WORDS = DELAY_DRAIN_WORDS + 2 * DELAY_DRAIN_GUARD };
    void *const backing = (uint8_t *)&delay_report + DELAY_DRAIN_OFFSET;
    volatile uint32_t *const drain = UncachedAddr(backing);
    if (arm != DELAY_SURVEY && arm != DELAY_VALUE_CONTROL) {
        data_cache_hit_writeback_invalidate(backing, SINK_WORDS * 4);
        for (unsigned i = 0; i < SINK_WORDS; ++i)
            drain[i] = CANARY;
        local[DELAY_DRAIN_INPUT / 4] = (uintptr_t)(drain + DELAY_DRAIN_GUARD);
    }
    local[-1] = local[words] = CANARY;
    for (unsigned i = 0; i < words; ++i)
        local[i] = 0;
    fence();
    typedef void (*kernel)(volatile uint32_t *, unsigned);
    ((kernel)(uintptr_t)code)(local, arm);
    /* SP MMIO must use word operations. Copy to an ordinary C object afterward. */
    uint32_t copy[DELAY_SAMPLE_BYTES / 4];
    for (unsigned i = 0; i < words; ++i)
        copy[i] = local[i];
    memcpy(sample, copy, sizeof *sample);
    return local[-1] == CANARY && local[words] == CANARY &&
           delay_code_matches(code, delay_report.code_words);
}

static void delay_grade(struct delay_row *row)
{
    const struct delay_sample *s = &row->sample;
    const bool sham = row->arm == DELAY_SHAM;
    const bool read_only = row->arm == DELAY_VALUE_CONTROL;
    for (unsigned i = 0; i < DELAY_CHIPS; ++i) {
        if (!read_only && (s->staged[i] & DELAY_MASK) != (sham ? DELAY_BASE_WORD : DELAY_STAGE_WORD))
            row->failed |= DELAY_BAD_STAGE;
        if (s->restored[i] != delay_report.survey.restored[i])
            row->failed |= DELAY_BAD_RESTORE;
    }
    if (s->final_mode != LENGTH || s->recovery)
        row->failed |= DELAY_BAD_RESTORE;
    if (!read_only) {
        volatile const uint32_t *const drain = UncachedAddr((uint8_t *)&delay_report + DELAY_DRAIN_OFFSET);
        if (drain[DELAY_DRAIN_GUARD] != DELAY_DRAIN_TAG)
            row->failed |= DELAY_BAD_DRAIN;
        for (unsigned i = 0; i < DELAY_DRAIN_GUARD; ++i)
            if (drain[i] != CANARY || drain[DELAY_DRAIN_GUARD + DELAY_DRAIN_WORDS + i] != CANARY)
                row->failed |= DELAY_BAD_DRAIN;
    }
    if (row->failed & DELAY_BAD_STAGE)
        return;
    if (!read_only && s->prime != 0x08f)
        row->failed |= DELAY_BAD_PRIME;
    if (row->arm < DELAY_VALUE_CONTROL) {
        if ((s->immediate & 0x80) != (sham ? 0x80 : 0))
            row->failed |= DELAY_BAD_INIT;
        if ((s->immediate & 0x7f) != LENGTH)
            row->failed |= DELAY_BAD_LENGTH;
        if (s->immediate & 0x200)
            row->failed |= DELAY_BAD_SELECTOR;
        return;
    }
    if (s->unselected != 0x00f || s->selected != 0x20f || s->closed != 0x00f)
        row->failed |= DELAY_BAD_SELECTOR;
    row->masked = s->observed & DELAY_MASK;
    if (s->observed != DELAY_RAW)
        row->failed |= DELAY_BAD_RAW;
    if (row->masked != DELAY_BASE_WORD)
        row->failed |= DELAY_BAD_MASKED;
}

/* The loader leaves write delay at 1. Recreate the stock offer's write delay
 * of 4 with the other runtime delay fields intact. During that interval the
 * kernel has no stack, RDRAM data accesses, interrupts or active DMA clients.
 * The local kernel verifies restoration before handing execution back to C. */
static void mi_init_delay(struct accu_result *result, unsigned scope)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;

    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    const bool vi_quiet = accu_probe_quiet_ntsc_video();
    memset(&delay_report, 0, sizeof delay_report);

    /* Use the fixed 16-byte-aligned packet start. The RDK fill can use
     * ordinary stores for an unaligned prefix without seeding MI length. */
    sys_hw_memset(&delay_report, 0, LENGTH + 1);
    delay_report.prepared = close_mode();
    delay_report.vi_quiet = vi_quiet;
    delay_report.before = state();
    delay_report.magic = DELAY_MAGIC;
    delay_report.scope = scope;
    delay_report.mi_version = mi[1];
    delay_report.ri_mode = delay_ri[0];
    delay_report.ri_config = delay_ri[1];
    delay_report.ri_select = delay_ri[3];
    delay_report.ri_refresh = delay_ri[4];
    delay_report.wire = DELAY_WIRE;
    delay_report.mask = DELAY_MASK;
    delay_report.expected = DELAY_RAW;
    delay_report.staged = DELAY_STAGE_WORD;
    delay_report.code_words = accu_mi_delay_code_end - accu_mi_delay_code;

    if (!vi_quiet || !idle(delay_report.before) || delay_report.prepared != LENGTH ||
        (delay_report.mi_version & 0xff) != 2 || delay_report.ri_mode != 0x0e ||
        delay_report.ri_select != 0x14 || !(delay_report.ri_refresh & 0x20000)) {
        delay_report.failed |= DELAY_BAD_SETUP;
    } else {
        /* Word-copy the CPU image into uncached SP DMEM. The result and its
         * guards live below the program, in the same halted SP memory. */
        volatile uint32_t *const code = dmem + 0xc00 / 4;
        if (!delay_report.code_words || delay_report.code_words > 0x400 / 4) {
            delay_report.failed |= DELAY_BAD_LOCAL;
        } else {
            for (unsigned i = 0; i < delay_report.code_words; ++i)
                code[i] = accu_mi_delay_code[i];
            fence();
            if (!delay_code_matches(code, delay_report.code_words) ||
                !delay_call(&delay_report.survey, DELAY_SURVEY, code))
                delay_report.failed |= DELAY_BAD_LOCAL;
            for (unsigned i = 0; i < DELAY_CHIPS; ++i)
                if ((delay_report.survey.restored[i] & DELAY_MASK) != DELAY_BASE_WORD)
                    delay_report.failed |= DELAY_BAD_SETUP;
            if (delay_report.survey.final_mode != LENGTH)
                delay_report.failed |= DELAY_BAD_SETUP;

            const unsigned active = scope == DELAY_TRANSITION ? DELAY_STORE : DELAY_VALUE;
            const unsigned control = scope == DELAY_TRANSITION ? DELAY_SHAM : DELAY_VALUE_CONTROL;
            const unsigned setup_errors = DELAY_BAD_SETUP | DELAY_BAD_LOCAL | DELAY_BAD_RESTORE | DELAY_BAD_DRAIN;
            for (unsigned visit = 0; visit < DELAY_VISITS && !(delay_report.failed & setup_errors); ++visit) {
                for (unsigned i = 0; i < 2; ++i) {
                    const unsigned arm = i ^ (visit & 1);
                    struct delay_row *const row = &delay_report.row[visit][arm];
                    row->arm = arm ? active : control;
                    if (!delay_call(&row->sample, row->arm, code))
                        row->failed |= DELAY_BAD_LOCAL;
                    delay_grade(row);
                    ++delay_report.complete;
                    delay_report.failed |= row->failed;
                    if (row->failed & setup_errors)
                        break;
                }
            }
        }
    }

    delay_report.after = state();
    if (!idle(delay_report.after) || delay_report.after.mode != LENGTH ||
        delay_report.before.sp_pc != delay_report.after.sp_pc ||
        delay_report.ri_mode != delay_ri[0] || delay_report.ri_config != delay_ri[1] ||
        delay_report.ri_select != delay_ri[3] || ((delay_report.ri_refresh ^ delay_ri[4]) & ~0x10000u))
        delay_report.failed |= DELAY_BAD_RESTORE;
    accu_probe_capture(PROBE_ID, &delay_report, sizeof delay_report);
    accu_exact(result, delay_report.failed, 0);
}
