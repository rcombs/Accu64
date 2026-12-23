#include "nested_likely_lld_layout.h"

enum {
    NLL_ID = 1591, NLL_MAGIC = 0x4e4c4c31,
    NLL_MISALIGNED = 0, NLL_ALIGNED, NLL_NOP, NLL_ANNULLED, NLL_BYPASSED, NLL_MODES,
    NLL_IDLE = 0, NLL_MASKED, NLL_PENDING, NLL_LEVELS,
    NLL_PER_VISIT = 8 * NLL_MODES * NLL_LEVELS, NLL_ROWS = 2 * NLL_PER_VISIT,
};

#define NLL_BAD_ADDRESS UINT64_C(0xfffffffffffffb34)
#define NLL_BACKING_WORD UINT64_C(0xa619fd4e52ce804b)
#define NLL_GUARD_WORD UINT64_C(0x735ae1862fd0b94c)

struct nll_frame {
    uint64_t epc, bad;
    uint32_t cause, status, mi, vector;
};
struct nll_live {
    struct nll_frame seed, pre, post;
    uint64_t value, backing, guard;
    uint32_t path, returned;
};
struct nll_row {
    uint32_t visit, mode, rt31, exl, seed_bd, level, flags, fault_pc;
    struct nll_live state;
};
struct nll_packet {
    uint32_t magic, version, count, complete, flags, stride;
    uint32_t code, seed, phase, bypass, bgtz, beql, slot;
    uint32_t vector[3][2], status, epc, mask, mi;
    uint32_t status_after, epc_after, mask_after, mi_after, elapsed;
    struct translation translation;
    uint32_t vector_after[3][2];
    struct nll_row rows[NLL_ROWS];
};

#define nll_report (*(struct nll_packet *)ACCU_SCRATCH(probe_packet))
#define NLL_LIVE_STATE (*(struct nll_live *)ACCU_SCRATCH(jr_sc_ip2_live))
ACCU_SCRATCH_CHECK(jr_sc_ip2_live, NLL_LIVE_SIZE, 16);
_Static_assert(sizeof(struct nll_frame) == 32 &&
               offsetof(struct nll_live, seed) == NLL_SEED &&
               offsetof(struct nll_live, pre) == NLL_PRE &&
               offsetof(struct nll_live, post) == NLL_POST &&
               offsetof(struct nll_live, value) == NLL_VALUE &&
               offsetof(struct nll_live, backing) == NLL_BACKING &&
               offsetof(struct nll_live, guard) == NLL_GUARD &&
               offsetof(struct nll_live, path) == NLL_PATH &&
               offsetof(struct nll_live, returned) == NLL_RETURNED &&
               sizeof NLL_LIVE_STATE == NLL_LIVE_SIZE &&
               offsetof(struct nll_packet, rows) == 160 && sizeof(struct nll_row) == 160 &&
               sizeof nll_report <= ACCU_probe_packet_BYTES, "NLL1 packet and installed state");

extern const uint32_t accu_nll_code[], accu_nll_end[], accu_nll_seed[], accu_nll_phase[];
extern const uint32_t accu_nll_bypass[], accu_nll_bgtz[], accu_nll_beql[], accu_nll_slot[];
extern const uint32_t accu_nll_refill[], accu_nll_extended[], accu_nll_general[];

static inline uint32_t nll_pc(const uint32_t *symbol)
{
    return ACCU_SCRATCH_BASE + JSI_CODE_OFFSET + 4 * (symbol - accu_nll_code);
}

static inline uint64_t nll_epc(uint32_t pc_value)
{
    return (uint64_t)(int64_t)(int32_t)pc_value;
}

JSI_CODE static void nll_install(bool rt31, bool seed_bd, bool nop)
{
    void *const code = ACCU_SCRATCH(jr_sc_ip2_code);
    const size_t bytes = 4 * (accu_nll_end - accu_nll_code);
    accu_install_code(code, accu_nll_code, bytes);
    volatile uint32_t *const ram = UncachedAddr(code);
    if (rt31)
        ram[accu_nll_bgtz - accu_nll_code] = *accu_nll_bgtz | (31u << 16);
    if (seed_bd) {
        /* Reuse the branch's target from the previous instruction PC. */
        ram[accu_nll_seed - accu_nll_code] = 0x10000000u | (uint16_t)(accu_nll_seed[1] + 1);
        ram[accu_nll_seed - accu_nll_code + 1] = *accu_nll_seed;
    }
    if (nop)
        ram[accu_nll_slot - accu_nll_code] = 0;
    sync_bus();
    inst_cache_hit_invalidate(code, bytes);
}

JSI_CODE static void nll_irq(bool pending)
{
    sp[4] = pending ? SP_WSTATUS_SET_INTR : SP_WSTATUS_CLEAR_INTR;
    sync_bus();
}

/* A likely branch can annul its delay slot. Use the saved exception state and the
 * effect of the linked load to distinguish a skipped slot from an executed one. */
JSI_CODE static unsigned nll_score(struct nll_row *row, uint32_t status)
{
    const struct nll_live *s = &row->state;
    const struct nll_frame *seed = &s->seed, *pre = &s->pre, *post = &s->post;
    const uint32_t seeded = (row->seed_bd ? BD : 0) | 0x24;
    const uint32_t ip2 = row->level == NLL_PENDING ? IP2 : 0;
    const uint32_t latched = row->level != NLL_IDLE ? SP_IRQ : 0;
    const uint64_t seeded_epc = nll_epc(nll_report.seed);
    const bool fault = row->mode == NLL_MISALIGNED;

    unsigned flags = 0;

    if (seed->vector != 3 || seed->epc != seeded_epc || seed->status != (status | 2u) ||
        (seed->cause & (BD | 0x7c)) != seeded || pre->vector ||
        pre->epc != (row->exl ? seeded_epc : nll_epc(nll_report.phase)) ||
        pre->status != (status | (row->exl ? 2u : 0)) || (pre->cause & (BD | 0x7c)) != seeded ||
        seed->bad != NLL_PRIME_BAD || pre->bad != seed->bad)
        flags |= BAD_FRAME;

    if (fault) {
        /* VR4300 §6.4.11 and Figure 6-15 describe EPC/BD retention under
           EXL. The nested case's actual fault site is recovered only
           when the CPU records a new EPC. */
        if (post->vector && !row->exl)
            row->fault_pc = (uint32_t)post->epc + ((post->cause & BD) ? 4 : 0);
        if (post->vector != 3 || post->status != (status | 2u) ||
            post->epc != (row->exl ? seeded_epc : nll_epc(nll_report.beql)) ||
            (post->cause & (BD | 0x7c)) != ((row->exl && !row->seed_bd ? 0 : BD) | 0x10u) ||
            post->bad != NLL_BAD_ADDRESS || (!row->exl && row->fault_pc != nll_report.slot) || s->path)
            flags |= BAD_FRAME;
    } else {
        unsigned landing = NLL_SECOND_TARGET;

        if (row->mode == NLL_ANNULLED)
            landing = NLL_FALLTHROUGH;
        if (row->mode == NLL_BYPASSED)
            landing = NLL_BYPASS_TARGET;
        if (post->vector || post->epc != pre->epc || post->bad != pre->bad ||
            post->status != pre->status || (post->cause & (BD | 0x7c)) != seeded || s->path != landing)
            flags |= BAD_FRAME;
    }
    if (!s->returned || s->value != (row->mode == NLL_ALIGNED ? NLL_BACKING_WORD : NLL_GUARD_WORD) ||
        s->guard != NLL_GUARD_WORD || s->backing != NLL_BACKING_WORD)
        flags |= BAD_MEMORY;

    if ((seed->mi & SP_IRQ) != latched || (pre->mi & SP_IRQ) != latched ||
        (post->mi & SP_IRQ) != latched || (seed->cause & IP2) != ip2 ||
        (pre->cause & IP2) != ip2 || (post->cause & IP2) != ip2)
        flags |= BAD_LEVEL;
    return flags;
}

JSI_CODE static void nll_restore(void)
{
    for (unsigned i = 0; i < 3; ++i) {
        write_vector(i, nll_report.vector[i][0], nll_report.vector[i][1]);
        nll_report.vector_after[i][0] = vector(i)[0];
        nll_report.vector_after[i][1] = vector(i)[1];
    }
    const struct translation *const saved = &nll_report.translation;
    __asm__ volatile("dmtc0 %0,$20; dmtc0 %1,$4; dmtc0 %2,$10; mtc0 %3,$14; nop; nop; nop"
                     :: "r"(saved->xcontext), "r"(saved->context), "r"(saved->hi), "r"(nll_report.epc)
                     : "memory");
    accu_probe_restore_sp_video();
    nll_irq(nll_report.mi & SP_IRQ);
    set_mask(nll_report.mask);
    nll_report.mi_after = *mi;
    nll_report.mask_after = *mask;
    nll_report.epc_after = read_epc();
    set_status(nll_report.status);
    nll_report.status_after = C0_STATUS();

    const struct translation after = read_translation();
    /* Exception-owned VPN and region bits in Context/XContext are read-only. */
    if (after.hi != saved->hi ||
        ((after.context ^ saved->context) & ~UINT64_C(0x7fffff)) ||
        ((after.xcontext ^ saved->xcontext) & ~UINT64_C(0x1ffffffff)) ||
        nll_report.status != nll_report.status_after || nll_report.epc != nll_report.epc_after ||
        nll_report.mask != nll_report.mask_after || ((nll_report.mi ^ nll_report.mi_after) & SP_IRQ) ||
        memcmp(nll_report.vector, nll_report.vector_after, sizeof nll_report.vector))
        nll_report.flags |= BAD_RESTORE;
}

JSI_CODE static void nll_publish(struct accu_result *result)
{
    if (nll_report.complete != nll_report.count)
        nll_report.flags |= BAD_SETUP;
    const size_t bytes = offsetof(struct nll_packet, rows) + nll_report.complete * sizeof(struct nll_row);
    data_cache_hit_writeback(&nll_report, bytes);
    accu_probe_capture(NLL_ID, &nll_report, bytes);
    if (!nll_report.flags)
        accu_record_handled_exception(); /* Even non-faulting arms verify an AdEL primer. */
    if (result->kind != ACCU_FAULT)
        accu_exact(result, nll_report.flags, 0);
}

JSI_CODE static void nll_test(struct accu_result *result)
{
    const uint32_t start = TICKS_READ();
    memset(&nll_report, 0, offsetof(struct nll_packet, rows));
    nll_report.magic = NLL_MAGIC;
    nll_report.version = 1;
    nll_report.count = NLL_ROWS;
    nll_report.stride = sizeof(struct nll_row);
    nll_report.code = nll_pc(accu_nll_code);
    nll_report.seed = nll_pc(accu_nll_seed);
    nll_report.phase = nll_pc(accu_nll_phase);
    nll_report.bypass = nll_pc(accu_nll_bypass);
    nll_report.bgtz = nll_pc(accu_nll_bgtz);
    nll_report.beql = nll_pc(accu_nll_beql);
    nll_report.slot = nll_pc(accu_nll_slot);
    nll_report.status = C0_STATUS();
    nll_report.epc = read_epc();
    nll_report.mask = *mask;
    nll_report.mi = *mi;
    nll_report.translation = read_translation();

    for (unsigned i = 0; i < 3; ++i) {
        nll_report.vector[i][0] = vector(i)[0];
        nll_report.vector[i][1] = vector(i)[1];
    }
    if ((nll_report.status & 0x40001eu) || 4 * (accu_nll_end - accu_nll_code) > JSI_CODE_BYTES) {
        nll_publish(result);
        return;
    }
    if (!accu_probe_claim_sp_video(result))
        return;
    accu_on_cleanup(nll_restore);
    accu_after_cleanup(nll_publish);

    const uint32_t status = nll_report.status & ~0xffe1u;
    set_status(status);
    const uint32_t *const entries[] = {accu_nll_refill, accu_nll_extended, accu_nll_general};
    for (unsigned i = 0; i < 3; ++i)
        write_vector(i, 0x08000000u | ((nll_pc(entries[i]) >> 2) & 0x03ffffffu), 0);

    unsigned installed = UINT32_MAX;
    void (*const run)(struct nll_live *, uintptr_t, unsigned) = (void *)ACCU_SCRATCH(jr_sc_ip2_code);
    for (unsigned visit = 0; visit < 2; ++visit)
        for (unsigned i = 0; i < NLL_PER_VISIT; ++i) {
            unsigned index = visit ? NLL_PER_VISIT - 1 - i : i;
            const unsigned mode = index % NLL_MODES;
            const unsigned level = index / NLL_MODES % NLL_LEVELS;
            index /= NLL_MODES * NLL_LEVELS;
            const bool exl = index & 1, seed_bd = index & 2, rt31 = index & 4;
            const unsigned program = (index & 6) | (mode == NLL_NOP);
            if (program != installed) {
                nll_install(rt31, seed_bd, mode == NLL_NOP);
                installed = program;
            }
            set_mask(level == NLL_MASKED ? 0 : SP_IRQ);
            nll_irq(level != NLL_IDLE);
            memset(&NLL_LIVE_STATE, 0, sizeof NLL_LIVE_STATE);
            NLL_LIVE_STATE.backing = NLL_BACKING_WORD;
            NLL_LIVE_STATE.guard = NLL_GUARD_WORD;
            const uintptr_t target = mode == NLL_ALIGNED ? (uintptr_t)&NLL_LIVE_STATE.backing : (uintptr_t)NLL_BAD_ADDRESS;
            run(&NLL_LIVE_STATE, target, (exl ? NLL_EXL : 0) | (mode == NLL_ANNULLED ? NLL_ANNUL : 0) |
                                 (mode == NLL_BYPASSED ? NLL_BYPASS : 0));
            struct nll_row *const row = &nll_report.rows[nll_report.complete++];
            *row = (struct nll_row){
                .visit = visit, .mode = mode, .rt31 = rt31, .exl = exl, .seed_bd = seed_bd,
                .level = level, .state = NLL_LIVE_STATE,
            };
            row->flags = nll_score(row, status);
            nll_report.flags |= row->flags;
        }
    nll_report.elapsed = TICKS_READ() - start;
}
