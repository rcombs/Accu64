#include "rdp_staggered_clock_layout.h"

#define STAGGER_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.4.rdp_stagger_clock")))

enum { STAGGER_HALTED, STAGGER_SHAM, STAGGER_OBSERVER, STAGGER_MODES };

enum {
    STAGGER_MAGIC = 0x52534331, /* RSC1 */
    STAGGER_BYTES = 8192, STAGGER_PAGE = 2048, STAGGER_GUARD = 0x94c81be7,
    STAGGER_PHASES = 4, STAGGER_DIRECTIONS = 2, STAGGER_VISITS = 2,
    STAGGER_ROWS = STAGGER_MODES * STAGGER_PHASES * STAGGER_DIRECTIONS,
    STAGGER_BAD_SETUP = 1, STAGGER_BAD_BEAM = 2, STAGGER_BAD_END = 4,
    STAGGER_BAD_SP = 8, STAGGER_BAD_DPC = 16, STAGGER_BAD_GUARDS = 32,
};

struct stagger_sample { uint32_t lo, value, hi; };
struct stagger_cut {
    struct stagger_sample request, before, current, mi, after;
};
struct stagger_plan {
    uint32_t release, end, shift, rsp_first;
    uint32_t epoch, beam_lo, beam_before, beam_after;
    struct stagger_sample run, offer, echo;
    struct stagger_cut cuts[STAGGER_SLOTS];
    uint32_t request_masks[STAGGER_SLOTS];
};
struct stagger_row {
    uint32_t sequence, flags, visit, mode, phase, rsp_first;
    uint32_t dp_before, sp_before, mi_before, refresh_before, ai_before, pi_si_before;
    uint32_t end, current, status, mi, ack, sp, sp_pc, refresh, beam, command_hash, guard;
    struct stagger_plan plan;
    uint32_t rsp_values[STAGGER_SLOTS];
};
struct rdp_stagger_report {
    uint32_t magic, version, count, complete, flags, stride;
    uint32_t start, end, bytes, page, scan, code, cpu_tap, rsp_tap, hash;
    uint32_t vi[VI_REGS];
    struct stagger_row rows[STAGGER_VISITS][STAGGER_ROWS];
};

#define stagger_report (*(struct rdp_stagger_report *)r0e_report)
#define stagger_live (*(struct stagger_plan *)ACCU_SCRATCH(rdp_stagger_plan))
ACCU_SCRATCH_CHECK(rdp_stagger_plan, (STAGGER_PLAN_BYTES + 15) & ~15, 16);
ACCU_SCRATCH_BEFORE(rdp_0e_code, rdp_stagger_plan);

#define STAGGER_OFFSET(type, field, offset) \
    _Static_assert(offsetof(struct type, field) == offset, "Stagger assembly layout")
STAGGER_OFFSET(stagger_plan, release, STAGGER_RELEASE);
STAGGER_OFFSET(stagger_plan, rsp_first, STAGGER_RSP_FIRST);
STAGGER_OFFSET(stagger_plan, epoch, STAGGER_EPOCH);
STAGGER_OFFSET(stagger_plan, run, STAGGER_RUN);
STAGGER_OFFSET(stagger_plan, offer, STAGGER_OFFER);
STAGGER_OFFSET(stagger_plan, echo, STAGGER_ECHO);
STAGGER_OFFSET(stagger_plan, cuts, STAGGER_READS);
STAGGER_OFFSET(stagger_plan, request_masks, STAGGER_MASK_TABLE);
STAGGER_OFFSET(stagger_cut, current, STAGGER_CURRENT);
STAGGER_OFFSET(stagger_cut, after, STAGGER_AFTER);
STAGGER_OFFSET(rdp_stagger_report, rows, 116);
_Static_assert(sizeof(struct stagger_cut) == STAGGER_SAMPLE_BYTES &&
               sizeof(struct stagger_plan) == STAGGER_PLAN_BYTES &&
               sizeof(struct stagger_row) == 1248 &&
               R0E_PACKET_OFFSET + sizeof stagger_report <= ACCU_probe_packet_BYTES &&
               STAGGER_BYTES + 8 <= sizeof arena.upper, "Staggered probe layout");
_Static_assert(STAGGER_REQUEST_BITS == (SP_WSTATUS_SET_SIG0 | SP_WSTATUS_CLEAR_SIG1) &&
               STAGGER_REPLY_BITS == (SP_WSTATUS_CLEAR_SIG0 | SP_WSTATUS_SET_SIG1) &&
               STAGGER_REQUEST_SIG == SP_STATUS_SIG0 &&
               STAGGER_REPLY_SIG == SP_STATUS_SIG1 &&
               (1u << STAGGER_INDEX_SHIFT) == SP_STATUS_SIG2, "SP rendezvous bits");

extern const uint32_t accu_rdp_stagger_cpu[], accu_rdp_stagger_cpu_end[], accu_rdp_stagger_current[];
extern const uint32_t accu_rdp_stagger_rsp[], accu_rdp_stagger_rsp_end[], accu_rdp_stagger_rsp_tap[];

STAGGER_CODE static void stagger_prepare_rsp(unsigned mode)
{
    volatile uint32_t *const status = SP_STATUS;
    *status = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR |
              SP_WSTATUS_CLEAR_SSTEP | SP_WSTATUS_CLEAR_INTR_BREAK |
              SP_WSTATUS_CLEAR_SIG0 | SP_WSTATUS_CLEAR_SIG1;
    volatile uint32_t *const imem = (void *)0xa4001000;
    volatile uint32_t *const samples = (void *)(0xa4000000 + STAGGER_RSP_DATA);
    const unsigned words = accu_rdp_stagger_rsp_end - accu_rdp_stagger_rsp;
    for (unsigned i = 0; i < words; ++i)
        imem[i] = accu_rdp_stagger_rsp[i];
    if (mode != STAGGER_OBSERVER)
        imem[accu_rdp_stagger_rsp_tap - accu_rdp_stagger_rsp] = 0x34080000 | STAGGER_SHAM_WORD;
    for (unsigned i = 0; i < STAGGER_SLOTS; ++i)
        samples[i] = STAGGER_UNWRITTEN;
    *SP_PC = 0;
    sync_bus();
}

STAGGER_CODE static unsigned stagger_verify(const struct stagger_row *r)
{
    unsigned flags = 0;
    const bool running = r->mode != STAGGER_HALTED;
    const uint32_t start = stagger_report.start, end = stagger_report.end;
    if (r->plan.echo.value != end || r->end != end)
        flags |= STAGGER_BAD_END;
    if (r->current != end || r->status & (BUSY | FREEZE) ||
        !(r->mi & MI_DP) || r->ack & MI_DP)
        flags |= STAGGER_BAD_DPC;
    if ((r->sp & 0xf) != (running ? 3u : 1u) || (r->mi | r->ack) & 1 ||
        !(r->refresh_before & 0xff) || !(r->refresh & 0xff) ||
        r->ai_before || r->pi_si_before)
        flags |= STAGGER_BAD_SETUP;
    if (r->guard != STAGGER_GUARD || r->command_hash != stagger_report.hash)
        flags |= STAGGER_BAD_GUARDS;
    uint32_t last_rsp = 0, last_cpu = 0;
    for (unsigned i = 0; i < STAGGER_SLOTS; ++i) {
        const struct stagger_cut *const c = &r->plan.cuts[i];
        const uint32_t rv = r->rsp_values[i];
        if ((c->before.value | c->after.value) & 0xc ||
            (!running && rv != STAGGER_UNWRITTEN) ||
            (r->mode == STAGGER_SHAM && rv != STAGGER_SHAM_WORD) ||
            (r->mode == STAGGER_OBSERVER &&
             (rv < start || rv > end || rv & 7 || rv < last_rsp)))
            flags |= STAGGER_BAD_SP;
        if (c->current.value < start || c->current.value > end ||
            c->current.value & 7 || c->current.value < last_cpu || c->mi.value & 1)
            flags |= STAGGER_BAD_DPC;
        last_cpu = c->current.value;
        last_rsp = rv;
    }
    return flags;
}

STAGGER_CODE static bool stagger_trial(struct stagger_row *r)
{
    const volatile uint32_t *const ri_refresh = (void *)0xa4700010;
    const volatile uint32_t *const samples = (void *)(0xa4000000 + STAGGER_RSP_DATA);
    const volatile uint32_t *const backing = UncachedAddr(arena.upper);
    if (!quiet())
        return false;
    stagger_prepare_rsp(r->mode);
    dp[STATUS] = 0x15;
    ack_dp();
    r->dp_before = dp[STATUS];
    r->sp_before = *sp;
    r->mi_before = *mi;
    r->refresh_before = *ri_refresh;
    r->ai_before = ai[1];
    r->pi_si_before = (*pi & 3) | ((*si & 3) << 16);
    dp[START] = stagger_report.start;
    sync_bus();
    memset(&stagger_live, 0, sizeof stagger_live);
    stagger_live.release = r->mode == STAGGER_HALTED ? SP_WSTATUS_SET_HALT : SP_WSTATUS_CLEAR_HALT;
    stagger_live.end = stagger_report.end;
    stagger_live.shift = r->phase * 64;
    stagger_live.rsp_first = r->rsp_first;
    for (unsigned i = 0; i < STAGGER_SLOTS; ++i) {
        uint32_t mask = STAGGER_REQUEST_BITS;
        for (unsigned bit = 0; bit < 4; ++bit)
            mask |= SP_WSTATUS_CLEAR_SIG2 << (2 * bit + ((i >> bit) & 1));
        stagger_live.request_masks[i] = mask;
    }
    const bool aligned = ((bool (*)(struct stagger_plan *))ACCU_SCRATCH(rdp_0e_code))(&stagger_live);
    r->plan = stagger_live;
    if (!aligned) {
        r->flags = STAGGER_BAD_BEAM;
        return false;
    }
    const uint32_t begin = TICKS_READ();
    while (!(*mi & MI_DP) && TICKS_READ() - begin < LIMIT) {}
    r->end = dp[END];
    r->current = dp[CURRENT];
    r->status = dp[STATUS];
    r->mi = *mi;
    ack_dp();
    r->ack = *mi;
    r->sp = *sp;
    r->sp_pc = *SP_PC;
    /* A late worker remains part of the packet. Park it after the timed
       observations so subsequent fresh visits can still run. */
    *SP_STATUS = SP_WSTATUS_SET_HALT;
    sync_bus();
    r->beam = vi[4];
    r->refresh = *ri_refresh;
    for (unsigned i = 0; i < STAGGER_SLOTS; ++i)
        r->rsp_values[i] = samples[i];
    r->command_hash = hash((const volatile uint16_t *)backing, STAGGER_BYTES / 2);
    r->guard = backing[STAGGER_BYTES / 4];
    r->flags = stagger_verify(r);
    return true;
}

STAGGER_CODE static void rdp_stagger_clock_scope(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result) || !accu_probe_claim_ai_video(result))
        return;
    FIXTURE_CLEAR(PROBE_WORKSPACE);
    memset(&stagger_report, 0, sizeof stagger_report);
    stagger_report.magic = STAGGER_MAGIC;
    stagger_report.version = 2;
    stagger_report.count = STAGGER_VISITS * STAGGER_ROWS;
    stagger_report.stride = sizeof(struct stagger_row);
    stagger_report.start = PhysicalAddr(arena.upper);
    stagger_report.end = stagger_report.start + STAGGER_BYTES;
    stagger_report.bytes = STAGGER_BYTES;
    stagger_report.page = stagger_report.start + STAGGER_PAGE;
    report.scan = stagger_report.scan = PhysicalAddr(arena.scan);
    stagger_report.code = (uintptr_t)ACCU_SCRATCH(rdp_0e_code);
    stagger_report.cpu_tap = stagger_report.code + 4 * (accu_rdp_stagger_current - accu_rdp_stagger_cpu) + 4;
    stagger_report.rsp_tap = 4 * (accu_rdp_stagger_rsp_tap - accu_rdp_stagger_rsp);
    const size_t bytes = 4 * (accu_rdp_stagger_cpu_end - accu_rdp_stagger_cpu);
    disable_interrupts();
    if (bytes > ACCU_rdp_0e_code_BYTES || stagger_report.start & (STAGGER_PAGE - 1) ||
        !prepare_ai() || !quiet() || !configure_video()) {
        stagger_report.flags = STAGGER_BAD_SETUP;
        goto export;
    }
    vi[9] = H_VISIBLE;
    sync_bus();
    if (!wait_line(522) || !wait_line(0)) {
        stagger_report.flags = STAGGER_BAD_BEAM;
        goto export;
    }
    for (unsigned i = 0; i < VI_REGS; ++i)
        stagger_report.vi[i] = vi[i];

    arena.upper[STAGGER_BYTES / 4 - 2] = 0xe9000000;
    arena.upper[STAGGER_BYTES / 4] = STAGGER_GUARD;
    data_cache_hit_writeback(arena.upper, STAGGER_BYTES + 8);
    stagger_report.hash = hash(UncachedAddr(arena.upper), STAGGER_BYTES / 2);
    accu_install_code(ACCU_SCRATCH(rdp_0e_code), accu_rdp_stagger_cpu, bytes);
    for (unsigned v = 0; v < STAGGER_VISITS; ++v) {
        for (unsigned i = 0; i < STAGGER_ROWS; ++i) {
            const unsigned key = v ? STAGGER_ROWS - i - 1 : i;
            struct stagger_row *const r = &stagger_report.rows[v][key];
            r->visit = v;
            r->mode = key % STAGGER_MODES;
            r->phase = key / STAGGER_MODES % STAGGER_PHASES;
            r->rsp_first = key / (STAGGER_MODES * STAGGER_PHASES);
            if (!stagger_trial(r)) {
                stagger_report.flags |= r->flags | STAGGER_BAD_SETUP;
                goto export;
            }
            r->sequence = ++stagger_report.complete;
            stagger_report.flags |= r->flags;
        }
    }
export:
    enable_interrupts();
    data_cache_hit_writeback(&stagger_report, sizeof stagger_report);
    accu_probe_capture(PROBE_ID, &stagger_report, sizeof stagger_report);
    accu_exact(result, stagger_report.flags, 0);
}
