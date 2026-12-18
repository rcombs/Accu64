#include "rdp_load_pipe_short_layout.h"
#include "scratch_code.h"

#define SHORT_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.3.rdp_load_pipe_short")))
#define SHORT_DATA __attribute__((section(".rodata.accu64.after_scopes.final.3.rdp_load_pipe_short")))

enum {
    SHORT_MAGIC = 0x544d5331, /* TMS1 */
    SHORT_COLS = 32, SHORT_DXT = 256, SHORT_ROWS = 9, SHORT_SOURCE = SOURCE + PAGE,
    SHORT_TMEM_BUSY = 0x10, SHORT_SETTLE = 1536, SHORT_MASK = 0xffffff,
    SHORT_BYTES = 24, SHORT_VISITS = 2, SHORT_PROFILES = 3,
};
enum { SHORT_STATUS, SHORT_CURRENT, SHORT_IRQ, SHORT_TAP_STATUS, SHORT_TAP_TMEM, SHORT_TAP_CLOCK,
       SHORT_TAP_CURRENT };
enum {
    SHORT_CUTS = 13,
    SHORT_OBSERVERS = 3 + 3 * SHORT_CUTS,
    SHORT_ROWS_TOTAL = SHORT_VISITS * SHORT_PROFILES * 2 * SHORT_OBSERVERS,
    BAD_SHORT_OWNER = 0x20,
    BAD_SHORT_COUNTER = 0x40,
    BAD_SHORT_GROWTH = 0x80
};

static const uint16_t short_ages[SHORT_CUTS] SHORT_DATA = {0, 24, 64, 72, 80, 88, 96, 104, 112, 120, 144, 192, 224};
static const struct short_geometry { uint16_t bytes, offset; } short_geometry[SHORT_PROFILES] SHORT_DATA = {
    {128, 0}, {128, 128}, {512, 0},
};

struct short_read { uint32_t lo, value, hi; };
struct short_edge { struct short_read before, after; };
struct short_plan {
    uint32_t end, age, kind;
    struct bracket offer;
    struct short_edge first, second;
    struct short_read clock;
};
struct short_state {
    struct bracket ticks;
    uint32_t clock, tmem, status, current, mi;
};
struct short_row {
    uint32_t visit, profile, load, observer, flags, source, bytes, image, block[2];
    struct short_plan plan;
    struct short_state before, after;
    uint32_t ack, beam_before, beam_after, pixels_hash, bad_pixels, bad_guards, bad_source;
};
struct short_report {
    uint32_t magic, stride, total, complete, flags, base, end, code, plan, frame_bus, seed_bus;
    uint32_t vi_control, h_start, v_start;
    struct short_row rows[SHORT_ROWS_TOTAL];
};

#define short_live (*(struct short_plan *)ACCU_SCRATCH(rdp_short_tmem_plan))
#define short_packet (*(struct short_report *)ACCU_SCRATCH(probe_packet))
#define short_seed (*(uint16_t (*)[SHORT_ROWS * SHORT_COLS])    (accu_scratch + (SEED - (ACCU_SCRATCH_BASE & 0x1fffffffu))))

ACCU_SCRATCH_CHECK(rdp_short_tmem_code, 0x400, 32);
ACCU_SCRATCH_CHECK(rdp_short_tmem_plan, 0x60, 16);
_Static_assert(SHORT_CLOCK / 16 == (SHORT_CLOCK + 8) / 16, "TMS1 CLOCK stamps share the warmed data line");
ACCU_SCRATCH_BEFORE(rdp_short_tmem_code, rdp_short_tmem_plan);
ACCU_SCRATCH_BEFORE(rdp_short_tmem_plan, probe_packet);
_Static_assert(SOURCE + sizeof source_page <= (ACCU_SCRATCH_BASE & 0x1fffffffu) + ACCU_rdp_short_tmem_code_OFFSET &&
               SEED + sizeof short_seed <= SOURCE && SHORT_SOURCE % PAGE == 0 &&
               SHORT_SOURCE + 128 + 512 + GUARD_WORDS * sizeof(uint16_t) <= SOURCE + sizeof source_page,
               "Short TMEM source, code, and seed placement");
_Static_assert(offsetof(struct short_plan, end) == SHORT_END && offsetof(struct short_plan, age) == SHORT_AGE &&
               offsetof(struct short_plan, kind) == SHORT_KIND && offsetof(struct short_plan, offer) == SHORT_OFFER &&
               offsetof(struct short_plan, first) == SHORT_FIRST && offsetof(struct short_plan, second) == SHORT_SECOND &&
               offsetof(struct short_plan, clock) == SHORT_CLOCK &&
               sizeof(struct short_plan) == SHORT_PLAN_BYTES && sizeof(struct short_plan) <= ACCU_rdp_short_tmem_plan_BYTES &&
               sizeof(struct short_row) == 204 && offsetof(struct short_report, rows) == 56 &&
               sizeof short_packet <= ACCU_probe_packet_BYTES, "Short TMEM sampler and packet layout");

extern const uint32_t accu_rdp_short_tmem[], accu_rdp_short_tmem_end[];

static inline uint16_t short_seed_word(unsigned i)
{
    return 0x2001u | (i << 1);
}

SHORT_CODE static bool short_stage(struct short_row *r, uint16_t *source)
{
    for (unsigned i = 0; i < sizeof short_seed / sizeof *short_seed; ++i)
        short_seed[i] = short_seed_word(i);
    const unsigned words = r->bytes / sizeof *source;
    for (unsigned i = 0; i < words; ++i)
        source[i] = tag(i);
    for (unsigned i = 0; i < GUARD_WORDS; ++i)
        source[(int)i - GUARD_WORDS] = source[words + i] = GUARD;
    for (unsigned i = 0; i < FRAME_WIDTH * FRAME_HEIGHT; ++i)
        ((volatile uint16_t *)UncachedAddr(frame))[i] = GUARD;
    data_cache_hit_writeback(short_seed, sizeof short_seed);
    data_cache_hit_writeback(source - GUARD_WORDS, (words + 2 * GUARD_WORDS) * sizeof *source);

    const uint32_t prime_words[] = {
        0xe7000000, 0, 0xef000000, 0,
        0xfd100000 | (SHORT_COLS - 1), PhysicalAddr(short_seed),
        0xf5100000, 7u << 24,
        0xe6000000, 0,
        0xf3000000, (7u << 24) | ((SHORT_ROWS * SHORT_COLS - 1) << 12) | SHORT_DXT,
        0xe6000000, 0,
        0xfd100000 | (SHORT_COLS - 1), r->source,
        0xe9000000, 0,
    };
    const uint32_t measured[] = {
        0xe6000000, 0,
        r->load ? 0xf3000000 : 0,
        r->load ? (7u << 24) | ((words - 1) << 12) | SHORT_DXT : 0,
        0xe9000000, 0,
    };
    _Static_assert(sizeof measured == SHORT_BYTES, "Single upload list");
    memcpy(commands, measured, sizeof measured);
    data_cache_hit_writeback(commands, sizeof measured);
    if (!submit_auxiliary(prime_words, sizeof prime_words / sizeof *prime_words))
        return false;
    const volatile uint32_t *const setup = UncachedAddr(auxiliary);
    const volatile uint32_t *const list = UncachedAddr(commands);
    r->image = setup[14];
    r->block[0] = list[2];
    r->block[1] = list[3];
    if (r->image != prime_words[14] || setup[15] != r->source ||
        r->block[0] != measured[2] || r->block[1] != measured[3])
        r->flags |= BAD_DATA;
    return true;
}

SHORT_CODE static bool short_copy(struct short_row *r, const uint16_t *source)
{
    /* Two tiles of four lines and a ninth TMEM guard line fit the
       existing paired-upload framebuffer and auxiliary list. */
    const uint32_t words[] = {
        0xe7000000, 0,
        0xff100000 | (FRAME_WIDTH - 1), PhysicalAddr(frame),
        0xed000000, xy(FRAME_WIDTH, FRAME_HEIGHT),
        0xf5100000 | ((SHORT_COLS / 4) << 9), 0,
        0xf2000000, xy(SHORT_COLS - 1, SHORT_ROWS - 1), 0xef200000, 0,
        0xe4000000 | xy(35, 4), xy(4, 1), 0, 0x10000400,
        0xe4000000 | xy(75, 4), xy(44, 1), 4 * 32, 0x10000400,
        0xe4000000 | xy(35, 5), xy(4, 5), 8 * 32, 0x10000400,
        0xe9000000, 0,
    };
    _Static_assert(sizeof words <= sizeof auxiliary, "Short TMEM readback list");
    if (!submit_auxiliary(words, sizeof words / sizeof *words))
        return false;
    const volatile uint16_t *const pixel = UncachedAddr(frame);
    uint32_t hash = 2166136261u;
    for (unsigned y = 0; y < FRAME_HEIGHT; ++y)
        for (unsigned x = 0; x < FRAME_WIDTH; ++x) {
            const uint16_t value = pixel[y * FRAME_WIDTH + x];
            const bool left = x - 4 < SHORT_COLS && y - 1 < 5;
            const bool right = x - 44 < SHORT_COLS && y - 1 < 4;
            if (left || right) {
                const unsigned tex_y = right ? y + 3 : y == 5 ? 8 : y - 1;
                const unsigned texel = tex_y * SHORT_COLS + x - (right ? 44 : 4);
                const uint16_t expected = r->load && texel * sizeof *source < r->bytes ?
                                          tag(texel) : short_seed_word(texel);
                r->bad_pixels += value != expected;
                hash = (hash ^ value) * 16777619u;
            } else {
                r->bad_guards += value != GUARD;
            }
        }
    r->pixels_hash = hash;
    const volatile uint16_t *const backing = UncachedAddr(source);
    const unsigned count = r->bytes / sizeof *source;
    for (unsigned i = 0; i < count; ++i)
        r->bad_source += backing[i] != tag(i);
    for (unsigned i = 0; i < GUARD_WORDS; ++i)
        r->bad_source += backing[(int)i - GUARD_WORDS] != GUARD || backing[count + i] != GUARD;
    if (r->bad_pixels || r->bad_guards || r->bad_source)
        r->flags |= BAD_DATA;
    return true;
}

static inline __attribute__((always_inline)) struct short_state short_state(void)
{
    struct short_state state;
    state.ticks.lo = TICKS_READ();
    state.clock = dp[CLOCK];
    state.tmem = dp[TMEM];
    state.status = dp[STATUS];
    state.current = dp[CURRENT];
    state.mi = *mi;
    state.ticks.hi = TICKS_READ();
    return state;
}

SHORT_CODE static bool short_trial(struct short_row *r, struct short_geometry g, unsigned age)
{
    uint16_t *const source = source_page + (PAGE + g.offset) / sizeof(uint16_t);
    r->source = PhysicalAddr(source);
    r->bytes = g.bytes;
    if (!short_stage(r, source))
        return false;

    volatile const uint32_t *address = dp + STATUS;
    uint32_t mask = SHORT_TMEM_BUSY, expected = SHORT_TMEM_BUSY;
    short_live = (struct short_plan){.end = short_packet.end, .kind = SHORT_EDGE};
    switch (r->observer) {
    case SHORT_STATUS:
        short_live.kind = SHORT_BUSY;
        break;
    case SHORT_CURRENT:
        address = dp + CURRENT;
        mask = UINT32_MAX;
        expected = short_live.end;
        break;
    case SHORT_IRQ:
        address = mi;
        mask = expected = MI_DP;
        break;
    default:
        short_live.kind = SHORT_TAP;
        short_live.age = age;
        if (r->observer == SHORT_TAP_TMEM)
            address = dp + TMEM;
        else if (r->observer == SHORT_TAP_CLOCK)
            address = dp + CLOCK;
        else if (r->observer == SHORT_TAP_CURRENT)
            address = dp + CURRENT;
        break;
    }
    /* Separate the priming FullSync and ACK from the measured offer. */
    wait_until(TICKS_READ(), 256);
    r->beam_before = vi[4];
    r->before = short_state();
    /* The short apertures assume warm instruction fetches, including every
       observer branch. Caller/grader placement must not decide which sampler
       lines survive between trials. Warm the complete fixed scratch image. */
    const uintptr_t sampler = (uintptr_t)ACCU_SCRATCH(rdp_short_tmem_code);
    const size_t sampler_bytes = (accu_rdp_short_tmem_end - accu_rdp_short_tmem) * sizeof(uint32_t);
    for (size_t offset = 0; offset < sampler_bytes; offset += 32)
        __asm__ volatile("cache 0x14,0(%0)" ::"r"(sampler + offset) : "memory");
    barrier();
    dp[START] = short_packet.base;
    barrier();
    ((void (*)(struct short_plan *, volatile const uint32_t *, uint32_t, uint32_t))
        ACCU_SCRATCH(rdp_short_tmem_code))(&short_live, address, mask, expected);
    const uint32_t epoch = short_live.offer.lo;
    wait_until(epoch, SHORT_SETTLE);
    r->after = short_state();
    r->plan = short_live;
    r->ack = ack_dp();
    r->beam_after = vi[4];

    if ((r->before.mi | r->ack) & MI_DP || !(r->after.mi & MI_DP) ||
        (r->before.status | r->after.status) & (DPC_UNSETTLED | SHORT_TMEM_BUSY) ||
        r->after.current != short_packet.end || dp[START] != short_packet.base ||
        dp[END] != short_packet.end || (*sp & 0xd) != 1 || ai[1] || ((*pi | *si) & PI_BUSY))
        r->flags |= BAD_DP;
    if (r->plan.offer.hi - epoch > 64 || r->beam_before != r->beam_after ||
        epoch - r->plan.clock.hi > 32 || r->plan.clock.hi - r->plan.clock.lo > 128 ||
        (r->plan.kind == SHORT_TAP &&
        ((uint32_t)(r->plan.first.after.lo - epoch - r->plan.age) > 24 ||
         r->plan.first.after.hi - r->plan.first.after.lo > 128)))
        r->flags |= BAD_PACE;
    if (r->plan.kind == SHORT_EDGE && (!r->plan.first.after.hi ||
        (r->plan.first.after.value & mask) != expected))
        r->flags |= BAD_DP;
    const uint32_t ticks = (r->after.tmem - r->before.tmem) & SHORT_MASK;
    if (r->load ? ticks == 0 : ticks != 0)
        r->flags |= BAD_SHORT_COUNTER;
    return short_copy(r, source);
}

SHORT_CODE static void short_score(void)
{
    for (unsigned visit = 0; visit < SHORT_VISITS; ++visit)
        for (unsigned profile = 0; profile < SHORT_PROFILES; ++profile) {
            for (unsigned op = 0; op < 2; ++op) {
                const unsigned total = SHORT_ROWS_TOTAL;
                const unsigned key = (profile * 2 + op) * SHORT_OBSERVERS;
                const struct short_row *const r = &short_packet.rows[visit ? total - 1 - key : key];
                const struct short_edge onset = r->plan.first, clear = r->plan.second;
                if (op && (!onset.after.hi || !clear.after.hi ||
                    !(onset.after.value & SHORT_TMEM_BUSY) || (clear.after.value & SHORT_TMEM_BUSY)))
                    short_packet.flags |= BAD_SHORT_OWNER;
                if (!op && onset.after.hi)
                    short_packet.flags |= BAD_SHORT_OWNER;
                bool active_cut = false;
                for (unsigned cut = 0; cut < SHORT_CUTS; ++cut) {
                    const unsigned tap = 3 + cut * 3;
                    const struct short_row *const status = visit ? r - tap : r + tap;
                    active_cut |= (status->plan.first.after.value & SHORT_TMEM_BUSY) != 0;
                }
                if (active_cut != (bool)op)
                    short_packet.flags |= BAD_SHORT_OWNER;
            }
        }
    unsigned short_max = 0, long_min = UINT32_MAX;
    for (unsigned i = 0; i < SHORT_ROWS_TOTAL; ++i) {
        const struct short_row *const r = &short_packet.rows[i];
        if (!r->load)
            continue;
        const unsigned ticks = (r->after.tmem - r->before.tmem) & SHORT_MASK;
        if (r->bytes == 128 && ticks > short_max)
            short_max = ticks;
        if (r->bytes == 512 && ticks < long_min)
            long_min = ticks;
    }
    if (!accu_timing_at_least((int64_t)long_min - short_max, 1))
        short_packet.flags |= BAD_SHORT_GROWTH;
}

SHORT_CODE static void short_tmem(struct accu_result *result)
{
    accu_timing_relative();
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_ai_video(result))
        return;
    accu_probe_clear_buffers(auxiliary, SOURCE + sizeof source_page - AUXILIARY);
    memset(&short_packet, 0, sizeof short_packet);
    short_packet.magic = SHORT_MAGIC;
    short_packet.stride = sizeof(struct short_row);
    short_packet.total = SHORT_ROWS_TOTAL;
    short_packet.base = PhysicalAddr(commands);
    short_packet.end = short_packet.base + SHORT_BYTES;
    short_packet.code = (uintptr_t)ACCU_SCRATCH(rdp_short_tmem_code);
    short_packet.plan = (uintptr_t)&short_live;
    short_packet.frame_bus = PhysicalAddr(frame);
    short_packet.seed_bus = PhysicalAddr(short_seed);
    const size_t bytes = (accu_rdp_short_tmem_end - accu_rdp_short_tmem) * sizeof(uint32_t);
    if (bytes > ACCU_rdp_short_tmem_code_BYTES) {
        short_packet.flags = BAD_SETUP;
        goto export;
    }
    accu_install_code(ACCU_SCRATCH(rdp_short_tmem_code), accu_rdp_short_tmem, bytes);
    const uint32_t saved_sr = C0_STATUS();
    C0_WRITE_STATUS(saved_sr & ~1u);
    if (!prepare_quiet()) {
        short_packet.flags = BAD_SETUP;
    } else {
        short_packet.vi_control = vi[0];
        short_packet.h_start = vi[9];
        short_packet.v_start = vi[10];
        for (unsigned i = 0; i < SHORT_ROWS_TOTAL; ++i) {
            struct short_row *const r = &short_packet.rows[i];
            r->visit = i / (SHORT_ROWS_TOTAL / 2);
            const unsigned key = r->visit ? SHORT_ROWS_TOTAL - 1 - i : i;
            const unsigned slot = key % SHORT_OBSERVERS;
            r->profile = key / (2 * SHORT_OBSERVERS);
            r->load = (key / SHORT_OBSERVERS) & 1;
            r->observer = slot < 3 ? slot : SHORT_TAP_STATUS + (slot - 3) % 3;
            if (!short_trial(r, short_geometry[r->profile], slot < 3 ? 0 : short_ages[(slot - 3) / 3])) {
                short_packet.flags |= BAD_DP;
                break;
            }
            short_packet.flags |= r->flags;
            ++short_packet.complete;
        }
        if (short_packet.complete == SHORT_ROWS_TOTAL)
            short_score();
    }
    if (*mi & MI_DP)
        ack_dp();
    C0_WRITE_STATUS(saved_sr);
export:
    data_cache_hit_writeback(&short_packet, sizeof short_packet);
    accu_probe_capture(PROBE_ID, &short_packet, sizeof short_packet);
    accu_exact_scored(result, short_packet.flags, BAD_SHORT_GROWTH);
}
