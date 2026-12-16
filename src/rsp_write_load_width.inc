enum {
    SWL_MAGIC = 0x53574c31, /* SWL1 */
    SWL_ARMS = SWL_REGISTER - SWL_LD_TAIL + 1,
    SWL_LOAD_VISITS = 2 * SWL_ARMS * sizeof swl_ages,
    SWL_VISITS = SWL_LOAD_VISITS + 6,
};

static SWD_CODE void swl_install_access(unsigned kind)
{
    uint32_t op = *accu_sp_drain_cpu_access; /* LD a2,0(t8). */
    if (kind == SWL_LW_TAIL || kind == SWL_LW_SHAM)
        op = (op & 0x03ffffffu) | 0x8c000000u; /* LW a2,0(t8). */
    else if (kind == SWL_REGISTER)
        op = 0x34060000u | SWL_REGISTER_VALUE; /* ORI a2,zero,0x6ce2. */
    uint32_t *const word = (uint32_t *)ACCU_SCRATCH(cache_pressure_code) +
                           (accu_sp_drain_cpu_access - accu_sp_drain_cpu);
    *(volatile uint32_t *)UncachedAddr(word) = op;
    fence();
    inst_cache_hit_invalidate((void *)((uintptr_t)word & ~31u), 32);
}

static SWD_CODE void raster_sp_write_load_width(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);

    static const unsigned markers[] SWD_DATA = {SWD_PRE, SWD_POST, SWD_PHASE};
    struct swd_packet *const p = (void *)ACCU_SCRATCH(probe_packet);
    swd_header(p, SWL_MAGIC, SWL_VISITS);
    if (!swd_prepare(p))
        goto done;
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned i = 0; i < SWL_VISITS; ++i) {
            const unsigned cell = visit ? SWL_VISITS - 1 - i : i;
            struct swd_row *const r = &p->rows[p->complete++];
            *r = (struct swd_row){
                .sequence = p->complete, .visit = visit, .shape = SWL_SHAPE, .active = cell % 2,
            };
            if (cell < SWL_LOAD_VISITS) {
                r->kind = SWL_LD_TAIL + cell / 2 % SWL_ARMS;
                r->phase = cell / (2 * SWL_ARMS);
            } else {
                r->kind = markers[(cell - SWL_LOAD_VISITS) / 2];
            }
            swl_install_access(r->kind);
            swd_visit(r);
            p->flags |= r->errors;
            if (r->errors & (BAD_SETUP | SCA_BAD_SP))
                goto done;
        }
    if (hash(UncachedAddr(pressure_ram(PRESS_SCAN)), PRESS_PIXELS / 2) != p->scan_hash)
        p->flags |= BAD_RENDER;
done:
    swd_capture(p, result);
}
