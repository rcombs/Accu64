#include "cpu/count_phase.h"
#include "fault.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rcp_command_spacing_layout.h"
#include "rdp/rdp_test.h"
#include "refresh.h"
#include "scratch_code.h"
#include "sp_blocked_release_layout.h"
#include "test_policy.h"

#include <rdk.h>
#include <string.h>

/* Does a CPU read waiting on SP DMEM prevent an independent client from
 * publishing? VR4300 UM §§12.5.4, 12.6 and RSP Programmer's Guide ch. 4:
 * the dependent CPU use brackets the return, while the RSP's frozen,
 * empty DPC range can publish without any command fetch from RDRAM. */
enum {
    ID = 4125, MAGIC = 0x53425231, /* SBR1 */
    SRS_ID = 4133, SRS_MAGIC = 0x53525331, /* SRS1 */
    MAX_ROWS = 1818, DMA_MAX = 256, DMA_SOURCE = 0x1b6300, DMA_DEST = 0x400,
    SRS_DMA_SOURCE = 0x1b6100, SRS_DMA_MAX = 512,
    DP_OLD = 0x1b6470, DP_NEW = DP_OLD + 8, NO_READ = 0,
    DMEM_READ = 0xa00, IMEM_READ = 0xe00,
    GUARD = 0x31c27ad4, DMEM_WORD = 0x716b4e20, IMEM_WORD = 0x49c5f31d,
    BANK = 0x10000, REFRESH = 0x20000,
    DP_FREEZE = 2, DP_SET_FREEZE = 8, DP_CLEAR_FREEZE = 4,
    OPEN_AGE = 211, LOAD_AGE = OPEN_AGE + 3, INTERIOR_AGE = 111,
    BAD_SETUP = 1, BAD_PHASE = 2, BAD_PAYLOAD = 4, BAD_READ = 8,
    BAD_DPC = 16, BAD_RSP = 32, BAD_TIMING = 64, BAD_PROGRESS = 128,
    BAD_VISIBILITY = 256, BAD_BUSY = 512, BAD_ORDER = 1024,
    STAGE_SP = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_SSTEP |
               SP_WSTATUS_SET_INTR_BREAK | SP_WSTATUS_CLEAR_INTR,
};
enum { SHAM, DMEM, IMEM, STATUS, MI, DPC, COMMAND, TARGETS };
enum { NO_PROBE, PUBLISH, OBSERVE_BUSY, SIGNAL, READ_END };

struct visit {
    uint8_t length, target, probe, slot, phase, advance, initial_signal, tap_slot;
};

struct rsp_patches {
    unsigned offer, tap;
};

struct row {
    struct visit visit;
    uint32_t flags;
    struct rcs_clock clock;
    uint32_t ri, sp, dram_before, dram_after, local_after;
    uint32_t status, start, end, current, tap, dp_clock, rsp_pc, dp_reference;
};

struct packet {
    uint32_t magic, version, stride, count, expected, profile, origin, flags;
    uint32_t elapsed, source, dest, phase_pc, load_pc, imem, dma_slot, tail;
    struct row rows[MAX_ROWS];
};

#define LIVE (*(struct rcs_live *)ACCU_SCRATCH(cop1_zero_live))
#define PACKET (*(struct packet *)ACCU_SCRATCH(probe_packet))

static volatile uint32_t *const sp = (void *)0xa4040000u, *const pc = (void *)0xa4080000u;
static volatile uint32_t *const imem = (void *)0xa4001000u, *const dmem = (void *)0xa4000000u;
static volatile uint32_t *const vi = (void *)0xa4400000u, *const mask = (void *)0xa430000cu;
static volatile const uint32_t *const ri = (void *)0xa4700010u;
static volatile uint32_t *const list = (void *)(0xa0000000u + DP_OLD);
static const uint16_t lengths[] = {0, 136, DMA_MAX, 448};
static const uint32_t addresses[TARGETS] = {
    NO_READ, 0xa4000000u + DMEM_READ, 0xa4001000u + IMEM_READ, 0xa4040010u, 0xa4300004u, 0xa4100004u, 0xa4040010u,
};
extern const uint32_t sbr_rsp[], sbr_rsp_end[], sbr_break[], sbr_dma[], sbr_end[], sbr_busy[], sbr_signal[];
extern const uint32_t sbr_tap_end[], sbr_tap_status[];
extern const uint32_t sbr_control_seed[], sbr_control_offer[];

_Static_assert(sizeof(struct row) == 144 && offsetof(struct packet, rows) == 64 &&
               sizeof PACKET <= ACCU_probe_packet_BYTES && sizeof LIVE <= ACCU_cop1_zero_live_BYTES &&
               RCS_CPU == ACCU_SCRATCH_BASE + ACCU_refresh_field_code_OFFSET &&
               (DMA_SOURCE >> 11) == (DP_OLD >> 11) && DMA_SOURCE + DMA_MAX + 8 < DP_OLD &&
               (SRS_DMA_SOURCE >> 11) == (DP_OLD >> 11) && SRS_DMA_SOURCE + SRS_DMA_MAX + 8 < DP_OLD &&
               DMA_DEST + SRS_DMA_MAX + 8 < DMEM_READ && SBR_IMEM + (SBR_TAIL + 14) * 4 < IMEM_READ &&
               DMEM_READ + 8 < SBR_LENGTH && SBR_SAVE + 20 < 4096 &&
               SBR_SET_SIG2 == SP_WSTATUS_SET_SIG2 && SBR_CLEAR_SIG2 == SP_WSTATUS_CLEAR_SIG2,
               "SBR1 private RSP image, DMA span and packet layout");

static uint32_t pattern(unsigned at)
{
    return 0x5d69f13bu ^ (0x0102040bu * at);
}

static void stage_words(unsigned source_addr, unsigned capacity)
{
    volatile uint32_t *const source = (void *)(uintptr_t)(0xa0000000u + source_addr);
    data_cache_hit_writeback_invalidate((void *)(uintptr_t)(0x80000000u + source_addr - 16), capacity + 32);
    data_cache_hit_writeback_invalidate((void *)(0x80000000u + DP_OLD - 16), 48);
    source[-1] = GUARD;
    source[capacity / 4] = ~GUARD;
    for (unsigned i = 0; i < capacity / 4; ++i)
        source[i] = pattern(i);
    list[-1] = GUARD;
    list[0] = list[1] = list[2] = list[3] = 0;
    list[4] = ~GUARD;
    dmem[DMEM_READ / 4 - 1] = imem[IMEM_READ / 4 - 1] = GUARD;
    dmem[DMEM_READ / 4 + 1] = imem[IMEM_READ / 4 + 1] = ~GUARD;
    dmem[DMEM_READ / 4] = DMEM_WORD;
    imem[IMEM_READ / 4] = IMEM_WORD;
    volatile uint32_t *const code = imem + SBR_IMEM / 4;
    for (unsigned i = 0; i < (unsigned)(sbr_rsp_end - sbr_rsp); ++i)
        code[i] = sbr_rsp[i];
    dma_barrier();
}

static bool stage(const struct visit *v, struct rsp_patches *previous, unsigned source_addr, unsigned capacity)
{
    if (accu_refresh_devices_busy() || vi[0] || vi[9] || (*mi_interrupt & (1 | MI_DP)))
        return false;

    *sp_status = STAGE_SP | (v->initial_signal ? SP_WSTATUS_SET_SIG2 : SP_WSTATUS_CLEAR_SIG2);
    *pc = SBR_IMEM;
    volatile uint32_t *const local = dmem + DMA_DEST / 4;
    local[-1] = GUARD;
    local[capacity / 4] = ~GUARD;
    for (unsigned i = 0; i < capacity / 4; ++i)
        local[i] = ~pattern(i);
    sp[0] = DMA_DEST;
    sp[1] = source_addr;
    dmem[SBR_LENGTH / 4] = v->length ? lengths[v->length] - 1 : 0;
    dmem[SBR_END / 4] = DP_NEW;
    dmem[SBR_TAP / 4] = ~GUARD;
    dmem[SBR_CLOCK / 4] = ~GUARD;
    dmem[SBR_REFERENCE / 4] = ~GUARD;

    volatile uint32_t *const code = imem + SBR_IMEM / 4;
    if (previous->offer)
        code[previous->offer] = 0;
    if (previous->tap)
        code[previous->tap] = 0;
    previous->offer = v->slot;
    previous->tap = v->tap_slot;
    code[SBR_DMA_SLOT] = v->length ? *sbr_dma : 0;
    if (v->slot) {
        const uint32_t ops[] = {0, *sbr_end, *sbr_busy, *sbr_signal};
        code[v->slot] = ops[v->probe];
    }
    if (v->tap_slot)
        code[v->tap_slot] = v->probe == SIGNAL ? *sbr_tap_status : *sbr_tap_end;

    /* CBA1's two empty ranges isolate END publication from DP fetch.
       A frozen START remains pending until END supplies the same address. */
    dpc[DPC_START] = DP_OLD;
    dpc[DPC_END] = DP_OLD;
    dma_barrier();
    if (dpc[DPC_CURRENT] != DP_OLD || dpc[DPC_END] != DP_OLD || (dpc[DPC_STATUS] & DPC_BUSY))
        return false;
    dpc[DPC_STATUS] = DP_SET_FREEZE;
    dpc[DPC_START] = DP_NEW;
    dma_barrier();
    return dpc[DPC_START] == DP_NEW &&
           (dpc[DPC_STATUS] & (1 | DP_FREEZE | START_VALID | DMA_BUSY)) == (DP_FREEZE | START_VALID);
}

static void park(void)
{
    *sp_status = STAGE_SP;
    if (dpc[DPC_STATUS] & START_VALID)
        dpc[DPC_END] = DP_NEW;
    dma_barrier();
    dpc[DPC_STATUS] = DP_CLEAR_FREEZE;
    dma_barrier();
}

static unsigned payload(unsigned bytes, unsigned source_addr, unsigned capacity)
{
    const volatile uint32_t *const source = (void *)(uintptr_t)(0xa0000000u + source_addr);
    const volatile uint32_t *const local = dmem + DMA_DEST / 4;
    if (source[-1] != GUARD || source[capacity / 4] != ~GUARD ||
        local[-1] != GUARD || local[capacity / 4] != ~GUARD ||
        list[-1] != GUARD || list[4] != ~GUARD || list[0] || list[1] || list[2] || list[3] ||
        dmem[DMEM_READ / 4] != DMEM_WORD || imem[IMEM_READ / 4] != IMEM_WORD ||
        dmem[DMEM_READ / 4 - 1] != GUARD || imem[IMEM_READ / 4 - 1] != GUARD ||
        dmem[DMEM_READ / 4 + 1] != ~GUARD || imem[IMEM_READ / 4 + 1] != ~GUARD)
        return BAD_PAYLOAD;
    for (unsigned i = 0; i < capacity / 4; ++i)
        if (source[i] != pattern(i) || local[i] != (i < bytes / 4 ? pattern(i) : ~pattern(i)))
            return BAD_PAYLOAD;
    return 0;
}

/* BEGIN SBR1 SCORE */
static unsigned half(const uint32_t stamp[3])
{
    return stamp[1] - stamp[0] - 1;
}

static unsigned opening(const struct rcs_clock *s)
{
    return 2 * (s->access[2] - s->release[2]) + half(s->access) - half(s->release);
}

static bool valid_tap(const struct row *r)
{
    const struct visit *v = &r->visit;
    if (v->probe == OBSERVE_BUSY)
        return r->tap <= 1;
    if (!v->tap_slot)
        return r->tap == SBR_UNTAPPED;
    if (v->probe == PUBLISH || v->probe == READ_END)
        return r->tap == DP_OLD || r->tap == DP_NEW;
    /* The first local STATUS read after the length offer sees both DMA
       bits set. Later cuts sample BUSY on its own or both bits clear. */
    if (v->length && v->tap_slot == SBR_DMA_SLOT + 1)
        return (r->tap & 0x7f) == (0x40 | SP_STATUS_DMA_BUSY | SP_STATUS_DMA_FULL);
    return (r->tap & 0x7b) == 0x40;
}

static unsigned expected_window(const struct visit *v)
{
    static const uint8_t idle_memory[] = {33, 34, 33};
    static const uint8_t idle_status[] = {27, 28, 27};
    static const uint8_t mi[] = {17, 17, 16};
    static const uint8_t close_136[] = {179, 178, 178};
    const unsigned age = LOAD_AGE - v->advance;
    const unsigned phase = (v->phase + age) % 3;
    if (v->target == SHAM)
        return 5;
    if (v->probe != NO_PROBE && !v->tap_slot)
        return 0;
    switch (v->target) {
    case DMEM:
    case IMEM: {
        const unsigned quiet = idle_memory[phase];
        if (!v->length || age <= 90)
            return quiet;
        if (age < 96)
            return 0;  /* The onset between the measured cuts is unresolved. */
        /* While the read waits, advancing its issue subtracts directly
           from its elapsed window. The longer DMA shifts the closing
           plateau by 21 CPU clocks. Late visits reach the quiet floor. */
        const int blocked = close_136[v->phase % 3] + (v->length == 2 ? 21 : 0) - (int)age;
        return blocked > (int)quiet ? (unsigned)blocked : quiet;
    }
    case STATUS:
        return idle_status[phase];
    case MI:
        return mi[phase];
    default:
        return 0;
    }
}

static unsigned timing_flags(const struct row *r)
{
    const unsigned expected = expected_window(&r->visit);
    uint32_t cycles;
    if (!accu_count_phase_cycles(r->clock.access, &cycles))
        return BAD_PHASE;
    return expected && cycles != expected ? BAD_TIMING : 0;
}

static unsigned release_slot(unsigned length)
{
    return length == 1 ? 96 : 110;
}

static unsigned quiet_progress_slot(unsigned phase)
{
    return phase == 1 ? 72 : 71;
}

static unsigned single_probe_extra(const struct visit *v)
{
    const unsigned slot = v->slot;
    if (!v->length) {
        const unsigned first = quiet_progress_slot(v->phase);
        return v->target == DMEM && (slot == first || slot == first + 2);
    }

    const unsigned release = release_slot(v->length);
    /* The sham itself gains one clock at these command slots. The
       alternating run changes parity at the later part of the wait. */
    const bool sham_delay = slot == 54 || slot == 58 ||
                            (slot >= 73 && slot <= 89 && (slot & 1)) ||
                            (slot >= 92 && slot < release && !(slot & 1));
    /* Both targets must match their absolute value at this phase and
       slot, which also fixes the signed DMEM-minus-sham difference. */
    return sham_delay + (v->target == DMEM && slot == release);
}

static unsigned progress_flags(const struct row *r)
{
    const struct visit *const v = &r->visit;
    if (v->target == DPC || v->target == COMMAND)
        return 0;
    unsigned expected = SBR_TAIL - SBR_CLOCK_SLOT;
    const unsigned release_cut = release_slot(v->length);
    if (v->probe == NO_PROBE) {
        if (v->advance != LOAD_AGE - INTERIOR_AGE)
            return 0;
        /* An IMEM read takes one instruction slot. A matched DMEM read
           returns at the same CPU age without taking that slot. */
        expected += v->target == IMEM;
    } else if (v->probe == READ_END && v->length && v->tap_slot == release_cut) {
        /* A read-only peer reproduces the narrow displacement at the
           same cut without publishing END or changing the DPC cursor. */
        expected += v->target == DMEM;
    } else if ((v->probe == PUBLISH || v->probe == SIGNAL) && !v->tap_slot &&
               v->target <= DMEM && v->phase < 3 && v->advance == LOAD_AGE - INTERIOR_AGE &&
               v->slot >= 48 && v->slot <= 140 && v->slot != SBR_DMA_SLOT) {
        expected += single_probe_extra(v);
    } else if ((v->probe == PUBLISH || v->probe == SIGNAL) && v->tap_slot && v->length) {
        const bool before = v->tap_slot < v->slot;
        if (v->slot == release_cut) {
            if (v->target == DMEM)
                expected += before ? 2 : 1;
        } else if (v->slot == 80 && v->advance == LOAD_AGE - INTERIOR_AGE) {
            /* The DMA alone changes this interior clock interval. The
               paired CPU read adds nothing at either visibility tap. */
            expected += before ? 4 : 3;
        } else {
            return 0;
        }
    } else {
        return 0;
    }
    const unsigned ticks = (r->dp_clock - r->dp_reference) & 0xffffff;
    return ticks == expected ? 0 : BAD_PROGRESS;
}

static unsigned visibility_flags(const struct row *r)
{
    const struct visit *const v = &r->visit;
    if (v->probe == SIGNAL && v->target == COMMAND) {
        static const uint8_t first_retained[] = {104, 103, 104};
        static const uint8_t first_cpu_last[] = {106, 105, 105};
        const unsigned phase = v->phase % 3, age = LOAD_AGE - v->advance;
        /* Early offers let the RSP clear last. At the collision both
           initial states survive. Late offers let the CPU set last. */
        const bool expected = age >= first_cpu_last[phase] ||
                              (age >= first_retained[phase] && v->initial_signal);
        return !!(r->sp & SP_STATUS_SIG2) == expected ? 0 : BAD_ORDER;
    }
    if (v->probe == OBSERVE_BUSY) {
        const unsigned last_busy = v->length == 2 ? 102 : 90;
        const unsigned first_idle = v->length == 2 ? 106 : 94;
        if (!v->length || v->slot < SBR_DMA_SLOT || v->slot >= first_idle)
            return r->tap == 0 ? 0 : BAD_BUSY;
        if (v->slot >= 58 && v->slot <= last_busy)
            return r->tap == 1 ? 0 : BAD_BUSY;
        return 0;
    }
    if (!v->tap_slot)
        return 0;
    if (v->probe == READ_END)
        return r->tap == DP_OLD ? 0 : BAD_VISIBILITY;
    if (v->probe == PUBLISH) {
        const unsigned expected = v->tap_slot < v->slot ? DP_OLD : DP_NEW;
        return r->tap == expected ? 0 : BAD_VISIBILITY;
    }
    if (v->probe == SIGNAL) {
        const bool expected = v->initial_signal && v->tap_slot < v->slot;
        return !!(r->tap & SP_STATUS_SIG2) == expected ? 0 : BAD_VISIBILITY;
    }
    return 0;
}

static unsigned grade_fixture(const struct row *r, uint32_t origin, bool command_control, unsigned source_addr)
{
    const struct visit *v = &r->visit;
    const struct rcs_clock *s = &r->clock;
    uint32_t clocks;
    unsigned flags = 0;
    if (!accu_count_phase_cycles(s->access, &clocks) ||
        half(s->release) > 1 || s->release[2] - s->release[0] != 4 ||
        accu_count_phase_elapsed(s->release[2], origin, half(s->release)) != v->phase ||
        opening(s) != OPEN_AGE - v->advance ||
        (s->ri[0] ^ s->ri[1]) != BANK || !(s->ri[1] & REFRESH) ||
        ((s->ri[1] ^ r->ri) & ~BANK) || s->edge[1] - s->edge[0] > 128 ||
        s->prime[0] - s->edge[1] < 768 || s->prime[0] - s->edge[0] > 896 ||
        s->prime[2] != pattern(0) || s->irq[1] - s->irq[0] > 32 ||
        s->irq[1] - s->release[2] > 512)
        flags |= BAD_PHASE;

    const unsigned end = v->probe == PUBLISH ? DP_NEW : DP_OLD;
    if (r->start != DP_NEW || r->end != end || r->current != end ||
        (r->status & (1 | DP_FREEZE | START_VALID | DMA_BUSY)) !=
        (DP_FREEZE | (v->probe == PUBLISH ? 0 : START_VALID)))
        flags |= BAD_DPC;
    if ((r->sp & 0x7f) != (SP_STATUS_HALTED | SP_STATUS_BROKE | 0x40) ||
        r->rsp_pc != SBR_IMEM + 4 * (sbr_break - sbr_rsp + 1) ||
        r->dp_clock == ~GUARD || r->dp_reference == ~GUARD || !valid_tap(r) ||
        (v->length ? r->dram_after != source_addr + lengths[v->length] ||
                     r->local_after != DMA_DEST + lengths[v->length] : r->dram_after != r->dram_before))
        flags |= BAD_RSP;
    if (v->target != COMMAND || v->probe != SIGNAL) {
        const bool signal = v->target == COMMAND || (v->initial_signal && v->probe != SIGNAL);
        if (!!(r->sp & SP_STATUS_SIG2) != signal)
            flags |= BAD_RSP;
    }

    switch (v->target) {
    case COMMAND:
    case SHAM:  if (s->value != (command_control ? SBR_SET_SIG2 : 0)) flags |= BAD_READ; break;
    case DMEM:  if (s->value != DMEM_WORD) flags |= BAD_READ; break;
    case IMEM:  if (s->value != IMEM_WORD) flags |= BAD_READ; break;
    case STATUS: if ((s->value & 0x7bu) != 0x40) flags |= BAD_READ; break;
    case MI: if (s->value != 0x02020102) flags |= BAD_READ; break;
    case DPC: if (s->value != DP_OLD && (v->probe != PUBLISH || s->value != DP_NEW)) flags |= BAD_READ; break;
    }
    return flags | visibility_flags(r);
}
/* END SBR1 SCORE */

static bool collision_profile(unsigned profile)
{
    return profile == 7 || profile == 8;
}

static bool take(struct packet *p, struct visit v, struct rsp_patches *previous)
{
    if (p->count == MAX_ROWS) {
        p->flags |= BAD_SETUP;
        return false;
    }
    struct row *const r = &p->rows[p->count++];
    *r = (struct row){.visit = v};
    const bool residues = p->magic == SRS_MAGIC;
    const unsigned capacity = residues ? SRS_DMA_MAX : DMA_MAX;
    if (!stage(&v, previous, p->source, capacity)) {
        p->flags |= r->flags = BAD_SETUP;
        return false;
    }

    r->dram_before = sp[1];
    LIVE.origin = p->origin;
    LIVE.advance = v.advance;
    /* The resident RCS image primes the source after the BANK bracket,
       gates RSP release, then reaches one fixed CPU LW PC. From release
       through the RETURN and Cause tap it uses registers and warm code. */
    const unsigned failed = ((rcs_runner *)RCS_CPU)(&LIVE, 0xa0000000u + p->source, addresses[v.target], v.phase);
    r->clock = LIVE.clock;
    r->ri = *ri;
    r->sp = *sp_status;
    r->dram_after = sp[1];
    r->local_after = sp[0];
    r->status = dpc[DPC_STATUS];
    r->start = dpc[DPC_START];
    r->end = dpc[DPC_END];
    r->current = dpc[DPC_CURRENT];
    r->tap = dmem[SBR_TAP / 4];
    r->dp_clock = dmem[SBR_CLOCK / 4];
    r->rsp_pc = *pc;
    r->dp_reference = dmem[SBR_REFERENCE / 4];
    r->flags = failed ? BAD_SETUP : grade_fixture(r, p->origin, !residues && collision_profile(p->profile), p->source) |
                                   payload(lengths[v.length], p->source, capacity);
    if (!failed && !residues)
        r->flags |= timing_flags(r) | progress_flags(r);
    if ((*mi_interrupt & (1 | MI_DP)) != 1 || vi[0] || vi[9])
        r->flags |= BAD_RSP;
    park();
    p->flags |= r->flags;
    return !(r->flags & BAD_SETUP);
}

static bool take_compact_edges(struct packet *p, struct visit v, struct rsp_patches *previous)
{
    if (!v.length)
        return true;
    /* Before the DMA, between the two release edges, and after both. */
    static const uint8_t ages[] = {84, 153, 180};
    for (unsigned i = 0; i < sizeof ages; ++i) {
        v.advance = LOAD_AGE - ages[i];
        for (v.target = DMEM; v.target <= IMEM; ++v.target)
            if (!take(p, v, previous))
                return false;
    }
    return true;
}

static bool take_compact_probes(struct packet *p, struct visit v, struct rsp_patches *previous)
{
    if (!v.length)
        return true;
    const unsigned release_cut = release_slot(v.length);
    const unsigned slots[] = {80, release_cut};
    for (unsigned t = SHAM; t <= DMEM; ++t) {
        v.target = t;
        v.probe = PUBLISH;
        for (unsigned i = 0; i < 2; ++i) {
            v.slot = slots[i];
            v.tap_slot = v.slot - 1;
            if (!take(p, v, previous))
                return false;
            v.tap_slot = v.slot + 1;
            if (!take(p, v, previous))
                return false;
        }
        v.tap_slot = 0;
        v.probe = OBSERVE_BUSY;
        v.slot = v.length == 1 ? 90 : 102;
        if (!take(p, v, previous))
            return false;
        v.slot += 4;
        if (!take(p, v, previous))
            return false;
    }
    return true;
}

static bool take_compact_progress(struct packet *p, struct visit v, struct rsp_patches *previous)
{
    v.probe = PUBLISH;
    const unsigned center = v.length ? release_slot(v.length) : quiet_progress_slot(v.phase);
    /* Include the preceding alternating sham delay for each active DMA. */
    for (v.slot = center - (v.length ? 2 : 1); v.slot <= center + 1; ++v.slot)
        for (v.target = SHAM; v.target <= DMEM; ++v.target)
            if (!take(p, v, previous))
                return false;
    return true;
}

static void compact(struct packet *p)
{
    struct rsp_patches previous = {0};
    for (unsigned ph = 0; ph < 6; ++ph) {
        for (unsigned le = 0; le < 3; ++le) {
            struct visit v = {.phase = ph, .length = le, .advance = LOAD_AGE - INTERIOR_AGE};
            for (v.target = SHAM; v.target < DPC; ++v.target)
                if (!take(p, v, &previous))
                    return;
            if (!take_compact_edges(p, v, &previous) || !take_compact_probes(p, v, &previous))
                return;
            if (ph < 3 && !take_compact_progress(p, v, &previous))
                return;
        }
    }
}

static void probe_sweep(struct packet *p)
{
    const bool reverse = !(p->profile & 1);
    const bool busy = p->profile == 3 || p->profile == 4;
    const bool signal = p->profile == 5 || p->profile == 6;
    const unsigned phases = busy ? 6 : 3;
    const unsigned cuts = busy ? 47 : 93;
    struct rsp_patches previous = {0};
    for (unsigned ph = 0; ph < phases; ++ph) {
        for (unsigned le = 0; le < 3; ++le) {
            for (unsigned i = 0; i < cuts; ++i) {
                const unsigned cut = reverse ? cuts - 1 - i : i;
                /* Dense RSP issue slots avoid aliasing a periodic hole.
                   For BUSY, bracket the launch and scan both falling edges. */
                const unsigned slot = !busy ? 48 + cut : cut < 3 ? 50 + 4 * cut : 90 + cut - 3;
                if (slot == SBR_DMA_SLOT)
                    continue;
                const unsigned targets = !busy && !signal && slot >= 63 && slot <= 71 ? 4 : 2;
                static const uint8_t probe_targets[] = {SHAM, DMEM, MI, DPC};
                for (unsigned j = 0; j < targets; ++j) {
                    const unsigned index = reverse ? targets - 1 - j : j;
                    const struct visit v = {
                        .length = reverse ? 2 - le : le,
                        .target = probe_targets[index],
                        .probe = busy ? OBSERVE_BUSY : signal ? SIGNAL : PUBLISH,
                        .slot = slot,
                        .phase = reverse ? phases - 1 - ph : ph,
                        .advance = LOAD_AGE - INTERIOR_AGE,
                        .initial_signal = signal,
                    };
                    if (!take(p, v, &previous))
                        return;
                }
            }
        }
    }
}

static void collision(struct packet *p)
{
    const bool reverse = p->profile == 8;
    struct rsp_patches previous = {0};
    for (unsigned ph = 0; ph < 6; ++ph) {
        for (unsigned step = 0; step < 21; ++step) {
            /* Move only the entry into the NOP runway. The CPU sets
               SIG2 while the RSP clears it from one fixed IMEM PC. */
            const unsigned advance = 99 + (reverse ? 20 - step : step);
            for (unsigned arm = 0; arm < 3; ++arm) {
                const unsigned selected = reverse ? 2 - arm : arm;
                for (unsigned init = 0; init < 2; ++init) {
                    struct visit v = {
                        .target = selected ? COMMAND : SHAM,
                        .probe = selected == 1 ? NO_PROBE : SIGNAL,
                        .slot = selected == 1 ? 0 : 64,
                        .phase = reverse ? 5 - ph : ph,
                        .advance = advance,
                        .initial_signal = init ^ reverse,
                    };
                    if (!take(p, v, &previous))
                        return;
                }
            }
        }
    }
}

static void response_curve(struct packet *p)
{
    static const uint8_t ages[] = {
        55, 68, 77, 84, 90, 96, 102, 108, 111, 114, 120, 132, 138, 141, 144, 147, 150,
        153, 156, 159, 162, 165, 168, 171, 174, 180, 207,
    };
    const bool reverse = p->profile == 10;
    struct rsp_patches previous = {0};
    for (unsigned ph = 0; ph < 6; ++ph) {
        for (unsigned le = 0; le < 3; ++le) {
            for (unsigned step = 0; step < sizeof ages; ++step) {
                const unsigned age = ages[reverse ? sizeof ages - 1 - step : step];
                const unsigned targets = age == 55 || age == INTERIOR_AGE || age == 207 ? DPC : STATUS;
                for (unsigned j = 0; j < targets; ++j) {
                    const struct visit v = {
                        .length = reverse ? 2 - le : le,
                        .target = reverse ? targets - 1 - j : j,
                        .phase = reverse ? 5 - ph : ph,
                        .advance = LOAD_AGE - age,
                    };
                    if (!take(p, v, &previous))
                        return;
                }
            }
        }
    }
}

static void visibility(struct packet *p)
{
    const bool reverse = !(p->profile & 1), signal = p->profile >= 13;
    static const uint8_t slots[] = {
        49, 52, 58, 61, 64, 65, 66, 67, 68, 70, 75, 80,
        85, 90, 96, 102, 106, 108, 110, 112, 115, 120, 126, 137,
    };
    struct rsp_patches previous = {0};
    for (unsigned ph = 0; ph < 6; ++ph) {
        for (unsigned le = 0; le < 3; ++le) {
            for (unsigned k = 0; k < sizeof slots; ++k) {
                const unsigned slot = slots[reverse ? sizeof slots - 1 - k : k];
                for (unsigned t = 0; t < 2; ++t) {
                    for (unsigned i = 0; i < 2; ++i) {
                        const struct visit v = {
                            .length = reverse ? 2 - le : le,
                            .target = (i ^ reverse) ? DMEM : SHAM,
                            .probe = signal ? SIGNAL : PUBLISH,
                            .slot = slot,
                            .phase = reverse ? 5 - ph : ph,
                            .advance = LOAD_AGE - INTERIOR_AGE,
                            .initial_signal = signal,
                            .tap_slot = (t ^ reverse) ? slot + 1 : slot - 1,
                        };
                        if (!take(p, v, &previous))
                            return;
                    }
                }
            }
        }
    }
}

static void move_issue(struct packet *p)
{
    static const uint8_t ages[] = {102, INTERIOR_AGE, 126};
    static const uint8_t slots[] = {60, 66, 72, 90, 91, 92, 93, 94, 95, 96, 97, 98};
    const bool reverse = !(p->profile & 1);
    struct rsp_patches previous = {0};
    for (unsigned ph = 0; ph < 3; ++ph) {
        for (unsigned le = 0; le < 2; ++le) {
            const unsigned length = reverse ? 2 - le : 1 + le;
            for (unsigned a = 0; a < sizeof ages; ++a) {
                const unsigned age = ages[reverse ? sizeof ages - 1 - a : a];
                for (unsigned i = 0; i < sizeof slots; ++i) {
                    unsigned slot = slots[reverse ? sizeof slots - 1 - i : i];
                    if (length == 2 && slot >= 90)
                        slot += 14;
                    for (unsigned j = 0; j < 4; ++j) {
                        const unsigned arm = reverse ? 3 - j : j;
                        for (unsigned t = 0; t < 2; ++t) {
                            const struct visit v = {
                                .length = length,
                                .target = (t ^ reverse) ? DMEM : SHAM,
                                .probe = arm & 2 ? READ_END : PUBLISH,
                                .slot = arm & 2 ? 0 : slot,
                                .phase = reverse ? 2 - ph : ph,
                                .advance = LOAD_AGE - age,
                                .tap_slot = arm & 1 ? slot + 1 : slot - 1,
                            };
                            if (!take(p, v, &previous))
                                return;
                        }
                    }
                }
            }
        }
    }
}

static void record(struct accu_result *result)
{
    (void)result;
    struct packet *const p = &PACKET;
    accu_probe_capture(ID, p, offsetof(struct packet, rows) + p->count * sizeof *p->rows);
}

static void finish(struct accu_result *result, struct packet *p)
{
    if (p->count != p->expected)
        p->flags |= BAD_SETUP;
    for (unsigned i = 0; i < p->count; ++i) {
        const struct row *const r = &p->rows[i];
        const unsigned expected = expected_window(&r->visit);
        uint32_t cycles;
        if (expected && !(r->flags & (BAD_SETUP | BAD_PHASE)) &&
            accu_count_phase_cycles(r->clock.access, &cycles))
            accu_timing_in_range(cycles, expected, expected);
    }
    accu_exact_scored(result, p->flags, BAD_TIMING);
}

static void test_sp_blocked_release(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;

    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    struct packet *const p = &PACKET;
    memset(p, 0, offsetof(struct packet, rows));
    p->magic = MAGIC;
    p->version = 3;
    p->stride = sizeof *p->rows;
    p->elapsed = TICKS_READ();
    p->profile = accu_test_argument();
    static const uint16_t visits[] = {
        372, 1818, 1818, 1692, 1692, 1656, 1656, 756, 756, 1566, 1566, 1728, 1728, 1728, 1728, 1728, 1728,
    };
    p->expected = visits[p->profile];
    p->source = DMA_SOURCE;
    p->dest = DMA_DEST;
    p->phase_pc = RCS_CPU + 4 * (rcs_cpu_release - rcs_cpu);
    p->load_pc = RCS_CPU + 4 * (rcs_cpu_load - rcs_cpu);
    p->imem = SBR_IMEM;
    p->dma_slot = SBR_DMA_SLOT;
    p->tail = SBR_TAIL;
    accu_after_cleanup(record);
    const unsigned bytes = 4 * (rcs_cpu_end - rcs_cpu);
    if (!accu_probe_quiet_ntsc_video() || !accu_guard_rcp_origin(&p->origin) ||
        accu_refresh_devices_busy() || bytes > 0x800) {
        p->flags |= BAD_SETUP;
    } else {
        *mask = 0x5556; /* Route only SP BREAK to the polled CPU Cause bit. */
        *sp_status = STAGE_SP;
        stage_words(p->source, DMA_MAX);
        uint32_t image[0x800 / 4];
        memcpy(image, rcs_cpu, bytes);
        const bool positive = collision_profile(p->profile);
        if (positive) {
            image[rcs_cpu_load - rcs_cpu] = *sbr_control_offer;
            image[rcs_cpu_seed - rcs_cpu] = *sbr_control_seed;
        }
        accu_install_code((void *)RCS_CPU, image, bytes);
        if (positive)
            collision(p);
        else if (p->profile >= 15)
            move_issue(p);
        else if (p->profile >= 11)
            visibility(p);
        else if (p->profile >= 9)
            response_curve(p);
        else if (p->profile)
            probe_sweep(p);
        else
            compact(p);
    }
    p->elapsed = TICKS_READ() - p->elapsed;
    finish(result, p);
}

static const struct accu_parameter_range ranges[] = {
    {1, 2, 1, "Frozen END probe in reciprocal order"},
    {3, 4, 1, "Independent RSP BUSY taps in reciprocal order"},
    {5, 6, 1, "RSP SP signal probe in reciprocal order"},
    {7, 8, 1, "Positive control for colliding SP_STATUS commands"},
    {9, 10, 1, "CPU issue sweep through both DMA releases"},
    {11, 12, 1, "Frozen END visibility at neighboring RSP slots"},
    {13, 14, 1, "SP signal visibility at neighboring RSP slots"},
    {15, 16, 1, "Shift CPU issue with and without RSP END publication"},
};
static const struct accu_parameters parameters = {.ranges = ranges, .range_count = sizeof ranges / sizeof *ranges};
const struct accu_test_meta accu_meta_4125 = {.parameters = &parameters};

#include "sp_blocked_residues.inc"

ACCU_TEST_TABLE(accu_sp_blocked_release_tests) = {
    {SRS_ID, "rcp.sp-blocked-load-issue-residues", test_sp_blocked_residues,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI | ACCU_TEST_RCP_PHASE_ENTRY, .meta = &accu_meta_4133},
    {ID, "rcp.sp-blocked-load-release (CPU clocks)", test_sp_blocked_release,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI | ACCU_TEST_RCP_PHASE_ENTRY, .meta = &accu_meta_4125},
    {0},
};
