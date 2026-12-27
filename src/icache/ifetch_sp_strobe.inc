#include "refresh_hw.h"

/* This scope uses the exact SCS1 IMEM body and original Count taps. A
   longer NOP runway advances the opening by three CPU clocks per step
   while preserving its RCP residue. The Count half alternates. */
enum {
    STROBE_MAGIC = 0x53434131, /* SCA1 */
    STROBE_FORWARD = 0x4c, STROBE_REVERSE = 0x50,
    STROBE_CADENCES = 2, STROBE_ALU = 12, STROBE_ARMS = STROBE_ALU + 2,
    STROBE_SLOTS = SCR_PHASES * SCR_STROBE_STEPS * STROBE_ARMS,
    STROBE_ROWS = STROBE_CADENCES * STROBE_SLOTS,
    STROBE_Q = 256, STROBE_BANK_BAD = 0x400, STROBE_CONTEXT_BAD = 0x800,
};
static const uint8_t strobe_counts[STROBE_ALU] = {16, 17, 20, 24, 28, 31, 32, 48, 56, 60, 63, 64};

struct strobe_edge { uint32_t lo, hi, value; };
struct strobe_row {
    struct scs_row run;
    struct strobe_edge before[3], held;
    uint32_t cadence, base_phase, lead, ordinals, period[2];
    uint32_t cause[2], mi[2], padding_scored;
};
struct strobe_packet {
    uint32_t magic, version, profile, stride, expected, completed, flags, origin;
    uint32_t h_sync[2], leap[2], v_start, vi_control, pc, runner;
    uint32_t ri[2], busy[2], status[2], compare[2], elapsed;
    uint32_t horizontal_before[2], horizontal_after[2];
    struct strobe_row rows[STROBE_ROWS];
};
#define STROBE_PACKET (*(struct strobe_packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof STROBE_PACKET <= ACCU_probe_packet_BYTES &&
               sizeof(struct strobe_row) == 212 && offsetof(struct strobe_packet, rows) == 116,
               "SCA1 packet layout");
extern const uint32_t scr_phase_target[], scr_strobe_gate[];

static uint32_t strobe_ri(uint32_t *lo, uint32_t *hi)
{
    uint32_t low, high, value, dependent;
    /* The dependent ANDI keeps the trailing Count on the far side of
       the returned BANK sample. VR4300 UM §§4.3 and 6.3.3. */
    __asm__ volatile(
        ".set push\n\t.set noreorder\n\t"
        "mfc0 %0,$9\n\t lw %2,0(%4)\n\t andi %3,%2,1\n\t mfc0 %1,$9\n\t.set pop"
        : "=&r"(low), "=&r"(high), "=&r"(value), "=&r"(dependent)
        : "r"(0xa4700010u) : "memory");
    *lo = low;
    *hi = high;
    return value;
}

static bool strobe_edge(struct strobe_edge *edge, bool falling_only)
{
    uint32_t lo, hi;
    uint32_t prev = strobe_ri(&lo, &hi);
    const uint32_t start = lo;
    while (hi - start < TICKS_FROM_US(360)) {
        const uint32_t prev_lo = lo;
        const uint32_t next = strobe_ri(&lo, &hi);
        if (((prev ^ next) & RI_BANK) && (!falling_only || !(next & RI_BANK))) {
            *edge = (struct strobe_edge){prev_lo, hi, next};
            return true;
        }
        prev = next;
    }
    return false;
}

/* Comparing each lower edge with every upper edge eliminates the
   unknown epoch. Rounded-out endpoints represent a period in Q8 Count. */
static bool strobe_fit(const struct strobe_edge *edge, const unsigned *slots, unsigned n,
                       uint32_t initial, int32_t *pmin, int32_t *pmax)
{
    for (unsigned i = 0; i < n; ++i) {
        if (edge[i].hi == edge[i].lo || edge[i].hi - edge[i].lo > 112 ||
            ((edge[i].value ^ initial) & ~RI_BANK))
            return false;
        for (unsigned j = i + 1; j < n; ++j) {
            const int32_t span = slots[j] - slots[i];
            const int32_t low = ((int32_t)(edge[j].lo - edge[i].hi) * STROBE_Q) / span;
            const int32_t high = ((int32_t)(edge[j].hi - edge[i].lo) * STROBE_Q + span - 1) / span;
            if (low > *pmin)
                *pmin = low;
            if (high < *pmax)
                *pmax = high;
        }
    }
    return *pmin <= *pmax;
}

static bool strobe_cadence(struct strobe_row *r, unsigned total, uint32_t initial)
{
    const struct scr_sample *s = &r->run.s;
    const unsigned nominal = ((total + 1) * 963 + 500) / 1000;
    if (!s->done)
        return false;

    struct strobe_edge edges[] = {
        r->before[0], r->before[1], r->before[2],
        {s->edge[0], s->edge[1], s->ri[0]}, r->held,
    };
    /* A read at the refresh opportunity can suppress the public BANK
       toggle (RBO1). Recover opportunity ordinals from elapsed Count,
       then validate them with the common-period fit. Preserve the
       observed BANK bits independently of the inferred ordinals. */
    unsigned slots[5] = {0};
    for (unsigned i = 1; i < sizeof slots / sizeof *slots; ++i) {
        const unsigned gap = (edges[i].hi - edges[i - 1].hi + nominal / 2) / nominal;
        if (!gap || gap > 6)
            return false;
        slots[i] = slots[i - 1] + gap;
        r->ordinals = (r->ordinals << 8) | slots[i];
    }
    int32_t pmin = (nominal - 16) * STROBE_Q, pmax = (nominal + 16) * STROBE_Q;
    if (!strobe_fit(edges, slots, 4, initial, &pmin, &pmax))
        return false;
    r->period[0] = pmin;
    r->period[1] = pmax;

    /* The post-body edge is excluded from the retained fit. Test that
       the same epoch and period can account for it separately. */
    return strobe_fit(edges, slots, 5, initial, &pmin, &pmax);
}

static bool strobe_padding_quiet(const struct strobe_row *r)
{
    const struct scr_sample *s = &r->run.s;
    const uint32_t terminal = r->run.terminal - s->edge[0];
    const uint32_t drain = s->gpr - s->edge[0];
    const unsigned gaps = (r->ordinals & 255) - ((r->ordinals >> 8) & 255);
    const unsigned edge_width = s->edge[1] - s->edge[0];
    for (unsigned k = 1; k <= gaps; ++k) {
        const unsigned earliest = k * r->period[0] / STROBE_Q - 1;
        const unsigned latest = (k * r->period[1] + STROBE_Q - 1) / STROBE_Q + edge_width + 1;
        if (earliest <= drain && terminal <= latest)
            return false;
    }
    return true;
}

static void strobe_patch(unsigned clocks)
{
    const uintptr_t target = SCR_RUNNER + (scr_strobe_gate - scr_runner - clocks) * sizeof(uint32_t);
    void *const instruction = (void *)(SCR_RUNNER + (scr_phase_target - scr_runner) * sizeof(uint32_t));
    const uint32_t word = (*scr_phase_target & 0xffff0000u) | (target & 0xffffu);
    accu_install_code(instruction, &word, sizeof word);
}

static void strobe_measure(struct strobe_packet *p, struct strobe_row *r)
{
    uint32_t code[SCR_BODY_BYTES / sizeof(uint32_t)];
    struct scs_row *const s = &r->run;
    strobe_patch(r->lead);
    if (!scs_prepare(s, code))
        return;
    r->cause[0] = C0_CAUSE();
    r->mi[0] = refresh_read(0xa4300008u);
    if (!strobe_edge(&r->before[0], true) ||
        !strobe_edge(&r->before[1], false) || !strobe_edge(&r->before[2], false)) {
        s->flags = STROBE_BANK_BAD;
        return;
    }
    scs_launch(s->pc, p->origin, r->base_phase);
    const bool held = strobe_edge(&r->held, false);
    r->cause[1] = C0_CAUSE();
    r->mi[1] = refresh_read(0xa4300008u);
    scs_collect(s, p->origin, 0, code, SCR_AGE);
    if (!held || !strobe_cadence(r, p->h_sync[r->cadence], p->ri[0]))
        s->flags |= STROBE_BANK_BAD;
    if (((r->mi[0] ^ r->mi[1]) & ~8u) || ((r->cause[0] ^ r->cause[1]) & ~0x400u))
        s->flags |= STROBE_CONTEXT_BAD;
    if (!s->flags) {
        /* Exact entry and 16-iteration predictions come from SCS1.
           A BANK opportunity can intersect the padding at additional
           lengths. Retain that interval separately when it can cross. */
        r->padding_scored = strobe_padding_quiet(r);
        struct scs_row check = *s;
        const unsigned cut = s->count == 16 ? 2 : 0;
        if (s->count != 16)
            check.count = SCS_WORDS;
        if (!scs_timing(&check, false, false, cut, r->padding_scored))
            s->flags |= CBI_BAD_TIMING;
    }
}

static void strobe_capture(struct accu_result *result)
{
    struct strobe_packet *const p = &STROBE_PACKET;
    p->status[1] = C0_STATUS();
    p->compare[1] = C0_COMPARE();
    p->horizontal_after[0] = refresh_read(0xa440001cu);
    p->horizontal_after[1] = refresh_read(0xa4400020u);
    p->elapsed = TICKS_READ() - p->elapsed;
    if (p->compare[1] != p->compare[0] || p->status[1] != p->status[0] ||
        memcmp(p->horizontal_before, p->horizontal_after, sizeof p->horizontal_before))
        p->flags |= SCR_BAD_RESTORE;
    if (p->flags && result->kind != ACCU_FAULT)
        accu_exact(result, p->flags, 0);
    accu_probe_capture(PROBE_ID, p, offsetof(struct strobe_packet, rows) + p->completed * sizeof *p->rows);
}

static void strobe_run(struct accu_result *result, unsigned profile)
{
    struct accu_scope_selection selection;
    if (get_tv_type() != TV_NTSC || !accu_scope_read_selection(&selection) ||
        selection.version != ACCU_SCOPE_CONFIG_VERSION || selection.id != PROBE_ID ||
        selection.parameter != profile || sys_reset_type() != RESET_COLD) {
        accu_skip(result, ACCU_SKIP_BOOT_FIXTURE);
        return;
    }
    struct strobe_packet *const p = &STROBE_PACKET;
    memset(p, 0, offsetof(struct strobe_packet, rows));
    p->magic = STROBE_MAGIC;
    p->version = 2;
    p->profile = profile;
    p->stride = sizeof *p->rows;
    p->expected = STROBE_ROWS;
    p->pc = SCR_IMEM;
    p->runner = SCR_RUNNER;
    p->elapsed = TICKS_READ();
    p->status[0] = C0_STATUS();
    p->compare[0] = C0_COMPARE();
    p->horizontal_before[0] = refresh_read(0xa440001cu);
    p->horizontal_before[1] = refresh_read(0xa4400020u);
    p->h_sync[0] = REFRESH_NTSC_TOTAL;
    p->h_sync[1] = 4095;
    p->ri[0] = refresh_read(0xa4700010u);
    accu_after_cleanup(strobe_capture);
    if (!accu_probe_claim_rdp_sp_video(result)) {
        p->flags = SCR_BAD_SETUP;
        return;
    }
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    if (!accu_probe_quiet_ntsc_video() || (p->busy[0] = accu_refresh_devices_busy()) ||
        !(p->ri[0] & RI_ENABLE) || !accu_rdp_entry_phase(&p->origin)) {
        p->flags = SCR_BAD_SETUP;
        accu_exact(result, p->flags, 0);
        return;
    }
    p->vi_control = refresh_read(0xa4400000u);
    p->v_start = refresh_read(0xa4400028u);
    if (p->vi_control || p->v_start != 0x03ff0000u || refresh_read(0xa4400024u)) {
        p->flags = SCR_BAD_SETUP;
        accu_exact(result, p->flags, 0);
        return;
    }

    accu_install_code((void *)SCR_RUNNER, scr_runner, SCR_RUN_BYTES);
    const bool reverse = profile == STROBE_REVERSE;
    for (unsigned group = 0; group < STROBE_CADENCES; ++group) {
        const unsigned cadence = group ^ reverse;
        const unsigned total = p->h_sync[cadence];
        struct refresh_vi_horizontal saved;
        refresh_vi_match_ntsc(&saved, total);
        const uint32_t changed = TICKS_READ();
        while (TICKS_READ() - changed < TICKS_FROM_US(400)) {}
        p->leap[cadence] = refresh_read(0xa4400020u);
        if (refresh_read(0xa440001cu) != total || p->leap[cadence] != (total << 16 | total)) {
            p->flags |= SCR_BAD_SETUP;
            break;
        }
        for (unsigned i = 0; i < STROBE_SLOTS; ++i) {
            const unsigned index = reverse ? STROBE_SLOTS - 1 - i : i;
            const unsigned arm = index % STROBE_ARMS;
            const unsigned lead = SCR_STROBE_STEP * (index / STROBE_ARMS % SCR_STROBE_STEPS);
            const unsigned phase = index / (STROBE_ARMS * SCR_STROBE_STEPS);
            struct strobe_row *const r = &p->rows[p->completed++];
            *r = (struct strobe_row){
                .run = {.pc = SCR_IMEM, .source = SCS_SOURCE, .phase = (phase + lead) % SCR_PHASES,
                        .count = arm < STROBE_ALU ? strobe_counts[arm] : arm == STROBE_ALU ? 16 : 64,
                        .arm = arm < STROBE_ALU ? SCS_ALU : SCS_STORE},
                .cadence = cadence, .base_phase = phase, .lead = lead,
            };
            strobe_measure(p, r);
            p->flags |= r->run.flags;
        }
    }

    p->ri[1] = refresh_read(0xa4700010u);
    p->busy[1] = accu_refresh_devices_busy();
    if (p->busy[1] || ((p->ri[1] ^ p->ri[0]) & ~RI_BANK))
        p->flags |= SCR_BAD_SETUP;
    accu_exact(result, p->flags, 0);
}
