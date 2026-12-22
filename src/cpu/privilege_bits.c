#include "semantic.h"
#include "scratch_code.h"
#include "rdram_fixtures.h"
#include "probe_capture.h"
#include <string.h>

/* VR4300 UM ch. 5 (address modes, EntryHi and TLB matching), ch. 6
 * (Context, BadVAddr and XContext). Non-sign-extended
 * 32-bit operands and reserved KSU=3 are silicon probes, beyond the manual's
 * ordinary sign-extended address contract. Reference observations:
 * nemu64-test 4e5d72c, tests/privilege and ExecuteTLBMappedNonCanonical32.
 * Every guest is bounded: one access or jump, then SYSCALL or the private
 * recovery entry. These are exact functional checks, with no timed window. */
enum { FIRST = 2244, ROWS = 3, ENTRY = 0x04400000, DATA = 0x04602000,
       FETCH = 0x04801000, MAX_SAMPLES = 64, TAG = 0x2468ace0,
       ACCU_privilege_pages_OFFSET = 0x08000, ACCU_privilege_pages_BYTES = 0x2000 };
#define PAGES ((uint32_t *)ACCU_SCRATCH(privilege_pages))
ACCU_SCRATCH_CHECK(privilege_pages, 0x2000, 4096);
ACCU_SCRATCH_BEFORE(semantic_trap, privilege_pages);
ACCU_SCRATCH_BEFORE(privilege_pages, probe_packet);
_Static_assert((ENTRY & 0x3fff) == (SEM_CODE & 0x3fff) &&
               (FETCH & 0x3fff) == ((ACCU_SCRATCH_BASE + ACCU_privilege_pages_OFFSET + 0x1000) & 0x3fff),
               "Mapped instruction aliases share the installer's I-cache indices");

static struct semantic_log logs[ROWS];
struct sample {
    uint64_t address, entryhi, value;
    uint32_t status, mode, selector, expected_exception;
    struct semantic_trap trap;
};
struct packet {
    uint32_t magic, version, id, count, stride, complete;
    struct semantic_log log;
    struct sample samples[MAX_SAMPLES];
};
#define PACKET ((struct packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof(struct sample) == 104 && sizeof(struct packet) <= ACCU_probe_packet_BYTES,
               "Privilege sample ABI and capture capacity");

static bool begin(struct accu_result *result, unsigned row)
{
    semantic_reset(&logs[row], FIRST + row);
    if (!semantic_tlb_begin(result))
        return false;
    data_cache_hit_writeback_invalidate(PAGES, ACCU_privilege_pages_BYTES);
    memset(PACKET, 0, sizeof *PACKET);
    PACKET->magic = 0x50564231; /* PVB1 */
    PACKET->version = 1;
    PACKET->id = FIRST + row;
    PACKET->stride = sizeof(struct sample);
    return true;
}

static void finish(struct accu_result *result, unsigned row)
{
    semantic_tlb_end();
    semantic_finish(result, &logs[row]);
    PACKET->log = logs[row];
    PACKET->complete = 1;
    accu_probe_capture(FIRST + row, PACKET,
                       offsetof(struct packet, samples) + PACKET->count * sizeof(struct sample));
}

static uint64_t hi(uint64_t address)
{
    return address & UINT64_C(0xc00000ffffffe000);
}

static void mapping(unsigned slot, uint64_t address, const void *physical, bool cached)
{
    const uint32_t lo = (PhysicalAddr(physical) >> 6) | (cached ? 0x1f : 0x17);
    semantic_tlb_write((struct semantic_tlb_entry){.index = slot, .hi = hi(address),
                                                  .lo0 = lo, .lo1 = lo});
}

static struct semantic_cpu guest(unsigned mode, uint64_t address)
{
    struct semantic_cpu s = semantic_cpu_init();
    s.status = (s.status & ~0x1f8u) | (mode << 3);
    s.gpr[0] = address;
    s.gpr[2] = SEM_SENTINEL;
    return s;
}

static void retain(struct semantic_log *log, unsigned arm, struct semantic_cpu *s,
                   uint64_t address, uint64_t entryhi, unsigned mode, unsigned selector,
                   unsigned exception, uint32_t pc)
{
    const volatile struct semantic_trap *t = semantic_cpu_trap();
    const unsigned before = log->failures;
    semantic_check(log, arm, 0, s->normal, 1);
    semantic_check(log, arm, 1, t->hits, exception != 0);
    if (exception) {
        semantic_check(log, arm, 2, (t->cause >> 2) & 31, exception);
        semantic_check(log, arm, 3, t->cause >> 31, 0);
        semantic_check(log, arm, 4, t->epc, pc);
        semantic_check(log, arm, 5, t->status & 0x1fe, (mode << 3) | 2);
    }
    if (!before && log->failures) {
        log->cause = t->cause;
        log->epc = t->epc;
        log->status = t->status;
        log->badvaddr = t->badvaddr;
    }
    assert(PACKET->count < MAX_SAMPLES);
    struct sample *out = &PACKET->samples[PACKET->count++];
    *out = (struct sample){.address = address, .entryhi = entryhi, .value = s->gpr[2],
                           .status = s->status, .mode = mode, .selector = selector,
                           .expected_exception = exception, .trap = *t};
}

/* The same low address and physical payload distinguish canonicalized user
 * matching from full-width supervisor/kernel matching. Pair the raw-region
 * entry with its canonical-low counterpart; merely seeing a successful load
 * cannot tell which address the TLB actually compared. */
static void upper_matching(struct accu_result *result)
{
    if (!begin(result, 0))
        return;
    struct semantic_log *l = &logs[0];
    static const uint32_t upper[] = {0, 1, 0x100, 0x20000000, 0x40000000,
                                     0xffffffff, 0x12345678};
    volatile uint32_t *data = UncachedAddr(PAGES);
    data[0] = TAG;
    data[1] = ~TAG;
    mapping(30, ENTRY, (void *)SEM_CODE, true);
    unsigned arm = 0;
    for (unsigned mode = 0; mode < 4; ++mode)
        for (unsigned u = 0; u < sizeof upper / sizeof *upper; ++u)
            for (unsigned canonical = 0; canonical < 2; ++canonical, ++arm) {
                const uint64_t address = (uint64_t)upper[u] << 32 | DATA;
                const uint64_t mapped = canonical ? DATA : address;
                mapping(11, mapped, PAGES, false);
                struct semantic_cpu s = guest(mode, address);
                const bool user = mode >= 2;
                const bool matched = hi(user ? DATA : address) == hi(mapped);
                const uint32_t code[] = {SEM_I(0x23, 8, 10, 0)};
                semantic_cpu_run_mapped(&s, code, 1, ENTRY);
                retain(l, arm, &s, address, hi(mapped), mode, canonical,
                       matched ? 8 : 2, matched ? ENTRY + 4 : ENTRY);
                semantic_check(l, arm, 6, s.gpr[2], matched ? TAG : SEM_SENTINEL);
                semantic_check(l, arm, 7, data[0], TAG);
                semantic_check(l, arm, 8, data[1], (uint32_t)~TAG);
            }
    finish(result, 0);
}

/* On user32 faults the BadVAddr latch retains bits 61:40 and 31:0,
 * while the VPN fields derive from sign-extended low32. Seed both page-table
 * bases, then check their retained high fields as well as the fault VPN.
 * Aligned TLB misses and misaligned accesses must leave source/destination
 * memory and the load's destination sentinel untouched. */
static void user_fault_fields(struct accu_result *result)
{
    if (!begin(result, 1))
        return;
    struct semantic_log *l = &logs[1];
    static const uint32_t upper[] = {0, 1, 0x100, 0x20000000, 0x40000000,
                                     0x80000000, 0xffffffff, 0x12345678};
    volatile uint32_t *guard = UncachedAddr(PAGES);
    for (unsigned i = 0; i < 16; ++i)
        guard[i] = TAG ^ (i * 0x01010101u);
    mapping(30, ENTRY, (void *)SEM_CODE, true);
    unsigned arm = 0;
    for (unsigned u = 0; u < sizeof upper / sizeof *upper; ++u)
        for (unsigned store = 0; store < 2; ++store)
            for (unsigned misaligned = 0; misaligned < 2; ++misaligned, ++arm) {
                const uint64_t address = (uint64_t)upper[u] << 32 | (DATA + misaligned);
                const uint64_t canonical = (int64_t)(int32_t)address;
                const uint64_t seed = UINT64_C(0x1234567800000000);
                __asm__ volatile("dmtc0 %0,$20; nop; nop; nop; dmtc0 %0,$4; nop; nop; nop"
                                 :: "r"(seed) : "memory");
                uint64_t old_context, old_xcontext;
                __asm__ volatile("dmfc0 %0,$4; dmfc0 %1,$20"
                                 : "=r"(old_context), "=r"(old_xcontext));
                struct semantic_cpu s = guest(2, address);
                const uint32_t code[] = {SEM_I(store ? 0x2b : 0x23, 8, 10, 0)};
                const unsigned exception = (misaligned ? 4 : 2) + store;
                semantic_cpu_run_mapped(&s, code, 1, ENTRY);
                retain(l, arm, &s, address, 0, 2, store * 2 + misaligned, exception, ENTRY);
                const volatile struct semantic_trap *t = semantic_cpu_trap();
                semantic_check(l, arm, 6, t->badvaddr, address & UINT64_C(0x3fffff00ffffffff));
                semantic_check(l, arm, 7, t->context,
                               (old_context & ~UINT64_C(0x7fffff)) | ((canonical >> 9) & 0x7ffff0));
                semantic_check(l, arm, 8, t->xcontext,
                               (old_xcontext & ~UINT64_C(0x1ffffffff)) |
                               ((canonical >> 9) & 0x7ffffff0) | ((canonical >> 62) << 31));
                semantic_check(l, arm, 9, t->entryhi & UINT64_C(0xc00000ffffffe000), hi(canonical));
                semantic_check(l, arm, 10, s.gpr[2], SEM_SENTINEL);
                for (unsigned i = 0; i < 16; ++i)
                    semantic_check(l, arm, 16 + i, guard[i], TAG ^ (i * 0x01010101u));
            }
    finish(result, 1);
}

/* A JR carries all 64 target bits even with KX clear. Install only the matching
 * full-width entry. A distinct marker and checked no-fault return prove the
 * target executed rather than an accidental canonical-low alias. */
static void noncanonical_fetch(struct accu_result *result)
{
    if (!begin(result, 2))
        return;
    struct semantic_log *l = &logs[2];
    uint32_t image[1024] = {SEM_I(13, 0, 10, 0x123), SEM_R(15, 0, 0, 0, 8), 0};
    uint32_t *const code_page = PAGES + 0x1000 / 4;
    accu_install_code(code_page, image, sizeof image);
    unsigned arm = 0;
    for (unsigned cached = 0; cached < 2; ++cached)
        for (unsigned kx = 0; kx < 2; ++kx)
            for (unsigned upper = 1; upper <= 2; ++upper, ++arm) {
                const uint64_t address = (uint64_t)upper << 32 | FETCH;
                mapping(11, address, code_page, cached);
                inst_cache_hit_invalidate(code_page, sizeof image);
                struct semantic_cpu s = guest(0, address);
                s.status |= kx << 7;
                const uint32_t code[] = {SEM_R(8, 0, 0, 0, 8), 0};
                semantic_cpu_run(&s, code, 2);
                retain(l, arm, &s, address, hi(address), 0, cached * 2 + kx, 0, 0);
                semantic_check(l, arm, 6, s.gpr[2], 0x123);
                semantic_check(l, arm, 7, s.status & 0x80, kx << 7);
                volatile const uint32_t *ram = UncachedAddr(code_page);
                for (unsigned i = 0; i < 1024; ++i)
                    semantic_check(l, arm, 16 + i, ram[i], image[i]);
            }
    finish(result, 2);
}

void accu_privilege_bits_emit(unsigned id, const struct accu_result *r, struct text_chunk *c,
                              accu_text_line emit)
{
    if (r->kind != ACCU_SKIPPED && r->kind != ACCU_PENDING && id >= FIRST && id < FIRST + ROWS)
        semantic_emit(id, &logs[id - FIRST], c, emit);
}

ACCU_TEST_TABLE(accu_privilege_bits_tests) = {
    {2244, "cpu.privilege32.upper-bit-tlb-matching", upper_matching,
     .emit = accu_privilege_bits_emit, .flags = ACCU_TEST_QUIET},
    {2245, "cpu.user32.fault-address-fields", user_fault_fields,
     .emit = accu_privilege_bits_emit, .flags = ACCU_TEST_QUIET},
    {2246, "cpu.kernel32.noncanonical-fetch", noncanonical_fetch,
     .emit = accu_privilege_bits_emit, .flags = ACCU_TEST_QUIET},
    {0},
};
