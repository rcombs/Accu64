enum { MBB_MAGIC = 0x4d424231 }; /* MBB1 */
enum { MBB_STATUS, MBB_MI, MBB_DRAM, MBB_REGS };
enum {
    MBB_RI_BANK = 0x10000, MBB_RI_ENABLE = 0x20000,
    MBB_TAIL_BYTES = 256, MBB_PHASES = 3, MBB_ORDERS = 2,
    MBB_ACTIVE_START = 64, MBB_ACTIVE_END = 896,
    MBB_DRAIN_CUT = 1024, MBB_SETTLED = 1088,
    MBB_BAD_SAMPLE = 64, MBB_BAD_PHASE = 128, MBB_BAD_WINDOW = 256,
    MBB_BAD_PRIMARY_TIME = 512, MBB_BAD_PROGRESS_TIME = 1024, MBB_BAD_LEGACY = 2048,
    MBB_PRIMARY_MIN = 122630, MBB_PRIMARY_MAX = 122684,
    MBB_PROGRESS_MIN = 41, MBB_PROGRESS_MAX = 56, MBB_COUNT_PER_ROW = 11,
};

struct mbb_plan { uint32_t address, threshold, end, delay, phase, origin; };
struct mbb_trace {
    uint32_t bank[2], ri, release[2], anchor[2], cursor, previous;
    uint32_t open[3], words[MBB_SAMPLES], ends[MBB_SAMPLES], complete;
};
struct mbb_row {
    uint32_t order, destination, reg, delay, phase, errors;
    uint32_t before_status, before_mi, after_ri, payload, ack;
    uint32_t rsp[RSP_FIELDS], tags[6];
    struct mixed_edge terminal;
    struct mbb_trace trace;
};
static const unsigned mbb_delays[] = {
    0, MBB_EARLY_SHIFT, MBB_ACTIVE_START, 384, MBB_ACTIVE_END, MBB_DRAIN_CUT, MBB_SETTLED,
};
static const unsigned mbb_compact_delays[] = {MBB_ACTIVE_START, MBB_ACTIVE_END};
static const uint32_t mbb_addresses[MBB_REGS] = {0xa4040010u, 0xa4300008u, 0xa4040004u};
enum {
    MBB_CUTS = sizeof mbb_delays / sizeof *mbb_delays,
    MBB_CASES = 2 * MBB_REGS * MBB_PHASES * MBB_CUTS,
    MBB_COMPACT_CUTS = sizeof mbb_compact_delays / sizeof *mbb_compact_delays,
    MBB_COMPACT_CASES = 2 * MBB_COMPACT_CUTS,
};
struct mbb_packet {
    uint32_t magic, version, count, expected, flags, legacy, elapsed, origin;
    struct mixed_imem_geometry geometry;
    uint32_t tail, code, control, hstart, vstart, hsync, leap, initial_ri, final_ri;
    uint32_t id, primary_min, primary_max, progress_min, progress_max, count_per_row;
    struct mbb_row rows[];
};

enum {
    ACCU_mbb_live_OFFSET = ACCU_grant_release_code_OFFSET + MBB_CODE_BYTES,
    ACCU_mbb_live_BYTES = 128,
};
#define MBB_CODE ACCU_SCRATCH(grant_release_code)
#define MBB_LIVE ((struct mbb_trace *)ACCU_SCRATCH(mbb_live))
#define MBB_PACKET ((struct mbb_packet *)ACCU_SCRATCH(probe_packet))

ACCU_SCRATCH_CHECK(mbb_live, 128, 16);
ACCU_SCRATCH_BEFORE(mbb_live, probe_packet);
_Static_assert(MBB_CODE_BYTES + ACCU_mbb_live_BYTES <= ACCU_grant_release_code_BYTES &&
               sizeof(struct mbb_plan) == 24 && offsetof(struct mbb_plan, origin) == MBB_ORIGIN &&
               offsetof(struct mbb_trace, release) == MBB_RELEASE &&
               offsetof(struct mbb_trace, anchor) == MBB_ANCHOR &&
               offsetof(struct mbb_trace, open) == MBB_OPENING &&
               offsetof(struct mbb_trace, ends) == MBB_ENDS &&
               offsetof(struct mbb_trace, complete) == MBB_COMPLETE &&
               sizeof(struct mbb_trace) == MBB_TRACE_BYTES && sizeof(struct mbb_row) == 260 &&
               offsetof(struct mbb_packet, rows) == 108 &&
               sizeof(struct mixed_run) == 420 &&
               sizeof(struct mbb_packet) + MBB_CASES * MBB_ORDERS * sizeof(struct mbb_row) +
                   sizeof(mixed_runs) <= ACCU_probe_packet_BYTES, "MBB1 capture layout and scratch bounds");

extern const uint32_t mbb_sampler[MBB_CODE_BYTES / 4];

static void mbb_restore_video(struct accu_result *result)
{
    (void)result;
    accu_probe_restore_video();
}

static bool mbb_terminal(struct mbb_row *r, uint32_t start)
{
    const uint32_t deadline = TICKS_READ() + TICKS_FROM_MS(20);
    do {
        const uint32_t lo = TICKS_READ();
        const uint32_t status = sp[STATUS_WORD];
        if ((status & (DMA | STOPPED)) == STOPPED) {
            edge(&r->terminal, start, lo - start, status, sp[SP_DRAM], *mi);
            return true;
        }
    } while ((int32_t)(TICKS_READ() - deadline) < 0);
    return false;
}

static void mbb_grade(struct mbb_row *r, const struct mbb_packet *p)
{
    const struct mbb_trace *const t = &r->trace;
    const uint32_t half = t->open[1] - t->open[0] - 1;
    const uint32_t wanted = t->anchor[1] + r->delay;
    if (!t->complete || !in_first(&p->geometry, t->previous) || t->previous >= p->tail ||
        t->cursor < p->tail || !in_first(&p->geometry, t->cursor) ||
        t->anchor[1] - t->anchor[0] > 96 || t->anchor[1] == t->anchor[0] ||
        (int32_t)(t->anchor[0] - t->release[1]) <= 0 ||
        t->bank[1] - t->bank[0] > 96 || t->bank[1] == t->bank[0] ||
        (t->ri & (MBB_RI_BANK | MBB_RI_ENABLE)) != (MBB_RI_BANK | MBB_RI_ENABLE) ||
        ((t->ri ^ p->initial_ri) & ~(uint32_t)MBB_RI_BANK) ||
        ((r->after_ri ^ p->initial_ri) & ~(uint32_t)MBB_RI_BANK) ||
        t->release[0] - t->bank[1] - MBB_RELEASE_AGE > 32 || t->release[1] - t->release[0] > 32 ||
        t->open[2] - wanted > 64 || half > 1 || t->open[2] - t->open[0] != 4 ||
        (2 * ((t->open[2] - p->origin) % 3) + half) % 6 != r->phase) {
        r->errors |= MBB_BAD_PHASE;
        return;
    }

    const bool active = r->delay >= MBB_ACTIVE_START && r->delay <= MBB_ACTIVE_END;
    const bool crossing_drain = r->delay == MBB_DRAIN_CUT;
    const bool settled = r->delay == MBB_SETTLED;
    uint32_t previous = 0, lo = t->open[2];
    for (unsigned i = 0; i < MBB_SAMPLES; ++i) {
        const uint32_t value = t->words[i];
        if (!((t->ends[i] - lo) && t->ends[i] - lo <= 96))
            r->errors |= MBB_BAD_SAMPLE;
        if (r->reg == MBB_STATUS) {
            const uint32_t state = value & (DMA | STOPPED);
            if (!(value & SP_STATUS_INTERRUPT_ON_BREAK) || ((previous & STOPPED) & ~value) ||
                ((state & FULL) && (!(state & BUSY) || (state & STOPPED))))
                r->errors |= MBB_BAD_SAMPLE;
            /* After the admission aperture a late successor stays
               HALTED and BROKE. Only BUSY may fall around drain. */
            if ((active && state != (STOPPED | BUSY)) || (settled && state != STOPPED) ||
                (crossing_drain && state != STOPPED && state != (STOPPED | BUSY)) ||
                (crossing_drain && i && (value & BUSY) && !(previous & BUSY)))
                r->errors |= MBB_BAD_WINDOW;
        } else if (r->reg == MBB_MI) {
            if ((previous & MI_SP) && !(value & MI_SP))
                r->errors |= MBB_BAD_SAMPLE;
            if ((active || crossing_drain || settled) && !(value & MI_SP))
                r->errors |= MBB_BAD_WINDOW;
        } else {
            /* The RSP can publish bit 2 of the staged source before
               the DMA masks it off. Score the aligned cursor order. */
            const uint32_t address = value & ~7u;
            if (address < p->tail || address > p->geometry.next_end || address < (previous & ~7u))
                r->errors |= MBB_BAD_SAMPLE;
            if ((active && (address < p->geometry.next + 8 || address >= p->geometry.next_end)) ||
                (crossing_drain && address < p->geometry.next + 8) ||
                (settled && address != p->geometry.next_end))
                r->errors |= MBB_BAD_WINDOW;
        }
        previous = value;
        lo = t->ends[i];
    }
}

/* Score after every sampler has returned. Count wraps (VR4300 UM §6.3.3),
   so subtract the unsigned stamps before interpreting the short differences. */
static void mbb_score_timing(struct mbb_packet *p)
{
    for (unsigned n = 0; n < p->count; ++n) {
        struct mbb_row *const r = &p->rows[n];
        const struct mbb_trace *const t = &r->trace;
        if (r->errors)
            continue;
        if (!accu_timing_overlaps((int32_t)(t->anchor[0] - t->release[1]),
                                  (int32_t)(t->anchor[1] - t->release[0]),
                                  p->primary_min, p->primary_max))
            r->errors |= MBB_BAD_PRIMARY_TIME;

        if (r->reg == MBB_DRAM && r->delay >= MBB_ACTIVE_START && r->delay <= MBB_ACTIVE_END) {
            /* Compare the observed cursor with the whole access bracket. The
               11-Count normalization describes this capture, without fixing a
               cursor to an index in the eight reads. Use the known Count
               marker after the anchor read, not a guessed DMA transition. */
            uint32_t lo = t->open[2];
            for (unsigned i = 0; i < MBB_SAMPLES; ++i) {
                const uint32_t address = t->words[i] & ~7u;
                const uint32_t row_age = ((address - p->geometry.next) / MIXED_STRIDE) * p->count_per_row;
                if (!accu_timing_overlaps((int32_t)(lo - t->anchor[1] - row_age),
                                          (int32_t)(t->ends[i] - t->anchor[1] - row_age),
                                          p->progress_min, p->progress_max))
                    r->errors |= MBB_BAD_PROGRESS_TIME;
                lo = t->ends[i];
            }
        }
        p->flags |= r->errors;
    }
}

static bool mbb_visit(struct mbb_packet *p, unsigned order, unsigned index, bool compact)
{
    struct mbb_row *const r = &p->rows[p->count++];
    r->order = order;
    if (compact) {
        r->phase = 4 * (index % MBB_COMPACT_CUTS);
        r->delay = mbb_compact_delays[index % MBB_COMPACT_CUTS];
        r->reg = MBB_DRAM;
        r->destination = index / MBB_COMPACT_CUTS;
    } else {
        r->phase = 2 * (index % MBB_PHASES);
        index /= MBB_PHASES;
        r->delay = mbb_delays[index % MBB_CUTS];
        index /= MBB_CUTS;
        r->reg = index % MBB_REGS;
        r->destination = index / MBB_REGS;
    }
    const unsigned local = r->destination ? MIXED_IMEM_LOCAL : MIXED_DMEM_LOCAL;
    /* Both compact destinations use the same late worker. Only its DMEM
       mailbox changes. The primary source is read-only for this cohort. */
    accu_mixed_imem_stage(&p->geometry, true, local, compact && p->count > 1);
    sp[STATUS_WORD] = SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_SSTEP |
                      SP_WSTATUS_SET_INTR_BREAK;
    __asm__ volatile("sync" ::: "memory");
    r->before_status = sp[STATUS_WORD];
    r->before_mi = *mi;

    const struct mbb_plan plan = {mbb_addresses[r->reg], p->tail, p->geometry.first_end,
                                  r->delay, r->phase, p->origin};
    memset(MBB_LIVE, 0, sizeof(*MBB_LIVE));
    ((void (*)(struct mbb_trace *, const struct mbb_plan *, void *))MBB_CODE)(MBB_LIVE, &plan, MBB_CODE);

    /* The unrolled sampler is finished. For every arm, retain the
       existing payload checks and read the terminal registers at drain. */
    r->trace = *MBB_LIVE;
    const bool drained = mbb_terminal(r, r->trace.release[0]);
    if (drained) {
        r->after_ri = *(volatile const uint32_t *)0xa4700010u;
        r->payload = accu_mixed_imem_payload(local, r->rsp, r->tags);
    } else {
        r->errors |= SETUP;
    }
    sp[STATUS_WORD] = SP_WSTATUS_CLEAR_INTR;
    __asm__ volatile("sync" ::: "memory");
    r->ack = *mi;

    if (!valid_offer(r->rsp, true))
        r->errors |= OFFER;
    if (r->payload)
        r->errors |= DATA;
    const struct mixed_edge *const d = &r->terminal;
    if (d->dram != p->geometry.next_end || d->dram_after != d->dram ||
        d->mem != ((local & 0x1000) | ((local + MIXED_ROWS * 8) & 0xfff)) ||
        d->rd_len != 0x43000ff8 || d->wr_len != 0x43000ff8)
        r->errors |= SECOND_DMA;
    if ((r->before_mi & MI_SP) || (r->before_status & (STOPPED | DMA)) != SP_STATUS_HALTED ||
        (d->status & (SP_STATUS_INTERRUPT_ON_BREAK | STOPPED | DMA)) !=
            (SP_STATUS_INTERRUPT_ON_BREAK | STOPPED) || !(d->mi & MI_SP) || (r->ack & MI_SP))
        r->errors |= BREAK_ORDER;
    mbb_grade(r, p);
    p->flags |= r->errors;
    return drained;
}

static __attribute__((noinline)) void mixed_brackets(struct accu_result *result, const struct mixed_imem_geometry *g,
                                                     uint32_t legacy, unsigned id)
{
    struct mbb_packet *const p = MBB_PACKET;
    const bool compact = id == SP_IMEM_MIXED_TIMING_ID;
    const unsigned cases = compact ? MBB_COMPACT_CASES : MBB_CASES;
    const unsigned orders = compact ? 1 : MBB_ORDERS;
    const unsigned count = cases * orders;
    const size_t long_bytes = compact ? 0 : sizeof(mixed_runs);
    accu_probe_clear_buffers(p, sizeof(*p) + count * sizeof(struct mbb_row) + long_bytes);
    p->magic = MBB_MAGIC;
    p->version = 3;
    p->expected = count;
    p->legacy = legacy;
    p->origin = TICKS_READ();
    p->geometry = *g;
    p->tail = g->first_end - MBB_TAIL_BYTES;
    p->code = (uintptr_t)MBB_CODE;
    p->id = id;
    p->primary_min = MBB_PRIMARY_MIN;
    p->primary_max = MBB_PRIMARY_MAX;
    p->progress_min = MBB_PROGRESS_MIN;
    p->progress_max = MBB_PROGRESS_MAX;
    p->count_per_row = MBB_COUNT_PER_ROW;
    accu_after_cleanup(mbb_restore_video);
    if (accu_refresh_devices_busy() || !accu_probe_quiet_ntsc_video()) {
        p->flags |= SETUP;
        goto done;
    }
    volatile const uint32_t *const fields = (void *)0xa4400000u;
    p->control = fields[0];
    p->hstart = fields[9];
    p->vstart = fields[10];
    p->hsync = fields[7];
    p->leap = fields[8];
    p->initial_ri = *(volatile const uint32_t *)0xa4700010u;
    if (p->control || p->hstart || p->vstart != 0x03ff0000 ||
        !(p->initial_ri & MBB_RI_ENABLE)) {
        p->flags |= SETUP;
        goto done;
    }
    accu_install_code(MBB_CODE, mbb_sampler, MBB_CODE_BYTES);
    for (unsigned visit = 0; visit < orders; ++visit)
        for (unsigned i = 0; i < cases; ++i)
            if (!mbb_visit(p, visit, visit ? cases - 1 - i : i, compact))
                goto done;

done:
    p->elapsed = TICKS_READ() - p->origin;
    const uint32_t busy = accu_refresh_devices_busy();
    if (!busy)
        p->final_ri = *(volatile const uint32_t *)0xa4700010u;
    if (p->count != p->expected || busy ||
        ((p->initial_ri ^ p->final_ri) & ~(uint32_t)MBB_RI_BANK))
        p->flags |= SETUP;
    if (legacy)
        p->flags |= MBB_BAD_LEGACY;
    mbb_score_timing(p);
    if (long_bytes)
        memcpy(p->rows + p->count, mixed_runs, long_bytes);
    const size_t bytes = sizeof(*p) + p->count * sizeof(struct mbb_row) + long_bytes;
    data_cache_hit_writeback(p, bytes);
    accu_probe_capture(id, p, bytes);
    accu_exact_scored(result, p->flags, MBB_BAD_PRIMARY_TIME | MBB_BAD_PROGRESS_TIME);
}

static const struct accu_parameter_range mbb_ranges[] = {{1, 1, 1, "Late DMA and BREAK bracket sweep"}};
static const struct accu_parameters mbb_parameters = {.ranges = mbb_ranges, .range_count = 1};
const struct accu_test_meta accu_meta_1108 = {.parameters = &mbb_parameters};
