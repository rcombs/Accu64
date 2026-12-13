#define EL_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.14.rdram_sp_eligibility")))
#define EL_DATA __attribute__((section(".rodata.accu64.after_scopes.final.14.rdram_sp_eligibility")))

enum {
    EL_MAGIC = 0x44535635, /* DSV5 */
    EL_DRAM = 8, EL_DMEM = 16, EL_SIGNAL = 32, EL_SHALLOW = 64, EL_LOCAL_EARLY = 128,
    EL_SIGNAL_OPCODE = 0x40822000u, /* mtc0 r2,SP_STATUS. */
    EL_EARLY = 176, EL_LATE = 252, EL_SHALLOW_EARLY = 76, EL_FIRST_LOCAL_SLOT = 13,
};
static const uint8_t el_dma_cuts[] EL_DATA = {
    EL_EARLY, 192, 194, 196, 198, 200, 202, 204, 206, 208, 210, 212, 214, 216, 220, EL_LATE,
};
static const uint8_t el_short_cuts[] EL_DATA = {
    EL_SHALLOW_EARLY, 86, 90, 92, 94, 96, 98, 100, 102, 104, 106, 108, 116, EL_LATE,
};
static const uint8_t el_local_cuts[][6] EL_DATA = {
    {196, 204, 208, 212, 216, 224}, {208, 212, 216, 220, 224, 228},
};
enum {
    EL_REGISTER_READS = 3, EL_LOCAL_CUTS = sizeof *el_local_cuts,
    EL_ROWS = VISITS * 2 * 2 * ((2 * EL_REGISTER_READS + 1) * sizeof el_dma_cuts +
                                sizeof el_short_cuts + 2 * sizeof el_local_cuts),
};
_Static_assert((unsigned)EL_ROWS <= (unsigned)DR_ROWS, "Eligibility rows fit the DSV workspace");

/* DSA1 reuses the DSV5 detail byte. Its visits all have delay 36,
   so bit 6 can select the dependent CPU instruction. Bit 7 keeps its
   original meaning on local data visits and marks the dry form on
   the new dependent CPU and RSP DRAM_ADDR visits. */
enum { EC_DEPENDENT = EL_SHALLOW, EC_DRY = EL_LOCAL_EARLY, EC_CONSUME = 0x5149 };

static EL_CODE bool el_stage_terminal(unsigned detail)
{
    const unsigned offer = accu_first_rsp_offer - accu_first_rsp;
    const bool signal = detail & EL_SIGNAL;
    const uint32_t terminal = signal ? EL_SIGNAL_OPCODE : *accu_first_rsp_offer;
    if (signal) {
        /* The prelude still loads r2 from the same word. Only its value and
           the terminal COP0 destination change. */
        imem[offer] = terminal;
        dmem[PGO_SP_LEN / 4] = SP_WSTATUS_SET_SIG3;
    }
    fence();
    for (unsigned i = 0; i < offer; ++i) {
        uint32_t expected = accu_first_rsp[i];
        switch (i) {
        case 11: expected = inc_rsp_load(17, INC_DELAY); break;
        case 12: expected = 0x2631ffffu; break; /* addiu r17,r17,-1 */
        case 13: expected = 0x1620fffeu; break; /* bnez r17,12 */
        case 14: expected = 0; break;
        case 15:
            if (detail & DH_SP_CLOCK)
                expected = 0x3c120001u; /* DSV4's slot-25 marker seed. */
            break;
        }
        if (i == offer - 4)
            expected = 0;
        if (imem[i] != expected)
            return false;
    }
    return imem[offer] == terminal &&
           dmem[PGO_SP_LEN / 4] == (signal ? SP_WSTATUS_SET_SIG3 : 7) &&
           dmem[INC_DELAY / 4] == (detail & EL_SHALLOW ? 1 : DS_DELAY);
}

static EL_CODE void el_sample(struct dip_key key, unsigned kind, unsigned clients, unsigned direction,
                              unsigned detail)
{
#define DSV_HANDOFF
#define DSV_ELIGIBILITY
#include "rdram_dpc_first_visit.inc"
#undef DSV_ELIGIBILITY
#undef DSV_HANDOFF
}

static EL_CODE unsigned el_guard(const struct cross_row *r, unsigned detail, uint32_t source)
{
    const unsigned cut = r->key.cut;
    const bool early = cut == EL_EARLY || cut == EL_SHALLOW_EARLY;
    const bool late = cut == EL_LATE;
    const uint32_t value = r->tap_value;

    if (detail & EL_DRAM) {
        if ((value && !dip_address(value, source)) || (early && value == source + 8) ||
            (late && value != source + 8))
            return BAD_SP;
    } else if (detail & EL_DMEM) {
        const uint32_t tag = RHG_TAG_HIGH | r->key.swap;
        if ((value != OLD && value != tag) || (early && value != OLD) || (late && value != tag))
            return BAD_DATA;
    } else if (detail & EL_SIGNAL) {
        if (!(r->sp_status & SP_STATUS_SIG3) || (value & 0xc) ||
            (early && (value & SP_STATUS_SIG3)) ||
            (late && !(value & SP_STATUS_SIG3)))
            return BAD_SP;
    } else if (!(detail & DH_SP_CLOCK)) {
        if ((early && (value & (SP_STATUS_SIG0 | SP_STATUS_SIG1 | 4))) ||
            (late && ((value & (SP_STATUS_SIG1 | 4)) != SP_STATUS_SIG1)))
            return BAD_SP;
    }
    return 0;
}

static EL_CODE void el_collect(const struct cross_row *r, unsigned clients, unsigned direction, unsigned detail, unsigned phase)
{
    dr.rows[dr.completed++] = (struct dr_row){
        .key = r->key, .kind = DS_LITERAL, .clients = clients, .direction = direction, .reserved = detail,
        .flags = r->flags | phase, .epoch = r->epoch, .release = r->release, .start = r->start,
        .end = r->end, .tap = r->tap, .dpc_done = r->dpc_done, .sp_done = r->sp_done,
        .demand = r->demand, .beam = r->beam, .ri_before = r->ri_before, .ri_after = r->ri_after,
        .tap_value = r->tap_value, .local_value = r->local_value, .sp_status = r->sp_status,
        .sp_dram = r->sp_dram, .sp_len = r->sp_len, .tag_hi = r->tag_hi,
        .dp_current = r->dp_current, .dp_status = r->dp_status, .mi = r->mi, .ack = r->ack,
        .witness = r->tag_lo, .backing = r->dp_end,
    };
    dr.flags |= ds.flags | phase;
}

static inline __attribute__((always_inline)) uint32_t
el_record(struct dip_key key, unsigned clients, unsigned direction, unsigned detail, bool cursor_aperture)
{
    const struct cross_row *const r = &ds.rows[0].cross;
    const uint32_t pages[] = {ARENA, RHG_NEAR};
    const uint32_t source = pages[detail & DH_SHARED ? !key.swap : key.swap] + SP_OFFSET;
    unsigned phase = 0;
    if (!ds.flags && !direction) {
        if (cursor_aperture && (detail & EC_DEPENDENT) && (detail & EC_DRY))
            phase = r->tap_value == 0xa4040004u ? 0 : BAD_SP;
        else
            phase = el_guard(r, detail, source);
    }
    el_collect(r, clients, direction, detail, phase);
    return r->tap_value;
}

static EL_CODE uint32_t el_visit(struct dip_key key, unsigned clients, unsigned detail)
{
    ds.completed = 0;
    memset(&ds.rows[0], 0, sizeof ds.rows[0]);
    el_sample(key, DS_LITERAL, clients, 0, detail);
    return el_record(key, clients, 0, detail, false);
}

static EL_CODE void el_matrix(unsigned visit, unsigned swap)
{
    for (unsigned p = 0; p < 2 && !ds.flags; ++p) {
        const unsigned placement = ordered(p, 2, visit);
        struct dip_key key = {
            .visit = visit, .swap = swap, .probe = swap, .delay = DS_DELAY,
            .gate = DH_CENTER, .observer = DIP_CPU_STATUS,
        };
        for (unsigned c = 0; c < 2 && !ds.flags; ++c) {
            const unsigned clients = ordered(c, 2, visit) ? DS_SP_ONLY : DS_BOTH;
            for (unsigned o = 0; o < EL_REGISTER_READS && !ds.flags; ++o) {
                const unsigned observer = ordered(o, EL_REGISTER_READS, visit);
                const unsigned detail = observer == 1 ? EL_DRAM : observer == 2 ? EL_DMEM : 0;
                bool saw_busy = false;
                for (unsigned i = 0; i < sizeof el_dma_cuts && !ds.flags; ++i) {
                    key.cut = el_dma_cuts[ordered(i, sizeof el_dma_cuts, visit)];
                    const uint32_t sample = el_visit(key, clients, placement | detail);
                    saw_busy |= !!(sample & 4);
                }
                if (!observer && !saw_busy)
                    dr.flags |= BAD_SP;
            }
            /* Each local LW gets separate visits. The CPU STATUS read
               supplies the publication marker bracket for that visit. */
            for (unsigned s = 0; s < 2 && !ds.flags; ++s) {
                const unsigned slot = ordered(s, 2, visit);
                const unsigned detail = placement | DH_SP_CLOCK | (slot ? 0 : EL_LOCAL_EARLY);
                for (unsigned i = 0; i < EL_LOCAL_CUTS && !ds.flags; ++i) {
                    key.cut = el_local_cuts[slot][ordered(i, EL_LOCAL_CUTS, visit)];
                    el_visit(key, clients, detail);
                }
            }
        }
        for (unsigned s = 0; s < 2 && !ds.flags; ++s) {
            const bool shallow = ordered(s, 2, visit);
            key.delay = shallow ? 1 : DS_DELAY;
            const uint8_t *const cuts = shallow ? el_short_cuts : el_dma_cuts;
            const unsigned count = shallow ? sizeof el_short_cuts : sizeof el_dma_cuts;
            for (unsigned i = 0; i < count && !ds.flags; ++i) {
                key.cut = cuts[ordered(i, count, visit)];
                el_visit(key, DS_NEITHER, placement | EL_SIGNAL | (shallow ? EL_SHALLOW : 0));
            }
        }
    }
}

#include "rdram_sp_cursor_aperture.inc"
#include "rdram_sp_pre_signal.inc"

static EL_CODE void el_scope(struct accu_result *result, bool cursor_aperture, bool pre_signal)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    prepare_video();
    const unsigned count = cursor_aperture ? EC_ROWS : pre_signal ? PS_ROWS : EL_ROWS;
    const size_t bytes = offsetof(struct dr_report, rows) + count * sizeof(struct dr_row);
    memset(&dr, 0, bytes);
    dr.magic = cursor_aperture ? EC_MAGIC : pre_signal ? PS_MAGIC : EL_MAGIC;
    dr.version = 1;
    dr.count = count;
    dr.stride = sizeof(struct dr_row);
    dr.owner = INC_OLD_LIST;
    dr.line = LINE;
    dr.h = vi[9];
    dr.v = vi[10];
    dr.control = ds.control = vi[0];
    dr.code = (uintptr_t)ACCU_SCRATCH(grant_inc_code);
    dr.rsp_offer = 4 * (accu_first_rsp_offer - accu_first_rsp);
    dr.rsp_tap = 4 * (accu_first_rsp_read - accu_first_rsp);
    const uintptr_t extra = dr.code + 4 * (accu_row_inc_end - accu_row_cpu);
    dr.cpu_tap = extra + 4 * (accu_cross_access - accu_cross_extra);
    dr.cpu_start = extra + 4 * (accu_cross_start - accu_cross_extra);
    dr.cpu_end = extra + 4 * (accu_cross_end - accu_cross_extra);
    dr.cpu_demand = dr.code + 4 * (accu_row_cpu_load - accu_row_cpu);
    ds.flags = 0;
    if (!cross_install() || REG(0xa4500004u) || REG(0xa450000cu) & 0xc0000000u ||
        ((REG(0xa4600010u) | REG(0xa4800018u)) & 3) || *mi & (MI_SP | MI_DP)) {
        dr.flags = BAD_SETUP;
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
            dr.flags |= BAD_BEAM;
        else
            for (unsigned v = 0; v < VISITS && !ds.flags; ++v)
                for (unsigned s = 0; s < 2 && !ds.flags; ++s) {
                    const unsigned swap = ordered(s, 2, v);
                    if (cursor_aperture)
                        ec_matrix(v, swap);
                    else if (pre_signal)
                        ps_matrix(v, swap);
                    else
                        el_matrix(v, swap);
                }
    }
    sp[4] = SP_WSTATUS_CLEAR_SIG3;
    fence();
    if (dr.completed != dr.count)
        dr.flags |= BAD_SETUP;
    const uint32_t flags = dr.flags;
    void *const packet = ACCU_SCRATCH(probe_packet);
    memmove(packet, &dr, bytes);
    data_cache_hit_writeback(packet, bytes);
    accu_probe_capture(ACCU_RDP_MAPPED_SP_PHASE, packet, bytes);
    accu_exact(result, flags, 0);
}

EL_CODE void accu_rdram_sp_eligibility(struct accu_result *result, unsigned cursor_aperture)
{
    el_scope(result, cursor_aperture, false);
}

PS_CODE void accu_rdram_sp_pre_signal(struct accu_result *result)
{
    el_scope(result, false, true);
}
