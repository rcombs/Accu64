#define DENSE_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.88.dense_fill")))

enum {
    DENSE_MAGIC = 0x44464331, /* DFC1 */
    DENSE_MODES = PRESS_D_DIRTY + 1,
    DENSE_TRACED = DENSE_MODES * 2 * 2 * 2,
    DENSE_ARMS = DENSE_TRACED + 2 * 2 * 2,
    DENSE_ROWS = PRESS_VISITS * DENSE_ARMS,
};

struct dense_sample {
    uint32_t start, end, i0, i1, d0, d1, sink, step, dirty;
    uint32_t saved[2], pre_tags[2], post_tags[2], backing_before[2], backing_after[2];
    uint32_t previous, beam, edge_lo, edge_hi, offer_lo, offer_hi, first_gate;
    uint32_t first_open, first_close, last_open, last_close, work, data_or, sum, peak;
    uint32_t gate_peak, gate_misses;
    uint32_t cut[PRESS_SNAPSHOT_BYTES / 4], last_i, last_d, start_gate, gate_first, gate_last;
    uint32_t reserved[4];
    uint32_t trace[DF_SLOTS][2];
};

struct dense_row {
    uint32_t visit, mode, shape, traced, cadence, h_start, errors;
    uint32_t command_hash, color_hash, depth_hash, color_touched, depth_touched, guards;
    uint32_t ri_before, ri_after, sp_before, sp_after;
    uint32_t settled_start, settled_end, settled_current, settled_status, pending, ack;
    uint32_t vi_control, vi_origin, vi_width, vi_h, vi_v, vi_x, vi_y;
    struct dense_sample sample;
};

struct dense_packet {
    uint32_t magic, version, completed, errors, count, stride;
    uint32_t sampler, live, sink, cpu, command, color, depth, texture, scan;
    uint32_t launch, age, beam, slots, i_alias, d_line, d_alias;
    struct dense_row rows[DENSE_ROWS];
};

#define dense_report (*(struct dense_packet *)ACCU_SCRATCH(probe_packet))
#define dense_live (*(struct dense_sample *)ACCU_SCRATCH(dense_fill_live))

extern const uint32_t accu_rdp_dense_fill_image[], accu_rdp_dense_fill_store[], accu_rdp_dense_fill_trace[];

ACCU_SCRATCH_CHECK(dense_fill_live, DF_LIVE_BYTES, 16);
ACCU_SCRATCH_BEFORE(cache_pressure_sink, dense_fill_live);
ACCU_SCRATCH_BEFORE(dense_fill_live, probe_packet);
_Static_assert(DF_CODE_BYTES <= ACCU_cache_pressure_code_BYTES &&
               ((ACCU_SCRATCH_BASE + DF_LIVE_OFFSET) & 0x1fff) + DF_LIVE_BYTES <= 0x800 &&
               ((ACCU_SCRATCH_BASE + PRESS_SINK_OFFSET) & 0x1fff) >= DF_LIVE_BYTES &&
               sizeof(struct dense_sample) == DF_LIVE_BYTES &&
               offsetof(struct dense_sample, pre_tags) == DF_TAG_PRE &&
               offsetof(struct dense_sample, edge_lo) == DF_EDGE + 8 &&
               offsetof(struct dense_sample, cut) == DF_CUT &&
               offsetof(struct dense_sample, gate_last) == DF_GATE_LAST &&
               offsetof(struct dense_sample, trace) == DF_TRACE &&
               sizeof dense_report + 64 <= ACCU_probe_packet_BYTES,
               "DFC1 fixed code, demand, tag and trace placement");

static DENSE_CODE void dense_install(bool dirty, bool traced)
{
    void *const entry = ACCU_SCRATCH(cache_pressure_code);
    accu_install_code(entry, accu_rdp_dense_fill_image, DF_CODE_BYTES);
    volatile uint32_t *const code = UncachedAddr(entry);
    if (dirty)
        code[((uintptr_t)accu_rdp_dense_fill_store - (uintptr_t)accu_rdp_dense_fill_image) / 4] = accu_cache_pressure_dirty_store[0];
    if (!traced) {
        const size_t trace = ((uintptr_t)accu_rdp_dense_fill_trace - (uintptr_t)accu_rdp_dense_fill_image) / 4;
        code[trace] = 0;
        code[trace + 1] = 0;
    }
    fence();
    inst_cache_hit_invalidate(entry, DF_CODE_BYTES);
}

static DENSE_CODE void dense_check_trace(struct dense_row *r)
{
    const struct dense_sample *const s = &r->sample;
    unsigned total = 0, peak = 0, gate_peak = 0, misses = 0;
    unsigned first = UINT32_MAX, last = UINT32_MAX;
    if (s->work != DF_SLOTS || s->data_or ||
        s->first_open - s->first_gate >= 32 || s->first_close - s->first_open == 0 ||
        s->last_close - s->first_open >= 32768u)
        r->errors |= BAD_DMA;
    if (!r->traced)
        return;
    for (unsigned i = 0; i < DF_SLOTS; ++i) {
        const uint32_t open = s->trace[i][0], close = s->trace[i][1];
        const unsigned span = close - open, delay = open - (s->first_gate + i * s->step);
        if (!span || span > 32767 || delay > 32767 || (i && open - s->trace[i - 1][1] > 32767))
            r->errors |= BAD_PHASE;
        total += span;
        if (span > peak)
            peak = span;
        if (delay > gate_peak)
            gate_peak = delay;
        if (delay >= s->step) {
            if (!misses++)
                first = i;
            last = i;
        }
    }
    if (total != s->sum || peak != s->peak || misses != s->gate_misses ||
        gate_peak != s->gate_peak || first != s->gate_first || last != s->gate_last ||
        s->first_open != s->trace[0][0] || s->first_close != s->trace[0][1] ||
        s->last_open != s->trace[DF_SLOTS - 1][0] || s->last_close != s->trace[DF_SLOTS - 1][1])
        r->errors |= BAD_DMA;
}

static DENSE_CODE void dense_check_cache(struct dense_row *r)
{
    const struct dense_sample *const s = &r->sample;
    const uint32_t last_i = PhysicalAddr((void *)(uintptr_t)s->i1);
    const uint32_t last_d = PhysicalAddr((void *)(uintptr_t)s->d1);
    /* The even request count ends on the same aliases used to seed the tags. */
    const uint32_t itag = ((last_i >> 4) & 0xffffff00) | 0x80;
    const uint32_t dtag = ((last_d >> 4) & 0xffffff00) | 0xc0;
    if (s->last_i != s->i1 || s->last_d != s->d1 ||
        (s->pre_tags[0] & 0xffffffc0) != itag || (s->post_tags[0] & 0xffffffc0) != itag ||
        (s->pre_tags[1] & 0xffffffc0) != dtag || (s->post_tags[1] & 0xffffffc0) != dtag)
        r->errors |= PRESS_BAD_TAG;
    for (unsigned i = 0; i < 2; ++i) {
        volatile const uint32_t *const ram =
            UncachedAddr(pressure_ram(PRESS_CPU + PRESS_D_LINE + i * PRESS_D_ALIAS));
        const uint32_t after = s->dirty ? DF_SLOTS - 1 + i : PRESS_BACKING;
        const uint32_t before = s->dirty && i ? after - 2 : after;
        if (s->backing_before[i] != before || s->backing_after[i] != after ||
            ram[0] != PRESS_DATA || ram[1] != after ||
            ram[2] != PRESS_D_GUARD_0 || ram[3] != PRESS_D_GUARD_1)
            r->errors |= PRESS_BAD_BACKING;
    }
}

static DENSE_CODE bool dense_wait_dp(uint32_t start)
{
    /* A full CRP1 wide list can outlast the general 10 ms FullSync wait.
       Once the CPU samples are sealed, poll at bounded Count intervals. */
    for (uint32_t age = 0; age < PRESS_LIMIT; age += PRESS_BLOCK) {
        while ((uint32_t)(TICKS_READ() - start) < age)
            ;
        if (*mi & MI_DP)
            return true;
    }
    return false;
}

static DENSE_CODE void dense_visit(struct dense_row *r)
{
    if (!quiet() || !texture_scanout_video(PRESS_SCAN, r->h_start) || !pressure_prime(false)) {
        r->errors |= BAD_SETUP;
        return;
    }
    struct pressure_row reference = {.shape = r->shape};
    pressure_list(&reference);
    r->command_hash = reference.command_hash;
    const uint32_t end = PRESS_COMMAND + reference.command_bytes;
    const uint32_t d0 = PRESS_CPU + PRESS_D_LINE, d1 = d0 + PRESS_D_ALIAS;
    const uint32_t i0 = PRESS_CPU, i1 = i0 + PRESS_I_ALIAS;
    dense_install(r->mode == PRESS_D_DIRTY, r->traced);
    accu_install_code(pressure_ram(i0), accu_cache_pressure_target, 32);
    accu_install_code(pressure_ram(i1), accu_cache_pressure_target, 32);
    pressure_seed_line(d0);
    pressure_seed_line(d1);
    memset(&dense_live, 0, sizeof dense_live);
    dense_live.start = PRESS_COMMAND;
    dense_live.end = end;
    dense_live.i0 = (uintptr_t)pressure_ram(i0);
    dense_live.i1 = (uintptr_t)pressure_ram(r->mode == PRESS_I ? i1 : i0);
    dense_live.d0 = (uintptr_t)pressure_ram(d0);
    dense_live.d1 = (uintptr_t)pressure_ram(r->mode >= PRESS_D_CLEAN ? d1 : d0);
    dense_live.sink = (uintptr_t)ACCU_SCRATCH(cache_pressure_sink);
    dense_live.step = r->cadence;
    dense_live.dirty = r->mode == PRESS_D_DIRTY;
    memset(ACCU_SCRATCH(cache_pressure_sink), 0, 16);
    fence();
    r->sp_before = *sp;
    r->ri_before = *(volatile const uint32_t *)0xa4700010;
    ((void (*)(struct dense_sample *))(uintptr_t)ACCU_SCRATCH(cache_pressure_code))(&dense_live);
    memcpy(&r->sample, &dense_live, sizeof r->sample);
    const struct dense_sample *const s = &r->sample;
    if (!s->work) {
        r->errors |= BAD_PHASE | BAD_DMA;
        return;
    }
    if (!dense_wait_dp(s->last_close)) {
        r->errors |= BAD_IRQ;
        return;
    }
    r->pending = *mi;
    r->settled_start = dp[0];
    r->settled_end = dp[1];
    r->settled_current = dp[2];
    r->settled_status = dp[3];
    r->ri_after = *(volatile const uint32_t *)0xa4700010;
    r->sp_after = *sp;
    *mi_mode = 0x800;
    fence();
    r->ack = *mi;
    r->vi_control = vi[0];
    r->vi_origin = vi[1];
    r->vi_width = vi[2];
    r->vi_h = vi[9];
    r->vi_v = vi[10];
    r->vi_x = vi[12];
    r->vi_y = vi[13];
    if ((s->previous & 0x3fe) != PRESS_BEAM - 2 || (s->beam & 0x3fe) != PRESS_BEAM ||
        s->offer_lo - s->edge_hi < PRESS_LAUNCH || s->offer_lo - s->edge_hi >= PRESS_LAUNCH + 32 ||
        s->first_gate - s->offer_hi != PRESS_PAD)
        r->errors |= BAD_PHASE;
    if (s->cut[PS_END / 4] != end ||
        s->cut[PS_CURRENT / 4] < PRESS_COMMAND || s->cut[PS_CURRENT / 4] > end)
        r->errors |= BAD_ACCEPTANCE;
    if (r->settled_start != PRESS_COMMAND || r->settled_end != end || r->settled_current != end ||
        (r->settled_status & DPC_IDLE_MASK) || !(r->pending & MI_DP) || (r->ack & MI_DP) || !quiet() ||
        (r->sp_before & 0xd) != 1 || (r->sp_after & 0xd) != 1 ||
        r->vi_control != VI_CONTROL || r->vi_origin != PRESS_SCAN || r->vi_width != PRESS_WIDTH ||
        r->vi_h != r->h_start || r->vi_v != V_WINDOW || r->vi_x != 512 || r->vi_y != 1024)
        r->errors |= BAD_ORDER;
    dense_check_cache(r);
    dense_check_trace(r);
    pressure_check_surface(&reference);
    r->errors |= reference.errors;
    r->color_hash = reference.color_hash;
    r->depth_hash = reference.depth_hash;
    r->color_touched = reference.color_touched;
    r->depth_touched = reference.depth_touched;
    r->guards = reference.guards;
}

static DENSE_CODE void raster_dense_fill(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_video(result))
        return;
    struct dense_packet *const p = &dense_report;
    memset(p, 0, sizeof *p);
    p->magic = DENSE_MAGIC;
    p->version = 1;
    p->count = DENSE_ROWS;
    p->stride = sizeof(struct dense_row);
    p->sampler = PhysicalAddr(ACCU_SCRATCH(cache_pressure_code));
    p->live = PhysicalAddr(&dense_live);
    p->sink = PhysicalAddr(ACCU_SCRATCH(cache_pressure_sink));
    p->cpu = PRESS_CPU;
    p->command = PRESS_COMMAND;
    p->color = PRESS_COLOR;
    p->depth = PRESS_DEPTH;
    p->texture = PRESS_TEXTURE;
    p->scan = PRESS_SCAN;
    p->launch = PRESS_LAUNCH;
    p->age = PRESS_PAD;
    p->beam = PRESS_BEAM;
    p->slots = DF_SLOTS;
    p->i_alias = PRESS_I_ALIAS;
    p->d_line = PRESS_D_LINE;
    p->d_alias = PRESS_D_ALIAS;
    const uint32_t status = C0_STATUS();
    C0_WRITE_STATUS(status & ~1u);
    uint32_t *const tex = pressure_ram(PRESS_TEXTURE), *const scan = pressure_ram(PRESS_SCAN);
    for (unsigned i = 0; i < 16; ++i)
        tex[i] = 0xd687d687;
    for (unsigned i = 0; i < PRESS_PIXELS / 2; ++i)
        scan[i] = 0x39cf39cf;
    data_cache_hit_writeback(tex, 64);
    data_cache_hit_writeback(scan, PRESS_PIXELS * 2);
    fence();

    for (unsigned visit = 0; visit < PRESS_VISITS; ++visit) {
        for (unsigned i = 0; i < DENSE_ARMS; ++i) {
            const unsigned arm = visit ? DENSE_ARMS - 1 - i : i;
            const bool traced = arm < DENSE_TRACED;
            const unsigned geometry = traced ? arm / DENSE_MODES : arm - DENSE_TRACED;
            struct dense_row *const r = &p->rows[p->completed++];
            r->visit = visit;
            r->traced = traced;
            r->mode = traced ? arm % DENSE_MODES : PRESS_I;
            r->shape = geometry / 4;
            r->h_start = geometry & 2 ? H_OPEN : 0;
            r->cadence = geometry & 1 ? 64 : 48;
            dense_visit(r);
            const struct dense_row *const control = &p->rows[r->shape * 4 * DENSE_MODES];
            if (r->command_hash != control->command_hash || r->color_hash != control->color_hash ||
                r->depth_hash != control->depth_hash)
                r->errors |= BAD_PAIR;
            p->errors |= r->errors;
            if (r->errors & (BAD_SETUP | BAD_IRQ) || !r->sample.work)
                goto done;
        }
    }
done:
    C0_WRITE_STATUS(status);
    accu_probe_capture(ACCU_RDP_SECOND_YIELD_PUBLICATION, p,
                       offsetof(struct dense_packet, rows) + p->completed * sizeof(struct dense_row));
    accu_exact(result, p->errors, 0);
}

#undef DENSE_CODE
