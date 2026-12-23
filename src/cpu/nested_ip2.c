#include "nested_ip2_layout.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdram_fixtures.h"
#include "scratch_code.h"

#include <rdk.h>
#include <string.h>

#define NBI_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.65.nested_ip2")))
#define NBI_GUARD_WORD UINT32_C(0x64d78c5a)

enum {
    MAGIC = 0x4e424931, RSP_BREAK_PC = 0x800,
    STEP = 4, MAX_SLOTS = 256, SWEEP = MAX_SLOTS / STEP + 1,
    HELD_MASKED = SWEEP, HELD_PENDING, TREATMENTS,
    CAUSE = 0, MI_FIRST, MI_SECOND, OBSERVERS, ROWS = 2 * TREATMENTS * OBSERVERS,
    IP2 = 0x400, SP_IRQ = 1,
    BAD_SETUP = 1, BAD_FRAME = 2, BAD_WITNESS = 4, BAD_LEVEL = 8,
    BAD_RSP = 16, BAD_ACK = 32, BAD_RESTORE = 64,
};

struct bracket { uint32_t lo, hi; };
struct frame {
    uint32_t vector, lo, value, hi, cause, epc, badvaddr, status, marker;
};
struct nbi_live {
    struct bracket release;
    uint32_t prior_cause, prior_epc, witness, guard, returned, reserved;
    struct frame fault[2];
    uint32_t seed_count, seed_cause, seed_epc, seed_badvaddr;
};
struct row {
    uint32_t visit, treatment, observer, slots, start_pc, flags, initial_mi, mask;
    struct nbi_live stamp;
    struct bracket finish, ack;
    uint32_t final_status, final_pc, final_mi, final_cause, ack_mi;
};
struct packet {
    uint32_t magic, version, count, complete, flags, stride;
    uint32_t code, fault, badvaddr, vector, tap_first, tap_second, rsp_break, step, max_slots;
    uint32_t seed, seed_return, status_before, status_after, epc_before, epc_after, mask_before, mask_after;
    uint32_t vector_before[2], vector_after[2], vi_control, vi_horizontal, vi_vertical;
    struct row rows[ROWS];
};
#define live (*(struct nbi_live *)ACCU_SCRATCH(nested_ip2_live))
#define report (*(struct packet *)ACCU_SCRATCH(probe_packet))

ACCU_SCRATCH_CHECK(nested_ip2_code, NBI_CODE_BYTES, 32);
ACCU_SCRATCH_CHECK(nested_ip2_live, NBI_LIVE_BYTES, 16);
ACCU_SCRATCH_BEFORE(nested_ip2_code, nested_ip2_live);
ACCU_SCRATCH_BEFORE(nested_ip2_live, probe_packet);
_Static_assert(sizeof live == NBI_LIVE_BYTES && offsetof(struct nbi_live, fault) == NBI_FRAME &&
               offsetof(struct nbi_live, guard) == NBI_GUARD && sizeof(struct frame) == NBI_FRAME_BYTES &&
               offsetof(struct nbi_live, seed_count) == NBI_SEED_FRAME &&
               offsetof(struct packet, rows) == 120 && sizeof(struct row) == 188 &&
               sizeof report <= ACCU_probe_packet_BYTES, "NBI1 packet and live layout");

extern const uint32_t accu_nested_ip2_code[], accu_nested_ip2_end[], accu_nested_ip2_fault[];
extern const uint32_t accu_nested_ip2_vector[], accu_nested_ip2_tap_first[], accu_nested_ip2_tap_second[];

extern const uint32_t accu_nested_ip2_seed[], accu_nested_ip2_seed_return[], accu_nested_ip2_mi_instruction[];

static volatile uint32_t *const sp = (void *)0xa4040000u;
static volatile uint32_t *const sp_pc = (void *)0xa4080000u;
static volatile uint32_t *const vi = (void *)0xa4400000u;
static volatile const uint32_t *const mi = (void *)0xa4300008u;
static volatile uint32_t *const mi_mask = (void *)0xa430000cu;
static volatile uint32_t *const vector = (void *)0x80000180u;

static inline void sync_bus(void) { __asm__ volatile("sync" ::: "memory"); }

static inline void set_status(uint32_t status)
{
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(status) : "memory");
}

static inline uint32_t read_epc(void)
{
    uint32_t epc;
    __asm__ volatile("mfc0 %0,$14" : "=r"(epc));
    return epc;
}

NBI_CODE static void set_mask(uint32_t value)
{
    uint32_t command = 0;
    for (unsigned i = 0; i < 6; ++i)
        command |= ((value & (1u << i)) ? 2u : 1u) << (2 * i);
    *mi_mask = command;
    sync_bus();
}

NBI_CODE static void set_vector(uint32_t jump, uint32_t slot)
{
    vector[0] = jump;
    vector[1] = slot;
    data_cache_hit_writeback((void *)vector, 8);
    inst_cache_hit_invalidate((void *)vector, 8);
    sync_bus();
}

NBI_CODE static uint32_t code_address(const uint32_t *symbol)
{
    return ACCU_SCRATCH_BASE + NBI_CODE_OFFSET + 4 * (symbol - accu_nested_ip2_code);
}

NBI_CODE static void install_observer(unsigned observer)
{
    void *const code = ACCU_SCRATCH(nested_ip2_code);
    accu_install_code(code, accu_nested_ip2_code, 4 * (accu_nested_ip2_end - accu_nested_ip2_code));
    if (observer != CAUSE) {
        const uint32_t pc = observer == MI_FIRST ? report.tap_first : report.tap_second;
        *(volatile uint32_t *)(pc | 0x20000000u) = *accu_nested_ip2_mi_instruction;
        sync_bus();
        inst_cache_hit_invalidate((void *)pc, 4);
    }
}

/* An interrupt near nested branches can save the branch address in EPC. Interpret
 * that address together with BD before attributing delivery to a particular
 * instruction. */
NBI_CODE static unsigned check(const struct row *row)
{
    const struct nbi_live *const s = &row->stamp;
    const bool held = row->treatment >= HELD_MASKED;
    const bool ip2 = row->treatment != HELD_MASKED;
    unsigned flags = 0;
    if ((s->prior_cause & IP2) != (unsigned)(held && ip2) * IP2 ||
        (row->initial_mi & SP_IRQ) != (unsigned)held || row->mask != (unsigned)ip2 ||
        (row->final_cause & IP2) != (unsigned)ip2 * IP2)
        flags |= BAD_LEVEL;

    for (unsigned i = 0; i < 2; ++i) {
        const struct frame *const f = &s->fault[i];
        const bool mi_tap = row->observer == MI_FIRST + i;
        if ((f->cause & 0x8000007cu) != 0x14 || f->epc != report.fault ||
            f->badvaddr != report.badvaddr || (f->status & 0xff1f) != 2 ||
            f->marker != (NBI_MARKER | (i ? NBI_CHANGED : 0)) ||
            (int32_t)(f->lo - f->vector) < 0 || (int32_t)(f->hi - f->lo) < 0)
            flags |= BAD_FRAME;
        if (held && ((f->cause & IP2) != (unsigned)ip2 * IP2 ||
                     (f->value & (mi_tap ? SP_IRQ : IP2)) !=
                        (mi_tap ? SP_IRQ : (unsigned)ip2 * IP2)))
            flags |= BAD_LEVEL;
    }

    if (row->observer == CAUSE && (s->fault[0].value & IP2) && !(s->fault[1].value & IP2))
        flags |= BAD_LEVEL;
    if ((s->seed_cause & 0x8000047cu) != (0x10u | ((unsigned)(held && ip2) * IP2)) ||
        s->prior_cause != s->seed_cause || s->seed_epc != report.seed || s->prior_epc != report.seed_return ||
        s->seed_badvaddr != report.badvaddr - 1 || (int32_t)(s->release.lo - s->seed_count) < 0)
        flags |= BAD_FRAME;
    if (!s->returned || s->witness != NBI_MARKER || s->guard != NBI_GUARD_WORD ||
        (int32_t)(s->release.hi - s->release.lo) < 0 ||
        (int32_t)(s->fault[0].vector - s->release.hi) < 0 ||
        (int32_t)(s->fault[1].vector - s->fault[0].hi) <= 0)
        flags |= BAD_WITNESS;

    if (!(row->final_mi & SP_IRQ) || row->final_pc != RSP_BREAK_PC + 4 ||
        (row->final_status & 0x0f) != 3)
        flags |= BAD_RSP;
    if (row->ack_mi & SP_IRQ)
        flags |= BAD_ACK;
    return flags;
}

NBI_CODE static void measure(struct row *row)
{
    const bool held = row->treatment >= HELD_MASKED;
    const uint32_t reset = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_BROKE |
                           SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_SSTEP | SP_WSTATUS_SET_INTR_BREAK;
    sp[4] = reset;
    *sp_pc = row->start_pc;
    if (held)
        sp[4] = SP_WSTATUS_SET_INTR;
    set_mask(row->treatment == HELD_MASKED ? 0 : SP_IRQ);
    row->initial_mi = *mi;
    row->mask = *mi_mask;

    memset(&live, 0, sizeof live);
    live.guard = NBI_GUARD_WORD;
    void (*const run)(struct nbi_live *) = (void *)ACCU_SCRATCH(nested_ip2_code);
    __asm__ volatile("" ::: "memory");
    run(&live);
    row->stamp = live;

    const uint32_t start = TICKS_READ();
    do {
        row->finish.lo = TICKS_READ();
        row->final_status = sp[4];
        row->finish.hi = TICKS_READ();
    } while ((row->final_status & 3) != 3 && row->finish.hi - start < 10000);
    row->final_pc = *sp_pc;
    row->final_mi = *mi;
    row->final_cause = C0_CAUSE();
    row->ack.lo = TICKS_READ();
    sp[4] = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_INTR;
    sync_bus();
    row->ack_mi = *mi;
    row->ack.hi = TICKS_READ();
    row->flags = check(row);
}

NBI_CODE static void restore(void)
{
    set_vector(report.vector_before[0], report.vector_before[1]);
    __asm__ volatile("mtc0 %0,$14; nop; nop; nop" :: "r"(report.epc_before) : "memory");
    accu_probe_restore_sp_video();
    set_mask(report.mask_before);
    report.vector_after[0] = vector[0];
    report.vector_after[1] = vector[1];
    report.epc_after = read_epc();
    report.mask_after = *mi_mask;
    set_status(report.status_before);
    report.status_after = C0_STATUS();

    if (report.status_after != report.status_before || report.epc_after != report.epc_before ||
        report.mask_after != report.mask_before ||
        memcmp(report.vector_before, report.vector_after, sizeof report.vector_before))
        report.flags |= BAD_RESTORE;
}

NBI_CODE static void publish(struct accu_result *result)
{
    if (report.complete != ROWS)
        report.flags |= BAD_SETUP;
    const size_t bytes = offsetof(struct packet, rows) + report.complete * sizeof report.rows[0];
    data_cache_hit_writeback(&report, bytes);
    accu_probe_capture(ACCU_NESTED_IP2, &report, bytes);
    if (!report.flags)
        accu_record_handled_exception(); /* Verified AdEL primer and nested AdES. */
    if (result->kind != ACCU_FAULT)
        accu_exact(result, report.flags, 0);
}

NBI_CODE static void test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    memset(&report, 0, sizeof report);
    report.magic = MAGIC;
    report.version = 1;
    report.count = ROWS;
    report.stride = sizeof report.rows[0];
    report.code = code_address(accu_nested_ip2_code);
    report.fault = code_address(accu_nested_ip2_fault);
    report.badvaddr = (uintptr_t)&live.guard + 2;
    report.vector = code_address(accu_nested_ip2_vector);
    report.tap_first = code_address(accu_nested_ip2_tap_first);
    report.tap_second = code_address(accu_nested_ip2_tap_second);
    report.rsp_break = RSP_BREAK_PC;
    report.seed = code_address(accu_nested_ip2_seed);
    report.seed_return = code_address(accu_nested_ip2_seed_return);
    report.step = STEP;
    report.max_slots = MAX_SLOTS;
    report.status_before = C0_STATUS();
    report.mask_before = *mi_mask;
    report.epc_before = read_epc();
    report.vector_before[0] = vector[0];
    report.vector_before[1] = vector[1];

    if (report.status_before & 0x40001eu) {
        publish(result);
        return;
    }
    if (!accu_probe_claim_sp_video(result))
        return;
    set_status(report.status_before & ~0xff01u);
    set_mask(0);
    accu_on_cleanup(restore);
    accu_after_cleanup(publish);

    if (!accu_probe_quiet_ntsc_video() || 4 * (accu_nested_ip2_end - accu_nested_ip2_code) > NBI_CODE_BYTES)
        return;
    report.vi_control = vi[0];
    report.vi_horizontal = vi[9];
    report.vi_vertical = vi[10];

    /* No scalar registers or DMEM are modified by this RSP worker. */
    volatile uint32_t *const imem = (void *)0xa4001000u;
    for (unsigned i = RSP_BREAK_PC / 4 - MAX_SLOTS; i < RSP_BREAK_PC / 4; ++i)
        imem[i] = 0;
    imem[RSP_BREAK_PC / 4] = 0x0d;
    imem[RSP_BREAK_PC / 4 + 1] = 0;
    sync_bus();

    /* Jump delay slot supplies the earliest exception Count. */
    set_vector(0x08000000u | ((report.vector >> 2) & 0x03ffffffu), 0x401b4800);
    for (unsigned visit = 0; visit < 2; ++visit)
        for (unsigned offset = 0; offset < OBSERVERS; ++offset) {
            const unsigned observer = visit ? OBSERVERS - 1 - offset : offset;
            install_observer(observer);
            for (unsigned index = 0; index < TREATMENTS; ++index) {
                const unsigned treatment = visit ? TREATMENTS - 1 - index : index;
                struct row *const row = &report.rows[report.complete++];
                row->visit = visit;
                row->treatment = treatment;
                row->observer = observer;
                row->slots = treatment >= HELD_MASKED ? MAX_SLOTS : treatment * STEP;
                row->start_pc = RSP_BREAK_PC - 4 * row->slots;
                measure(row);
                report.flags |= row->flags;
            }
        }
}

ACCU_TEST_TABLE(accu_nested_ip2_tests) = {
    ACCU_ON_DEMAND(ACCU_NESTED_IP2, "cpu.nested-branch-ip2", test,
                   .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI),
    {0},
};
