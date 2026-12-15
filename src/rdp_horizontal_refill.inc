#include "rdp_horizontal_refill_layout.h"

#define HVR_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.92.horizontal_refill")))

enum {
    HVR_MAGIC = 0x48565231, /* HVR1 */
    HVR_TARGET = PRESS_CPU + PRESS_D_LINE,
    HVR_PREDECESSOR = HVR_TARGET + PRESS_D_ALIAS,
    HVR_ORIGIN_SHIFT = 16, HVR_REFRESH_ENABLE = 0x20000,
    HVR_FIRST = 1160, HVR_STEP = 8, HVR_CUTS = 17,
    HVR_COLOR = 0x39cf39cf, HVR_GUARD = 0x862597b4,
    HVR_SCAN_WORDS = (PRESS_PIXELS * 2 + HVR_ORIGIN_SHIFT) / 4,
};
enum {
    HVR_CLOSED, HVR_OPEN, HVR_RIGHT_16, HVR_RIGHT_32, HVR_ORIGIN_16, HVR_MODES,
    HVR_ARMS = HVR_MODES * HVR_CUTS * 2, HVR_ROWS = HVR_ARMS * PRESS_VISITS,
};

struct hvr_read { uint32_t lo, value, hi; };
struct hvr_edge { struct hvr_read last, first; };

struct hvr_sample {
    struct hvr_edge prime_edge, before, after;
    uint32_t prime_open, prime_close, prime_value, predecessor;
    uint32_t open, close, value, consumed, gate, progress, pre_tag, post_tag, reserved[2];
};

struct hvr_devices {
    uint32_t refresh, sp_status, ai_len, ai_status, mi, pi, si;
    uint32_t start, end, current, dpc_status;
};

struct hvr_row {
    uint32_t visit, mode, cold, age, errors;
    uint32_t vi_control, vi_origin, vi_width, vi_h, vi_v, vi_x, vi_y, vi_hsync;
    struct hvr_devices before, after;
    struct hvr_sample sample;
};

struct hvr_packet {
    uint32_t magic, version, completed, errors, count, stride;
    uint32_t sampler, live, target, predecessor, scan, beam, first, step, cuts;
    uint32_t scan_hash_before, scan_hash_after, guard_before, guard_after;
    struct hvr_row rows[HVR_ROWS];
};

#define hvr_live (*(struct hvr_sample *)ACCU_SCRATCH(cache_pressure_live))
#define hvr_report (*(struct hvr_packet *)ACCU_SCRATCH(probe_packet))

extern const uint32_t accu_horizontal_refill_image[];

_Static_assert(HVR_CODE_BYTES <= ACCU_cache_pressure_code_BYTES &&
               HVR_SAMPLE_BYTES <= ACCU_cache_pressure_live_BYTES,
               "HVR1 reuses the DFC1 code and data slots");
ACCU_SCRATCH_BEFORE(cache_pressure_code, cache_pressure_live);
_Static_assert(((ACCU_SCRATCH_BASE + PRESS_LIVE_OFFSET) & 0x1fff) == 0x1000 &&
               (HVR_TARGET & 0x1fff) == (HVR_PREDECESSOR & 0x1fff) &&
               (HVR_TARGET & 0x1fff) == 0x800 && PRESS_D_ALIAS == 0x2000,
               "HVR1 live record and data use disjoint cache indices");
_Static_assert(PRESS_SCAN - 4 > HVR_PREDECESSOR + 16 &&
               PRESS_SCAN + HVR_SCAN_WORDS * 4 + 4 < PRESS_CPU + PRESS_REGION,
               "HVR1 scan plane and data lines are disjoint");
_Static_assert(sizeof(struct hvr_sample) == HVR_SAMPLE_BYTES &&
               offsetof(struct hvr_sample, prime_edge) == HVR_PRIME_EDGE &&
               offsetof(struct hvr_sample, before) == HVR_BEFORE_EDGE &&
               offsetof(struct hvr_sample, after) == HVR_AFTER_EDGE &&
               offsetof(struct hvr_sample, prime_open) == HVR_PRIME &&
               offsetof(struct hvr_sample, open) == HVR_DEMAND &&
               offsetof(struct hvr_sample, gate) == HVR_GATE &&
               offsetof(struct hvr_sample, progress) == HVR_PROGRESS &&
               offsetof(struct hvr_sample, pre_tag) == HVR_PRE_TAG &&
               offsetof(struct hvr_sample, post_tag) == HVR_POST_TAG &&
               offsetof(struct hvr_packet, rows) == 76 &&
               sizeof(struct hvr_row) == 268 && sizeof hvr_report + 64 <= ACCU_probe_packet_BYTES,
               "HVR1 sample and packet layout");

static HVR_CODE uint32_t hvr_h_start(unsigned mode)
{
    if (mode == HVR_CLOSED)
        return 0;
    const uint32_t shift = mode == HVR_RIGHT_16 ? 16 : mode == HVR_RIGHT_32 ? 32 : 0;
    return H_OPEN + (shift << 16) + shift;
}

static HVR_CODE void hvr_snapshot(struct hvr_devices *d)
{
    d->refresh = *(volatile const uint32_t *)0xa4700010;
    d->sp_status = *sp;
    d->ai_len = ai[1];
    d->ai_status = ai[3];
    d->mi = *mi;
    d->pi = *pi;
    d->si = *si;
    d->start = dp[0];
    d->end = dp[1];
    d->current = dp[2];
    d->dpc_status = dp[3];
}

static HVR_CODE bool hvr_quiet(const struct hvr_devices *d)
{
    /* A drained DPC can retain PIPE_BUSY without retiring any work. */
    return (d->refresh & HVR_REFRESH_ENABLE) && (d->sp_status & 0xd) == 1 && !d->ai_len &&
           !(d->ai_status & 0xc0000000) && !((d->pi | d->si) & 3) &&
           !(d->mi & MI_DP) && d->end == d->current &&
           !(d->dpc_status & 0x757);
}

static HVR_CODE bool hvr_edge_ok(const struct hvr_edge *e, uint32_t line)
{
    return e->last.value == line - 2 && e->first.value == line &&
           e->last.hi - e->last.lo < 128 && e->first.hi - e->last.hi < 256 &&
           e->first.hi - e->first.lo < 128;
}

static HVR_CODE void hvr_visit(struct hvr_row *r, uint32_t origin, uint32_t h)
{
    void (*const sample)(struct hvr_sample *, const uint32_t *, unsigned, unsigned) =
        (void (*)(struct hvr_sample *, const uint32_t *, unsigned, unsigned))
        (uintptr_t)ACCU_SCRATCH(cache_pressure_code);
    memset(&hvr_live, 0, sizeof hvr_live);
    hvr_snapshot(&r->before);
    sample(&hvr_live, pressure_ram(HVR_TARGET), r->age, r->cold);
    hvr_snapshot(&r->after);
    r->sample = hvr_live;
    r->vi_control = vi[0];
    r->vi_origin = vi[1];
    r->vi_width = vi[2];
    r->vi_hsync = vi[7];
    r->vi_h = vi[9];
    r->vi_v = vi[10];
    r->vi_x = vi[12];
    r->vi_y = vi[13];
    if (!hvr_quiet(&r->before) || !hvr_quiet(&r->after) ||
        r->before.start != r->after.start || r->before.current != r->after.current ||
        r->vi_control != VI_CONTROL || r->vi_origin != origin || r->vi_width != PRESS_WIDTH ||
        r->vi_hsync != 3093 || r->vi_h != h || r->vi_v != V_WINDOW || r->vi_x != 512 || r->vi_y != 1024)
        r->errors |= BAD_SETUP;
    const struct hvr_sample *const s = &r->sample;
    if (s->progress != 3 || !hvr_edge_ok(&s->prime_edge, HVR_BEAM - 2) ||
        !hvr_edge_ok(&s->before, HVR_BEAM) || !hvr_edge_ok(&s->after, HVR_BEAM + 2) ||
        s->prime_open - s->prime_edge.first.hi > 256 || s->prime_close - s->prime_open > 512 ||
        s->before.last.lo - s->prime_close > 4000 ||
        s->gate != s->before.last.lo + (s->before.first.hi - s->before.last.lo) / 2 + r->age ||
        s->open - s->gate >= 32 || s->close - s->open >= 512 || s->after.last.lo - s->close > 4000)
        r->errors |= BAD_PHASE;
    if (s->prime_value != PRESS_DATA || s->predecessor != PRESS_DATA ||
        s->value != PRESS_DATA || s->consumed != (PRESS_DATA ^ 0xabcd))
        r->errors |= BAD_DMA;
    const uint32_t tag = ((HVR_TARGET >> 4) & 0xffffff00) | 0xc0;
    if ((r->cold ? (s->pre_tag & 0xc0) != 0 : (s->pre_tag & 0xffffffc0) != tag) ||
        (s->post_tag & 0xffffffc0) != tag)
        r->errors |= PRESS_BAD_TAG;
}

static HVR_CODE bool hvr_backing_ok(uint32_t addr)
{
    const volatile uint32_t *const backing = UncachedAddr(pressure_ram(addr));
    return backing[0] == PRESS_DATA && backing[1] == PRESS_BACKING &&
           backing[2] == PRESS_D_GUARD_0 && backing[3] == PRESS_D_GUARD_1;
}

static HVR_CODE void raster_horizontal_refill(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_video(result))
        return;

    struct hvr_packet *const p = &hvr_report;
    *p = (struct hvr_packet){ .magic = HVR_MAGIC, .version = 1, .count = HVR_ROWS,
        .stride = sizeof(struct hvr_row), .sampler = PhysicalAddr(ACCU_SCRATCH(cache_pressure_code)),
        .live = PhysicalAddr(&hvr_live), .target = HVR_TARGET, .predecessor = HVR_PREDECESSOR,
        .scan = PRESS_SCAN, .beam = HVR_BEAM, .first = HVR_FIRST, .step = HVR_STEP, .cuts = HVR_CUTS };
    const uint32_t status = C0_STATUS();
    C0_WRITE_STATUS(status & ~1u);
    accu_install_code(ACCU_SCRATCH(cache_pressure_code), accu_horizontal_refill_image, HVR_CODE_BYTES);
    uint32_t *const scan = pressure_ram(PRESS_SCAN);
    scan[-1] = scan[HVR_SCAN_WORDS] = HVR_GUARD;
    for (unsigned i = 0; i < HVR_SCAN_WORDS; ++i)
        scan[i] = HVR_COLOR;
    data_cache_hit_writeback(scan - 1, (HVR_SCAN_WORDS + 2) * 4);
    pressure_seed_line(HVR_TARGET);
    pressure_seed_line(HVR_PREDECESSOR);
    fence();
    volatile const uint32_t *const ram = UncachedAddr(scan);
    p->scan_hash_before = hash(ram, HVR_SCAN_WORDS);

    unsigned last_mode = HVR_MODES;
    for (unsigned visit = 0; visit < PRESS_VISITS; ++visit) {
        for (unsigned arm = 0; arm < HVR_ARMS; ++arm) {
            const unsigned index = visit ? HVR_ARMS - 1 - arm : arm;
            const unsigned mode = index / (HVR_CUTS * 2);
            const uint32_t h = hvr_h_start(mode);
            const uint32_t origin = PRESS_SCAN + (mode == HVR_ORIGIN_16 ? HVR_ORIGIN_SHIFT : 0);
            if (mode != last_mode && !texture_scanout_video(origin, h)) {
                p->errors |= BAD_SETUP;
                goto done;
            }
            last_mode = mode;
            struct hvr_row *const r = &p->rows[p->completed++];
            r->visit = visit;
            r->mode = mode;
            r->cold = index % 2;
            r->age = HVR_FIRST + (index / 2 % HVR_CUTS) * HVR_STEP;
            hvr_visit(r, origin, h);
            p->errors |= r->errors;
            if (r->errors & BAD_SETUP || r->sample.progress != 3)
                goto done;
        }
    }
done:
    p->scan_hash_after = hash(ram, HVR_SCAN_WORDS);
    p->guard_before = ram[-1];
    p->guard_after = ram[HVR_SCAN_WORDS];
    if (p->scan_hash_before != p->scan_hash_after ||
        p->guard_before != HVR_GUARD || p->guard_after != HVR_GUARD ||
        !hvr_backing_ok(HVR_TARGET) || !hvr_backing_ok(HVR_PREDECESSOR))
        p->errors |= PRESS_BAD_BACKING;
    C0_WRITE_STATUS(status);
    accu_probe_capture(ACCU_RDP_SECOND_YIELD_PUBLICATION, p,
                       offsetof(struct hvr_packet, rows) + p->completed * sizeof(struct hvr_row));
    accu_exact(result, p->errors, 0);
}

#undef HVR_CODE
