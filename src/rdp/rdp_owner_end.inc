/* A lower, already-fetched successor receives END-only updates while the
   old range still owns raster work. FullSync is released after old ACK. */
#define OWNER_END_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.3.rdp_owner_end")))

enum { END_STAGED, END_ONCE, END_RETIRED, END_ARMS };
enum { END_SHORT, END_EXTEND, END_PAYLOAD, END_SYNC, END_STAGES };
enum {
    END_MAGIC = 0x52534531, END_PAINT_MAGIC = 0x52534532, /* RSE1, RSE2 */
    END_COMMANDS = COMMANDS - 0x800, END_MARKER_WORDS = 32,
    END_SHORT_BYTES = 40, END_EXTEND_BYTES = 64, END_PAYLOAD_BYTES = 88, END_SYNC_BYTES = 96,
    END_PAINT_MIDDLE = 0x07ff07ff, END_PAINT_LAST = 0xffc1ffc1,
    END_ROWS = FETCH_COHORTS * END_ARMS,
};

struct end_state {
    struct bracket count;
    uint32_t mi_before, start, end, current, status, mi_after;
};
struct end_write {
    struct bracket count;
    uint32_t mi_before, mi_after;
};
struct end_offer {
    uint32_t target;
    struct end_write write;
    struct end_state before, after, last;
    struct bracket fetched;
};
struct end_run {
    uint32_t sequence, visit, arm, failed, epoch, old_start, old_end, next_start, next_end;
    uint32_t vi_control, horizontal, vertical, beam, old_commands, next_commands, pre_old;
    struct bracket old_offers[FETCH_OFFERS], old_fetched, old_dp, new_dp, pre_sync;
    struct end_state old_state, new_state, after_old_ack, after_new_ack;
    struct end_write old_ack, new_ack;
    struct end_offer stage[END_STAGES];
    uint32_t before_sync[3], marker[6], marker_hash, bad_pixels, old_color, old_depth, guards[4];
};
struct end_packet {
    uint32_t magic, version, rows, complete, flags, stride, sample_pc, write_pc;
    struct end_run run[END_ROWS];
};
#define end_report (*(struct end_packet *)ACCU_SCRATCH(rdp_owner_end_report))

ACCU_SCRATCH_CHECK(rdp_owner_end_code, 0x100, 32);
ACCU_SCRATCH_CHECK(rdp_owner_end_report, 0x4000, 32);
ACCU_SCRATCH_BEFORE(opaque_workspace, rdp_owner_end_report);
ACCU_SCRATCH_BEFORE(rdp_owner_end_report, rdp_owner_end_code);
ACCU_SCRATCH_BEFORE(paced_scanout, rdp_owner_end_report);
_Static_assert(END_COMMANDS > SURFACE_WORDS * sizeof(uint32_t) + 4 &&
               END_COMMANDS + END_SYNC_BYTES < COMMANDS &&
               OWNER_MARKER + (END_MARKER_WORDS + 1) * 4 < TEXTURE, "Lower successor and guarded marker");
_Static_assert(sizeof(struct end_state) == 32 && sizeof(struct end_write) == 16 &&
               sizeof(struct end_offer) == 124 && sizeof(struct end_run) == 892 &&
               offsetof(struct end_packet, run) == 32 && sizeof end_report <= ACCU_rdp_owner_end_report_BYTES, "RSE1 packet and sampler layout");

extern const uint32_t accu_owner_end_sample[], accu_owner_end_write[], accu_owner_end_program_end[];

OWNER_END_CODE static uint32_t end_hash(volatile const uint32_t *words, unsigned count)
{
    uint32_t hash = 2166136261u;
    for (unsigned i = 0; i < count; ++i)
        hash = (hash ^ words[i]) * 16777619u;
    return hash;
}

OWNER_END_CODE static void end_build(void)
{
    volatile uint32_t *const marker = owner_marker();
    marker[-1] = OWNER_SENTINEL;
    for (unsigned i = 0; i <= END_MARKER_WORDS; ++i)
        marker[i] = OWNER_SENTINEL;
    uint32_t *const base = area(END_COMMANDS);
    uint32_t *p = base;
    command(&p, 0xe7000000, 0);
    command(&p, 0xff10003f, bus(area(OWNER_MARKER)));
    command(&p, 0xef300000, 0);
    command(&p, 0xf7000000, OWNER_PAINT);
    command(&p, 0xf607c000, 0); /* Pixels 0 through 31. */
    command(&p, 0xe7000000, 0);
    command(&p, 0xf7000000, END_PAINT_MIDDLE);
    command(&p, 0xf60bc000, 0x00080000); /* Pixels 32 through 47. */
    command(&p, 0xe7000000, 0);
    command(&p, 0xf7000000, END_PAINT_LAST);
    command(&p, 0xf60fc000, 0x000c0000); /* Pixels 48 through 63. */
    command(&p, 0xe9000000, 0);
    data_cache_hit_writeback(base, (p - base) * sizeof *p);
    dma_barrier();
}

static bool end_pending(const struct end_state *s)
{
    return (s->mi_before | s->mi_after) & MI_DP;
}

static inline __attribute__((always_inline)) void
end_keep_sample(volatile struct end_state *to, const volatile struct end_state *from)
{
    to->count.lo = from->count.lo;
    to->count.hi = from->count.hi;
    to->mi_before = from->mi_before;
    to->start = from->start;
    to->end = from->end;
    to->current = from->current;
    to->status = from->status;
    to->mi_after = from->mi_after;
}

OWNER_END_CODE static void end_sample(uint32_t epoch, struct end_state *s)
{
    ((void (*)(struct end_state *))end_report.sample_pc)(s);
    s->count.lo -= epoch;
    s->count.hi -= epoch;
}

OWNER_END_CODE static void end_write(struct end_run *r, struct end_write *w,
                                     volatile uint32_t *reg, uint32_t value, uint32_t start)
{
    ((void (*)(struct end_write *, volatile uint32_t *, uint32_t, uint32_t))end_report.write_pc)(w, reg, value, start);
    w->count.lo -= r->epoch;
    w->count.hi -= r->epoch;
}

OWNER_END_CODE static void end_irq_sample(struct bracket *edge, const struct end_state *s, struct end_state *first)
{
    if (edge->hi)
        return;
    if (!(s->mi_before & MI_DP))
        edge->lo = s->count.lo;
    if (end_pending(s)) {
        edge->hi = s->count.hi;
        end_keep_sample(first, s);
    }
}

OWNER_END_CODE static bool end_wait_old(struct end_run *r, bool wait_dp)
{
    struct bracket *const edge = wait_dp ? &r->old_dp : &r->old_fetched;
    while (!edge->hi && TICKS_READ() - r->epoch < END_LIMIT) {
        struct end_state s;
        end_sample(r->epoch, &s);
        end_irq_sample(&r->old_dp, &s, &r->old_state);
        if (!r->old_fetched.hi) {
            if (s.current == r->old_end)
                r->old_fetched.hi = s.count.hi;
            else
                r->old_fetched.lo = s.count.lo;
        }
    }
    return edge->hi != 0;
}

OWNER_END_CODE static bool end_offer_stage(struct end_run *r, unsigned stage, uint32_t bytes,
                                     uint32_t predecessor, bool first)
{
    struct end_offer *const o = &r->stage[stage];
    const bool final = stage == END_SYNC;
    o->target = r->next_start + bytes;
    end_sample(r->epoch, &o->before);
    if (!final)
        end_irq_sample(&r->old_dp, &o->before, &r->old_state);

    if (o->before.current != predecessor || o->before.end != predecessor ||
        (!first && o->before.start != r->next_start) || (final && end_pending(&o->before)))
        r->failed |= REGISTER_STATE;

    end_write(r, &o->write, &dpc[DPC_END], o->target, first ? r->next_start : 0);
    if (!final && !r->old_dp.hi && !((o->write.mi_before | o->write.mi_after) & MI_DP))
        r->pre_old |= 1u << stage;
    if (final && (o->write.mi_before & MI_DP))
        r->failed |= COMPLETION;
    end_sample(r->epoch, &o->after);
    if (o->after.start != r->next_start || o->after.end != o->target || (o->after.status & FREEZE))
        r->failed |= REGISTER_STATE;

    o->fetched.lo = o->write.count.lo;
    if (final)
        r->new_dp.lo = o->write.count.lo;
    const struct end_state *sample = &o->after;
    for (;;) {
        if (final)
            end_irq_sample(&r->new_dp, sample, &r->new_state);
        else
            end_irq_sample(&r->old_dp, sample, &r->old_state);

        if (!o->fetched.hi) {
            if (sample->current == o->target)
                o->fetched.hi = sample->count.hi;
            else
                o->fetched.lo = sample->count.lo;
        }
        const bool done = o->fetched.hi && (!final || r->new_dp.hi);
        if (done || TICKS_READ() - r->epoch >= END_LIMIT) {
            if (sample == &o->after)
                end_keep_sample(&o->last, sample);
            return done;
        }
        end_sample(r->epoch, &o->last);
        sample = &o->last;
    }
}

OWNER_END_CODE static bool end_ack(struct end_run *r, struct end_write *w, struct end_state *s)
{
    end_write(r, w, mi_mode, CLEAR_DP, 0);
    end_sample(r->epoch, s);
    return w->mi_before & MI_DP && !(w->mi_after & MI_DP) && !end_pending(s);
}

OWNER_END_CODE static bool end_observe(struct end_run *r)
{
    if (!end_wait_old(r, false))
        return false;
    if (r->arm == END_RETIRED && !end_wait_old(r, true))
        return false;
    if (r->arm == END_ONCE) {
        if (!end_offer_stage(r, END_PAYLOAD, END_PAYLOAD_BYTES, r->old_end, true))
            return false;
    } else if (!end_offer_stage(r, END_SHORT, END_SHORT_BYTES, r->old_end, true) ||
               !end_offer_stage(r, END_EXTEND, END_EXTEND_BYTES, r->next_start + END_SHORT_BYTES, false) ||
               !end_offer_stage(r, END_PAYLOAD, END_PAYLOAD_BYTES, r->next_start + END_EXTEND_BYTES, false)) {
        return false;
    }

    if (!end_wait_old(r, true) || !end_ack(r, &r->old_ack, &r->after_old_ack))
        return false;
    if (r->after_old_ack.current != r->next_start + END_PAYLOAD_BYTES)
        r->failed |= REGISTER_STATE;

    const volatile uint32_t *const marker = owner_marker();
    r->pre_sync.lo = TICKS_READ() - r->epoch;
    r->before_sync[0] = marker[0];
    r->before_sync[1] = marker[16];
    r->before_sync[2] = marker[24];
    r->pre_sync.hi = TICKS_READ() - r->epoch;
    if (!end_offer_stage(r, END_SYNC, END_SYNC_BYTES, r->next_start + END_PAYLOAD_BYTES, false) ||
        !end_ack(r, &r->new_ack, &r->after_new_ack))
        return false;
    return r->after_new_ack.current == r->next_end && r->after_new_ack.end == r->next_end &&
           !(r->after_new_ack.status & (DPC_BUSY | FREEZE));
}

/* Inspect the output before inferring ownership from terminal register state. The
 * draw leaves evidence of which command range executed. */
OWNER_END_CODE static void end_read_pixels(struct end_run *r)
{
    const volatile uint32_t *const marker = owner_marker();
    r->old_color = surface_hash(UncachedAddr(area(COLOR)));
    r->old_depth = surface_hash(UncachedAddr(area(DEPTH)));
    r->marker_hash = end_hash(marker, END_MARKER_WORDS);
    r->marker[0] = marker[0];
    r->marker[1] = marker[15];
    r->marker[2] = marker[16];
    r->marker[3] = marker[23];
    r->marker[4] = marker[24];
    r->marker[5] = marker[31];

    for (unsigned i = 0; i < END_MARKER_WORDS; ++i)
        r->bad_pixels += marker[i] != (i < 16 ? OWNER_PAINT : i < 24 ? END_PAINT_MIDDLE : END_PAINT_LAST);
    r->guards[0] = marker[-1];
    r->guards[1] = marker[END_MARKER_WORDS];
    r->guards[2] = ((volatile const uint32_t *)UncachedAddr(area(COLOR)))[SURFACE_WORDS];
    r->guards[3] = ((volatile const uint32_t *)UncachedAddr(area(DEPTH)))[SURFACE_WORDS];
    if (r->bad_pixels)
        r->failed |= DRAW;
    if (r->guards[0] != OWNER_SENTINEL || r->guards[1] != OWNER_SENTINEL ||
        r->guards[2] != guard || r->guards[3] != guard)
        r->failed |= GUARDS;

    if (end_hash(UncachedAddr(area(END_COMMANDS)), END_SYNC_BYTES / 4) != r->next_commands ||
        end_hash(UncachedAddr(area(COMMANDS)), (r->old_end - r->old_start) / 4) != r->old_commands)
        r->failed |= GUARDS;
}

#include "rdp_owner_paint.inc"

OWNER_END_CODE static bool end_trial(struct end_run *r, bool reverse, size_t code_bytes,
                                     bool (*observe)(struct end_run *))
{
    if (!prime()) {
        r->failed |= SETUP;
        return false;
    }
    uint32_t ends[OFFERS];
    build_fetch_dma_list(ends, false, reverse);
    end_build();
    r->old_start = bus(area(COMMANDS));
    r->old_end = ends[SHORT_SP_GROUPS + 1];
    r->next_start = bus(area(END_COMMANDS));
    r->next_end = r->next_start + END_SYNC_BYTES;
    r->old_commands = end_hash(area(COMMANDS), (r->old_end - r->old_start) / 4);
    r->next_commands = end_hash(area(END_COMMANDS), END_SYNC_BYTES / 4);
    r->vi_control = vi[0];
    r->horizontal = vi[9];
    r->vertical = vi[10];

    for (size_t i = 0; i < code_bytes; i += 32)
        __asm__ volatile("cache 0x14,0(%0)" :: "r"(end_report.sample_pc + i) : "memory");
    if (!short_row_wait_line(ROW_PHASE - 2) || !short_row_wait_line(ROW_PHASE)) {
        r->failed |= SETUP;
        return false;
    }
    dpc[DPC_START] = r->old_start;
    dma_barrier();
    inflight = true;
    r->epoch = TICKS_READ();
    r->beam = vi[4];

    if ((r->beam & 0x3fe) != ROW_PHASE)
        r->failed |= SETUP;
    for (unsigned i = 0; i < FETCH_OFFERS; ++i) {
        struct offer o = {
            .target = SHORT_SP_FIRST + i * FETCH_STEP,
            .end = i ? ends[i + (i + 1 == FETCH_OFFERS)] : r->old_start + 8 + FETCH_BURST,
        };
        offer_end(&o, r->epoch);
        r->old_offers[i] = o.write;

        if (o.write.lo - o.target > FETCH_MATCH_SLACK)
            r->failed |= SCHEDULE;
        if (o.after.end != o.end || (o.after.status & FREEZE) ||
            ((o.before.mi | (i + 1 == FETCH_OFFERS ? 0 : o.after.mi)) & MI_DP))
            r->failed |= REGISTER_STATE;
    }
    r->old_fetched.lo = r->old_dp.lo = r->old_offers[FETCH_OFFERS - 1].lo;
    const bool complete = observe(r);
    if (!complete)
        r->failed |= COMPLETION;
    else
        inflight = false;
    end_read_pixels(r);

    if (r->old_color != 0x438d4965 || r->old_depth != 0x16f0eec5)
        r->failed |= DRAW;
    return complete;
}

#include "rdp_owner_fifo.inc"
#include "rdp_successor_primer.inc"

OWNER_END_CODE static void terminal_owner_profile(struct accu_result *result)
{
    const unsigned profile = accu_test_argument();
    if (profile == PRIMER_SCOPE) {
        successor_primer(result);
        return;
    }
    if (profile == ACCU_RDP_OWNER_FIFO_SCOPE) {
        fifo_profile(result);
        return;
    }

    if (profile != ACCU_RDP_OWNER_END_SCOPE && profile != ACCU_RDP_OWNER_PAINT_SCOPE) {
        /* Keep the established cold runner as its own linked entry. */
        void (*legacy)(struct accu_result *) = terminal_owner;
        __asm__ volatile("" : "+r"(legacy));
        legacy(result);
        return;
    }
    owner_visits = 0;
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }

    memset(&end_report, 0, sizeof end_report);
    const bool paint = profile == ACCU_RDP_OWNER_PAINT_SCOPE;
    end_report.magic = paint ? END_PAINT_MAGIC : END_MAGIC;
    end_report.version = 1;
    end_report.rows = END_ROWS;
    end_report.stride = sizeof(struct end_run);
    end_report.sample_pc = (uintptr_t)ACCU_SCRATCH(rdp_owner_end_code);
    end_report.write_pc = end_report.sample_pc + 4 * (accu_owner_end_write - accu_owner_end_sample);
    const size_t bytes = 4 * (accu_owner_end_program_end - accu_owner_end_sample);

    if (bytes > ACCU_rdp_owner_end_code_BYTES || !idle(result) || !prepare(result)) {
        end_report.flags = SETUP;
        goto export;
    }
    for (unsigned i = 0; i < 14; ++i)
        owner_saved_vi[i] = vi[i];
    accu_on_cleanup(restore_owner);
    accu_install_code(ACCU_SCRATCH(rdp_owner_end_code), accu_owner_end_sample, bytes);
    struct dmem_bw_video video;
    accu_dmem_bw_video(&video, true, false);

    for (unsigned visit = 0; visit < FETCH_COHORTS; ++visit) {
        const bool visible = visit >= FETCH_VISITS, reverse = visit & 1;
        if (!reverse && !short_row_video(video.scanout, visible)) {
            end_report.flags |= SETUP;
            break;
        }
        for (unsigned pass = 0; pass < END_ARMS; ++pass) {
            const unsigned arm = reverse ? END_ARMS - pass - 1 : pass;
            struct end_run *const r = &end_report.run[visit * END_ARMS + arm];
            r->visit = visit;
            r->arm = arm;
            r->sequence = visit * END_ARMS + pass + 1;
            end_report.complete += end_trial(r, reverse, bytes, paint ? paint_observe : end_observe);
            end_report.flags |= r->failed;
            if (inflight)
                goto export;
        }
    }
export:
    data_cache_hit_writeback(&end_report, sizeof end_report);

    accu_probe_capture(RDP_TERMINAL_OWNER_ID, &end_report, sizeof end_report);
    if (result->kind != ACCU_SKIPPED)
        accu_exact(result, end_report.flags, 0);
}
