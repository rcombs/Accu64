#include "cpu/semantic_memory.h"
#include "fault.h"
#include "probe_capture.h"
#include "rdp/rdp_test.h"
#include "rdram_fixtures.h"
#include "scratch_code.h"
#include "test_policy.h"

#include <rdk.h>
#include <string.h>

enum { SLL_NOP, SLL_SB, SLL_SH, SLL_SW, SLL_SD, SLL_SWL, SLL_SWR, SLL_SDL, SLL_SDR, SLL_SDC1 };
enum { SLL_DMEM, SLL_IMEM, SLL_RDRAM, SLL_TARGETS };
enum {
    SLL_ID = 4071, SLL_MAGIC = 0x534c4c31, /* SLL1 */
    SLL_WORDS = 8, SLL_PAIR = 2, SLL_CASES = 49, SLL_SEEDS = 2, SLL_ROUTES = 2,
    SLL_ROWS = SLL_CASES * SLL_SEEDS * SLL_ROUTES * SLL_TARGETS,
    SLL_CODE_BYTES = 64, SLL_TLB_INDEX = 31, SLL_TLB_VA = 0x05600000,
    SLL_BAD_SETUP = 1, SLL_BAD_TLB = 2, SLL_BAD_SEED = 4,
    SLL_BAD_DATA = 8, SLL_BAD_SETTLE = 16, SLL_BAD_RESTORE = 32,
    ACCU_sll_code_OFFSET = 0x6400, ACCU_sll_code_BYTES = SLL_CODE_BYTES,
    ACCU_sll_data_OFFSET = 0x6900, ACCU_sll_data_BYTES = SLL_WORDS * sizeof(uint32_t),
};

ACCU_SCRATCH_CHECK(sll_code, SLL_CODE_BYTES, 32);
ACCU_SCRATCH_CHECK(sll_data, SLL_WORDS * sizeof(uint32_t), 32);
ACCU_SCRATCH_BEFORE(sll_code, sll_data);
ACCU_SCRATCH_BEFORE(sll_data, probe_packet);
_Static_assert((SLL_PAIR * sizeof(uint32_t)) % 8 == 0 && SLL_PAIR + 2 < SLL_WORDS,
               "Aligned store pair and surrounding guards");

struct sll_case { uint8_t op, offset; };
static const struct sll_case sll_compact[] = {
    {SLL_SB, 2}, {SLL_SH, 2}, {SLL_SW, 4}, {SLL_SD, 0},
};
static const uint8_t sll_slots[] = {1, 8, 4, 2, 1, 8, 8, 8, 8, 1};
static const uint64_t sll_payloads[] = {UINT64_C(0x91d7ec3baa65f24d), UINT64_C(0x6e2831c4559a0db2)};
static const uint32_t sll_initial[] = {
    0x1368b5cf, 0x742d81e6, 0x28f39a76, 0xfe6521bc,
    0x4ab7e901, 0xa58e491b, 0x731fce46, 0xb34d2698,
};
static volatile const uint32_t *const sp = (void *)0xa4040000u;
static volatile const uint32_t *const mi = (void *)0xa4300008u;
static volatile const uint32_t *const pc = (void *)0xa4080000u;
static const uintptr_t sll_direct[] = {
    0xa4000900u, 0xa4001900u, (ACCU_SCRATCH_BASE + ACCU_sll_data_OFFSET) | 0x20000000u,
};

struct sll_state { uint32_t status, full, busy, irq, pc; };
struct sll_row {
    uint32_t target, route, seed, op, offset, address;
    uint32_t before[SLL_TARGETS][SLL_WORDS], after[SLL_TARGETS][SLL_WORDS], settled[SLL_TARGETS][SLL_WORDS];
};
struct sll_packet {
    uint32_t magic, version, profile, expected, complete, flags, stride, saved;
    uint32_t direct[SLL_TARGETS], code;
    struct sll_state before, after;
    struct semantic_tlb_entry caller, caller_after, slot, slot_after, map[SLL_TARGETS];
    uint32_t original[SLL_TARGETS][SLL_WORDS], restored[SLL_TARGETS][SLL_WORDS];
    struct sll_row rows[SLL_ROWS];
};
#define SLL_PACKET (*(struct sll_packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(offsetof(struct sll_packet, rows) == 448 && sizeof(struct sll_row) == 312 &&
               sizeof SLL_PACKET <= ACCU_probe_packet_BYTES,
               "SLL1 packet layout");

extern const uint32_t sll_image[], sll_image_end[], sll_fpu_slot[], sll_store_slot[];
extern const uint32_t sll_ops[], sll_fpu_load[];
typedef void sll_worker(uintptr_t, const uint64_t *);
static bool sll_cp0_saved, sll_tlb_saved, sll_fpu_saved;
static uint64_t sll_saved_fpr;

static struct sll_state sll_state(void)
{
    return (struct sll_state){sp[4], sp[5], sp[6], *mi & 1, *pc};
}

static bool sll_idle(struct sll_state state)
{
    return (state.status & (SP_STATUS_HALTED | SP_STATUS_DMA_BUSY | SP_STATUS_DMA_FULL)) == SP_STATUS_HALTED &&
           !state.full && !state.busy;
}

static bool sll_same_state(struct sll_state a, struct sll_state b)
{
    return sll_idle(a) && sll_idle(b) && a.pc == b.pc && a.irq == b.irq;
}

static struct semantic_tlb_entry sll_tlb_registers(void)
{
    struct semantic_tlb_entry e;
    __asm__ volatile("dmfc0 %0,$10; mfc0 %1,$2; mfc0 %2,$3; mfc0 %3,$5; mfc0 %4,$0"
                     : "=r"(e.hi), "=r"(e.lo0), "=r"(e.lo1), "=r"(e.mask), "=r"(e.index));
    return e;
}

static bool sll_same_entry(struct semantic_tlb_entry a, struct semantic_tlb_entry b)
{
    return a.hi == b.hi && a.lo0 == b.lo0 && a.lo1 == b.lo1 && a.mask == b.mask && a.index == b.index;
}

static bool sll_claim_tlb(struct sll_packet *p)
{
    if (C0_WIRED() > SLL_TLB_INDEX)
        return false;
    p->caller = sll_tlb_registers();
    sll_cp0_saved = true;
    for (unsigned i = 0; i < SLL_TLB_INDEX; ++i) {
        const struct semantic_tlb_entry e = semantic_tlb_read(i);
        const uint64_t mask = ~((uint64_t)e.mask | 0x1fffu);
        if ((e.hi & mask) == (SLL_TLB_VA & mask))
            return false;
    }
    p->slot = semantic_tlb_read(SLL_TLB_INDEX);
    sll_tlb_saved = true;
    semantic_tlb_regs(p->caller);
    return true;
}

static bool sll_map(struct sll_packet *p, unsigned target)
{
    /* VR4300 User's Manual §6.3.8. C=2, valid, dirty and global.
       Set G on both halves and leave the odd page invalid. */
    const uint32_t page = sll_direct[target] & 0x1ffff000u;
    const struct semantic_tlb_entry e = {
        .hi = SLL_TLB_VA, .lo0 = (page >> 6) | 0x17, .lo1 = 1, .index = SLL_TLB_INDEX,
    };
    semantic_tlb_write(e);
    p->map[target] = semantic_tlb_read(SLL_TLB_INDEX);
    semantic_tlb_regs(p->caller);
    return sll_same_entry(e, p->map[target]);
}

static uint32_t sll_seed_word(unsigned target, unsigned seed, unsigned word)
{
    return sll_initial[word] ^ (0x0f0c0903u * target) ^ (seed ? 0x4ad28f13u : 0);
}

static void sll_read(uint32_t out[SLL_TARGETS][SLL_WORDS])
{
    for (unsigned bank = 0; bank < SLL_TARGETS; ++bank) {
        volatile const uint32_t *const words = (void *)sll_direct[bank];
        for (unsigned i = 0; i < SLL_WORDS; ++i)
            out[bank][i] = words[i];
    }
}

static void sll_restore(void)
{
    struct sll_packet *const p = &SLL_PACKET;
    if (sll_tlb_saved) {
        semantic_tlb_write(p->slot);
        p->slot_after = semantic_tlb_read(SLL_TLB_INDEX);
        /* TLBWI clears cold power-on VPN2 bits covered by PageMask. */
        struct semantic_tlb_entry normalized = p->slot;
        normalized.hi &= ~(uint64_t)normalized.mask;
        if (!sll_same_entry(normalized, p->slot_after))
            p->flags |= SLL_BAD_RESTORE;
    }
    if (sll_cp0_saved) {
        semantic_tlb_regs(p->caller);
        p->caller_after = sll_tlb_registers();
        if (!sll_same_entry(p->caller, p->caller_after))
            p->flags |= SLL_BAD_RESTORE;
    }
    if (sll_fpu_saved) {
        uint64_t restored;
        __asm__ volatile("dmtc1 %1,$f0; nop; nop; nop; dmfc1 %0,$f0"
                         : "=r"(restored) : "r"(sll_saved_fpr) : "memory");
        if (restored != sll_saved_fpr)
            p->flags |= SLL_BAD_RESTORE;
    }
    if (!sll_same_state(p->before, sll_state())) {
        p->flags |= SLL_BAD_RESTORE;
        return;
    }
    for (unsigned bank = 0; bank < SLL_TARGETS; ++bank) {
        volatile uint32_t *const words = (void *)sll_direct[bank];
        for (unsigned i = 0; i < SLL_WORDS; ++i)
            words[i] = p->original[bank][i];
    }
    dma_barrier();
    sll_read(p->restored);
    if (memcmp(p->original, p->restored, sizeof p->original))
        p->flags |= SLL_BAD_RESTORE;
}

static struct sll_case sll_describe(unsigned cell)
{
    unsigned op = SLL_NOP;
    while (cell >= sll_slots[op])
        cell -= sll_slots[op++];
    const unsigned stride = op == SLL_SH ? 2 : op == SLL_SW ? 4 : 1;
    return (struct sll_case){op, cell * stride};
}

static void sll_install(unsigned op)
{
    uint32_t image[SLL_CODE_BYTES / sizeof(uint32_t)];
    memcpy(image, sll_image, sizeof image);
    image[sll_fpu_slot - sll_image] = op == SLL_SDC1 ? *sll_fpu_load : 0;
    image[sll_store_slot - sll_image] = sll_ops[op];
    accu_install_code(ACCU_SCRATCH(sll_code), image, sizeof image);
}

static void sll_visit(struct sll_row *r, unsigned target, unsigned route, unsigned seed,
                      struct sll_case c)
{
    r->target = target;
    r->route = route;
    r->seed = seed;
    r->op = c.op;
    r->offset = c.offset;
    const uintptr_t base = route ? SLL_TLB_VA | (sll_direct[target] & 0xfffu) : sll_direct[target];
    r->address = base + SLL_PAIR * sizeof(uint32_t) + c.offset;
    for (unsigned bank = 0; bank < SLL_TARGETS; ++bank) {
        volatile uint32_t *const words = (void *)sll_direct[bank];
        for (unsigned i = 0; i < SLL_WORDS; ++i)
            words[i] = sll_seed_word(bank, seed, i);
    }
    dma_barrier();
    sll_read(r->before);
    sll_install(c.op);
    void *const code = ACCU_SCRATCH(sll_code);
    __asm__ volatile("cache 0x14,0(%0); cache 0x14,32(%0); sync" :: "r"(code) : "memory");
    ((sll_worker *)code)(r->address, &sll_payloads[seed]);
    sll_read(r->after);
    dma_barrier();
    sll_read(r->settled);
}

#include "sp_local_store_lanes_grade.h"

static void sll_finish(struct accu_result *result)
{
    struct sll_packet *const p = &SLL_PACKET;
    if (p->complete != p->expected || !sll_same_state(p->before, p->after))
        p->flags |= SLL_BAD_SETUP;
    for (unsigned i = 0; i < p->complete; ++i)
        p->flags |= sll_grade(&p->rows[i]);
    if (result->kind != ACCU_FAULT)
        accu_exact(result, p->flags, 0);
    accu_probe_capture(SLL_ID, p, offsetof(struct sll_packet, rows) + p->complete * sizeof p->rows[0]);
}

static void sll_test(struct accu_result *result)
{
    struct sll_packet *const p = &SLL_PACKET;
    const unsigned profile = accu_test_argument();
    const unsigned compact = sizeof sll_compact / sizeof sll_compact[0];
    memset(p, 0, offsetof(struct sll_packet, rows));
    p->magic = SLL_MAGIC;
    p->version = 1;
    p->profile = profile;
    p->expected = profile ? SLL_ROWS : compact * SLL_TARGETS;
    p->stride = sizeof p->rows[0];
    p->code = (uintptr_t)ACCU_SCRATCH(sll_code);
    for (unsigned i = 0; i < SLL_TARGETS; ++i)
        p->direct[i] = sll_direct[i];
    accu_after_cleanup(sll_finish);
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    p->before = sll_state();
    if (!sll_idle(p->before))
        return;

    sll_cp0_saved = sll_tlb_saved = sll_fpu_saved = false;
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(sll_data), ACCU_sll_data_BYTES);
    sll_read(p->original);
    p->saved = true;
    accu_on_cleanup(sll_restore);
    if (profile) {
        if (!sll_claim_tlb(p)) {
            p->flags |= SLL_BAD_TLB;
            return;
        }
        C0_WRITE_STATUS(C0_STATUS() | 0x24000000u);
        __asm__ volatile("dmfc1 %0,$f0" : "=r"(sll_saved_fpr));
        sll_fpu_saved = true;
    }

    unsigned mapped = SLL_TARGETS;
    for (unsigned i = 0; i < p->expected; ++i) {
        unsigned cell = profile == ACCU_RECIPROCAL_REVERSE ? p->expected - 1 - i : i;
        const struct sll_case c = profile ? sll_describe(cell % SLL_CASES) : sll_compact[cell % compact];
        cell /= profile ? SLL_CASES : compact;
        const unsigned seed = profile ? cell % SLL_SEEDS : 0;
        if (profile)
            cell /= SLL_SEEDS;
        const unsigned target = cell % SLL_TARGETS, route = cell / SLL_TARGETS;
        if (route && target != mapped) {
            if (!sll_map(p, target)) {
                p->flags |= SLL_BAD_TLB;
                break;
            }
            mapped = target;
        }
        sll_visit(&p->rows[p->complete++], target, route, seed, c);
    }
    p->after = sll_state();
}

static const struct accu_parameter_range sll_ranges[] = {
    {ACCU_RECIPROCAL_FORWARD, ACCU_RECIPROCAL_REVERSE, 1, "Store lanes through direct and uncached mapped addresses"},
};
static const struct accu_parameters sll_parameters = {.ranges = sll_ranges, .range_count = 1};
const struct accu_test_meta accu_meta_4071 = {.parameters = &sll_parameters};

ACCU_TEST_TABLE(accu_sp_local_store_lanes_tests) = {
    {SLL_ID, "sp.local-store-lanes", sll_test, .flags = ACCU_TEST_QUIET, .meta = &accu_meta_4071},
    {0},
};
