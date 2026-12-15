#include "jr_sc_ip2_layout.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdram_fixtures.h"
#include "scratch_code.h"

#include <libdragon.h>
#include <string.h>

#define JSI_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.66.jr_sc_ip2")))
#define GUARD UINT32_C(0x86cd51e4)
#define INITIAL_WORD UINT32_C(0x778899aa)

enum {
    MAGIC = 0x4a534931, SP_IRQ = 1, IP2 = 0x400, RSP_BREAK = 0x800,
    STEP = 4, MAX_SLOTS = 136, SWEEP = MAX_SLOTS / STEP + 1,
    MASKED = SWEEP, PENDING, PHASES,
    CAUSE = 0, RAW_PRE, RAW_POST, OBSERVERS,
    FAULT_ARMS = 4, MAPPED_CLEAR = FAULT_ARMS, MAPPED_RESERVED,
    PER_VISIT = OBSERVERS * PHASES * FAULT_ARMS + 2, ROWS = 2 * PER_VISIT,
    SEED_HI = 0x0051e09c, UNMAPPED = 0x0420a0e0,
    BAD_SETUP = 1, BAD_FRAME = 2, BAD_MEMORY = 4, BAD_LEVEL = 8,
    BAD_RSP = 16, BAD_ACK = 32, BAD_RESTORE = 64,
};

struct bracket { uint32_t lo, hi; };
struct sample { uint32_t lo, value, hi; };
struct frame {
    uint32_t count;
    struct sample tap;
    uint32_t cause, epc, address, status, entry_hi, result, vector;
};
struct live {
    struct bracket release;
    struct sample before;
    uint32_t issue, pre_status, pre_hi, pre_epc;
    uint32_t seed_count, seed_cause, seed_epc, seed_hi;
    struct frame fault;
    uint32_t memory, guard, other_guard, landed, returned, cleared, final_status, reserved;
};
struct row {
    uint32_t visit, arm, phase, observer, slots, start_pc, initial_mi, flags;
    struct live live;
    struct bracket finish, ack;
    uint32_t sp_status, sp_pc, final_mi, final_cause, ack_mi;
};
struct translation { uint64_t hi, context, xcontext; };
struct packet {
    uint32_t magic, version, count, complete, flags, stride, code, branch, seed;
    uint32_t mapped, unmapped, seed_hi, pre, post, rsp_break, step, max_slots;
    uint32_t status, status_after, epc, epc_after, mask, mask_after, index, index_after;
    uint32_t vector[3][2], vector_after[3][2], vi_control, vi_horizontal, vi_vertical;
    struct translation translation, translation_after;
    struct row rows[ROWS];
};
#define fixed_live (*(struct live *)ACCU_SCRATCH(jr_sc_ip2_live))
#define report (*(struct packet *)ACCU_SCRATCH(probe_packet))

ACCU_SCRATCH_CHECK(jr_sc_ip2_code, JSI_CODE_BYTES, 32);
ACCU_SCRATCH_CHECK(jr_sc_ip2_live, JSI_LIVE_BYTES, 16);
ACCU_SCRATCH_BEFORE(jr_sc_ip2_live, jr_sc_ip2_code);
ACCU_SCRATCH_BEFORE(jr_sc_ip2_code, probe_packet);
_Static_assert(JSI_CODE_OFFSET % 0x4000 >= 0x200 && JSI_CODE_OFFSET % 0x4000 + JSI_CODE_BYTES <= 0x4000,
               "The probe must not displace any exception-vector cache line");
_Static_assert(sizeof fixed_live == JSI_LIVE_BYTES && offsetof(struct live, fault) == JSI_FRAME &&
               offsetof(struct live, memory) == JSI_MEMORY && offsetof(struct live, final_status) == JSI_FINAL_SR &&
               sizeof(struct row) == 196 && offsetof(struct packet, rows) == 208 &&
               sizeof report <= ACCU_probe_packet_BYTES, "JSI1 live and export layout");

extern const uint32_t accu_jsi_code[], accu_jsi_end[], accu_jsi_branch[], accu_jsi_seed[];
extern const uint32_t accu_jsi_pre[], accu_jsi_post[], accu_jsi_mi_pre[], accu_jsi_mi_post[];
extern const uint32_t accu_jsi_refill[], accu_jsi_extended[], accu_jsi_general[];

static volatile uint32_t *const sp = (void *)0xa4040000u;
static volatile uint32_t *const pc = (void *)0xa4080000u;
static volatile uint32_t *const vi = (void *)0xa4400000u;
static volatile const uint32_t *const mi = (void *)0xa4300008u;
static volatile uint32_t *const mask = (void *)0xa430000cu;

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

JSI_CODE static struct translation read_translation(void)
{
    struct translation state;
    __asm__ volatile("dmfc0 %0,$10; dmfc0 %1,$4; dmfc0 %2,$20"
                     : "=r"(state.hi), "=r"(state.context), "=r"(state.xcontext));
    return state;
}

JSI_CODE static void set_mask(uint32_t sources)
{
    uint32_t command = 0;
    for (unsigned i = 0; i < 6; ++i)
        command |= (sources & (1u << i) ? 2u : 1u) << (2 * i);
    *mask = command;
    sync_bus();
}

JSI_CODE static uint32_t address(const uint32_t *symbol)
{
    return ACCU_SCRATCH_BASE + JSI_CODE_OFFSET + 4 * (symbol - accu_jsi_code);
}

static inline volatile uint32_t *vector(unsigned n)
{
    return (void *)(uintptr_t)(0x80000000u + (n == 2 ? 0x180 : n * 0x80));
}

JSI_CODE static void write_vector(unsigned n, uint32_t jump, uint32_t slot)
{
    volatile uint32_t *const code = vector(n);
    code[0] = jump;
    code[1] = slot;
    data_cache_hit_writeback((void *)code, 8);
    inst_cache_hit_invalidate((void *)code, 8);
    sync_bus();
}

JSI_CODE static void install(unsigned observer)
{
    void *const code = ACCU_SCRATCH(jr_sc_ip2_code);
    accu_install_code(code, accu_jsi_code, 4 * (accu_jsi_end - accu_jsi_code));
    if (observer == RAW_PRE || observer == RAW_POST) {
        const uint32_t tap = observer == RAW_PRE ? report.pre : report.post;
        const uint32_t *const read = observer == RAW_PRE ? accu_jsi_mi_pre : accu_jsi_mi_post;
        *(volatile uint32_t *)(tap | 0x20000000u) = *read;
        sync_bus();
        inst_cache_hit_invalidate((void *)tap, 4);
    }
}

JSI_CODE static unsigned score(const struct row *row)
{
    const struct live *const s = &row->live;
    const bool mapped = row->arm >= FAULT_ARMS;
    const bool exl = !mapped && (row->arm & 1);
    const bool odd = !mapped && (row->arm & 2);
    const bool pending = row->phase == PENDING;
    const bool held = row->phase >= MASKED;
    const bool reserved = row->arm == MAPPED_RESERVED;
    unsigned errors = 0;
    const uint32_t status = report.status & ~0xffe1u;
    if (s->seed_epc != report.seed || (s->seed_cause & 0x8000047c) != (0x24u | (pending ? IP2 : 0)) ||
        s->seed_hi != SEED_HI || s->pre_hi != SEED_HI ||
        s->pre_status != (status | (exl ? 2u : 0)) || (exl && s->pre_epc != report.seed) ||
        !s->returned || s->final_status != status || s->cleared != 1)
        errors |= BAD_FRAME;
    if (mapped) {
        if (!s->landed || s->fault.vector || s->fault.result != (unsigned)reserved)
            errors |= BAD_FRAME;
    } else {
        const struct frame *const f = &s->fault;
        const uint32_t hi = (UNMAPPED & ~0x1fffu) | (SEED_HI & 0xff);
        const uint32_t expected = (odd ? 0x14u : 0x0cu) | (exl ? 0 : 0x80000000u);
        if (s->landed || f->vector != (exl || odd ? 3u : 1) ||
            (f->cause & 0x8000007c) != expected || f->epc != (exl ? report.seed : report.branch) ||
            f->address != UNMAPPED + (odd ? 2u : 0) || f->status != (status | 2u) ||
            f->entry_hi != hi || f->result != JSI_STORE_VALUE ||
            (int32_t)(f->count - s->issue) < 0 || (int32_t)(f->tap.lo - f->count) < 0)
            errors |= BAD_FRAME;
        if (held && ((f->cause & IP2) != (pending ? IP2 : 0) ||
                     (f->tap.value & (row->observer == RAW_POST ? SP_IRQ : IP2)) !=
                        (row->observer == RAW_POST ? SP_IRQ : pending ? IP2 : 0)))
            errors |= BAD_LEVEL;
        if (row->observer == CAUSE && (s->before.value & IP2) && !(f->tap.value & IP2))
            errors |= BAD_LEVEL;
    }
    if (s->memory != (reserved ? JSI_STORE_VALUE : INITIAL_WORD) ||
        s->guard != GUARD || s->other_guard != ~GUARD)
        errors |= BAD_MEMORY;
    if ((row->initial_mi & SP_IRQ) != (unsigned)held ||
        (row->final_cause & IP2) != (row->phase == MASKED ? 0 : IP2) ||
        (held && (s->before.value & (row->observer == RAW_PRE ? SP_IRQ : IP2)) !=
            (row->observer == RAW_PRE ? SP_IRQ : pending ? IP2 : 0)))
        errors |= BAD_LEVEL;
    if (!(row->final_mi & SP_IRQ) || (row->sp_status & 15) != 3 || row->sp_pc != RSP_BREAK + 4)
        errors |= BAD_RSP;
    if (row->ack_mi & SP_IRQ)
        errors |= BAD_ACK;
    return errors;
}

JSI_CODE static void measure(struct row *row)
{
    const bool mapped = row->arm >= FAULT_ARMS;
    const bool held = row->phase >= MASKED;
    sp[4] = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_BROKE |
            SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_SSTEP | SP_WSTATUS_SET_INTR_BREAK;
    *pc = row->start_pc;
    if (held)
        sp[4] = SP_WSTATUS_SET_INTR;
    set_mask(row->phase == MASKED ? 0 : SP_IRQ);
    row->initial_mi = *mi;

    memset(&fixed_live, 0, sizeof fixed_live);
    fixed_live.memory = INITIAL_WORD;
    fixed_live.guard = GUARD;
    fixed_live.other_guard = ~GUARD;
    C0_WRITE_ENTRYHI(SEED_HI);
    void (*const run)(struct live *, uintptr_t, unsigned) = (void *)ACCU_SCRATCH(jr_sc_ip2_code);
    const uintptr_t target = mapped ? report.mapped : UNMAPPED + (row->arm & 2);
    __asm__ volatile("" ::: "memory");
    run(&fixed_live, target, mapped ? 2 * (row->arm == MAPPED_RESERVED) : row->arm & 1);
    row->live = fixed_live;

    const uint32_t start = TICKS_READ();
    do {
        row->finish.lo = TICKS_READ();
        row->sp_status = sp[4];
        row->finish.hi = TICKS_READ();
    } while ((row->sp_status & 3) != 3 && row->finish.hi - start < 10000);
    row->sp_pc = *pc;
    row->final_mi = *mi;
    row->final_cause = C0_CAUSE();
    row->ack.lo = TICKS_READ();
    sp[4] = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_INTR;
    sync_bus();
    row->ack_mi = *mi;
    row->ack.hi = TICKS_READ();
    row->flags = score(row);
}

JSI_CODE static void restore(void)
{
    for (unsigned i = 0; i < 3; ++i) {
        write_vector(i, report.vector[i][0], report.vector[i][1]);
        report.vector_after[i][0] = vector(i)[0];
        report.vector_after[i][1] = vector(i)[1];
    }
    const struct translation *const saved = &report.translation;
    /* Keep Context's full shared PTE base, as in semantic_cpu_end. */
    __asm__ volatile("dmtc0 %0,$20; nop; nop; nop; dmtc0 %1,$4; nop; nop; nop; "
                     "dmtc0 %2,$10; nop; nop; nop; mtc0 %3,$14; nop; nop; nop"
                     :: "r"(saved->xcontext), "r"(saved->context), "r"(saved->hi), "r"(report.epc) : "memory");
    C0_WRITE_INDEX(report.index);
    accu_probe_restore_sp_video();
    set_mask(report.mask);
    report.mask_after = *mask;
    report.epc_after = read_epc();
    report.index_after = C0_INDEX();
    report.translation_after = read_translation();
    set_status(report.status);
    report.status_after = C0_STATUS();
    /* Context's BadVPN2 and XContext's region and BadVPN2 are
       exception outputs and cannot be restored through DMTC0. */
    const struct translation *const after = &report.translation_after;
    if (report.status_after != report.status || report.epc_after != report.epc ||
        report.mask_after != report.mask || report.index_after != report.index ||
        after->hi != saved->hi ||
        ((after->context ^ saved->context) & ~UINT64_C(0x7fffff)) ||
        ((after->xcontext ^ saved->xcontext) & ~UINT64_C(0x1ffffffff)) ||
        memcmp(report.vector, report.vector_after, sizeof report.vector))
        report.flags |= BAD_RESTORE;
}

JSI_CODE static void publish(struct accu_result *result)
{
    if (report.complete != ROWS)
        report.flags |= BAD_SETUP;
    const size_t bytes = offsetof(struct packet, rows) + report.complete * sizeof report.rows[0];
    data_cache_hit_writeback(&report, bytes);
    accu_probe_capture(ACCU_JR_SC_IP2, &report, bytes);
    if (result->kind != ACCU_FAULT)
        accu_exact(result, report.flags, 0);
}

JSI_CODE static void test(struct accu_result *result)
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
    report.code = address(accu_jsi_code);
    report.branch = address(accu_jsi_branch);
    report.seed = address(accu_jsi_seed);
    report.pre = address(accu_jsi_pre);
    report.post = address(accu_jsi_post);
    report.mapped = (uintptr_t)&fixed_live.memory;
    report.unmapped = UNMAPPED;
    report.seed_hi = SEED_HI;
    report.rsp_break = RSP_BREAK;
    report.step = STEP;
    report.max_slots = MAX_SLOTS;
    report.status = C0_STATUS();
    report.epc = read_epc();
    report.mask = *mask;
    report.index = C0_INDEX();
    report.translation = read_translation();
    for (unsigned i = 0; i < 3; ++i) {
        report.vector[i][0] = vector(i)[0];
        report.vector[i][1] = vector(i)[1];
    }
    if (report.status & 0x40001eu) {
        publish(result);
        return;
    }
    if (!accu_probe_claim_sp_video(result))
        return;
    set_status(report.status & ~0xffe1u);
    set_mask(0);
    accu_on_cleanup(restore);
    accu_after_cleanup(publish);

    C0_WRITE_ENTRYHI((UNMAPPED & ~0x1fffu) | (SEED_HI & 0xff));
    C0_TLBP();
    if (!(C0_INDEX() & C0_INDEX_PROBE_FAILED) || !accu_probe_quiet_ntsc_video() ||
        4 * (accu_jsi_end - accu_jsi_code) > JSI_CODE_BYTES)
        return;
    report.vi_control = vi[0];
    report.vi_horizontal = vi[9];
    report.vi_vertical = vi[10];
    volatile uint32_t *const imem = (void *)0xa4001000u;
    for (unsigned i = RSP_BREAK / 4 - MAX_SLOTS; i < RSP_BREAK / 4; ++i)
        imem[i] = 0;
    imem[RSP_BREAK / 4] = 0x0d;
    imem[RSP_BREAK / 4 + 1] = 0;
    sync_bus();

    write_vector(0, 0x08000000u | ((address(accu_jsi_refill) >> 2) & 0x03ffffffu), 0x401b4800);
    write_vector(1, 0x08000000u | ((address(accu_jsi_extended) >> 2) & 0x03ffffffu), 0x401b4800);
    write_vector(2, 0x08000000u | ((address(accu_jsi_general) >> 2) & 0x03ffffffu), 0x401b4800);
    unsigned installed = OBSERVERS;
    for (unsigned visit = 0; visit < 2; ++visit)
        for (unsigned i = 0; i < PER_VISIT; ++i) {
            const unsigned index = visit ? PER_VISIT - 1 - i : i;
            const bool mapped = index >= PER_VISIT - 2;
            const unsigned observer = mapped ? CAUSE : index / (PHASES * FAULT_ARMS);
            const unsigned phase = mapped ? MASKED : index / FAULT_ARMS % PHASES;
            if (observer != installed) {
                install(observer);
                installed = observer;
            }
            struct row *const row = &report.rows[report.complete++];
            row->visit = visit;
            row->arm = mapped ? MAPPED_CLEAR + index - (PER_VISIT - 2) : index % FAULT_ARMS;
            row->observer = observer;
            row->phase = phase;
            row->slots = phase >= MASKED ? MAX_SLOTS : phase * STEP;
            row->start_pc = RSP_BREAK - 4 * row->slots;
            measure(row);
            report.flags |= row->flags;
        }
}

ACCU_TEST_TABLE(accu_jr_sc_ip2_tests) = {
    ACCU_ON_DEMAND(ACCU_JR_SC_IP2, "cpu.jr-sc-ip2", test,
                   .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI),
    {0},
};
