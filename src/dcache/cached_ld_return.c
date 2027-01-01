#include "accu64.h"
#include "cached_ld_return_layout.h"
#include "cpu/count_phase.h"
#include "fault.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdp/rdp_test.h"
#include "refresh.h"
#include "rdram_fixtures.h"
#include "scratch_code.h"
#include "test_policy.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

enum { TEST_ID = 2437, MAGIC = 0x4c435231, /* LCR1 */
    PASSES = 4, VECTOR_PC = 0x80000180, CODE_MAX = 0x400, UNSUPPORTED_STATUS = 0x0040001e };
enum { NOP_TRAIN, LW_TRAIN, LD_TRAIN, LD_ADDRESS, LD_SAME_DEST,
    LD_SPACED, LD_ADDRESS_SPACED, EPC_ONLY, EPC_AND_STATUS };
enum { BAD_SETUP = 1, BAD_DATA = 2, BAD_STAMPS = 4, BAD_EXCEPTION = 8, BAD_RESTORE = 16 };

struct observation {
    uint32_t count[6], entry, saved, tail, eret, resume;
    uint32_t cause, epc, entry_sr, exit_sr, return_epc;
};

struct arm {
    uint8_t kind, slots, restore;
};

static const struct arm arms[] = {
    {NOP_TRAIN, 1}, {LW_TRAIN, 1}, {LD_TRAIN, 1},
    {NOP_TRAIN, 2}, {LW_TRAIN, 2}, {LD_TRAIN, 2},
    {NOP_TRAIN, 8}, {LW_TRAIN, 8}, {LD_TRAIN, 8},
    {NOP_TRAIN, 16}, {LW_TRAIN, 16}, {LD_TRAIN, 16},
    {LD_ADDRESS, 2}, {LD_SAME_DEST, 2}, {LD_SPACED, 3}, {LD_ADDRESS_SPACED, 3},
    {EPC_ONLY, CLR_REGS, 0}, {EPC_ONLY, CLR_REGS, 1},
    {EPC_AND_STATUS, CLR_REGS, 0}, {EPC_AND_STATUS, CLR_REGS, 1},
};

enum { ARMS = sizeof arms / sizeof *arms };

struct row {
    uint32_t pass, kind, slots, restore, flags, cycles;
    struct observation clocks;
    uint64_t data[CLR_REGS];
};

struct packet {
    uint32_t magic, version, count, flags, stride, arms, passes, status;
    uint32_t runner, train, handler, status_slot, restore_slot, trap, resume, frame;
    uint32_t vector_before[2], vector_after[2], status_after, epc_before, epc_after, reserved;
    struct row rows[ARMS * PASSES];
};

static volatile uint32_t *const vector = (void *)VECTOR_PC;
static struct {
    uint32_t vector[2], status, epc;
    bool armed;
} saved;

extern const uint32_t accu_clr_runner[], accu_clr_runner_end[];
extern const uint32_t accu_clr_train[], accu_clr_train_done[], accu_clr_close[];
extern const uint32_t accu_clr_trap[], accu_clr_resume[];
extern const uint32_t accu_clr_handler[], accu_clr_handler_end[], accu_clr_status[], accu_clr_restore[];

#define PACKET ((struct packet *)ACCU_SCRATCH(probe_packet))
#define RUN_PC(sym) (CLR_RUNNER + 4 * ((sym) - accu_clr_runner))
#define HANDLER_PC(sym) (CLR_HANDLER + 4 * ((sym) - accu_clr_handler))

_Static_assert(sizeof(struct observation) == CLR_LIVE_BYTES &&
    offsetof(struct observation, entry) == CLR_ENTRY &&
    offsetof(struct observation, return_epc) == CLR_RETURN_EPC &&
    sizeof(struct row) == 216 && offsetof(struct packet, rows) == 96 &&
    sizeof(struct packet) <= ACCU_probe_packet_BYTES, "LCR1 packet layout");
_Static_assert((CLR_RUNNER & 0x3fff) == 0x2000 && (CLR_HANDLER & 0x3fff) == 0x0400 &&
    (CLR_FRAME & 0x1fff) == 0x0800 && (CLR_WITNESS & 0x1fff) == 0x1000 &&
    (CLR_LIVE & 0x1fff) == 0x1c00 &&
    CLR_HANDLER >= ACCU_SCRATCH_BASE &&
    CLR_LIVE + CLR_LIVE_BYTES < ACCU_SCRATCH_BASE + ACCU_PROBE_PACKET_OFFSET,
    "fixed code and data cache indices");

static const uint8_t targets[CLR_REGS] = {2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 24, 25};

static uint32_t status(void)
{
    uint32_t value;
    __asm__ volatile("mfc0 %0,$12" : "=r"(value) :: "memory");
    return value;
}

static uint32_t epc(void)
{
    uint32_t value;
    __asm__ volatile("mfc0 %0,$14" : "=r"(value) :: "memory");
    return value;
}

static void set_status(uint32_t value)
{
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(value) : "memory");
}

static void set_vector(uint32_t head, uint32_t tail)
{
    vector[0] = head;
    vector[1] = tail;
    data_cache_hit_writeback((void *)vector, 8);
    inst_cache_hit_invalidate((void *)vector, 8);
    dma_barrier();
}

static void restore(void)
{
    if (!saved.armed)
        return;
    set_vector(saved.vector[0], saved.vector[1]);
    __asm__ volatile("mtc0 %0,$14; nop; nop; nop" :: "r"(saved.epc) : "memory");
    saved.armed = false;
    set_status(saved.status);
}

static uint64_t value(unsigned i)
{
    if (i == 0)
        return 0xffffffff00000000ull | (CLR_FRAME + 16u);
    return 0xcb648400006db700ull | ((uint64_t)i << 32) | i;
}

static uint32_t memory_instruction(unsigned opcode, unsigned base, unsigned reg, unsigned offset)
{
    return opcode << 26 | base << 21 | reg << 16 | offset;
}

static void install(const struct arm *arm)
{
    const bool exception = arm->kind >= EPC_ONLY;
    /* These arrays are staging only. The installer completes all copying
       before the fixed runner warms I-cache and the live data indices. */
    uint32_t image[CODE_MAX / sizeof(uint32_t)];
    size_t bytes = 4 * (accu_clr_runner_end - accu_clr_runner);
    memcpy(image, accu_clr_runner, bytes);
    if (!exception) {
        uint32_t *const train = image + (accu_clr_train - accu_clr_runner);
        for (unsigned i = 0; i < arm->slots; ++i)
            if (arm->kind != NOP_TRAIN)
                train[i] = memory_instruction(arm->kind == LW_TRAIN ? 0x23 : 0x37, 29, targets[i], 16 * i);
        switch (arm->kind) {
        case LD_ADDRESS:
            train[1] = memory_instruction(0x37, 2, 3, 0);
            break;
        case LD_SAME_DEST:
            train[1] = memory_instruction(0x37, 29, 2, 16);
            break;
        case LD_SPACED:
        case LD_ADDRESS_SPACED:
            train[1] = 0;
            train[2] = arm->kind == LD_SPACED ? memory_instruction(0x37, 29, 3, 16) : memory_instruction(0x37, 2, 3, 0);
            break;
        default:
            break;
        }

        memcpy(train + arm->slots, accu_clr_close, 7 * 4);
        const unsigned branch = arm->slots + 7;
        const unsigned offset = accu_clr_train_done - accu_clr_train - branch - 1;
        train[branch] = 0x10000000u | (offset & 0xffffu);
        train[branch + 1] = 0;
    }
    accu_install_code((void *)CLR_RUNNER, image, bytes);

    if (exception) {
        bytes = 4 * (accu_clr_handler_end - accu_clr_handler);
        memcpy(image, accu_clr_handler, bytes);
        if (arm->kind == EPC_AND_STATUS)
            image[accu_clr_status - accu_clr_handler] = 0x409a6000; /* mtc0 k0,Status */
        if (arm->restore)
            for (unsigned i = 0; i < CLR_REGS; ++i)
                image[accu_clr_restore - accu_clr_handler + i] = memory_instruction(0x37, 29, targets[i], 16 * i);
        accu_install_code((void *)CLR_HANDLER, image, bytes);
    }
}

/* The instructions around LD determine when the loaded doubleword is first
 * needed. Account for that work when predicting the time to return. */
static uint64_t expected(const struct arm *arm, unsigned i)
{
    if (arm->kind >= EPC_ONLY)
        return (arm->restore ? CLR_ORIGINAL : CLR_REPLACED) + i;
    if (arm->kind == NOP_TRAIN || i >= arm->slots)
        return CLR_ORIGINAL + i;
    if (arm->kind == LD_SAME_DEST)
        return i == 0 ? value(1) : CLR_ORIGINAL + i;
    if ((arm->kind == LD_SPACED || arm->kind == LD_ADDRESS_SPACED) && i == 2)
        return CLR_ORIGINAL + i;
    return arm->kind == LW_TRAIN ? (uint64_t)(int64_t)(int32_t)(value(i) >> 32) : value(i);
}

static void prepare_frame(void)
{
    uint64_t *const frame = (void *)CLR_FRAME, *const witness = (void *)CLR_WITNESS;
    for (unsigned i = 0; i < CLR_REGS; ++i) {
        frame[2 * i] = value(i);
        frame[2 * i + 1] = 0x57648ceae46d273bull ^ i;
        witness[2 * i] = UINT64_MAX;
    }
}

static bool frame_matches(const struct arm *arm, uint64_t data[CLR_REGS])
{
    const uint64_t *const frame = (void *)CLR_FRAME, *const witness = (void *)CLR_WITNESS;
    bool match = true;
    for (unsigned i = 0; i < CLR_REGS; ++i) {
        data[i] = witness[2 * i];
        if (data[i] != expected(arm, i) ||
                frame[2 * i] != (arm->kind >= EPC_ONLY ? CLR_ORIGINAL + i : value(i)) ||
                frame[2 * i + 1] != (0x57648ceae46d273bull ^ i))
            match = false;
    }
    return match;
}

static void measure(struct packet *p, unsigned pass, const struct arm *arm)
{
    const bool exception = arm->kind >= EPC_ONLY;
    struct row *r = &p->rows[p->count++];
    *r = (struct row){.pass = pass, .kind = arm->kind, .slots = arm->slots, .restore = arm->restore};

    install(arm);
    struct observation *const live = (void *)CLR_LIVE;
    memset(live, 0, sizeof *live);
    prepare_frame();
    /* No rewarm, staging or sample writes from C cross the measured body. */
    ((void (*)(unsigned))CLR_RUNNER)(exception);
    r->clocks = *live;
    if (!frame_matches(arm, r->data))
        r->flags |= BAD_DATA;

    if (exception) {
        /* The handler stores the final opening stamp in the tail field. */
        r->clocks.count[2] = live->tail;
        if ((live->cause & 0x8000007c) != 0x20 || live->epc != p->trap ||
            live->return_epc != p->resume || live->entry_sr != ((saved.status & ~0xff01u) | 2) ||
            live->exit_sr != (saved.status & ~0xff01u))
            r->flags |= BAD_EXCEPTION;
        if (live->saved - live->entry > 100 || live->tail - live->saved > 100 ||
            live->eret - live->tail > 100 || live->resume - live->eret > 100)
            r->flags |= BAD_STAMPS;
    }

    if (!accu_count_phase_cycles(r->clocks.count, &r->cycles)) {
        r->flags |= BAD_STAMPS;
    }
    p->flags |= r->flags;
}

#include "exception_return_store.inc"

static void cached_ld_return(struct accu_result *result)
{
    const unsigned parameter = accu_test_argument();
    if (parameter == CRS_FORWARD || parameter == CRS_REVERSE) {
        crs_test(result, parameter);
        return;
    }
    struct packet *const p = PACKET;
    *p = (struct packet){
        .magic = MAGIC, .version = 2, .stride = sizeof(struct row), .arms = ARMS, .passes = PASSES,
        .runner = CLR_RUNNER, .train = RUN_PC(accu_clr_train), .handler = CLR_HANDLER,
        .status_slot = HANDLER_PC(accu_clr_status), .restore_slot = HANDLER_PC(accu_clr_restore),
        .trap = RUN_PC(accu_clr_trap), .resume = RUN_PC(accu_clr_resume), .frame = CLR_FRAME,
    };
    saved.status = status();

    if ((saved.status & UNSUPPORTED_STATUS) ||
            accu_clr_runner_end - accu_clr_runner > CODE_MAX / 4 ||
            accu_clr_handler_end - accu_clr_handler > CODE_MAX / 4) {
        p->flags = BAD_SETUP;
    } else {
        p->status = saved.status;
        set_status(saved.status & ~0xff01u);
        saved.epc = p->epc_before = epc();
        saved.vector[0] = p->vector_before[0] = vector[0];
        saved.vector[1] = p->vector_before[1] = vector[1];
        saved.armed = true;
        accu_on_cleanup(restore);
        set_vector(0x08000000 | ((CLR_HANDLER >> 2) & 0x03ffffff), 0x401b4800); /* mfc0 k1,Count */
        for (unsigned pass = 0; pass < PASSES; ++pass)
            for (unsigned i = 0; i < ARMS; ++i)
                measure(p, pass, &arms[pass & 1 ? ARMS - 1 - i : i]);
        restore();
        p->vector_after[0] = vector[0];
        p->vector_after[1] = vector[1];
        p->status_after = status();
        p->epc_after = epc();
        if (p->status_after != p->status || p->epc_before != p->epc_after ||
                memcmp(p->vector_before, p->vector_after, sizeof p->vector_before))
            p->flags |= BAD_RESTORE;
    }

    accu_probe_capture(TEST_ID, p, offsetof(struct packet, rows) + p->count * sizeof p->rows[0]);
    if (p->flags) {
        accu_exact(result, p->flags, 0);
        return;
    }
    accu_exact(result, p->count, ARMS * PASSES);
    for (unsigned i = 0; i < p->count; ++i) {
        const struct row *r = &p->rows[i];
        if (r->kind >= EPC_ONLY) {
            accu_record_handled_exception();
            const unsigned clocks = 28 + (r->kind == EPC_AND_STATUS);
            accu_timing_check(result, r->cycles, clocks, clocks);
        } else {
            /* VR4300 User's Manual §4.6.5, Fig. 4-16. An adjacent
               dependent address interlocks for one clock on a cache hit.
               Console calibration finds the same cost for destination reuse. */
            const unsigned clocks = r->slots + 1 + (r->kind == LD_ADDRESS || r->kind == LD_SAME_DEST);
            accu_timing_check(result, r->cycles, clocks, clocks);
        }
    }
}

#include "dirty_ld_context.inc"
#include "cached_sd_context.inc"
#include "sysad_sync_return.inc"

ACCU_TEST_TABLE(accu_cached_ld_return_tests) = {
    {TEST_ID, "cpu.cached-ld-context-return (CPU clocks)", cached_ld_return,
     .flags = ACCU_TEST_QUIET, .meta = &accu_meta_2437},
    ACCU_EXPANSION_TEST(DLR_ID, "cpu.dirty-ld-context-train (CPU clocks)", dirty_ld_context,
                        .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_2461),
    {SSR_ID, "cpu.posted-store-sync-return (CPU clocks)", sysad_sync_return,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_RCP_PHASE_ENTRY, .meta = &accu_meta_4064},
    ACCU_EXPANSION_TEST(DSA_ID, "cpu.cached-store-context-allocation (CPU clocks)", cached_sd_context,
                        .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_4143),
    {0},
};
