#define FGE_CODE __attribute__((cold, noipa, section(".text.accu64.after_scopes.final.29.fill_geometry")))
#define FGE_DATA __attribute__((section(".rodata.accu64.after_scopes.final.29.fill_geometry")))

enum {
    FGE_MAGIC = 0x46454731, /* FEG1 */
    FGE_BASELINE = 0x56ab56ab,
    FGE_GEOMETRIES = 5, FGE_FILL_COUNTS = 3, FGE_PLACEMENTS = 2,
    FGE_ROWS = 2 * FGE_PLACEMENTS * FEP_MODES * FGE_GEOMETRIES * FGE_FILL_COUNTS * 2,
};
struct fge_rect { uint16_t x, y, width, height, stride; };
static const struct fge_rect fge_rects[FGE_GEOMETRIES] FGE_DATA = {
    {0, 0, 320, 240, 320},
    {0, 8, 320, 224, 320},
    {0, 0, 64, 64, 320},
    {0, 0, 256, 16, 320},
    {0, 0, 64, 64, 64},
};
static const uint8_t fge_fills[FGE_FILL_COUNTS] FGE_DATA = {1, 2, 8};

struct fge_row {
    struct fep_row io;
    uint32_t geometry, fills, placement, color_hash, bad_words, remote_guard;
};
struct fge_report {
    uint32_t magic, version, count, complete, failed, stride, start, end;
    uint32_t color, adjacent, distant, code, write, read;
    struct rdp_vi_bracket field;
    struct fge_row rows[FGE_ROWS];
};

#define fge_packet (*(struct fge_report *)ACCU_SCRATCH(probe_packet))
#define fge_distant ACCU_SCRATCH_ARRAY(fill_geometry_far, uint32_t)
ACCU_SCRATCH_CHECK(fill_geometry_far, sizeof timed_scanout, 128);
_Static_assert(sizeof(struct fge_row) == 256 && offsetof(struct fge_report, rows) == 64 &&
               sizeof fge_packet <= ACCU_probe_packet_BYTES, "FEG1 packet layout");
_Static_assert((ACCU_timed_scanout_OFFSET & 0x7ff) == (ACCU_fill_geometry_far_OFFSET & 0x7ff),
               "Scanout planes have identical 2 KiB address offsets");

static FGE_CODE void fge_seed_scanout(uint32_t *plane)
{
    const unsigned words = sizeof timed_scanout / 4;
    for (unsigned i = 0; i < words - 1; ++i)
        plane[i] = 0x00010001u;
    plane[words - 1] = FEP_GUARD;
    data_cache_hit_writeback(plane, sizeof timed_scanout);
}

static FGE_CODE uint32_t fge_commands(const struct fge_rect *rect, unsigned fills)
{
    setup_fill_list(timed_commands, timed_pixels, PACED_FILL_COUNT, PACED_HEIGHT, false);
    timed_commands[0] = 0xff100000u | (rect->stride - 1u);
    for (unsigned i = 0; i < PACED_FILL_COUNT; ++i) {
        uint32_t *const rect_words = &timed_commands[10 + 6 * i];
        const bool active = i >= PACED_FILL_COUNT - fills;
        /* Keep SetFillColor and PipeSync in every slot. Only the rectangle
           qword switches between a draw and a NOP. */
        rect_words[0] = active ? 0xf6000000u | ((rect->x + rect->width - 1u) << 14) |
                                             ((rect->y + rect->height - 1u) << 2) : 0;
        rect_words[1] = active ? (uint32_t)rect->x << 14 | (uint32_t)rect->y << 2 : 0;
    }
    data_cache_hit_writeback(timed_commands, sizeof timed_commands);
    return fep_command_hash();
}

static FGE_CODE void fge_colors(struct fge_row *r, const struct fge_rect *rect, uint32_t expected_list)
{
    const unsigned words_per_row = rect->stride / 2;
    const unsigned words = sizeof timed_pixels / 4;
    volatile const uint32_t *const color = UncachedAddr(timed_pixels);
    volatile const uint32_t *const adjacent = UncachedAddr(timed_scanout);
    volatile const uint32_t *const distant = UncachedAddr(fge_distant);
    volatile const uint32_t *const commands = UncachedAddr(timed_commands);
    uint32_t hash = 2166136261u;
    for (unsigned y = 0; y < words / words_per_row; ++y) {
        const bool inside_y = y >= rect->y && y < rect->y + rect->height;
        for (unsigned x = 0; x < words_per_row; ++x) {
            const bool inside = inside_y && x >= rect->x / 2 && x < (rect->x + rect->width) / 2;
            const uint32_t actual = color[y * words_per_row + x];
            hash = (hash ^ actual) * 16777619u;
            r->bad_words += actual != (inside ? PACED_PIXEL : FGE_BASELINE);
        }
    }
    r->color_hash = hash;
    r->io.colors[0] = color[rect->y * words_per_row + rect->x / 2];
    r->io.colors[1] = color[(rect->y + rect->height / 2) * words_per_row + (rect->x + rect->width / 2) / 2];
    r->io.colors[2] = color[(rect->y + rect->height - 1) * words_per_row + (rect->x + rect->width) / 2 - 1];
    r->io.colors[3] = color[0];
    r->io.colors[4] = color[words - 1];
    r->io.guards[0] = adjacent[sizeof timed_scanout / 4 - 1];
    r->io.guards[1] = commands[0];
    r->remote_guard = distant[sizeof fge_distant / 4 - 1];
    r->io.list_hash = fep_command_hash();
    if (r->bad_words || r->io.guards[0] != FEP_GUARD || r->remote_guard != FEP_GUARD ||
        r->io.guards[1] != (0xff100000u | (rect->stride - 1u)) || r->io.list_hash != expected_list)
        r->io.failed |= FEP_COLOR;
}

static FGE_CODE bool fge_observe(struct fge_row *r, const struct fge_report *report, uint32_t list_hash)
{
    if (!fep_active_beam()) {
        r->io.failed = FEP_SETUP;
        return false;
    }
    for (unsigned i = 0; i < sizeof timed_pixels / sizeof *timed_pixels; ++i)
        timed_pixels[i] = FGE_BASELINE;
    data_cache_hit_writeback_invalidate(timed_pixels, sizeof timed_pixels);
    const uint32_t origin = r->placement ? report->distant : report->adjacent;
    if (!fep_capture(&r->io, report->start, report->end, origin, report->field.hi, false))
        return false;
    fge_colors(r, &fge_rects[r->geometry], list_hash);
    return true;
}

static FGE_CODE void fill_service_geometry(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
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

    struct fge_report *const report = &fge_packet;
    memset(report, 0, sizeof *report);
    report->magic = FGE_MAGIC;
    report->version = 1;
    report->count = FGE_ROWS;
    report->stride = sizeof(struct fge_row);
    report->start = PhysicalAddr(timed_commands);
    report->end = report->start + sizeof timed_commands;
    report->color = PhysicalAddr(timed_pixels);
    report->adjacent = PhysicalAddr(timed_scanout);
    report->distant = PhysicalAddr(fge_distant);
    report->code = (uintptr_t)ACCU_SCRATCH(fill_end_code);
    report->read = report->code + 4 * (accu_fill_end_read - accu_fill_end_pacing);
    report->write = report->code + 4 * (accu_fill_end_write - accu_fill_end_pacing);
    const size_t image_bytes = 4 * (accu_fill_end_pacing_end - accu_fill_end_pacing);
    if (image_bytes > ACCU_fill_end_code_BYTES) {
        report->failed = FEP_SETUP;
        goto done;
    }
    accu_install_code(ACCU_SCRATCH(fill_end_code), accu_fill_end_pacing, image_bytes);

    fge_seed_scanout((uint32_t *)timed_scanout);
    fge_seed_scanout(fge_distant);
    paced_vi[0] = 0;
    for (unsigned i = 2; i < 14; ++i)
        if (i != 4)
            paced_vi[i] = fep_vi_mode[i];
    paced_vi[1] = report->adjacent;
    if (!accu_vi_start_scanout(PACED_VI_CONTROL, 0, 0x03ff0000) || !fep_measure_field(&report->field)) {
        report->failed = FEP_SETUP;
        goto done;
    }

    for (unsigned repeat = 0; repeat < 2; ++repeat)
        for (unsigned p = 0; p < FGE_PLACEMENTS; ++p) {
            const unsigned placement = repeat ? FGE_PLACEMENTS - p - 1 : p;
            if (!fep_active_beam() || !fep_wait_line(522)) {
                report->failed |= FEP_SETUP;
                goto done;
            }
            paced_vi[1] = placement ? report->distant : report->adjacent;
            dma_barrier();
            for (unsigned m = 0; m < FEP_MODES; ++m) {
                const unsigned mode = repeat ? FEP_MODES - m - 1 : m;
                if (!fep_settled_vi(mode)) {
                    report->failed |= FEP_SETUP;
                    goto done;
                }
                for (unsigned j = 0; j < FGE_GEOMETRIES * FGE_FILL_COUNTS; ++j) {
                    const unsigned cell = repeat ? FGE_GEOMETRIES * FGE_FILL_COUNTS - j - 1 : j;
                    const unsigned geometry = cell / FGE_FILL_COUNTS, fills = fge_fills[cell % FGE_FILL_COUNTS];
                    const uint32_t list_hash = fge_commands(&fge_rects[geometry], fills);
                    for (unsigned o = 0; o < 2; ++o) {
                        struct fge_row *const r = &report->rows[report->complete++];
                        r->io.repeat = repeat;
                        r->io.mode = mode;
                        r->io.observer = o ^ repeat ? FEP_IRQ : FEP_CURRENT;
                        r->geometry = geometry;
                        r->fills = fills;
                        r->placement = placement;
                        const bool complete = fge_observe(r, report, list_hash);
                        report->failed |= r->io.failed;
                        if (!complete)
                            goto done;
                    }
                }
            }
        }
done:
    if (report->complete != report->count)
        report->failed |= FEP_SETUP;
    data_cache_hit_writeback(report, sizeof *report);
    accu_probe_capture(RDP_VI_FIRST, report, sizeof *report);
    accu_exact(result, report->failed, 0);
}

static FGE_CODE void select_fill_service_geometry(struct accu_result *result)
{
    if (accu_memory_map_argument() == RDP_VI_FILL_GEOMETRY) {
        paced_traces[0].count = 0;
        fill_service_geometry(result);
    } else {
        select_fill_end_pacing(result);
    }
}
