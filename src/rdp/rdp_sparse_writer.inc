/* Use MCP1's exact CPU image and write apertures with a resident-texture
   list and an independently paced RSP descriptor program. */
#define SPARSE_FN __attribute__((noipa, section(".text.accu64.after_scopes.final.82.rdp_sparse_writer")))
enum { SPARSE_PARKED, SPARSE_FAST, SPARSE_SLOW, SPARSE_MIXED, SPARSE_ARMS };
enum { SPARSE_FAR, SPARSE_Z_MIXED, SPARSE_NOP, SPARSE_DEPTH_KINDS };
enum {
    SPARSE_MAGIC = 0x53575a31, /* SWZ1 */
    SPARSE_WIDTH = 320, SPARSE_HEIGHT = 96, SPARSE_TRIS = 40,
    SPARSE_BYTES = SPARSE_WIDTH * SPARSE_HEIGHT * 2,
    SPARSE_DRAW = 0x500000, SPARSE_PRIMER = 0x503000, SPARSE_COLOR = 0x504000,
    SPARSE_SCAN = 0x518000, SPARSE_WRITER = 0x540000,
    SPARSE_Z_NEAR_DEVICE = 0x550000, SPARSE_Z_OTHER_DEVICE = 0x750000,
    SPARSE_TEX = 0x560000, SPARSE_SOURCE = 0x760400, SPARSE_REPORT = 0x4a0000,
    SPARSE_SCAN_BYTES = SPARSE_WIDTH * 240 * 2,
    SPARSE_WORDS = 176 / 4, SPARSE_SHORT_WORDS = 2, SPARSE_READ_WORDS = 320 / 4,
    SPARSE_WRITER_STEP = 0x100, SPARSE_LONGS = 72, SPARSE_GROUPS = SPARSE_LONGS / 6,
    SPARSE_MAX_DESC = SPARSE_GROUPS * 9, SPARSE_MAX_WRITES = SPARSE_GROUPS * 8,
    SPARSE_FAST_WAIT = 124, SPARSE_SLOW_WAIT = 248,
    SPARSE_ROWS = (2 * 2 + 1) * SPARSE_ARMS,
    SPARSE_DT = 0xfffc, SPARSE_BG = 0x2223, SPARSE_NEAR = 0, SPARSE_PAINT = 0x07c1,
    SPARSE_PAYLOAD = 128, SPARSE_MATCH_SLACK = 8,
};

struct sparse_shape {
    unsigned x, y, width, height;
};

struct sparse_desc {
    uint32_t dram, len, read, delay;
};

struct sparse_sp_state {
    struct bracket ticks;
    uint32_t completed, status, dram, rd_len, wr_len, mi;
};

struct sparse_row {
    uint32_t mode, far_device, depth_kind, failed, requested, longs, shorts, reads;
    uint32_t color, depth, source, writer, origin, horizontal, vertical, control, width, x_scale, y_scale;
    uint32_t ri[2], ai_len, ai_status, command_hash, seed_hash;
    uint32_t color_hash, depth_hash, color_changed, depth_changed, rejected, bad_pixels, bad_payload, guard[4];
    uint32_t sp_ack, sp_pc, sp_irq_at_dp, low_coverage;
    struct sparse_sp_state at_dp, settled;
    struct bracket sp_irq;
    struct mcp_live live;
};

struct sparse_packet {
    uint32_t magic, version, rows, complete, failed, stride;
    uint32_t mode, color, depth[2], scan, scan_hash, commands, texture, texture_hash;
    uint32_t writer, source, code, long_bytes, short_bytes, read_bytes, fast_wait, slow_wait;
    struct sparse_row row[SPARSE_ROWS];
};

extern const uint32_t accu_sparse_writer_program[], accu_sparse_writer_end[];
_Static_assert(sizeof(struct sparse_row) == 1300 && offsetof(struct sparse_row, live) == 232 &&
               offsetof(struct sparse_packet, row) == 92, "SWZ1 packet ABI");
_Static_assert(sizeof(struct sparse_packet) < ACCU_probe_packet_BYTES - 64 &&
               SPARSE_REPORT + sizeof(struct sparse_packet) < SPARSE_DRAW &&
               SPARSE_DRAW + 40 + SPARSE_TRIS * (TRIANGLE_WORDS * 4 + 8) + 8 < SPARSE_PRIMER &&
               SPARSE_PRIMER + 0x400 < SPARSE_COLOR &&
               SPARSE_COLOR + SPARSE_BYTES + 4 < SPARSE_SCAN &&
               SPARSE_SCAN + SPARSE_SCAN_BYTES < SPARSE_WRITER &&
               SPARSE_WRITER + SPARSE_MAX_WRITES * SPARSE_WRITER_STEP < SPARSE_Z_NEAR_DEVICE &&
               SPARSE_Z_NEAR_DEVICE + SPARSE_BYTES + 4 < SPARSE_TEX &&
               SPARSE_Z_OTHER_DEVICE + SPARSE_BYTES + 4 < SPARSE_SOURCE &&
               SPARSE_SOURCE + 320 < ACCU_EXPANSION_FIXTURE_END &&
               SPARSE_RSP_DESC + SPARSE_MAX_DESC * sizeof(struct sparse_desc) <= SPARSE_RSP_WRITE &&
               SPARSE_RSP_WRITE + 176 < SPARSE_RSP_READ &&
               SPARSE_RSP_READ + 320 < 0x1000, "Sparse writer disjoint planes, lists and payload");

static inline void *sparse_cached(uint32_t address)
{
    return (void *)(uintptr_t)(0x80000000u | address);
}

static inline volatile uint32_t *sparse_ram(uint32_t address)
{
    return (void *)(uintptr_t)(0xa0000000u | address);
}

static inline struct sparse_shape sparse_shape(unsigned i)
{
    return (struct sparse_shape){16 + 24 * (i % 10), 4 + 22 * (i / 10),
                                i & 1 ? 12u : 16u, i & 1 ? 18u : 20u};
}

static inline uint16_t sparse_initial(unsigned x, unsigned kind)
{
    return kind == SPARSE_Z_MIXED && (x & 4) ? SPARSE_NEAR : SPARSE_DT;
}

SPARSE_FN static bool sparse_prime(uint32_t depth, unsigned kind)
{
    volatile uint32_t *const color = sparse_ram(SPARSE_COLOR);
    volatile uint32_t *const z = sparse_ram(depth);
    for (unsigned i = 0; i < SPARSE_BYTES / 4; ++i) {
        const uint32_t initial = sparse_initial(2 * i, kind);
        color[i] = clear_color;
        z[i] = initial * 0x10001u;
    }
    color[-1] = z[-1] = color[SPARSE_BYTES / 4] = z[SPARSE_BYTES / 4] = guard;

    /* TMEM stays resident. Set both plane bases before the paced list. */
    uint32_t *const base = sparse_cached(SPARSE_PRIMER);
    uint32_t *p = base;
    command(&p, 0xe7000000, 0);
    command(&p, 0xfe000000, depth);
    command(&p, 0xff100000 | (SPARSE_WIDTH - 1), SPARSE_COLOR);
    command(&p, 0xed000000, (SPARSE_WIDTH * 4 << 12) | (SPARSE_HEIGHT * 4));
    command(&p, 0xfd10001f, SPARSE_TEX);
    command(&p, 0xf5100000, 0x07000000);
    command(&p, 0xe6000000, 0);
    command(&p, 0xf3000000, 0x07000000 | (63 << 12) | 256);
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

SPARSE_FN static void sparse_list(struct sparse_row *r, struct mcp_live *live)
{
    uint32_t *const base = sparse_cached(SPARSE_DRAW);
    uint32_t *p = base;
    const bool nops = r->depth_kind == SPARSE_NOP;
    const uint64_t combiner = RDPQ_COMBINER_TEX_SHADE;
    command(&p, 0xe7000000, 0);
    command(&p, nops ? 0 : 0xfc000000 | ((combiner >> 32) & 0xffffff), nops ? 0 : (uint32_t)combiner);
    command(&p, nops ? 0 : 0xef882c3f, nops ? 0 : 0x00442478);
    command(&p, nops ? 0 : 0xf5101000, nops ? 0 : 0x00080200);
    command(&p, nops ? 0 : 0xf2000000, nops ? 0 : (31 * 4 << 12) | 4);
    for (unsigned i = 0; i < SPARSE_TRIS; ++i) {
        const struct sparse_shape s = sparse_shape(i);
        const uint32_t bottom = (s.y + s.height) * 4;
        const uint32_t draw[TRIANGLE_WORDS] = {
            [0] = 0x0f800000 | bottom, [1] = (bottom << 16) | (s.y * 4),
            [2] = s.x << 16, [4] = s.x << 16, [6] = (s.x + s.width) << 16,
            [7] = 0u - (s.width << 16) / s.height,
            [8] = 0x00ff00ff, [9] = 0x00ff00ff, [25] = 0x40000000, [40] = 0x59000000,
        };
        if (!(i % 8))
            command(&p, 0xe7000000, 0);
        if (nops)
            memset(p, 0, sizeof draw);
        else
            memcpy(p, draw, sizeof draw);
        p += TRIANGLE_WORDS;
    }
    command(&p, 0xe9000000, 0);
    live->from = bus(base);
    live->end = bus(p);
    data_cache_hit_writeback(base, (p - base) * sizeof *p);
    r->command_hash = mcp_hash(UncachedAddr(base), p - base);
}

static inline uint32_t sparse_payload(unsigned i)
{
    return guard ^ (i * 0x10001u);
}

SPARSE_FN static unsigned sparse_plan(unsigned mode, struct sparse_desc slots[SPARSE_MAX_DESC])
{
    const unsigned long_count = mode == SPARSE_SLOW ? SPARSE_LONGS / 2 : SPARSE_LONGS;
    const unsigned delay = mode == SPARSE_SLOW ? SPARSE_SLOW_WAIT : SPARSE_FAST_WAIT;
    unsigned write = 0, slot = 0;
    for (unsigned i = 0; i < long_count; ++i) {
        const unsigned wait = mode == SPARSE_MIXED && i && !(i % 6) ? delay / 4 : delay;
        slots[slot++] = (struct sparse_desc){SPARSE_WRITER + write++ * SPARSE_WRITER_STEP, 175, 0, wait};
        if (mode == SPARSE_MIXED && i % 6 == 5) {
            slots[slot++] = (struct sparse_desc){SPARSE_WRITER + write++ * SPARSE_WRITER_STEP, 7, 0, delay / 4};
            slots[slot++] = (struct sparse_desc){SPARSE_WRITER + write++ * SPARSE_WRITER_STEP, 7, 0, delay / 4};
            slots[slot++] = (struct sparse_desc){SPARSE_SOURCE, 319, 1, delay / 4};
        }
    }
    return slot;
}

SPARSE_FN static unsigned sparse_stage(struct sparse_row *r, struct sparse_desc slots[SPARSE_MAX_DESC])
{
    const unsigned count = sparse_plan(r->mode, slots);
    volatile uint32_t *const local = short_sp_dmem;
    volatile uint32_t *const imem = (void *)(0xa4001000u + SPARSE_RSP_ENTRY);
    for (unsigned i = 0; i < (unsigned)(accu_sparse_writer_end - accu_sparse_writer_program); ++i)
        imem[i] = accu_sparse_writer_program[i];
    for (unsigned i = 0; i < SPARSE_WORDS; ++i)
        local[SPARSE_RSP_WRITE / 4 + i] = sparse_payload(i);
    for (unsigned i = 0; i < SPARSE_READ_WORDS; ++i) {
        sparse_ram(SPARSE_SOURCE)[i] = ~sparse_payload(i);
        local[SPARSE_RSP_READ / 4 + i] = sparse_payload(i);
    }
    sparse_ram(SPARSE_SOURCE)[-1] = sparse_ram(SPARSE_SOURCE)[SPARSE_READ_WORDS] = guard;
    sparse_ram(SPARSE_WRITER)[-1] = sparse_ram(SPARSE_WRITER + SPARSE_MAX_WRITES * SPARSE_WRITER_STEP)[0] = guard;
    local[SPARSE_RSP_WRITE / 4 - 1] = local[SPARSE_RSP_WRITE / 4 + SPARSE_WORDS] = guard;
    local[SPARSE_RSP_READ / 4 - 1] = local[SPARSE_RSP_READ / 4 + SPARSE_READ_WORDS] = guard;
    unsigned long_count = 0, short_count = 0, read_count = 0;
    for (unsigned i = 0; i < count; ++i) {
        const struct sparse_desc *const d = &slots[i];
        volatile uint32_t *const dest = local + SPARSE_RSP_DESC / 4 + i * 4;
        dest[0] = d->dram;
        dest[1] = d->len;
        dest[2] = d->read;
        dest[3] = d->delay;
        if (!d->read) {
            volatile uint32_t *const ram = sparse_ram(d->dram);
            for (unsigned w = 0; w < SPARSE_WRITER_STEP / 4; ++w)
                ram[w] = ~guard;
            long_count += d->len == 175;
            short_count += d->len == 7;
        } else {
            ++read_count;
        }
    }
    r->requested = r->mode == SPARSE_PARKED ? 0 : count;
    r->longs = r->mode == SPARSE_PARKED ? 0 : long_count;
    r->shorts = r->mode == SPARSE_PARKED ? 0 : short_count;
    r->reads = r->mode == SPARSE_PARKED ? 0 : read_count;
    local[SPARSE_RSP_COUNT / 4] = count;
    local[SPARSE_RSP_DONE / 4] = 0;
    *short_sp_pc = SPARSE_RSP_ENTRY;
    *sp_status = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_BROKE |
                 SP_WSTATUS_CLEAR_SSTEP | SP_WSTATUS_SET_INTR_BREAK;
    dma_barrier();
    return count;
}

SPARSE_FN static void sparse_sp_sample(struct sparse_sp_state *s, uint32_t start)
{
    s->ticks.lo = TICKS_READ() - start;
    s->mi = *mi_interrupt;
    s->status = *sp_status;
    s->completed = short_sp_dmem[SPARSE_RSP_DONE / 4];
    s->dram = short_sp_regs[1];
    s->rd_len = short_sp_regs[2];
    s->wr_len = short_sp_regs[3];
    s->ticks.hi = TICKS_READ() - start;
}

SPARSE_FN static void sparse_sp_check(struct sparse_row *r, const struct sparse_desc *slots, unsigned count)
{
    const unsigned completed = r->settled.completed;
    for (unsigned i = 0; i < count; ++i) {
        const struct sparse_desc *const d = &slots[i];
        if (d->read)
            continue;
        const volatile uint32_t *const words = sparse_ram(d->dram);
        const unsigned wrote = i < completed ? (d->len + 1) / 4 : 0;
        for (unsigned w = 0; w < SPARSE_WRITER_STEP / 4; ++w)
            r->bad_payload += words[w] != (w < wrote ? sparse_payload(w) : ~guard);
    }
    const volatile uint32_t *const source = sparse_ram(SPARSE_SOURCE);
    for (unsigned i = 0; i < SPARSE_READ_WORDS; ++i) {
        r->bad_payload += source[i] != ~sparse_payload(i);
        r->bad_payload += short_sp_dmem[SPARSE_RSP_READ / 4 + i] !=
                          (r->reads && completed == r->requested ? ~sparse_payload(i) : sparse_payload(i));
    }
    r->bad_payload += source[-1] != guard || source[SPARSE_READ_WORDS] != guard;
    r->bad_payload += sparse_ram(SPARSE_WRITER)[-1] != guard ||
                      sparse_ram(SPARSE_WRITER + SPARSE_MAX_WRITES * SPARSE_WRITER_STEP)[0] != guard;
    r->bad_payload += short_sp_dmem[SPARSE_RSP_WRITE / 4 - 1] != guard ||
                      short_sp_dmem[SPARSE_RSP_WRITE / 4 + SPARSE_WORDS] != guard ||
                      short_sp_dmem[SPARSE_RSP_READ / 4 - 1] != guard ||
                      short_sp_dmem[SPARSE_RSP_READ / 4 + SPARSE_READ_WORDS] != guard;
    const unsigned state = r->mode == SPARSE_PARKED ? 1 : 3;
    if (r->bad_payload || completed != r->requested || r->at_dp.completed > completed ||
        (r->settled.status & 15u) != state || !!(r->settled.mi & SHORT_SP_INTERRUPT) != !!r->requested ||
        (r->sp_ack & SHORT_SP_INTERRUPT))
        r->failed |= SPARSE_PAYLOAD;
    if (r->requested && (r->sp_pc != SPARSE_RSP_ENTRY + 4 * (accu_sparse_writer_end - accu_sparse_writer_program) ||
                        r->settled.dram != slots[count - 1].dram + slots[count - 1].len + 1u))
        r->failed |= SPARSE_PAYLOAD;
}

SPARSE_FN static void sparse_surfaces(struct sparse_row *r)
{
    const volatile uint16_t *const color = (void *)sparse_ram(r->color);
    const volatile uint16_t *const depth = (void *)sparse_ram(r->depth);
    const bool draw = r->depth_kind != SPARSE_NOP;
    for (unsigned y = 0; y < SPARSE_HEIGHT; ++y) {
        for (unsigned x = 0; x < SPARSE_WIDTH; ++x) {
            const unsigned k = y * SPARSE_WIDTH + x;
            const uint16_t c = color[k], z = depth[k];
            const uint16_t initial = sparse_initial(x, r->depth_kind);
            const bool color_changed = c != SPARSE_BG, depth_changed = z != initial;
            r->color_changed += color_changed;
            r->depth_changed += depth_changed;
            r->low_coverage += color_changed && !(c & 1);
            if (color_changed || depth_changed) {
                const unsigned col = x >= 16 ? (x - 16) / 24 : 10;
                const unsigned row = y >= 4 ? (y - 4) / 22 : 4;
                if (col >= 10 || row >= 4) {
                    ++r->bad_pixels;
                    continue;
                }
                const struct sparse_shape s = sparse_shape(row * 10 + col);
                if (!draw || initial == SPARSE_NEAR || x >= s.x + s.width || y >= s.y + s.height ||
                    (c & 0xfffeu) != (SPARSE_PAINT & 0xfffeu) || !depth_changed)
                    ++r->bad_pixels;
            }
        }
    }
    for (unsigned i = 0; i < SPARSE_TRIS; ++i) {
        const struct sparse_shape s = sparse_shape(i);
        const unsigned left = s.y * SPARSE_WIDTH + s.x;
        if (draw && (color[left + 2] != SPARSE_PAINT || depth[left + 2] == SPARSE_DT))
            ++r->bad_pixels;
        if (r->depth_kind == SPARSE_Z_MIXED) {
            r->rejected += color[left + 6] == SPARSE_BG && depth[left + 6] == SPARSE_NEAR;
        }
    }
    const unsigned expected = r->depth_kind == SPARSE_FAR ? 5920 :
                              r->depth_kind == SPARSE_Z_MIXED ? 3760 : 0;
    if (r->bad_pixels || r->color_changed != expected || r->depth_changed != expected ||
        (r->depth_kind == SPARSE_Z_MIXED && r->rejected != SPARSE_TRIS))
        r->failed |= DRAW;
    r->color_hash = mcp_hash(sparse_ram(r->color), SPARSE_BYTES / 4);
    r->depth_hash = mcp_hash(sparse_ram(r->depth), SPARSE_BYTES / 4);
    r->guard[0] = sparse_ram(r->color)[-1];
    r->guard[1] = sparse_ram(r->color)[SPARSE_BYTES / 4];
    r->guard[2] = sparse_ram(r->depth)[-1];
    r->guard[3] = sparse_ram(r->depth)[SPARSE_BYTES / 4];
    for (unsigned i = 0; i < 4; ++i)
        if (r->guard[i] != guard)
            r->failed |= GUARDS;
}

SPARSE_FN static bool sparse_visit(struct sparse_row *r, const struct sparse_row *reference)
{
    struct mcp_live *const live = (void *)ACCU_SCRATCH(matched_placement_live);
    if (!sparse_prime(r->depth, r->depth_kind)) {
        r->failed |= SETUP;
        return false;
    }
    r->seed_hash = mcp_hash(sparse_ram(r->depth), SPARSE_BYTES / 4);
    memset(live, 0, sizeof *live);
    sparse_list(r, live);
    struct sparse_desc slots[SPARSE_MAX_DESC];
    const unsigned count = sparse_stage(r, slots);
    live->release_cmd = r->requested ? SP_WSTATUS_CLEAR_HALT : SP_WSTATUS_SET_HALT;
    for (unsigned i = 0; i < MCP_OFFERS; ++i)
        live->writes[i].target = reference ? reference->live.writes[i].ticks.lo - MCP_REPLAY_LEAD :
                                          SHORT_SP_FIRST + SHORT_SP_STEP * i;
    r->origin = vi[1];
    r->horizontal = vi[9];
    r->vertical = vi[10];
    r->control = vi[0];
    r->width = vi[2];
    r->x_scale = vi[12];
    r->y_scale = vi[13];
    r->ai_len = ai[1];
    r->ai_status = ai[3];
    r->ri[0] = mcp_ri();
    if (!short_row_wait_line(ROW_PHASE - 2)) {
        r->failed |= SETUP;
        return false;
    }
    inflight = true;
    void (*const clock)(struct mcp_live *) = (void *)ACCU_SCRATCH(matched_placement_code);
    clock(live);
    sparse_sp_sample(&r->at_dp, live->epoch);
    r->sp_irq_at_dp = r->at_dp.mi & SHORT_SP_INTERRUPT;
    if (r->requested) {
        const uint32_t start = live->epoch;
        r->sp_irq.lo = r->sp_irq_at_dp ? live->release.lo : r->at_dp.ticks.lo;
        do {
            const uint32_t before = TICKS_READ() - start;
            if (*mi_interrupt & SHORT_SP_INTERRUPT) {
                r->sp_irq.hi = TICKS_READ() - start;
                break;
            }
            r->sp_irq.lo = before;
        } while (TICKS_READ() - start < END_LIMIT);
    }
    sparse_sp_sample(&r->settled, live->epoch);
    r->sp_pc = *short_sp_pc;
    *sp_status = SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_BROKE;
    dma_barrier();
    r->sp_ack = *mi_interrupt;
    r->ri[1] = mcp_ri();
    r->live = *live;
    const bool complete = live->fetched.hi && live->irq.hi && live->terminal.end == live->end &&
        live->terminal.current == live->end && !(live->terminal.status & (DPC_BUSY | FREEZE)) &&
        (live->terminal.mi & MI_DP) && !(live->ack & MI_DP);
    inflight = !complete;
    if (!complete)
        r->failed |= COMPLETION;
    if ((live->beam_open & 0x3feu) != ROW_PHASE || r->horizontal != ROW_VISIBLE_H ||
        r->origin != SPARSE_SCAN || r->width != SPARSE_WIDTH || r->ai_len || (r->ai_status & 0xc0000000u))
        r->failed |= SETUP;
    for (unsigned i = 0; i < MCP_OFFERS; ++i) {
        const struct mcp_write *const w = &live->writes[i];
        const struct bracket prior = reference ? reference->live.writes[i].ticks :
                                                (struct bracket){w->target, w->target};
        const unsigned slack = reference ? SPARSE_MATCH_SLACK : ROW_ACTIVE_JITTER;
        if (!w->ticks.hi || w->ticks.lo > prior.hi + slack || prior.lo > w->ticks.hi + slack)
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
    sparse_sp_check(r, slots, count);
    if (complete)
        sparse_surfaces(r);
    return complete && (r->settled.status & SHORT_SP_HALTED) == SP_STATUS_HALTED;
}

SPARSE_FN static void sparse_writer_scope(struct accu_result *result)
{
    struct sparse_packet *const p = accu_expansion_workspace(SPARSE_REPORT, sizeof *p);
    if (!p || get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!idle(result) || !accu_probe_claim_rdp_sp_video(result))
        return;
    inflight = false;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    memset(p, 0, sizeof *p);
    p->magic = SPARSE_MAGIC;
    p->version = 1;
    p->rows = SPARSE_ROWS;
    p->stride = sizeof p->row[0];
    p->mode = 0x00442478;
    p->color = SPARSE_COLOR;
    p->depth[0] = SPARSE_Z_NEAR_DEVICE;
    p->depth[1] = SPARSE_Z_OTHER_DEVICE;
    p->scan = SPARSE_SCAN;
    p->commands = SPARSE_DRAW;
    p->texture = SPARSE_TEX;
    p->writer = SPARSE_WRITER;
    p->source = SPARSE_SOURCE;
    p->code = bus(ACCU_SCRATCH(matched_placement_code));
    p->long_bytes = 176;
    p->short_bytes = 8;
    p->read_bytes = 320;
    p->fast_wait = SPARSE_FAST_WAIT;
    p->slow_wait = SPARSE_SLOW_WAIT;
    data_cache_hit_writeback_invalidate(sparse_cached(SPARSE_COLOR - 16), SPARSE_BYTES + 32);
    data_cache_hit_writeback_invalidate(sparse_cached(SPARSE_Z_NEAR_DEVICE - 16), SPARSE_BYTES + 32);
    data_cache_hit_writeback_invalidate(sparse_cached(SPARSE_Z_OTHER_DEVICE - 16), SPARSE_BYTES + 32);
    for (unsigned i = 0; i < SPARSE_SCAN_BYTES / 4; ++i)
        sparse_ram(SPARSE_SCAN)[i] = 0x18231823;
    for (unsigned i = 0; i < 1024; ++i)
        sparse_ram(SPARSE_TEX)[i] = paint[0];
    dma_barrier();
    p->scan_hash = mcp_hash(sparse_ram(SPARSE_SCAN), SPARSE_SCAN_BYTES / 4);
    p->texture_hash = mcp_hash(sparse_ram(SPARSE_TEX), 1024);
    accu_install_code(ACCU_SCRATCH(matched_placement_code), accu_matched_placement_image, MCP_CODE_BYTES);
    if (!short_row_video(SPARSE_SCAN, true)) {
        p->failed |= SETUP;
        goto done;
    }
    static const unsigned visits[] = {SPARSE_FAST, SPARSE_PARKED, SPARSE_SLOW, SPARSE_MIXED};
    uint32_t color_hash[SPARSE_DEPTH_KINDS] = {0}, depth_hash[SPARSE_DEPTH_KINDS] = {0};
    for (unsigned kind = 0; kind < SPARSE_DEPTH_KINDS; ++kind)
        for (unsigned region = 0; region < (kind == SPARSE_NOP ? 1u : 2u); ++region) {
            const unsigned split = 1u - region;
            const struct sparse_row *const ref = &p->row[p->complete];
            for (unsigned v = 0; v < SPARSE_ARMS; ++v) {
                struct sparse_row *const r = &p->row[p->complete++];
                r->mode = visits[v];
                r->far_device = split;
                r->depth_kind = kind;
                r->color = SPARSE_COLOR;
                r->depth = p->depth[split];
                r->source = SPARSE_SOURCE;
                r->writer = SPARSE_WRITER;
                const bool complete = sparse_visit(r, v ? ref : NULL);
                if (!color_hash[kind]) {
                    color_hash[kind] = r->color_hash;
                    depth_hash[kind] = r->depth_hash;
                }
                if (r->color_hash != color_hash[kind] || r->depth_hash != depth_hash[kind])
                    r->failed |= DRAW;
                if (r->command_hash != ref->command_hash || r->seed_hash != ref->seed_hash)
                    r->failed |= GUARDS;
                p->failed |= r->failed;
                if (!complete)
                    goto done;
            }
            const struct sparse_row *const parked = ref + 1;
            for (unsigned v = 0; v < SPARSE_ARMS; ++v) {
                struct sparse_row *const r = &p->row[p->complete - SPARSE_ARMS + v];
                for (unsigned i = 0; i < MCP_OFFERS; ++i) {
                    const struct bracket a = r->live.writes[i].ticks, b = parked->live.writes[i].ticks;
                    if (a.lo > b.hi + SPARSE_MATCH_SLACK || b.lo > a.hi + SPARSE_MATCH_SLACK)
                        r->failed |= SCHEDULE;
                }
                p->failed |= r->failed;
            }
        }
done:
    if (inflight) {
        dpc[DPC_STATUS] = 0x20;
        dma_barrier();
    }
    if (mcp_hash(sparse_ram(SPARSE_SCAN), SPARSE_SCAN_BYTES / 4) != p->scan_hash ||
        mcp_hash(sparse_ram(SPARSE_TEX), 1024) != p->texture_hash)
        p->failed |= GUARDS;
    accu_probe_capture(RDP_SHORT_ROWS_ID, p, offsetof(struct sparse_packet, row) + p->complete * sizeof p->row[0]);
    accu_exact(result, p->failed | (p->complete != SPARSE_ROWS ? SETUP : 0), 0);
}

#undef SPARSE_FN
