/* The live predecessors contain no pending FullSync. The parked control
   drains the same draws through their final FullSync before the offer. */
#define PRIMER_FN __attribute__((noipa, section(".text.accu64.after_scopes.final.81.successor_primer")))

enum {
    PRIMER_MAGIC = 0x54505231, PRIMER_ROWS = 6, PRIMER_BYTES = 56, PRIMER_REPEAT_OFFSET = 64,
    PRIMER_MARK = 0x708090a0, PRIMER_GUARD = 0xcafe1234,
    PRIMER_DEADLINE = 400000,
    PRIMER_F4_WORDS = 320 * 240, PRIMER_F4_GUARDS = 16, PRIMER_F4_TAIL = 2048,
};

struct primer_state {
    struct bracket time;
    uint32_t start, end, current, status, mi;
};

struct primer_clock {
    uint32_t arm, old_start, old_end, old_gate, next_start, next_end, marker, epoch;
    struct bracket old_write;
    struct primer_state predecessor;
    struct bracket prepare;
    uint32_t prepared_mi;
    struct bracket offer;
    struct primer_state opening;
    struct bracket admission, advance, terminal, data, irq;
    uint32_t marker_value;
    struct primer_state settled;
};

struct primer_row {
    uint32_t arm, failed, vi_control, h_start, v_start, sp, ai_len, ai_status;
    uint32_t ri[2], old_color, old_depth, target_color, target_depth, target_changed, target_guards;
    uint32_t ack[3], marker[2], marker_guard[2][2], marker_untouched[2][3];
    struct primer_clock first, repeat, target;
};

struct primer_packet {
    uint32_t magic, version, rows, complete, failed, stride;
    uint32_t clock, marker, legacy_deadline, predecessor_start, predecessor_bytes, predecessor_hash;
    uint32_t target_start, target_end, target_hash, primer[14];
    struct primer_row row[PRIMER_ROWS];
};

struct primer_fill4_buffers {
    _Alignas(64) uint32_t color[PRIMER_F4_WORDS + 2 * PRIMER_F4_GUARDS];
    _Alignas(64) uint32_t depth[PRIMER_F4_WORDS + 2 * PRIMER_F4_GUARDS];
    _Alignas(64) uint32_t commands[2 * (PRIMER_F4_TAIL + 12)];
};

#define primer_live (*(struct primer_clock *)ACCU_SCRATCH(successor_primer_live))
#define primer_report (*(struct primer_packet *)ACCU_SCRATCH(successor_primer_report))
#define primer_fill4 (*(struct primer_fill4_buffers *)ACCU_SCRATCH(fill4))

extern const uint32_t accu_successor_primer_image[PRIMER_CODE_BYTES / 4];
ACCU_SCRATCH_CHECK(successor_primer_code, PRIMER_CODE_BYTES, 32);
ACCU_SCRATCH_CHECK(successor_primer_live, sizeof(struct primer_clock), 16);
ACCU_SCRATCH_CHECK(successor_primer_report, 0x3000, 32);
ACCU_SCRATCH_BEFORE(fill4, successor_primer_code);
ACCU_SCRATCH_BEFORE(successor_primer_code, successor_primer_live);
ACCU_SCRATCH_BEFORE(successor_primer_live, successor_primer_report);
ACCU_SCRATCH_BEFORE(successor_primer_report, opaque_workspace);
_Static_assert(sizeof(struct primer_fill4_buffers) <= ACCU_fill4_BYTES &&
               sizeof(struct primer_packet) <= ACCU_successor_primer_report_BYTES &&
               offsetof(struct primer_clock, predecessor) == PR_PREDECESSOR &&
               offsetof(struct primer_clock, prepare) == PR_PREPARE &&
               offsetof(struct primer_clock, offer) == PR_OFFER &&
               offsetof(struct primer_clock, opening) == PR_OPENING &&
               offsetof(struct primer_clock, admission) == PR_ADMISSION &&
               offsetof(struct primer_clock, settled) == PR_SETTLED, "Successor primer layout");

static inline uint32_t primer_seed(unsigned i)
{
    return (0xa74b32d5u + 0x63a78bu * i) ^ (i << 9);
}

PRIMER_FN static void primer_build_fill4(void)
{
    /* Existing #1338 stepped RGBA4 control, with isolated surface addresses. */
    uint32_t *p = primer_fill4.commands;
    command(&p, 0xe7000000, 0);
    command(&p, 0xff000000, bus(primer_fill4.color + PRIMER_F4_GUARDS));
    command(&p, 0xfe000000, bus(primer_fill4.depth + PRIMER_F4_GUARDS));
    command(&p, 0xed000000 | (43 * 4 << 12), (44 * 4 << 12) | (240 * 4));
    command(&p, 0xef382c3f, 0x0f0a4000);
    command(&p, 0xf7000000, 0x51c6e3a7);
    command(&p, 0x08800000 | 440, (128 << 16) | 12);
    command(&p, 40 << 16, 0);
    command(&p, 42 << 16, 0);
    command(&p, 47 << 16, 0);
    command(&p, 0xe7000000, 0);
    for (unsigned i = 0; i < PRIMER_F4_TAIL; ++i)
        command(&p, 0, 0);
    command(&p, 0xe9000000, 0);
    data_cache_hit_writeback(primer_fill4.commands, (p - primer_fill4.commands) * sizeof *p);
    primer_report.target_start = bus(primer_fill4.commands);
    primer_report.target_end = bus(p);
    primer_report.target_hash = end_hash(UncachedAddr(primer_fill4.commands), p - primer_fill4.commands);
}

PRIMER_FN static void primer_init_fill4(void)
{
    volatile uint32_t *const color = UncachedAddr(primer_fill4.color);
    volatile uint32_t *const depth = UncachedAddr(primer_fill4.depth);
    for (unsigned i = 0; i < PRIMER_F4_WORDS + 2 * PRIMER_F4_GUARDS; ++i)
        color[i] = depth[i] = primer_seed(i);
}

PRIMER_FN static void primer_check_fill4(struct primer_row *r)
{
    const volatile uint32_t *const color = UncachedAddr(primer_fill4.color);
    const volatile uint32_t *const depth = UncachedAddr(primer_fill4.depth);
    unsigned depth_changed = 0;
    r->target_color = end_hash(color + PRIMER_F4_GUARDS, PRIMER_F4_WORDS);
    r->target_depth = end_hash(depth + PRIMER_F4_GUARDS, PRIMER_F4_WORDS);
    for (unsigned i = 0; i < PRIMER_F4_WORDS + 2 * PRIMER_F4_GUARDS; ++i) {
        const uint32_t word = primer_seed(i);
        if (i >= PRIMER_F4_GUARDS && i < PRIMER_F4_GUARDS + PRIMER_F4_WORDS) {
            r->target_changed += color[i] != word;
            depth_changed += depth[i] != word;
        } else {
            r->target_guards += (color[i] != word) + (depth[i] != word);
        }
    }
    if (r->target_guards)
        r->failed |= GUARDS;
    if (depth_changed || r->target_changed != 10 || r->target_color != 3709812514u)
        r->failed |= DRAW;
}

PRIMER_FN static void primer_build(void)
{
    uint32_t *p = area(END_COMMANDS);
    command(&p, 0xe7000000, 0);
    command(&p, 0xff180003, bus(area(OWNER_MARKER)));
    command(&p, 0xef300000, 0);
    command(&p, 0xed000000, 0x00010004);
    command(&p, 0xf7000000, PRIMER_MARK);
    command(&p, 0xf6000000, 0);
    command(&p, 0xe9000000, 0);
    data_cache_hit_writeback(area(END_COMMANDS), PRIMER_BYTES);
    memcpy(primer_report.primer, UncachedAddr(area(END_COMMANDS)), PRIMER_BYTES);
    memcpy(area(END_COMMANDS + PRIMER_REPEAT_OFFSET), primer_report.primer, PRIMER_BYTES);
    data_cache_hit_writeback(area(END_COMMANDS + PRIMER_REPEAT_OFFSET), PRIMER_BYTES);
}

PRIMER_FN static bool primer_execute(struct primer_row *r, struct primer_clock *record, unsigned arm)
{
    volatile uint32_t *const marker = owner_marker();
    memset(&primer_live, 0, sizeof primer_live);
    primer_live.arm = arm;
    if (arm <= PR_AT_END) {
        primer_live.old_start = primer_report.predecessor_start;
        primer_live.old_end = primer_live.old_start + primer_report.predecessor_bytes - (arm == PR_PARKED ? 0 : 8);
        /* One complete 22-qword triangle and part of the following triangle. */
        primer_live.old_gate = primer_live.old_start + 80 + TRIANGLE_WORDS * 4 + 8;
    }
    if (arm == PR_TARGET) {
        primer_live.next_start = primer_report.target_start;
        primer_live.next_end = primer_report.target_end;
    } else {
        marker[-1] = PRIMER_GUARD;
        for (unsigned i = 0; i < 4; ++i)
            marker[i] = PR_INITIAL;
        marker[4] = PRIMER_GUARD;
        primer_live.next_start = bus(area(END_COMMANDS +
                                     (arm == PR_REPEAT ? PRIMER_REPEAT_OFFSET : 0)));
        primer_live.next_end = primer_live.next_start + PRIMER_BYTES;
        primer_live.marker = (uintptr_t)marker;
    }
    dma_barrier();
    inflight = true;
    void (*const clock)(struct primer_clock *) = (void *)ACCU_SCRATCH(successor_primer_code);
    clock(&primer_live);
    *record = primer_live;

    const struct primer_state *const old = &record->predecessor;
    const struct primer_state *const done = &record->settled;
    if (arm == PR_QUEUED && (old->current < record->old_gate || old->current >= record->old_end ||
                            !(old->status & OWNER_PIPE_BUSY)))
        r->failed |= FETCH_BACKLOG;
    if (arm == PR_AT_END && (old->current != record->old_end || !(old->status & OWNER_PIPE_BUSY)))
        r->failed |= FETCH_BACKLOG;
    if (arm <= PR_AT_END && (old->start != record->old_start || old->end != record->old_end ||
                            !!(old->mi & MI_DP) != (arm == PR_PARKED) ||
                            (arm == PR_PARKED && (old->current != record->old_end ||
                                                  (old->status & (DPC_BUSY | OWNER_PIPE_BUSY))))))
        r->failed |= REGISTER_STATE;
    const bool complete = record->offer.hi && record->admission.hi && record->advance.hi &&
        record->terminal.hi && record->irq.hi && !(record->prepared_mi & MI_DP) &&
        done->start == record->next_start && done->end == record->next_end &&
        done->current == record->next_end && (done->mi & MI_DP) && !(done->status & (DPC_BUSY | FREEZE));
    *mi_mode = CLEAR_DP;
    dma_barrier();
    const unsigned stage = arm <= PR_AT_END ? 0 : arm == PR_REPEAT ? 1 : 2;
    r->ack[stage] = *mi_interrupt;
    if (!complete || (r->ack[stage] & MI_DP))
        r->failed |= COMPLETION;
    if (stage < 2) {
        r->marker[stage] = marker[0];
        r->marker_guard[stage][0] = marker[-1];
        r->marker_guard[stage][1] = marker[4];
        for (unsigned i = 0; i < 3; ++i)
            r->marker_untouched[stage][i] = marker[1 + i];
        if (marker[-1] != PRIMER_GUARD || marker[4] != PRIMER_GUARD ||
            marker[1] != PR_INITIAL || marker[2] != PR_INITIAL || marker[3] != PR_INITIAL)
            r->failed |= GUARDS;
        if (!record->data.hi || record->marker_value != PRIMER_MARK || marker[0] != PRIMER_MARK)
            r->failed |= DRAW;
    }
    inflight = !complete;
    return complete;
}

PRIMER_FN static bool primer_visit(struct primer_row *r)
{
    if (!prime()) {
        r->failed |= SETUP;
        return false;
    }
    uint32_t ends[OFFERS];
    build_group_list(ends, false, ORIGINAL, SHORT_SP_GROUPS, false);
    primer_report.predecessor_start = bus(area(COMMANDS));
    primer_report.predecessor_bytes = ends[SHORT_SP_GROUPS + 1] - primer_report.predecessor_start;
    primer_report.predecessor_hash = end_hash(UncachedAddr(area(COMMANDS)), primer_report.predecessor_bytes / 4);
    r->sp = *sp_status;
    r->vi_control = vi[0];
    r->h_start = vi[9];
    r->v_start = vi[10];
    r->ai_len = ai[1];
    r->ai_status = ai[3];
    if ((r->sp & 15) != SP_STATUS_HALTED || (r->vi_control & 3) || r->ai_len || (r->ai_status & 0xc0000000u))
        r->failed |= SETUP;
    r->ri[0] = refresh_read(0xa4700010u);
    if (!primer_execute(r, &r->first, r->arm)) {
        r->ri[1] = refresh_read(0xa4700010u);
        return false;
    }
    struct trial surfaces;
    surfaces.failed = 0;
    check_surfaces(&surfaces, false);
    r->failed |= surfaces.failed;
    r->old_color = surfaces.color_hash;
    r->old_depth = surfaces.depth_hash;
    if (r->old_color != 0x438d4965 || r->old_depth != 0x16f0eec5)
        r->failed |= DRAW;
    const bool complete = primer_execute(r, &r->repeat, PR_REPEAT);
    r->ri[1] = refresh_read(0xa4700010u);
    return complete;
}

PRIMER_FN static void successor_primer(struct accu_result *result)
{
    owner_visits = 0;
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!idle(result) || !prepare(result))
        return;
    memset(&primer_report, 0, sizeof primer_report);
    primer_report.magic = PRIMER_MAGIC;
    primer_report.version = 1;
    primer_report.rows = PRIMER_ROWS;
    primer_report.stride = sizeof primer_report.row[0];
    primer_report.clock = bus(ACCU_SCRATCH(successor_primer_code));
    primer_report.marker = bus(area(OWNER_MARKER));
    primer_report.legacy_deadline = PRIMER_DEADLINE;
    for (unsigned i = 0; i < 14; ++i)
        owner_saved_vi[i] = vi[i];
    accu_on_cleanup(restore_owner);
    if (!accu_probe_quiet_ntsc_video()) {
        primer_report.failed |= SETUP;
        goto done;
    }
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(fill4), ACCU_fill4_BYTES);
    accu_install_code(ACCU_SCRATCH(successor_primer_code), accu_successor_primer_image, PRIMER_CODE_BYTES);
    primer_build();
    primer_build_fill4();
    for (unsigned i = 0; i < PRIMER_ROWS; ++i) {
        struct primer_row *const r = &primer_report.row[primer_report.complete++];
        r->arm = i < 3 ? i : PRIMER_ROWS - 1 - i;
        const bool last = i == PRIMER_ROWS - 1;
        if (last)
            primer_init_fill4();
        const bool ran = primer_visit(r);
        if (ran && last) {
            /* The target is a separate check after all primer visits. A
               renderer failing RGBA4 still provides the full primer matrix. */
            if (primer_execute(r, &r->target, PR_TARGET))
                primer_check_fill4(r);
        }
        primer_report.failed |= r->failed;
        if (!ran)
            break;
    }
done:
    accu_probe_capture(RDP_TERMINAL_OWNER_ID, &primer_report,
                       offsetof(struct primer_packet, row) + primer_report.complete * sizeof primer_report.row[0]);
    accu_exact(result, primer_report.failed | (primer_report.complete != PRIMER_ROWS ? SETUP : 0), 0);
}

#undef PRIMER_FN
