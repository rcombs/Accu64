#include "fault.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdp/rdp_test.h"
#include "rdram_grant_order.h"
#include "rdram_parcel_yield_layout.h"
#include "scratch_code.h"
#include "test_policy.h"

#include <rdk.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

enum {
    ID = 4024, MAGIC = 0x52505931, LINE = 192, BEAM_MODE = 0x13016,
    PAGE_A = 0x1d0000, PAGE_B = 0x1d0800, OLD_LIST = 0x1d1080,
    OWNER_ROW = 0x1d2800, SEAM = 512, SHORT_BYTES = 768,
    OLD_LIST_BYTES = 896, PRIME = 0x1d1040,
    SP_TAG = 0x2c0, DPC_TAG = 0x100, CPU_TAG = 0x280,
    SP_DATA = PGO_SP_OWNER_DEST, OWNER_LOCAL = PGO_SP_BLOCK_DATA,
    DELAY = 0x10, LOCAL_PRE_END = 0x110, LOCAL_PRE_STATUS = 0x114,
    LOCAL_POST_STATUS = 0x118, LOCAL_TAP_STATUS = 0x11c, LOCAL_TAP_END = 0x120, LOCAL_POST_END = 0x124,
    PI_DEST = 0x1d4080, PI_BYTES = 128, MAX_ROWS = 915, TIMEOUT = 20000,
};
enum { EMPTY, SP_SHORT, SP_LONG, DPC_OWNER, OUT_LONG, PI_OWNER, PI_SHAM };
enum { TAP_NONE, BEFORE_SEAM, AT_SEAM, AFTER_SEAM, LATER, TAIL, SP_FOLLOWER, DPC_CURSOR, OWNER_CURSOR, PI_WORD };
enum { BOTH, SP_ONLY, DPC_ONLY, NEITHER };
enum { BAD_SETUP = 1, BAD_CLOCK = 2, BAD_WORD = 4, BAD_SP = 8, BAD_DP = 16, BAD_ACK = 32, BAD_TIMING = 64 };
enum { MI_SP = 1, MI_PI = 16, ENGINE_BUSY = 0x740, RI_ENABLE = 0x20000 };
#define OLD UINT32_C(0x69784219)
#define NEW_OWNER UINT32_C(0x573f1000)
#define PRIME_VALUE UINT32_C(0x37fd549b)
#define DEMAND UINT32_C(0xab421cd3)
#define TAG_HI UINT32_C(0xb921af64)
#define TAG_LO UINT32_C(0x392ed5c8)

static volatile uint32_t *const sp = (void *)0xa4040000u;
static volatile uint32_t *const dp = (void *)0xa4100000u;
static volatile uint32_t *const vi = (void *)0xa4400000u;
static volatile uint32_t *const imem = (void *)0xa4001000u;
static volatile uint32_t *const dmem = (void *)0xa4000000u;
static volatile const uint32_t *const mi = (void *)0xa4300008u;
static volatile uint32_t *const mi_mask = (void *)0xa430000cu;
static volatile const uint32_t *const ri = (void *)0xa4700010u;
static volatile uint32_t *const pi = (void *)0xa4600000u;
static volatile uint32_t *const sp_pc = (void *)0xa4080000u;

extern const uint32_t yield_template_row_cpu[], yield_template_row_cpu_load[], yield_template_row_inc_end[];
extern const uint32_t yield_template_row_inc_dispatch[], yield_template_row_inc_worker[], yield_template_row_inc_save_site[];
extern const uint32_t yield_template_row_inc_save[], yield_template_row_inc_poll[], yield_template_row_inc_poll_hook[];
extern const uint32_t yield_template_row_inc_owner_length[], yield_template_row_inc_owner_offer[];
extern const uint32_t yield_template_first_rsp[], yield_template_first_rsp_end[], yield_template_first_rsp_offer[];
extern const uint32_t yield_template_first_rsp_before[], yield_template_first_rsp_read[], yield_template_first_rsp_marker[], yield_template_first_rsp_drain[];
extern const uint32_t yield_observer[], yield_observer_end[], yield_poll_return[], yield_save[], yield_save_return[];
extern const uint32_t yield_pi_offer[], yield_pi_write[], yield_pi_release[], yield_pi_release_return[];
extern const uint32_t yield_template_row_inc_release[], yield_template_row_inc_gate[];
extern const uint32_t yield_template_row_cpu_after_demand[];
extern const uint32_t yield_pi_delay[], yield_pi_witness[], yield_pi_witness_return[];

struct stamp { uint32_t lo, hi; };
struct worker_plan {
    uint32_t mode, end, target, prime, age, retouch, checkpoint;
    uint32_t owner_bytes, owner_end, next_start;
};
struct clock {
    uint32_t epoch, release, sp_done, dp_offer, dp_done, current, sp_status, dp_status;
    struct stamp demand;
    uint32_t result, prime, timeout;
    struct stamp owner;
    uint32_t marker_prev;
    uint32_t dp_offer_hi, dp_negative, sp_negative;
    struct stamp marker;
};
struct arm {
    uint32_t owner, cross, request, outgoing, delay, gate, tap, slots;
};
struct visit {
    struct arm arm;
    uint32_t order, swap, probe, flags, owner_addr, owner_bytes, source, list, target;
    struct clock clock;
    struct stamp beam, fullsync, irq;
    uint32_t beam_before, beam_at, ri_before, ri_after;
    uint32_t pre_end, pre_status, post_status, offer_status, tap_value, tap_status, tap_end;
    uint32_t sp_addr, sp_len, sp_status, dp_end, dp_current, dp_status, raw_mi, ack;
    uint32_t sample_offset, outgoing_word, errors, sp_before, post_end;
    struct stamp pi_irq;
};
struct report {
    uint32_t magic, version, expected, count, flags, profile, stride, code;
    uint32_t read_pc, rsp_offer, rsp_tap, beam_mode, h, v, line, origin, begin, elapsed;
    uint32_t pi_owned, pi_dram, pi_cart, pi_expected[PI_BYTES / 4];
    struct visit row[MAX_ROWS];
};
#define PACKET (*(struct report *)ACCU_SCRATCH(probe_packet))
#define CODE ((uint32_t *)ACCU_SCRATCH(grant_inc_code))
_Static_assert(offsetof(struct worker_plan, owner_bytes) == INC_PLAN_OWNER &&
               offsetof(struct worker_plan, next_start) == INC_PLAN_NEXT &&
               offsetof(struct clock, marker) == RPY_MARKER_LO && offsetof(struct clock, demand) == 32 &&
               offsetof(struct visit, pi_irq) - offsetof(struct visit, clock) == RPY_PI_IRQ_LO &&
               sizeof(struct clock) == 84 && sizeof(struct visit) == 280 &&
               sizeof PACKET <= ACCU_probe_packet_BYTES, "RPY1 clock and packet layout");

static inline volatile uint32_t *ram(uint32_t address)
{
    return (void *)(uintptr_t)(0xa0000000u | address);
}

static bool pi_arm(const struct arm *arm)
{
    return arm->owner == PI_OWNER || arm->owner == PI_SHAM;
}

static bool offers_sp(const struct arm *arm)
{
    return arm->request == BOTH || arm->request == SP_ONLY;
}

static bool offers_dp(const struct arm *arm)
{
    return arm->request == BOTH || arm->request == DPC_ONLY;
}

static void restore(void)
{
    if (PACKET.pi_owned) {
        const uint32_t start = TICKS_READ();
        while ((pi[4] & 3) && TICKS_READ() - start < TIMEOUT) {}
        if (!(pi[4] & 3)) {
            pi[4] = 2;
            pi[0] = PACKET.pi_dram;
            pi[1] = PACKET.pi_cart;
            dma_barrier();
        }
    }
    accu_probe_restore_rdp_sp_video();
}

static uint32_t branch(unsigned from, unsigned to)
{
    return 0x10000000u | ((to - from - 1) & 0xffff);
}

static bool install_cpu(void)
{
    const unsigned prefix = yield_template_row_inc_end - yield_template_row_cpu;
    const unsigned suffix = yield_observer_end - yield_observer;
    if ((prefix + suffix) * 4 > ACCU_grant_inc_code_BYTES)
        return false;
    accu_install_code(CODE, yield_template_row_cpu, prefix * 4);
    accu_install_code(CODE + prefix, yield_observer, suffix * 4);
    volatile uint32_t *const code = UncachedAddr(CODE);
    unsigned from = yield_template_row_inc_dispatch - yield_template_row_cpu;
    code[from] = branch(from, yield_template_row_inc_worker - yield_template_row_cpu);
    from = yield_template_row_inc_save_site - yield_template_row_cpu;
    code[from] = branch(from, prefix + (yield_save - yield_observer));
    from = yield_template_row_inc_poll_hook - yield_template_row_cpu;
    code[from] = branch(from, prefix);
    from = prefix + (yield_poll_return - yield_observer);
    code[from] = branch(from, yield_template_row_inc_poll - yield_template_row_cpu);
    from = prefix + (yield_save_return - yield_observer);
    code[from] = branch(from, yield_template_row_inc_save - yield_template_row_cpu);
    from = prefix + (yield_pi_release_return - yield_observer);
    code[from] = branch(from, yield_template_row_inc_gate - yield_template_row_cpu);
    from = prefix + (yield_pi_witness_return - yield_observer);
    code[from] = branch(from, prefix + (yield_save - yield_observer));
    code[yield_template_row_inc_owner_length - yield_template_row_cpu] = 0x2602ffff;   /* ADDIU v0,s0,-1. */
    dma_barrier();
    inst_cache_hit_invalidate(CODE, (prefix + suffix) * 4);
    return true;
}

static uint32_t sample_instruction(struct visit *v)
{
    /* The seam tags share local offsets on both geometries. Observe just
       one candidate word; readiness latches have their own fixed slots. */
    switch (v->arm.tap) {
    case BEFORE_SEAM:
        v->sample_offset = SEAM - 4;
        break;
    case AT_SEAM:
        v->sample_offset = SEAM;
        break;
    case AFTER_SEAM:
        v->sample_offset = SEAM + 8;
        break;
    case LATER:
        v->sample_offset = SEAM + 128;
        break;
    case TAIL:
        v->sample_offset = v->owner_bytes - 4;
        break;
    case SP_FOLLOWER:
        return 0x8c080000 | SP_DATA;      /* LW t0, SP_DATA(zero). */
    case DPC_CURSOR:
        return 0x40085000;                /* MFC0 t0, DPC_CURRENT. */
    case OWNER_CURSOR:
        return 0x40080800;                /* MFC0 t0, SP_DRAM_ADDR. */
    default:
        return 0x00004025;    /* OR t0,zero,zero. */
    }
    return 0x8c080000 | (OWNER_LOCAL + v->sample_offset);
}

static void seed_pages(void)
{
    for (unsigned swap = 0; swap < 2; ++swap) {
        const uint32_t page = swap ? PAGE_B : PAGE_A;
        *ram(page + CPU_TAG) = DEMAND;
        *ram(page + SP_TAG - 4) = OLD;
        *ram(page + SP_TAG + 8) = OLD;
        volatile uint32_t *const list = ram(page + DPC_TAG);
        list[-1] = OLD;
        list[0] = 0;
        list[1] = 0;
        list[2] = 0xe9000000;
        list[3] = 0;
        list[4] = OLD;
    }
    *ram(PRIME) = PRIME_VALUE;
    for (unsigned i = 0; i < OLD_LIST_BYTES / 4; ++i)
        ram(OLD_LIST)[i] = 0;             /* Existing incumbent's mapped NOP range. */
}

static void stage_rsp(struct visit *v)
{
    const unsigned offer = yield_template_first_rsp_offer - yield_template_first_rsp;
    const unsigned before = yield_template_first_rsp_before - yield_template_first_rsp;
    const unsigned marker = yield_template_first_rsp_marker - yield_template_first_rsp;
    const bool send = v->arm.outgoing;
    const bool owner_send = v->arm.owner == OUT_LONG;
    const bool sp_active = offers_sp(&v->arm);
    const unsigned base = OWNER_LOCAL / 4;
    const unsigned words = v->owner_bytes / 4;

    sp[4] = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_BROKE |
            SP_WSTATUS_CLEAR_SSTEP | SP_WSTATUS_CLEAR_SIG0 | SP_WSTATUS_CLEAR_SIG1 | SP_WSTATUS_CLEAR_SIG2;
    *sp_pc = 0;
    dmem[base - 1] = OLD;
    for (unsigned i = 0; i < words; ++i) {
        ram(v->owner_addr)[i] = owner_send ? OLD : NEW_OWNER + i;
        dmem[base + i] = owner_send ? NEW_OWNER + i : OLD;
    }
    if (words) {
        ram(v->owner_addr)[-1] = OLD;
        ram(v->owner_addr)[words] = OLD;
    }
    dmem[base + words] = OLD;

    ram(v->source)[0] = send ? OLD : TAG_HI | v->swap;
    ram(v->source)[1] = send ? OLD : TAG_LO | v->swap;
    dmem[SP_DATA / 4 - 1] = OLD;
    dmem[SP_DATA / 4] = send ? TAG_HI | v->swap : OLD;
    dmem[SP_DATA / 4 + 1] = send ? TAG_LO | v->swap : OLD;
    dmem[SP_DATA / 4 + 2] = OLD;
    dmem[DELAY / 4] = v->arm.delay;
    dmem[PGO_SP_SOURCE / 4] = v->source;
    dmem[PGO_SP_LEN / 4] = 7;
    dmem[PGO_SP_DEST / 4] = SP_DATA;
    dmem[PGO_SP_TAP_DELAY / 4] = (before - v->arm.slots) * 4;
    sp[0] = OWNER_LOCAL;
    sp[1] = v->owner_addr;

    /* Use the INC2 loop and snapshot sites in the installed image. */
    imem[11] = 0x8c110000 | DELAY;
    imem[12] = 0x2631ffff;
    imem[13] = 0x1620fffe;
    imem[14] = 0;
    /* The short runway jumps within the NOP lead. Both paths keep the
       INC2 RD/WR_LEN producer and every observation at their old PCs. */
    imem[15] = v->arm.delay < 12 ? 0x08000000 | (offer - 8) : 0;
    imem[16] = 0;
    imem[offer - 5] = 0x40135800;         /* MFC0 s3, DPC_STATUS. */
    imem[offer - 4] = 0x400f4800;         /* MFC0 t7, DPC_END. */
    imem[offer] = sp_active ? (send ? 0x40821800 : *yield_template_first_rsp_offer) : 0;
    imem[offer + 1] = 0x40154800;         /* MFC0 s5, DPC_END. */
    imem[offer + 4] = 0x40145800;         /* MFC0 s4, DPC_STATUS in JR delay slot. */
    imem[before] = 0;
    imem[before + 1] = 0x40862000;        /* MTC0 a2, SP_STATUS SET_SIG1. */
    imem[yield_template_first_rsp_read - yield_template_first_rsp] = sample_instruction(v);
    imem[before + 3] = 0x40102000;         /* MFC0 s0, SP_STATUS. */
    imem[before + 4] = 0x40114800;         /* MFC0 s1, DPC_END. */
    imem[marker] = 0x408c2000;            /* MTC0 t4, SP_STATUS SET_INTR. */
    imem[marker + 1] = 0xac0f0000 | LOCAL_PRE_END;
    imem[marker + 2] = 0xac130000 | LOCAL_PRE_STATUS;
    imem[marker + 3] = 0xac140000 | LOCAL_POST_STATUS;
    imem[marker + 4] = 0xac100000 | LOCAL_TAP_STATUS;
    imem[marker + 5] = 0xac110000 | LOCAL_TAP_END;
    imem[marker + 6] = 0xac150000 | LOCAL_POST_END;
    imem[marker + 7] = 0x08000000 | (yield_template_first_rsp_drain - yield_template_first_rsp);
    imem[marker + 8] = 0;

    const unsigned prefix = yield_template_row_inc_end - yield_template_row_cpu;
    const unsigned offer_slot = yield_template_row_inc_owner_offer - yield_template_row_cpu;
    const unsigned release_slot = yield_template_row_inc_release - yield_template_row_cpu;
    const unsigned after_slot = yield_template_row_cpu_after_demand - yield_template_row_cpu;
    uint32_t offer_op = owner_send ? 0xacc2000c : 0xacc20008;  /* SW v0, WR_LEN or RD_LEN(a2). */
    uint32_t release_ops[] = {yield_template_row_inc_release[0], yield_template_row_inc_release[1]};
    uint32_t after_op = *yield_template_row_cpu_after_demand;
    if (pi_arm(&v->arm)) {
        for (unsigned i = 0; i < PI_BYTES / 4; ++i)
            ram(PI_DEST)[i] = OLD;
        ram(PI_DEST)[-1] = ram(PI_DEST)[PI_BYTES / 4] = OLD;
        pi[4] = 2;
        pi[0] = PI_DEST;
        pi[1] = 0x10000000;
        const uint32_t pi_store = v->arm.owner == PI_OWNER ? *yield_pi_write : 0;
        accu_install_code(CODE + prefix + (yield_pi_write - yield_observer), &pi_store, sizeof pi_store);
        const uint32_t wait_op = v->arm.tap == PI_WORD ? 0x250203b8 : *yield_pi_delay;
        accu_install_code(CODE + prefix + (yield_pi_delay - yield_observer), &wait_op, sizeof wait_op);
        /* BAL, with the same empty END in the delay slot. */
        offer_op = 0x04110000 | (branch(offer_slot, prefix + (yield_pi_offer - yield_observer)) & 0xffff);
        release_ops[0] = branch(release_slot, prefix + (yield_pi_release - yield_observer));
        release_ops[1] = 0;                 /* The extension owns clear-HALT. */
        if (v->arm.tap == PI_WORD)
            after_op = branch(after_slot, prefix + (yield_pi_witness - yield_observer));
    }
    accu_install_code(CODE + offer_slot, &offer_op, sizeof offer_op);
    accu_install_code(CODE + release_slot, release_ops, sizeof release_ops);
    accu_install_code(CODE + after_slot, &after_op, sizeof after_op);
}

static void stage_video(void)
{
    static const uint32_t setup[] = {
        BEAM_MODE, 0x1e0000, 320, 1023, 0, 0x03e52239, 525, 3093, 0x0c150c15,
        0, 0x03ff0000, 0x000e0204, 0x200, 0x400,
    };
    vi[0] = 0;
    for (unsigned i = 1; i < sizeof setup / sizeof *setup; ++i)
        if (i != 4)
            vi[i] = setup[i];
    vi[0] = BEAM_MODE;
    dma_barrier();
}

static bool align_line(struct visit *v)
{
    uint32_t prior = vi[4];
    uint32_t lo = TICKS_READ();
    const uint32_t start = lo;
    do {
        const uint32_t stamp = TICKS_READ();
        const uint32_t line = vi[4];
        if ((prior & 0x3fe) == LINE - 2 && (line & 0x3fe) == LINE) {
            v->beam_before = prior;
            v->beam_at = line;
            v->beam = (struct stamp){lo, TICKS_READ()};
            vi[0] = 0;
            dma_barrier();
            return true;
        }
        prior = line;
        lo = stamp;
    } while (lo - start < TICKS_FROM_MS(45));
    return false;
}

static void settle(struct visit *v)
{
    const bool sp_active = offers_sp(&v->arm);
    const bool dp_active = offers_dp(&v->arm);
    const unsigned words = v->owner_bytes / 4;
    const uint32_t end = v->list + 8 * dp_active;
    v->ri_after = ri[0];
    v->sp_addr = sp[1];
    v->sp_len = sp[v->arm.outgoing ? 3 : 2];
    v->sp_status = sp[4];
    v->dp_current = dp[2];
    v->dp_end = dp[1];
    v->dp_status = dp[3];
    v->raw_mi = *mi;
    if ((v->sp_status & 0xd) != 1 || !(v->raw_mi & MI_SP) ||
        v->sp_addr != (sp_active ? v->source + 8 : v->sp_before))
        v->flags |= BAD_SP;
    if (v->dp_current != end || v->dp_end != end || v->dp_status & ENGINE_BUSY || v->raw_mi & MI_DP)
        v->flags |= BAD_DP;
    if (!(v->flags & (BAD_SETUP | BAD_DP | BAD_CLOCK))) {
        v->fullsync.lo = TICKS_READ();
        dp[1] = v->list + 16;
        dma_barrier();
        v->fullsync.hi = TICKS_READ();
        do {
            const uint32_t lo = TICKS_READ();
            const uint32_t sample = *mi;
            const uint32_t hi = TICKS_READ();
            if (sample & MI_DP) {
                v->irq.hi = hi;
                break;
            }
            v->irq.lo = lo;
        } while (TICKS_READ() - v->fullsync.lo < TIMEOUT);
        if (!v->irq.hi || dp[2] != v->list + 16)
            v->flags |= BAD_DP;
    }
    sp[4] = SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_SET_HALT;
    *mi_mode = 0x800;
    dma_barrier();
    v->ack = *mi;
    if (v->ack & (MI_SP | MI_DP))
        v->flags |= BAD_ACK;

    v->pre_end = dmem[LOCAL_PRE_END / 4];
    v->post_end = dmem[LOCAL_POST_END / 4];
    v->pre_status = dmem[LOCAL_PRE_STATUS / 4];
    v->post_status = dmem[LOCAL_POST_STATUS / 4];
    v->offer_status = dmem[PGO_SP_QUEUE / 4];
    v->tap_value = dmem[PGO_SP_RESULT / 4];
    v->tap_status = dmem[LOCAL_TAP_STATUS / 4];
    v->tap_end = dmem[LOCAL_TAP_END / 4];
    v->outgoing_word = *ram(v->source);
    const bool output = v->arm.owner == OUT_LONG;
    for (unsigned i = 0; i < words; ++i)
        v->errors += dmem[OWNER_LOCAL / 4 + i] != NEW_OWNER + i ||
                     ram(v->owner_addr)[i] != NEW_OWNER + i;
    if (words)
        v->errors += ram(v->owner_addr)[-1] != OLD || ram(v->owner_addr)[words] != OLD;
    const uint32_t tag[] = {TAG_HI | v->swap, TAG_LO | v->swap};
    for (unsigned i = 0; i < 2; ++i) {
        v->errors += dmem[SP_DATA / 4 + i] != ((v->arm.outgoing || sp_active) ? tag[i] : OLD);
        v->errors += ram(v->source)[i] != (v->arm.outgoing && !sp_active ? OLD : tag[i]);
    }
    v->errors += dmem[OWNER_LOCAL / 4 - 1] != OLD || dmem[OWNER_LOCAL / 4 + words] != OLD ||
                 dmem[SP_DATA / 4 - 1] != OLD || dmem[SP_DATA / 4 + 2] != OLD ||
                 ram(v->source)[-1] != OLD || ram(v->source)[2] != OLD;
    volatile const uint32_t *const list = ram(v->list);
    v->errors += list[-1] != OLD || list[0] || list[1] || list[2] != 0xe9000000 || list[3] || list[4] != OLD;
    if (v->arm.tap >= BEFORE_SEAM && v->arm.tap <= TAIL && !output)
        v->errors += v->tap_value != OLD && v->tap_value != NEW_OWNER + v->sample_offset / 4;
    if (v->arm.tap == SP_FOLLOWER)
        v->errors += v->tap_value != OLD && v->tap_value != tag[0];
    if (v->arm.owner == PI_OWNER && v->arm.tap != PI_WORD) {
        v->pi_irq.lo = v->clock.owner.lo;
        do {
            const uint32_t lo = TICKS_READ();
            const uint32_t sample = *mi;
            const uint32_t hi = TICKS_READ();
            if (sample & MI_PI) {
                v->pi_irq.hi = hi;
                break;
            }
            v->pi_irq.lo = lo;
        } while (TICKS_READ() - v->clock.owner.lo < TIMEOUT);
    }
    if (v->arm.owner == PI_OWNER) {
        if (!v->pi_irq.hi || pi[4] & 7)
            v->flags |= BAD_SETUP;
        for (unsigned i = 0; i < PI_BYTES / 4; ++i)
            v->errors += ram(PI_DEST)[i] != PACKET.pi_expected[i];
        v->errors += ram(PI_DEST)[-1] != OLD || ram(PI_DEST)[PI_BYTES / 4] != OLD;
        pi[4] = 2;
    }
    if (v->errors)
        v->flags |= BAD_WORD;
}

static void run_cell(const struct arm *arm, unsigned order, unsigned swap, unsigned probe)
{
    struct report *const p = &PACKET;
    if (p->count >= MAX_ROWS) {
        p->flags |= BAD_SETUP;
        return;
    }
    struct visit *const v = &p->row[p->count++];
    *v = (struct visit){.arm = *arm, .order = order, .swap = swap, .probe = probe};
    const uint32_t pages[] = {PAGE_A, PAGE_B};
    v->source = pages[swap] + SP_TAG;
    v->list = pages[!swap] + DPC_TAG;
    v->target = arm->tap == PI_WORD ? PI_DEST + PI_BYTES - 4 : pages[probe] + CPU_TAG;
    v->owner_bytes = arm->owner == SP_SHORT ? SHORT_BYTES :
                     arm->owner == SP_LONG || arm->owner == OUT_LONG ? PGO_OWNER_LONG_BYTES : 0;
    v->owner_addr = v->owner_bytes ? OWNER_ROW + (arm->cross ? 2048 - SEAM : 0) : 0;

    stage_rsp(v);
    dp[0] = OLD_LIST;
    dma_barrier();
    dp[1] = OLD_LIST;
    dma_barrier();
    const uint32_t start = TICKS_READ();
    while (dp[2] != OLD_LIST && TICKS_READ() - start < TIMEOUT) {}
    if (dp[2] != OLD_LIST || dp[3] & ENGINE_BUSY || *mi & (MI_SP | MI_DP)) {
        p->flags |= v->flags = BAD_SETUP;
        return;
    }
    dp[0] = OLD_LIST;
    dma_barrier();
    if (!align_line(v)) {
        p->flags |= v->flags = BAD_SETUP;
        return;
    }
    v->sp_before = sp[1];
    v->ri_before = ri[0];
    const struct worker_plan plan = {
        .mode = RHG_PENDING_DP, .end = v->list + 8 * offers_dp(arm),
        .target = (uintptr_t)ram(v->target), .prime = (uintptr_t)ram(PRIME),
        .age = arm->tap == PI_WORD ? 1140 + arm->slots : pi_arm(arm) ? 1300 : 404,
        .checkpoint = arm->gate, .owner_bytes = pi_arm(arm) ? PI_BYTES : v->owner_bytes,
        .owner_end = OLD_LIST + (arm->owner == DPC_OWNER ? OLD_LIST_BYTES : 0), .next_start = v->list,
    };
    typedef void (*worker_fn)(const struct worker_plan *, struct clock *, const void *, const void *);
    const unsigned length = (yield_template_row_inc_end - yield_template_row_cpu) + (yield_observer_end - yield_observer);
    ((worker_fn)CODE)(&plan, &v->clock, CODE, CODE + length);

    const struct clock *const c = &v->clock;
    const uint32_t value = c->result ^ PGO_CONSUME;
    const bool valid_word = arm->tap == PI_WORD ?
                            value == OLD || value == p->pi_expected[PI_BYTES / 4 - 1] : value == DEMAND;
    if (c->timeout || !c->marker.hi || c->marker.hi - c->marker.lo > RHG_DEADLINE ||
        c->prime != (PRIME_VALUE ^ PGO_CONSUME) || !valid_word ||
        c->demand.lo - c->epoch < plan.age || c->demand.lo - c->sp_done > RHG_DEADLINE ||
        c->demand.lo - c->dp_done > RHG_DEADLINE || !(v->ri_before & RI_ENABLE))
        v->flags |= BAD_CLOCK;
    settle(v);
    const unsigned duration = c->demand.hi - c->demand.lo;
    if (arm->owner == EMPTY && arm->request && !(v->flags & BAD_CLOCK) &&
        (duration < 16 || duration > 23))
        v->flags |= BAD_TIMING;
    if (!(v->ri_before & v->ri_after & RI_ENABLE) || ((v->ri_before ^ v->ri_after) & ~0x10000))
        v->flags |= BAD_CLOCK;
    vi[0] = BEAM_MODE;
    dma_barrier();
    p->flags |= v->flags;
}

static void paired(const struct arm *arm, unsigned order)
{
    /* Place the two probes two field visits apart. Adjacent visits can
       fall on opposite RI BANK values even though their offers intersect. */
    for (unsigned probe = 0; probe < 2; ++probe)
        for (unsigned swap = 0; swap < 2; ++swap)
            if (!PACKET.flags)
                run_cell(arm, order, swap ^ order, probe ^ order);
}

static unsigned planned_arms(struct arm *plan)
{
    unsigned n = 0;
    plan[n++] = (struct arm){EMPTY, 0, SP_ONLY, 0, 36, 224, TAP_NONE, 4};
    plan[n++] = (struct arm){EMPTY, 0, DPC_ONLY, 0, 36, 168, TAP_NONE, 4};
    plan[n++] = (struct arm){EMPTY, 0, BOTH, 0, 36, 178, SP_FOLLOWER, 4};
    for (unsigned gate = 184; gate <= 203; ++gate)
        plan[n++] = (struct arm){EMPTY, 0, BOTH, 0, 36, gate, SP_FOLLOWER, 4};
    plan[n++] = (struct arm){EMPTY, 0, BOTH, 0, 36, 210, SP_FOLLOWER, 4};
    for (unsigned owner = SP_SHORT; owner <= SP_LONG; ++owner)
        for (unsigned cross = 0; cross < 2; ++cross) {
            /* Align the early cohort near the shared source head and
               revisit the later INC2 readiness settings. */
            for (unsigned gate = 32; gate <= 90; gate += 58) {
                plan[n++] = (struct arm){owner, cross, BOTH, 0, 4, gate, DPC_CURSOR, 4};
                plan[n++] = (struct arm){owner, cross, BOTH, 0, 4, gate, SP_FOLLOWER, 4};
            }
            for (unsigned gate = 186; gate <= 204; gate += 18)
                plan[n++] = (struct arm){owner, cross, BOTH, 0, 36, gate, SP_FOLLOWER, 4};
        }
    for (unsigned gate = 186; gate <= 204; gate += 18)
        for (unsigned slots = 4; slots <= 36; slots += 16)
            plan[n++] = (struct arm){DPC_OWNER, 0, BOTH, 0, 36, gate, DPC_CURSOR, slots};

    return n;
}

static void sweep_local(unsigned order)
{
    /* Independent marker visits bracket the common 512-byte head and
       later words, with and without a page crossing. */
    const unsigned cuts[] = {1, 12, 32, 64, 108};
    for (unsigned geom = 0; geom < 4 && !PACKET.flags; ++geom) {
        const unsigned index = order ? 3 - geom : geom;
        const unsigned owner = index / 2 + SP_SHORT;
        for (unsigned point = 0; point < 5 && !PACKET.flags; ++point) {
            const unsigned tap = (order ? 4 - point : point) + BEFORE_SEAM;
            for (unsigned age = 0; age < sizeof cuts / sizeof *cuts && !PACKET.flags; ++age) {
                const unsigned cut = cuts[order ? sizeof cuts / sizeof *cuts - 1 - age : age];
                const struct arm arm = {owner, index & 1, BOTH, 0, 4, 32, tap, cut};
                run_cell(&arm, order, order, order);
            }
        }
    }
    for (unsigned geom = 0; geom < 4 && !PACKET.flags; ++geom) {
        const unsigned index = order ? 3 - geom : geom;
        const unsigned owner = SP_SHORT + index / 2;
        const unsigned markers[] = {AT_SEAM, TAIL, SP_FOLLOWER, DPC_CURSOR};
        const unsigned long_cuts[] = {32, 108, 148, 184, 232, 268};
        const unsigned visits = owner == SP_LONG ? sizeof long_cuts / sizeof *long_cuts : 3;
        for (unsigned t = 0; t < visits && !PACKET.flags; ++t)
            for (unsigned m = 0; m < sizeof markers / sizeof *markers && !PACKET.flags; ++m) {
                const unsigned cut = owner == SP_LONG ? long_cuts[t] : cuts[2 + t];
                const struct arm arm = {owner, index & 1, BOTH, 0, 4, 90, markers[m], cut};
                run_cell(&arm, order, order, order);
            }
    }
    /* Repeat the two follower witnesses with the early DPC order. */
    for (unsigned cross = 0; cross < 2 && !PACKET.flags; ++cross)
        for (unsigned t = 0; t < 5 && !PACKET.flags; ++t)
            for (unsigned marker = SP_FOLLOWER; marker <= DPC_CURSOR && !PACKET.flags; ++marker) {
                const unsigned late[] = {108, 148, 184, 232, 268};
                const struct arm arm = {SP_LONG, cross ^ order, BOTH, 0, 4, 32, marker, late[t]};
                run_cell(&arm, order, order, order);
            }
    for (unsigned t = 0; t < 3 && !PACKET.flags; ++t) {
        const unsigned cut = cuts[order ? 4 - t : 2 + t];
        const struct arm output = {OUT_LONG, 1, BOTH, 0, 4, 90, OWNER_CURSOR, cut};
        const struct arm follower = {SP_LONG, 1, BOTH, 1, 4, 90, DPC_CURSOR, cut};
        paired(&output, order);
        paired(&follower, order);
    }
}

static void sweep_pi(unsigned order)
{
    for (unsigned i = 0; i < 2 && !PACKET.flags; ++i) {
        const unsigned owner = (i ^ order) == 0 ? PI_OWNER : PI_SHAM;
        for (unsigned t = 0; t < 2 && !PACKET.flags; ++t) {
            const struct arm arm = {owner, 0, BOTH, 0, 4, 1170, DPC_CURSOR, 60 + 24 * (t ^ order)};
            paired(&arm, order);
        }
    }
    for (unsigned t = 0; t < 2 && !PACKET.flags; ++t) {
        const struct arm tap = {PI_OWNER, 0, NEITHER, 0, 4, 1040, PI_WORD, (t ^ order) ? 108 : 1};
        run_cell(&tap, order, order, order);
    }
}

static void parcel_yield(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    struct report *const p = &PACKET;
    memset(p, 0, offsetof(struct report, row));
    p->begin = TICKS_READ();
    p->magic = MAGIC;
    p->version = 3;
    p->profile = accu_test_argument();
    p->stride = sizeof *p->row;
    p->code = (uintptr_t)CODE;
    p->read_pc = p->code + 4 * (yield_template_row_cpu_load - yield_template_row_cpu + 1);
    p->rsp_offer = 4 * (yield_template_first_rsp_offer - yield_template_first_rsp);
    p->rsp_tap = 4 * (yield_template_first_rsp_read - yield_template_first_rsp);
    accu_on_cleanup(restore);
    const bool full = p->profile == ACCU_RECIPROCAL_FORWARD || p->profile == ACCU_RECIPROCAL_REVERSE;
    if (!install_cpu() || !accu_probe_quiet_ntsc_video() || !(ri[0] & RI_ENABLE) ||
        (*(volatile const uint32_t *)0xa4500004u) ||
        (*(volatile const uint32_t *)0xa450000cu & 0xc0000000u) ||
        ((pi[4] | *(volatile const uint32_t *)0xa4800018u) & 3)) {
        p->flags = BAD_SETUP;
    } else {
        C0_WRITE_STATUS(C0_STATUS() & ~1u);
        *mi_mask = 0x556;
        dp[3] = 0x15;
        stage_video();
        p->beam_mode = vi[0];
        p->h = vi[9];
        p->v = vi[10];
        p->line = LINE;
        p->origin = vi[1];
        seed_pages();
        if (full) {
            p->pi_owned = 1;
            p->pi_dram = pi[0];
            p->pi_cart = pi[1];
            for (unsigned i = 0; i < PI_BYTES / 4; ++i)
                p->pi_expected[i] = ((volatile const uint32_t *)0xb0000000u)[i];
        }
        for (unsigned i = 0; i < yield_template_first_rsp_end - yield_template_first_rsp; ++i)
            imem[i] = yield_template_first_rsp[i];
        struct arm plan[80];
        const unsigned n = planned_arms(plan);
        if (!full) {
            const struct arm live = {SP_LONG, 1, BOTH, 0, 4, 90, DPC_CURSOR, 32};
            p->expected = 12;
            paired(&plan[0], 0);
            paired(&plan[1], 0);
            paired(&live, 0);
        } else {
            p->expected = 2 * (4 * n + 100 + 72 + 20 + 24 + 18);
            for (unsigned v = 0; v < 2 && !p->flags; ++v) {
                const unsigned order = v ^ (p->profile == ACCU_RECIPROCAL_REVERSE);
                if (order)
                    sweep_local(order);
                for (unsigned i = 0; i < n && !p->flags; ++i)
                    paired(&plan[order ? n - 1 - i : i], order);
                if (!order)
                    sweep_local(order);
                sweep_pi(order);
            }
        }
    }
    p->elapsed = TICKS_READ() - p->begin;
    if (p->count != p->expected)
        p->flags |= BAD_SETUP;
    accu_exact(result, p->flags, 0);
    accu_probe_capture(ID, p, offsetof(struct report, row) + p->count * sizeof *p->row);
}

ACCU_TEST_TABLE(accu_rdram_parcel_yield_tests) = {
    {ID, "rdram.parcel-yield", parcel_yield,
     .flags = ACCU_TEST_CLEAR_PI, .meta = &accu_meta_reciprocal_scope},
    {0},
};
