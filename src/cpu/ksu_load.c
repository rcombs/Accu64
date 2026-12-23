#include "fault.h"
#include "probe_capture.h"
#include "rdram_fixtures.h"
#include "scratch_code.h"

#include <rdk.h>
#include <string.h>

enum {
    MAGIC = 0x4b535531, /* KSU1 */
    KERNEL = 0, RESERVED = 1, ARMS = 2,
    KSU_MASK = 0x18, KSU_RESERVED = 0x18, KEEP_FPU_MODE = 0x24000000,
    TLB_SLOT = 31, MAPPED_PC = 0x04200000,
    CACHEABLE_VALID = (3 << 3) | C0_ENTRYLO_VALID,
    BAD_SETUP = 1, BAD_CONTROL = 2, BAD_FAULT = 4, BAD_RESTORE = 8, BAD_DATA = 16,
};
#define LOW_GUARD UINT32_C(0x8c917df4)
#define HIGH_GUARD UINT32_C(0x491ed27b)

struct ksu_return {
    uint64_t value;
    uint32_t normal, status;
};
struct ksu_fault {
    uint64_t value, address;
    uint32_t hits, cause, epc, status, normal, reserved;
};
struct ksu_arm {
    struct ksu_return out;
    struct ksu_fault first;
    uint32_t requested, returned, status_after, reserved;
};
struct ksu_tlb {
    uint64_t hi;
    uint32_t index, mask, even, odd;
};
struct ksu_packet {
    uint32_t magic, version, count, complete, flags, stride;
    uint32_t mapped, pc, data, value, sentinel, slot;
    uint32_t status_before, status_after, epc_before, epc_after;
    uint32_t word, low_guard, high_guard, installed;
    struct ksu_tlb caller, caller_after, previous_entry, active_entry, restored_entry;
    struct ksu_arm arm[ARMS];
};
#define report (*(struct ksu_packet *)ACCU_SCRATCH(probe_packet))
#define words ACCU_SCRATCH_ARRAY(ksu_words, uint32_t)
_Static_assert(sizeof(struct ksu_arm) == 72 && offsetof(struct ksu_packet, arm) == 200 &&
               sizeof report == 344, "KSU packet layout");
_Static_assert(offsetof(struct ksu_return, value) == KSU_OUT_VALUE &&
               offsetof(struct ksu_return, normal) == KSU_OUT_NORMAL &&
               offsetof(struct ksu_return, status) == KSU_OUT_STATUS, "KSU assembly return layout");

extern const uint32_t accu_ksu_image[], accu_ksu_lw[], accu_ksu_image_end[];
extern void accu_ksu_recover(void);

static exception_handler_t previous_handler;
static volatile struct ksu_arm *volatile current;
static bool tlb_saved;
static uint32_t masked_status;

static void set_status(uint32_t status)
{
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(status) : "memory");
}

static uint32_t read_epc(void)
{
    uint32_t value;
    __asm__ volatile("mfc0 %0,$14" : "=r"(value));
    return value;
}

static struct ksu_tlb read_tlb(void)
{
    uint64_t hi;
    __asm__ volatile("dmfc0 %0,$10" : "=r"(hi));
    return (struct ksu_tlb){hi, C0_INDEX(), C0_PAGEMASK(), C0_ENTRYLO0(), C0_ENTRYLO1()};
}

static void write_tlb(struct ksu_tlb state)
{
    __asm__ volatile("dmtc0 %0,$10; nop; nop; nop" :: "r"(state.hi) : "memory");
    C0_WRITE_INDEX(state.index);
    C0_WRITE_PAGEMASK(state.mask);
    C0_WRITE_ENTRYLO0(state.even);
    C0_WRITE_ENTRYLO1(state.odd);
}

static bool same_tlb(struct ksu_tlb a, struct ksu_tlb b)
{
    return a.hi == b.hi && a.index == b.index && a.mask == b.mask &&
           a.even == b.even && a.odd == b.odd;
}

static bool restored_tlb_entry(struct ksu_tlb saved, struct ksu_tlb restored)
{
    if (same_tlb(saved, restored))
        return true;

    /* TLBWI clears the PageMask-covered VPN2 bits of EntryHi. Cold
       power-on entries can include arbitrary values in those unused bits. */
    saved.hi &= ~(uint64_t)saved.mask;
    return same_tlb(saved, restored);
}

/* Check the saved frame against the attempted load. In particular, a translation
 * fault and a privilege fault can both prevent the destination register from
 * changing. */
static void exception(exception_t *ex)
{
    volatile struct ksu_arm *const arm = current;
    reg_block_t *const regs = ex->regs;
    const unsigned bytes = 4 * (accu_ksu_image_end - accu_ksu_image);
    if (!arm || ex->type != EXCEPTION_TYPE_CRITICAL || arm->first.hits ||
        regs->epc - MAPPED_PC >= bytes) {
        previous_handler(ex);
        return;
    }

    uint64_t address;
    __asm__ volatile("dmfc0 %0,$8" : "=r"(address));
    arm->first = (struct ksu_fault){
        .address = address, .value = regs->v0, .hits = 1,
        .cause = regs->cr, .epc = regs->epc, .status = regs->sr, .normal = regs->v1,
    };
    /* The resident target also handles a failure to fetch the mapped image.
       The SDK restores the interrupted GPRs and clears EXL with ERET. */
    regs->sr = masked_status | C0_STATUS_EXL;
    regs->epc = (uintptr_t)accu_ksu_recover;
}

static bool install_mapping(const void *code)
{
    const struct ksu_tlb map = {
        .hi = MAPPED_PC | (report.caller.hi & 0xff), .index = TLB_SLOT,
        .even = ((PhysicalAddr(code) >> 12) << 6) | CACHEABLE_VALID,
    };
    if (C0_WIRED() > TLB_SLOT)
        return false;
    write_tlb(map);
    C0_TLBP();

    if (!(C0_INDEX() & C0_INDEX_PROBE_FAILED))
        return false;

    C0_WRITE_INDEX(TLB_SLOT);
    C0_TLBR();
    report.previous_entry = read_tlb();
    report.installed = 1;
    write_tlb(map);
    C0_TLBWI();
    C0_TLBR();
    report.active_entry = read_tlb();
    return same_tlb(report.active_entry, map);
}

static void cleanup(void)
{
    current = NULL;
    if (previous_handler) {
        register_exception_handler(previous_handler);
        previous_handler = NULL;
    }
    if (!tlb_saved)
        return;

    if (report.installed) {
        write_tlb(report.previous_entry);
        C0_TLBWI();
        C0_TLBR();
        report.restored_entry = read_tlb();
    }
    write_tlb(report.caller);
    report.caller_after = read_tlb();
    __asm__ volatile("mtc0 %0,$14; nop; nop; nop" :: "r"(report.epc_before) : "memory");
    report.epc_after = read_epc();
    tlb_saved = false;
}

static void finish(struct accu_result *result)
{
    report.status_after = C0_STATUS();
    if (report.status_after != report.status_before ||
        !same_tlb(report.caller, report.caller_after) ||
        report.epc_before != report.epc_after ||
        (report.installed && !restored_tlb_entry(report.previous_entry, report.restored_entry)))
        report.flags |= BAD_RESTORE;
    if (report.complete != ARMS)
        report.flags |= BAD_SETUP;

    data_cache_hit_writeback(&report, sizeof report);
    accu_probe_capture(ACCU_KSU_LOAD, &report, sizeof report);
    if (!report.flags)
        accu_record_handled_exception();
    if (result->kind != ACCU_FAULT)
        accu_exact(result, report.flags, 0);
}

static void ksu_load(struct accu_result *result)
{
    (void)result;
    memset(&report, 0, sizeof report);
    report.magic = MAGIC;
    report.version = 1;
    report.count = ARMS;
    report.stride = sizeof(struct ksu_arm);
    report.mapped = MAPPED_PC;
    report.pc = MAPPED_PC + 4 * (accu_ksu_lw - accu_ksu_image);
    report.data = (uintptr_t)&words[1];
    report.value = KSU_VALUE;
    report.sentinel = KSU_SENTINEL;
    report.slot = TLB_SLOT;
    report.status_before = C0_STATUS();
    accu_on_cleanup(cleanup);
    accu_after_cleanup(finish);

    if (report.status_before & (KSU_MASK | C0_STATUS_EXL | C0_STATUS_ERL))
        return;

    masked_status = report.status_before & ~C0_STATUS_IE;
    set_status(masked_status);
    report.caller = read_tlb();
    report.epc_before = read_epc();
    tlb_saved = true;
    void *const code = ACCU_SCRATCH(ksu_code);
    accu_install_code(code, accu_ksu_image, KSU_IMAGE_BYTES);
    if (!install_mapping(code))
        return;
    previous_handler = register_exception_handler(exception);

    data_cache_hit_writeback_invalidate(&words, sizeof words);
    volatile uint32_t *const backing = UncachedAddr(&words);
    backing[0] = LOW_GUARD;
    backing[1] = KSU_VALUE;
    backing[2] = HIGH_GUARD;
    __asm__ volatile("sync" ::: "memory");

    typedef void (*probe_fn)(const uint32_t *, uint32_t, uint32_t, struct ksu_return *);
    const probe_fn probe = (probe_fn)(uintptr_t)MAPPED_PC;
    for (unsigned i = 0; i < ARMS; ++i) {
        struct ksu_arm *const arm = &report.arm[i];
        arm->requested = (masked_status & KEEP_FPU_MODE) | (i == RESERVED ? KSU_RESERVED : 0);
        write_tlb(report.active_entry);
        for (unsigned off = 0; off < KSU_IMAGE_BYTES; off += 32)
            __asm__ volatile("cache 0x14,0(%0)" :: "r"((uint8_t *)code + off) : "memory");
        if (*(volatile const uint32_t *)&words[1] != KSU_VALUE)
            report.flags |= BAD_DATA;
        current = arm;
        probe(&words[1], arm->requested, masked_status, &arm->out);
        current = NULL;
        arm->status_after = C0_STATUS();
        arm->returned = 1;
        ++report.complete;

        if (arm->status_after != masked_status)
            report.flags |= BAD_RESTORE;
    }

    const struct ksu_arm *const kernel = &report.arm[KERNEL], *const reserved = &report.arm[RESERVED];
    if (kernel->first.hits || kernel->out.normal != 1 || kernel->out.status != kernel->requested ||
        kernel->out.value != (uint64_t)(int64_t)(int32_t)KSU_VALUE)
        report.flags |= BAD_CONTROL;

    const struct ksu_fault *const fault = &reserved->first;
    if (fault->hits != 1 || (fault->cause & 0x8000007cu) != EXCEPTION_CODE_LOAD_I_ADDRESS_ERROR << 2 ||
        fault->epc != report.pc || (uint32_t)fault->address != report.data ||
        fault->value != KSU_SENTINEL || fault->normal || fault->status != (reserved->requested | C0_STATUS_EXL) ||
        reserved->out.normal || reserved->out.value != KSU_SENTINEL)
        report.flags |= BAD_FAULT;

    report.low_guard = backing[0];
    report.word = backing[1];
    report.high_guard = backing[2];
    if (report.low_guard != LOW_GUARD || report.word != KSU_VALUE || report.high_guard != HIGH_GUARD)
        report.flags |= BAD_DATA;
}

ACCU_TEST_TABLE(accu_ksu_load_tests) = {
    {ACCU_KSU_LOAD, "cpu.ksu3-kseg0-lw", ksu_load},
    {0},
};
