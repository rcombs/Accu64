#include "pif_zero_fetch_layout.h"
#include "scope_mailbox.h"

#define PZF_TEXT __attribute__((noipa, section(".text.accu64.after_scopes.final.181.pif_zero_fetch")))
#define PZF_DATA __attribute__((section(".rodata.accu64.after_scopes.final.181.pif_zero_fetch")))

enum {
    PZF_MAGIC = 0x505a4631, /* PZF1 */
    PZF_FORWARD = 3, PZF_REVERSE = 4,
    PZF_TAIL_WORDS = 32, PZF_RAM_WORDS = 16, PZF_STUB_WORDS = 2,
    PZF_PHASES = 2 * PRR_PERIOD,
    PZF_ZERO_TAIL = 64, PZF_RESTORE = 128, PZF_STORE_LIMIT = 131072,
    PZF_ALU_CLOCKS = 9, PZF_LW_CLOCKS = 352,
    PZF_RAM_MIN = 4934, PZF_WORD_CLOCKS = 354,
    PZF_EARLY_LINE_LEAD = 640, PZF_LATE_LINE_LEAD = 1152, PZF_LINE_WINDOW = 16,
};

static const uint8_t pzf_lengths[] PZF_DATA = {0, 1, 2, 4, 8, 16, 24, PZF_TAIL_WORDS};
enum {
    PZF_FETCH_ARMS = sizeof pzf_lengths,
    PZF_ALU = PZF_FETCH_ARMS, PZF_LW, PZF_LW_PAIR, PZF_ARMS,
    PZF_ROWS = PZF_PHASES * PZF_ARMS,
};

struct pzf_trace {
    uint32_t pre_status, pre_mi, quiet, bank[2];
    uint32_t anchor_open[3], anchor_close[3], anchor_value;
    uint32_t open[3], close[3], witness[2], post_status, post_mi, post_count, extra_clock;
    struct accu_refresh_edge line;
    uint32_t line_lead;
};

struct pzf_row {
    uint32_t phase, arm, address, zero_mask, flags;
    uint32_t ri_before, ri_after, control_before, control_after;
    struct pzf_trace trace;
};

struct pzf_packet {
    uint32_t magic, version, profile, complete, flags, stride, elapsed;
    uint32_t code, return_address, control_pc, stub[PZF_STUB_WORDS];
    uint32_t status[2], mi[2], mask[2], dram[2], control[2], ram_diff;
    struct pzf_row rehearsal;
    struct pzf_row rows[PZF_ROWS];
};
struct pzf_saved {
    uint32_t ram[PZF_RAM_WORDS];
    unsigned staged;
};

#define PZF_PACKET (*(struct pzf_packet *)ACCU_SCRATCH(probe_packet))
#define PZF_WORK (*(struct pzf_trace *)(void *)ACCU_SCRATCH(cop1_zero_live))
#define PZF_SAVED (*(struct pzf_saved *)(&PZF_PACKET + 1))

extern const uint32_t pzf_image[], pzf_end[], pzf_control[], pzf_first_lw[], pzf_second_lw[], pzf_opcodes[], pzf_stub[];
typedef void pzf_runner(struct pzf_trace *, uint32_t, uint32_t, unsigned);

_Static_assert(sizeof PZF_WORK == PZF_TRACE_BYTES && sizeof PZF_WORK <= ACCU_cop1_zero_live_BYTES &&
               offsetof(struct pzf_trace, bank) == PZF_BANK &&
               offsetof(struct pzf_trace, open) == PZF_OPEN &&
               offsetof(struct pzf_trace, witness) == PZF_WITNESS &&
               offsetof(struct pzf_trace, extra_clock) == PZF_EXTRA_CLOCK &&
               offsetof(struct pzf_trace, line) == PZF_LINE &&
               offsetof(struct pzf_trace, line_lead) == PZF_LINE_LEAD &&
               sizeof(struct pzf_row) == 144 && offsetof(struct pzf_packet, rows) == 236 &&
               sizeof PZF_PACKET + sizeof PZF_SAVED <= ACCU_probe_packet_BYTES,
               "PZF1 sampler and packet layout");
_Static_assert(PZF_STUB_WORDS * 4 < PRR_PIF_RAM - PZF_RAM && PZF_TAIL_WORDS <= 32,
               "PZF1 stub avoids the control word and verifies the entire tail");

static volatile uint32_t *const pzf_ram PZF_DATA = (void *)PZF_RAM;
static volatile const uint32_t *const pzf_si PZF_DATA = (void *)0xa4800000u;
static volatile uint32_t *const pzf_status PZF_DATA = (void *)PRR_STATUS;
static volatile const uint32_t *const pzf_mi PZF_DATA = (void *)0xa4300000u;
static volatile const uint32_t *const pzf_ri PZF_DATA = (void *)PRR_RI;

PZF_TEXT static uint32_t pzf_ram_diff(bool staged)
{
    uint32_t mask = 0;
    for (unsigned i = 0; i < PZF_RAM_WORDS; ++i) {
        const uint32_t expected = staged && i < PZF_STUB_WORDS ? pzf_stub[i] : PZF_SAVED.ram[i];
        if (pzf_ram[i] != expected)
            mask |= 1u << i;
    }
    return mask;
}

PZF_TEXT static bool pzf_drain_store(uint32_t inherited_error)
{
    const uint32_t start = C0_COUNT();
    do {
        const uint32_t status = *pzf_status, mi = pzf_mi[2];
        if (!(status & PRR_SI_BUSY) && ((status & PRR_SI_IRQ) || (mi & PRR_MI_SI))) {
            *pzf_status = 0;
            __asm__ volatile("sync" ::: "memory");
            const uint32_t idle = *pzf_status;
            return (idle & PRR_SI_ERROR) == inherited_error && prr_idle(idle, pzf_mi[2]);
        }
    } while (C0_COUNT() - start < PZF_STORE_LIMIT);
    return false;
}

PZF_TEXT static bool pzf_store(unsigned word, uint32_t value, uint32_t inherited_error)
{
    const uint32_t status = *pzf_status;
    if (!prr_idle(status, pzf_mi[2]) || (status & PRR_SI_ERROR) != inherited_error)
        return false;
    pzf_ram[word] = value;
    __asm__ volatile("sync" ::: "memory");
    /* PWC1 observes a posted direct SW asserting SI interrupt even
       when the PIF command byte is untouched. Drain each write and
       ACK its own interrupt before making any read or another write. */
    return pzf_drain_store(inherited_error);
}

PZF_TEXT static void pzf_restore(void)
{
    /* Restore the two authored words using direct stores. Keep the
       original packet control byte and every SI address register. */
    if (PZF_SAVED.staged) {
        if (!prr_idle(*pzf_status, pzf_mi[2]) && !pzf_drain_store(0))
            PZF_PACKET.flags |= PZF_RESTORE;
        for (unsigned i = 0; i < PZF_SAVED.staged; ++i)
            if (!pzf_store(i, PZF_SAVED.ram[i], 0))
                PZF_PACKET.flags |= PZF_RESTORE;
        if (prr_idle(*pzf_status, pzf_mi[2]))
            PZF_PACKET.ram_diff = pzf_ram_diff(false);
    }
    if (PZF_PACKET.ram_diff)
        PZF_PACKET.flags |= PZF_RESTORE;
    accu_probe_restore_video();
}

PZF_TEXT static void pzf_capture(struct accu_result *result)
{
    struct pzf_packet *const p = &PZF_PACKET;
    p->elapsed = C0_COUNT() - p->elapsed;
    p->status[1] = pzf_si[6];
    p->mi[1] = pzf_mi[2];
    p->mask[1] = pzf_mi[3];
    p->dram[1] = pzf_si[0];
    if (prr_idle(p->status[1], p->mi[1]) && !(p->status[1] & PRR_SI_ERROR))
        p->control[1] = pzf_ram[PZF_RAM_WORDS - 1];
    else
        p->flags |= PRR_STATE;
    if (p->status[1] != p->status[0] || p->mi[1] != p->mi[0] ||
        p->mask[1] != p->mask[0] || p->dram[1] != p->dram[0] || p->control[1] != p->control[0])
        p->flags |= PRR_STATE;
    if (p->flags && result->kind != ACCU_FAULT)
        accu_exact_scored(result, p->flags, PRR_TIMING);
    accu_probe_capture(MAP_PIF_BOOT_ROM, p,
                      offsetof(struct pzf_packet, rows) + p->complete * sizeof p->rows[0]);
}

PZF_TEXT static void pzf_install(unsigned arm, size_t bytes)
{
    uint32_t image[PRR_CODE_BYTES / sizeof(uint32_t)];
    memcpy(image, pzf_image, bytes);
    if (arm == PZF_LW || arm == PZF_LW_PAIR)
        image[pzf_first_lw - pzf_image] = pzf_opcodes[0];
    if (arm == PZF_LW_PAIR)
        image[pzf_second_lw - pzf_image] = pzf_opcodes[1];
    accu_install_code(ACCU_SCRATCH(si_stream_code), image, bytes);
}

PZF_TEXT static unsigned pzf_check(const struct pzf_packet *p, const struct pzf_row *r)
{
    const struct pzf_trace *const t = &r->trace;
    unsigned flags = 0;
    if (t->pre_status != p->status[0] || t->post_status != p->status[0] ||
        t->pre_mi != p->mi[0] || t->post_mi != p->mi[0] || pzf_si[0] != p->dram[0] ||
        pzf_mi[3] != p->mask[0])
        flags |= PRR_STATE;
    if (!(r->ri_before & PRR_RI_ENABLE) || ((r->ri_before ^ r->ri_after) & ~PRR_RI_BANK) ||
        t->bank[1] == t->bank[0] || t->bank[1] - t->bank[0] > 128 ||
        t->quiet - t->bank[1] > 256)
        flags |= PRR_REFRESH;
    /* A horizontal turn can displace a PIF reply even when pixel
       output is blank. Check both endpoints against the VI_CURRENT
       bracket independently of the PIF serial grid. */
    if (t->line.upper == t->line.lower || t->line.upper - t->line.lower > PZF_LINE_BRACKET ||
        t->line.lower - t->quiet < PRR_QUIET || t->line.lower - t->quiet > PRR_QUIET + PZF_LINE_SEARCH ||
        t->anchor_open[2] - t->line.upper < t->line_lead ||
        t->anchor_open[2] - t->line.upper > t->line_lead + PZF_LINE_WINDOW ||
        !prr_clear_of_line(&t->line, t->anchor_open) || !prr_clear_of_line(&t->line, t->anchor_close) ||
        !prr_clear_of_line(&t->line, t->open) || !prr_clear_of_line(&t->line, t->close))
        flags |= PRR_SETUP;
    if (!prr_taps(t->anchor_open) || !prr_taps(t->anchor_close) ||
        !prr_taps(t->open) || !prr_taps(t->close) ||
        prr_clocks(t->anchor_close, 0, t->open, 2) != 2 * PRR_BASE_GAP + (int)r->phase ||
        t->close[0] - t->open[2] > 24576 || t->post_count - t->close[2] > 512)
        flags |= PRR_STAMPS;
    if (t->anchor_value != p->control[0] || r->control_before != p->control[0] ||
        r->control_after != p->control[0] || t->witness[0] != PZF_TAG || t->witness[1] || pzf_ram_diff(true))
        flags |= PRR_VALUE;
    return flags;
}

PZF_TEXT static void pzf_measure(const struct pzf_packet *p, struct pzf_row *r,
                                 unsigned arm, unsigned phase, size_t bytes)
{
    *r = (struct pzf_row){
        .phase = phase, .arm = arm,
        .address = arm < PZF_FETCH_ARMS ? PZF_RAM - 4 * pzf_lengths[arm] : p->control_pc,
    };
    const uint32_t status = pzf_si[6], mi = pzf_mi[2];
    if (status != p->status[0] || mi != p->mi[0] || !prr_idle(status, mi)) {
        r->flags = PRR_STATE;
        return;
    }

    /* Every word that can be executed as a ROM NOP is checked in the
       ordinary post-boot map. Record the failing word mask only. */
    const volatile uint32_t *const tail = (void *)(PZF_RAM - 4 * PZF_TAIL_WORDS);
    for (unsigned i = 0; i < PZF_TAIL_WORDS; ++i)
        if (tail[i])
            r->zero_mask |= 1u << i;
    if (r->zero_mask) {
        r->flags = PZF_ZERO_TAIL;
        return;
    }
    r->control_before = pzf_ram[PZF_RAM_WORDS - 1];
    if (r->control_before != p->control[0] || (r->control_before & 0xffu) || pzf_ram_diff(true)) {
        r->flags = PRR_VALUE;
        return;
    }

    /* The two leads keep all 96 PIF openings available. The 8- and
       24-word arms approach a horizontal turn with the later lead.
       See the original-console aperture receipts. */
    const bool early = arm < PZF_FETCH_ARMS && (pzf_lengths[arm] == 8 || pzf_lengths[arm] == 24);
    PZF_WORK = (struct pzf_trace){
        .extra_clock = phase % 2, .line_lead = early ? PZF_EARLY_LINE_LEAD : PZF_LATE_LINE_LEAD,
    };
    pzf_install(arm, bytes);
    r->ri_before = *pzf_ri;
    ((pzf_runner *)ACCU_SCRATCH(si_stream_code))(&PZF_WORK, r->address, PRR_ROM_LAST,
                                               PRR_BASE_GAP + phase / 2 - PZF_GAP_OVERHEAD);
    r->ri_after = *pzf_ri;
    r->trace = PZF_WORK;
    r->control_after = pzf_ram[PZF_RAM_WORDS - 1];
    r->flags = pzf_check(p, r);
}

PZF_TEXT static void pzf_grade(struct pzf_packet *p)
{
    const uint32_t *const origin = p->rehearsal.trace.anchor_close;
    for (unsigned i = 0; i < p->complete; ++i) {
        struct pzf_row *const r = &p->rows[i];
        const struct pzf_trace *const t = &r->trace;
        const int elapsed = prr_clocks(t->open, 2, t->close, 0);
        bool timing = prr_clocks(origin, 0, t->anchor_close, 0) % PZF_PHASES == 0;
        if (r->arm < PZF_FETCH_ARMS) {
            /* A later whole serial period is legal at a qualified
               horizontal aperture. A fractional period is observable
               even when the minimum latency still agrees. */
            const int close = elapsed + (int)r->phase;
            const int minimum = PZF_RAM_MIN + PZF_WORD_CLOCKS * pzf_lengths[r->arm];
            timing &= close % PZF_PHASES == 0 && elapsed >= minimum;
        } else if (r->arm == PZF_ALU)
            timing &= elapsed == PZF_ALU_CLOCKS;
        else
            timing &= elapsed >= PZF_ALU_CLOCKS + PZF_LW_CLOCKS * (int)(r->arm - PZF_ALU);
        if (!timing)
            r->flags |= PRR_TIMING;
        p->flags |= r->flags;
    }
}

PZF_TEXT static void pzf_scope(struct accu_result *result, unsigned profile)
{
    struct accu_scope_selection selection;
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    if (!accu_scope_read_selection(&selection) || selection.version != ACCU_SCOPE_CONFIG_VERSION ||
        selection.id != MAP_PIF_BOOT_ROM || selection.parameter != profile || sys_reset_type() != RESET_COLD) {
        accu_skip(result, ACCU_SKIP_BOOT_FIXTURE);
        return;
    }
    const size_t bytes = sizeof(uint32_t) * (pzf_end - pzf_image);
    struct pzf_packet *const p = &PZF_PACKET;
    *p = (struct pzf_packet){
        .magic = PZF_MAGIC, .version = 2, .profile = profile, .stride = sizeof p->rows[0], .elapsed = C0_COUNT(),
        .code = PRR_CODE, .return_address = PZF_RAM, .control_pc = PRR_CODE + 4 * (pzf_control - pzf_image),
        .stub = {pzf_stub[0], pzf_stub[1]},
    };
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    p->status[0] = pzf_si[6];
    p->mi[0] = pzf_mi[2];
    p->mask[0] = pzf_mi[3];
    p->dram[0] = pzf_si[0];
    accu_after_cleanup(pzf_capture);
    if (bytes > PRR_CODE_BYTES || !prr_idle(p->status[0], p->mi[0]) ||
        (p->status[0] & PRR_SI_ERROR))
        goto bad_setup;
    p->control[0] = pzf_ram[PZF_RAM_WORDS - 1];
    if (p->control[0] & 0xffu)
        goto bad_setup;

    accu_probe_save_video();
    PZF_SAVED.staged = 0;
    accu_on_cleanup(pzf_restore);
    if (!accu_probe_quiet_ntsc_video() || !accu_vi_start_scanout(0x13016, 0, 0x03ff0000) ||
        !(*pzf_ri & PRR_RI_ENABLE))
        goto bad_setup;
    for (unsigned i = 0; i < PZF_RAM_WORDS; ++i)
        PZF_SAVED.ram[i] = pzf_ram[i];
    if (PZF_SAVED.ram[PZF_RAM_WORDS - 1] != p->control[0] || pzf_si[6] != p->status[0] || pzf_mi[2] != p->mi[0])
        goto bad_setup;
    for (unsigned i = 0; i < PZF_STUB_WORDS; ++i) {
        PZF_SAVED.staged = i + 1;
        if (!pzf_store(i, pzf_stub[i], 0))
            goto bad_setup;
    }

    /* First execute only the independently verified RAM stub. Both
       visit orders require a successful marked return before using a
       PC in the zero window. */
    pzf_measure(p, &p->rehearsal, 0, 0, bytes);
    p->flags |= p->rehearsal.flags;
    for (unsigned i = 0; i < PZF_ROWS && !p->flags; ++i) {
        const unsigned cell = profile == PZF_REVERSE ? PZF_ROWS - 1 - i : i;
        struct pzf_row *const row = &p->rows[p->complete++];
        pzf_measure(p, row, cell % PZF_ARMS, cell / PZF_ARMS, bytes);
        p->flags |= row->flags;
    }

    if (!p->flags)
        pzf_grade(p);
    accu_exact_scored(result, p->flags, PRR_TIMING);
    return;

bad_setup:
    p->flags |= PRR_SETUP;
    accu_exact_scored(result, p->flags, PRR_TIMING);
}
