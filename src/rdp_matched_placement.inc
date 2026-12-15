/* On-demand #1156 color/depth placement. The long list inherits the
   original primer, 0F coefficients, texture bytes and 64 END schedule. */
#define MCP_FN __attribute__((noipa, section(".text.accu64.after_scopes.final.80.matched_placement")))
enum {
    MCP_MAGIC = 0x4d435031, MCP_REPORT = 0x4a0000, MCP_DEVICE = 0x200000,
    MCP_REPLAY_LEAD = 4,
    MCP_LAYOUTS = 4, MCP_BEAMS = 2, MCP_SOURCES = 2, MCP_VISITS = 4,
    MCP_ROWS = MCP_LAYOUTS * MCP_BEAMS * MCP_SOURCES * MCP_VISITS * 2,
};
enum { MCP_TRANSPORT, MCP_COLOR, MCP_DEPTH, MCP_NOP };

struct mcp_write {
    uint32_t target;
    struct bracket ticks;
};

struct mcp_sp_sample {
    struct bracket ticks;
    uint32_t status, dram, rd_len;
};

struct mcp_live {
    uint32_t from, end, release_cmd, marker_address, marker_clear, epoch, beam_open;
    struct bracket start, release;
    struct mcp_sp_sample sp[2];
    struct mcp_write writes[MCP_OFFERS];
    struct sample dpc[3][2];
    struct bracket last_old, first_new;
    uint32_t marker_value, marker_reads;
    struct bracket fetched, irq;
    struct sample terminal;
    uint32_t ack, beam_close;
};

struct mcp_row {
    uint32_t layout, visible, source_kind, observer, active, failed;
    uint32_t color, depth, source, origin, horizontal, vertical, control, x_scale, y_scale;
    uint32_t ri[2], ai_len, ai_status, command_hash;
    uint32_t color_hash, depth_hash, pixels[2][2], guards[2][2];
    struct row_progress settled;
    uint32_t pc, rd_len, wr_len, raw_sp, ack_sp;
    struct mcp_live live;
    struct row_progress at_dp;
};

struct mcp_packet {
    uint32_t magic, version, count, complete, failed, stride;
    uint32_t plane_bytes, device_bytes, texture, texture_hash, code, live;
    struct mcp_row rows[MCP_ROWS];
};

extern const uint32_t accu_matched_placement_image[MCP_CODE_BYTES / 4];
ACCU_SCRATCH_CHECK(matched_placement_code, MCP_CODE_BYTES, 32);
ACCU_SCRATCH_CHECK(matched_placement_live, sizeof(struct mcp_live), 16);
ACCU_SCRATCH_BEFORE(paced_scanout, matched_placement_code);
ACCU_SCRATCH_BEFORE(matched_placement_code, matched_placement_live);
ACCU_SCRATCH_BEFORE(matched_placement_live, opaque_workspace);
_Static_assert(sizeof(struct mcp_packet) <= ACCU_probe_packet_BYTES - 64, "MCP1 fits the cold mailbox");
_Static_assert(MCP_REPORT >= 0x480000 + (SURFACE_WORDS + 1) * 4 &&
               MCP_REPORT + sizeof(struct mcp_packet) <= ACCU_EXPANSION_FIXTURE_END, "MCP1 private report range");
_Static_assert(MCP_OFFERS == SHORT_SP_OFFERS && MCP_INITIAL_END == SHORT_SP_PROLOGUE &&
               MCP_END_STRIDE == SHORT_SP_STRIDE && MCP_BEAM_LINE == ROW_PHASE,
               "MCP1 inherits the short-row launch and END schedule");
_Static_assert(offsetof(struct mcp_live, sp) == MCP_SP &&
               offsetof(struct mcp_live, writes) == MCP_WRITES &&
               offsetof(struct mcp_live, dpc) == MCP_CUTS &&
               offsetof(struct mcp_live, last_old) == MCP_MARKER &&
               offsetof(struct mcp_live, fetched) == MCP_CURRENT &&
               offsetof(struct mcp_live, terminal) == MCP_TERMINAL &&
               offsetof(struct mcp_live, beam_close) == MCP_BEAM_CLOSE, "MCP1 assembly ABI");

static inline uint32_t mcp_hash(volatile const uint32_t *word, unsigned count)
{
    uint32_t hash = 2166136261u;
    for (unsigned i = 0; i < count; ++i)
        hash = (hash ^ word[i]) * 16777619u;
    return hash;
}

MCP_FN static bool mcp_prime(uint32_t color, uint32_t depth)
{
    uint32_t *const base = area(COMMANDS);
    uint32_t *p = base;
    command(&p, 0xe7000000, 0);
    command(&p, 0xed000000, (WIDTH * 4 << 12) | (HEIGHT * 4));
    command(&p, 0xef300000, 0);
    command(&p, 0xfe000000, depth);
    command(&p, 0xff100000 | (WIDTH - 1), depth);
    command(&p, 0xf7000000, clear_depth);
    command(&p, 0xf6000000 | ((WIDTH - 1) * 4 << 12) | ((HEIGHT - 1) * 4), 0);
    command(&p, 0xe7000000, 0);
    command(&p, 0xff100000 | (WIDTH - 1), color);
    command(&p, 0xf7000000, clear_color);
    command(&p, 0xf6000000 | ((WIDTH - 1) * 4 << 12) | ((HEIGHT - 1) * 4), 0);
    command(&p, 0xe9000000, 0);
    data_cache_hit_writeback(base, (p - base) * sizeof *p);
    dpc[DPC_START] = bus(base);
    dma_barrier();
    inflight = true;
    dpc[DPC_END] = bus(p);
    dma_barrier();
    if (!accu_rdp_wait_dp())
        return false;
    *mi_mode = CLEAR_DP;
    dma_barrier();
    inflight = false;
    return dpc[DPC_CURRENT] == bus(p) && !(*mi_interrupt & MI_DP) && !(dpc[DPC_STATUS] & DPC_BUSY);
}

MCP_FN static uint32_t mcp_list(bool nops)
{
    uint32_t ends[OFFERS];
    build_group_list(ends, false, ORIGINAL, SHORT_SP_GROUPS, false);
    uint32_t *const base = area(COMMANDS);
    const uint32_t end = ends[SHORT_SP_GROUPS + 1];
    if (nops) {
        /* Keep every offer offset and PipeSync/FullSync slot. Coefficient
           words, setup, uploads and triangles become complete NOP qwords. */
        const unsigned words = (end - bus(base)) / sizeof *base;
        const unsigned group_words = 10 + GROUP_DRAWS * TRIANGLE_WORDS;
        for (unsigned i = 2; i < words - 2; i += 2) {
            if (i < 10 || (i - 10) % group_words) {
                base[i] = 0;
                base[i + 1] = 0;
            }
        }
        data_cache_hit_writeback(base, end - bus(base));
    }
    return end;
}

static inline uint32_t mcp_ri(void)
{
    return refresh_read(0xa4700010u);
}

MCP_FN static void mcp_check_surfaces(struct mcp_row *r, volatile const uint32_t *color,
                                     volatile const uint32_t *depth)
{
    const bool nops = r->observer == MCP_NOP;
    const unsigned marker[] = { (Y_TOP * WIDTH + X + 8) / 2, (Y_BOTTOM * WIDTH + X + 8) / 2 };
    for (unsigned i = 0; i < 2; ++i) {
        r->pixels[0][i] = color[marker[i]];
        r->pixels[1][i] = depth[marker[i]];
        if (r->pixels[0][i] != (nops ? clear_color : paint[i]) ||
            (r->pixels[1][i] & 0xfffcfffcu) != (nops ? clear_depth : 0x10801080u))
            r->failed |= DRAW;
    }
    r->guards[0][0] = color[0];
    r->guards[1][0] = depth[0];
    r->guards[0][1] = color[SURFACE_WORDS];
    r->guards[1][1] = depth[SURFACE_WORDS];
    if (r->guards[0][0] != clear_color || r->guards[1][0] != clear_depth ||
        r->guards[0][1] != guard || r->guards[1][1] != guard)
        r->failed |= GUARDS;
    r->color_hash = surface_hash(color);
    r->depth_hash = surface_hash(depth);
    const uint32_t expected_color = nops ? 0x9e4901c5 : 0x438d4965;
    const uint32_t expected_depth = nops ? 0x80a09dc5 : 0x16f0eec5;
    if (r->color_hash != expected_color || r->depth_hash != expected_depth)
        r->failed |= DRAW;
    if (r->observer == MCP_COLOR || r->observer == MCP_DEPTH) {
        const unsigned index = r->observer == MCP_DEPTH;
        const uint32_t value = r->live.marker_value;
        if (!r->live.first_new.hi || !r->live.marker_reads ||
            (index ? ((value & 0xfffcfffcu) == clear_depth) : value != paint[0]))
            r->failed |= DRAW;
    }
}

MCP_FN static bool mcp_prime_cursor(volatile uint32_t *source, uint32_t address)
{
    /* Programmed address and public cursor are separate. Retire a bounded
       transfer to seed the public cursor before installing the payload. */
    volatile const uint32_t *const local = short_sp_dmem + RSP_STARTUP_DATA / 4;
    source[-4] = guard;
    source[-3] = ~guard;
    short_sp_regs[0] = RSP_STARTUP_DATA;
    short_sp_regs[1] = address - 16;
    dma_barrier();
    short_sp_regs[2] = 7;
    dma_barrier();
    const uint32_t start = TICKS_READ();
    do {
        if (!(*sp_status & (SP_STATUS_DMA_BUSY | SP_STATUS_DMA_FULL)) &&
            short_sp_regs[1] == address - 8)
            return local[0] == guard && local[1] == ~guard;
    } while (TICKS_READ() - start < END_LIMIT);
    return false;
}

MCP_FN static bool mcp_measure(struct mcp_row *r, const struct mcp_row *learned)
{
    struct mcp_live *const live = (void *)ACCU_SCRATCH(matched_placement_live);
    volatile uint32_t *const color = (void *)(uintptr_t)(0xa0000000u | r->color);
    volatile uint32_t *const depth = (void *)(uintptr_t)(0xa0000000u | r->depth);
    volatile uint32_t *const source = UncachedAddr(area(SHORT_SP_SOURCE +
                                             (r->source_kind == ROW_SEAM ? 0x700 : 0x400)));
    r->source = bus((const void *)source);
    if (!mcp_prime(r->color, r->depth)) {
        r->failed = SETUP;
        return false;
    }
    color[SURFACE_WORDS] = depth[SURFACE_WORDS] = guard;
    memset(live, 0, sizeof *live);
    live->end = mcp_list(r->observer == MCP_NOP);
    live->from = bus(area(COMMANDS));
    live->release_cmd = r->active ? SP_WSTATUS_CLEAR_HALT : SP_WSTATUS_SET_HALT;
    const unsigned marker = (Y_TOP * WIDTH + X + 8) / 2;
    if (r->observer == MCP_COLOR) {
        live->marker_address = (uintptr_t)&color[marker];
        live->marker_clear = clear_color;
    } else if (r->observer == MCP_DEPTH) {
        live->marker_address = (uintptr_t)&depth[marker];
        live->marker_clear = clear_depth;
    }
    /* The recorded active opening already includes the wait loop and
       timestamp latency. Advance the replay gate, then check actual writes. */
    for (unsigned i = 0; i < MCP_OFFERS; ++i)
        live->writes[i].target = learned ? learned->live.writes[i].ticks.lo - MCP_REPLAY_LEAD :
                                         SHORT_SP_FIRST + SHORT_SP_STEP * i;
    r->command_hash = mcp_hash(UncachedAddr(area(COMMANDS)), (live->end - live->from) / 4);
    if (!mcp_prime_cursor(source, r->source)) {
        r->failed = SETUP | SHORT_SP_PAYLOAD;
        return false;
    }
    stage_short_row(r->source_kind, r->source, source);
    r->origin = vi[1];
    r->horizontal = vi[9];
    r->vertical = vi[10];
    r->control = vi[0];
    r->x_scale = vi[12];
    r->y_scale = vi[13];
    r->ai_len = ai[1];
    r->ai_status = ai[3];
    r->ri[0] = mcp_ri();
    if (!short_row_wait_line(ROW_PHASE - 2)) {
        r->failed = SETUP;
        return false;
    }
    inflight = true;
    void (*const clock)(struct mcp_live *) = (void *)ACCU_SCRATCH(matched_placement_code);
    clock(live);
    r->ri[1] = mcp_ri();
    if (live->irq.hi)
        sample_short_row(&r->at_dp, live->epoch);
    r->live = *live;

    const struct sample *const s = &r->live.terminal;
    const bool complete = live->fetched.hi && live->irq.hi && s->end == live->end && s->current == live->end &&
                          !(s->status & (DPC_BUSY | FREEZE)) && (s->mi & MI_DP) && !(live->ack & MI_DP);
    if (!complete)
        r->failed |= COMPLETION;
    inflight = !complete;

    if ((live->beam_open & 0x3feu) != ROW_PHASE || r->ai_len || (r->ai_status & 0x80000000u) ||
        r->horizontal != (r->visible ? ROW_VISIBLE_H : 0))
        r->failed |= SETUP;
    for (unsigned i = 0; i < MCP_OFFERS; ++i) {
        const struct mcp_write *const w = &live->writes[i];
        const struct bracket reference = learned ? learned->live.writes[i].ticks :
                                                   (struct bracket){w->target, w->target};
        const unsigned slack = learned ? ROW_MATCH_SLACK : ROW_ACTIVE_JITTER;
        if (!w->ticks.hi || w->ticks.lo > reference.hi + slack || reference.lo > w->ticks.hi + slack)
            r->failed |= SCHEDULE;
    }
    for (unsigned i = 0; i < 3; ++i) {
        const struct sample *const after = &live->dpc[i][1];
        const uint32_t end = i == 2 ? live->end : live->from + SHORT_SP_PROLOGUE + SHORT_SP_STRIDE * (32 * i);
        if (after->end != end || after->current < live->from || after->current > end ||
            ((live->dpc[i][0].status | after->status) & FREEZE) ||
            (live->dpc[i][0].mi & MI_DP) || (i != 2 && (after->mi & MI_DP)))
            r->failed |= REGISTER_STATE;
    }

    while ((*sp_status & SHORT_SP_HALTED) != SP_STATUS_HALTED && TICKS_READ() - live->epoch < END_LIMIT) {}
    sample_short_row(&r->settled, live->epoch);
    r->pc = *short_sp_pc;
    r->raw_sp = *mi_interrupt;
    r->rd_len = short_sp_regs[2];
    r->wr_len = short_sp_regs[3];
    *sp_status = SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_BROKE;
    dma_barrier();
    r->ack_sp = *mi_interrupt;

    const struct row_progress *const done = &r->settled;
    if (!short_row_payload(source, r->source_kind, r->active) || (r->ack_sp & SHORT_SP_INTERRUPT))
        r->failed |= SHORT_SP_PAYLOAD;
    if (r->active) {
        if (done->remaining || (done->status & 15u) != 3 || !(r->raw_sp & SHORT_SP_INTERRUPT) ||
            r->pc != RSP_STARTUP_IMEM + 4 * (accu_short_row_end - accu_short_row_begin) ||
            done->mem != RSP_STARTUP_DATA + RDP_MAPPED_READ_BYTES ||
            done->dram[0] != r->source + RDP_MAPPED_READ_BYTES || done->dram[1] != done->dram[0] ||
            r->rd_len != 0xff8 || r->wr_len != 0xff8)
            r->failed |= SHORT_SP_PAYLOAD;
    } else if (done->remaining != ROW_ROUNDS || done->dram[0] != r->source - 8 ||
               (done->status & 15u) != 1 || (r->raw_sp & SHORT_SP_INTERRUPT)) {
        r->failed |= SHORT_SP_PAYLOAD;
    }
    if (complete)
        mcp_check_surfaces(r, color, depth);
    return complete && (done->status & SHORT_SP_HALTED) == SP_STATUS_HALTED;
}

MCP_FN static void matched_placement_scope(struct accu_result *result)
{
    const unsigned plane_bytes = SURFACE_WORDS * 4;
    const uint32_t base_color = bus(area(COLOR));
    const uint32_t base_depth = bus(area(DEPTH));
    struct mcp_packet *const p = accu_expansion_workspace(MCP_REPORT, sizeof *p);
    void *const moved_color = accu_expansion_workspace(base_color + MCP_DEVICE, plane_bytes + 4);
    void *const moved_depth = accu_expansion_workspace(base_depth + MCP_DEVICE, plane_bytes + 4);
    if (!p || !moved_color || !moved_depth || get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!idle(result) || !prepare(result) || !accu_overlap_sp_claim(result))
        return;
    for (unsigned i = 0; i < 14; ++i)
        row_saved_vi[i] = vi[i];
    accu_on_cleanup(restore_short_rows);
    accu_install_code(ACCU_SCRATCH(matched_placement_code), accu_matched_placement_image, MCP_CODE_BYTES);
    memset(p, 0, sizeof *p);
    p->magic = MCP_MAGIC;
    p->version = 1;
    p->count = MCP_ROWS;
    p->stride = sizeof p->rows[0];
    p->plane_bytes = plane_bytes;
    p->device_bytes = MCP_DEVICE;
    p->texture = bus(area(TEXTURE));
    p->texture_hash = mcp_hash(UncachedAddr(area(TEXTURE)), 2 * TEX_BANK_WORDS);
    p->code = bus(ACCU_SCRATCH(matched_placement_code));
    p->live = bus(ACCU_SCRATCH(matched_placement_live));
    if (!accu_rsp_dma_work_prepare(accu_short_row_begin, accu_short_row_end - accu_short_row_begin)) {
        p->failed |= SETUP;
        goto done;
    }
    data_cache_hit_writeback_invalidate(moved_color, plane_bytes + 4);
    data_cache_hit_writeback_invalidate(moved_depth, plane_bytes + 4);
    struct dmem_bw_video video;
    accu_dmem_bw_video(&video, true, false);
    uint32_t stream_hash[2] = {0, 0};
    for (unsigned v = 0; v < MCP_BEAMS; ++v) {
        if (!short_row_video(video.scanout, v)) {
            p->failed |= SETUP;
            goto done;
        }
        for (unsigned l = 0; l < MCP_LAYOUTS; ++l) {
            const unsigned layout = v ? MCP_LAYOUTS - 1 - l : l;
            for (unsigned s = 0; s < MCP_SOURCES; ++s) {
                for (unsigned tap = 0; tap < MCP_VISITS; ++tap) {
                    const unsigned source = s ^ (l & 1u);
                    const unsigned observer = tap ^ (v ? 3u : 0u);
                    struct mcp_row *const active = &p->rows[p->complete];
                    for (unsigned a = 0; a < 2; ++a) {
                        struct mcp_row *const r = &p->rows[p->complete++];
                        r->layout = layout;
                        r->visible = v;
                        r->source_kind = source;
                        r->observer = observer;
                        r->active = !a;
                        r->color = base_color + ((layout & 1) ? MCP_DEVICE : 0);
                        r->depth = base_depth + ((layout & 2) ? MCP_DEVICE : 0);
                        const bool complete = mcp_measure(r, a ? active : NULL);
                        const bool nops = observer == MCP_NOP;
                        if (!stream_hash[nops])
                            stream_hash[nops] = r->command_hash;
                        if (r->command_hash != stream_hash[nops])
                            r->failed |= GUARDS;
                        p->failed |= r->failed;
                        if (!complete)
                            goto done;
                    }
                }
            }
        }
    }
done:
    accu_probe_capture(RDP_SHORT_ROWS_ID, p, offsetof(struct mcp_packet, rows) + p->complete * sizeof p->rows[0]);
    accu_exact(result, p->failed | (p->complete != MCP_ROWS ? SETUP : 0), 0);
}

#undef MCP_FN
