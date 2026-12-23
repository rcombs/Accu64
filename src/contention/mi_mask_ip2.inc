#include "cpu/count_phase.h"
#include "mi_mask_ip2_layout.h"
#include "pi/cart_rom.h"

/* The raw VI interrupt remains pending with the beam stopped. Repeated
 * visits replace one NOP after the mask SW with MFC0 Cause, so a poll or
 * a device read cannot drain the mask write ahead of the observation. */
enum {
    MID_ID = 2676, MID_MAGIC = 0x4d494431, /* MID1 */
    MID_SP_SCOPE = 1, MID_PI_SCOPE = 2,
    MID_SP = 0, MID_PI, MID_ENGINES,
    MID_ORDERS = 2, MID_AGES = 2, MID_PHASES = 6, MID_POLARITIES = 2, MID_STATES = 2,
    MID_OFFSETS = 23, MID_SHAM = 64 + 1, MID_PRESSURE, MID_TAPS = MID_OFFSETS + 2,
    MID_FULL_ROWS = MID_ORDERS * MID_AGES * MID_PHASES * MID_POLARITIES * MID_STATES * MID_TAPS,
    MID_SP_BYTES = 4 * 4096, MID_PI_BYTES = 4096, MID_CART = 0x10000000,
    MID_VI_CLEAR = 0x40, MID_VI_SET = 0x80, MID_PI_IRQ = 0x10, MID_SP_IRQ = 1,
    MID_PI_DMA_BUSY = 1, MID_PI_BUSY = 3, MID_PI_ERROR = 4, MID_PI_INTERRUPT = 8,
    MID_BANK = 0x10000, MID_REFRESH = 0x20000, MID_SEED = 0x749a38df,
    MID_GUARD = 0x12db47b6, MID_QUIET_WORD = 0xa9716473, MID_IDLE_CLOCKS = 69,
};
static const uint8_t mid_taps[MID_TAPS] = {
    1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 18, 20, 22, 24, 32, 48, 64,
    MID_SHAM, MID_PRESSURE,
};
static const uint8_t mid_compact_taps[] = {11, 12, 13, MID_SHAM, MID_PRESSURE};
static const uint8_t mid_compact_phases[] = {0, 1};
static const uint16_t mid_ages[MID_ENGINES][MID_AGES] = {{192, 208}, {1170, 1190}};
/* The cartridge header supplies these Domain 1 timings. Match PI
   buffering in every boot and return the caller's settings afterward. */
static const uint32_t mid_domain[4] = {0x40, 0x12, 7, 3};
#define MID_TEXT __attribute__((noipa, section(".text.accu64.after_scopes.final.164.mi_mask_ip2")))
#define MID_CODE ACCU_SCRATCH(paced_wrap_code)
#define MID_SOURCE ACCU_SCRATCH(rsp_progress_source)
#define MID_PI_DEST (MID_SOURCE + 0x5000)
#define MID_PI_EXPECT (MID_SOURCE + 0x7000)
#define MID_SP_BACKUP (MID_SOURCE + 0x9000)
#define MID_PRIME (MID_SOURCE + 0xb000)
#define MID_LOAD (MID_SOURCE + 0xb800)
#define MID_PACKET (*(struct mid_packet *)ACCU_SCRATCH(probe_packet))

struct mid_clock {
    uint32_t edge[2], ri, launch[2], early[2], stamps[6], value, late[2];
};
struct mid_issue {
    uint32_t launch, launch_word, status, cursor, age, target, word, phase, origin, prime;
};
struct mid_irq { uint32_t raw, mask, cause; };
struct mid_row {
    uint8_t order, device, age, phase, clear, active, tap, flags;
    struct mid_clock clock;
    struct mid_irq before, after;
    uint32_t end, ri_after;
};
struct mid_packet {
    uint32_t magic, version, stride, count, expected, flags, profile, elapsed;
    uint32_t code, launch, issue, origin, reference, mask_saved, mask_restored, cpu_status;
    uint32_t initial_mi, final_mi, vi_control, horizontal, vertical, cart, source, dest;
    uint32_t pi_domain[4], ages[MID_ENGINES][MID_AGES];
    struct mid_row rows[MID_FULL_ROWS];
};

static volatile uint32_t *const mid_sp = (void *)0xa4040000u;
static volatile uint32_t *const mid_dmem = (void *)0xa4000000u;
static volatile uint32_t *const mid_pi = (void *)0xa4600000u;
static volatile const uint32_t *const mid_ri = (void *)0xa4700010u;
static uint32_t mid_saved_vi[14], mid_saved_sp[2], mid_saved_pi[2], mid_saved_domain[4];
extern const uint32_t mid_image[], mid_end[], mid_launch[], mid_issue[];
extern const uint32_t mid_probe_op[], mid_load_op[], mid_use_op[];
typedef bool mid_worker(struct mid_clock *, const struct mid_issue *);

ACCU_SCRATCH_BEFORE(paced_wrap_code, rsp_progress_source);
_Static_assert(0xc000 <= ACCU_rsp_progress_source_BYTES && 0x5000 > MID_SP_BYTES &&
               ACCU_rsp_progress_source_OFFSET + 0xc000 <= ACCU_probe_packet_OFFSET &&
               sizeof(struct mid_clock) == MID_CLOCK_BYTES &&
               offsetof(struct mid_clock, stamps) == MID_STAMPS &&
               offsetof(struct mid_clock, late) == MID_LATE && sizeof(struct mid_issue) == 40 &&
               sizeof(struct mid_row) == 104 && offsetof(struct mid_packet, rows) == 128 &&
               sizeof MID_PACKET <= ACCU_probe_packet_BYTES, "MID1 sampler and trace layout");

static inline void mid_barrier(void)
{
    __asm__ volatile("sync" ::: "memory");
}

static MID_TEXT bool mid_idle(volatile const uint32_t *state, unsigned bits)
{
    const uint32_t start = TICKS_READ();
    do {
        if (!(*state & bits))
            return true;
    } while (TICKS_READ() - start < TICKS_FROM_MS(20));
    return false;
}

static struct mid_irq mid_snapshot(void)
{
    const uint32_t raw = *pending;
    const uint32_t enabled = *mask;
    return (struct mid_irq){raw, enabled, cause() & IP2};
}

static MID_TEXT void mid_restore(void)
{
    struct mid_packet *const p = &MID_PACKET;
    *mask = MI_CLEAR_MASK;
    if (mid_idle(&mid_sp[4], SP_STATUS_DMA_BUSY | SP_STATUS_DMA_FULL)) {
        const uint32_t *const backup = (const void *)MID_SP_BACKUP;
        for (unsigned i = 0; i < 4096 / 4; ++i)
            mid_dmem[i] = backup[i];
        mid_sp[0] = mid_saved_sp[0];
        mid_sp[1] = mid_saved_sp[1];
    } else {
        p->flags |= BAD_RESTORE;
    }

    if (!mid_idle(&mid_pi[4], MID_PI_BUSY)) {
        mid_pi[4] = 1;
        mid_barrier();
        p->flags |= BAD_RESTORE;
    }
    if (!(p->initial_mi & MID_PI_IRQ))
        mid_pi[4] = 2;
    mid_pi[0] = mid_saved_pi[0];
    mid_pi[1] = mid_saved_pi[1];
    for (unsigned i = 0; i < 4; ++i)
        mid_pi[5 + i] = mid_saved_domain[i];

    accu_vi_stop_scanout();
    for (unsigned i = 1; i < 14; ++i)
        if (i != 4)
            vi[i] = mid_saved_vi[i];
    if (!(p->initial_mi & MI_VI))
        ack_vi();
    vi[0] = mid_saved_vi[0];
    uint32_t command = 0;
    for (unsigned i = 0; i < 6; ++i)
        command |= (p->mask_saved & (1u << i) ? 2u : 1u) << (2 * i);
    *mask = command;
    mid_barrier();
    p->mask_restored = *mask;
    p->final_mi = *pending;
    if (p->mask_restored != p->mask_saved ||
            ((p->initial_mi ^ p->final_mi) & (MI_VI | MID_PI_IRQ | MID_SP_IRQ)))
        p->flags |= BAD_RESTORE;
}

static MID_TEXT bool mid_prepare(struct mid_packet *p)
{
    for (unsigned i = 0; i < 14; ++i)
        mid_saved_vi[i] = vi[i];
    for (unsigned i = 0; i < 2; ++i) {
        mid_saved_sp[i] = mid_sp[i];
        mid_saved_pi[i] = mid_pi[i];
    }
    uint32_t *const backup = (void *)MID_SP_BACKUP;
    for (unsigned i = 0; i < 4096 / 4; ++i)
        backup[i] = mid_dmem[i];
    for (unsigned i = 0; i < 4; ++i)
        mid_saved_domain[i] = mid_pi[5 + i];
    accu_on_cleanup(mid_restore);
    for (unsigned i = 0; i < 4; ++i) {
        mid_pi[5 + i] = mid_domain[i];
        p->pi_domain[i] = mid_pi[5 + i];
    }
    if (memcmp(p->pi_domain, mid_domain, sizeof mid_domain))
        return false;

    *mask = MI_CLEAR_MASK;
    mid_barrier();
    if (!accu_read_rom(MID_PI_EXPECT, p->cart, MID_PI_BYTES) ||
            !accu_probe_quiet_ntsc_video())
        return false;

    /* Preserve an inherited raw VI latch. Otherwise acquire a real
       line compare with both windows closed, then freeze the beam. */
    vi[3] = MIM_COMPARE;
    vi[0] = VI_CONTROL;
    mid_barrier();
    const uint32_t start = TICKS_READ();
    while (!(*pending & MI_VI) && TICKS_READ() - start < TICKS_FROM_MS(40)) {}
    accu_vi_stop_scanout();
    mid_barrier();
    p->vi_control = vi[0];
    p->horizontal = vi[9];
    p->vertical = vi[10];
    if (!(*pending & MI_VI) || (p->vi_control & 3) || p->horizontal || p->vertical != EMPTY)
        return false;

    uint32_t *const sp_source = (void *)MID_SOURCE;
    for (unsigned i = 0; i < MID_SP_BYTES / 4; ++i)
        sp_source[i] = MID_SEED ^ (i * 0x01020481u);
    data_cache_hit_writeback(sp_source, MID_SP_BYTES);
    *(volatile uint32_t *)UncachedAddr(MID_PRIME) = MID_SEED;
    *(volatile uint32_t *)UncachedAddr(MID_LOAD) = MID_QUIET_WORD;
    mid_barrier();
    return true;
}

static MID_TEXT void mid_install(unsigned tap, size_t bytes)
{
    uint32_t code[ACCU_paced_wrap_code_BYTES / 4];
    memcpy(code, mid_image, bytes);
    uint32_t *const issue = code + (mid_issue - mid_image);
    if (tap == MID_PRESSURE) {
        issue[0] = *mid_load_op;
        issue[1] = *mid_use_op;
    } else {
        issue[tap == MID_SHAM ? MID_SLED_WORDS : tap] = *mid_probe_op;
    }
    accu_install_code(MID_CODE, code, bytes);
}

static MID_TEXT void mid_stage(const struct mid_row *r, const struct mid_packet *p)
{
    *mask = r->clear ? MID_VI_SET : MID_VI_CLEAR;
    if (r->device == MID_SP) {
        for (unsigned i = 0; i < 4096 / 4; ++i)
            mid_dmem[i] = MID_GUARD;
        mid_sp[0] = 0;
        mid_sp[1] = p->source;
    } else {
        memset(MID_PI_DEST, 0xa5, MID_PI_BYTES);
        data_cache_hit_writeback_invalidate(MID_PI_DEST, MID_PI_BYTES);
        volatile uint32_t *const backing = (void *)UncachedAddr(MID_PI_DEST);
        backing[-1] = backing[MID_PI_BYTES / 4] = MID_GUARD;
        mid_pi[0] = p->dest;
        mid_pi[1] = p->cart;
    }
    mid_barrier();
}

static MID_TEXT unsigned mid_payload(const struct mid_row *r, const struct mid_packet *p)
{
    if (r->device == MID_SP) {
        const unsigned tail = (MID_SP_BYTES - 4096) / 4;
        for (unsigned i = 0; i < 4096 / 4; ++i)
            if (mid_dmem[i] != (r->active ? MID_SEED ^ ((tail + i) * 0x01020481u) : MID_GUARD))
                return BAD_SAMPLE;
        if (r->active && (r->end != p->source + MID_SP_BYTES || mid_sp[0]))
            return BAD_SAMPLE;
    } else {
        const volatile uint32_t *const backing = (void *)UncachedAddr(MID_PI_DEST);
        const volatile uint32_t *const expected = (void *)UncachedAddr(MID_PI_EXPECT);
        for (unsigned i = 0; i < MID_PI_BYTES / 4; ++i)
            if (backing[i] != (r->active ? expected[i] : 0xa5a5a5a5u))
                return BAD_SAMPLE;
        if (backing[-1] != MID_GUARD || backing[MID_PI_BYTES / 4] != MID_GUARD ||
                (r->active && (r->end != p->dest + MID_PI_BYTES || mid_pi[1] != p->cart + MID_PI_BYTES)))
            return BAD_SAMPLE;
    }
    return 0;
}

static MID_TEXT bool mid_trial(struct mid_packet *p, struct mid_row *r)
{
    const bool sp = r->device == MID_SP;
    const bool pressure = r->tap == MID_PRESSURE;
    const bool action = r->tap != MID_SHAM && !pressure;
    const unsigned wanted = r->clear ? 0 : MI_VI;
    volatile uint32_t *const engine = sp ? mid_sp : mid_pi;
    const unsigned busy = sp ? SP_STATUS_DMA_BUSY : MID_PI_DMA_BUSY;
    const unsigned pending_dma = sp ? 0 : MID_PI_IRQ;
    mid_stage(r, p);
    r->before = mid_snapshot();
    if (!(r->before.raw & MI_VI) || r->before.mask != (r->clear ? MI_VI : 0) ||
            r->before.cause != (r->clear ? IP2 : 0)) {
        /* The MMIO echo is immediate. Allow the synchronizer to settle
           during setup before taking the pre-offer state. */
        const uint32_t start = TICKS_READ();
        while (TICKS_READ() - start < 64) {}
        r->before = mid_snapshot();
        if (!(r->before.raw & MI_VI) || r->before.mask != (r->clear ? MI_VI : 0) ||
                r->before.cause != (r->clear ? IP2 : 0)) {
            r->flags = BAD_IRQ;
            return false;
        }
    }

    const struct mid_issue plan = {
        .launch = (uintptr_t)&engine[r->active ? (sp ? 2 : 3) : 4],
        .launch_word = r->active ? (sp ? MID_SP_BYTES : MID_PI_BYTES) - 1 : 0,
        .status = (uintptr_t)&engine[4], .cursor = (uintptr_t)&engine[sp ? 1 : 0],
        .age = mid_ages[r->device][r->age],
        .target = pressure ? (uintptr_t)UncachedAddr(MID_LOAD) : (uintptr_t)mask,
        .word = action ? (r->clear ? MID_VI_CLEAR : MID_VI_SET) : 0,
        .phase = r->phase, .origin = p->origin, .prime = (uintptr_t)UncachedAddr(MID_PRIME),
    };
    if (!((mid_worker *)MID_CODE)(&r->clock, &plan)) {
        r->flags = BAD_ANCHOR;
        return false;
    }

    if (!mid_idle(&engine[4], sp ? SP_STATUS_DMA_BUSY | SP_STATUS_DMA_FULL : MID_PI_BUSY)) {
        r->flags = BAD_SETUP;
        return false;
    }
    r->end = engine[sp ? 1 : 0];
    r->ri_after = *mid_ri;
    r->after = mid_snapshot();
    unsigned flags = mid_payload(r, p);
    if (r->after.mask != (action ? wanted : r->before.mask) ||
            r->after.cause != (r->after.mask ? IP2 : 0) ||
            (r->after.raw & ~pending_dma) != (r->before.raw & ~pending_dma) ||
            (r->active && !sp && (!(r->after.raw & MID_PI_IRQ) || !(engine[4] & MID_PI_INTERRUPT))) ||
            (!sp && engine[4] & MID_PI_ERROR))
        flags |= BAD_IRQ;

    const struct mid_clock *const c = &r->clock;
    const uint32_t *const s = c->stamps;
    uint32_t clocks;
    if (!accu_count_phase_cycles(s, &clocks) || !(c->ri & MID_BANK) || !(c->ri & MID_REFRESH) ||
            ((c->ri ^ r->ri_after) & ~MID_BANK) || c->edge[1] - c->edge[0] > 64 ||
            s[2] - c->launch[0] + 8 - plan.age > 24 ||
            2 * ((s[2] - p->origin) % 3) + s[1] - s[0] - 1 != r->phase)
        flags |= BAD_ANCHOR;
    if (!!(c->early[0] & busy) != !!r->active || !!(c->late[0] & busy) != !!r->active ||
            (r->active && sp && (c->early[1] == p->source || c->late[1] < c->early[1])) ||
            (r->active && !sp && c->late[1] < p->dest + 128))
        flags |= BAD_SETUP;
    if (pressure ? c->value != MID_QUIET_WORD : !action && (c->value & IP2) != r->before.cause)
        flags |= BAD_SAMPLE;
    if (!sp && !(p->initial_mi & MID_PI_IRQ)) {
        mid_pi[4] = 2;
        mid_barrier();
        if (*pending & MID_PI_IRQ)
            flags |= BAD_IRQ;
    }
    r->flags = flags;
    return true;
}

static MID_TEXT bool mid_run_group(struct mid_packet *p, unsigned order, unsigned device, unsigned age,
                                    unsigned phase, unsigned clear, size_t bytes)
{
    const bool full = p->profile != 0;
    const unsigned taps = full ? sizeof mid_taps : sizeof mid_compact_taps;
    for (unsigned n = 0; n < taps; ++n) {
        const unsigned index = order ? taps - n - 1 : n;
        const unsigned tap = full ? mid_taps[index] : mid_compact_taps[index];
        mid_install(tap, bytes);
        for (unsigned i = 0; i < MID_STATES; ++i) {
            struct mid_row *const r = &p->rows[p->count++];
            *r = (struct mid_row){.order = order, .device = device, .age = age, .phase = phase,
                                  .clear = clear, .active = order ^ i, .tap = tap};
            const bool finished = mid_trial(p, r);
            p->flags |= r->flags;
            if (!finished)
                return false;
        }
    }
    return true;
}

struct mid_bracket { int old, new; };

static bool mid_matched(const struct mid_clock *idle, const struct mid_clock *busy)
{
    const uint32_t i0 = idle->stamps[2] - idle->edge[1], i1 = idle->stamps[2] - idle->edge[0];
    const uint32_t b0 = busy->stamps[2] - busy->edge[1], b1 = busy->stamps[2] - busy->edge[0];
    return i0 <= b1 && b0 <= i1 && idle->ri == busy->ri;
}

static MID_TEXT void mid_grade(struct accu_result *result, struct mid_packet *p)
{
    const unsigned taps = p->profile ? sizeof mid_taps : sizeof mid_compact_taps;
    for (unsigned i = 0; i < p->count; i += taps * MID_STATES) {
        struct mid_bracket bound[MID_STATES] = {{0}};
        for (unsigned j = 0; j < taps * MID_STATES; j += MID_STATES) {
            const struct mid_row *const pair = &p->rows[i + j];
            const struct mid_row *const idle = &pair[pair[0].active];
            const struct mid_row *const busy = &pair[!pair[0].active];
            uint32_t parked_cycles, busy_cycles;
            if (!mid_matched(&idle->clock, &busy->clock) ||
                    !accu_count_phase_cycles(idle->clock.stamps, &parked_cycles) ||
                    !accu_count_phase_cycles(busy->clock.stamps, &busy_cycles)) {
                p->flags |= BAD_ANCHOR;
                continue;
            }

            /* The uncached pressure load is a separate visit. For PI,
               the first age is in the first RDRAM burst and the second
               sees its subsequent row state. */
            if (idle->tap == MID_PRESSURE) {
                const int difference = (int)busy_cycles - (int)parked_cycles;
                accu_timing_check(result, parked_cycles, 109, 110);
                if (idle->device == MID_SP)
                    accu_timing_check(result, difference, idle->age ? 11 : 18, idle->age ? 22 : 30);
                else
                    accu_timing_check(result, difference, idle->age ? 2 : 18, idle->age ? 4 : 36);
                continue;
            }

            accu_timing_check(result, parked_cycles, MID_IDLE_CLOCKS, MID_IDLE_CLOCKS);
            accu_timing_check(result, (int)busy_cycles - (int)parked_cycles, 0, 0);
            if (idle->tap == MID_SHAM)
                continue;

            /* UM §§14.2 and 14.5.1 describe CPU external interrupts.
               These are Cause sample slots. The pin-to-Cause propagation
               and ordinary CP0 read pipeline are shared by both arms. */
            const unsigned first = 12 + (idle->phase % 3 == 1);
            const unsigned first_min = p->reference ? first : 12;
            const unsigned last_max = p->reference ? first - 1 : 12;
            const struct mid_row *const state[MID_STATES] = {idle, busy};
            for (unsigned active = 0; active < MID_STATES; ++active) {
                const struct mid_row *const r = state[active];
                const int tap = r->tap;
                const bool changed = (r->clock.value & IP2) != r->before.cause;
                if (changed) {
                    accu_timing_check(result, tap, first_min, MID_SLED_WORDS);
                    if (!bound[active].new || tap < bound[active].new)
                        bound[active].new = tap;
                } else {
                    accu_timing_check(result, tap, 1, last_max);
                    if (tap > bound[active].old)
                        bound[active].old = tap;
                }
            }
        }

        if (bound[0].old && bound[1].old)
            accu_timing_check(result, bound[1].old - bound[0].old, 0, 0);
        if (bound[0].new && bound[1].new)
            accu_timing_check(result, bound[1].new - bound[0].new, 0, 0);
    }
    if (p->flags)
        accu_exact(result, p->flags, 0);
}

static void mid_capture(struct accu_result *result)
{
    struct mid_packet *const p = &MID_PACKET;
    p->elapsed = TICKS_READ() - p->elapsed;
    if (p->flags & BAD_RESTORE)
        accu_exact(result, p->flags, 0);
    accu_probe_capture(MID_ID, p, offsetof(struct mid_packet, rows) + p->count * sizeof(*p->rows));
}

static MID_TEXT void mid_test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    const unsigned profile = accu_test_argument();
    const size_t bytes = (mid_end - mid_image) * sizeof(*mid_image);
    struct mid_packet *const p = &MID_PACKET;
    memset(p, 0, offsetof(struct mid_packet, rows));
    p->magic = MID_MAGIC;
    p->version = 2;
    p->profile = profile;
    p->stride = sizeof(*p->rows);
    p->expected = profile ? MID_FULL_ROWS : MID_ENGINES * MID_POLARITIES * MID_STATES *
                                            sizeof mid_compact_taps * sizeof mid_compact_phases;
    p->elapsed = TICKS_READ();
    p->code = (uintptr_t)MID_CODE;
    p->launch = p->code + (mid_launch - mid_image) * 4;
    p->issue = p->code + (mid_issue - mid_image) * 4;
    p->cart = MID_CART;
    p->source = PhysicalAddr(MID_SOURCE);
    p->dest = PhysicalAddr(MID_PI_DEST);
    for (unsigned device = 0; device < MID_ENGINES; ++device)
        for (unsigned age = 0; age < MID_AGES; ++age)
            p->ages[device][age] = mid_ages[device][age];
    C0_WRITE_STATUS(C0_STATUS() & ~INTERRUPT_MASK);
    p->cpu_status = C0_STATUS();
    if (!mid_idle(&mid_pi[4], MID_PI_BUSY) || !quiet() ||
            (mid_pi[4] & MID_PI_ERROR) || !bytes || bytes > ACCU_paced_wrap_code_BYTES) {
        accu_exact(result, BAD_SETUP, 0);
        return;
    }
    p->initial_mi = *pending;
    p->mask_saved = *mask;
    accu_after_cleanup(mid_capture);
    p->reference = accu_rdp_entry_phase(&p->origin);
    if (!p->reference)
        p->origin = TICKS_READ();
    if (!mid_prepare(p)) {
        p->flags = BAD_SETUP;
        goto finish;
    }

    if (profile) {
        for (unsigned order = 0; order < MID_ORDERS; ++order)
            for (unsigned a = 0; a < MID_AGES; ++a)
                for (unsigned c = 0; c < MID_POLARITIES; ++c)
                    for (unsigned s = 0; s < MID_PHASES; ++s)
                        if (!mid_run_group(p, order, profile - 1, order ? MID_AGES - a - 1 : a,
                                           order ? MID_PHASES - s - 1 : s, order ^ c, bytes))
                            goto finish;
    } else {
        for (unsigned device = 0; device < MID_ENGINES; ++device)
            for (unsigned clear = 0; clear < MID_POLARITIES; ++clear)
                for (unsigned i = 0; i < sizeof mid_compact_phases; ++i)
                    if (!mid_run_group(p, 0, device, 0, mid_compact_phases[i], clear, bytes))
                        goto finish;
    }

finish:
    accu_exact(result, p->flags, 0);
    if (!p->flags)
        mid_grade(result, p);
}

static const struct accu_parameter_range mid_ranges[] = {
    {MID_SP_SCOPE, MID_SP_SCOPE, 1, "SP DMA and parked IP2 phase sweep"},
    {MID_PI_SCOPE, MID_PI_SCOPE, 1, "PI DMA and parked IP2 phase sweep"},
};
static const struct accu_parameters mid_parameters = {
    .ranges = mid_ranges, .range_count = sizeof mid_ranges / sizeof *mid_ranges,
};
const struct accu_test_meta accu_meta_2676 = {.parameters = &mid_parameters};
