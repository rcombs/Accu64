#include "sp/sp_status_interlock.h"

enum {
    ISD_MAGIC = 0x49534431, /* ISD1 */
    ISD_FIRST = 14, ISD_LAST = 23, ISD_SLOTS = ISD_LAST - ISD_FIRST + 3,
    ISD_MARKER_SLOT = 18, ISD_MARKER_GATE = 176, ISD_SETTLED_CPU = 216,
};
static const uint8_t isd_marker_cuts[] IL_DATA = {194, 198, 200, 202, 204, 206, 208, 210, 220};
static const uint8_t isd_cpu_cuts[] IL_DATA = {196, 198, ISD_SETTLED_CPU};
enum {
    ISD_LOCAL_ROWS = RETIRE_WORD_KINDS * ISD_SLOTS,
    ISD_MARKER_ROWS = IL_ORDERS * sizeof isd_marker_cuts,
    ISD_CELLS = IL_ADMISSIONS * 2 * (ISD_LOCAL_ROWS + ISD_MARKER_ROWS),
    ISD_ROWS = VISITS * (ISD_CELLS + 3 * sizeof isd_cpu_cuts),
};
#define isd (*(struct il_packet *)((uint8_t *)ACCU_SCRATCH(probe_packet) + DR_STAGE_BYTES))
_Static_assert(DR_STAGE_BYTES + sizeof isd + ISD_ROWS * sizeof(struct il_row) <= ACCU_probe_packet_BYTES,
               "SP interlock report fits beside the visitor workspace");

static IL_CODE void il_stage_rsp(const struct dip_key *key, uint32_t source, const struct il_arm *arm)
{
    const unsigned offer = accu_first_rsp_offer - accu_first_rsp;
    const unsigned tap = accu_first_rsp_read - accu_first_rsp;
    imem[15] = accu_first_rsp[15];
    for (int i = -3; i <= 4; ++i)
        imem[tap + i] = accu_first_rsp[tap + i];
    imem[offer - 2] = accu_first_rsp[offer - 2];
    imem[offer - 1] = accu_first_rsp[offer - 1];
    if (arm->kind >= IL_CPU_WORD) {
        dip_stage_rsp(key, source);
        return;
    }

    struct dip_key rsp_key = *key;
    rsp_key.observer = DIP_LOCAL_TAG;
    rsp_key.cut = arm->slot - 5;
    dip_stage_rsp(&rsp_key, source);
    il_stage_offer(imem + offer, arm->admission, accu_first_rsp[offer - 2], accu_first_rsp[offer - 1]);
    retire_stage_taps(imem + tap, arm->observer, PGO_SP_OWNER_DEST, 8);
    imem[15] = 0x3c120001u;      /* lui r18,1 for SET_SIG3. */
    imem[tap - 3] = arm->before_status ? 0x40922000u : 0;
    imem[tap + 3] = 0x00004825u; /* or r9,zero,zero for the drain store. */
    imem[tap + 4] = 0x40872000u; /* mtc0 r7,SP_STATUS (SET_SIG2). */
    fence();
}

static IL_CODE void il_stage_cpu(const struct il_arm *arm)
{
    if (arm->kind != IL_LOCAL && arm->kind != IL_CPU_SHAM)
        return;
    uint32_t *const extra = (uint32_t *)ACCU_SCRATCH(grant_inc_code) + (accu_row_inc_end - accu_row_cpu);
    uint32_t *const tap = extra + (accu_cross_access - accu_cross_extra);
    *(volatile uint32_t *)UncachedAddr(tap) = 0;
    fence();
    inst_cache_hit_invalidate(tap, sizeof *tap);
}

static IL_CODE void isd_sample(struct dip_key key, unsigned kind, unsigned clients, unsigned direction,
                               const struct il_arm *detail)
{
#define DSV_INTERLOCK
#include "rdram_dpc_first_visit.inc"
#undef DSV_INTERLOCK
}

static IL_CODE unsigned isd_check(const struct il_row *row)
{
    const struct retire_row *r = &row->raw;
    const struct il_arm *arm = &row->key;
    if (arm->kind >= IL_CPU_WORD) {
        if (arm->kind == IL_CPU_WORD) {
            if (r->cpu_value != OLD && r->cpu_value != r->expected)
                return BAD_DATA;
            if (r->slot == ISD_SETTLED_CPU && r->cpu_value != r->expected)
                return BAD_DATA;
        }
        if (arm->kind == IL_CPU_SHAM && r->cpu_value != DIP_REWRITE)
            return BAD_DATA;
        if (arm->kind == IL_CPU_STATUS && (r->slot == ISD_SETTLED_CPU) && (r->cpu_value & SP_STATUS_DMA_BUSY))
            return BAD_SP;
        return 0;
    }

    const uint32_t signals = SP_STATUS_SIG2 | (arm->before_status ? SP_STATUS_SIG3 : 0) |
                             (arm->admission == IL_SPACED_SIG0 ? SP_STATUS_SIG0 : 0);
    if ((r->sp_status & (SP_STATUS_SIG0 | SP_STATUS_SIG2 | SP_STATUS_SIG3)) != signals)
        return BAD_SP;
    if (arm->kind == IL_LOCAL && r->cpu_value != DIP_REWRITE)
        return BAD_DATA;
    const bool settled = arm->slot == RETIRE_SETTLED;
    if (arm->observer == RETIRE_DRAM)
        return (r->sample.word == 0 || dip_address(r->sample.word, r->source)) &&
               (!settled || r->sample.word == r->source + 8) ? 0 : BAD_SP;
    if (retire_reads_busy(arm->observer) && !retire_busy_ok(r, settled))
        return BAD_SP;
    return retire_data_ok(r, OLD, settled) ? 0 : BAD_DATA;
}

static IL_CODE void isd_visit(unsigned visit, unsigned cut, struct il_arm arm)
{
    const struct dip_key key = {
        /* Finish the parked START/END sham early so it cannot bunch
           neighboring CPU marker taps into the same actual opening. */
        .visit = visit, .delay = DS_DELAY, .gate = arm.kind == IL_MARKER ? ISD_MARKER_GATE : DH_CENTER,
        .observer = DIP_CPU_STATUS, .cut = cut,
    };
    ds.completed = 0;
    memset(&ds.rows[0], 0, sizeof ds.rows[0]);
    isd_sample(key, DS_LITERAL, DS_SP_ONLY, 0, &arm);
    const struct cross_row *const w = &ds.rows[0].cross;
    struct il_row *const row = &isd.rows[isd.complete++];
    arm.cpu_cut = cut;
    row->key = arm;
    row->raw = (struct retire_row){
        .sequence = isd.complete, .flags = ds.flags, .visit = visit,
        .observer = arm.observer, .slot = arm.slot ? arm.slot : cut, .source = ARENA + SP_OFFSET, .expected = RHG_TAG_HIGH,
        .epoch = w->epoch, .beam_line = w->beam_at, .beam = {w->beam.lo, w->beam.hi},
        .release = {w->release.lo, w->release.hi}, .start = {w->start.lo, w->start.hi},
        .end_offer = {w->end.lo, w->end.hi}, .cpu_tap = {w->tap.lo, w->tap.hi},
        .ri_before = w->ri_before, .ri_after = w->ri_after, .cpu_value = w->tap_value,
        .sample = {dmem[PGO_SP_PEER / 4], w->local_value, dmem[PGO_SP_PEER_END / 4]},
        .sp_status = w->sp_status, .terminal_addr = w->sp_dram, .terminal_len = w->sp_len,
        .tag_hi = w->tag_hi, .tag_lo = w->tag_lo, .dp_current = w->dp_current, .dp_status = w->dp_status,
        .mi = w->mi, .ack = w->ack,
    };
    if (!row->raw.flags)
        row->raw.flags = isd_check(row);
    isd.flags |= row->raw.flags;
}

static IL_CODE void isd_matrix(unsigned visit)
{
    const unsigned cells = ISD_LOCAL_ROWS + ISD_MARKER_ROWS;
    const unsigned count = ISD_CELLS + 3 * sizeof isd_cpu_cuts;
    for (unsigned i = 0; i < count && !ds.flags; ++i) {
        unsigned cell = ordered(i, count, visit);
        if (cell >= ISD_CELLS) {
            cell -= ISD_CELLS;
            const unsigned kind = IL_CPU_WORD + cell % 3;
            isd_visit(visit, isd_cpu_cuts[cell / 3], (struct il_arm){IL_SPACED_SIG0, 0, kind, RETIRE_CPU, 0});
            continue;
        }
        const unsigned variant = cell / cells;
        struct il_arm arm = {.admission = variant / 2, .before_status = variant % 2};
        cell %= cells;
        if (cell < ISD_LOCAL_ROWS) {
            arm.observer = cell % RETIRE_WORD_KINDS;
            arm.slot = il_slot(cell / RETIRE_WORD_KINDS, ISD_FIRST, ISD_LAST, RETIRE_SETTLED);
            isd_visit(visit, rt_cpu_cuts[0], arm);
        } else {
            cell -= ISD_LOCAL_ROWS;
            arm.kind = IL_MARKER;
            arm.observer = cell % IL_ORDERS;
            arm.slot = ISD_MARKER_SLOT;
            isd_visit(visit, isd_marker_cuts[cell / IL_ORDERS], arm);
        }
    }
}

IL_CODE void accu_rdram_sp_interlock(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    prepare_video();
    const size_t bytes = sizeof isd + ISD_ROWS * sizeof(struct il_row);
    memset(&isd, 0, bytes);
    isd.magic = ISD_MAGIC;
    isd.version = 1;
    isd.count = ISD_ROWS;
    isd.stride = sizeof(struct il_row);
    isd.offer_pc = 4 * (accu_first_rsp_offer - accu_first_rsp);
    isd.sample_pc = 4 * (accu_first_rsp_read - accu_first_rsp);
    isd.destination = PGO_SP_OWNER_DEST;
    isd.line = LINE;
    isd.cpu_pc = (uintptr_t)ACCU_SCRATCH(grant_inc_code) +
                 4 * ((accu_row_inc_end - accu_row_cpu) + (accu_cross_access - accu_cross_extra));
    ds.control = vi[0];
    ds.flags = 0;
    if (!cross_install() || REG(0xa4500004u) || REG(0xa450000cu) & 0xc0000000u ||
        ((REG(0xa4600010u) | REG(0xa4800018u)) & 3) || *mi & (MI_SP | MI_DP)) {
        isd.flags = BAD_SETUP;
    } else {
        C0_WRITE_STATUS(C0_STATUS() & ~1u);
        dp[3] = 0x15;
        seed_row_history(ARENA, 0);
        seed_row_history(RHG_NEAR, 1);
        REG(0xa0000000u | RHG_CLEAN_PRIME) = PRIME;
        REG(0xa0000000u | DIP_PRIMER) = PRIME;
        REG(0xa0000000u | (DIP_PRIMER + 4)) = OLD;
        for (unsigned i = 0; i < (unsigned)(accu_first_rsp_end - accu_first_rsp); ++i)
            imem[i] = accu_first_rsp[i];
        fence();
        struct row settle;
        if (!align_beam(&settle))
            isd.flags |= BAD_BEAM;
        else
            for (unsigned visit = 0; visit < VISITS && !ds.flags; ++visit)
                isd_matrix(visit);
    }
    sp[4] = SP_WSTATUS_CLEAR_SIG3;
    fence();
    if (isd.complete != isd.count)
        isd.flags |= BAD_SETUP;
    const unsigned flags = isd.flags;
    void *const packet = ACCU_SCRATCH(probe_packet);
    memmove(packet, &isd, bytes);
    data_cache_hit_writeback(packet, bytes);
    accu_probe_capture(ACCU_RDP_MAPPED_SP_PHASE, packet, bytes);
    accu_exact(result, flags, 0);
}
