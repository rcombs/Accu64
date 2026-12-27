#include "pif_zero_timer_layout.h"

#define PZT_TEXT __attribute__((noipa, section(".text.accu64.after_scopes.final.183.pif_zero_timer")))

enum {
    PZT_FORWARD = 7, PZT_REVERSE = 8, PZT_MAGIC = 0x505a5431, /* PZT1 */
    PZT_TURN_FORWARD = 0x13, PZT_TURN_REVERSE = 0x14, PZT_TURN_VERSION = 4,
    PZT_IP7 = 0x8000, PZT_MASK = 0xff01, PZT_STATUS_REJECT = 0x0040001e,
    PZT_ZERO_WORDS = 16, PZT_PHASES = 6,
    PZT_TIMER_BUDGET = 150000000, PZT_EXPIRED = 256, PZT_GRADE = PRR_TIMING,
};
enum {
    PZT_NOP, PZT_IMEM, PZT_DMEM, PZT_SHAM, PZT_AFTER, PZT_CACHED_CONTROL, PZT_SP_CONTROL, PZT_REHEARSAL,
    PZT_LW_EARLY2, PZT_LW_EARLY1, PZT_LW_DELAY,
};
enum { PZT_MISS, PZT_INTERIOR, PZT_EDGE, PZT_RETURNED, PZT_CONTROL };
enum {
    PZT_EDGES = 3, PZT_STEPS = 8, PZT_ZERO_CELLS = (4 * PZT_EDGES + 1) * PZT_STEPS,
    PZT_MID_EDGE = 1,
    PZT_ROWS = 1 + (PZT_ZERO_CELLS + 6) * PZT_PHASES,
};
static const uint8_t pzt_turn_edges[] = {0, 1, 2, 7};
static const uint8_t pzt_turn_arms[] = {PZT_NOP, PZT_LW_EARLY2, PZT_LW_EARLY1, PZT_LW_DELAY, PZT_IMEM, PZT_DMEM};
enum {
    PZT_TURN_CUTS = 6, PZT_TURN_SW_CUTS = 4,
    PZT_TURN_PAIRS = (sizeof pzt_turn_arms - 2) * sizeof pzt_turn_edges * PZT_TURN_CUTS,
    PZT_TURN_STORES = 2 * PZT_TURN_SW_CUTS,
    PZT_TURN_ROWS = 1 + (PZT_TURN_PAIRS + PZT_TURN_STORES + 6) * PZT_PHASES,
    /* Move the late samples away from the next scan line by whole
       SI periods, keeping the late RI read on the same bus phase. */
    PZT_TURN_SLIDE = 16 * PRR_PERIOD,
};

struct pzt_trace {
    struct pzf_trace base;
    uint32_t status, offset, compare, launch[2], ri, ri_open;
    uint32_t entry, epc, cause, exception_sr, interrupt_compare, interrupt_ri, ack, return_cause;
};
struct pzt_row {
    uint32_t source, phase, deadline, target, flags, kind, word, aperture, words[2][3];
    struct pzt_trace trace;
};
struct pzt_cpu {
    uint32_t status, compare, cause, count, epc, taglo, taghi, vector[2], mask;
};
struct pzt_packet {
    uint32_t magic, version, profile, count, flags, elapsed, entry_pc, return_pc;
    uint32_t si[2], mi[2], dram[2], control[2], restored, image;
    struct pzt_cpu before, after;
    uint32_t original[2][3], words[2][3];
    uint32_t original_sp[PZT_STREAM_BYTES / 4];
    struct pzt_row rehearsal, rows[PZT_ROWS];
};

#define PZT_PACKET (*(struct pzt_packet *)ACCU_SCRATCH(probe_packet))
#define PZT_WORK (*(struct pzt_trace *)PZT_LIVE)
static bool pzt_installed;
extern const uint32_t pzt_image[], pzt_end[], pzt_slot[], pzt_return[], pzt_after[], pzt_store[], pzt_sham[];
extern const uint32_t pzt_irq[], pzt_fallback[], pzt_stream[];
extern const uint32_t pzt_warm_limit[], pzt_open_route[], pzt_mark[];
extern const uint32_t pzt_turn[], pzt_turn_early2[], pzt_turn_early1[], pzt_turn_slot[];
extern const uint32_t pzt_turn_save[], pzt_turn_end[], pzt_turn_lw[];
static const uint32_t pzt_data[2][3] = {
    {0x37eab552, 0x79318f26, 0xc94a174e}, {0xa9c54163, 0xd60259c8, 0x27b193de},
};

_Static_assert(PZT_LIVE == ACCU_SCRATCH_BASE + ACCU_cop1_zero_live_OFFSET &&
               sizeof PZT_WORK == PZT_TRACE_BYTES && sizeof PZT_WORK <= ACCU_cop1_zero_live_BYTES &&
               PZT_CACHED + PZT_STREAM_BYTES <= PZT_HANDLER + ACCU_cache_pressure_code_BYTES &&
               ((PZT_VECTOR ^ PRR_CODE) & 0x3fe0) != 0 &&
               ((PZT_HANDLER ^ PRR_CODE) & 0x3000) != 0,
               "PZT1 installed code, vector, live record and cached control are disjoint");
_Static_assert(offsetof(struct pzt_trace, status) == PZT_STATUS && offsetof(struct pzt_trace, ri) == PZT_RI &&
               offsetof(struct pzt_trace, entry) == PZT_ENTRY && offsetof(struct pzt_trace, ack) == PZT_ACK &&
               sizeof(struct pzt_row) == 224 && offsetof(struct pzt_packet, rehearsal) == 464 &&
               sizeof PZT_PACKET < sizeof PZF_PACKET && (unsigned)PZT_TURN_ROWS == PZT_ROWS,
               "PZT1 capture fits before saved PIF RAM");

static volatile uint32_t *pzt_scratch(unsigned bank)
{
    return (void *)(0xa40009fcu + bank * 0x1000);
}

PZT_TEXT static struct pzt_cpu pzt_cpu(void)
{
    const volatile uint32_t *const vector = UncachedAddr((void *)PZT_VECTOR);
    struct pzt_cpu s = {.status = C0_STATUS(), .compare = C0_COMPARE(), .cause = C0_CAUSE(), .count = C0_COUNT(),
                        .vector = {vector[0], vector[1]}, .mask = pzf_mi[3]};
    __asm__ volatile("mfc0 %0,$14; mfc0 %1,$28; mfc0 %2,$29"
                     : "=r"(s.epc), "=r"(s.taglo), "=r"(s.taghi) :: "memory");
    return s;
}

PZT_TEXT static void pzt_mask(unsigned bits)
{
    uint32_t command = 0;
    for (unsigned i = 0; i < 6; ++i)
        command |= (bits & (1u << i) ? 2u : 1u) << (2 * i);
    *(volatile uint32_t *)0xa430000cu = command;
    __asm__ volatile("sync" ::: "memory");
}

PZT_TEXT static void pzt_cleanup(void)
{
    struct pzt_packet *const p = &PZT_PACKET;
    const struct pzt_cpu *const s = &p->before;
    C0_WRITE_STATUS(s->status & ~PZT_MASK);
    if (pzt_installed) {
        accu_install_code((void *)PZT_VECTOR, s->vector, sizeof s->vector);
        C0_WRITE_COMPARE(s->compare);
        __asm__ volatile("mtc0 %0,$14; mtc0 %1,$28; mtc0 %2,$29; nop; nop; nop"
                         :: "r"(s->epc), "r"(s->taglo), "r"(s->taghi) : "memory");
        pzt_mask(s->mask);
        pzt_installed = false;
    }
    if (PZF_SAVED.staged) {
        if (!prr_idle(pzf_si[6], pzf_mi[2]) && !pzf_drain_store())
            p->flags |= PZF_RESTORE;
        for (unsigned i = 0; i < PZF_SAVED.staged; ++i)
            if (!pzf_store(i, PZF_SAVED.ram[i]))
                p->flags |= PZF_RESTORE;
        if (prr_idle(pzf_si[6], pzf_mi[2]))
            p->restored = pzf_ram_diff(false);
    }
    if (p->restored)
        p->flags |= PZF_RESTORE;
    accu_probe_restore_sp_video();
}

PZT_TEXT static void pzt_capture(struct accu_result *result)
{
    struct pzt_packet *const p = &PZT_PACKET;
    p->after = pzt_cpu();
    p->elapsed = p->after.count - p->before.count;
    p->si[1] = pzf_si[6];
    p->mi[1] = pzf_mi[2] & (PRR_MI_SI | 1);
    p->dram[1] = pzf_si[0];
    if (prr_idle(p->si[1], p->mi[1]))
        p->control[1] = pzf_ram[PZF_RAM_WORDS - 1];
    if (p->before.status != p->after.status || p->before.compare != p->after.compare ||
        ((p->before.cause ^ p->after.cause) & PZT_IP7) || p->before.mask != p->after.mask ||
        p->before.epc != p->after.epc || p->before.taglo != p->after.taglo || p->before.taghi != p->after.taghi ||
        memcmp(p->before.vector, p->after.vector, sizeof p->before.vector))
        p->flags |= PZF_RESTORE;
    if (p->image) {
        if (p->si[0] != p->si[1] || p->mi[0] != p->mi[1] || p->dram[0] != p->dram[1] ||
            p->control[0] != p->control[1])
            p->flags |= PRR_STATE;
        for (unsigned bank = 0; bank < 2; ++bank)
            for (unsigned word = 0; word < 3; ++word) {
                p->words[bank][word] = pzt_scratch(bank)[word];
                if (p->words[bank][word] != p->original[bank][word])
                    p->flags |= PZF_RESTORE;
            }
        const volatile uint32_t *const sp = (void *)PZT_SP;
        for (unsigned i = 0; i < PZT_STREAM_BYTES / 4; ++i)
            if (sp[i] != p->original_sp[i])
                p->flags |= PZF_RESTORE;
    }
    if (result->kind == ACCU_FAULT)
        p->flags |= PRR_SETUP;
    else
        accu_exact_scored(result, p->flags, PZT_GRADE);
    accu_probe_capture(MAP_PIF_BOOT_ROM, p, offsetof(struct pzt_packet, rows) + p->count * sizeof p->rows[0]);
}

PZT_TEXT static bool pzt_prepare(struct pzt_packet *p)
{
    p->si[0] = pzf_si[6];
    p->mi[0] = pzf_mi[2] & (PRR_MI_SI | 1);
    p->dram[0] = pzf_si[0];
    if (p->si[0] || p->mi[0] || accu_refresh_devices_busy())
        return false;
    if (!accu_probe_quiet_ntsc_video() || !accu_vi_start_scanout(0x13016, 0, 0x03ff0000) ||
        !(*pzf_ri & PRR_RI_ENABLE))
        return false;
    p->control[0] = pzf_ram[PZF_RAM_WORDS - 1];
    if (p->control[0] & 0xff)
        return false;
    for (unsigned i = 0; i < PZF_RAM_WORDS; ++i)
        PZF_SAVED.ram[i] = pzf_ram[i];
    if (PZF_SAVED.ram[PZF_RAM_WORDS - 1] != p->control[0])
        return false;
    for (unsigned i = 0; i < PZF_STUB_WORDS; ++i) {
        PZF_SAVED.staged = i + 1;
        if (!pzf_store(i, pzf_stub[i]))
            return false;
    }

    volatile uint32_t *const sp = (void *)PZT_SP;
    for (unsigned i = 0; i < PZT_STREAM_BYTES / 4; ++i) {
        p->original_sp[i] = sp[i];
        sp[i] = pzt_stream[i];
    }
    for (unsigned bank = 0; bank < 2; ++bank)
        for (unsigned word = 0; word < 3; ++word)
            p->original[bank][word] = pzt_scratch(bank)[word];
    p->image = 1;
    __asm__ volatile("sync" ::: "memory");
    accu_install_code((void *)PZT_CACHED, pzt_stream, PZT_STREAM_BYTES);
    uint32_t irq[PZT_HANDLER_BYTES / 4];
    memcpy(irq, pzt_irq, sizeof irq);
    memcpy(irq + (pzt_fallback - pzt_irq), p->before.vector, sizeof p->before.vector);
    accu_install_code((void *)PZT_HANDLER, irq, sizeof irq);
    const uint32_t vector[] = {0x08000000 | ((PZT_HANDLER >> 2) & 0x03ffffff), 0x401b4800};
    pzt_installed = true;
    pzt_mask(0);
    accu_install_code((void *)PZT_VECTOR, vector, sizeof vector);
    return true;
}

static bool pzt_data_arm(unsigned arm)
{
    return arm >= PZT_LW_EARLY2 && arm <= PZT_LW_DELAY;
}

PZT_TEXT static void pzt_install(unsigned arm, size_t bytes, bool turn)
{
    uint32_t image[PRR_CODE_BYTES / 4];
    memcpy(image, pzt_image, bytes);
    if (turn) {
        image[pzt_warm_limit - pzt_image] = (*pzt_warm_limit & 0xffff0000u) | bytes;
        image[pzt_open_route - pzt_image] = 0x08000000u | ((PRR_CODE + 4 * (pzt_turn - pzt_image)) >> 2 & 0x03ffffff);
        image[pzt_mark - pzt_image] = 0x08000000u | ((PRR_CODE + 4 * (pzt_turn_save - pzt_image)) >> 2 & 0x03ffffff);
        if (pzt_data_arm(arm)) {
            const uint32_t *const slots[] = {pzt_turn_early2, pzt_turn_early1, pzt_turn_slot};
            image[slots[arm - PZT_LW_EARLY2] - pzt_image] = *pzt_turn_lw;
        }
    }
    if (arm == PZT_IMEM || arm == PZT_DMEM) {
        const uint32_t *const delay = turn ? pzt_turn_slot : pzt_slot;
        image[delay - pzt_image] = *pzt_store;
    }
    if (arm == PZT_SHAM)
        image[pzt_slot - pzt_image] = *pzt_sham;
    if (arm == PZT_AFTER)
        image[pzt_after - pzt_image] = *pzt_store;
    accu_install_code(ACCU_SCRATCH(si_stream_code), image, bytes);
}

PZT_TEXT static unsigned pzt_validate(const struct pzt_packet *p, struct pzt_row *r, bool rehearsal)
{
    const struct pzt_trace *const s = &r->trace;
    const struct pzf_trace *const t = &s->base;
    const unsigned enabled = (p->before.status & ~PZT_MASK) | 0x8001;
    const int opening = p->version == 2 ? 16825 : 16825 - 2 * PZT_TURN_SLIDE;
    unsigned flags = 0;
    if (t->pre_status != p->si[0] || t->post_status != p->si[0] ||
        ((t->pre_mi | t->post_mi) & (PRR_MI_SI | 1)) || pzf_si[0] != p->dram[0] || pzf_mi[3])
        flags |= PRR_STATE;
    if (t->anchor_value != p->control[0] || t->witness[0] != PZF_TAG || pzf_ram_diff(true) ||
        (p->version != 2 && t->witness[1] != !pzt_data_arm(r->source)))
        flags |= PRR_VALUE;
    if (!prr_taps(t->anchor_open) || !prr_taps(t->anchor_close) || !prr_taps(t->open) || !prr_taps(t->close) ||
        s->launch[1] - s->launch[0] - 1 > 1 || s->compare - t->open[2] != r->deadline ||
        prr_clocks(t->anchor_close, 0, t->open, 2) != opening + (int)r->phase ||
        t->anchor_open[2] - t->quiet < PRR_QUIET || t->close[0] - t->open[2] > 8192 ||
        t->post_count - t->close[2] > 512)
        flags |= PRR_STAMPS;
    if (!(s->ri & PRR_RI_ENABLE) || t->line.upper - t->line.lower > PZF_LINE_BRACKET ||
        t->line.upper == t->line.lower || t->bank[1] - t->bank[0] > 128 ||
        !prr_clear_of_line(&t->line, t->anchor_open) || !prr_clear_of_line(&t->line, t->open))
        flags |= PRR_REFRESH;
    if (!(s->cause & PZT_IP7)) {
        r->kind = PZT_MISS;
        return flags;
    }
    if (rehearsal || (s->cause & 0xff7c) != PZT_IP7 || ((s->ack | s->return_cause) & PZT_IP7) ||
        s->exception_sr != (enabled | 2u) || s->compare != s->interrupt_compare ||
        s->entry - s->compare > 8192)
        flags |= PRR_STATE;
    const bool stream = r->source == PZT_CACHED_CONTROL || r->source == PZT_SP_CONTROL;
    const unsigned words = stream ? PZT_STREAM_WORDS : PZT_ZERO_WORDS;
    if (s->epc >= p->return_pc && s->epc < p->return_pc + 16) {
        r->kind = PZT_RETURNED;
    } else if (s->epc >= r->target && s->epc <= r->target + 4 * words) {
        r->word = (s->epc - r->target) / 4;
        r->kind = stream ? PZT_CONTROL : r->word >= 2 && r->word + 3 < words ? PZT_INTERIOR : PZT_EDGE;
        if (r->kind == PZT_INTERIOR && (s->cause >> 31))
            flags |= PRR_STATE;
    } else if (s->epc == PZT_CACHED + PZT_STREAM_WORDS * 4 ||
               s->epc == PZF_RAM || s->epc == p->return_pc - 8) {
        r->kind = PZT_EDGE;
    } else {
        flags |= PRR_STATE;
    }
    const unsigned open = s->ri_open - t->line.upper;
    const unsigned launch_line = open / PRR_LINE_COUNT;
    const unsigned irq_line = (s->entry - t->line.upper) / PRR_LINE_COUNT;
    const unsigned age = (s->entry - t->line.upper) % PRR_LINE_COUNT;
    r->aperture = launch_line == irq_line && s->ri == s->interrupt_ri && open % PRR_LINE_COUNT >= 192 &&
                  s->entry - s->ri_open < PRR_LINE_COUNT && age >= 192 && age <= PRR_LINE_COUNT - 192;
    return flags;
}

PZT_TEXT static void pzt_measure(struct pzt_packet *p, struct pzt_row *r, unsigned source, unsigned phase,
                                unsigned deadline, bool rehearsal, size_t bytes)
{
    const unsigned bank = source == PZT_IMEM || source == PZT_AFTER;
    const unsigned masked = p->before.status & ~PZT_MASK;
    const bool turn = p->version != 2;
    *r = (struct pzt_row){.source = rehearsal ? PZT_REHEARSAL : source, .phase = phase, .deadline = deadline,
        .target = rehearsal ? PZF_RAM : source == PZT_CACHED_CONTROL ? PZT_CACHED : source == PZT_SP_CONTROL ? PZT_SP :
                                                                                     PZF_RAM - 4 * PZT_ZERO_WORDS};
    const volatile uint32_t *const tail = (void *)(PZF_RAM - 4 * PZF_TAIL_WORDS);
    for (unsigned i = 0; i < PZF_TAIL_WORDS; ++i)
        if (tail[i]) {
            r->flags = PZF_ZERO_TAIL;
            p->flags |= r->flags;
            return;
        }
    if (pzf_si[6] != p->si[0] || (pzf_mi[2] & (PRR_MI_SI | 1)) != p->mi[0] || pzf_ram_diff(true)) {
        r->flags |= PRR_STATE;
        p->flags |= r->flags;
        return;
    }
    for (unsigned n = 0; n < 2; ++n)
        for (unsigned j = 0; j < 3; ++j)
            pzt_scratch(n)[j] = pzt_data[n][j];
    __asm__ volatile("sync" ::: "memory");
    PZT_WORK = (struct pzt_trace){.base.extra_clock = phase, .base.line_lead = PZF_EARLY_LINE_LEAD,
                                 .status = rehearsal ? masked : masked | 0x8001, .offset = deadline};
    pzt_install(source, bytes, turn);
    const uintptr_t operand = pzt_data_arm(source) ? PRR_ROM_LAST : (uintptr_t)&pzt_scratch(bank)[1];
    ((pzf_runner *)ACCU_SCRATCH(si_stream_code))(&PZT_WORK.base, r->target, operand,
                                               PRR_BASE_GAP - 64 - (turn ? PZT_TURN_SLIDE : 0));
    r->trace = PZT_WORK;
    r->flags = pzt_validate(p, r, rehearsal);
    for (unsigned n = 0; n < 2; ++n)
        for (unsigned j = 0; j < 3; ++j) {
            r->words[n][j] = pzt_scratch(n)[j];
            const bool stored = (source == PZT_IMEM || source == PZT_DMEM || source == PZT_AFTER) &&
                                bank == n && j == 1;
            if (r->words[n][j] != (stored ? PZT_SEED : pzt_data[n][j]))
                r->flags |= PRR_VALUE;
        }
    if (C0_COUNT() - p->before.count >= PZT_TIMER_BUDGET)
        r->flags |= PZT_EXPIRED;
    p->flags |= r->flags;
}

PZT_TEXT static void pzt_grade(struct pzt_packet *p)
{
    unsigned low[PZT_AFTER + 1][PZT_PHASES][PZT_EDGES] = {{{0}}};
    unsigned high[PZT_AFTER + 1][PZT_PHASES][PZT_EDGES] = {{{0}}};
    for (unsigned i = 0; i < p->count; ++i) {
        struct pzt_row *const r = &p->rows[i];
        const struct pzt_trace *const s = &r->trace;
        const unsigned half = (s->launch[1] - s->launch[0]) & 1;
        bool exact = r->aperture && !(s->cause >> 31) &&
                     prr_clocks(p->rehearsal.trace.base.anchor_close, 0, s->base.anchor_close, 0) % PRR_PIF_CLOCKS == 0;
        if (r->source == PZT_CACHED_CONTROL) {
            /* The cached NOP stream gives a two-word step per Count
               tick and a one-word difference between opening halves. */
            exact &= r->kind == PZT_CONTROL && r->word == 30 + 2 * (r->deadline - 24) - half &&
                     s->entry - s->compare == 3;
        } else if (r->source == PZT_SP_CONTROL) {
            exact &= r->kind == PZT_CONTROL && r->word == 10;
        } else {
            const unsigned phase = r->phase;
            const unsigned edge = (r->deadline + phase / 2 - 716) / 177;
            const unsigned previous = edge + 2;
            const unsigned store = r->source == PZT_IMEM || r->source == PZT_DMEM ? 3 : 0;
            /* The first handler Count for this EPC is E. The serial
               anchor can land on either Count half. Its orientation
               selects the transition tick independently of the
               per-opening rounding of E. */
            const unsigned anchor_half = half ^ (phase & 1);
            const unsigned entry = 721 + edge * 177 - phase / 2 + ((phase & 1) ? 0 : half) + store;
            const bool next = r->deadline >= entry - 2 - anchor_half;
            exact &= r->kind == PZT_INTERIOR && r->word == previous + next &&
                     s->entry - s->base.open[2] == entry + 177 * next;
            if (r->word == previous) {
                unsigned *const pmax = &low[r->source][phase][edge];
                if (*pmax < r->deadline)
                    *pmax = r->deadline;
            } else if (r->word == previous + 1) {
                unsigned *const pmin = &high[r->source][phase][edge];
                if (!*pmin || *pmin > r->deadline)
                    *pmin = r->deadline;
            }
        }
        if (!exact)
            r->flags |= PZT_GRADE;
        p->flags |= r->flags;
    }
    for (unsigned source = 0; source <= PZT_AFTER; ++source)
        for (unsigned phase = 0; phase < PZT_PHASES; ++phase)
            for (unsigned edge = 0; edge < PZT_EDGES; ++edge) {
                if (source == PZT_AFTER && edge != PZT_MID_EDGE)
                    continue;
                const unsigned last = low[source][phase][edge];
                const unsigned shift = source == PZT_IMEM || source == PZT_DMEM ? 3 : 0;
                /* Check transition displacement and adjacent edge
                   spacing independently in each matched opening. */
                if (!last || high[source][phase][edge] != last + 1 ||
                    last != low[PZT_NOP][phase][edge] + shift ||
                    (source != PZT_AFTER && edge && last != low[source][phase][edge - 1] + 177))
                    p->flags |= PZT_GRADE;
            }
}

struct pzt_turn_visit {
    unsigned arm, phase, edge, ticks;
};

static unsigned pzt_turn_shift(unsigned source, unsigned phase)
{
    /* The delay-slot LW shifts a complete serial word. Earlier
       placements recover one six-clock turn at these openings. */
    switch (source) {
    case PZT_LW_EARLY2:
        return phase == 0 || phase >= 4 ? 174 : 177;
    case PZT_LW_EARLY1:
        return phase >= 4 ? 174 : 177;
    case PZT_LW_DELAY:
        return 177;
    case PZT_IMEM:
    case PZT_DMEM:
        return 3;
    default:
        return 0;
    }
}

static unsigned pzt_turn_entry(unsigned source, unsigned phase, unsigned edge, unsigned half)
{
    static const uint16_t dry[] = {721, 721, 720, 720, 722, 722};
    return dry[phase] + (!(phase & 1) && half) + pzt_turn_shift(source, phase) + 177 * pzt_turn_edges[edge];
}

static struct pzt_turn_visit pzt_turn_plan(unsigned cell, unsigned anchor_half)
{
    const unsigned phase = cell % PZT_PHASES;
    const unsigned which = cell / PZT_PHASES;
    const unsigned half = anchor_half ^ (phase & 1);
    unsigned arm, edge, slot;
    if (which < PZT_TURN_PAIRS) {
        const unsigned group = which / PZT_TURN_CUTS;
        arm = group / sizeof pzt_turn_edges;
        edge = group % sizeof pzt_turn_edges;
        slot = which % PZT_TURN_CUTS;
    } else if (which < PZT_TURN_PAIRS + PZT_TURN_STORES) {
        const unsigned store = which - PZT_TURN_PAIRS;
        arm = sizeof pzt_turn_arms - 2 + store / PZT_TURN_SW_CUTS;
        edge = 1;
        slot = store % PZT_TURN_SW_CUTS;
    } else {
        const unsigned control = which - PZT_TURN_PAIRS - PZT_TURN_STORES;
        return (struct pzt_turn_visit){sizeof pzt_turn_arms + control / 3, phase, 0,
                                        (control < 3 ? 25 : 181) + control % 3};
    }
    const unsigned entry = pzt_turn_entry(pzt_turn_arms[arm], phase, edge, half);
    return (struct pzt_turn_visit){arm, phase, edge, entry - 4 - anchor_half + slot};
}

static unsigned pzt_turn_arm(unsigned arm)
{
    return arm < sizeof pzt_turn_arms ? pzt_turn_arms[arm] :
                                       PZT_CACHED_CONTROL + arm - sizeof pzt_turn_arms;
}

static unsigned pzt_launch_half(const struct pzt_row *row)
{
    return (row->trace.launch[1] - row->trace.launch[0]) & 1;
}

PZT_TEXT static void pzt_turn_visits(struct pzt_packet *p, bool reverse, size_t bytes)
{
    const unsigned count = PZT_TURN_ROWS - 1;
    const unsigned anchor_half = pzt_launch_half(&p->rehearsal);
    for (unsigned i = 0; i < count && !p->flags; ++i) {
        const unsigned cell = reverse ? count - 1 - i : i;
        const struct pzt_turn_visit visit = pzt_turn_plan(cell, anchor_half);
        pzt_measure(p, &p->rows[p->count++], pzt_turn_arm(visit.arm), visit.phase, visit.ticks, false, bytes);
    }
}

PZT_TEXT static void pzt_turn_grade(struct pzt_packet *p, bool reverse)
{
    unsigned low[sizeof pzt_turn_arms][PZT_PHASES][sizeof pzt_turn_edges] = {{{0}}};
    unsigned high[sizeof pzt_turn_arms][PZT_PHASES][sizeof pzt_turn_edges] = {{{0}}};
    const unsigned anchor_half = pzt_launch_half(&p->rehearsal);
    const uint32_t *anchor = p->rehearsal.trace.base.anchor_close;
    for (unsigned i = 0; i < p->count; ++i) {
        const unsigned ordinal = i ? i - 1 : 0;
        const unsigned cell = reverse ? PZT_TURN_ROWS - 2 - ordinal : ordinal;
        const struct pzt_turn_visit visit = i == 0 ? (struct pzt_turn_visit){sizeof pzt_turn_arms, 0, 0, 25} :
                                                       pzt_turn_plan(cell, anchor_half);
        struct pzt_row *const r = &p->rows[i];
        const struct pzt_trace *const s = &r->trace;
        const unsigned half = pzt_launch_half(r);
        bool exact = r->aperture && !(s->cause >> 31) && half == (anchor_half ^ (visit.phase & 1)) &&
                     prr_clocks(anchor, 0, s->base.anchor_close, 0) % PRR_PIF_CLOCKS == 0;
        if (r->source == PZT_CACHED_CONTROL) {
            exact &= r->kind == PZT_CONTROL && r->word == 30 + 2 * (r->deadline - 25) - half &&
                     s->entry - s->compare == 3;
        } else if (r->source == PZT_SP_CONTROL) {
            exact &= r->kind == PZT_CONTROL && r->word == 10;
        } else {
            const unsigned word = pzt_turn_edges[visit.edge] + 2;
            const unsigned entry = pzt_turn_entry(r->source, visit.phase, visit.edge, half);
            const bool next = r->deadline >= entry - 2 - anchor_half;
            exact &= r->kind == PZT_INTERIOR && r->word == word + next &&
                     s->entry - s->base.open[2] == entry + 177 * next;
            if (r->word == word) {
                unsigned *const last = &low[visit.arm][visit.phase][visit.edge];
                if (r->deadline > *last)
                    *last = r->deadline;
            } else if (r->word == word + 1) {
                unsigned *const first = &high[visit.arm][visit.phase][visit.edge];
                if (!*first || r->deadline < *first)
                    *first = r->deadline;
            }
        }
        if (!exact)
            r->flags |= PZT_GRADE;
        p->flags |= r->flags;
    }
    for (unsigned arm = 0; arm < sizeof pzt_turn_arms; ++arm) {
        for (unsigned phase = 0; phase < PZT_PHASES; ++phase) {
            for (unsigned edge = 0; edge < sizeof pzt_turn_edges; ++edge) {
                if (arm >= sizeof pzt_turn_arms - 2 && edge != 1)
                    continue;
                const unsigned last = low[arm][phase][edge];
                const unsigned shift = pzt_turn_shift(pzt_turn_arms[arm], phase);
                if (!last || high[arm][phase][edge] != last + 1 ||
                    last != low[0][phase][edge] + shift)
                    p->flags |= PZT_GRADE;
            }
        }
    }
}

PZT_TEXT static void pzt_scope(struct accu_result *result, unsigned profile)
{
    struct accu_scope_selection selection;
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    if (!accu_scope_read_selection(&selection) || selection.id != MAP_PIF_BOOT_ROM ||
        selection.version != ACCU_SCOPE_CONFIG_VERSION || selection.parameter != profile || sys_reset_type() != RESET_COLD) {
        accu_skip(result, ACCU_SKIP_BOOT_FIXTURE);
        return;
    }
    const struct pzt_cpu saved = pzt_cpu();
    /* A pending timer can't be recreated by writing Compare. Only
       borrow a clear timer whose old deadline lies beyond the maximum
       run. The SDK vector must be a relocatable KSEG0 J with NOP. */
    if ((saved.status & PZT_STATUS_REJECT) || (saved.cause & 0xff00) ||
        saved.compare - saved.count <= PZT_TIMER_BUDGET * 2u ||
        (saved.vector[0] >> 26) != 2 || saved.vector[1] != 0) {
        accu_skip(result, ACCU_SKIP_BOOT_FIXTURE);
        return;
    }
    const bool turn = profile == PZT_TURN_FORWARD || profile == PZT_TURN_REVERSE;
    const size_t bytes = 4 * ((turn ? pzt_turn_end : pzt_end) - pzt_image);
    if (bytes > PRR_CODE_BYTES) {
        accu_exact(result, PRR_SETUP, 0);
        return;
    }
    if (!accu_probe_claim_sp_video(result))
        return;
    struct pzt_packet *const p = &PZT_PACKET;
    *p = (struct pzt_packet){.magic = PZT_MAGIC, .version = turn ? PZT_TURN_VERSION : 2,
        .profile = profile, .before = saved,
        .entry_pc = PRR_CODE, .return_pc = PRR_CODE + 4 * (pzt_return - pzt_image)};
    C0_WRITE_STATUS(saved.status & ~PZT_MASK);
    PZF_SAVED.staged = 0;
    pzt_installed = false;
    accu_on_cleanup(pzt_cleanup);
    accu_after_cleanup(pzt_capture);
    if (!pzt_prepare(p)) {
        p->flags |= PRR_SETUP;
        return;
    }
    if (turn)
        p->image = PRR_CODE + 4 * (pzt_turn_slot - pzt_image) - 4;
    pzt_measure(p, &p->rehearsal, PZT_NOP, 0, 16384, true, bytes);
    if (!p->flags) {
        struct pzt_row *const control = &p->rows[p->count++];
        pzt_measure(p, control, PZT_CACHED_CONTROL, 0, turn ? 25 : 24, false, bytes);
        if (control->kind != PZT_CONTROL)
            p->flags |= PRR_STATE;
    }
    if (turn) {
        const bool reverse = profile == PZT_TURN_REVERSE;
        pzt_turn_visits(p, reverse, bytes);
        if (!p->flags)
            pzt_turn_grade(p, reverse);
        return;
    }
    const unsigned count = PZT_ROWS - 1;
    for (unsigned i = 0; i < count && !p->flags; ++i) {
        const unsigned cell = profile == PZT_REVERSE ? count - 1 - i : i;
        const unsigned phase = cell % PZT_PHASES, which = cell / PZT_PHASES;
        const bool zero = which < PZT_ZERO_CELLS;
        const unsigned control = zero ? 0 : which - PZT_ZERO_CELLS;
        const unsigned source = zero ? which / (PZT_EDGES * PZT_STEPS) : PZT_CACHED_CONTROL + control / 3;
        /* The coarse cuts located three adjacent boundaries in the
           interior. Only test eight Count deadlines around each. */
        const unsigned edge = source == PZT_AFTER ? PZT_MID_EDGE : which / PZT_STEPS % PZT_EDGES;
        const unsigned ticks = zero ? 716 + 177 * edge - phase / 2 + which % PZT_STEPS :
                                     (control < 3 ? 24 : 180) + control % 3;
        pzt_measure(p, &p->rows[p->count++], source, phase, ticks, false, bytes);
    }
    if (!p->flags)
        pzt_grade(p);
}
