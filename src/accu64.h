#ifndef ACCU64_H
#define ACCU64_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum accu_kind {
    ACCU_PENDING, ACCU_EQUAL, ACCU_DIFFERENT, ACCU_TIMING,
    ACCU_OBSERVED, ACCU_SKIPPED, ACCU_FAULT, ACCU_EXPECTED_FAULT,
    ACCU_TIMING_MATCH, /* An exact pass plus an independent timing assessment. */
    ACCU_MATCH_EXPECTED, ACCU_TIMING_MATCH_EXPECTED,
};

struct accu_result {
    uint32_t kind;
    uint32_t value;
    uint32_t lower;
    uint32_t upper;
};

typedef void (*accu_test_fn)(struct accu_result *);

struct text_chunk;
typedef void (*accu_text_line)(struct text_chunk *, const char *, ...);
typedef void (*accu_emit_fn)(unsigned, const struct accu_result *, struct text_chunk *, accu_text_line);

struct accu_run_schema;
struct accu_test_meta;

enum accu_test_flags {
    ACCU_TEST_QUIET = 1u << 0,
    ACCU_TEST_SLOW = 1u << 1,
    ACCU_TEST_COLD = 1u << 2,
    ACCU_TEST_BATCH_TARGETED = 1u << 3,
    ACCU_TEST_CLEAR_PI = 1u << 4,
    ACCU_TEST_RELOCK_CART = 1u << 5,
    ACCU_TEST_REOPEN_DISPLAY = 1u << 6,
    ACCU_TEST_PREPARE_VI = 1u << 7,
    ACCU_TEST_RETAINED_TRACE = 1u << 8,
    ACCU_TEST_CADENCE_TRACE = 1u << 9,
    ACCU_TEST_OVERLAY_EMIT = 1u << 10, /* Set in the generated resident catalog. */
    ACCU_TEST_REFRESH_GROUP_ENTRY = 1u << 11,
    ACCU_TEST_QUIET_FIELD_ENTRY = 1u << 12,
    ACCU_TEST_IDLE_AI_ENTRY = 1u << 13,
    ACCU_TEST_RCP_PHASE_ENTRY = 1u << 14,
    ACCU_TEST_PRESERVE_RDP_ENTRY = 1u << 15,
    ACCU_TEST_RESIDENT = 1u << 16, /* Explicit per-row exception to overlay placement. */
    ACCU_TEST_SUITE_TERMINAL = 1u << 17, /* Reserved for the terminal ID range. */
};

struct accu_test {
    uint16_t id;
    const char *name;
    accu_test_fn run;
    bool observation; /* Yields ACCU_OBSERVED when the measurement succeeds. */
    bool on_demand; /* Requires explicit selection; excluded from ALL and FAST. */
    bool expansion; /* Requires RDRAM above the base four MiB. */
    uint8_t overlay; /* Zero for resident code, otherwise a ROM overlay ID. */
    accu_emit_fn emit; /* Optional diagnostic reporter; never measures hardware. */
    const struct accu_run_schema *options; /* Optional resident parameter form. */
    uint32_t flags;
    const struct accu_test_meta *meta;
};

/* Keep each subsystem's descriptors together in the compiled object so the
 * build can read their IDs after preprocessing and constant evaluation. */
#define ACCU_TEST_TABLE(name) \
    _Static_assert(sizeof(struct accu_test) == 32 && offsetof(struct accu_test, id) == 0 && \
                   offsetof(struct accu_test, emit) == 16 && offsetof(struct accu_test, options) == 20 && \
                   offsetof(struct accu_test, flags) == 24 && offsetof(struct accu_test, meta) == 28, \
                   "Test registry descriptor layout"); \
    const struct accu_test name[] __attribute__((section(".rodata.accu64.tests." #name)))

#define ACCU_OBSERVATION(id, name, run, ...) {id, name, run, true, __VA_ARGS__}
#define ACCU_ON_DEMAND(id, name, run, ...) {id, name, run, false, true, __VA_ARGS__}
#define ACCU_EXPANSION_TEST(id, name, run, ...) {id, name, run, .expansion = true, __VA_ARGS__}

uint32_t accu_test_argument(void);

enum {
    /* The low four bits hold a controller port mask for these two reasons. */
    ACCU_SKIP_UNSUPPORTED_CONTROLLER = 0x400u,
    ACCU_SKIP_CONTROLLER_FIXTURE = 0x800u,
    ACCU_SKIP_BATCH_CONFIG = 0x10000u,
    ACCU_SKIP_FAST_MODE = 0x20000u,
    ACCU_SKIP_COLD_RESTART = 0x40000u,
    ACCU_SKIP_TARGETED = 0x80000u,
    ACCU_SKIP_ON_DEMAND = 0x100000u,
    ACCU_SKIP_EXPANSION = 0x200000u,
    ACCU_SKIP_OVERLAY = 0x400000u,
    ACCU_SKIP_OVERLAY_ABORT = 0x800000u,
    ACCU_SKIP_BOOT_FIXTURE = 0x1000000u,
    ACCU_SKIP_NO_EEPROM = 0x2000000u,
    ACCU_SKIP_CART_HEADER = 0x4000000u,
    ACCU_SKIP_RUNTIME_CONFIG = 0x8000000u,
    ACCU_SKIP_TV_REGION = 0x10000000u,
    ACCU_SKIP_BOOT_DEVICE_STATE = 0x20000000u,
};

static inline bool accu_has_timing(const struct accu_result *result)
{
    return result->kind == ACCU_TIMING || result->kind == ACCU_TIMING_MATCH ||
           result->kind == ACCU_TIMING_MATCH_EXPECTED;
}

/* Report a synchronous exception caught inside a test, after leaving its
 * measurement path. The row must validate the exception and recovery. Only a
 * passing exact (possibly also timing) result receives Expected credit. Calls
 * within one invocation count once; the guard resets this state per row. */
void accu_record_handled_exception(void);

/* Exact comparisons and observations have unsigned 32-bit values. Timing
 * samples and inclusive reference endpoints are signed 32-bit values.
 * The test description documents the unit and the origin of its bounds. */
void accu_exact(struct accu_result *, uint32_t observed, uint32_t expected);
void accu_timing(struct accu_result *, int32_t observed, int32_t min, int32_t max);
/* Accumulate timing checks after accu_exact(..., behavior_failures, 0).
 * Preserve a behavior failure; an exact pass counts in both Exact and Timing.
 * Retain the largest absolute bound miss.
 * On ties keep the first sample. All accumulated checks must use the same unit. */
void accu_timing_check(struct accu_result *, int32_t observed, int32_t min, int32_t max);
/* Score retained measurements from nested helpers. The guarded runner resets
 * this collection per invocation and merges it after cleanup. These predicates
 * return the original check verdict so diagnostic failure flags stay intact. */
/* Use a common scale for a test combining rates in different native units.
 * Collected values become signed millionths of the relevant reference bound. */
void accu_timing_relative(void);
struct accu_result accu_timing_checkpoint(void);
void accu_timing_restore(struct accu_result);
/* Retain the worst check in the required number of best independent trials. */
bool accu_timing_require(const struct accu_result *, unsigned count, unsigned required);
void accu_exact_scored(struct accu_result *, uint32_t failures, uint32_t timing_mask);
bool accu_timing_in_range(int64_t observed, int64_t min, int64_t max);
bool accu_timing_not_equal(int64_t observed, int64_t forbidden);
bool accu_timing_at_least(int64_t observed, int64_t min);
bool accu_timing_at_most(int64_t observed, int64_t max);
bool accu_timing_overlaps(int32_t lower, int32_t upper, int32_t min, int32_t max);
/* Accept any retained bracket type with signed .lo/.hi fields; evaluate each
 * argument once, including compound literals and contrast helpers. */
#define ACCU_TIMING_WINDOW(observed, ...) ({ \
    __auto_type accu_observed_window = (observed); \
    __auto_type accu_reference_window = (__VA_ARGS__); \
    accu_timing_overlaps(accu_observed_window.lo, accu_observed_window.hi, \
                         accu_reference_window.lo, accu_reference_window.hi); \
})
void accu_observe(struct accu_result *, uint32_t value);
void accu_observe_interval(struct accu_result *, uint32_t lower, uint32_t upper);
void accu_skip(struct accu_result *, uint32_t reason);

/* Set a bounded cleanup callback before changing machine state. The runner
 * calls it after normal return and after a handled synchronous exception.
 * The callback can inspect suite-owned static state, including saved registers. */
void accu_on_cleanup(void (*restore)(void));
/* Check the result after guarded cleanup and restoration of CP0 Status. */
void accu_after_cleanup(void (*check)(struct accu_result *));
/* Annotate a test that intentionally triggers a synchronous CP0 ExcCode. */
void accu_expect_exception(unsigned code);

extern const struct accu_test accu_boot_tests[];
enum { ACCU_BOOT_FLASHCART_ID = 182 };
extern uint32_t accu_boot_flashcart;
void accu_boot_capture_runtime(void);
extern const struct accu_test accu_rsp_tests[];
extern const struct accu_test accu_rdp_tests[];
extern const struct accu_test accu_ai_tests[];
extern const struct accu_test accu_si_tests[];
extern const struct accu_test accu_pi_tests[];
extern const struct accu_test accu_memory_tests[];
/* Share one measured cohort across memory result rows in a full batch.
 * Explicit single-row runs always disable this reuse. */
void accu_memory_batch(bool enabled);
extern const struct accu_test accu_contention_tests[];
void accu_contention_batch(bool enabled);
enum { ACCU_SHORT_CONTENTION_ROWS = 30 };

struct accu_si_poll_window {
    uint32_t lower, upper;
};

/* Sample windows from the latest successful timing observation for this ID. */
const struct accu_si_poll_window *accu_si_poll_windows(unsigned id, unsigned *count);

extern const struct accu_test accu_cpu_tests[];
extern const struct accu_test accu_cop1_tests[];
extern const struct accu_test accu_refill_tests[];

/* Sort an even-sized set of Count samples and preserve half ticks. */
int32_t accu_twice_median(uint32_t *samples, unsigned count);

#endif
