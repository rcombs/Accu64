#include "ifetch_sp_branch_distance_layout.h"

#define SBD_TEXT __attribute__((noipa, section(".text.accu64.after_scopes.final.999.zzz_sp_branch_distance")))

enum {
    SBD_ID = 4088, SBD_MAGIC = 0x53424431, /* SBD1 */
    SBD_DISTANCES = 4, SBD_CUTS = 2, SBD_OPERANDS = 2, SBD_MODES = 4,
    SBD_COMPACT_PHASES = 3,
    SBD_CELLS = SBD_DISTANCES * SBD_MODES * SBD_OPERANDS,
    SBD_ROWS = SCR_PHASES * SBD_CUTS * SBD_CELLS,
    SBD_COMPACT = SBD_COMPACT_PHASES * SBD_CELLS,
    SBD_SKIP = 16, SBD_TERMINAL = 27, SBD_WORDS = 56,
    SBD_TIMING = CBI_BAD_TIMING,
};
enum { SBD_ALU_BRANCH, SBD_UNTAKEN, SBD_FALLTHROUGH, SBD_REDIRECT };
enum {
    SBD_OP_ALU, SBD_OP_STORE, SBD_OP_UNTAKEN, SBD_OP_TAKEN = SBD_OP_UNTAKEN + 2,
    SBD_OP_DELAY = SBD_OP_TAKEN + 2, SBD_OP_CONTINUE, SBD_OP_TARGET, SBD_OP_TERMINAL, SBD_EPILOGUE = 5,
};

struct sbd_row {
    struct dcc_row run;
    uint32_t distance, mode, cut, clocks, operand;
    uint32_t dest[3];
};
struct sbd_packet {
    struct spa_header header;
    uint32_t pc, origin, count, expected, stride, ri;
    struct sbd_row rows[SBD_ROWS];
};
#define SBD_PACKET (*(struct sbd_packet *)ACCU_SCRATCH(probe_packet))
#define SBD_VIDEO ((struct refresh_vi_horizontal *)(&SBD_PACKET + 1))
extern const uint32_t sbd_prefix[], sbd_ops[];

_Static_assert(sizeof SBD_PACKET + sizeof *SBD_VIDEO <= ACCU_probe_packet_BYTES &&
               offsetof(struct sbd_packet, rows) == 88 && sizeof(struct sbd_row) == 212 &&
               SBD_STORE_SLOT + SBD_DISTANCES + 2 < SBD_TERMINAL &&
               SBD_TERMINAL + SBD_CUTS - 1 + SBD_SKIP + SBD_EPILOGUE <= SBD_WORDS &&
               SCR_DMEM + SBD_WORDS * 4 < DCC_DEST - 4 &&
               (SBD_SKIP * 4) % 32 == 0, "SBD1 image, redirect alignment and packet layout");

static struct sbd_row sbd_visit(unsigned index)
{
    struct sbd_row row = {0};
    row.run.arm = index % SBD_OPERANDS;
    index /= SBD_OPERANDS;
    row.mode = index % SBD_MODES;
    index /= SBD_MODES;
    row.distance = 1 + index % SBD_DISTANCES;
    index /= SBD_DISTANCES;
    row.run.phase = index % SCR_PHASES;
    row.cut = index / SCR_PHASES;
    row.run.source = DCC_DEST;
    row.run.count = 1;
    row.run.age = SCR_AGE;
    return row;
}

static void sbd_check_payload(struct sbd_row *row)
{
    struct dcc_row *const r = &row->run;
    const unsigned marker = row->mode == SBD_REDIRECT ? 5 : 3;
    const uint32_t stored = r->arm ? SBD_PAYLOAD : DCC_GUARD;
    if (row->operand != SBD_PAYLOAD || r->expected != marker || r->value != marker ||
        row->dest[0] != (DCC_GUARD ^ UINT32_MAX) || row->dest[1] != stored ||
        row->dest[2] != (DCC_GUARD ^ 1))
        r->flags |= DCC_DATA;
}

static struct sbd_row *sbd_at(struct sbd_packet *p, unsigned cell)
{
    return &p->rows[p->header.profile == ACCU_RECIPROCAL_REVERSE ? p->expected - 1 - cell : cell];
}

static SBD_TEXT void sbd_grade(struct sbd_packet *p)
{
    static const unsigned bias[] = {0, 2, 1};
    static const unsigned openings[] = {239, 241, 240, 240, 240, 240};
    for (unsigned cell = 0; cell < p->count; ++cell) {
        struct sbd_row *const row = sbd_at(p, cell);
        struct dcc_row *const r = &row->run;
        /* The qualified redirect and sequential paths use the same
           number of executed fetches at the same cost. The SW adds
           one RCP clock. The later cut adds one SP fetch. */
        const unsigned clocks = 962 + bias[r->phase % 3] + 3 * r->arm + 30 * row->cut;
        const unsigned open_half = r->phase & 1;
        const unsigned close_half = (open_half + clocks) & 1;
        const unsigned entry = openings[r->phase];
        const unsigned returned = 2 - close_half;
        const unsigned run = (clocks + open_half - close_half) / 2 - entry - 30 - returned;
        const unsigned actual_phase = (2 * ((r->close[0] - p->origin) % 3) + r->close[1] - r->close[0] - 1) % 6;
        const unsigned close_phase = (r->phase + clocks) % 6;

        bool ok = accu_timing_in_range(row->clocks, clocks, clocks);
        ok &= accu_timing_in_range(2 * (r->entry - r->open[2]), 2 * entry, 2 * entry);
        ok &= accu_timing_in_range(2 * (r->terminal - r->entry), 2 * run, 2 * run);
        ok &= accu_timing_in_range(2 * (r->drain - r->terminal), 60, 60);
        ok &= accu_timing_in_range(2 * (r->close[0] - r->drain), 2 * returned, 2 * returned);
        ok &= accu_timing_in_range(actual_phase, close_phase, close_phase);
        if (r->arm)
            ok &= accu_timing_in_range((int32_t)row->clocks - (int32_t)sbd_at(p, cell - 1)->clocks, 3, 3);
        if (row->mode)
            ok &= accu_timing_in_range((int32_t)row->clocks -
                                       (int32_t)sbd_at(p, cell - row->mode * SBD_OPERANDS)->clocks, 0, 0);
        if (row->cut)
            ok &= accu_timing_in_range((int32_t)row->clocks -
                                       (int32_t)sbd_at(p, cell - SCR_PHASES * SBD_CELLS)->clocks, 30, 30);
        if (!ok) {
            r->flags |= SBD_TIMING;
            p->header.flags |= SBD_TIMING;
        }
    }
}

static SBD_TEXT void sbd_image(const struct sbd_row *row, uint32_t image[SBD_WORDS])
{
    const unsigned branch = SBD_STORE_SLOT + row->distance;
    const unsigned skip = row->mode == SBD_REDIRECT ? SBD_SKIP : 0;
    for (unsigned i = SBD_STORE_SLOT; i < SBD_WORDS; ++i)
        image[i] = sbd_ops[SBD_OP_ALU];
    memcpy(image, sbd_prefix, SBD_STORE_SLOT * sizeof *image);
    image[SBD_STORE_SLOT] = sbd_ops[row->run.arm ? SBD_OP_STORE : SBD_OP_ALU];
    if (row->mode != SBD_ALU_BRANCH) {
        const unsigned op = row->mode == SBD_UNTAKEN ? SBD_OP_UNTAKEN : SBD_OP_TAKEN;
        /* VR4300 UM chapter 16, BEQ/BNE. Use the same two source
           registers in both branches. The separate target skips 16
           words and keeps the same offset inside an I-cache line. */
        image[branch] = (sbd_ops[op] & 0xffff0000u) | (1 + skip);
    }
    image[branch + 1] = sbd_ops[SBD_OP_DELAY];
    image[branch + 2] = sbd_ops[SBD_OP_CONTINUE];
    if (skip)
        image[branch + 2 + skip] = sbd_ops[SBD_OP_TARGET];
    memcpy(image + SBD_TERMINAL + row->cut + skip, sbd_ops + SBD_OP_TERMINAL,
           SBD_EPILOGUE * sizeof *image);
}

static SBD_TEXT void sbd_measure(const struct sbd_packet *p, struct sbd_row *row)
{
    struct dcc_row *const r = &row->run;
    uint32_t image[SBD_WORDS];
    sbd_image(row, image);
    for (unsigned i = 0; i < SBD_WORDS; ++i)
        dcc_code[i] = image[i];
    for (int i = -1; i <= 1; ++i)
        dcc_dest[i] = DCC_GUARD ^ (uint32_t)i;
    SCR_LIVE.sample.done = 0;
    __asm__ volatile("sync" ::: "memory");

    r->sp[0] = *cbi_sp_status;
    r->pi[0] = *PI_STATUS;
    r->mi[0] = refresh_read(0xa4300008u);
    r->cause[0] = C0_CAUSE();
    if (!cbi_halted(r->sp[0]) || (r->pi[0] & 15) || accu_refresh_devices_busy()) {
        r->flags = DCC_IDLE;
        return;
    }
    if (!strobe_edge(&r->bank[0], true) || !strobe_edge(&r->bank[1], false) || !strobe_edge(&r->bank[2], false)) {
        r->flags = DCC_BANK;
        return;
    }

    /* The shared cached runner warms before sampling the rising BANK
       and gates the actual opening against the calibrated DPC origin.
       The branch body keeps all live measurements in registers. */
    scs_launch(SCR_DMEM, p->origin, r->phase);
    const bool held = strobe_edge(&r->bank[4], false);
    const struct scr_sample *const s = &SCR_LIVE.sample;
    memcpy(r->open, s->open, sizeof r->open);
    memcpy(r->close, s->close, sizeof r->close);
    r->entry = s->late;
    r->terminal = s->gpr;
    r->drain = s->seed;
    r->value = s->early;
    r->expected = row->mode == SBD_REDIRECT ? 5 : 3;
    row->operand = SCR_LIVE.early_copy;
    r->sp[1] = *cbi_sp_status;
    r->pi[1] = *PI_STATUS;
    r->mi[1] = refresh_read(0xa4300008u);
    r->cause[1] = C0_CAUSE();
    r->ri[0] = s->ri[0];
    r->ri[1] = s->ri[1];
    r->bank[3] = (struct strobe_edge){s->edge[0], s->edge[1], s->ri[0]};
    if (r->sp[0] != r->sp[1] || r->pi[0] != r->pi[1] || s->vi || accu_refresh_devices_busy() ||
        ((r->mi[0] ^ r->mi[1]) & ~8u) || ((r->cause[0] ^ r->cause[1]) & ~0x8400u) ||
        ((r->ri[1] ^ p->ri) & ~RI_BANK))
        r->flags |= DCC_IDLE;
    if (!held || !dcc_bank_fit(r, p->ri) ||
        r->close[2] - r->bank[3].lo + 1 >= (unsigned)(r->period[0] / STROBE_Q))
        r->flags |= DCC_BANK;

    const uint32_t age = r->open[2] - r->bank[3].hi;
    if (!s->done || s->marker != SCR_DMEM || s->prime != SCR_PRIME_WORD ||
        !dcc_elapsed(r, &row->clocks) || age - SCR_AGE > 63 ||
        2 * ((r->open[2] - p->origin) % 3) + r->open[1] - r->open[0] - 1 != r->phase ||
        r->entry - r->open[2] >= r->terminal - r->open[2] ||
        r->terminal - r->open[2] >= r->drain - r->open[2] ||
        r->drain - r->open[2] >= r->close[0] - r->open[2])
        r->flags |= DCC_TIMELINE;
    for (int i = -1; i <= 1; ++i)
        row->dest[i + 1] = dcc_dest[i];
    sbd_check_payload(row);
    for (unsigned i = 0; i < SBD_WORDS; ++i)
        if (dcc_code[i] != image[i])
            r->flags |= DCC_DATA;
}

static SBD_TEXT void sbd_restore(void)
{
    refresh_vi_restore_horizontal(SBD_VIDEO);
    accu_probe_restore_rdp_sp_video();
}

static SBD_TEXT void sbd_capture(struct accu_result *result)
{
    struct sbd_packet *const p = &SBD_PACKET;
    if (p->count != p->expected)
        p->header.flags |= DCC_SETUP;
    spa_finish(&p->header, result);
    accu_probe_capture(SBD_ID, p, offsetof(struct sbd_packet, rows) + p->count * sizeof *p->rows);
}

static SBD_TEXT void sbd_test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    struct sbd_packet *const p = &SBD_PACKET;
    const unsigned profile = accu_test_argument();
    const bool reverse = profile == ACCU_RECIPROCAL_REVERSE;
    const bool compact = profile != ACCU_RECIPROCAL_FORWARD && !reverse;
    memset(p, 0, offsetof(struct sbd_packet, rows));
    p->header = (struct spa_header){.magic = SBD_MAGIC, .version = 1, .profile = profile, .groups = 1,
                                  .elapsed = TICKS_READ()};
    p->pc = SCR_DMEM;
    p->expected = compact ? SBD_COMPACT : SBD_ROWS;
    p->stride = sizeof *p->rows;
    spa_snapshot(&p->header, 0);
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    accu_after_cleanup(sbd_capture);
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    if (!accu_probe_quiet_ntsc_video() || !accu_rdp_entry_phase(&p->origin)) {
        p->header.flags |= DCC_SETUP;
        return;
    }
    refresh_vi_match_ntsc(SBD_VIDEO, DCC_TOTAL);
    accu_on_cleanup(sbd_restore);
    const uint32_t settle = TICKS_READ();
    while (TICKS_READ() - settle < TICKS_FROM_US(400)) {}
    p->ri = refresh_read(0xa4700010u);
    if (refresh_read(0xa440001cu) != DCC_TOTAL || refresh_read(0xa4400020u) != (DCC_TOTAL << 16 | DCC_TOTAL) ||
        refresh_read(0xa4400000u) || refresh_read(0xa4400024u) || refresh_read(0xa4400028u) != V_EMPTY ||
        !(p->ri & RI_ENABLE)) {
        p->header.flags |= DCC_SETUP;
        return;
    }
    accu_install_code((void *)SCR_RUNNER, scr_runner, SCR_RUN_BYTES);
    const uintptr_t taps = SCR_RUNNER + 4 * (scr_ledger_capture - scr_runner);
    accu_install_code((void *)taps, dcc_taps, 8);
    refresh_write(SCR_PRIME | 0x20000000u, SCR_PRIME_WORD);

    for (unsigned i = 0; i < p->expected; ++i) {
        struct sbd_row *const row = &p->rows[p->count++];
        *row = sbd_visit(reverse ? p->expected - 1 - i : i);
        sbd_measure(p, row);
        p->header.flags |= row->run.flags;
    }
    if (!p->header.flags)
        sbd_grade(p);
}
