#include "rdp_owner_fifo.h"

#define OWNER_FIFO_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.5.rdp_owner_fifo")))

enum { FIFO_SHORT, FIFO_LOADED, FIFO_QUEUED };
enum {
    FIFO_MAGIC = 0x52534533, /* RSE3 */
    FIFO_X = 16, FIFO_Y = 16, FIFO_WIDTH = 208, FIFO_HEIGHT = 52,
    FIFO_TAIL_AGE = 128, FIFO_PAYLOADS = 4, FIFO_OLD_MAX = 0x1e00,
};

struct fifo_probe {
    struct bracket old_fetch, before;
    uint32_t before_current, before_status, mi_before, offer_hi;
    uint32_t first_hi, first_current, first_status, mi_after, after_hi;
    struct bracket advance;
    uint32_t advance_current;
};

struct fifo_run {
    struct end_run end;
    struct fifo_probe probe;
    uint32_t payload, prelude_end;
    struct bracket prelude_fetch;
    uint32_t prelude_status, prelude_mi, covered;
};

struct fifo_payload {
    uint32_t bytes;
    uint8_t commands[FIFO_OLD_MAX];
};

struct fifo_packet {
    uint32_t magic, version, rows, complete, flags, stride, sample_pc, end_pc;
    uint8_t successor[END_SYNC_BYTES];
    struct fifo_payload old[FIFO_PAYLOADS];
    struct fifo_run run[END_ROWS];
};

#define fifo_report (*(struct fifo_packet *)ACCU_SCRATCH(rdp_owner_fifo_report))
#define fifo_live (*(struct fifo_run *)(void *)end_report.run)
ACCU_SCRATCH_CHECK(rdp_owner_fifo_code, FIFO_CODE_BYTES, 32);
ACCU_SCRATCH_CHECK(rdp_owner_fifo_report, 0xd000, 32);
ACCU_SCRATCH_BEFORE(rdp_owner_end_code, rdp_owner_fifo_code);
ACCU_SCRATCH_BEFORE(rdp_owner_fifo_code, rdp_owner_fifo_report);
_Static_assert(sizeof fifo_report <= ACCU_rdp_owner_fifo_report_BYTES &&
               offsetof(struct end_packet, run) + sizeof fifo_live <= ACCU_rdp_owner_end_report_BYTES &&
               sizeof(struct fifo_probe) == FIFO_SAMPLE_BYTES && sizeof(struct fifo_run) == 984 &&
               offsetof(struct fifo_probe, before) == FIFO_BEFORE_LO &&
               offsetof(struct fifo_probe, offer_hi) == FIFO_OFFER_HI &&
               offsetof(struct fifo_probe, advance) == FIFO_ADVANCE_LO &&
               FIFO_SUCCESSOR_BYTES == END_PAYLOAD_BYTES &&
               FETCH_BURST + 48 + SHORT_SP_GROUPS * (40 + GROUP_DRAWS * TRIANGLE_WORDS * 4) <= FIFO_OLD_MAX,
               "RSE3 fixed sampler, payload and report layout");

extern const uint32_t accu_owner_fifo_program[], accu_owner_fifo_program_end[];
extern const uint32_t accu_owner_fifo_end_write[];

static OWNER_FIFO_CODE void fifo_warm(void)
{
    const uintptr_t base = (uintptr_t)ACCU_SCRATCH(rdp_owner_fifo_code);
    for (unsigned i = 0; i < FIFO_CODE_BYTES; i += 32)
        __asm__ volatile("cache 0x14,0(%0)" :: "r"(base + i) : "memory");
    dma_barrier();
}

static inline bool fifo_lower(const struct end_run *r, uint32_t current)
{
    return current >= r->next_start && current <= r->next_start + END_PAYLOAD_BYTES && !(current & 7);
}

static inline __attribute__((always_inline)) uint32_t fifo_elapsed(uint32_t stamp, uint32_t epoch)
{
    return stamp ? stamp - epoch : 0;
}

static OWNER_FIFO_CODE bool fifo_observe(struct end_run *r)
{
    struct fifo_probe *const p = &fifo_live.probe;
    const bool queued = r->arm == FIFO_QUEUED;
    const uint32_t gate = queued ? r->epoch + r->old_offers[FETCH_OFFERS - 1].hi + PAINT_QUEUE_AGE : 0;
    const uintptr_t code = (uintptr_t)ACCU_SCRATCH(rdp_owner_fifo_code);
    fifo_warm();
    ((void (*)(struct fifo_probe *, uint32_t, uint32_t, uint32_t))code)(p, r->old_end, r->next_start, gate);
    if (!p->offer_hi)
        return false;

    p->old_fetch.lo = fifo_elapsed(p->old_fetch.lo, r->epoch);
    p->old_fetch.hi = fifo_elapsed(p->old_fetch.hi, r->epoch);
    p->before.lo = fifo_elapsed(p->before.lo, r->epoch);
    p->before.hi = fifo_elapsed(p->before.hi, r->epoch);
    p->offer_hi = fifo_elapsed(p->offer_hi, r->epoch);
    p->first_hi = fifo_elapsed(p->first_hi, r->epoch);
    p->after_hi = fifo_elapsed(p->after_hi, r->epoch);
    p->advance.lo = fifo_elapsed(p->advance.lo, r->epoch);
    p->advance.hi = fifo_elapsed(p->advance.hi, r->epoch);

    const bool observed = queued ?
        p->before_current >= r->old_start && p->before_current < r->old_end &&
        p->first_current >= r->old_start && p->first_current < r->old_end :
        p->before_current == r->old_end && (p->before_status & OWNER_PIPE_BUSY) && fifo_lower(r, p->first_current);
    if (!observed || ((p->mi_before | p->mi_after) & MI_DP))
        r->failed |= PAINT_APERTURE;
    if ((p->before_status | p->first_status) & FREEZE)
        r->failed |= REGISTER_STATE;
    if (p->old_fetch.hi)
        r->old_fetched = (struct bracket){p->old_fetch.lo ? p->old_fetch.lo : r->old_fetched.lo, p->old_fetch.hi};

    struct end_offer *const o = &r->stage[END_PAYLOAD];
    o->target = r->next_start + END_PAYLOAD_BYTES;
    o->write = (struct end_write){{p->before.hi, p->offer_hi}, p->mi_before, p->mi_after};
    if (!((p->mi_before | p->mi_after) & MI_DP))
        r->pre_old |= 1u << END_PAYLOAD;
    else
        r->old_dp.lo = p->before.lo;
    if (p->advance.hi && p->advance_current == o->target)
        o->fetched = p->advance;
    end_sample(r->epoch, &o->after);
    if (!p->advance.hi) {
        while (!p->advance.hi) {
            paint_note_old(r, &o->after);
            if (o->after.current > r->next_start && fifo_lower(r, o->after.current)) {
                p->advance.hi = o->after.count.hi;
                p->advance_current = o->after.current;
                break;
            }
            if (o->after.count.hi >= END_LIMIT)
                return false;
            p->advance.lo = o->after.count.lo;
            end_sample(r->epoch, &o->after);
        }
    }
    if (!paint_wait_payload(r) || !end_ack(r, &r->old_ack, &r->after_old_ack))
        return false;
    if (r->after_old_ack.start != r->next_start || r->after_old_ack.current != o->target ||
        r->after_old_ack.end != o->target)
        r->failed |= REGISTER_STATE;

    const volatile uint32_t *const marker = owner_marker();
    r->pre_sync.lo = TICKS_READ() - r->epoch;
    r->before_sync[0] = marker[0];
    r->before_sync[1] = marker[16];
    r->before_sync[2] = marker[24];
    r->pre_sync.hi = TICKS_READ() - r->epoch;
    if (!end_offer_stage(r, END_SYNC, END_SYNC_BYTES, o->target, false) ||
        !end_ack(r, &r->new_ack, &r->after_new_ack))
        return false;
    return r->after_new_ack.current == r->next_end && r->after_new_ack.end == r->next_end &&
           !(r->after_new_ack.status & (DPC_BUSY | FREEZE));
}

static OWNER_FIFO_CODE void fifo_build(void)
{
    struct end_run *const r = &fifo_live.end;
    uint32_t *const base = area(COMMANDS);
    uint32_t *p = base;
    const uint64_t combiner = RDPQ_COMBINER_TEX_SHADE;
    command(&p, 0xe7000000, 0);
    memset(p, 0, FETCH_BURST);
    p += FETCH_BURST / 4;
    command(&p, 0xfc000000 | ((combiner >> 32) & 0xffffff), (uint32_t)combiner);
    command(&p, 0xef882c3f, 0x00552078);
    command(&p, 0xf5101000, 0x00080200);
    command(&p, 0xf2000000, (31 * 4 << 12) | 4);
    command(&p, 0xe7000000, 0);
    command(&p, 0xfd10001f, bus(area(TEXTURE)));
    command(&p, 0xf5100000, 0x07000000);
    command(&p, 0xe6000000, 0);
    command(&p, 0xf3000000, 0x07000000 | (63 << 12) | 256);
    const unsigned bottom = (FIFO_Y + FIFO_HEIGHT) * 4;
    const unsigned right = (FIFO_X + FIFO_WIDTH) << 16;
    const uint32_t triangle[TRIANGLE_WORDS] = {
        [0] = 0x0f800000 | bottom, [1] = (bottom << 16) | (FIFO_Y * 4),
        [2] = right, [4] = FIFO_X << 16, [6] = right,
        [8] = 0x00f00000, [9] = 0x000000ff, [25] = 0x40000000, [40] = 0x59000000,
    };
    memcpy(p, triangle, sizeof triangle);
    p += TRIANGLE_WORDS;
    fifo_live.prelude_end = bus(p);
    if (r->arm == FIFO_LOADED) {
        memcpy(p, triangle, sizeof triangle);
        p += TRIANGLE_WORDS;
    }
    command(&p, 0xe9000000, 0);
    r->old_start = bus(base);
    r->old_end = bus(p);
    data_cache_hit_writeback(base, (p - base) * sizeof *p);
    dma_barrier();
    r->old_commands = end_hash(UncachedAddr(base), p - base);
}

static OWNER_FIFO_CODE bool fifo_terminal(size_t sample_bytes)
{
    struct end_run *const r = &fifo_live.end;
    if (!prime())
        return false;
    fifo_build();
    end_build();
    r->next_start = bus(area(END_COMMANDS));
    r->next_end = r->next_start + END_SYNC_BYTES;
    r->next_commands = end_hash(UncachedAddr(area(END_COMMANDS)), END_SYNC_BYTES / 4);
    r->vi_control = vi[0];
    r->horizontal = vi[9];
    r->vertical = vi[10];
    for (size_t i = 0; i < sample_bytes; i += 32)
        __asm__ volatile("cache 0x14,0(%0)" :: "r"(end_report.sample_pc + i) : "memory");
    if (!short_row_wait_line(ROW_PHASE - 2) || !short_row_wait_line(ROW_PHASE))
        return false;
    dpc[DPC_START] = r->old_start;
    dma_barrier();
    inflight = true;
    r->epoch = TICKS_READ();
    r->beam = vi[4];
    if ((r->beam & 0x3fe) != ROW_PHASE)
        r->failed |= SETUP;
    struct end_write write;
    wait_until(r->epoch, SHORT_SP_FIRST);
    end_write(r, &write, &dpc[DPC_END], fifo_live.prelude_end, 0);
    r->old_offers[0] = write.count;
    struct end_state s;
    do {
        end_sample(r->epoch, &s);
        if (s.current == fifo_live.prelude_end) {
            fifo_live.prelude_fetch.hi = s.count.hi;
            break;
        }
        fifo_live.prelude_fetch.lo = s.count.lo;
    } while (s.count.hi < END_LIMIT);
    if (!fifo_live.prelude_fetch.hi)
        return false;
    fifo_live.prelude_status = s.status;
    fifo_live.prelude_mi = s.mi_before | s.mi_after;
    if (!(s.status & OWNER_PIPE_BUSY) || end_pending(&s))
        r->failed |= PAINT_APERTURE;
    wait_until(r->epoch, fifo_live.prelude_fetch.hi + FIFO_TAIL_AGE);
    end_write(r, &write, &dpc[DPC_END], r->old_end, 0);
    r->old_offers[FETCH_OFFERS - 1] = write.count;
    r->old_fetched.lo = r->old_dp.lo = write.count.lo;
    if (!fifo_observe(r))
        return false;
    inflight = false;
    end_read_pixels(r);

    const volatile uint32_t *const color = UncachedAddr(area(COLOR));
    const volatile uint32_t *const depth = UncachedAddr(area(DEPTH));
    for (unsigned y = 0; y < HEIGHT; ++y)
        for (unsigned x = 0; x < WIDTH; x += 2) {
            const unsigned i = (y * WIDTH + x) / 2;
            const bool covered = x >= FIFO_X && x < FIFO_X + FIFO_WIDTH &&
                                 y >= FIFO_Y && y < FIFO_Y + FIFO_HEIGHT;
            const bool painted = color[i] != clear_color && depth[i] != clear_depth;
            fifo_live.covered += painted;
            if ((covered && !painted) || (!covered && (color[i] != clear_color || depth[i] != clear_depth)))
                r->failed |= DRAW;
        }
    return true;
}

static OWNER_FIFO_CODE void fifo_keep_payload(void)
{
    struct fifo_run *const live = &fifo_live;
    struct end_run *const r = &live->end;
    live->payload = r->arm == FIFO_QUEUED ? FIFO_QUEUED + (r->visit & 1) : r->arm;
    struct fifo_payload *const old = &fifo_report.old[live->payload];
    const unsigned bytes = r->old_end - r->old_start;
    const void *const data = UncachedAddr(area(COMMANDS));
    if (!bytes || bytes > sizeof old->commands) {
        r->failed |= GUARDS;
        return;
    }
    if (!old->bytes) {
        old->bytes = bytes;
        memcpy(old->commands, data, bytes);
    } else if (old->bytes != bytes || memcmp(old->commands, data, bytes)) {
        r->failed |= GUARDS;
    }
    if (r->sequence == 1)
        memcpy(fifo_report.successor, UncachedAddr(area(END_COMMANDS)), END_SYNC_BYTES);
    else if (memcmp(fifo_report.successor, UncachedAddr(area(END_COMMANDS)), END_SYNC_BYTES))
        r->failed |= GUARDS;
}

static OWNER_FIFO_CODE void fifo_profile(struct accu_result *result)
{
    owner_visits = 0;
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    memset(&fifo_report, 0, sizeof fifo_report);
    fifo_report.magic = FIFO_MAGIC;
    fifo_report.version = 1;
    fifo_report.rows = END_ROWS;
    fifo_report.stride = sizeof(struct fifo_run);
    fifo_report.sample_pc = (uintptr_t)ACCU_SCRATCH(rdp_owner_fifo_code);
    fifo_report.end_pc = fifo_report.sample_pc + 4 * (accu_owner_fifo_end_write - accu_owner_fifo_program);
    end_report.sample_pc = (uintptr_t)ACCU_SCRATCH(rdp_owner_end_code);
    end_report.write_pc = end_report.sample_pc + 4 * (accu_owner_end_write - accu_owner_end_sample);
    const size_t bytes = 4 * (accu_owner_end_program_end - accu_owner_end_sample);
    if (4 * (accu_owner_fifo_program_end - accu_owner_fifo_program) != FIFO_CODE_BYTES ||
        bytes > ACCU_rdp_owner_end_code_BYTES || !idle(result) || !prepare(result)) {
        fifo_report.flags = SETUP;
        goto export;
    }
    for (unsigned i = 0; i < 14; ++i)
        owner_saved_vi[i] = vi[i];
    accu_on_cleanup(restore_owner);
    accu_install_code(ACCU_SCRATCH(rdp_owner_end_code), accu_owner_end_sample, bytes);
    accu_install_code(ACCU_SCRATCH(rdp_owner_fifo_code), accu_owner_fifo_program, FIFO_CODE_BYTES);
    struct dmem_bw_video video;
    accu_dmem_bw_video(&video, true, false);
    for (unsigned visit = 0; visit < FETCH_COHORTS; ++visit) {
        const bool visible = visit >= FETCH_VISITS, reverse = visit & 1;
        if (!reverse && !short_row_video(video.scanout, visible)) {
            fifo_report.flags |= SETUP;
            break;
        }
        for (unsigned pass = 0; pass < END_ARMS; ++pass) {
            const unsigned arm = reverse ? END_ARMS - pass - 1 : pass;
            memset(&fifo_live, 0, sizeof fifo_live);
            struct end_run *const r = &fifo_live.end;
            r->visit = visit;
            r->arm = arm;
            r->sequence = visit * END_ARMS + pass + 1;
            const bool complete = arm == FIFO_QUEUED ? end_trial(r, reverse, bytes, fifo_observe) : fifo_terminal(bytes);
            fifo_report.complete += complete;
            if (complete)
                fifo_keep_payload();
            else
                r->failed |= COMPLETION;
            fifo_report.run[visit * END_ARMS + arm] = fifo_live;
            fifo_report.flags |= r->failed;
            if (inflight)
                goto export;
        }
        const struct end_run *const short_run = &fifo_report.run[visit * END_ARMS + FIFO_SHORT].end;
        const struct end_run *const loaded = &fifo_report.run[visit * END_ARMS + FIFO_LOADED].end;
        if (short_run->old_color != loaded->old_color || short_run->old_depth != loaded->old_depth)
            fifo_report.flags |= DRAW;
    }
export:
    data_cache_hit_writeback(&fifo_report, sizeof fifo_report);
    accu_probe_capture(RDP_TERMINAL_OWNER_ID, &fifo_report, sizeof fifo_report);
    if (result->kind != ACCU_SKIPPED)
        accu_exact(result, fifo_report.flags, 0);
}
