#include "cp0_state_program.h"
#include "count_phase.h"
#include "probe_capture.h"
#include "rdram_fixtures.h"
#include "scratch_code.h"
#include "semantic_cases.h"

enum { FIRST = 2360, ROWS = 4, COUNT_PHASE_ID = 2364, COUNT_PHASES = 6 };
static struct semantic_log logs[ROWS];
static uint64_t config, lladdr, perr, taglo, taghi;
static uint32_t compare;
static bool claimed;
static void cleanup(void)
{
    if (!claimed)
        return;
    __asm__ volatile("dmtc0 %0,$16; nop; nop; nop; dmtc0 %1,$17; dmtc0 %2,$26;"
                     "dmtc0 %3,$28; dmtc0 %4,$29; mtc0 %5,$11; nop; nop; nop" ::"r"(config),
                     "r"(lladdr), "r"(perr), "r"(taglo), "r"(taghi), "r"(compare)
                     : "memory");
    uint64_t actual;
#define CHECK(reg, expected, field)                                                                \
    do {                                                                                           \
        __asm__ volatile("dmfc0 %0,$" #reg : "=r"(actual));                                        \
        semantic_cleanup_check(field, actual, expected);                                           \
    } while (0)
    CHECK(16, config, 0xfc00);
    CHECK(17, lladdr, 0xfc01);
    CHECK(26, perr, 0xfc02);
    CHECK(28, taglo, 0xfc03);
    CHECK(29, taghi, 0xfc04);
#undef CHECK
    claimed = false;

    semantic_cpu_end();
}

static bool begin(struct accu_result *r)
{
    if (!semantic_cpu_begin(r))
        return false;
    __asm__ volatile(
        "dmfc0 %0,$16; dmfc0 %1,$17; dmfc0 %2,$26; dmfc0 %3,$28; dmfc0 %4,$29; mfc0 %5,$11"
        : "=r"(config), "=r"(lladdr), "=r"(perr), "=r"(taglo), "=r"(taghi), "=r"(compare));
    claimed = true;
    accu_on_cleanup(cleanup);
    return true;
}

/* For each register, vary the bits presented to CP0 and compare the readback with
 * the writable bits applied to the original value. Preserving a fixed bit and
 * accepting a write of its old value look identical in isolation. */
static void masks(struct accu_result *r)
{
    struct semantic_log *l = &logs[0];
    semantic_reset(l, FIRST);
    if (!begin(r))
        return;
    const unsigned regs[] = {15, 16, 17, 26, 27, 28, 29, 12};
    const uint64_t values[] = {0, UINT64_MAX, UINT64_C(0x0123456789abcdef),
                               UINT64_C(0xfedcba9876543210)};

    uint32_t prid;
    __asm__ volatile("mfc0 %0,$15" : "=r"(prid));
    unsigned arm = 0;
    for (unsigned k = 0; k < 8; ++k)
        for (unsigned i = 0; i < 4; ++i) {
            unsigned reg = regs[k];
            struct semantic_cpu s = semantic_cpu_init();
            s.gpr[0] = values[i];
            if (reg == 16)
                s.gpr[0] = (s.gpr[0] & ~UINT64_C(0x7f00800f)) | (config & 0x7f00800f);
            if (reg == 12)
                s.gpr[0] =
                    (values[i] & UINT64_C(0xffffffff00000000)) | s.status | (values[i] & 0x80000);
            uint64_t expected = reg == 15                ? prid
                                : reg == 16              ? (config & 0x7f00800fu) | 0x66460u
                                : reg == 26              ? s.gpr[0] & 255
                                : reg == 27 || reg == 29 ? 0
                                : reg == 12              ? (uint32_t)s.gpr[0] & ~0x80000u
                                                         : (uint32_t)s.gpr[0];
            uint32_t code[] = {0x40290000u | reg << 11,
                               0,
                               0,
                               0x40a80000u | reg << 11,
                               0,
                               0,
                               0,
                               0x402a0000u | reg << 11,
                               0x400b0000u | reg << 11,
                               0,
                               0,
                               0x40a90000u | reg << 11,
                               0,
                               0,
                               0};
            semantic_cpu_run(&s, code, 15);
            semantic_frame(l, arm, &s, 0, 0, SEM_CODE, false);
            semantic_check(l, arm, 8, s.gpr[2], expected);
            semantic_check(l, arm++, 9, s.gpr[3], (uint64_t)(int64_t)(int32_t)expected);
        }
    cleanup();

    semantic_finish(r, l);
}

static void return_widths(struct accu_result *r)
{
    struct semantic_log *l = &logs[1];
    semantic_reset(l, FIRST + 1);
    if (!begin(r))
        return;
    const unsigned regs[] = {14, 30, 17};

    const uint64_t values[] = {0, UINT64_MAX, UINT64_C(0x0123456789abcdef),
                               UINT64_C(0xffffffff87654321)};
    unsigned arm = 0;
    for (unsigned k = 0; k < 3; ++k)
        for (unsigned i = 0; i < 4; ++i) {
            unsigned reg = regs[k];
            struct semantic_cpu s = semantic_cpu_init();
            s.gpr[0] = values[i];
            uint32_t code[] = {0x40290000u | reg << 11,
                               0,
                               0,
                               0x40a80000u | reg << 11,
                               0,
                               0,
                               0,
                               0x402a0000u | reg << 11,
                               0x400b0000u | reg << 11,
                               0,
                               0,
                               0x40a90000u | reg << 11,
                               0,
                               0,
                               0};
            semantic_cpu_run(&s, code, 15);
            semantic_frame(l, arm, &s, 0, 0, SEM_CODE, false);
            semantic_check(l, arm, 8, s.gpr[2], reg == 17 ? (uint32_t)values[i] : values[i]);
            semantic_check(l, arm++, 9, s.gpr[3], (uint64_t)(int64_t)(int32_t)values[i]);
        }
    cleanup();

    semantic_finish(r, l);
}

/* An unused CP0 register lets us observe what last drove the bus. Write a pattern
 * to the unused number, then either do unrelated integer work or write its
 * complement to LLAddr. Vary the number of intervening NOPs before reading the
 * unused number back. */
static void unused_bus(struct accu_result *r)
{
    struct semantic_log *l = &logs[2];
    semantic_reset(l, FIRST + 2);
    if (!begin(r))
        return;
    const unsigned regs[] = {7, 21, 22, 23, 24, 25, 31};
    const uint64_t values[] = {UINT64_C(0x0123456789abcdef), UINT64_C(0xfedcba9876543210), 0,
                               UINT64_MAX};

    unsigned arm = 0;
    for (unsigned k = 0; k < 7; ++k)
        for (unsigned i = 0; i < 4; ++i)
            for (unsigned driver = 0; driver < 3; ++driver)
                for (unsigned gap = 0; gap < 4; ++gap)
                    for (unsigned wide = 0; wide < 2; ++wide) {
                        struct semantic_cpu s = semantic_cpu_init();
                        s.gpr[0] = values[i];
                        s.gpr[1] = ~values[i];
                        unsigned n = 0;
                        uint32_t code[24];
                        code[n++] = 0x40a80000u | regs[k] << 11;
                        for (unsigned j = 0; j < 3; ++j)
                            code[n++] = 0;
                        if (driver == 1)
                            code[n++] = 0x40898800;
                        else if (driver == 2)
                            code[n++] = 0x40a98800;
                        else
                            code[n++] = SEM_I(13, 0, 11, 0x5a5a);
                        for (unsigned j = 0; j < gap; ++j)
                            code[n++] = 0;
                        code[n++] = (wide ? 0x402a0000u : 0x400a0000u) | regs[k] << 11;
                        code[n++] = 0;
                        code[n++] = 0;
                        code[n++] = 0;
                        semantic_cpu_run(&s, code, n);
                        semantic_frame(l, arm, &s, 0, 0, SEM_CODE, false);

                        /* Both writes to LLAddr should replace the pattern. Apply
                         * sign extension according to the width of the final
                         * read. */
                        uint64_t value = driver ? ~values[i] : values[i];
                        if (!wide)
                            value = (int64_t)(int32_t)value;
                        semantic_check(l, arm++, 8, s.gpr[2], value);
                    }
    cleanup();
    semantic_finish(r, l);
}

static void counter(struct accu_result *r)
{
    struct semantic_log *l = &logs[3];
    semantic_reset(l, FIRST + 3);

    if (!begin(r))
        return;
    ACCU_SCRATCH_CHECK(semantic_count_code, CP0_COUNT_CODE_BYTES, 32);
    ACCU_SCRATCH_CHECK(semantic_count_sample, sizeof(struct cp0_count_sample), 16);
    ACCU_SCRATCH_BEFORE(semantic_count_code, semantic_count_sample);
    void *entry = ACCU_SCRATCH(semantic_count_code);
    struct cp0_count_sample *sample = (void *)ACCU_SCRATCH(semantic_count_sample);
    accu_install_code(entry, accu_cp0_count_program, CP0_COUNT_CODE_BYTES);
    const uint32_t values[] = {0, 100, 0x1234, 0x80000000u, 0xfffffffcu, 0xffffffffu};

    for (unsigned arm = 0; arm < 6; ++arm) {
        ((void (*)(struct cp0_count_sample *, uint32_t, void *))entry)(sample, values[arm], entry);
        for (unsigned i = 0; i < 4; ++i)
            semantic_check(l, arm, i, sample->value[i], values[arm] + (i == 3));
        semantic_check(l, arm, 8, sample->readback, sample->restored);
    }
    cleanup();
    semantic_finish(r, l);
}

static void count_phase_control(struct accu_result *r)
{
    struct phase_control_packet {
        uint32_t magic, expected, count, errors;
        struct cp0_phase_sample samples[COUNT_PHASES];
        uint32_t cycles[COUNT_PHASES];
    };
    ACCU_SCRATCH_CHECK(semantic_phase_code, CP0_PHASE_CODE_BYTES, 32);
    ACCU_SCRATCH_BEFORE(semantic_phase_code, probe_packet);
    _Static_assert(sizeof(struct phase_control_packet) <= ACCU_probe_packet_BYTES,
                   "Count phase packet fits the capture buffer");

    struct phase_control_packet *const packet = (void *)ACCU_SCRATCH(probe_packet);
    void *const entry = ACCU_SCRATCH(semantic_phase_code);

    accu_install_code(entry, accu_cp0_phase_program, CP0_PHASE_CODE_BYTES);
    *packet = (struct phase_control_packet){.magic = 0x43504331, .expected = CP0_PHASE_SPAN};
    const uint32_t status = C0_STATUS();

    /* When testing Count phase, run all entry offsets with interrupts disabled.
     * Defer grading until after restoring Status so the checks themselves stay
     * out of the measurement. */
    C0_WRITE_STATUS(status & ~1u);
    for (unsigned phase = 0; phase < COUNT_PHASES; ++phase) {
        ((void (*)(struct cp0_phase_sample *, unsigned, void *, unsigned))entry)
            (&packet->samples[phase], 0, entry, phase);
        ++packet->count;
    }
    C0_WRITE_STATUS(status);

    for (unsigned phase = 0; phase < COUNT_PHASES; ++phase) {
        const struct cp0_phase_sample *const sample = &packet->samples[phase];
        const uint32_t *const stamp = sample->stamp;
        uint32_t cycles;
        if (!accu_count_phase_cycles(stamp, &cycles)) {
            packet->errors |= 1u << phase;
            continue;
        }
        packet->cycles[phase] = cycles;

        const unsigned half = stamp[1] - stamp[0] - 1;
        const uint32_t shifts[] = {0, UINT32_MAX - 3 - sample->origin, UINT32_MAX - 3 - stamp[2]};
        /* Translate the hardware stamps so the same measured interval also
           exercises wrap before and within its bracket without writing Count. */
        for (unsigned i = 0; i < sizeof shifts / sizeof *shifts; ++i) {
            uint32_t translated[6];
            for (unsigned j = 0; j < 6; ++j)
                translated[j] = stamp[j] + shifts[i];
            const uint32_t origin = sample->origin + shifts[i];
            const unsigned raw = 2 * (translated[2] % 3) + half;
            const unsigned absolute = accu_count_phase_unwrap(raw, translated[2], origin);
            uint32_t recovered;
            if (accu_count_phase_relative(absolute, origin) != phase ||
                !accu_count_phase_cycles(translated, &recovered) || recovered != cycles)
                packet->errors |= 1u << phase;
        }
    }

    data_cache_hit_writeback(packet, sizeof *packet);
    accu_probe_capture(COUNT_PHASE_ID, packet, sizeof *packet);
    accu_exact(r, packet->errors, 0);
    if (!packet->errors)
        for (unsigned phase = 0; phase < COUNT_PHASES; ++phase)
            accu_timing_check(r, packet->cycles[phase], CP0_PHASE_SPAN, CP0_PHASE_SPAN);
}

void accu_cp0_state_emit(unsigned id, const struct accu_result *r, struct text_chunk *c,
                         accu_text_line emit)
{
    if (r->kind != ACCU_SKIPPED && r->kind != ACCU_PENDING && id >= FIRST && id < FIRST + ROWS)
        semantic_emit(id, &logs[id - FIRST], c, emit);
}

#define ROW(n, name, fn)                                                                           \
    {FIRST + n, "cp0.state." name, fn, .emit = accu_cp0_state_emit, .flags = ACCU_TEST_QUIET}
ACCU_TEST_TABLE(accu_cp0_state_tests) = {ROW(0, "non-tlb-write-masks", masks),
                                         ROW(1, "return-register-widths", return_widths),
                                         ROW(2, "unused-register-read-bus", unused_bus),
                                         ROW(3, "count-write-hazards-rollover", counter),
                                         {COUNT_PHASE_ID, "cpu.count-phase-control (CPU clocks)", count_phase_control,
                                          .flags = ACCU_TEST_QUIET},
                                         {0}};
