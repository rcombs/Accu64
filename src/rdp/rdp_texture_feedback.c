#include "probe_capture.h"
#include "probe_devices.h"
#include "rdp_queued_refill_sample.h"
#include "rdp_test.h"
#include "rdp_vi.h"
#include "scratch_code.h"
#include "test_policy.h"

#include <rdk.h>
#include <stddef.h>
#include <string.h>

enum {
    ID = 2839, MAGIC = 0x52544631, /* RTF1 */
    MAIN = 0x500000, PRIME = 0x504000, DRAIN = 0x505000, COPY = 0x506000,
    TAG = 0x507000, SOURCE = 0x508000, DEST = 0x520000, SCAN = 0x560000,
    WIDTH = 320, HEIGHT = 64, LEFT = 16, RIGHT = 256, TOP = 8, SPLIT = 32, BOTTOM = 56,
    SAMPLE_X = 24, EARLY_Y = 9, LATE_Y = 53,
    TILE_WIDTH = 8, TAG_ROWS = 6, LOAD_ROWS = 2, TAG_BEFORE = 2,
    COPY_WIDTH = 16, COPY_HEIGHT = 8, COPY_X = 4, COPY_Y = 1,
    GUARDS = 16, GUARD = 0x6b5a, BG = 0x296b, SENTINEL = 0x18c7,
    RED = 0xf801, GREEN = 0x07c1, DP_IDLE = 0x772, DP_TMEM = 7,
    MAX_GAP = 64, PRODUCER_WORDS = 48, MAIN_WORDS = PRODUCER_WORDS + (MAX_GAP + 6) * 2,
    BAD_SETUP = 1, BAD_DP = 2, BAD_PHASE = 4, BAD_SOURCE = 8, BAD_COPY = 16, BAD_TEXELS = 32,
};
enum { NO_SYNC, PIPE, LOAD, BOTH, DRAINED, PRESEEDED, RETAINED_TAG, OLD_SOURCE };
enum { QUIET, SOURCE_LW, CURRENT_LW, TMEM_LW, IRQ };
static const uint8_t gaps[] = {0, 1, 2, 4, 8, 16, 32, MAX_GAP};
/* The first console sweep found stable new texels throughout the gap
   matrix. Refine the independent CPU windows near source publication
   and the trailing interrupt instead of adding duplicate gap cuts. */
static const uint16_t source_ages[][8] = {{96, 192, 224, 256, 288, 320, 352, 384},
                                         {8192, 8704, 8960, 9152, 9344, 9472, 9600, 9728}};
static const uint16_t device_ages[] = {128, 1024, 8192, 8960, 9216, 9344, 9408, 9472, 9536, 9600};
#define LEN(a) (sizeof(a) / sizeof(*(a)))
enum { IRQ_AGE = 8704, PER_DEVICE = 2 * LEN(device_ages) + 1,
       PER_STRIP = 4 * LEN(gaps) + 4 + 2 * LEN(source_ages[0]) + 3 * PER_DEVICE,
       PER_VISIT = 2 * PER_STRIP, ROWS = 2 * PER_VISIT };
struct plan { uint16_t age; uint8_t arm, strip, gap, observer; };
struct dp_record { uint32_t lo, hi, start, end, current, status, mi, ack, tmem; };
struct feedback_row {
    uint32_t visit, arm, strip, gap, observer, age, flags, upload, command_hash, tmem_before;
    uint32_t beam_before, beam, edge_lo, edge_hi, offer_lo, offer_hi, beam_after, ri_after, done;
    struct cut ri_before, previous, sample;
    struct dp_record drained, main, copy;
    uint32_t source_hash, dest_hash, guard_errors;
    uint16_t source[TILE_WIDTH * LOAD_ROWS], copied[TILE_WIDTH * TAG_ROWS], outer_guards[6];
};
struct feedback_packet {
    uint32_t magic, version, count, complete, flags, stride, per_visit, profile;
    uint32_t command, end, source, pitch, height, dest, dest_pitch, dest_height, tag, sampler, offer_pc;
    uint32_t vi[6], strip_x, early_y, late_y, tile_width, tile_rows;
    struct feedback_row rows[ROWS];
};
#define PACKET (*(struct feedback_packet *)ACCU_SCRATCH(probe_packet))
#define LIVE (*(struct clock *)ACCU_SCRATCH(isolated_fill_live))
#define CODE ACCU_SCRATCH(cache_pressure_code)

extern const uint32_t accu_feedback_code[], accu_feedback_end[], accu_feedback_offer[];
ACCU_SCRATCH_CHECK(cache_pressure_code, PRESS_CODE_BYTES, 32);
ACCU_SCRATCH_CHECK(isolated_fill_live, IF_LIVE_BYTES, 16);
ACCU_SCRATCH_BEFORE(cache_pressure_code, isolated_fill_live);
ACCU_SCRATCH_BEFORE(isolated_fill_live, probe_packet);
_Static_assert(sizeof LIVE == QDR_CLOCK_BYTES && sizeof PACKET + 64 <= ACCU_probe_packet_BYTES &&
               sizeof(struct feedback_row) == 372 && offsetof(struct feedback_packet, rows) == 120,
               "RTF1 live and packet layout");
_Static_assert(MAIN + 4 * MAIN_WORDS + 32 < PRIME && PRIME + 256 < DRAIN && DRAIN + 256 < COPY &&
               COPY + 128 < TAG - 2 * GUARDS && TAG + TILE_WIDTH * TAG_ROWS * 2 + 2 * GUARDS < SOURCE - 2 * GUARDS &&
               SOURCE + WIDTH * HEIGHT * 2 + 2 * GUARDS < DEST - 2 * GUARDS &&
               DEST + COPY_WIDTH * COPY_HEIGHT * 2 + 2 * GUARDS < SCAN && SCAN + WIDTH * 240 * 2 < 0x800000 &&
               EARLY_Y >= TOP && EARLY_Y + LOAD_ROWS <= SPLIT && LATE_Y >= SPLIT && LATE_Y + LOAD_ROWS <= BOTTOM &&
               SAMPLE_X >= LEFT && SAMPLE_X + TILE_WIDTH <= RIGHT && !(SAMPLE_X & 3) && !(TAG_BEFORE & 1),
               "Disjoint lists and surfaces with aligned strip and TMEM rows");

static volatile uint32_t *const vi = (void *)0xa4400000;
static volatile const uint32_t *const ai = (void *)0xa4500000, *const sp_pc = (void *)0xa4080000;
static volatile const uint32_t *const pi = (void *)0xa4600010, *const ri = (void *)0xa4700010;
static volatile const uint32_t *const si = (void *)0xa4800018;

static void *cached(unsigned address)
{
    return (void *)(uintptr_t)(0x80000000u | address);
}

static void *uncached(unsigned address)
{
    return (void *)(uintptr_t)(0xa0000000u | address);
}

static void sync_bus(void)
{
    __asm__ volatile("sync" ::: "memory");
}

static unsigned xy(unsigned x, unsigned y)
{
    return (x * 4 << 12) | (y * 4);
}

static unsigned strip_y(unsigned strip)
{
    return strip ? LATE_Y : EARLY_Y;
}

static unsigned strip_address(unsigned strip)
{
    return SOURCE + 2 * (strip_y(strip) * WIDTH + SAMPLE_X);
}

static uint16_t old_texel(unsigned lane)
{
    return 0x801u | (lane << 1);
}

static uint16_t tag_texel(unsigned lane)
{
    return 0x003fu | (lane << 6);
}

static uint16_t new_texel(unsigned y)
{
    return y < SPLIT ? RED : GREEN;
}

static void guarded_surface(unsigned address, unsigned pixels, uint16_t value)
{
    uint16_t *const base = cached(address - 2 * GUARDS);
    for (unsigned i = 0; i < GUARDS; ++i)
        base[i] = base[GUARDS + pixels + i] = GUARD;
    for (unsigned i = 0; i < pixels; ++i)
        base[GUARDS + i] = value;
    data_cache_hit_writeback_invalidate(base, (pixels + 2 * GUARDS) * 2);
}

static void seed_buffers(unsigned arm)
{
    guarded_surface(SOURCE, WIDTH * HEIGHT, BG);
    guarded_surface(DEST, COPY_WIDTH * COPY_HEIGHT, SENTINEL);
    volatile uint16_t *const source = uncached(SOURCE);
    if (arm == PRESEEDED)
        for (unsigned y = TOP; y < BOTTOM; ++y)
            for (unsigned x = LEFT; x < RIGHT; ++x)
                source[y * WIDTH + x] = new_texel(y);
    else
        for (unsigned strip = 0; strip < 2; ++strip)
            for (unsigned y = 0; y < LOAD_ROWS; ++y)
                for (unsigned x = 0; x < TILE_WIDTH; ++x)
                    source[(strip_y(strip) + y) * WIDTH + SAMPLE_X + x] = old_texel(y * TILE_WIDTH + x);
    sync_bus();
}

static void producer(uint32_t *list)
{
    const unsigned y[] = {TOP, SPLIT, BOTTOM};
    for (unsigned i = 0; i < 2; ++i) {
        const unsigned bottom = 4 * y[i + 1];
        const uint32_t triangle[24] = {
            [0] = 0x0c800000 | bottom, [1] = bottom << 16 | 4 * y[i],
            [2] = RIGHT << 16, [4] = LEFT << 16, [6] = RIGHT << 16,
            [8] = i ? 0x000000ff : 0x00ff0000, [9] = 0x000000ff,
        };
        memcpy(list + i * LEN(triangle), triangle, sizeof triangle);
    }
}

static void stage(unsigned address, const uint32_t *list, size_t bytes)
{
    memcpy(cached(address), list, bytes);
    data_cache_hit_writeback(cached(address), bytes);
    sync_bus();
}

static bool finish(struct dp_record *r, unsigned start, unsigned end)
{
    r->lo = TICKS_READ();
    const bool drained = accu_rdp_wait_dp();
    r->hi = TICKS_READ();
    r->start = dpc[DPC_START];
    r->end = dpc[DPC_END];
    r->current = dpc[DPC_CURRENT];
    r->status = dpc[DPC_STATUS];
    r->mi = *mi_interrupt;
    r->tmem = dpc[DP_TMEM];
    *mi_mode = 0x800;
    sync_bus();
    r->ack = *mi_interrupt;
    return drained && r->start == start && r->end == end && r->current == end && !(r->status & DP_IDLE) &&
           (r->mi & MI_DP) && !(r->ack & MI_DP);
}

static bool submit(struct dp_record *r, unsigned start, size_t bytes)
{
    dpc[DPC_START] = start;
    dpc[DPC_END] = start + bytes;
    sync_bus();
    return finish(r, start, start + bytes);
}

static bool prime(struct dp_record *r, unsigned strip)
{
    /* Separate load tile and render tile. Set the framebuffer's pitch
       and the upload tile before entering the producer list (UM §13.9). */
    const uint64_t shade = RDPQ_COMBINER_SHADE;
    const uint32_t commands[] = {
        0xe7000000, 0, 0xef0000f0, 0,
        0xfd100000 | (TILE_WIDTH - 1), TAG,
        0xf5100400, 0x07000000, 0xe6000000, 0,
        0xf4000000, 0x07000000 | xy(TILE_WIDTH - 1, TAG_ROWS - 1),
        0xe6000000, 0, 0xe7000000, 0, 0xe8000000, 0,
        0xfd100000 | (WIDTH - 1), strip_address(strip),
        0xf5100400 | (TAG_BEFORE * TILE_WIDTH / 4), 0x07000000,
        0xff100000 | (WIDTH - 1), SOURCE, 0xed000000, xy(WIDTH, HEIGHT),
        0xfc000000 | ((shade >> 32) & 0xffffff), (uint32_t)shade,
        0xe9000000, 0,
    };
    stage(PRIME, commands, sizeof commands);
    return submit(r, PRIME, sizeof commands);
}

static void build_main(struct feedback_row *r)
{
    uint32_t *const list = cached(MAIN);
    memset(list, 0, 4 * MAIN_WORDS);
    if (r->arm <= BOTH || r->arm == RETAINED_TAG)
        producer(list);
    unsigned i = PRODUCER_WORDS;
    const unsigned sync = r->arm <= BOTH ? r->arm : BOTH;
    list[i] = sync & PIPE ? 0xe7000000 : 0;
    list[i + 2] = sync & LOAD ? 0xe6000000 : 0;
    i += 4 + 2 * r->gap;
    r->upload = MAIN + 4 * i;
    if (r->arm != RETAINED_TAG) {
        list[i] = 0xf4000000;
        list[i + 1] = 0x07000000 | xy(TILE_WIDTH - 1, LOAD_ROWS - 1);
    }
    list[i + 2] = 0xe6000000;
    list[i + 4] = 0xe7000000;
    list[MAIN_WORDS - 2] = 0xe9000000;
    data_cache_hit_writeback(list, 4 * MAIN_WORDS);
    sync_bus();
    const volatile uint32_t *const resident = uncached(MAIN);
    uint32_t hash = 2166136261u;
    for (unsigned j = 0; j < MAIN_WORDS; ++j)
        hash = (hash ^ resident[j]) * 16777619u;
    r->command_hash = hash;
}

static bool inspect_source(struct feedback_row *r, bool keep)
{
    const volatile uint16_t *const source = uncached(SOURCE);
    const unsigned first_y = strip_y(r->strip);
    const bool drawn = r->arm != OLD_SOURCE;
    uint32_t hash = 2166136261u;
    bool good = true;
    for (unsigned y = 0; y < HEIGHT; ++y)
        for (unsigned x = 0; x < WIDTH; ++x) {
            const uint16_t value = source[y * WIDTH + x];
            uint16_t expected = BG;
            if (drawn && y >= TOP && y < BOTTOM && x >= LEFT && x < RIGHT) {
                expected = new_texel(y);
            } else if (!drawn && x >= SAMPLE_X && x < SAMPLE_X + TILE_WIDTH) {
                for (unsigned strip = 0; strip < 2; ++strip)
                    if (y >= strip_y(strip) && y < strip_y(strip) + LOAD_ROWS)
                        expected = old_texel((y - strip_y(strip)) * TILE_WIDTH + x - SAMPLE_X);
            }
            good &= value == expected;
            hash = (hash ^ value) * 16777619u;
        }
    if (!keep)
        return good && hash == r->source_hash;
    r->source_hash = hash;
    for (unsigned y = 0; y < LOAD_ROWS; ++y)
        for (unsigned x = 0; x < TILE_WIDTH; ++x)
            r->source[y * TILE_WIDTH + x] = source[(first_y + y) * WIDTH + SAMPLE_X + x];
    return good;
}

static void inspect_guards(struct feedback_row *r, unsigned address, unsigned pixels, unsigned witness)
{
    const volatile uint16_t *const base = uncached(address - GUARDS * 2);
    r->outer_guards[witness] = base[0];
    r->outer_guards[witness + 1] = base[GUARDS + pixels];
    for (unsigned i = 0; i < GUARDS; ++i)
        r->guard_errors += base[i] != GUARD || base[GUARDS + pixels + i] != GUARD;
}

static void inspect_copy(struct feedback_row *r)
{
    const volatile uint16_t *const dest = uncached(DEST);
    const volatile uint16_t *const tag = uncached(TAG);
    inspect_guards(r, SOURCE, WIDTH * HEIGHT, 0);
    inspect_guards(r, DEST, COPY_WIDTH * COPY_HEIGHT, 2);
    inspect_guards(r, TAG, TILE_WIDTH * TAG_ROWS, 4);
    for (unsigned i = 0; i < TILE_WIDTH * TAG_ROWS; ++i)
        r->guard_errors += tag[i] != tag_texel(i);
    uint32_t hash = 2166136261u;
    for (unsigned y = 0; y < COPY_HEIGHT; ++y)
        for (unsigned x = 0; x < COPY_WIDTH; ++x) {
            const uint16_t value = dest[y * COPY_WIDTH + x];
            hash = (hash ^ value) * 16777619u;
            if (x < COPY_X || x >= COPY_X + TILE_WIDTH || y < COPY_Y || y >= COPY_Y + TAG_ROWS) {
                if (value != SENTINEL)
                    r->flags |= BAD_COPY;
                continue;
            }
            const unsigned j = (y - COPY_Y) * TILE_WIDTH + x - COPY_X;
            r->copied[j] = value;
            if (y < COPY_Y + TAG_BEFORE || y >= COPY_Y + TAG_BEFORE + LOAD_ROWS ||
                r->arm == RETAINED_TAG) {
                if (value != tag_texel(j))
                    r->flags |= BAD_TEXELS;
            } else if (r->arm >= BOTH && value != r->source[j - TAG_BEFORE * TILE_WIDTH]) {
                r->flags |= BAD_TEXELS;
            }
        }
    r->dest_hash = hash;
    if (r->guard_errors)
        r->flags |= BAD_COPY;
}

static bool quiet(void)
{
    return (*sp_status & 0xd) == 1 && !ai[1] && !(ai[3] & 0xc0000000u) &&
           !((*pi | *si) & 3) && !(dpc[DPC_STATUS] & DP_IDLE) && !(*mi_interrupt & MI_DP);
}

static void trial(struct feedback_row *r)
{
    struct dp_record primed;
    seed_buffers(r->arm);
    if (!quiet() || !prime(&primed, r->strip)) {
        r->flags = BAD_SETUP;
        return;
    }
    if (r->arm == DRAINED) {
        uint32_t list[PRODUCER_WORDS + 2] = {0};
        producer(list);
        list[PRODUCER_WORDS] = 0xe9000000;
        stage(DRAIN, list, sizeof list);
        if (!submit(&r->drained, DRAIN, sizeof list)) {
            r->flags = BAD_DP;
            return;
        }
    }
    build_main(r);
    const uintptr_t ports[] = {0, (uintptr_t)uncached(strip_address(r->strip)),
                               (uintptr_t)&dpc[DPC_CURRENT], (uintptr_t)&dpc[DP_TMEM], (uintptr_t)mi_interrupt};
    LIVE = (struct clock){
        .start = MAIN, .end = MAIN + 4 * MAIN_WORDS, .age = r->age, .port = ports[r->observer],
        .mode = r->observer == QUIET ? QDR_QUIET : r->observer == IRQ ? QDR_IRQ : QDR_FETCH, .match = MI_DP,
    };
    const uint32_t pc = *sp_pc, sp = *sp_status;
    r->tmem_before = dpc[DP_TMEM];
    sync_bus();
    ((void (*)(struct clock *, void *))CODE)(&LIVE, CODE);
    r->beam_before = LIVE.prior_beam;
    r->beam = LIVE.beam;
    r->edge_lo = LIVE.edge_lo;
    r->edge_hi = LIVE.edge_hi;
    r->offer_lo = LIVE.offer_lo;
    r->offer_hi = LIVE.offer_hi;
    r->done = LIVE.done;
    r->beam_after = vi[4];
    r->previous = LIVE.prior;
    r->sample = LIVE.first;
    r->ri_before = (struct cut){LIVE.slots[2].gate, LIVE.slots[2].lo, LIVE.slots[2].hi};
    if (!finish(&r->main, MAIN, MAIN + 4 * MAIN_WORDS)) {
        r->flags = BAD_DP;
        return;
    }
    r->ri_after = *ri;
    if (!r->done || (r->beam_before & 0x3fe) != QDR_LINE - 2 || (r->beam & 0x3fe) != QDR_LINE ||
        r->edge_hi - r->edge_lo > 96 || r->offer_lo - r->edge_hi < QDR_END_AGE ||
        r->offer_hi - r->edge_hi > QDR_END_AGE + 64 || r->offer_hi - r->offer_lo > 64 ||
        r->ri_before.lo - r->edge_hi > 64 || r->ri_before.hi - r->ri_before.lo > 96 ||
        r->offer_lo - r->ri_before.hi > QDR_END_AGE + 32 ||
        !(r->ri_before.value & 0x20000u) || ((r->ri_before.value ^ r->ri_after) & ~0x10000u) ||
        pc != *sp_pc || sp != *sp_status || !quiet())
        r->flags |= BAD_PHASE;
    if (r->observer != QUIET &&
        (!r->sample.hi || r->sample.lo - r->offer_hi < r->age || r->sample.hi - r->sample.lo > 128 ||
         (r->observer != IRQ && r->sample.lo - r->offer_hi > r->age + 24) ||
         (r->observer == IRQ && !(r->sample.value & MI_DP))))
        r->flags |= BAD_PHASE;
    if (!inspect_source(r, true))
        r->flags |= BAD_SOURCE;

    /* COPY is a different submission after upload FullSync and ACK. */
    const uint32_t copy[] = {
        0xe7000000, 0, 0xe6000000, 0, 0xe8000000, 0,
        0xf5100400, 0, 0xf2000000, xy(TILE_WIDTH - 1, TAG_ROWS - 1),
        0xff100000 | (COPY_WIDTH - 1), DEST, 0xed000000, xy(COPY_WIDTH, COPY_HEIGHT),
        0xef200000, 0,
        0xe4000000 | xy(COPY_X + TILE_WIDTH - 1, COPY_Y + TAG_ROWS - 1), xy(COPY_X, COPY_Y),
        0, 0x10000400, 0xe9000000, 0,
    };
    stage(COPY, copy, sizeof copy);
    if (!submit(&r->copy, COPY, sizeof copy)) {
        r->flags |= BAD_DP;
        return;
    }
    inspect_copy(r);
    if (!inspect_source(r, false))
        r->flags |= BAD_SOURCE;
}

static const struct plan compact[] = {
    {0, BOTH, 1, 0, QUIET}, {0, DRAINED, 1, 0, QUIET}, {0, RETAINED_TAG, 1, 0, QUIET},
};

static struct plan *plan_device_observers(struct plan *out, unsigned arm, unsigned strip)
{
    for (unsigned i = 0; i < LEN(device_ages); ++i) {
        *out++ = (struct plan){device_ages[i], arm, strip, 0, CURRENT_LW};
        *out++ = (struct plan){device_ages[i], arm, strip, 0, TMEM_LW};
    }
    *out++ = (struct plan){IRQ_AGE, arm, strip, 0, IRQ};
    return out;
}

static void make_plan(struct plan out[PER_VISIT])
{
    for (unsigned strip = 0; strip < 2; ++strip) {
        for (unsigned arm = NO_SYNC; arm <= BOTH; ++arm)
            for (unsigned i = 0; i < LEN(gaps); ++i)
                *out++ = (struct plan){0, arm, strip, gaps[i], QUIET};
        for (unsigned arm = DRAINED; arm <= OLD_SOURCE; ++arm)
            *out++ = (struct plan){0, arm, strip, 0, QUIET};
        for (unsigned arm = NO_SYNC; arm <= BOTH; arm += BOTH) {
            for (unsigned i = 0; i < LEN(source_ages[0]); ++i)
                *out++ = (struct plan){source_ages[strip][i], arm, strip, 0, SOURCE_LW};
            out = plan_device_observers(out, arm, strip);
        }
        out = plan_device_observers(out, RETAINED_TAG, strip);
    }
}

static bool video(void)
{
    const uint32_t mode[] = {0x13016, SCAN, WIDTH, 1023, 0, 0x03e52239, 525, 3093, 0x0c150c15,
                             0, 0x002501ff, 0x000e0204, 512, 1024};
    uint16_t *const scan = cached(SCAN);
    for (unsigned i = 0; i < WIDTH * 240; ++i)
        scan[i] = 0x39cf;
    data_cache_hit_writeback(scan, WIDTH * 240 * 2);
    vi[0] = 0;
    for (unsigned i = 1; i < LEN(mode); ++i)
        if (i != 4)
            vi[i] = mode[i];
    return accu_vi_start_scanout(mode[0], 0, mode[10]);
}

static void feedback(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    if (!accu_probe_claim_rdp_video(result))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    const unsigned profile = accu_test_argument();
    const unsigned bytes = 4 * (accu_feedback_end - accu_feedback_code);
    struct feedback_packet *const p = &PACKET;
    *p = (struct feedback_packet){
        .magic = MAGIC, .version = 1, .profile = profile, .stride = sizeof(struct feedback_row),
        .count = profile ? ROWS : LEN(compact), .per_visit = profile ? PER_VISIT : LEN(compact),
        .command = MAIN, .end = MAIN + 4 * MAIN_WORDS, .source = SOURCE, .pitch = WIDTH, .height = HEIGHT,
        .dest = DEST, .dest_pitch = COPY_WIDTH, .dest_height = COPY_HEIGHT, .tag = TAG,
        .sampler = (uintptr_t)CODE, .offer_pc = (uintptr_t)CODE + 4 * (accu_feedback_offer - accu_feedback_code),
        .strip_x = SAMPLE_X, .early_y = EARLY_Y, .late_y = LATE_Y, .tile_width = TILE_WIDTH, .tile_rows = TAG_ROWS,
    };
    if (bytes > ACCU_cache_pressure_code_BYTES || !quiet() || !video() || vi[9]) {
        p->flags = BAD_SETUP;
        goto done;
    }
    const uint8_t registers[] = {0, 1, 2, 6, 9, 10};
    for (unsigned i = 0; i < LEN(registers); ++i)
        p->vi[i] = vi[registers[i]];
    accu_install_code(CODE, accu_feedback_code, bytes);
    guarded_surface(TAG, TILE_WIDTH * TAG_ROWS, SENTINEL);
    volatile uint16_t *const tag = uncached(TAG);
    for (unsigned i = 0; i < TILE_WIDTH * TAG_ROWS; ++i)
        tag[i] = tag_texel(i);
    sync_bus();
    struct plan plan[PER_VISIT];
    if (profile)
        make_plan(plan);
    const struct plan *const schedule = profile ? plan : compact;
    for (unsigned i = 0; i < p->count; ++i) {
        const unsigned visit = i / p->per_visit, ordinal = i % p->per_visit;
        const bool reverse = (visit != 0) != (profile == 2);
        const struct plan *const a = &schedule[reverse ? p->per_visit - 1 - ordinal : ordinal];
        struct feedback_row *const r = &p->rows[p->complete++];
        *r = (struct feedback_row){.visit = visit, .arm = a->arm, .strip = a->strip, .gap = a->gap,
                                   .observer = a->observer, .age = a->age};
        trial(r);
        p->flags |= r->flags;
        if (r->flags & (BAD_SETUP | BAD_DP))
            break;
    }
done:
    accu_exact(result, p->flags, 0);
    if (!p->flags)
        accu_exact(result, p->complete, p->count);
    accu_probe_capture(ID, p, offsetof(struct feedback_packet, rows) + p->complete * sizeof(struct feedback_row));
}

static const struct accu_parameter_range ranges[] = {{1, 2, 1, "Feedback sweep, forward or reverse first"}};
static const struct accu_parameters parameters = {.ranges = ranges, .range_count = LEN(ranges)};
const struct accu_test_meta accu_meta_2839 = {.parameters = &parameters};
ACCU_TEST_TABLE(accu_rdp_texture_feedback_tests) = {
    ACCU_EXPANSION_TEST(ID, "rdp.render-to-texture-feedback", feedback, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI,
                        .meta = &accu_meta_2839),
    {0},
};
