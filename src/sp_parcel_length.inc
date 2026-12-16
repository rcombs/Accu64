enum {
    PCR3_MAGIC = 0x50435233,
    PCR3_PHASES = 17, PCR3_CLOSED_PHASES = 5, PCR3_PHASE_STEP = 4, PCR3_FIRST_AGE = PCR_RELEASE_AGE - 16,
    PCR3_SLOTS = 160,
};
static const struct {
    uint16_t length, arm;
} pcr3_arms[] PCR_DATA = {
    {128, PCR_LIVE_WARM}, {256, PCR_LIVE_WARM}, {320, PCR_LIVE_WARM},
    {320, PCR_DRY_MISS}, {320, PCR_LIVE_MISS},
};
enum {
    PCR3_ARMS = sizeof pcr3_arms / sizeof *pcr3_arms,
    PCR3_ROWS = VISITS * (PCR3_PHASES + PCR3_CLOSED_PHASES) * PCR3_ARMS,
};
struct pcr3_row {
    struct pcr_row load;
    uint32_t length;
    struct pcr_edge edges[PCR_NEAR_EDGES];
};

_Static_assert(offsetof(struct pcr3_row, length) == sizeof(struct pcr_row) &&
               sizeof(struct pcr3_row) == 336 &&
               sizeof(struct pcr_packet) + PCR3_ROWS * sizeof(struct pcr3_row) + 64 <= ACCU_probe_packet_BYTES,
               "PCR3 extended rows fit the packet arena");

static PCR_CODE(trace_edges) bool pcr3_trace_edges(struct pcr_edge *edges)
{
    const uint32_t start = TICKS_READ();
    uint32_t prev = UINT32_MAX, prev_lo = start;
    unsigned target = PCR_LINE - 2 * PCR_NEAR_EDGES;
    while (target < PCR_LINE) {
        uint32_t lo, beam, hi;
        /* Independent early witness. Nothing is sampled here after line 190. */
        asm volatile("mfc0 %0,$9\n\tlw %1,0(%3)\n\tmfc0 %2,$9"
                     : "=&r"(lo), "=&r"(beam), "=&r"(hi) : "r"(vi + 4) : "memory");
        if ((prev & 0x3fe) == target - 2 && (beam & 0x3fe) == target) {
            *edges++ = (struct pcr_edge){prev, beam, prev_lo, hi};
            target += 2;
        }
        if (hi - start >= PCR_FIELD_LIMIT)
            return false;
        prev = beam;
        prev_lo = lo;
    }
    return true;
}

static PCR_CODE(length_run) void raster_sp_parcel_length(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    struct pcr_packet *const p = (void *)ACCU_SCRATCH(probe_packet);
    struct pcr3_row *const rows = (void *)p->rows;
    *p = (struct pcr_packet){
        .magic = PCR3_MAGIC, .version = 1, .expected = PCR3_ROWS, .stride = sizeof(*rows),
        .closed_slots = PCR3_CLOSED_PHASES, .visible_slots = PCR3_PHASES, .arms = PCR3_ARMS,
        .code = (uintptr_t)ACCU_SCRATCH(cache_pressure_code), .release = pcr_cpu_pc(accu_pcr_release),
        .demand = pcr_cpu_pc(accu_pcr_load), .live = (uintptr_t)&pcr_live,
        .target = SCA_CPU_FIRST, .alias = SCA_CPU_ALIAS, .source = SCA_SOURCE, .length = PCR_LENGTH,
        .local = PCR_LOCAL, .primer = PCR_PRIME, .sp_start = PCR_RSP_START,
        .sp_offer = pcr_sp_pc(accu_pcr_rsp_offer), .sp_break = pcr_sp_pc(accu_pcr_rsp_break),
        .scan = PRESS_SCAN, .dpc = PRESS_COMMAND, .line = PCR_LINE, .release_age = PCR_RELEASE_AGE,
    };
    if (!pcr_prepare(p))
        goto done;
    unsigned previous_display = 2;
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned group = 0; group < 2; ++group) {
            const unsigned display = visit ? group : 1 - group;
            const uint32_t h_start = display ? H_OPEN : 0;
            if (!pcr_parked() || *sca_mi_mask != SCA_MI_SP ||
                (display != previous_display && !texture_scanout_video(PRESS_SCAN, h_start))) {
                p->flags |= BAD_SETUP;
                goto done;
            }
            previous_display = display;
            const unsigned phases = display ? PCR3_PHASES : PCR3_CLOSED_PHASES;
            for (unsigned i = 0; i < phases; ++i) {
                const unsigned phase = (visit ? phases - 1 - i : i) * (display ? 1 : 4);
                const unsigned age = PCR3_FIRST_AGE + phase * PCR3_PHASE_STEP;
                pcr_set_gate(age);
                for (unsigned j = 0; j < PCR3_ARMS; ++j) {
                    const unsigned arm = visit ? PCR3_ARMS - 1 - j : j;
                    struct pcr3_row *const row = &rows[p->count++];
                    *row = (struct pcr3_row){
                        .load = {.sequence = p->count, .visit = visit, .video = display,
                                 .phase = phase, .slots = PCR3_SLOTS, .arm = pcr3_arms[arm].arm},
                        .length = pcr3_arms[arm].length,
                    };
                    pcr_visit_length(&row->load, h_start, age, row->length, row->edges);
                    p->flags |= row->load.flags;
                    if (row->load.flags & (BAD_SETUP | SCA_BAD_SP))
                        goto done;
                }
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
