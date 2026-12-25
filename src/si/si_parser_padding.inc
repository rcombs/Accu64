#include "si_parser_padding_layout.h"

#define PPC_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.147.si_parser_padding")))
#define PPC_RODATA __attribute__((section(".rodata.accu64.after_scopes.final.147.si_parser_padding")))

enum {
    PPC_MAGIC = 0x50504331, /* PPC1 */
    PPC_SETUP = 1, PPC_STATE = 2, PPC_DATA = 4, PPC_PHASE = 8, PPC_RESTORE = 16, PPC_TIMING = 32,
    PPC_TRANSPORT_CONTROLS = 2, PPC_GUARD_WORD = 14,
    PPC_WORD_CLOCKS = 2 * SIR_PERIOD_COUNT, PPC_PAD_WORDS = 11, PPC_WRAP_WORDS = 7,
    PPC_TRANSPORT_CLOSE_WORDS = 96, PPC_PARSE_CLOSE_WORDS = 175,
    PPC_CLOSE_SKEW = 3,
};
/* A double nibble step may carry after byte 8, 16 and 24. The
   wrap hypothesis comes from the disassembled SM5 padding path.
   The hardware sampler makes no assumption about its duration. */
static const uint8_t ppc_full[] PPC_RODATA = {0, 1, 6, 7, 8, 9, 10, 14, 15, 16, 17, 23, 24, 25};
static const uint8_t ppc_compact[] PPC_RODATA = {0, 7, 8, 15, 16};

struct ppc_trace {
    uint32_t reference[3], wr[3], busy[2], irq[2], ready[3], open[3], close[3];
    uint32_t guard, value, status, mi;
};
struct ppc_row {
    uint32_t pad, command, age, reverse, flags;
    struct accu_refresh_edge bank;
    uint32_t ri, status_before, mi_before, status_after, mi_after;
    struct ppc_trace trace;
    uint32_t packet[WORDS];
};
struct ppc_report {
    uint32_t magic, version, stride, rows, complete, flags, elapsed, source, code, wr_pc, lw_pc, video;
    struct ppc_row row[4 * (sizeof ppc_full + PPC_TRANSPORT_CONTROLS)];
};

#define PPC_LIVE (*(struct ppc_trace *)ACCU_SCRATCH(cop1_zero_live))
_Static_assert(sizeof PPC_LIVE == PPC_TRACE_BYTES && sizeof PPC_LIVE <= ACCU_cop1_zero_live_BYTES &&
               offsetof(struct ppc_trace, wr) == PPC_WR && offsetof(struct ppc_trace, busy) == PPC_BUSY &&
               offsetof(struct ppc_trace, irq) == PPC_IRQ && offsetof(struct ppc_trace, ready) == PPC_READY &&
               offsetof(struct ppc_trace, open) == PPC_OPEN && offsetof(struct ppc_trace, close) == PPC_CLOSE &&
               offsetof(struct ppc_trace, guard) == PPC_GUARD_VALUE &&
               offsetof(struct ppc_trace, mi) == PPC_WR_MI && sizeof(struct ppc_report) <= ACCU_probe_packet_BYTES,
               "PPC1 scratch and capture layout");
extern const uint32_t ppc_image[], ppc_wr[], ppc_load[], ppc_end[];
typedef unsigned ppc_runner(struct ppc_trace *, uint32_t, unsigned);

static void ppc_fill(volatile uint32_t *source, unsigned padding, unsigned command)
{
    /* FE ends the list before any channel. Byte 63 is control, not
       part of the guarded tail or the parser stream. */
    for (unsigned word = 0; word < WORDS; ++word) {
        uint32_t value = 0;
        for (unsigned lane = 0; lane < 4; ++lane) {
            const unsigned pos = 4 * word + lane;
            const unsigned byte = pos == 63 ? command : pos < padding ? 0xff :
                                  pos == padding ? 0xfe : (0x5a ^ pos);
            value = (value << 8) | byte;
        }
        source[word] = value;
    }
    fence();
}

static PPC_CODE unsigned ppc_check(struct ppc_row *r, volatile const uint32_t *source)
{
    const struct ppc_trace *const t = &r->trace;
    unsigned flags = 0;
    if (!sil_idle(r->status_before, r->mi_before) || !sil_idle(r->status_after, r->mi_after) ||
        (t->status & SI_BUSY) || !(t->status & SI_INTERRUPT) || !(t->mi & MI_SI) ||
        ((t->status ^ r->status_before) & SI_ERROR) || ((r->status_after ^ r->status_before) & SI_ERROR))
        flags |= PPC_STATE;
    if (t->guard != source[PPC_GUARD_WORD] || t->value != source[PPC_GUARD_WORD])
        flags |= PPC_DATA;
    for (unsigned w = 0; w < WORDS; ++w) {
        r->packet[w] = pif_ram[w];
        const uint32_t expected = w == WORDS - 1 ? source[w] & ~1u : source[w];
        if (r->packet[w] != expected)
            flags |= PPC_DATA;
    }
    if (!(r->ri & SIR_RI_ENABLE) || r->bank.upper - r->bank.lower > 128 ||
        t->reference[0] - r->bank.upper > 8192 ||
        !sir_taps(t->reference) || !sir_taps(t->wr) || !sir_taps(t->ready) ||
        !sir_taps(t->open) || !sir_taps(t->close) ||
        sir_clocks(t->reference, 0, t->wr, 0) != 2 * PPC_START ||
        sir_clocks(t->ready, 0, t->open, 0) != (int)(2 * r->age) ||
        t->busy[1] - t->busy[0] > 96 || t->irq[1] - t->irq[0] > 96 ||
        t->ready[0] - t->wr[2] > 16384 ||
        t->ready[0] - t->busy[1] > 16384 || t->ready[0] - t->irq[1] > 16384)
        flags |= PPC_PHASE;
    return flags;
}

static PPC_CODE void ppc_score(struct ppc_report *p)
{
    for (unsigned i = 0; i < p->complete; ++i) {
        struct ppc_row *const r = &p->row[i];
        const struct ppc_trace *const t = &r->trace;
        /* ppc_check fixes the WR issue relative to the dependent guard
           close. Measure the first eligible reply slot from that same
           guard. Either dependent observation can lag by three CPU
           clocks, and whole periods after the first slot are allowed. */
        bool pass;
        if (r->age == PPC_EARLY) {
            const int close = sir_clocks(t->reference, 0, t->close, 0);
            const int words = r->command ? PPC_PARSE_CLOSE_WORDS + PPC_PAD_WORDS * r->pad +
                                           PPC_WRAP_WORDS * (r->pad / 8) : PPC_TRANSPORT_CLOSE_WORDS;
            pass = close >= PPC_WORD_CLOCKS * words - PPC_CLOSE_SKEW;
        } else {
            pass = sir_clocks(t->open, 2, t->close, 0) >= 1957; /* SIHE raw dependent-LW floor. */
        }
        if (!pass) {
            r->flags |= PPC_TIMING;
            p->flags |= PPC_TIMING;
        }
    }
}

static PPC_CODE void si_parser_padding(struct accu_result *result, bool full)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    if (!claim_si(result))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    accu_probe_save_video();
    accu_on_cleanup(release_si_and_restore_video);
    struct ppc_report *const p = (void *)ACCU_SCRATCH(probe_packet);
    volatile struct si_scratch *const work = uncached_scratch();
    volatile const uint32_t *const ri = (void *)0xa4700010u;
    const unsigned profiles = full ? sizeof ppc_full : sizeof ppc_compact;
    const uint8_t *const pads = full ? ppc_full : ppc_compact;
    const unsigned cells = 2 * (profiles + PPC_TRANSPORT_CONTROLS);
    const unsigned bytes = 4 * (ppc_end - ppc_image);
    memset(p, 0, sizeof *p);
    p->magic = PPC_MAGIC;
    p->version = 1;
    p->stride = sizeof p->row[0];
    p->rows = 2 * cells;
    p->source = physical(work->left);
    p->code = SIL_RUNNER;
    p->wr_pc = p->code + 4 * (ppc_wr - ppc_image);
    p->lw_pc = p->code + 4 * (ppc_load - ppc_image);
    const uint32_t start = count_now();
    if (bytes > SIL_CODE_BYTES || !accu_probe_quiet_ntsc_video() || !accu_refresh_begin(result)) {
        p->flags = PPC_SETUP;
        goto done;
    }
    p->video = *(volatile const uint32_t *)0xa4400000u;
    accu_install_code(ACCU_SCRATCH(si_stream_code), ppc_image, bytes);
    /* Establish the invariant tail word used by the serial reference. */
    ppc_fill(work->left, 0, 0);
    changed_packet = true;
    if (!write_packet(work->left)) {
        p->flags = PPC_SETUP;
        goto done;
    }

    for (unsigned i = 0; i < p->rows; ++i) {
        const unsigned slot = i < cells ? i : p->rows - 1 - i;
        const unsigned profile = slot / 2;
        struct ppc_row *const r = &p->row[p->complete++];
        r->command = profile < profiles;
        r->pad = r->command ? pads[profile] : 24 * (profile - profiles);
        r->age = slot & 1 ? PPC_SETTLED : PPC_EARLY;
        r->reverse = i >= cells;
        ppc_fill(work->left, r->pad, r->command);

        /* RI is enabled for all visits. The rising edge groups refresh
           history, and the dependent PIF guard anchors the actual offer. */
        if (!accu_refresh_rising_window(result, true, &r->bank)) {
            r->flags = PPC_SETUP;
        } else {
            r->ri = *ri;
            r->status_before = si[SI_STATUS];
            r->mi_before = *mi_irq;
            const unsigned bad = ((ppc_runner *)ACCU_SCRATCH(si_stream_code))(&PPC_LIVE, p->source, 2 * r->age);
            if (!accu_refresh_resume(result) || bad) {
                r->flags = PPC_SETUP;
            } else {
                r->trace = PPC_LIVE;
                r->status_after = si[SI_STATUS];
                r->mi_after = *mi_irq;
                r->flags = ppc_check(r, work->left);
            }
        }
        p->flags |= r->flags;
        if (r->flags & (PPC_SETUP | PPC_STATE))
            break;
    }
done:
    accu_refresh_cleanup(result);
    if (p->complete != p->rows || p->video || result->kind == ACCU_DIFFERENT)
        p->flags |= PPC_SETUP;
    if (changed_packet) {
        if (wait_idle()) {
            acknowledge();
            if (accu_si_restore_idle_packet(work->saved)) {
                for (unsigned w = 0; w < WORDS; ++w)
                    if (pif_ram[w] != work->saved[w])
                        p->flags |= PPC_RESTORE;
                changed_packet = (p->flags & PPC_RESTORE) != 0;
            }
        }
        if (changed_packet)
            p->flags |= PPC_RESTORE;
    }
    if (!p->flags)
        ppc_score(p);
    p->elapsed = count_now() - start;
    accu_probe_capture(SI_COMPLETION_OWNER, p, offsetof(struct ppc_report, row) + p->complete * p->stride);
    accu_exact_scored(result, p->flags, PPC_TIMING);
}

#undef PPC_CODE
