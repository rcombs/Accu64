#include "sp_parcel_refill_common.inc"

static const uint16_t pcr_slots[] PCR_DATA = {
    0, 12, 24, 36, 48, 56, 64, 72, 80, 88, 96, 104, 112, 120,
    128, 136, 144, 152, 160, 168, 176, 184, 192, 208, 224, 256, 288,
};
static const uint16_t pcr_visible_slots[] PCR_DATA = {
    24, 56, 72, 88, 104, 120, 136, 160, 192, 256,
};
enum {
    PCR_CLOSED_SLOTS = sizeof pcr_slots / sizeof *pcr_slots,
    PCR_VISIBLE_SLOTS = sizeof pcr_visible_slots / sizeof *pcr_visible_slots,
    PCR_ROWS = VISITS * (PCR_CLOSED_SLOTS + PCR_VISIBLE_SLOTS) * PCR_ARMS,
};

enum { PCR_MAGIC = 0x50435231 };
_Static_assert(sizeof(struct pcr_packet) + PCR_ROWS * sizeof(struct pcr_row) + 64
                   <= ACCU_probe_packet_BYTES, "PCR1 rows fit the packet arena");

static PCR_CODE(default_visit) void pcr_visit(struct pcr_row *row, uint32_t h_start, unsigned age)
{
    pcr_visit_length(row, h_start, age, PCR_LENGTH, NULL);
}

static PCR_CODE(run) void raster_sp_parcel_refill(struct accu_result *result)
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
        .magic = PCR_MAGIC, .version = 1, .expected = PCR_ROWS, .stride = sizeof(struct pcr_row),
        .closed_slots = PCR_CLOSED_SLOTS, .visible_slots = PCR_VISIBLE_SLOTS, .arms = PCR_ARMS,
        .code = (uintptr_t)ACCU_SCRATCH(cache_pressure_code), .release = pcr_cpu_pc(accu_pcr_release),
        .demand = pcr_cpu_pc(accu_pcr_load), .live = (uintptr_t)&pcr_live,
        .target = SCA_CPU_FIRST, .alias = SCA_CPU_ALIAS, .source = SCA_SOURCE, .length = PCR_LENGTH,
        .local = PCR_LOCAL, .primer = PCR_PRIME, .sp_start = PCR_RSP_START,
        .sp_offer = pcr_sp_pc(accu_pcr_rsp_offer), .sp_break = pcr_sp_pc(accu_pcr_rsp_break),
        .scan = PRESS_SCAN, .dpc = PRESS_COMMAND, .line = PCR_LINE, .release_age = PCR_RELEASE_AGE,
    };
    if (!pcr_prepare(p))
        goto done;
    const volatile uint32_t *const scan = sca_ram(PRESS_SCAN);
    for (unsigned display = 0; display < 2; ++display) {
        if (!pcr_parked() || *sca_mi_mask != SCA_MI_SP ||
            !texture_scanout_video(PRESS_SCAN, display ? H_OPEN : 0)) {
            p->flags |= BAD_SETUP;
            goto done;
        }
        const uint16_t *const slots = display ? pcr_visible_slots : pcr_slots;
        const unsigned count = (display ? PCR_VISIBLE_SLOTS : PCR_CLOSED_SLOTS) * PCR_ARMS;
        for (unsigned visit = 0; visit < VISITS; ++visit)
            for (unsigned i = 0; i < count; ++i) {
                const unsigned slot = visit ? count - 1 - i : i;
                struct pcr_row *const row = &p->rows[p->count++];
                *row = (struct pcr_row){
                    .sequence = p->count, .video = display, .visit = visit,
                    .phase = slot / PCR_ARMS, .slots = slots[slot / PCR_ARMS], .arm = slot % PCR_ARMS,
                };
                pcr_visit(row, display ? H_OPEN : 0, PCR_RELEASE_AGE);
                p->flags |= row->flags;
                if (row->flags & (BAD_SETUP | SCA_BAD_SP))
                    goto done;
            }
    }
    if (hash(scan - 8, PRESS_PIXELS / 2 + 16) != p->scan_hash)
        p->flags |= BAD_RENDER;

done:
    accu_probe_capture(ACCU_RDP_SECOND_YIELD_PUBLICATION, p,
                       offsetof(struct pcr_packet, rows) + p->count * p->stride);
    accu_exact(result, p->flags, 0);
    if (!p->flags)
        accu_exact(result, p->count, p->expected);
}

#include "sp_parcel_horizontal.inc"
#include "sp_parcel_length.inc"

#undef pcr_live
#undef PCR_DATA
#undef PCR_CODE
