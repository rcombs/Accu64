#include "si_repeat_layout.h"

#define REPEAT_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.3.zz_si_repeat")))
#define REPEAT_DATA __attribute__((section(".rodata.accu64.after_scopes.final.3.zz_si_repeat")))

enum {
    REPEAT_MAGIC = 0x53535433, REPEAT_VISITS = 2, REPEAT_TAPS = 2, REPEAT_COUNT = 5,
    REPEAT_BAD_TAG = 128, REPEAT_BAD_APERTURE = 256, REPEAT_BAD_CPU = 512, REPEAT_BAD_RECOVERY = 1024,
};
enum { REPEAT_COPY, REPEAT_INDEPENDENT, REPEAT_SHAM };
enum { REPEAT_SAME, REPEAT_OTHER };
enum { REPEAT_CACHED, REPEAT_UNCACHED };

struct repeat_profile {
    uint16_t target, dispatch, delay;
    uint8_t work, row, issuer;
};

/* The dispatch delay ends before the aligned address/length offer.
   Keep actual measured offer ages for all comparisons. */
static const struct repeat_profile repeat_profiles[] REPEAT_DATA = {
    {128, 120, 0, REPEAT_COPY, REPEAT_SAME, REPEAT_CACHED},
    {128, 120, 0, REPEAT_INDEPENDENT, REPEAT_SAME, REPEAT_CACHED},
    {128, 120, 0, REPEAT_SHAM, REPEAT_SAME, REPEAT_CACHED},
    {350, 342, 0, REPEAT_COPY, REPEAT_SAME, REPEAT_CACHED},
    {350, 342, 0, REPEAT_INDEPENDENT, REPEAT_SAME, REPEAT_CACHED},
    {350, 342, 0, REPEAT_SHAM, REPEAT_SAME, REPEAT_CACHED},
    {350, 342, 192, REPEAT_COPY, REPEAT_SAME, REPEAT_CACHED},
    {350, 342, 192, REPEAT_SHAM, REPEAT_SAME, REPEAT_CACHED},
    {512, 504, 0, REPEAT_COPY, REPEAT_SAME, REPEAT_CACHED},
    {512, 504, 0, REPEAT_INDEPENDENT, REPEAT_SAME, REPEAT_CACHED},
    {512, 504, 0, REPEAT_SHAM, REPEAT_SAME, REPEAT_CACHED},
    {4096, 4088, 0, REPEAT_COPY, REPEAT_SAME, REPEAT_CACHED},
    {4096, 4088, 0, REPEAT_SHAM, REPEAT_SAME, REPEAT_CACHED},
    {350, 342, 0, REPEAT_COPY, REPEAT_OTHER, REPEAT_CACHED},
    {350, 342, 0, REPEAT_INDEPENDENT, REPEAT_OTHER, REPEAT_CACHED},
    {350, 268, 0, REPEAT_COPY, REPEAT_SAME, REPEAT_UNCACHED},
    {350, 268, 0, REPEAT_INDEPENDENT, REPEAT_SAME, REPEAT_UNCACHED},
    {350, 268, 0, REPEAT_SHAM, REPEAT_SAME, REPEAT_UNCACHED},
};
enum {
    REPEAT_PROFILES = sizeof repeat_profiles / sizeof *repeat_profiles,
    REPEAT_PER_VISIT = 2 * REPEAT_PROFILES * REPEAT_TAPS,
    REPEAT_ROWS = REPEAT_VISITS * REPEAT_PER_VISIT,
};

struct repeat_loop {
    uint32_t buffer, target, expected, dispatch, delay, tap, issuer, iterations;
    struct stream_count prior_offer, idle;
    uint32_t prior_busy, prior_status;
    struct stream_count load, store, offer, edge;
    uint32_t edge_negative, edge_value, copied, complete, issuer_tag, poll_tag;
};
struct repeat_row {
    struct repeat_loop loop;
    uint32_t sequence, flags, mask, nominal, work, row, alias;
    uint32_t upload_done, stored, untouched;
    struct si_bus_sample before, after, ack;
    uint32_t reply[WORDS];
};
struct repeat_report {
    uint32_t magic, stride, rows, completed, failed, connected, unsupported;
    uint32_t buffer, same, other, code, issuer, issue_pc, poll, load_pc, store_pc, bytes;
    uint32_t masked_status, mi_mask, vi_control, ai_len;
    uint32_t uploads[2][WORDS];
    struct repeat_row runs[REPEAT_VISITS][REPEAT_PER_VISIT];
};
#define repeat_packet (*(struct repeat_report *)ACCU_SCRATCH(probe_packet))

ACCU_SCRATCH_CHECK(si_repeat_other, 0x10, 16);
ACCU_SCRATCH_BEFORE(si_repeat_other, si_scratch);
_Static_assert(sizeof(struct repeat_loop) == SI_REPEAT_LOOP_BYTES &&
               offsetof(struct repeat_loop, prior_offer) == SI_REPEAT_PREVIOUS &&
               offsetof(struct repeat_loop, idle) == SI_REPEAT_IDLE &&
               offsetof(struct repeat_loop, prior_busy) == SI_REPEAT_BUSY &&
               offsetof(struct repeat_loop, load) == SI_REPEAT_LOAD &&
               offsetof(struct repeat_loop, store) == SI_REPEAT_STORE &&
               offsetof(struct repeat_loop, offer) == SI_REPEAT_OFFER &&
               offsetof(struct repeat_loop, edge) == SI_REPEAT_EDGE &&
               offsetof(struct repeat_loop, issuer_tag) == SI_REPEAT_TAG &&
               offsetof(struct repeat_report, runs) == 212 &&
               sizeof repeat_packet <= ACCU_probe_packet_BYTES, "SST3 packet and observer layout");

extern const uint32_t accu_si_repeat[], accu_si_repeat_end[], accu_si_repeat_issuer[];
extern const uint32_t accu_si_repeat_rd64b[], accu_si_repeat_poll[];
extern const uint32_t accu_si_repeat_load[], accu_si_repeat_xor[], accu_si_repeat_store[];
extern const uint32_t accu_si_repeat_patch[];

REPEAT_CODE static bool repeat_install(unsigned work)
{
    uint32_t *const code = (void *)ACCU_SCRATCH(si_stream_code);
    const size_t bytes = (accu_si_repeat_end - accu_si_repeat) * sizeof(uint32_t);
    if (bytes > ACCU_si_stream_code_BYTES)
        return false;
    accu_install_code(code, accu_si_repeat, bytes);
    if (work == REPEAT_SHAM) {
        accu_install_code(code + (accu_si_repeat_load - accu_si_repeat), accu_si_repeat_patch, 4);
        accu_install_code(code + (accu_si_repeat_store - accu_si_repeat), accu_si_repeat_patch + 2, 4);
    } else if (work == REPEAT_INDEPENDENT) {
        accu_install_code(code + (accu_si_repeat_xor - accu_si_repeat), accu_si_repeat_patch + 1, 4);
    }
    return true;
}

static bool repeat_valid_tag(uint32_t tag, uint32_t pc)
{
    return (tag & 0xc0) == 0x80 && (tag & 0x0fffff00) == ((pc & 0x1ffff000) >> 4);
}

static uint32_t repeat_sentinel(unsigned lane)
{
    return 0xb65129aeu ^ (lane * 0x01020408u);
}

REPEAT_CODE static unsigned repeat_apertures(const struct repeat_loop *s)
{
    const uint32_t base = s->prior_offer.lo;
    const uint32_t prior_hi = s->prior_offer.hi - base;
    const uint32_t busy = s->prior_busy - base;
    const uint32_t idle_lo = s->idle.lo - base, idle_hi = s->idle.hi - base;
    const uint32_t load_lo = s->load.lo - base, load_hi = s->load.hi - base;
    const uint32_t store_lo = s->store.lo - base, store_hi = s->store.hi - base;
    const uint32_t next_lo = s->offer.lo - base, next_hi = s->offer.hi - base;
    const uint32_t negative = s->edge_negative - base, lo = s->edge.lo - base, hi = s->edge.hi - base;
    if (!s->prior_busy || !s->edge_negative ||
        !(prior_hi <= busy && busy <= idle_lo && idle_lo <= idle_hi &&
          idle_hi <= load_lo && load_lo <= load_hi && load_hi <= store_lo &&
          store_lo <= store_hi && store_hi <= next_lo && next_lo <= next_hi &&
          next_hi <= negative && negative <= lo && lo <= hi) ||
        next_lo - idle_hi < s->dispatch || load_lo - idle_hi < s->delay ||
        idle_hi >= WINDOW_COUNT || hi - next_lo >= WINDOW_COUNT)
        return REPEAT_BAD_APERTURE;
    return 0;
}

REPEAT_CODE static uint32_t repeat_run(struct repeat_row *r, const uint32_t *upload)
{
    volatile struct si_scratch *const work = uncached_scratch();
    volatile uint32_t *const zones[2] = {
        work->right, UncachedAddr(ACCU_SCRATCH(si_repeat_other)),
    };
    for (unsigned zone = 0; zone < 2; ++zone)
        for (unsigned i = 0; i < 4; ++i)
            zones[zone][i] = repeat_sentinel(i);
    fence();
    if (!repeat_install(r->work) || !stage_controller_read(r->mask, JOYBUS_READ))
        return STREAM_SETUP;
    r->upload_done = count_now();
    r->before = sample_si_bus(0);
    ((void (*)(struct repeat_loop *))ACCU_SCRATCH(si_stream_code))(&r->loop);
    if (r->loop.complete != 1 || !wait_completion())
        return STREAM_TIMEOUT;
    r->after = sample_si_bus(0);
    acknowledge();
    r->ack = sample_si_bus(0);
    uint32_t failed = repeat_apertures(&r->loop);
    if (r->before.status & (SI_BUSY | SI_INTERRUPT) || r->before.mi & MI_SI ||
        (r->loop.prior_status & (SI_BUSY | SI_INTERRUPT)) != SI_INTERRUPT ||
        (r->loop.tap ? !(r->loop.edge_value & MI_SI) :
                       (r->loop.edge_value & (SI_BUSY | SI_INTERRUPT)) != SI_INTERRUPT) ||
        (r->after.status & (SI_BUSY | SI_INTERRUPT)) != SI_INTERRUPT || !(r->after.mi & MI_SI) ||
        r->ack.status & (SI_BUSY | SI_INTERRUPT) || r->ack.mi & MI_SI ||
        ((r->before.status ^ r->ack.status) & SI_ERROR))
        failed |= STREAM_IRQ;
    if (r->after.cursor != repeat_packet.buffer + 56 || r->ack.cursor != repeat_packet.buffer + 56)
        failed |= STREAM_CURSOR;
    if (!repeat_valid_tag(r->loop.issuer_tag, repeat_packet.issuer) ||
        !repeat_valid_tag(r->loop.poll_tag, repeat_packet.poll))
        failed |= REPEAT_BAD_TAG;
    r->stored = zones[r->row][1];
    for (unsigned zone = 0; zone < 2; ++zone)
        for (unsigned i = 0; i < 4; ++i) {
            if (zone == r->row && i == 1)
                continue;
            r->untouched += zones[zone][i] != repeat_sentinel(i);
        }
    const uint32_t expected_store = r->work == REPEAT_SHAM ? repeat_sentinel(1) : r->loop.expected ^ 2;
    if (r->stored != expected_store || r->untouched || r->loop.copied != r->loop.expected)
        failed |= REPEAT_BAD_CPU;
    if (check_buttons(work->left, r->mask, ALL_PORTS, true))
        failed |= STREAM_REPLY;
    for (unsigned i = 0; i < WORDS; ++i) {
        r->reply[i] = work->left[i];
        if (upload[i] != work->packet[i])
            failed |= STREAM_SETUP;
    }
    return failed;
}

/* Compare the two bounded edges in the unchanged dependent, cached arm.
   Grade a resolved recovery effect, without assigning a service constant. */
REPEAT_CODE static void repeat_check_recovery(struct repeat_report *report)
{
    for (unsigned visit = 0; visit < REPEAT_VISITS; ++visit)
        for (unsigned mask = 0; mask < 2; ++mask)
            for (unsigned tap = 0; tap < REPEAT_TAPS; ++tap) {
                struct repeat_row *short_arm = NULL, *rested_arm = NULL;
                for (unsigned p = 0; p < REPEAT_PROFILES; ++p) {
                    const unsigned i = (mask * REPEAT_PROFILES + p) * REPEAT_TAPS + tap;
                    struct repeat_row *r = &report->runs[visit][i];
                    if (r->work != REPEAT_COPY || r->row || r->alias || r->loop.delay)
                        continue;
                    if (r->nominal == 350)
                        short_arm = r;
                    if (r->nominal == 4096)
                        rested_arm = r;
                }
                if (!short_arm || !rested_arm) {
                    report->failed |= STREAM_SETUP;
                    continue;
                }
                const struct repeat_loop *a = &short_arm->loop, *b = &rested_arm->loop;
                if (short_arm->flags || rested_arm->flags)
                    continue;
                if (a->edge_negative - a->offer.hi <= b->edge.hi - b->offer.lo) {
                    short_arm->flags |= REPEAT_BAD_RECOVERY;
                    report->failed |= REPEAT_BAD_RECOVERY;
                }
            }
}

REPEAT_CODE static void si_read_repeat(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!claim_si(result))
        return;
    accu_probe_save_video();
    accu_on_cleanup(release_si_and_restore_video);

    struct repeat_report *const report = &repeat_packet;
    memset(report, 0, sizeof *report);
    report->magic = REPEAT_MAGIC;
    report->stride = sizeof(struct repeat_row);
    report->rows = REPEAT_ROWS;
    report->buffer = physical(uncached_scratch()->left);
    report->same = physical(uncached_scratch()->right + 1);
    report->other = physical(ACCU_SCRATCH(si_repeat_other) + 4);
    report->code = (uintptr_t)ACCU_SCRATCH(si_stream_code);
    report->issuer = report->code + sizeof(uint32_t) * (accu_si_repeat_issuer - accu_si_repeat);
    report->issue_pc = report->code + sizeof(uint32_t) * (accu_si_repeat_rd64b - accu_si_repeat);
    report->poll = report->code + sizeof(uint32_t) * (accu_si_repeat_poll - accu_si_repeat);
    report->load_pc = report->code + sizeof(uint32_t) * (accu_si_repeat_load - accu_si_repeat);
    report->store_pc = report->code + sizeof(uint32_t) * (accu_si_repeat_store - accu_si_repeat);
    report->bytes = sizeof(uint32_t) * (accu_si_repeat_end - accu_si_repeat);

    uint32_t sr;
    __asm__ volatile("mfc0 %0,$12" : "=r"(sr));
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(sr & ~1u) : "memory");
    __asm__ volatile("mfc0 %0,$12" : "=r"(report->masked_status));
    report->mi_mask = *mi_mask;
    struct joybus_info info;
    struct accu_si_poll_window count;
    if (!accu_probe_quiet_ntsc_video() || detect_controllers(ALL_PORTS, &info, &count) ||
        ((report->buffer ^ report->same) & ~0x7ffu) || (report->same ^ report->other) != 0x800) {
        report->failed = STREAM_SETUP;
        goto done;
    }
    report->vi_control = *(volatile const uint32_t *)0xa4400000u;
    report->ai_len = *(volatile const uint32_t *)0xa4500004u;
    if (report->vi_control || report->ai_len) {
        report->failed = STREAM_SETUP;
        goto done;
    }
    report->connected = info.connected;
    report->unsupported = info.unsupported;
    if (info.connected != ALL_PORTS || info.unsupported) {
        __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(sr) : "memory");
        accu_skip(result, ACCU_SKIP_CONTROLLER_FIXTURE | (ALL_PORTS & ~info.connected));
        return;
    }

    for (unsigned mask = 0; mask < 2; ++mask) {
        uint8_t *const bytes = (void *)report->uploads[mask];
        for (unsigned i = 0; i < PACKET_BYTES; ++i)
            bytes[i] = controller_packet_byte(i, mask ? ALL_PORTS : 0, JOYBUS_READ);
    }
    for (unsigned visit = 0; visit < REPEAT_VISITS; ++visit)
        for (unsigned arm = 0; arm < REPEAT_PER_VISIT; ++arm) {
            const unsigned i = visit ? REPEAT_PER_VISIT - arm - 1 : arm;
            const unsigned mask = i / (REPEAT_PROFILES * REPEAT_TAPS);
            const struct repeat_profile *const p = &repeat_profiles[(i / REPEAT_TAPS) % REPEAT_PROFILES];
            struct repeat_row *const r = &report->runs[visit][i];
            r->mask = mask ? ALL_PORTS : 0;
            r->nominal = p->target;
            r->work = p->work;
            r->row = p->row;
            r->alias = p->issuer;
            r->loop.buffer = report->buffer | 0xa0000000u;
            r->loop.target = (r->row == REPEAT_OTHER ? report->other : report->same) | 0xa0000000u;
            r->loop.expected = mask ? 0 : UINT32_MAX;
            r->loop.dispatch = p->dispatch;
            r->loop.delay = p->delay;
            r->loop.tap = i % REPEAT_TAPS;
            r->loop.issuer = report->issuer | (r->alias == REPEAT_UNCACHED ? 0x20000000u : 0);
            r->loop.iterations = REPEAT_COUNT;
            r->flags = repeat_run(r, report->uploads[mask]);
            r->sequence = ++report->completed;
            report->failed |= r->flags;
            if (r->flags & (STREAM_SETUP | STREAM_TIMEOUT))
                goto done;
        }
    repeat_check_recovery(report);
done:
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(sr) : "memory");
    data_cache_hit_writeback(report, sizeof *report);
    accu_probe_capture(SI_RAPID_BATCH, report, sizeof *report);
    accu_exact(result, report->failed, 0);
}
