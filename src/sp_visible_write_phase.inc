#define SVW_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.143.sp_visible_write_phase")))
#define SVW_DATA __attribute__((section(".rodata.accu64.after_scopes.final.143.sp_visible_write_phase")))

enum { SVW_MAGIC = 0x53565731 }; /* SVW1 */
enum { SVW_FULL = 0, SVW_POLLS, SVW_CPU_FIRST, SVW_PREFIX8, SVW_PREFIX16, SVW_VARIANTS };

static const unsigned svw_horizontal[] SVW_DATA = {0, H_OPEN, H_OPEN + 0x00100010};
enum {
    SVW_PER_BEAM = (2 * SVW_VARIANTS + 1) * SDC_CPU_MODES,
    SVW_ARMS = sizeof svw_horizontal / sizeof *svw_horizontal * SVW_PER_BEAM,
};

struct svw_row {
    struct sdc_row run;
    uint32_t beam_mode, variant, planned_groups, polls[SCA_GROUPS];
};

_Static_assert(sizeof(struct svw_row) == 584 &&
    sizeof(struct sdc_packet) + VISITS * SVW_ARMS * sizeof(struct svw_row) + 64 <= ACCU_probe_packet_BYTES,
    "SVW1 packet layout");
_Static_assert(SCA_RSP_READ_LOCAL + SCA_READ_BYTES + 4 < SDC_POLL_TRACE &&
    SDC_POLL_TRACE + (SCA_GROUPS + 1) * 4 <= 4096, "SVW1 polls have a disjoint guarded DMEM range");

static SVW_CODE void svw_capture(struct svw_row *row)
{
    struct sdc_row *const r = &row->run;
    if (row->variant == SVW_POLLS) {
        const volatile uint32_t *const trace = sca_dmem + SDC_POLL_TRACE / 4;
        r->bad_payload += (trace[-1] != SCA_GUARD) + (trace[SCA_GROUPS] != SCA_GUARD);
        for (unsigned i = 0; i < SCA_GROUPS; ++i) {
            row->polls[i] = trace[i];
            r->bad_payload += !row->polls[i] || row->polls[i] > SCA_LIMIT;
        }
        if (r->bad_payload)
            r->errors |= SCA_BAD_PAYLOAD;
    }
    if (row->variant == SVW_CPU_FIRST) {
        const struct sca_clock *const c = &r->clock;
        if (c->reserved[0] - c->release_hi >= 128 || c->reserved[1] - c->reserved[0] >= 1024 ||
            c->sp_first_hi - c->reserved[1] >= SCA_LIMIT)
            r->errors |= BAD_PHASE;
    }
}

static SVW_CODE void raster_sp_visible_write_phase(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    struct sdc_packet *const p = (void *)ACCU_SCRATCH(probe_packet);
    sdc_packet_init(p, SVW_MAGIC, VISITS * SVW_ARMS, sizeof(struct svw_row));
    sdc_prepare_surfaces(p);

    bool cpu_trace = false;
    rfp_install(RFP_SUSTAINED, cpu_trace, RFH_DIRECT);
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned ordinal = 0; ordinal < SVW_ARMS; ++ordinal) {
            const unsigned arm = visit ? SVW_ARMS - 1 - ordinal : ordinal;
            const unsigned cell = arm % SVW_PER_BEAM / SDC_CPU_MODES;
            const unsigned shape = cell / SVW_VARIANTS;
            const unsigned profile = SDC_WRITE_SHORT + shape;
            const unsigned variant = cell % SVW_VARIANTS;
            const unsigned groups = variant == SVW_PREFIX8 ? 8 : variant == SVW_PREFIX16 ? 16 : SCA_GROUPS;
            const bool cpu_first = variant == SVW_CPU_FIRST;
            if (cpu_trace != cpu_first) {
                cpu_trace = cpu_first;
                rfp_install(RFP_SUSTAINED, cpu_trace, RFH_DIRECT);
            }
            const unsigned observer = cpu_first ? p->code + 0x80000000u + 4 * rfp_code_slot(accu_sca_cpu_padding) : SCA_CURSOR;
            struct svw_row *const row = (void *)(p->rows + p->stride * p->completed++);
            *row = (struct svw_row){
                .run = {
                    .visit = visit, .profile = profile, .mode = arm % SDC_CPU_MODES,
                    .bytes = sdc_sizes[profile] * groups, .descriptors = groups * (1 + sdc_split(profile)),
                },
                .beam_mode = arm / SVW_PER_BEAM, .variant = variant, .planned_groups = groups,
            };
            sdc_trial(&row->run, svw_horizontal[row->beam_mode], NULL, groups, observer, variant == SVW_POLLS);
            if (!(row->run.errors & (BAD_SETUP | SCA_BAD_SP)))
                svw_capture(row);
            p->errors |= row->run.errors;
            if (row->run.errors & (BAD_SETUP | SCA_BAD_SP | BAD_DMA | BAD_IRQ))
                goto done;
        }

done:
    sdc_check_surfaces(p);
    accu_probe_capture(ACCU_RDP_SECOND_YIELD_PUBLICATION, p,
                       offsetof(struct sdc_packet, rows) + p->completed * p->stride);
    accu_exact(result, p->errors, 0);
    if (!p->errors)
        accu_exact(result, p->completed, p->count);
}

#undef SVW_CODE
#undef SVW_DATA
