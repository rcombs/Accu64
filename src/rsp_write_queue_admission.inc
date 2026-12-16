static const uint8_t swq_shapes[] SWD_DATA = {9, 11}; /* 136 and 88 bytes, at gaps 8 and 16. */
static const uint8_t swq_register_phases[] SWD_DATA = {1, 3, 6}; /* 68, 72, 76 Count. */

enum {
    SWQ_MAGIC = 0x53575131, /* SWQ1 */
    SWQ_DATA_KINDS = SWQ_DISJOINT - SWQ_HEAD + 1,
    SWQ_REGISTER_KINDS = SWQ_CURSOR - SWQ_REGISTERS + 1,
    SWQ_LOADS = 2 * SWQ_DATA_KINDS * sizeof swq_ages,
    SWQ_REG_TAPS = 2 * SWQ_REGISTER_KINDS * sizeof swq_register_phases,
    SWQ_MARKERS = 2 * (SWQ_SECOND_POST - SWQ_FIRST_PRE + 1),
    SWQ_PER_SHAPE = SWQ_LOADS + SWQ_REG_TAPS + SWQ_MARKERS,
    SWQ_PER_VISIT = SWQ_PER_SHAPE * sizeof swq_shapes,
};

_Static_assert(VISITS * SWQ_PER_VISIT <= SWD_MAX_ROWS && SWQ_UNTOUCHED + 8 <= SWD_SECOND + SWD_RAM_WORDS * 4,
               "SWQ1 rows and untouched qword fit the SWD1 fixture");

static SWD_CODE void swq_key(struct swd_row *r, unsigned index)
{
    r->shape = swq_shapes[index / SWQ_PER_SHAPE];
    unsigned cell = index % SWQ_PER_SHAPE;
    r->active = cell % 2;
    if (cell < SWQ_LOADS) {
        r->phase = cell / (2 * SWQ_DATA_KINDS);
        r->kind = SWQ_HEAD + cell / 2 % SWQ_DATA_KINDS;
        return;
    }
    cell -= SWQ_LOADS;
    if (cell < SWQ_REG_TAPS) {
        r->phase = swq_register_phases[cell / (2 * SWQ_REGISTER_KINDS)];
        r->kind = SWQ_REGISTERS + cell / 2 % SWQ_REGISTER_KINDS;
        return;
    }
    r->kind = SWQ_FIRST_PRE + (cell - SWQ_REG_TAPS) / 2;
}

static SWD_CODE void raster_sp_write_queue_admission(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    struct swd_packet *const p = (void *)ACCU_SCRATCH(probe_packet);
    swd_header(p, SWQ_MAGIC, SWQ_PER_VISIT);
    if (!swd_prepare(p))
        goto done;
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned i = 0; i < SWQ_PER_VISIT; ++i) {
            struct swd_row *const r = &p->rows[p->complete++];
            *r = (struct swd_row){.sequence = p->complete, .visit = visit};
            swq_key(r, visit ? SWQ_PER_VISIT - 1 - i : i);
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
