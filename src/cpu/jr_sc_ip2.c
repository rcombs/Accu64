#include "jr_sc_ip2_layout.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdram_fixtures.h"
#include "scratch_code.h"

#include <rdk.h>
#include <string.h>

#define JSI_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.66.jr_sc_ip2")))
#define GUARD UINT32_C(0x86cd51e4)
#define INITIAL_WORD UINT32_C(0x778899aa)

enum {
    MAGIC = 0x4a534931, PAIRED_MAGIC = 0x4a534932, PAIRED_ID = 1590,
    SP_IRQ = 1, IP2 = 0x400, RSP_BREAK = 0x800,
    STEP = 4, MAX_SLOTS = 136, SWEEP = MAX_SLOTS / STEP + 1,
    MASKED = SWEEP, PENDING, PHASES,
    CAUSE = 0, RAW_PRE, RAW_POST, OBSERVERS,
    FAULT_ARMS = 4, MAPPED_CLEAR = FAULT_ARMS, MAPPED_RESERVED,
    PER_VISIT = OBSERVERS * PHASES * FAULT_ARMS + 2, ROWS = 2 * PER_VISIT,
    SEED_HI = 0x0051e09c, UNMAPPED = 0x0420a0e0,
    BAD_SETUP = 1, BAD_FRAME = 2, BAD_MEMORY = 4, BAD_LEVEL = 8,
    BAD_RSP = 16, BAD_ACK = 32, BAD_RESTORE = 64, BAD_PAIR = 128,
};
static const uint8_t paired_slots[] = {0, 16, 24, 28, 32, 36, 40, 44, 48, 56, 72, MAX_SLOTS};
enum {
    PAIRED_SWEEP = sizeof paired_slots / sizeof *paired_slots,
    PAIRED_PHASES = PAIRED_SWEEP + 2, PAIRED_FAULTS = OBSERVERS * 2 * PAIRED_PHASES * FAULT_ARMS,
    PAIRED_PER_VISIT = PAIRED_FAULTS + 4, PAIRED_ROWS = 2 * PAIRED_PER_VISIT,
};
#define BD UINT32_C(0x80000000)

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
    uint32_t memory, guard, other_guard, landed, returned, seed_sc, final_status, reserved;
};
struct row {
    uint32_t visit, arm, phase, observer, slots, start_pc, initial_mi, flags;
    struct live live;
    struct bracket finish, ack;
    uint32_t sp_status, sp_pc, final_mi, final_cause, ack_mi;
};
struct state_bracket { uint32_t lo, cause, status, epc, hi, frame_close; };
struct paired_row {
    struct row original;
    uint32_t seed_bd;
    struct state_bracket state;
};
struct translation { uint64_t hi, context, xcontext; };
struct packet {
    uint32_t magic, version, count, complete, flags, stride, code, branch, seed;
    uint32_t mapped, unmapped, seed_hi, pre, post, rsp_break, step, max_slots;
    uint32_t status, status_after, epc, epc_after, mask, mask_after, index, index_after;
    uint32_t vector[3][2], vector_after[3][2], vi_control, vi_horizontal, vi_vertical;
    struct translation translation, translation_after;
};
#define fixed_live (*(struct live *)ACCU_SCRATCH(jr_sc_ip2_live))
#define fixed_state (*(struct state_bracket *)(ACCU_SCRATCH(jr_sc_ip2_live) + JSI_LATE_PRE))
#define report (*(struct packet *)ACCU_SCRATCH(probe_packet))

ACCU_SCRATCH_CHECK(jr_sc_ip2_code, JSI_CODE_BYTES, 32);
ACCU_SCRATCH_CHECK(jr_sc_ip2_live, JSI_LIVE_BYTES, 16);
ACCU_SCRATCH_BEFORE(jr_sc_ip2_live, jr_sc_ip2_code);
ACCU_SCRATCH_BEFORE(jr_sc_ip2_code, probe_packet);
_Static_assert(JSI_CODE_OFFSET % 0x4000 >= 0x200 && JSI_CODE_OFFSET % 0x4000 + JSI_CODE_BYTES <= 0x4000,
               "The probe must not displace any exception-vector cache line");
_Static_assert(sizeof fixed_live == JSI_LIVE_BYTES && offsetof(struct live, fault) == JSI_FRAME &&
               offsetof(struct live, memory) == JSI_MEMORY && offsetof(struct live, final_status) == JSI_FINAL_SR &&
               sizeof(struct row) == 196 && sizeof(struct packet) == 208 &&
               sizeof(struct paired_row) == 224 && JSI_LATE_PRE == JSI_LIVE_BYTES &&
               JSI_LATE_PRE + offsetof(struct state_bracket, frame_close) == JSI_FRAME_CLOSE &&
               JSI_LATE_PRE + sizeof fixed_state == JSI_EXTENDED_LIVE_BYTES &&
               JSI_LIVE_OFFSET + JSI_EXTENDED_LIVE_BYTES <= JSI_CODE_OFFSET &&
               sizeof report + ROWS * sizeof(struct row) <= ACCU_probe_packet_BYTES &&
               sizeof report + PAIRED_ROWS * sizeof(struct paired_row) <= ACCU_probe_packet_BYTES,
               "JSI packet and saved state layout");

extern const uint32_t accu_jsi_code[], accu_jsi_end[], accu_jsi_branch[], accu_jsi_seed[];
extern const uint32_t accu_jsi_pre[], accu_jsi_post[], accu_jsi_mi_pre[], accu_jsi_mi_post[];
extern const uint32_t accu_jsi_refill[], accu_jsi_extended[], accu_jsi_general[];
extern const uint32_t accu_jsi_warm_limit[], accu_jsi_phase_start[], accu_jsi_frame_exit[];
extern const uint32_t accu_jsi_late_slots[], accu_jsi_late_state[], accu_jsi_late_state_end[];
extern const uint32_t accu_jsi_close_frame[], accu_jsi_extended_end[], accu_jsi_extended_limit[];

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

static volatile uint32_t *patch_slot(const uint32_t *symbol)
{
    return (void *)(uintptr_t)(address(symbol) | 0x20000000u);
}

JSI_CODE static void install(unsigned observer, bool paired, unsigned seed_bd)
{
    void *const code = ACCU_SCRATCH(jr_sc_ip2_code);
    const uint32_t *const end = paired ? accu_jsi_extended_end : accu_jsi_end;
    accu_install_code(code, accu_jsi_code, 4 * (end - accu_jsi_code));
    if (paired) {
        volatile uint32_t *const warm = patch_slot(accu_jsi_warm_limit);
        warm[0] = accu_jsi_extended_limit[0];
        warm[1] = accu_jsi_extended_limit[1];

        volatile uint32_t *const late = patch_slot(accu_jsi_late_slots);
        for (unsigned i = 0; i < (unsigned)(accu_jsi_late_state_end - accu_jsi_late_state); ++i)
            late[i] = accu_jsi_late_state[i];
        *patch_slot(accu_jsi_frame_exit) = 0x10000000u |
            (uint16_t)(accu_jsi_close_frame - accu_jsi_frame_exit - 1);
        if (seed_bd) {
            volatile uint32_t *const seed = patch_slot(accu_jsi_seed);
            /* Move the original taken branch one slot earlier, keeping
               its target. Both seeds enter with EPC at this same PC. */
            seed[0] = 0x10000000u | (uint16_t)(accu_jsi_seed[1] + 1);
            seed[1] = accu_jsi_seed[0];
        }
    }
    if (observer == RAW_PRE || observer == RAW_POST) {
        const uint32_t tap = observer == RAW_PRE ? report.pre : report.post;
        const uint32_t *const read = observer == RAW_PRE ? accu_jsi_mi_pre : accu_jsi_mi_post;
        *(volatile uint32_t *)(tap | 0x20000000u) = *read;
        if (!paired) {
            sync_bus();
            inst_cache_hit_invalidate((void *)tap, 4);
        }
    }

    if (paired) {
        sync_bus();
        inst_cache_hit_invalidate(code, 4 * (end - accu_jsi_code));
    }
}

static unsigned masked_phase(void)
{
    return report.magic == PAIRED_MAGIC ? PAIRED_SWEEP : MASKED;
}

JSI_CODE static unsigned score(const struct row *row, unsigned seed_bd)
{
    const struct live *const s = &row->live;
    const bool mapped = row->arm >= FAULT_ARMS;
    const bool exl = !mapped && (row->arm & 1);
    const bool odd = !mapped && (row->arm & 2);
    const unsigned masked = masked_phase();
    const bool pending = row->phase == masked + 1;
    const bool held = row->phase >= masked;

    const bool reserved = row->arm == MAPPED_RESERVED;
    unsigned errors = 0;
    const uint32_t status = report.status & ~0xffe1u;
    const uint32_t seed_cause = 0x24u | (seed_bd ? BD : 0);
    if (s->seed_epc != report.seed || (s->seed_cause & (BD | IP2 | 0x7c)) !=
            (seed_cause | (pending ? IP2 : 0)) ||
        s->seed_hi != SEED_HI || s->pre_hi != SEED_HI ||
        s->pre_status != (status | (exl ? 2u : 0)) || (exl && s->pre_epc != report.seed) ||
        !s->returned || s->final_status != status || s->seed_sc != 1)
        errors |= BAD_FRAME;

    if (mapped) {
        if (!s->landed || s->fault.vector || s->fault.result != (unsigned)reserved)
            errors |= BAD_FRAME;
    } else {
        const struct frame *const f = &s->fault;
        const uint32_t hi = (UNMAPPED & ~0x1fffu) | (SEED_HI & 0xff);
        /* VR4300 §6.4.11 and Figure 6-15. EXL retains the
           seeded BD/EPC while a new synchronous fault sets ExcCode. */
        const uint32_t expected = (odd ? 0x14u : 0x0cu) | (!exl || seed_bd ? BD : 0);
        if (s->landed || f->vector != (exl || odd ? 3u : 1) ||
            (f->cause & (BD | 0x7c)) != expected || f->epc != (exl ? s->seed_epc : report.branch) ||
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
    if (report.magic == PAIRED_MAGIC) {
        const struct state_bracket *const state = &((const struct paired_row *)row)->state;
        if (state->status != s->pre_status || state->epc != s->pre_epc ||
            state->epc != (exl ? s->seed_epc : address(accu_jsi_phase_start)) ||
            (state->cause & (BD | 0x7c)) != seed_cause ||
            (int32_t)(state->lo - s->before.hi) < 0 || (int32_t)(state->hi - state->lo) < 0 ||
            (int32_t)(s->issue - state->hi) < 0)
            errors |= BAD_FRAME;

        if (!mapped && (int32_t)(state->frame_close - s->fault.tap.hi) < 0)
            errors |= BAD_FRAME;
        if ((held && (state->cause & IP2) != (pending ? IP2 : 0)) ||
            (!mapped && (state->cause & IP2) && !(s->fault.cause & IP2)))
            errors |= BAD_LEVEL;
    }
    if ((row->initial_mi & SP_IRQ) != (unsigned)held ||
        (row->final_cause & IP2) != (row->phase == masked ? 0 : IP2) ||
        (held && (s->before.value & (row->observer == RAW_PRE ? SP_IRQ : IP2)) !=
            (row->observer == RAW_PRE ? SP_IRQ : pending ? IP2 : 0)))
        errors |= BAD_LEVEL;

    if (!(row->final_mi & SP_IRQ) || (row->sp_status & 15) != 3 || row->sp_pc != RSP_BREAK + 4)
        errors |= BAD_RSP;
    if (row->ack_mi & SP_IRQ)
        errors |= BAD_ACK;
    return errors;
}

JSI_CODE static void measure(struct row *row, unsigned seed_bd)
{
    const bool paired = report.magic == PAIRED_MAGIC;
    const bool mapped = row->arm >= FAULT_ARMS;
    const unsigned masked = masked_phase();
    const bool held = row->phase >= masked;
    sp[4] = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_BROKE |
            SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_SSTEP | SP_WSTATUS_SET_INTR_BREAK;
    *pc = row->start_pc;

    if (held)
        sp[4] = SP_WSTATUS_SET_INTR;
    set_mask(row->phase == masked ? 0 : SP_IRQ);
    row->initial_mi = *mi;

    memset(ACCU_SCRATCH(jr_sc_ip2_live), 0, paired ? JSI_EXTENDED_LIVE_BYTES : sizeof fixed_live);
    fixed_live.memory = INITIAL_WORD;
    fixed_live.guard = GUARD;
    fixed_live.other_guard = ~GUARD;
    C0_WRITE_ENTRYHI(SEED_HI);
    void (*const run)(struct live *, uintptr_t, unsigned) = (void *)ACCU_SCRATCH(jr_sc_ip2_code);
    const uintptr_t target = mapped ? report.mapped : UNMAPPED + (row->arm & 2);
    __asm__ volatile("" ::: "memory");
    run(&fixed_live, target, mapped ? 2 * (row->arm == MAPPED_RESERVED) : row->arm & 1);
    row->live = fixed_live;

    if (paired) {
        struct paired_row *const extended = (struct paired_row *)row;
        extended->seed_bd = seed_bd;
        extended->state = fixed_state;
    }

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
    row->flags = score(row, seed_bd);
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

static struct row *row_at(unsigned index)
{
    return (void *)(ACCU_SCRATCH(probe_packet) + sizeof report + index * report.stride);
}

static const struct row *paired_at(unsigned visit, unsigned seed, unsigned arm, unsigned phase, unsigned observer)
{
    const unsigned index = ((observer * 2 + seed) * PAIRED_PHASES + phase) * FAULT_ARMS + arm;
    return row_at(visit * PAIRED_PER_VISIT + (visit ? PAIRED_PER_VISIT - 1 - index : index));
}

static bool common_aperture(const struct row *const rows[], const struct sample *const samples[], unsigned count)
{
    int32_t lo = INT32_MIN, hi = INT32_MAX;
    for (unsigned i = 0; i < count; ++i) {
        const int32_t open = (int32_t)(samples[i]->lo - rows[i]->live.release.hi);
        const int32_t close = (int32_t)(samples[i]->hi - rows[i]->live.release.lo);
        if (open > lo)
            lo = open;
        if (close < hi)
            hi = close;
    }
    return lo <= hi;
}

/* The raw-pre load can move JR itself. Match the issue on the Cause
   and raw-post visits, and use the raw-pre visit only at its earlier tap. */
static unsigned paired_level(unsigned visit, unsigned arm, unsigned phase)
{
    const struct row *cause[2], *raw_pre[2], *raw_post[2];
    struct sample issue[4];
    unsigned level = 0;
    for (unsigned seed = 0; seed < 2; ++seed) {
        cause[seed] = paired_at(visit, seed, arm, phase, CAUSE);
        raw_pre[seed] = paired_at(visit, seed, arm, phase, RAW_PRE);
        raw_post[seed] = paired_at(visit, seed, arm, phase, RAW_POST);

        const struct live *const c = &cause[seed]->live;
        const unsigned cpu = 2 * !!(c->before.value & IP2) + !!(c->fault.tap.value & IP2);
        const unsigned raw = 2 * !!(raw_pre[seed]->live.before.value & SP_IRQ) +
                             !!(raw_post[seed]->live.fault.tap.value & SP_IRQ);
        if (cpu != raw || (seed && cpu != level))
            return 0;
        level = cpu;
        issue[2 * seed] = (struct sample){.lo = c->issue, .hi = c->issue};
        const uint32_t raw_issue = raw_post[seed]->live.issue;
        issue[2 * seed + 1] = (struct sample){.lo = raw_issue, .hi = raw_issue};
    }

    const struct row *const early[] = {cause[0], raw_pre[0], cause[1], raw_pre[1]};
    const struct row *const late[] = {cause[0], raw_post[0], cause[1], raw_post[1]};
    const struct sample *const before[] = {&early[0]->live.before, &early[1]->live.before,
                                          &early[2]->live.before, &early[3]->live.before};
    const struct sample *const after[] = {&late[0]->live.fault.tap, &late[1]->live.fault.tap,
                                         &late[2]->live.fault.tap, &late[3]->live.fault.tap};
    const struct sample *const launches[] = {&issue[0], &issue[1], &issue[2], &issue[3]};
    if (!common_aperture(early, before, 4) || !common_aperture(late, after, 4) ||
        !common_aperture(late, launches, 4))
        return 0;
    return 1u << level;
}

/* Use the interrupt arrival positions covered by the pair to interpret the SC
 * outcome. A store completed before delivery answers a different question from
 * one interrupted at the jump. */
static bool paired_coverage(void)
{
    for (unsigned visit = 0; visit < 2; ++visit)
        for (unsigned arm = 0; arm < FAULT_ARMS; ++arm) {
            unsigned states = 0;
            for (unsigned phase = 0; phase < PAIRED_SWEEP; ++phase)
                states |= paired_level(visit, arm, phase);
            if ((states & 0xbu) != 0xbu) /* 00, 01 and 11 */
                return false;
        }
    return true;
}

JSI_CODE static void publish(struct accu_result *result)
{
    const bool paired = report.magic == PAIRED_MAGIC;
    if (report.complete != report.count)
        report.flags |= BAD_SETUP;
    if (paired && !report.flags && !paired_coverage())
        report.flags |= BAD_PAIR;
    const size_t bytes = sizeof report + report.complete * report.stride;
    data_cache_hit_writeback(&report, bytes);

    accu_probe_capture(paired ? PAIRED_ID : ACCU_JR_SC_IP2, &report, bytes);
    if (!report.flags)
        accu_record_handled_exception(); /* Both variants verify the BREAK seed. */
    if (result->kind != ACCU_FAULT)
        accu_exact(result, report.flags, 0);
}

JSI_CODE static void run_test(struct accu_result *result, bool paired)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, paired ? ACCU_SKIP_TV_REGION : ACCU_SKIP_TARGETED);
        return;
    }
    memset(&report, 0, sizeof report);
    report.magic = paired ? PAIRED_MAGIC : MAGIC;
    report.version = paired ? 2 : 1;
    report.count = paired ? PAIRED_ROWS : ROWS;
    report.stride = paired ? sizeof(struct paired_row) : sizeof(struct row);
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
        4 * ((paired ? accu_jsi_extended_end : accu_jsi_end) - accu_jsi_code) > JSI_CODE_BYTES)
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
    const unsigned per_visit = paired ? PAIRED_PER_VISIT : PER_VISIT;
    const unsigned faults = paired ? PAIRED_FAULTS : PER_VISIT - 2;
    const unsigned phases = paired ? PAIRED_PHASES : PHASES;
    const unsigned sweeps = phases - 2;
    unsigned installed = OBSERVERS * 2;
    for (unsigned visit = 0; visit < 2; ++visit)
        for (unsigned i = 0; i < per_visit; ++i) {
            const unsigned index = visit ? per_visit - 1 - i : i;
            const bool mapped = index >= faults;
            const unsigned group = index / (phases * FAULT_ARMS);
            const unsigned observer = mapped ? CAUSE : paired ? group / 2 : group;
            const unsigned seed = paired ? (mapped ? (index - faults) / 2 : group % 2) : 0;
            const unsigned phase = mapped ? sweeps : index / FAULT_ARMS % phases;
            const unsigned program = 2 * observer + seed;
            if (program != installed) {
                install(observer, paired, seed);
                installed = program;
            }
            struct row *const row = row_at(report.complete++);
            row->visit = visit;
            row->arm = mapped ? MAPPED_CLEAR + (index - faults) % 2 : index % FAULT_ARMS;
            row->observer = observer;
            row->phase = phase;
            row->slots = phase >= sweeps ? MAX_SLOTS : paired ? paired_slots[phase] : phase * STEP;
            row->start_pc = RSP_BREAK - 4 * row->slots;
            measure(row, seed);
            report.flags |= row->flags;
        }
}

static void test(struct accu_result *result) { run_test(result, false); }
static void paired_test(struct accu_result *result) { run_test(result, true); }

#include "nested_likely_lld.inc"

ACCU_TEST_TABLE(accu_jr_sc_ip2_tests) = {
    ACCU_ON_DEMAND(ACCU_JR_SC_IP2, "cpu.jr-sc-ip2", test,
                   .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI),
    {PAIRED_ID, "cpu.jr-sc-retained-bd-ip2", paired_test,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI},
    {NLL_ID, "cpu.nested-likely-lld-frame", nll_test, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI},
    {0},
};
