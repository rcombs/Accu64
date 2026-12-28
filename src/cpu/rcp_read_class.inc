/* The port and loaded register stay fixed as the two adjacent opcode
   positions move. Reuse the RBB1 warm image and its DPC-relative gate. */
enum {
    RCR_FORWARD = 7, RCR_REVERSE = 8, RCR_COMPACT = 9, RCR_MAGIC = 0x52435231, /* RCR1 */
    RCR_WIDTH = 320, RCR_PC = 0x2a8, RCR_AUDIO_PHASE = 0x0009ffff,
    RCR_SEMAPHORE = 0xa404001cu, RCR_SP_PC = 0xa4080000u, RCR_SP_STATUS = 0xa4040010u,
    RCR_AI_CONTROL = 0xa4500008u, RCR_MI_INTR = 0xa4300008u,
};
enum {
    RCR_MI, RCR_VI_CONTROL, RCR_VI_WIDTH, RCR_VI_CURRENT, RCR_AI_LEN, RCR_AI_STATUS,
    RCR_PC_PORT, RCR_SEM_CLEAR, RCR_SEM_HELD, RCR_PI, RCR_PORTS,
};
enum { RCR_SHAM, RCR_FIRST, RCR_FIRST_USE, RCR_SECOND, RCR_SECOND_USE, RCR_FORMS };
enum { RCR_ROWS = RCR_PORTS * RCR_FORMS * PHASES };

static const uint32_t rcr_ports[RCR_PORTS] = {
    [RCR_MI] = 0xa4300004, [RCR_VI_CONTROL] = 0xa4400000, [RCR_VI_WIDTH] = 0xa4400008,
    [RCR_VI_CURRENT] = 0xa4400010, [RCR_AI_LEN] = 0xa4500004, [RCR_AI_STATUS] = 0xa450000c,
    [RCR_PC_PORT] = RCR_SP_PC, [RCR_SEM_CLEAR] = RCR_SEMAPHORE, [RCR_SEM_HELD] = RCR_SEMAPHORE,
    [RCR_PI] = 0xa4600010,
};

struct rcr_row {
    uint32_t cell, port, form, phase, flags, clocks;
    uint32_t ri[2], edge[2], pause[2], mi[2], sp[2], before, after, clear;
    struct rbb_live sample;
};
struct rcr_packet {
    uint32_t magic, version, parameter, complete, expected, flags, stride;
    uint32_t origin, entry, site, busy[2], ri[2], saved_tags[2], video[4];
    uint32_t saved_pc, restored_pc, saved_sem, restored_sem, have_saved, elapsed;
    struct rcr_row rows[RCR_ROWS];
};

#define RCR_PACKET ((struct rcr_packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof(struct rcr_row) == 152 && offsetof(struct rcr_packet, rows) == 104 &&
               sizeof *RCR_PACKET <= ACCU_probe_packet_BYTES, "RCR1 packet layout");

static bool rcr_is_semaphore(unsigned port)
{
    return port == RCR_SEM_CLEAR || port == RCR_SEM_HELD;
}

static bool rcr_uses_value(unsigned form)
{
    return form == RCR_FIRST_USE || form == RCR_SECOND_USE;
}

static void rcr_install(unsigned form)
{
    uint32_t image[RBB_CODE_BYTES / 4];
    memcpy(image, rbb_image, sizeof image);
    uint32_t *const body = image + (rbb_load - rbb_image);
    const unsigned slot = form >= RCR_SECOND;
    if (form != RCR_SHAM)
        body[slot] = rbb_ops[RBB_LW_OP];
    /* VR4300 UM §4.3. Replacing the independent NOP with SRL makes
       the next issue depend on the newly loaded register. */
    if (rcr_uses_value(form))
        body[slot + 1] = rbb_ops[RBB_SRL_OP];
    memcpy(body + 3, rbb_taps, 7 * sizeof image[0]);
    body[10] = rbb_branch(4, 0, 0, rbb_return - rbb_load - 11);
    accu_install_code(ENTRY, image, sizeof image);
}

static unsigned rcr_stamp(struct rcr_row *r)
{
    const struct rbb_live *w = &r->sample;
    const uint32_t half = w->open[1] - w->open[0] - 1;
    const uint32_t stamp[] = {w->open[0], w->open[1], w->open[2], w->close[0], w->close[1], w->close[2]};
    if (!accu_count_phase_cycles(stamp, &r->clocks) ||
        2 * ((w->open[2] - w->origin) % 3) + half != r->phase || r->clocks > 96)
        return BAD_PHASE;
    if (r->ri[0] & ENABLE || r->ri[0] != r->ri[1] ||
        r->edge[1] - r->edge[0] >= 160 ||
        w->open[0] - r->pause[0] >= r->pause[1] - r->pause[0] ||
        w->close[2] - r->pause[0] >= r->pause[1] - r->pause[0] ||
        r->pause[0] - r->edge[1] >= TICKS_FROM_US(100) ||
        r->pause[1] - r->pause[0] >= TICKS_FROM_US(100))
        return BAD_WINDOW;
    for (unsigned i = 0; i < 2; ++i)
        if (!tag_is(w->tags[i], (uintptr_t)ENTRY + RBB_LOAD_OFF + 32 * i, 0x80) ||
            w->tags[i] != w->tags[i + 2])
            return BAD_TAG;
    return 0;
}

static unsigned rcr_values(const struct rcr_row *r)
{
    const struct rbb_live *w = &r->sample;
    const bool sham = r->form == RCR_SHAM;
    const uint32_t mask = r->port == RCR_AI_STATUS ? ~(uint32_t)RCR_AUDIO_PHASE : UINT32_MAX;
    if (w->path != 1 || w->prime != PRIMER || r->mi[0] != r->mi[1] ||
        r->sp[0] != r->sp[1] || (r->sp[0] & 13) != 1 ||
        w->consumed != (rcr_uses_value(r->form) ? w->value >> 16 : 0))
        return BAD_VALUE;
    if (sham ? w->value != w->stale : ((w->value ^ w->expected) & mask) != 0)
        return BAD_VALUE;
    if (rcr_is_semaphore(r->port))
        return r->before || r->clear || r->after != (r->port == RCR_SEM_HELD || !sham) ? BAD_VALUE : 0;
    if ((r->before ^ r->after) & mask)
        return BAD_VALUE;
    switch (r->port) {
    case RCR_VI_CONTROL:
    case RCR_AI_LEN:
        return r->before ? BAD_VALUE : 0;
    case RCR_VI_WIDTH:
        return r->before != RCR_WIDTH ? BAD_VALUE : 0;
    case RCR_PC_PORT:
        return r->before != RCR_PC ? BAD_VALUE : 0;
    case RCR_AI_STATUS:
        return r->before & 0xc0000000u ? BAD_VALUE : 0;
    case RCR_PI:
        return r->before & 3 ? BAD_VALUE : 0;
    default:
        return 0;
    }
}

static void rcr_visit(struct accu_result *result, struct rcr_packet *p, struct rcr_row *r)
{
    const uint32_t port = rcr_ports[r->port];
    const bool semaphore = rcr_is_semaphore(r->port);
    struct rbb_live *const work = (void *)LIVE;
    uint32_t expected;
    if (semaphore) {
        refresh_write(RCR_SEMAPHORE, 0);
        r->before = r->port == RCR_SEM_HELD ? refresh_read(RCR_SEMAPHORE) : 0;
        expected = r->port == RCR_SEM_HELD;
    } else {
        r->before = refresh_read(port);
        expected = r->before;
    }
    *work = (struct rbb_live){.port = port, .origin = p->origin, .expected = expected,
                             .stale = expected ^ 0xffff0000u};
    struct accu_refresh_edge edge;
    /* Let the parked NTSC line settle before acquiring BANK. The fast
       sweep clock left occasional extra clocks in otherwise valid reads. */
    if (!accu_refresh_rising_window_horizontal(result, &edge, REFRESH_NTSC_TOTAL)) {
        r->flags = BAD_SETUP;
        return;
    }
    r->edge[0] = edge.lower;
    r->edge[1] = edge.upper;
    r->ri[0] = refresh_read(ports[RI]);
    r->mi[0] = refresh_read(RCR_MI_INTR);
    r->sp[0] = refresh_read(RCR_SP_STATUS);
    r->pause[0] = TICKS_READ();
    ((rbb_worker *)ENTRY)(work, ENTRY, RBI_PRIMER, r->phase);
    r->pause[1] = TICKS_READ();
    r->ri[1] = refresh_read(ports[RI]);
    if (!accu_refresh_resume(result)) {
        r->flags = BAD_WINDOW;
        return;
    }
    r->sample = *work;
    r->mi[1] = refresh_read(RCR_MI_INTR);
    r->sp[1] = refresh_read(RCR_SP_STATUS);
    r->after = refresh_read(port);
    if (semaphore) {
        refresh_write(RCR_SEMAPHORE, 0);
        r->clear = refresh_read(RCR_SEMAPHORE);
        refresh_write(RCR_SEMAPHORE, 0);
    }
    r->flags = rcr_stamp(r) | rcr_values(r);
}

static void rcr_restore(void)
{
    struct rcr_packet *p = RCR_PACKET;
    if (p->have_saved) {
        refresh_write(RCR_SP_PC, p->saved_pc);
        p->restored_pc = refresh_read(RCR_SP_PC);
        refresh_write(RCR_SEMAPHORE, 0);
        if (p->saved_sem)
            (void)refresh_read(RCR_SEMAPHORE);
        p->restored_sem = refresh_read(RCR_SEMAPHORE);
        if (!p->saved_sem)
            refresh_write(RCR_SEMAPHORE, 0);
        if (p->restored_pc != p->saved_pc || p->restored_sem != p->saved_sem)
            p->flags |= BAD_VALUE;
    }
    __asm__ volatile("mtc0 %0,$28; mtc0 %1,$29; nop; nop; nop"
                     :: "r"(p->saved_tags[0]), "r"(p->saved_tags[1]) : "memory");
    accu_probe_restore_video();
}

static const struct rcr_row *rcr_row_at(const struct rcr_packet *p, unsigned cell)
{
    return &p->rows[p->parameter == RCR_REVERSE ? p->expected - 1 - cell : cell];
}

static void rcr_timing(struct accu_result *result, int actual, int expected)
{
    accu_timing_check(result, actual, expected, expected);
}

static void rcr_score(struct accu_result *result, const struct rcr_packet *p)
{
    /* The third Count tap is immediately before the three opcode slots.
       Moving LW one slot later advances the RCP residue by one CPU
       clock. Each residue is independently visited in both Count halves. */
    static const uint8_t mi[] = {11, 10, 11};
    static const uint8_t external[] = {22, 21, 21};
    const unsigned phases = p->parameter == RCR_COMPACT ? 2 : PHASES;
    for (unsigned cell = 0; cell < p->complete; ++cell) {
        const struct rcr_row *r = rcr_row_at(p, cell);
        const unsigned slot = r->form >= RCR_SECOND;
        const unsigned use = rcr_uses_value(r->form);
        const unsigned residue = (r->phase + slot) % 3;
        const unsigned load = r->port == RCR_MI ? mi[residue] : external[residue];
        const int excess = r->form == RCR_SHAM ? 0 : load + use;
        rcr_timing(result, r->clocks, 4 + excess);
        if (r->form != RCR_SHAM) {
            const struct rcr_row *sham = rcr_row_at(p, cell - r->form * phases);
            rcr_timing(result, (int)r->clocks - (int)sham->clocks, excess);
        }
        if (use) {
            const struct rcr_row *independent = rcr_row_at(p, cell - phases);
            rcr_timing(result, (int)r->clocks - (int)independent->clocks, 1);
        }
    }
}

static void rcr_capture(struct accu_result *result)
{
    struct rcr_packet *p = RCR_PACKET;
    p->elapsed = TICKS_READ() - p->elapsed;
    if (result->kind != ACCU_FAULT && result->kind != ACCU_DIFFERENT) {
        accu_exact(result, p->flags ? p->flags : p->complete, p->flags ? 0 : p->expected);
        if (!p->flags && p->complete == p->expected)
            rcr_score(result, p);
    }
    accu_probe_capture(ID, p, offsetof(struct rcr_packet, rows) + p->complete * sizeof *p->rows);
}

static void rcr_run(struct accu_result *result, unsigned parameter)
{
    struct rcr_packet *p = RCR_PACKET;
    const unsigned phases = parameter == RCR_COMPACT ? 2 : PHASES;
    memset(p, 0, offsetof(struct rcr_packet, rows));
    p->magic = RCR_MAGIC;
    p->version = 1;
    p->parameter = parameter;
    p->expected = RCR_PORTS * RCR_FORMS * phases;
    p->stride = sizeof *p->rows;
    p->entry = (uintptr_t)ENTRY;
    p->site = p->entry + RBB_LOAD_OFF;
    p->elapsed = TICKS_READ();
    accu_after_cleanup(rcr_capture);
    if (!accu_guard_rcp_origin(&p->origin) || (p->busy[0] = accu_refresh_devices_busy())) {
        p->flags = BAD_SETUP;
        return;
    }
    __asm__ volatile("mfc0 %0,$28; mfc0 %1,$29; mtc0 %2,$12; nop; nop; nop"
                     : "=&r"(p->saved_tags[0]), "=&r"(p->saved_tags[1])
                     : "r"(C0_STATUS() & ~1u) : "memory");
    accu_probe_save_video();
    accu_on_cleanup(rcr_restore);
    p->saved_pc = refresh_read(RCR_SP_PC);
    p->saved_sem = refresh_read(RCR_SEMAPHORE);
    p->have_saved = true;
    refresh_write(RCR_SEMAPHORE, 0);
    refresh_write(RCR_SP_PC, RCR_PC);
    /* The entry guard confirmed an empty AI FIFO. Park the write-only
       control without posting a descriptor or acknowledging its IRQ. */
    refresh_write(RCR_AI_CONTROL, 0);
    p->ri[0] = refresh_read(ports[RI]);
    if (p->saved_sem > 1 || !accu_probe_quiet_ntsc_video() || !accu_refresh_begin(result)) {
        p->flags = BAD_SETUP;
        return;
    }
    refresh_write(rcr_ports[RCR_VI_WIDTH], RCR_WIDTH);
    p->video[0] = refresh_read(rcr_ports[RCR_VI_CONTROL]);
    p->video[1] = refresh_read(rcr_ports[RCR_VI_WIDTH]);
    p->video[2] = refresh_read(0xa4400024);
    p->video[3] = refresh_read(0xa4400028);
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(rbi_ram), ACCU_rbi_ram_BYTES);
    refresh_write(RBI_PRIMER, PRIMER);
    const bool reverse = parameter == RCR_REVERSE;
    unsigned installed = UINT32_MAX;
    for (unsigned i = 0; i < p->expected; ++i) {
        const unsigned cell = reverse ? p->expected - 1 - i : i;
        struct rcr_row *r = &p->rows[p->complete++];
        *r = (struct rcr_row){.cell = cell, .port = cell / (phases * RCR_FORMS),
                              .form = cell / phases % RCR_FORMS, .phase = cell % phases * (PHASES / phases)};
        if (r->form != installed) {
            rcr_install(r->form);
            installed = r->form;
        }
        rcr_visit(result, p, r);
        p->flags |= r->flags;
        if (r->flags & (BAD_SETUP | BAD_WINDOW))
            break;
    }
    accu_refresh_cleanup(result);
    p->ri[1] = refresh_read(ports[RI]);
    p->busy[1] = accu_refresh_devices_busy();
    if (p->busy[1] || (p->ri[0] ^ p->ri[1]) & ~BANK || p->video[0] || p->video[2] ||
        p->video[3] != 0x03ff0000u || p->video[1] != RCR_WIDTH ||
        refresh_read(RBI_PRIMER) != PRIMER)
        p->flags |= BAD_SETUP;
}
