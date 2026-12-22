#define FMS_CODE __attribute__((cold, noipa, section(".text.accu64.after_scopes.final.96.fill_mode_scissor")))
#define FMS_DATA __attribute__((section(".rodata.accu64.after_scopes.final.96.fill_mode_scissor")))

enum { FMS_EMPTY, FMS_FIRST, FMS_SECOND, FMS_BANDS, FMS_TRAIN, FMS_SHAPES };
enum {
    FMS_MAGIC = 0x464d5331, /* FMS1 */
    FMS_REMOTE = (ACCU_SCRATCH_BASE & 0x1fffffffu) + ACCU_timed_pixels_OFFSET + 0x400000,
    FMS_IMAGE = 0xff100000u | (PACED_WIDTH - 1),
    FMS_FULL_SCISSOR = 0x005003c0,
    FMS_INSET_SCISSOR = 0x005003a0,
    FMS_ROWS = 2 * 4 * 2 * 2 * FMS_SHAPES * 2, /* Four VI/ink pairs. */
};
static const uint32_t fms_inks[] FMS_DATA = {0xfffcfffcu, 0x00010001u};
static const unsigned fms_words[] FMS_DATA = {
    0, 8 * (PACED_WIDTH / 2) - 1, 8 * (PACED_WIDTH / 2),
    232 * (PACED_WIDTH / 2) - 1, PACED_WIDTH * PACED_HEIGHT / 2 - 1,
};

struct fms_row {
    struct fep_row io;
    uint32_t shape, other_hi, other_lo, scissor_hi, scissor_lo, ink;
    uint32_t hashes[2], bad_words, distant_colors[5], distant_guards[2];
};
struct fms_report {
    uint32_t magic, version, count, complete, failed, stride, start, end;
    uint32_t color, distant, scanout, code, write, read;
    struct rdp_vi_bracket field;
    struct fms_row rows[FMS_ROWS];
};

#define fms_packet (*(struct fms_report *)ACCU_SCRATCH(probe_packet))
_Static_assert(FMS_REMOTE == 0x5f4580 && FMS_REMOTE + sizeof timed_pixels + 4 < 0x7f0000,
               "Upper RGBA16 surface preserves the FEG1 low address bits");
_Static_assert(sizeof(struct fms_row) == 296 && offsetof(struct fms_report, rows) == 64 &&
               sizeof fms_packet <= ACCU_probe_packet_BYTES, "FMS1 packet layout");

static inline __attribute__((always_inline)) void fms_rect(uint32_t *words,
                                                           unsigned y, unsigned height, bool draw)
{
    words[0] = draw ? 0xf6000000u | ((PACED_WIDTH - 1) << 14) | ((y + height - 1) << 2) : 0;
    words[1] = draw ? y << 2 : 0;
}

static FMS_CODE uint32_t fms_commands(const struct fms_report *report, const struct fms_row *r)
{
    uint32_t *const words = timed_commands;
    memset(words, 0, sizeof timed_commands);
    words[0] = FMS_IMAGE;
    words[1] = report->color;
    words[2] = r->scissor_hi;
    words[3] = r->scissor_lo;
    words[4] = r->other_hi;
    words[5] = r->other_lo;
    words[6] = 0xe7000000;
    words[8] = 0xf7000000;
    words[9] = r->ink;
    fms_rect(words + 10, 8, 224, r->shape == FMS_FIRST || r->shape == FMS_TRAIN);
    words[12] = 0xe7000000;
    words[14] = FMS_IMAGE;
    words[15] = report->distant;
    fms_rect(words + 16, 8, 224, r->shape == FMS_SECOND || r->shape == FMS_TRAIN);
    words[18] = 0xe7000000;
    /* Both visitors explicitly open the edge bands after the inset slots. */
    words[20] = 0xed000000;
    words[21] = FMS_FULL_SCISSOR;
    const bool bands = r->shape == FMS_BANDS || r->shape == FMS_TRAIN;
    fms_rect(words + 22, 0, 8, bands);
    words[24] = 0xe7000000;
    fms_rect(words + 26, 232, 8, bands);
    words[28] = 0xe7000000;
    words[PACED_COMMAND_WORDS - 2] = 0xe9000000;
    data_cache_hit_writeback(words, sizeof timed_commands);
    return fep_command_hash();
}

static FMS_CODE void fms_seed(uint32_t *remote)
{
    for (unsigned i = 0; i < PACED_WIDTH * PACED_HEIGHT / 2; ++i)
        timed_pixels[i] = remote[i] = FGE_BASELINE;
    remote[-1] = FEP_GUARD;
    remote[PACED_WIDTH * PACED_HEIGHT / 2] = FEP_GUARD;
    data_cache_hit_writeback_invalidate(timed_pixels, sizeof timed_pixels);
    data_cache_hit_writeback_invalidate(remote - 1, sizeof timed_pixels + 8);
}

/* The scissor selects which pixels should receive the fill color. Check the
 * untouched area as well to catch a fill extending past the clip edge. */
static FMS_CODE void fms_colors(struct fms_row *r, uint32_t *remote, uint32_t list_hash)
{
    const unsigned pitch = PACED_WIDTH / 2;
    const unsigned surface_words = PACED_WIDTH * PACED_HEIGHT / 2;
    volatile const uint32_t *const first = UncachedAddr(timed_pixels);
    volatile const uint32_t *const second = UncachedAddr(remote);
    volatile const uint32_t *const scanout = UncachedAddr(timed_scanout);
    volatile const uint32_t *const commands = UncachedAddr(timed_commands);
    uint32_t ha = 2166136261u, hb = ha;

    for (unsigned y = 0; y < PACED_HEIGHT; ++y) {
        const bool inset = y >= 8 && y < 232;
        const bool a = inset && (r->shape == FMS_FIRST || r->shape == FMS_TRAIN);
        const bool b = r->shape == FMS_TRAIN || (inset ? r->shape == FMS_SECOND : r->shape == FMS_BANDS);
        const uint32_t want_a = a ? r->ink : FGE_BASELINE;
        const uint32_t want_b = b ? r->ink : FGE_BASELINE;
        for (unsigned i = y * pitch; i < (y + 1) * pitch; ++i) {
            const uint32_t value_a = first[i], value_b = second[i];
            ha = (ha ^ value_a) * 16777619u;
            hb = (hb ^ value_b) * 16777619u;
            r->bad_words += (value_a != want_a) + (value_b != want_b);
        }
    }
    r->hashes[0] = ha;
    r->hashes[1] = hb;

    for (unsigned i = 0; i < sizeof fms_words / sizeof *fms_words; ++i) {
        r->io.colors[i] = first[fms_words[i]];
        r->distant_colors[i] = second[fms_words[i]];
    }
    r->io.guards[0] = scanout[sizeof timed_scanout / 4 - 1];
    r->io.guards[1] = commands[0];
    r->distant_guards[0] = second[-1];
    r->distant_guards[1] = second[surface_words];
    r->io.list_hash = fep_command_hash();

    if (r->bad_words || r->io.list_hash != list_hash || r->io.guards[1] != FMS_IMAGE ||
        r->io.guards[0] != FEP_GUARD || r->distant_guards[0] != FEP_GUARD || r->distant_guards[1] != FEP_GUARD)
        r->io.failed |= FEP_COLOR;
}

static FMS_CODE bool fms_observe(struct fms_row *r, const struct fms_report *report, uint32_t *remote)
{
    if (!fep_active_beam()) {
        r->io.failed = FEP_SETUP;
        return false;
    }
    fms_seed(remote);
    const uint32_t list_hash = fms_commands(report, r);
    if (!fep_capture(&r->io, report->start, report->end, report->scanout, report->field.hi, false))
        return false;

    if (r->io.start != report->start || !(r->io.ri_before & r->io.ri_after & 0x20000))
        r->io.failed |= FEP_TERMINAL;
    fms_colors(r, remote, list_hash);
    return true;
}

static FMS_CODE void fill_mode_scissor(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    uint32_t *const remote = accu_expansion_workspace(FMS_REMOTE - 4, sizeof timed_pixels + 8);
    if (!remote) {
        accu_skip(result, ACCU_SKIP_EXPANSION);
        return;
    }

    if (!accu_rdp_claim(result))
        return;
    for (unsigned i = 0; i < 14; ++i)
        paced_saved_vi[i] = paced_vi[i];
    paced_saved_sr = C0_STATUS();
    paced_inflight = false;
    fep_saved_mask = *fep_mi_mask;
    accu_on_cleanup(fep_restore);
    C0_WRITE_STATUS(paced_saved_sr & ~1u);
    *fep_mi_mask = 0x955;
    dma_barrier();

    struct fms_report *const report = &fms_packet;
    memset(report, 0, offsetof(struct fms_report, rows));
    report->magic = FMS_MAGIC;
    report->version = 1;
    report->count = FMS_ROWS;
    report->stride = sizeof(struct fms_row);
    report->start = PhysicalAddr(timed_commands);
    report->color = PhysicalAddr(timed_pixels);
    report->distant = FMS_REMOTE;
    report->scanout = PhysicalAddr(timed_scanout);
    report->code = (uintptr_t)ACCU_SCRATCH(fill_end_code);
    report->end = report->start + sizeof timed_commands;
    report->write = report->code + 4 * (accu_fill_end_write - accu_fill_end_pacing);
    report->read = report->code + 4 * (accu_fill_end_read - accu_fill_end_pacing);

    const size_t image_bytes = 4 * (accu_fill_end_pacing_end - accu_fill_end_pacing);
    if (image_bytes > ACCU_fill_end_code_BYTES) {
        report->failed = FEP_SETUP;
        goto done;
    }
    accu_install_code(ACCU_SCRATCH(fill_end_code), accu_fill_end_pacing, image_bytes);
    fge_seed_scanout((uint32_t *)timed_scanout);
    paced_vi[0] = 0;
    for (unsigned i = 2; i < 14; ++i)
        if (i != 4)
            paced_vi[i] = fep_vi_mode[i];
    paced_vi[1] = report->scanout;

    if (!accu_vi_start_scanout(PACED_VI_CONTROL, 0, 0x03ff0000) || !fep_measure_field(&report->field)) {
        report->failed = FEP_SETUP;
        goto done;
    }

    for (unsigned repeat = 0; repeat < 2; ++repeat)
        for (unsigned m = 0; m < FEP_MODES; ++m) {
            const unsigned mode = repeat ? FEP_MODES - m - 1 : m;
            if (!fep_settled_vi(mode)) {
                report->failed |= FEP_SETUP;
                goto done;
            }
            const unsigned cells = 2 * 2 * FMS_SHAPES * (mode == FEP_CLOSED ? 2 : 1);
            for (unsigned i = 0; i < cells; ++i) {
                const unsigned cell = repeat ? cells - i - 1 : i;
                const bool title = (cell / (2 * FMS_SHAPES)) & 1;
                const bool narrow = (cell / FMS_SHAPES) & 1;
                for (unsigned observer = 0; observer < 2; ++observer) {
                    struct fms_row *const r = &report->rows[report->complete++];
                    *r = (struct fms_row){0};
                    r->io.repeat = repeat;
                    r->io.mode = mode;
                    r->io.observer = observer ^ repeat ? FEP_IRQ : FEP_CURRENT;
                    r->shape = cell % FMS_SHAPES;
                    r->other_hi = title ? 0xefb82c3f : 0xef300000;
                    r->other_lo = title ? 0x0f0a4000 : 0;
                    r->scissor_hi = narrow ? 0xed000020 : 0xed000000;
                    r->scissor_lo = narrow ? FMS_INSET_SCISSOR : FMS_FULL_SCISSOR;
                    r->ink = fms_inks[cell / (4 * FMS_SHAPES)];
                    const bool complete = fms_observe(r, report, remote + 1);
                    report->failed |= r->io.failed;
                    if (!complete)
                        goto done;
                }
            }
        }
done:
    if (report->complete != report->count)
        report->failed |= FEP_SETUP;

    const size_t bytes = offsetof(struct fms_report, rows) + report->complete * sizeof(struct fms_row);
    data_cache_hit_writeback(report, bytes);
    accu_probe_capture(RDP_VI_FIRST, report, bytes);
    accu_exact(result, report->failed, 0);
}

static FMS_CODE void select_fill_mode_scissor(struct accu_result *result)
{
    if (accu_test_argument() == RDP_VI_FILL_MODE_SCISSOR) {
        paced_traces[0].count = 0;
        fill_mode_scissor(result);
    } else {
        select_fill_pipe_sync(result);
    }
}

#undef FMS_CODE
#undef FMS_DATA
