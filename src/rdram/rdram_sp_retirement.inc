#include "sp/sp_retire_observer.h"

enum { RT_MAGIC = 0x44535636 }; /* DSV6 */
static const uint8_t rt_cpu_cuts[] __attribute__((section(".rodata.accu64.after_scopes.final.15.sp_retirement"))) = {
    176, 194, 198, 200, 204, 208, 212, 216, 220, 248,
};
enum { RT_ROWS = VISITS * 2 * 2 * (RETIRE_WORD_KINDS * RETIRE_SLOTS + sizeof rt_cpu_cuts) };

#define rt_packet (*(struct retire_packet *)((uint8_t *)ACCU_SCRATCH(probe_packet) + DR_STAGE_BYTES))
_Static_assert(DR_STAGE_BYTES + sizeof rt_packet + RT_ROWS * sizeof(struct retire_row) <= ACCU_probe_packet_BYTES,
               "DSV6 report fits beside its visitor workspace");

static RETIRE_CODE void rt_stage_rsp(const struct dip_key *key, uint32_t source, unsigned observer)
{
    const unsigned tap = accu_first_rsp_read - accu_first_rsp;
    struct dip_key rsp_key = *key;
    rsp_key.observer = DIP_LOCAL_TAG;
    rsp_key.cut = (observer == RETIRE_CPU ? 20 : key->cut) - 5;
    dip_stage_rsp(&rsp_key, source);
    retire_stage_taps(imem + tap, observer, PGO_SP_OWNER_DEST, 8);
    imem[15] = 0x3c120001u;            /* lui r18,1 for SET_SIG3. */
    imem[tap - 3] = 0x40922000u;       /* mtc0 r18,SP_STATUS. */
    imem[tap + 3] = 0x00004825u;       /* or r9,zero,zero for the drain store. */
    imem[tap + 4] = 0x40872000u;       /* mtc0 r7,SP_STATUS (SET_SIG2). */
    fence();
}

static RETIRE_CODE void rt_sample(struct dip_key key, unsigned kind, unsigned clients,
                                  unsigned direction, unsigned detail)
{
#define DSV_RETIRE
#include "rdram_dpc_first_visit.inc"
#undef DSV_RETIRE
}

static RETIRE_CODE unsigned rt_check(const struct retire_row *r)
{
    if ((r->sp_status & (SP_STATUS_SIG3 | SP_STATUS_SIG2)) != (SP_STATUS_SIG3 | SP_STATUS_SIG2))
        return BAD_SP;
    if (r->observer == RETIRE_CPU) {
        const unsigned sig = r->cpu_value & (SP_STATUS_SIG3 | SP_STATUS_SIG2);
        if ((sig & SP_STATUS_SIG2) && !(sig & SP_STATUS_SIG3))
            return BAD_SP;
        return 0;
    }
    if (r->cpu_value != (DIP_REWRITE | r->placement))
        return BAD_DATA;
    if (r->observer == RETIRE_DRAM) {
        const unsigned value = r->sample.word;
        return (value == 0 || dip_address(value, r->source)) &&
                  (r->slot != RETIRE_SETTLED || value == r->source + 8) ? 0 : BAD_SP;
    }
    const bool settled = r->slot == RETIRE_SETTLED;
    if (retire_reads_busy(r->observer) && !retire_busy_ok(r, settled))
        return BAD_SP;
    return retire_data_ok(r, OLD, settled) ? 0 : BAD_DATA;
}

static RETIRE_CODE void rt_visit(struct dip_key key, bool live, unsigned observer)
{
    ds.completed = 0;
    memset(&ds.rows[0], 0, sizeof ds.rows[0]);
    rt_sample(key, DS_LITERAL, live ? DS_BOTH : DS_SP_ONLY, 0, observer);
    const struct cross_row *const w = &ds.rows[0].cross;
    const uint32_t source = (key.swap ? RHG_NEAR : ARENA) + SP_OFFSET;
    struct retire_row *const r = &rt_packet.rows[rt_packet.complete++];
    *r = (struct retire_row){
        .sequence = rt_packet.complete, .flags = ds.flags, .visit = key.visit, .placement = key.swap,
        .peer = live, .observer = observer, .slot = key.cut, .source = source,
        .expected = RHG_TAG_HIGH | key.swap, .epoch = w->epoch, .beam_line = w->beam_at,
        .beam = {w->beam.lo, w->beam.hi}, .release = {w->release.lo, w->release.hi},
        .start = {w->start.lo, w->start.hi}, .end_offer = {w->end.lo, w->end.hi},
        .cpu_tap = {w->tap.lo, w->tap.hi}, .ri_before = w->ri_before, .ri_after = w->ri_after,
        .cpu_value = w->tap_value, .sample = {
            dmem[PGO_SP_PEER / 4], w->local_value, dmem[PGO_SP_PEER_END / 4],
        },
        .sp_status = w->sp_status, .terminal_addr = w->sp_dram, .terminal_len = w->sp_len,
        .tag_hi = w->tag_hi, .tag_lo = w->tag_lo, .dp_current = w->dp_current, .dp_status = w->dp_status,
        .mi = w->mi, .ack = w->ack,
    };
    if (!r->flags)
        r->flags |= rt_check(r);
    rt_packet.flags |= r->flags;
}

static RETIRE_CODE void rt_matrix(unsigned visit, unsigned swap)
{
    for (unsigned c = 0; c < 2 && !ds.flags; ++c) {
        const bool live = ordered(c, 2, visit);
        struct dip_key key = {
            .visit = visit, .swap = swap, .probe = swap, .delay = DS_DELAY,
            .gate = DH_CENTER, .observer = DIP_CPU_STATUS,
        };
        const unsigned count = RETIRE_WORD_KINDS * RETIRE_SLOTS + sizeof rt_cpu_cuts;
        for (unsigned i = 0; i < count && !ds.flags; ++i) {
            const unsigned cell = ordered(i, count, visit);
            const unsigned observer = cell / RETIRE_SLOTS;
            key.cut = observer == RETIRE_CPU ? rt_cpu_cuts[cell - RETIRE_WORD_KINDS * RETIRE_SLOTS] :
                                               retire_slot(cell % RETIRE_SLOTS);
            rt_visit(key, live, observer);
        }
    }
}

RETIRE_CODE void accu_rdram_sp_retirement(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    prepare_video();
    const size_t bytes = sizeof rt_packet + RT_ROWS * sizeof(struct retire_row);
    memset(&rt_packet, 0, bytes);
    rt_packet.magic = RT_MAGIC;
    rt_packet.version = 1;
    rt_packet.count = RT_ROWS;
    rt_packet.stride = sizeof(struct retire_row);
    rt_packet.offer_pc = 4 * (accu_first_rsp_offer - accu_first_rsp);
    rt_packet.sample_pc = 4 * (accu_first_rsp_read - accu_first_rsp);
    rt_packet.destination = PGO_SP_OWNER_DEST;
    rt_packet.line = LINE;
    ds.control = vi[0];
    ds.flags = 0;
    if (!cross_install() || REG(0xa4500004u) || REG(0xa450000cu) & 0xc0000000u ||
        ((REG(0xa4600010u) | REG(0xa4800018u)) & 3) || *mi & (MI_SP | MI_DP)) {
        rt_packet.flags = BAD_SETUP;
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
            rt_packet.flags |= BAD_BEAM;
        else
            for (unsigned v = 0; v < VISITS && !ds.flags; ++v)
                for (unsigned s = 0; s < 2 && !ds.flags; ++s)
                    rt_matrix(v, ordered(s, 2, v));
    }
    sp[4] = SP_WSTATUS_CLEAR_SIG3;
    fence();
    if (rt_packet.complete != rt_packet.count)
        rt_packet.flags |= BAD_SETUP;
    const unsigned flags = rt_packet.flags;
    void *const packet = ACCU_SCRATCH(probe_packet);
    memmove(packet, &rt_packet, bytes);
    data_cache_hit_writeback(packet, bytes);
    accu_probe_capture(ACCU_RDP_MAPPED_SP_PHASE, packet, bytes);
    accu_exact(result, flags, 0);
}
