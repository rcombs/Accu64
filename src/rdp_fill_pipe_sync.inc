#define FPS_CODE __attribute__((cold, noipa, section(".text.accu64.after_scopes.final.31.fill_pipe_sync")))

enum {
    FPS_MAGIC = 0x46505331, /* FPS1 */
    FPS_SETUP_SYNC = 1, FPS_DRAW_SYNCS = 2, FPS_SYNC_ARMS = 4,
    FPS_FILL_ARMS = 3, FPS_REPEATS = 4,
    FPS_VISITS = FPS_REPEATS * FPS_FILL_ARMS * FPS_SYNC_ARMS * 2,
    FPS_PRIMER_WORDS = 14,
};

struct fps_row {
    struct fep_row io;
    uint32_t fills, syncs, color_hash, bad_words, first_bad_word, first_bad_value;
    uint32_t primer_mi, primer_ack, primer_entry_status, primer_end_status;
};
struct fps_report {
    uint32_t magic, version, count, complete, failed, stride, start, end;
    uint32_t color, scanout, code, write, read, primer, primer_end;
    struct rdp_vi_bracket field;
    struct fps_row rows[FPS_VISITS];
};
#define fps_packet (*(struct fps_report *)ACCU_SCRATCH(probe_packet))
_Static_assert(FPS_PRIMER_WORDS * sizeof(uint32_t) <= ACCU_retrace_commands_BYTES &&
               ACCU_retrace_commands_OFFSET % 8 == 0, "FPS1 primer placement");
_Static_assert(sizeof(struct fps_row) == 272 && offsetof(struct fps_report, rows) == 68 &&
               sizeof fps_packet <= ACCU_probe_packet_BYTES, "FPS1 packet layout");

enum { FPS_IMAGE = 0xff100000u | (PACED_WIDTH - 1), FPS_SCISSOR = 0x005003c0,
       FPS_PIPE_SYNC = 0xe7000000, FPS_FULL_SYNC = 0xe9000000 };

static FPS_CODE void fps_prepare_primer(uint32_t color)
{
    const uint32_t commands[FPS_PRIMER_WORDS] = {
        FPS_PIPE_SYNC, 0, FPS_IMAGE, color, 0xed000000, FPS_SCISSOR, 0xef300000, 0,
        0xf7000000, PACED_PIXEL, FPS_PIPE_SYNC, 0, FPS_FULL_SYNC, 0,
    };
    memcpy(retrace_commands, commands, sizeof commands);
    data_cache_hit_writeback(retrace_commands, sizeof commands);
}

static FPS_CODE bool fps_prime(struct fps_row *row, const struct fps_report *report)
{
    row->io.raw_mi = *mi_interrupt;
    row->io.status = row->primer_entry_status = dpc[DPC_STATUS];
    /* An idle mapped range can retain PIPE_BUSY (STATUS 0xa8). The
       leading PipeSync drains it before changing render state. */
    if ((row->io.raw_mi & MI_DP) || (row->io.status & DPC_BUSY))
        return false;
    dpc[DPC_START] = report->primer;
    dma_barrier();
    paced_inflight = true;
    dpc[DPC_END] = report->primer_end;
    dma_barrier();
    const bool signaled = accu_rdp_wait_dp();
    row->primer_mi = *mi_interrupt;
    row->io.start = dpc[DPC_START];
    row->io.end = dpc[DPC_END];
    row->io.current = dpc[DPC_CURRENT];
    row->io.status = row->primer_end_status = dpc[DPC_STATUS];
    if (!signaled || row->io.end != report->primer_end || row->io.current != report->primer_end ||
        (row->io.status & (DPC_BUSY | FEP_PIPE_BUSY)) || !(row->primer_mi & MI_DP))
        return false;
    *mi_mode = 0x800;
    dma_barrier();
    row->primer_ack = *mi_interrupt;
    paced_inflight = false;
    return !(row->primer_ack & MI_DP);
}

static FPS_CODE uint32_t fps_commands(unsigned fills, unsigned syncs, uint32_t color)
{
    memset(timed_commands, 0, sizeof timed_commands);
    /* Keep the opening FEG1 commands with the primer's already-set values.
       The former per-fill color commands stay NOPs in every arm. */
    timed_commands[0] = FPS_IMAGE;
    timed_commands[1] = color;
    timed_commands[2] = 0xed000000;
    timed_commands[3] = FPS_SCISSOR;
    timed_commands[4] = 0xef300000;
    timed_commands[6] = syncs & FPS_SETUP_SYNC ? FPS_PIPE_SYNC : 0;
    for (unsigned i = 0; i < PACED_FILL_COUNT; ++i) {
        if (i >= PACED_FILL_COUNT - fills)
            timed_commands[10 + 6 * i] = 0xf6000000u | ((PACED_WIDTH - 1) << 14) | ((PACED_HEIGHT - 1) << 2);
        timed_commands[12 + 6 * i] = syncs & FPS_DRAW_SYNCS ? FPS_PIPE_SYNC : 0;
    }
    timed_commands[PACED_COMMAND_WORDS - 2] = FPS_FULL_SYNC;
    data_cache_hit_writeback(timed_commands, sizeof timed_commands);
    return fep_command_hash();
}

static FPS_CODE void fps_colors(struct fps_row *row, uint32_t list_hash)
{
    volatile const uint32_t *const pixels = UncachedAddr(timed_pixels);
    volatile const uint32_t *const scanout = UncachedAddr(timed_scanout);
    volatile const uint32_t *const commands = UncachedAddr(timed_commands);
    const uint32_t expected = row->fills ? PACED_PIXEL : FGE_BASELINE;
    uint32_t hash = 2166136261u;
    row->first_bad_word = UINT32_MAX;
    for (unsigned i = 0; i < sizeof timed_pixels / 4; ++i) {
        const uint32_t actual = pixels[i];
        hash = (hash ^ actual) * 16777619u;
        if (actual != expected) {
            if (!row->bad_words) {
                row->first_bad_word = i;
                row->first_bad_value = actual;
            }
            ++row->bad_words;
        }
    }
    row->color_hash = hash;
    for (unsigned i = 0; i < 5; ++i)
        row->io.colors[i] = pixels[fep_color_words[i]];
    row->io.guards[0] = scanout[sizeof timed_scanout / 4 - 1];
    row->io.guards[1] = commands[0];
    row->io.list_hash = fep_command_hash();
    if (row->bad_words || row->io.guards[0] != FEP_GUARD || row->io.guards[1] != FPS_IMAGE ||
        row->io.list_hash != list_hash)
        row->io.failed |= FEP_COLOR;
}

static FPS_CODE bool fps_visit(struct fps_row *row, const struct fps_report *report, uint32_t list_hash)
{
    if (!fep_active_beam()) {
        row->io.failed = FEP_SETUP;
        return false;
    }
    for (unsigned i = 0; i < sizeof timed_pixels / 4; ++i)
        timed_pixels[i] = FGE_BASELINE;
    data_cache_hit_writeback_invalidate(timed_pixels, sizeof timed_pixels);
    if (!fps_prime(row, report)) {
        row->io.failed = FEP_SETUP;
        return false;
    }
    if (!fep_capture(&row->io, report->start, report->end, report->scanout, report->field.hi, false))
        return false;
    fps_colors(row, list_hash);
    return true;
}

static FPS_CODE void fill_pipe_sync(struct accu_result *result)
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

    struct fps_report *const report = &fps_packet;
    memset(report, 0, sizeof *report);
    report->magic = FPS_MAGIC;
    report->version = 1;
    report->count = FPS_VISITS;
    report->stride = sizeof(struct fps_row);
    report->start = PhysicalAddr(timed_commands);
    report->end = report->start + sizeof timed_commands;
    report->color = PhysicalAddr(timed_pixels);
    report->scanout = PhysicalAddr(timed_scanout);
    report->primer = PhysicalAddr(retrace_commands);
    report->primer_end = report->primer + FPS_PRIMER_WORDS * sizeof(uint32_t);
    report->code = (uintptr_t)ACCU_SCRATCH(fill_end_code);
    report->read = report->code + 4 * (accu_fill_end_read - accu_fill_end_pacing);
    report->write = report->code + 4 * (accu_fill_end_write - accu_fill_end_pacing);
    const size_t image_bytes = 4 * (accu_fill_end_pacing_end - accu_fill_end_pacing);
    if (image_bytes > ACCU_fill_end_code_BYTES) {
        report->failed = FEP_SETUP;
        goto done;
    }
    accu_install_code(ACCU_SCRATCH(fill_end_code), accu_fill_end_pacing, image_bytes);
    fps_prepare_primer(report->color);
    fge_seed_scanout((uint32_t *)timed_scanout);
    paced_vi[0] = 0;
    for (unsigned i = 2; i < 14; ++i)
        if (i != 4)
            paced_vi[i] = fep_vi_mode[i];
    paced_vi[1] = report->scanout;
    if (!accu_vi_start_scanout(PACED_VI_CONTROL, 0, 0x03ff0000) ||
        !fep_measure_field(&report->field) || !fep_settled_vi(FEP_STOPPED)) {
        report->failed = FEP_SETUP;
        goto done;
    }
    for (unsigned repeat = 0; repeat < FPS_REPEATS; ++repeat)
        for (unsigned i = 0; i < FPS_FILL_ARMS * FPS_SYNC_ARMS; ++i) {
            const unsigned cell = repeat & 1 ? FPS_FILL_ARMS * FPS_SYNC_ARMS - i - 1 : i;
            const unsigned shape = cell / FPS_SYNC_ARMS;
            const unsigned fills = shape == 2 ? PACED_FILL_COUNT : shape;
            const unsigned syncs = cell % FPS_SYNC_ARMS;
            const uint32_t list_hash = fps_commands(fills, syncs, report->color);
            for (unsigned o = 0; o < 2; ++o) {
                struct fps_row *const row = &report->rows[report->complete++];
                row->io.repeat = repeat;
                row->io.mode = FEP_STOPPED;
                row->io.observer = (o ^ (repeat & 1)) ? FEP_IRQ : FEP_CURRENT;
                row->fills = fills;
                row->syncs = syncs;
                const bool complete = fps_visit(row, report, list_hash);
                report->failed |= row->io.failed;
                if (!complete)
                    goto done;
            }
        }
done:
    data_cache_hit_writeback(report, sizeof *report);
    accu_probe_capture(RDP_VI_FIRST, report, sizeof *report);
    accu_exact(result, report->failed, 0);
}

static FPS_CODE void select_fill_pipe_sync(struct accu_result *result)
{
    if (accu_memory_map_argument() == RDP_VI_FILL_PIPE_SYNC) {
        paced_traces[0].count = 0;
        fill_pipe_sync(result);
    } else {
        select_fill_service_geometry(result);
    }
}
