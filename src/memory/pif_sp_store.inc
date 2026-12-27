#include "pif_sp_store_layout.h"

#define PWS_TEXT __attribute__((noipa, section(".text.accu64.after_scopes.final.182.pif_sp_store")))
#define PWS_DATA __attribute__((section(".rodata.accu64.after_scopes.final.182.pif_sp_store")))

enum {
    PWS_MAGIC = 0x50575331, /* PWS1 */
    PWS_FORWARD = 5, PWS_REVERSE = 6, PWS_POSITION_FORWARD = 0x0b, PWS_POSITION_REVERSE = 0x0c,
    PWS_PHASES = 6,
};
enum { PWS_NONE, PWS_IMEM, PWS_DMEM, PWS_AFTER_IMEM, PWS_AFTER_DMEM, PWS_ARMS };
enum { PWS_BANK_DMEM, PWS_BANK_IMEM, PWS_BANK_RDRAM, PWS_NO_STORE };
enum { PWS_BEFORE_FIRST = -1, PWS_AFTER_SECOND = PWS_GAP_SLOTS, PWS_POSITIONS = PWS_GAP_SLOTS + 2 };
static const int8_t pws_rdram_slots[] PWS_DATA = {PWS_BEFORE_FIRST, 0, 3, 4, 5, PWS_AFTER_SECOND};
enum {
    PWS_ROWS = PWS_ARMS * PWS_GAP_SLOTS * PWS_PHASES,
    PWS_POSITION_ROWS = (1 + 2 * PWS_POSITIONS + sizeof pws_rdram_slots) * PWS_PHASES,
    PWS_BANKS = 2, PWS_WORDS = 3, PWS_WORD = 1,
    PWS_DEPTH_GUARD = 128, PWS_BANK_BIT = PRR_RI_BANK, PWS_BAD_RESTORE = 64,
    PWS_SP_MASK = 1, PWS_MI_MASK = PWS_SP_MASK | PRR_MI_SI,
};

struct pws_trace {
    struct prr_trace taps;
    struct accu_refresh_edge line;
    uint32_t ri_before, ri_start, ri_after, ri_end, odd;
};
struct pws_row {
    uint32_t cell, flags;
    int32_t clocks, contrast;
    uint32_t banks[PWS_BANKS][PWS_WORDS];
    struct pws_trace trace;
};
struct pws_device {
    uint32_t si, mi, dram, mask, sp, pc, full, busy;
};
/* The fixed-pair packet appends this trailer after the last exported row. */
struct pws_position_packet {
    uint32_t before_pc, second_pc, rdram_address;
    uint32_t original[PWS_WORDS], restored[PWS_WORDS];
    uint32_t rcp_origin;
    uint32_t words[PWS_POSITION_ROWS][PWS_WORDS];
};
struct pws_packet {
    uint32_t magic, version, profile, complete, flags, elapsed, code, first_pc, store_pc, slots_pc, drain_pc;
    uint32_t window[3], ram_before, ram_after;
    struct pws_device before, after;
    uint32_t original[PWS_BANKS][PWS_WORDS], restored[PWS_BANKS][PWS_WORDS];
    struct pws_row rows[PWS_ROWS];
    struct pws_position_packet position;
};
struct pws_cell { unsigned arm, gap, phase; };
struct pws_treatment { unsigned bank; int slot; };

#define PWS_WORK (*(struct pws_trace *)(void *)ACCU_SCRATCH(cop1_zero_live))
#define PWS_PACKET (*(struct pws_packet *)(void *)ACCU_SCRATCH(probe_packet))
extern const uint32_t pws_image[], pws_end[], pws_first[], pws_store[], pws_slots[], pws_drain[], pws_ops[];
extern const uint32_t pws_open_pad[], pws_position_open[], pws_position_open_end[];
static const uint32_t pws_values[PWS_BANKS][PWS_WORDS] = {
    {0x37eab552, 0x79318f26, 0xc94a174e}, {0xa9c54163, 0xd60259c8, 0x27b193de},
};
static const uint32_t pws_rdram_values[PWS_WORDS] PWS_DATA = {0xb8f0db13, 0x426f5e9b, 0xf9436005};

_Static_assert(offsetof(struct pws_trace, line) == PWS_LINE &&
               offsetof(struct pws_trace, ri_before) == PWS_RI_BEFORE &&
               offsetof(struct pws_trace, ri_end) == PWS_RI_END &&
               offsetof(struct pws_trace, odd) == PWS_ODD && sizeof PWS_WORK == PWS_TRACE_BYTES &&
               sizeof PWS_WORK <= ACCU_cop1_zero_live_BYTES &&
               offsetof(struct pws_packet, rows) == 176 && sizeof(struct pws_row) == 160 &&
               PWS_POSITION_ROWS <= PWS_ROWS && ACCU_si_scratch_BYTES >= 16 &&
               offsetof(struct pws_position_packet, words) == 40 &&
               sizeof PWS_PACKET <= ACCU_probe_packet_BYTES, "PWS1 capture layout");

static struct pws_cell pws_describe(unsigned cell)
{
    return (struct pws_cell){cell / PWS_PHASES % PWS_ARMS, cell / (PWS_PHASES * PWS_ARMS), cell % PWS_PHASES};
}

static volatile uint32_t *pws_bank(unsigned i)
{
    return (void *)(0xa40009fcu + i * 0x1000);
}

static volatile uint32_t *pws_rdram(void)
{
    return UncachedAddr(ACCU_SCRATCH(si_scratch));
}

static struct pws_treatment pws_position(unsigned cell)
{
    const unsigned arm = cell / PWS_PHASES;
    if (arm == 0)
        return (struct pws_treatment){PWS_NO_STORE, 0};
    const unsigned placement = arm - 1;
    if (placement < 2 * PWS_POSITIONS)
        return (struct pws_treatment){placement / PWS_POSITIONS, (int)(placement % PWS_POSITIONS) - 1};
    return (struct pws_treatment){PWS_BANK_RDRAM, pws_rdram_slots[placement - 2 * PWS_POSITIONS]};
}

static struct pws_device pws_devices(void)
{
    const volatile uint32_t *const sp = (void *)0xa4040000u;
    return (struct pws_device){pzf_si[6], pzf_mi[2] & PWS_MI_MASK, pzf_si[0], pzf_mi[3], sp[4],
                               *(volatile uint32_t *)0xa4080000u, sp[5], sp[6]};
}

static bool pws_idle(struct pws_device d)
{
    return prr_idle(d.si, d.mi) && !(d.si & PRR_SI_ERROR) && !(d.mi & PWS_SP_MASK) &&
           (d.sp & 0xd) == 1 && !d.full && !d.busy && !accu_refresh_devices_busy();
}

PWS_TEXT static void pws_capture(struct accu_result *result)
{
    struct pws_packet *const p = &PWS_PACKET;
    size_t bytes = offsetof(struct pws_packet, rows) + p->complete * sizeof p->rows[0];
    /* The shared SP/video cleanup has restored both complete banks.
       Confirm the words around each posted-store target. */
    if (!(p->flags & PRR_SETUP)) {
        for (unsigned bank = 0; bank < PWS_BANKS; ++bank)
            for (unsigned word = 0; word < PWS_WORDS; ++word) {
                p->restored[bank][word] = pws_bank(bank)[word];
                if (p->restored[bank][word] != p->original[bank][word])
                    p->flags |= PWS_BAD_RESTORE;
            }
    }
    if (result->kind == ACCU_FAULT)
        p->flags |= PRR_SETUP;
    if (p->version == 4) {
        struct pws_position_packet *const pos = &p->position;
        if (pos->rdram_address) {
            volatile uint32_t *const rdram = pws_rdram();
            for (unsigned word = 0; word < PWS_WORDS; ++word)
                rdram[word] = pos->original[word];
            __asm__ volatile("sync" ::: "memory");
            for (unsigned word = 0; word < PWS_WORDS; ++word) {
                pos->restored[word] = rdram[word];
                if (pos->restored[word] != pos->original[word])
                    p->flags |= PWS_BAD_RESTORE;
            }
        }
        const size_t more = offsetof(struct pws_position_packet, words) + p->complete * sizeof pos->words[0];
        memmove((char *)p + bytes, pos, more);
        bytes += more;
    }
    if (result->kind != ACCU_FAULT)
        accu_exact_scored(result, p->flags, PRR_TIMING);
    p->elapsed = C0_COUNT() - p->elapsed;
    accu_probe_capture(MAP_PIF_BOOT_ROM, p, bytes);
}

PWS_TEXT static void pws_install(unsigned cell, bool position, size_t bytes)
{
    uint32_t image[PRR_CODE_BYTES / sizeof(uint32_t)];
    memcpy(image, pws_image, bytes);
    if (position) {
        const struct pws_treatment treatment = pws_position(cell);
        memcpy(image + (pws_open_pad - pws_image), pws_position_open,
               sizeof(uint32_t) * (pws_position_open_end - pws_position_open));
        image[pws_slots - pws_image + PWS_GAP_SLOTS - 1] = pws_ops[0];
        if (treatment.bank != PWS_NO_STORE) {
            const uint32_t *const slot = treatment.slot == PWS_BEFORE_FIRST ? pws_first - 1 :
                treatment.slot == PWS_AFTER_SECOND ? pws_drain : pws_store + treatment.slot;
            image[slot - pws_image] = pws_ops[1];
        }
    } else {
        const struct pws_cell short_pair = pws_describe(cell);
        image[pws_slots - pws_image + short_pair.gap] = pws_ops[0];
        if (short_pair.arm)
            image[(short_pair.arm >= PWS_AFTER_IMEM ? pws_drain : pws_store) - pws_image] = pws_ops[1];
    }
    accu_install_code(ACCU_SCRATCH(si_stream_code), image, bytes);
}

PWS_TEXT static unsigned pws_check(const struct pws_packet *p, struct pws_row *r, unsigned phase)
{
    const struct pws_trace *const s = &r->trace;
    const struct prr_trace *const t = &s->taps;
    unsigned flags = 0;
    if (t->pre_status != p->before.si || t->post_status != p->before.si ||
        (t->pre_mi & PWS_MI_MASK) != p->before.mi || (t->post_mi & PWS_MI_MASK) != p->before.mi)
        flags |= PRR_STATE;
    if (!prr_taps(t->anchor_open) || !prr_taps(t->anchor_close) ||
        !prr_taps(t->open) || !prr_taps(t->close) ||
        t->anchor_open[2] - t->quiet < PRR_QUIET ||
        prr_clocks(t->anchor_open, 2, t->anchor_close, 0) < PRR_PIF_MIN ||
        t->anchor_close[0] - t->anchor_open[2] > 2048 ||
        t->close[0] - t->open[2] > 1024 || t->post_count - t->close[2] > 512 ||
        prr_clocks(t->anchor_close, 0, t->open, 2) != PWS_BASE_GAP + (int)phase - (p->version == 4))
        flags |= PRR_STAMPS;
    /* The entire bracket fits one blank scan line with clearance
       at both ends. Equal BANK reads less than one line apart
       exclude a transition during the measured work. */
    if (s->line.upper - s->line.lower > PWS_LINE_BRACKET || s->line.upper == s->line.lower ||
        s->ri_start - s->line.upper < PWS_LINE_AGE ||
        s->ri_end - s->line.lower > PRR_LINE_COUNT - PWS_DEPTH_GUARD ||
        !(s->ri_before & PRR_RI_ENABLE) || s->ri_before != s->ri_after ||
        s->ri_end - t->close[2] > PWS_DEPTH_GUARD)
        flags |= PRR_REFRESH;
    if (t->first_value || t->second_value || t->first_use || t->anchor_value != p->ram_before)
        flags |= PRR_VALUE;
    if (!(flags & PRR_STAMPS))
        r->clocks = prr_clocks(t->open, 2, t->close, 0);
    return flags;
}

PWS_TEXT static void pws_measure(struct pws_packet *p, struct pws_row *r, unsigned i)
{
    const bool position = p->version == 4;
    const unsigned phase = i % PWS_PHASES;
    const unsigned arm = pws_describe(i).arm;
    const unsigned target = position ? pws_position(i).bank :
        arm == PWS_NONE ? PWS_NO_STORE : arm == PWS_IMEM || arm == PWS_AFTER_IMEM;
    volatile uint32_t *const rdram = pws_rdram();
    for (unsigned bank = 0; bank < PWS_BANKS; ++bank)
        for (unsigned word = 0; word < PWS_WORDS; ++word)
            pws_bank(bank)[word] = pws_values[bank][word];
    if (position)
        for (unsigned word = 0; word < PWS_WORDS; ++word)
            rdram[word] = pws_rdram_values[word];
    __asm__ volatile("sync" ::: "memory");
    PWS_WORK = (struct pws_trace){.odd = phase % 2};
    r->cell = i;
    volatile uint32_t *const address = target == PWS_BANK_RDRAM ? rdram : pws_bank(target == PWS_BANK_IMEM);
    ((prr_runner *)ACCU_SCRATCH(si_stream_code))(&PWS_WORK.taps, PRR_ROM_LAST, (uintptr_t)&address[PWS_WORD],
        PWS_BASE_GAP / 2 + phase / 2 - PZF_GAP_OVERHEAD);
    r->trace = PWS_WORK;
    r->flags = pws_check(p, r, phase);
    for (unsigned bank = 0; bank < PWS_BANKS; ++bank)
        for (unsigned word = 0; word < PWS_WORDS; ++word) {
            const uint32_t expected = bank == target && word == PWS_WORD ? PWS_STORE_VALUE : pws_values[bank][word];
            r->banks[bank][word] = pws_bank(bank)[word];
            if (r->banks[bank][word] != expected)
                r->flags |= PRR_VALUE;
        }
    if (position)
        for (unsigned word = 0; word < PWS_WORDS; ++word) {
            const uint32_t expected = target == PWS_BANK_RDRAM && word == PWS_WORD ? PWS_STORE_VALUE :
                pws_rdram_values[word];
            const uint32_t value = rdram[word];
            p->position.words[r - p->rows][word] = value;
            if (value != expected)
                r->flags |= PRR_VALUE;
        }
    p->flags |= r->flags;
}

PWS_TEXT static void pws_grade(struct pws_packet *p)
{
    static const uint16_t nop[PWS_GAP_SLOTS] = {719, 718, 723, 722, 721, 721};
    const uint32_t *const anchor = p->rows[0].trace.taps.anchor_close;
    for (unsigned i = 0; i < p->complete; ++i) {
        struct pws_row *const r = &p->rows[i];
        if (p->version == 4) {
            const struct pws_treatment treatment = pws_position(r->cell);
            const unsigned phase = r->cell % PWS_PHASES;
            const unsigned index = p->profile == PWS_POSITION_REVERSE ? PWS_POSITION_ROWS - 1 - phase : phase;
            int expected = 0;
            if (treatment.bank == PWS_BANK_RDRAM && treatment.slot != PWS_AFTER_SECOND) {
                /* Before either return, the earlier KSEG1 store costs
                   a further turn only on the last SI opening. */
                expected = treatment.slot == 0 ? 12 : 18;
                if (treatment.slot == PWS_BEFORE_FIRST && phase == 5)
                    expected += 6;
            } else if (treatment.bank < PWS_BANKS) {
                /* Either SP bank loses one turn with at most two
                   independent slots left before the second demand.
                   The pre-first store has its own phase transition. */
                if ((treatment.slot >= 3 && treatment.slot < PWS_AFTER_SECOND) ||
                    (treatment.slot == PWS_BEFORE_FIRST && phase != 0))
                    expected = 6;
            }
            r->contrast = r->clocks - p->rows[index].clocks;
            /* The pre-first phase-zero and middle-slot edges vary
               across cold boots even with the same SI opening.
               Keep their exact clocks and the independent RCP
               reference while leaving those edges observational. */
            const bool timing = treatment.bank >= PWS_BANKS ||
                (treatment.slot != 2 && (treatment.slot != PWS_BEFORE_FIRST || phase != 0));
            if ((timing && (r->clocks != 722 - (int)phase + expected || r->contrast != expected)) ||
                prr_clocks(anchor, 0, r->trace.taps.anchor_close, 0) % PRR_PIF_CLOCKS)
                r->flags |= PRR_TIMING;
            p->flags |= r->flags;
            continue;
        }
        const struct pws_cell c = pws_describe(r->cell);
        const unsigned control = r->cell - c.arm * PWS_PHASES;
        const unsigned index = p->profile == PWS_REVERSE ? PWS_ROWS - 1 - control : control;
        /* The store between demands loses one six-clock turn
           with zero or one independent slot before the next LW.
           Either bank recovers that turn at two slots. The store
           after both LWs gives the drain control. */
        const int expected = c.gap < 2 && (c.arm == PWS_IMEM || c.arm == PWS_DMEM) ? 6 : 0;
        r->contrast = r->clocks - p->rows[index].clocks;
        if (r->clocks != (int)nop[c.gap] - (int)c.phase + expected || r->contrast != expected ||
            prr_clocks(anchor, 0, r->trace.taps.anchor_close, 0) % PRR_PIF_CLOCKS)
            r->flags |= PRR_TIMING;
        p->flags |= r->flags;
    }
}

PWS_TEXT static void pws_scope(struct accu_result *result, unsigned profile)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    if (!accu_probe_claim_sp_video(result))
        return;
    struct pws_packet *const p = &PWS_PACKET;
    const size_t bytes = sizeof(uint32_t) * (pws_end - pws_image);
    const bool position = profile >= PWS_POSITION_FORWARD;
    const bool reverse = profile == PWS_REVERSE || profile == PWS_POSITION_REVERSE;
    const unsigned rows = position ? PWS_POSITION_ROWS : PWS_ROWS;
    *p = (struct pws_packet){
        .magic = PWS_MAGIC, .version = position ? 4 : 2, .profile = profile, .elapsed = C0_COUNT(),
        .code = PRR_CODE, .first_pc = PRR_CODE + 4 * (pws_first - pws_image),
        .store_pc = PRR_CODE + 4 * (pws_store - pws_image),
        .slots_pc = PRR_CODE + 4 * (pws_slots - pws_image), .drain_pc = PRR_CODE + 4 * (pws_drain - pws_image),
    };
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    accu_after_cleanup(pws_capture);
    /* Acquire the independent DPC read-return phase with settled
       video and enabled refresh before staging the live sampler. */
    if (bytes > PRR_CODE_BYTES || !accu_probe_quiet_ntsc_video() ||
        (position && !accu_rdp_entry_phase(&p->position.rcp_origin)) ||
        !accu_vi_start_scanout(0x13016, 0, 0x03ff0000)) {
        p->flags |= PRR_SETUP;
        return;
    }
    const volatile uint32_t *const video = (void *)0xa4400000u;
    p->window[0] = video[7];
    p->window[1] = video[9];
    p->window[2] = video[10];
    p->before = pws_devices();
    if (p->window[0] != 3093 || p->window[1] != 0 || p->window[2] != 0x03ff0000 || !pws_idle(p->before)) {
        p->flags |= PRR_SETUP;
        return;
    }
    p->ram_before = pzf_ram[PZF_RAM_WORDS - 1];
    for (unsigned bank = 0; bank < PWS_BANKS; ++bank)
        for (unsigned word = 0; word < PWS_WORDS; ++word)
            p->original[bank][word] = pws_bank(bank)[word];
    if (position) {
        volatile const uint32_t *const rdram = pws_rdram();
        data_cache_hit_writeback_invalidate(ACCU_SCRATCH(si_scratch), 16);
        p->position.before_pc = p->first_pc - 4;
        p->position.second_pc = p->slots_pc + 4 * (PWS_GAP_SLOTS - 1);
        for (unsigned word = 0; word < PWS_WORDS; ++word)
            p->position.original[word] = rdram[word];
        p->position.rdram_address = (uintptr_t)&rdram[PWS_WORD];
    }
    for (unsigned i = 0; i < rows; ++i) {
        const unsigned cell = reverse ? rows - 1 - i : i;
        if (i % PWS_PHASES == 0)
            pws_install(cell, position, bytes);
        pws_measure(p, &p->rows[p->complete++], cell);
        if (p->flags & (PRR_STATE | PRR_VALUE))
            break;
    }
    p->after = pws_devices();
    if (!pws_idle(p->after) || memcmp(&p->before, &p->after, sizeof p->before))
        p->flags |= PRR_STATE;
    if (!(p->flags & PRR_STATE))
        p->ram_after = pzf_ram[PZF_RAM_WORDS - 1];
    if (p->ram_after != p->ram_before)
        p->flags |= PRR_VALUE;
    if (!p->flags)
        pws_grade(p);
}
