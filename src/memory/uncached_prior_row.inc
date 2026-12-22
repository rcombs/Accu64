#define UPR_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.136.uncached_prior_row")))
#define UPR_DATA __attribute__((section(".rodata.accu64.after_scopes.final.136.uncached_prior_row")))

enum {
    UPR_MAGIC = 0x55505231, /* UPR1 */
    PIE_MAGIC = 0x50494531, /* PIE1 */
    UPR_SAME = SIE_NEAR + 0x80, UPR_OTHER = SIE_FAR + 0x80,
    UPR_PRIME_WORD = 0x3d82e614, UPR_ORI_WORD = SIE_WORD & 0xffff,
};

static const uint16_t upr_slots[] UPR_DATA = {16, 17, 44, 45};
static const uint16_t pie_dry_slots[] UPR_DATA = {16, 17, 21, 24, 40, 44, 45, 48, 52};
enum {
    PIE_FIRST = UPR_SLED_WORDS, PIE_LAST = 64, PIE_OPEN_SLACK = 128,
    PIE_OTHER_FIRST = 16, PIE_OTHER_LAST = 28,
    PIE_OTHER_RESUME = 36, PIE_OTHER_END = 54,
    PIE_SAME_LIVE = 2 * (PIE_LAST - PIE_FIRST + 1),
    PIE_OTHER_EARLY = 2 * (PIE_OTHER_LAST - PIE_OTHER_FIRST + 1),
    PIE_OTHER_LIVE = PIE_OTHER_EARLY + 2 * (PIE_OTHER_END - PIE_OTHER_RESUME + 1),
    PIE_PER_VISIT = PIE_SAME_LIVE + PIE_OTHER_LIVE + 4 * (sizeof pie_dry_slots / sizeof *pie_dry_slots),
    PIE_ROWS = VISITS * PIE_PER_VISIT,
    UPR_PER_VISIT = sizeof upr_slots / sizeof *upr_slots * 2 * 2 * 2,
    UPR_ROWS = VISITS * UPR_PER_VISIT,
};

struct upr_prime {
    uint32_t lo, hi, value;
};
struct upr_row {
    struct sie_row sample;
    struct upr_prime prime;
    uint32_t prime_address, sham;
};

extern const uint32_t accu_upr_sled[], accu_upr_sled_end[], accu_upr_prime_lw[], accu_upr_prior_lw[], accu_upr_ori[];
extern const uint32_t accu_sim_after_capture[], accu_sim_restore[], accu_sim_spare[];
extern const uint32_t accu_upr_publish[], accu_upr_publish_end[];

#define upr_prime_live (*(struct upr_prime *)(ACCU_SCRATCH(cache_pressure_live) + UPR_PRIME))
#define upr_report (*(struct sim_packet *)ACCU_SCRATCH(probe_packet))

_Static_assert(UPR_PRIME == SIM_PRIOR + sizeof(struct sie_prior) &&
    UPR_PRIME + sizeof(struct upr_prime) <= ACCU_cache_pressure_live_BYTES &&
    sizeof(struct upr_row) == 284 &&
    UPR_ROWS <= PIE_ROWS && PIE_LAST <= SIM_SLED_SLOTS &&
    sizeof(struct sim_packet) + PIE_ROWS * sizeof(struct upr_row) + 64 <= ACCU_probe_packet_BYTES,
    "UPR1 and PIE1 retained stamps and packet capacity");
_Static_assert((UPR_SAME ^ SIE_NEAR) < 0x800 && (UPR_OTHER ^ SIE_NEAR) < 0x100000 &&
    UPR_OTHER - UPR_SAME == 0x800 && UPR_SAME >= SIE_NEAR + 16 &&
    UPR_OTHER + 16 < SIM_I_ALIAS, "UPR1 isolated priming lines and equal page offsets");

static inline uint32_t upr_branch(unsigned from, unsigned to)
{
    return 0x10000000u | ((to - from - 1) & 0xffffu);
}

static UPR_CODE void upr_install(unsigned prime, bool sham)
{
    uint32_t image[SIM_CODE_BYTES / 4];
    memcpy(image, accu_sim_cpu, sizeof image);
    const unsigned sled = accu_sim_sled_end - accu_sim_cpu - UPR_SLED_WORDS;
    memcpy(image + sled, accu_upr_sled, UPR_SLED_WORDS * 4);
    const unsigned load = sled + (accu_upr_prime_lw - accu_upr_sled);
    image[load] = (image[load] & 0xffff0000u) | (prime & 0xffffu);
    if (sham)
        image[sled + (accu_upr_prior_lw - accu_upr_sled)] = *accu_upr_ori;

    const unsigned after = accu_sim_after_capture - accu_sim_cpu;
    const unsigned publish = accu_sim_spare - accu_sim_cpu;
    const unsigned tail = publish + UPR_PUBLISH_WORDS - 2;
    memcpy(image + publish, accu_upr_publish, UPR_PUBLISH_WORDS * 4);
    image[after] = upr_branch(after, publish);
    image[tail] = upr_branch(tail, accu_sim_restore - accu_sim_cpu);
    accu_install_code(ACCU_SCRATCH(cache_pressure_code), image, sizeof image);
}

static UPR_CODE void upr_seed(void)
{
    const unsigned addresses[] = {UPR_SAME, UPR_OTHER};
    for (unsigned i = 0; i < sizeof addresses / sizeof *addresses; ++i) {
        data_cache_hit_writeback_invalidate(pressure_ram(addresses[i]), 16);
        volatile uint32_t *const ram = sca_ram(addresses[i]);
        ram[0] = UPR_PRIME_WORD;
        for (unsigned j = 1; j < 4; ++j)
            ram[j] = SCA_GUARD ^ j;
    }
    fence();
}

static UPR_CODE struct upr_row pie_plan(unsigned visit, unsigned arm)
{
    struct upr_row row = {
        .sample.sample = {.visit = visit, .arm = arm, .transfer = SIM_READ, .mode = SIM_I_MISS},
        .prime_address = UPR_SAME, .sham = arm & 1,
    };
    if (arm < PIE_SAME_LIVE) {
        row.sample.sample.slots = PIE_FIRST + arm / 2;
    } else if (arm < PIE_SAME_LIVE + PIE_OTHER_LIVE) {
        const unsigned index = arm - PIE_SAME_LIVE;
        row.prime_address = UPR_OTHER;
        row.sample.sample.slots = index < PIE_OTHER_EARLY ? PIE_OTHER_FIRST + index / 2 :
            PIE_OTHER_RESUME + (index - PIE_OTHER_EARLY) / 2;
    } else {
        const unsigned index = arm - PIE_SAME_LIVE - PIE_OTHER_LIVE;
        row.sample.sample.slots = pie_dry_slots[index / 4];
        row.sample.sample.transfer = SIM_DRY;
        row.sham = index / 2 % 2;
        row.prime_address = index & 1 ? UPR_OTHER : UPR_SAME;
    }
    return row;
}

static UPR_CODE void upr_trial(struct upr_row *row, unsigned visit, unsigned arm, bool edges)
{
    *row = edges ? pie_plan(visit, arm) : (struct upr_row){
        .sample.sample = {
            .visit = visit, .arm = arm, .slots = upr_slots[arm / 8],
            .transfer = arm / 4 % 2, .mode = SIM_I_MISS,
        },
        .prime_address = arm & 1 ? UPR_OTHER : UPR_SAME, .sham = arm / 2 % 2,
    };
    struct sim_row *const r = &row->sample.sample;
    upr_install(row->prime_address, row->sham);
    /* The dense sweep preserves later openings with both reads still in the aperture. */
    sim_trial(r, SIE_NEAR, edges ? PIE_OPEN_SLACK : SIE_PRIOR_OPEN_SLACK);
    if ((r->flags & (BAD_SETUP | BAD_PHASE)) && (!edges || !r->clock.release_hi))
        return;
    const volatile struct sie_prior *const prior = (void *)(ACCU_SCRATCH(cache_pressure_live) + SIM_PRIOR);
    row->sample.prior = *prior;
    row->prime = upr_prime_live;
    const struct sim_clock *const c = &r->clock;
    if (row->prime.value != UPR_PRIME_WORD ||
        row->sample.prior.value != (row->sham ? UPR_ORI_WORD : SIE_WORD) ||
        row->prime.lo - c->release_hi >= 192 || row->prime.hi - row->prime.lo >= 128 ||
        prior->lo - row->prime.hi >= 32 || prior->hi - prior->lo >= 128 || c->open_before - prior->hi >= 32)
        r->flags |= BAD_DMA;
}

static UPR_CODE void raster_uncached_prior_row(struct accu_result *result, bool edges)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    const uint32_t status = C0_STATUS();
    C0_WRITE_STATUS(status & ~1u);
    struct sim_packet *const p = &upr_report;
    struct pcr_packet setup = {0};
    const unsigned per_visit = edges ? PIE_PER_VISIT : UPR_PER_VISIT;
    *p = (struct sim_packet){
        .magic = edges ? PIE_MAGIC : UPR_MAGIC, .version = 1, .count = VISITS * per_visit,
        .stride = sizeof(struct upr_row), .per_visit = per_visit,
        .code = (uintptr_t)ACCU_SCRATCH(cache_pressure_code), .live = (uintptr_t)(ACCU_SCRATCH(cache_pressure_live)),
        .release = sim_pc(accu_sim_release), .branch = sim_pc(accu_sim_branch), .resume = sim_pc(accu_sim_return),
        .target = SIM_I_TARGET, .alias = SIM_I_ALIAS,
        .load = SIM_I_TARGET + 4 * (accu_sim_load - accu_sim_target),
        .data = SCA_CPU_FIRST, .data_alias = SCA_CPU_ALIAS,
        .source = SCA_SOURCE, .local = PCR_LOCAL, .read_bytes = PCR_LENGTH, .write_bytes = SIM_WRITE_BYTES,
        .primer = PCR_PRIME, .sp_start = PCR_RSP_START, .sp_offer = pcr_sp_pc(accu_pcr_rsp_offer),
        .sp_break = pcr_sp_pc(accu_pcr_rsp_break), .scan = PRESS_SCAN, .dpc = PRESS_COMMAND,
        .line = PCR_LINE, .release_age = PCR_RELEASE_AGE,
    };
    if (4 * (accu_sim_cpu_end - accu_sim_cpu) != SIM_CODE_BYTES ||
        accu_upr_sled_end - accu_upr_sled != UPR_SLED_WORDS ||
        accu_upr_publish_end - accu_upr_publish != UPR_PUBLISH_WORDS ||
        accu_sim_cpu_end - accu_sim_spare < UPR_PUBLISH_WORDS ||
        4 * (accu_sim_target_end - accu_sim_target) != SIM_TARGET_BYTES ||
        !pcr_prepare(&setup) || !pcr_parked() || *sca_mi_mask != SCA_MI_SP ||
        !texture_scanout_video(PRESS_SCAN, 0)) {
        p->flags |= BAD_SETUP;
        goto done;
    }
    p->scan_hash = setup.scan_hash;
    sim_install();
    sie_seed();
    upr_seed();
    const unsigned registers[] = {0, 1, 9, 10, 2, 12, 13};
    for (unsigned i = 0; i < sizeof registers / sizeof *registers; ++i)
        p->vi[i] = vi[registers[i]];
    if (p->vi[0] != VI_CONTROL || p->vi[1] != PRESS_SCAN || p->vi[2] || p->vi[3] != V_WINDOW ||
        p->vi[4] != PRESS_WIDTH || p->vi[5] != 512 || p->vi[6] != 1024) {
        p->flags |= BAD_SETUP;
        goto done;
    }
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned i = 0; i < per_visit; ++i) {
            struct upr_row *const row = (void *)(p->rows + p->stride * p->complete++);
            upr_trial(row, visit, visit ? per_visit - 1 - i : i, edges);
            const unsigned flags = row->sample.sample.flags;
            p->flags |= flags;
            if (flags & (BAD_SETUP | SCA_BAD_SP))
                goto done;
        }
    if (hash(sca_ram(PRESS_SCAN) - 8, PRESS_PIXELS / 2 + 16) != p->scan_hash)
        p->flags |= BAD_RENDER;
    const unsigned addresses[] = {SIE_NEAR, UPR_SAME, UPR_OTHER};
    for (unsigned i = 0; i < sizeof addresses / sizeof *addresses; ++i) {
        const volatile uint32_t *const ram = sca_ram(addresses[i]);
        if (ram[0] != (i ? UPR_PRIME_WORD : SIE_WORD))
            p->flags |= BAD_DMA;
        for (unsigned j = 1; j < 4; ++j)
            if (ram[j] != (SCA_GUARD ^ j))
                p->flags |= BAD_DMA;
    }
done:
    C0_WRITE_STATUS(status);
    accu_probe_capture(ACCU_RDP_SECOND_YIELD_PUBLICATION, p,
                       offsetof(struct sim_packet, rows) + p->complete * p->stride);
    accu_exact(result, p->flags, 0);
    if (!p->flags)
        accu_exact(result, p->complete, p->count);
}

#undef upr_prime_live
#undef upr_report
#undef UPR_CODE
#undef UPR_DATA
