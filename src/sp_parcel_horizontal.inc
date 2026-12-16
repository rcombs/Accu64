enum {
    PCR2_MAGIC = 0x50435232,
};
enum {
    PCR2_CLOSED, PCR2_NORMAL, PCR2_RIGHT, PCR2_LATER, PCR2_REPEAT, PCR2_GROUPS,
};
static const uint16_t pcr2_slots[] PCR_DATA = {104, 120, 136, 144, 160, 176, 192};
static const uint16_t pcr2_offer_slots[] PCR_DATA = {56, 64, 72, 80, 88};
enum {
    PCR2_LOADS = sizeof pcr2_slots / sizeof *pcr2_slots,
    PCR2_WITNESSES = sizeof pcr2_offer_slots / sizeof *pcr2_offer_slots,
    PCR2_ARMS = 4, PCR2_CASES = PCR2_LOADS * PCR2_ARMS + 2 * PCR2_WITNESSES,
    PCR2_ROWS = VISITS * PCR2_GROUPS * PCR2_CASES,
};

_Static_assert((unsigned)PCR2_ROWS <= PCR_ROWS, "PCR2 fits the PCR1 packet arena");

static PCR_CODE(gate_age) void pcr_set_gate(unsigned age)
{
    void *const word = (void *)(uintptr_t)pcr_cpu_pc(accu_pcr_gate);
    *(volatile uint32_t *)UncachedAddr(word) = (*accu_pcr_gate & 0xffff0000u) | age;
    fence();
    inst_cache_hit_invalidate((void *)((uintptr_t)word & ~31u), 32);
}

static PCR_CODE(horizontal_run) void raster_sp_parcel_horizontal(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    struct pcr_packet *const p = (void *)ACCU_SCRATCH(probe_packet);
    *p = (struct pcr_packet){
        .magic = PCR2_MAGIC, .version = 1, .expected = PCR2_ROWS, .stride = sizeof(struct pcr_row),
        .closed_slots = PCR2_LOADS, .visible_slots = PCR2_WITNESSES, .arms = PCR2_ARMS,
        .code = (uintptr_t)ACCU_SCRATCH(cache_pressure_code), .release = pcr_cpu_pc(accu_pcr_release),
        .demand = pcr_cpu_pc(accu_pcr_load), .live = (uintptr_t)&pcr_live,
        .target = SCA_CPU_FIRST, .alias = SCA_CPU_ALIAS, .source = SCA_SOURCE, .length = PCR_LENGTH,
        .local = PCR_LOCAL, .primer = PCR_PRIME, .sp_start = PCR_RSP_START,
        .sp_offer = pcr_sp_pc(accu_pcr_rsp_offer), .sp_break = pcr_sp_pc(accu_pcr_rsp_break),
        .scan = PRESS_SCAN, .dpc = PRESS_COMMAND, .line = PCR_LINE, .release_age = PCR_RELEASE_AGE,
    };
    if (!pcr_prepare(p))
        goto done;
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned i = 0; i < PCR2_GROUPS; ++i) {
            const unsigned group = visit ? PCR2_GROUPS - 1 - i : i;
            const uint32_t h_start = hvr_h_start(group == PCR2_CLOSED ? HVR_CLOSED :
                                                 group == PCR2_RIGHT ? HVR_RIGHT_16 : HVR_OPEN);
            const unsigned age = PCR_RELEASE_AGE + (group == PCR2_LATER ? 32 : 0);
            pcr_set_gate(age);
            if (!pcr_parked() || *sca_mi_mask != SCA_MI_SP || !texture_scanout_video(PRESS_SCAN, h_start)) {
                p->flags |= BAD_SETUP;
                goto done;
            }
            for (unsigned j = 0; j < PCR2_CASES; ++j) {
                const unsigned cell = visit ? PCR2_CASES - 1 - j : j;
                struct pcr_row *const row = &p->rows[p->count++];
                *row = (struct pcr_row){.sequence = p->count, .visit = visit, .video = group};
                if (cell < PCR2_LOADS * PCR2_ARMS) {
                    row->phase = cell / PCR2_ARMS;
                    row->slots = pcr2_slots[row->phase];
                    row->arm = cell % PCR2_ARMS;
                } else {
                    const unsigned tap = cell - PCR2_LOADS * PCR2_ARMS;
                    row->phase = PCR2_LOADS + tap / 2;
                    row->slots = pcr2_offer_slots[tap / 2];
                    row->arm = tap & 1 ? PCR_BUSY : PCR_OFFER_MARK;
                }
                *sp_status = SP_WSTATUS_CLEAR_SIG0;
                fence();
                pcr_visit(row, h_start, age);
                p->flags |= row->flags;
                if (row->flags & (BAD_SETUP | SCA_BAD_SP))
                    goto done;
            }
        }
    if (hash(sca_ram(PRESS_SCAN) - 8, PRESS_PIXELS / 2 + 16) != p->scan_hash)
        p->flags |= BAD_RENDER;
done:
    accu_probe_capture(ACCU_RDP_SECOND_YIELD_PUBLICATION, p,
                       offsetof(struct pcr_packet, rows) + p->count * p->stride);
    accu_exact(result, p->flags, 0);
    if (!p->flags)
        accu_exact(result, p->count, p->expected);
}
