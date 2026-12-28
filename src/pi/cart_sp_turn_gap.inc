enum { CGT_FORWARD = 8, CGT_REVERSE = 9, CGT_MAGIC = 0x43475431 }; /* CGT1 */
enum { CGT_VI, CGT_DMEM, CGT_MI, CGT_SOURCES };
enum {
    CGT_LAT_MIN = 0x40, CGT_LAT_COUNT = 3, CGT_ARMS = 8, CGT_TAIL = 4,
    CGT_VARIANTS = CGT_ARMS + CGT_TAIL, CGT_CELLS = CGT_SOURCES * CGT_ARMS + CGT_TAIL,
    CGT_LAT_ROWS = CGT_CELLS * CPW_PHASES, CGT_ROWS = CGT_LAT_COUNT * CGT_LAT_ROWS,
    CGT_DMEM_ADDRESS = 0xa4000f6cu, CGT_DMEM_VALUE = 0x5dc03791, CGT_MI_VALUE = 0x02020102,
};

struct cgt_packet {
    uint32_t magic, version, profile, expected, complete, flags, stride, rom, bias, origin;
    struct accu_cart_identity identity;
    uint32_t vi_live[5], mi_version, domain_set, original[8], restored[8];
    uint32_t active[CGT_LAT_COUNT][8], closed[CGT_LAT_COUNT][8];
    uint32_t saved_imem[CVS_WORDS], saved_dmem, restored_dmem;
    struct cvs_row rows[CGT_ROWS];
};

#define CGT_PACKET (*(struct cgt_packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(offsetof(struct cgt_packet, rows) == 384 && sizeof CGT_PACKET <= ACCU_probe_packet_BYTES,
               "Cart store gap packet fits the capture scratch");

extern const uint32_t cgt_blocks[], cgt_blocks_end[];
static volatile uint32_t *const cgt_dmem = (void *)(uintptr_t)CGT_DMEM_ADDRESS;
static const uint32_t cgt_source[CGT_SOURCES] = {0xa4400000u, CGT_DMEM_ADDRESS, 0xa4300004u};

/* Run from the cached overlay with PI idle. Changing LAT must never
   execute from the affected cartridge domain. */
static void cgt_domain(unsigned lat, const uint32_t *timing)
{
    cds_domain[0] = lat;
    for (unsigned i = 1; i < 4; ++i)
        cds_domain[i] = timing[i];
    __asm__ volatile("sync" ::: "memory");
}

static bool cgt_check_domain(const struct cgt_packet *p, const uint32_t *timing, unsigned lat)
{
    return timing[0] == lat && !memcmp(&timing[1], &cds_dom1[1], 3 * sizeof *timing) &&
           !memcmp(&timing[4], &p->original[4], 4 * sizeof *timing);
}

static void cgt_restore(void)
{
    const struct cgt_packet *const p = &CGT_PACKET;
    if (p->domain_set)
        cgt_domain(p->original[0], p->original);
    accu_probe_restore_rdp_sp_video();
}

static void cgt_capture(struct accu_result *result)
{
    struct cgt_packet *const p = &CGT_PACKET;
    const bool reverse = p->profile == CGT_REVERSE;
    const volatile uint32_t *const sink = cpw_sink(true) - CPW_GUARDS;
    cpw_pi_timing(p->restored);
    p->restored_dmem = *cgt_dmem;
    for (unsigned i = 0; i < CVS_WORDS; ++i)
        if (sink[i] != p->saved_imem[i])
            p->flags |= BAD_RESTORE;
    if (p->restored_dmem != p->saved_dmem || memcmp(p->restored, p->original, sizeof p->original))
        p->flags |= BAD_RESTORE;
    if (p->complete != CGT_ROWS)
        p->flags |= BAD_SETUP;
    if (!p->flags)
        for (unsigned phase = 0; phase < CPW_PHASES; ++phase)
            if (!cvs_aperture(&p->rows[reverse ? CGT_ROWS - 1 - phase : phase],
                              reverse ? -CPW_PHASES : CPW_PHASES, CGT_ROWS / CPW_PHASES))
                p->flags |= BAD_FIT;
    if (result->kind != ACCU_FAULT)
        accu_exact(result, p->flags, 0);
    accu_probe_capture(CPW_ID, p, offsetof(struct cgt_packet, rows) + p->complete * sizeof *p->rows);
}

static void cgt_visit(struct cgt_packet *p, unsigned cell)
{
    struct cvs_row *const r = &p->rows[p->complete++];
    const unsigned shape = cell / CPW_PHASES % CGT_CELLS;
    const unsigned phase = cell % CPW_PHASES;
    const bool tail = shape >= CGT_SOURCES * CGT_ARMS;
    const unsigned source = tail ? CGT_VI : shape / CGT_ARMS;
    const unsigned variant = tail ? CGT_ARMS + shape - CGT_SOURCES * CGT_ARMS : shape % CGT_ARMS;
    const uint32_t values[] = {p->vi_live[0], CGT_DMEM_VALUE, p->mi_version};
    volatile uint32_t *const target = cpw_sink(true);

    *r = (struct cvs_row){.cell = cell};
    *cgt_dmem = CGT_DMEM_VALUE;
    cvs_seed(r, target);
    CVS_LIVE = (struct cvs_work){
        .entry = p->rom + 0xa0000000u + variant * CVS_STRIDE, .origin = p->origin, .phase = phase,
        .addr = {cgt_source[source], cgt_source[source], cgt_source[source], cgt_source[source]},
        .expected = {CPW_VALUE, values[source], 0, 0},
    };
    cvs_measure(r, target);
    r->flags = cvs_inspect(r, p->origin, phase, variant & 1);
    if (*cgt_dmem != CGT_DMEM_VALUE || r->beam[0] || r->beam[1])
        r->flags |= BAD_SAMPLE;
    p->flags |= r->flags;
}

static void cgt_run(struct accu_result *result, unsigned profile)
{
    struct cgt_packet *const p = &CGT_PACKET;
    memset(p, 0, offsetof(struct cgt_packet, rows));
    p->magic = CGT_MAGIC;
    p->version = 1;
    p->profile = profile;
    p->expected = CGT_ROWS;
    p->stride = sizeof *p->rows;
    p->identity = *accu_boot_cart_identity();
    if (!accu_probe_claim_rdp_sp_video(result))
        return;

    C0_WRITE_STATUS(C0_STATUS() & ~INTERRUPT_MASK);
    const volatile uint32_t *const sink = cpw_sink(true) - CPW_GUARDS;
    for (unsigned i = 0; i < CVS_WORDS; ++i)
        p->saved_imem[i] = sink[i];
    p->saved_dmem = *cgt_dmem;
    cpw_pi_timing(p->original);
    accu_on_cleanup(cgt_restore);
    accu_after_cleanup(cgt_capture);
    if (!quiet() || (*PI_STATUS & 15) || !accu_probe_quiet_ntsc_video() ||
        !quiet() || !(*vrc_refresh & VRC_REFRESH_ENABLE)) {
        p->flags = BAD_SETUP;
        return;
    }

    vi[2] = cvs_video[4];
    for (unsigned i = 0; i < CVS_REGS - 1; ++i)
        p->vi_live[i] = *(volatile uint32_t *)(uintptr_t)cvs_regs[i];
    p->mi_version = *(const volatile uint32_t *)(uintptr_t)cgt_source[CGT_MI];
    const unsigned bytes = 4 * (cvs_runner_end - cvs_runner);
    if (bytes > CPW_COPY_OFF || memcmp(p->vi_live, cvs_video, sizeof cvs_video) ||
        vi[9] || vi[10] != CVS_EMPTY || p->mi_version != CGT_MI_VALUE || !accu_rdp_entry_phase(&p->origin)) {
        p->flags = BAD_SETUP;
        return;
    }

    p->domain_set = true;
    cgt_domain(CGT_LAT_MIN, cds_dom1);
    uint32_t timing[8];
    cpw_pi_timing(timing);
    if (!cgt_check_domain(p, timing, CGT_LAT_MIN) ||
        !cvs_cart(&p->rom, &p->bias, cgt_blocks, cgt_blocks_end - cgt_blocks, CGT_VARIANTS)) {
        p->flags = BAD_SETUP;
        return;
    }
    accu_install_code((void *)CPW_CODE, cvs_runner, bytes);
    accu_install_code((void *)(CPW_CODE + CPW_COPY_OFF), cgt_blocks + p->bias / 4, CVS_COPY);

    /* Each LAT begins with a settled tuple. No C code or data access is
       needed after the runner warms itself and takes the BANK bracket. */
    const bool reverse = profile == CGT_REVERSE;
    for (unsigned visit = 0; visit < CGT_LAT_COUNT; ++visit) {
        const unsigned index = reverse ? CGT_LAT_COUNT - 1 - visit : visit;
        const unsigned lat = CGT_LAT_MIN + index;
        cgt_domain(lat, cds_dom1);
        cpw_pi_timing(p->active[index]);
        if (!cgt_check_domain(p, p->active[index], lat)) {
            p->flags |= BAD_SETUP;
            return;
        }
        for (unsigned i = 0; i < CGT_LAT_ROWS; ++i)
            cgt_visit(p, index * CGT_LAT_ROWS + (reverse ? CGT_LAT_ROWS - 1 - i : i));
        cpw_pi_timing(p->closed[index]);
        if (memcmp(p->active[index], p->closed[index], sizeof p->active[index]))
            p->flags |= BAD_RESTORE;
    }
    if (!quiet() || vi[0] || vi[9] || vi[10] != CVS_EMPTY)
        p->flags |= BAD_SETUP;
}
