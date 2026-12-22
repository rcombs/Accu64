#include "probe_capture.h"
#include "probe_devices.h"
#include "probe_timing.h"
#include "rdram_fixtures.h"
#include "rdp_retained_z_geometry.h"

#include <rdk.h>
#include <stdint.h>

enum {
    MAGIC = 0x52564631, PHASES = 2, MODES = 2, VISITS = 4, CUTS = 3,
    WIDTH = 256, HEIGHT = 128, SCAN_WIDTH = 320, SCAN_HEIGHT = 240,
    CONTROL = 0x13016, VISIBLE_H = 0x006c02ec, VISIBLE_V = 0x002501ff,
    VI_REGS = 14, DRAWS = 4, TRI_WORDS = 44,
#ifdef ACCU64_RDP_POST_SP_DEPTH
    VIDEO_MODES = 2, EMPTY_V = 0x03ff0000,
#endif
#ifdef ACCU64_RDP_POST_SP
    GROUPS = 80, LIST_WORDS = 16384, OFFER_LOG = 1,
    SP_RELEASE = 8192, POLL_STEP = 256, POST_SP_LIMIT = 4000000, MI_SP = 1,
#ifdef ACCU64_RDP_PRE_YIELD
    SECOND_BURST = 16384, YIELD_RESUME = 24576, BURST_GROUPS = 28,
    PRE_YIELD_CUTS = 3,
#endif
#elif defined(ACCU64_RDP_TEXTURE_ROWS)
    GROUPS = 42, LIST_WORDS = 8192, OFFER_LOG = GROUPS + 2,
#else
    GROUPS = 24, LIST_WORDS = 8192, OFFER_LOG = GROUPS + 2,
#endif
    OFFERS = GROUPS + 2,
    STEP = 8192, FIRST = 384, PRE_FINAL = 512, LIMIT = 3000000,
    FRAME_WORDS = WIDTH * HEIGHT / 2, TEX_WORDS = 32,
    GUARD_COUNT = 8, MI_DP = 0x20, FREEZE = 2, DPC_BUSY = 0x740,
    BAD_REGION = 1, BAD_DEVICE = 2, BAD_BEAM = 4, BAD_PRIME = 8,
    BAD_DP = 16, BAD_SURFACE = 32, BAD_SCHEDULE = 64, BAD_RANGE = 128, BAD_CONTRAST = 256,
};
enum { START, END, CURRENT, STATUS, TMEM = 7 };
enum { AI_ADDR, AI_LEN, AI_CONTROL, AI_STATUS, AI_RATE, AI_BITRATE };
enum { SP_STATE, AI_LENGTH, AI_STATE, PI_STATE, SI_STATE, DEVICE_WORDS };
#define CLEAR_COLOR UINT32_C(0x294b294b)
#define CLEAR_DEPTH UINT32_C(0xfffcfffc)
#define GUARD UINT32_C(0x197e42cb)

static volatile uint32_t *const vi = (void *)0xa4400000u, *const ai = (void *)0xa4500000u;
static volatile uint32_t *const dp = (void *)0xa4100000u, *const mi_mode = (void *)0xa4300000u;
static volatile const uint32_t *const mi = (void *)0xa4300008u, *const sp = (void *)0xa4040010u;
static volatile const uint32_t *const pi = (void *)0xa4600010u, *const si = (void *)0xa4800018u;

static const uint32_t colors[2] = {RDP_RETAINED_COLOR0, RDP_RETAINED_COLOR1};
static const unsigned lines[PHASES] = {192, 416};
/* The first cut is the immediate read after END and SYNC. */
#ifndef ACCU64_RDP_RETAINED
#ifdef ACCU64_RDP_POST_SP
static const unsigned delays[CUTS] = {65536, 524288, 1048576};
#else
static const unsigned delays[CUTS] = {0, 65536, 147456};
#endif
#endif
static const struct footprint footprints[] = {RDP_RETAINED_FOOTPRINTS};

#ifdef ACCU64_RDP_VISITS
enum { OBS_VISITS = 2, READOUTS = 3, LANDMARKS = 5 };
enum { SPARSE, CURSOR_ONLY, COLOR_DEPTH };
/* Group 8, first cyan triangle, first cyan group, group 20, terminal END. */
static const uint32_t offsets[LANDMARKS] = {5992, 9184, 9712, 14920, 17904};
#elif defined(ACCU64_RDP_POST_SP)
#elif defined(ACCU64_RDP_RETAINED)
enum { READOUTS = 2, FIRST_POLL = 256, POLL_STEP = 256 };
enum { MI_ONLY, MI_AND_CURRENT };
#ifdef ACCU64_RDP_RETAINED_AA
enum { AA_MODES = 2, AA_CONTROL_STEP = 1 << 8 };
#endif
#else
#endif

struct fetch_arena {
    _Alignas(2048) uint32_t list[LIST_WORDS];
    _Alignas(2048) uint32_t texture[2][TEX_WORDS];
    _Alignas(2048) uint32_t color[FRAME_WORDS + 2 * GUARD_COUNT];
    _Alignas(2048) uint32_t depth[FRAME_WORDS + 2 * GUARD_COUNT];
    _Alignas(2048) uint16_t scan[SCAN_WIDTH * SCAN_HEIGHT];
    _Alignas(64) uint32_t prime[64];
};
enum { ARENA_PHYSICAL = 0x1b3000, ORIGINAL_PHYSICAL = 0x23000 };
#define arena (*(struct fetch_arena *)(uintptr_t)(0x80000000u | ARENA_PHYSICAL))
_Static_assert(ARENA_PHYSICAL >= (ACCU_SCRATCH_BASE & 0x1fffffffu) &&
               ARENA_PHYSICAL + sizeof arena <= (ACCU_SCRATCH_BASE & 0x1fffffffu) + ACCU_PROBE_PACKET_OFFSET,
               "Fetch fixture fits below RAW storage");
static uint32_t ends[OFFERS];

#ifdef ACCU64_RDP_UPLOAD_VISIBILITY
enum { PLACEMENTS = 4, WATCHES = 3, WATCH_VISITS = 2, WATCH_OBSERVERS = 1 + 2 * WATCHES };
enum { WATCH_OFFER = 2 };
enum { PREFILL, AFTER_ONE, AFTER_TWO, AFTER_FOUR, TAG_STATES };
/* Aligned pairs in the original triangle footprints. The corresponding
 * shams use the same scanline in Z outside all draw footprints. */
static const struct { unsigned y, x, dummy_x; } watches[WATCHES] = {
    {12, 20, 4}, {16, 144, 0}, {49, 138, 10},
};
enum { HIGH_COLOR = 0x3bb800, HIGH_DEPTH = 0x3cc000 };
#define high_color (*(uint32_t (*)[FRAME_WORDS + 2 * GUARD_COUNT])(uintptr_t)(0x80000000u | HIGH_COLOR))
#define high_depth (*(uint32_t (*)[FRAME_WORDS + 2 * GUARD_COUNT])(uintptr_t)(0x80000000u | HIGH_DEPTH))
_Static_assert(HIGH_COLOR >= ACCU_EXPANSION_FIXTURE_BASE &&
               HIGH_COLOR + sizeof high_color <= HIGH_DEPTH &&
               HIGH_DEPTH + sizeof high_depth <= ACCU_BASE_RAM_BYTES - 0x10000,
               "Upper surfaces fit between the heap and base-RAM stack");
_Static_assert(ARENA_PHYSICAL + offsetof(struct fetch_arena, color) + 0x200000 == HIGH_COLOR &&
               ARENA_PHYSICAL + offsetof(struct fetch_arena, depth) + 0x200000 == HIGH_DEPTH,
               "Reciprocal surface placement");
static _Alignas(64) uint32_t prefix[20 + TRI_WORDS * DRAWS + 2];
#endif

struct bracket { uint32_t lo, hi; };
struct offer { struct bracket count; uint32_t end; };
struct snapshot {
    struct bracket count;
    uint32_t end, current, status, mi, beam;
};
#ifdef ACCU64_RDP_PRE_YIELD
struct yield_cursor {
    struct snapshot range;
    uint32_t start;
};
#endif
#if defined(ACCU64_RDP_VISITS) || defined(ACCU64_RDP_RETAINED) || defined(ACCU64_RDP_POST_SP)
struct cursor_read {
    struct bracket count;
    uint32_t current;
};
#endif
#ifdef ACCU64_RDP_AA_CURSOR
enum { AA_WINDOWS = 2, AA_WINDOW_BYTES = 512, AA_SAMPLES = 16 };
/* Begin at the ends of groups 8 and 20 in the unchanged command list. */
static const unsigned aa_offsets[AA_WINDOWS] = {5992, 14920};
struct aa_sample {
    struct cursor_read below, first;
    uint32_t status, beam, confirm, mi_before, mi_after, checked_at;
};
_Static_assert(sizeof(struct aa_sample) == 48, "AA cursor sample layout");
#endif
#ifdef ACCU64_RDP_VISITS
struct landmark {
    struct cursor_read below, first;
    struct snapshot before, after;
    struct bracket readout;
    uint32_t colors[4], depths[4];
};
struct observer {
    unsigned next;
    struct cursor_read previous;
};
_Static_assert(sizeof(struct landmark) == 120, "Landmark layout");
#endif
#ifdef ACCU64_RDP_UPLOAD_CUTS
/* Sample before these zero-based END writes, including the original final cut. */
static const unsigned upload_offers[] = {2, 4, 8, 12, 16, OFFERS - 1};
enum { UPLOAD_CUTS = sizeof upload_offers / sizeof *upload_offers, REPEATED_UPLOADS = GROUPS / 2 };
enum { LOADBLOCK = 0xf3000000u, LOADBLOCK_TILE7 = (7u << 24) | (63u << 12) | 256 };
struct upload_cut {
    struct snapshot state;
    struct bracket counter;
    uint32_t tmem_or_start;
};
#ifdef ACCU64_RDP_UPLOAD_VISIBILITY
struct visibility_cut {
    uint32_t sequence, address;
    struct bracket access;
    uint32_t value, current_after, mi_after, after_count, final;
};
struct tag_reference {
    uint32_t color, depth, words[MODES][TAG_STATES][WATCHES];
};
#endif
#endif
struct trial {
    uint32_t failed, halfline, control, horizontal, mode_write_beam;
    uint32_t epoch, edge_lo, previous_line, launch_line;
    uint32_t before[DEVICE_WORDS], after[DEVICE_WORDS];
    struct bracket start;
#ifndef ACCU64_RDP_RETAINED
    struct bracket fetched;
#endif
    struct bracket irq;
    struct snapshot pre_final;
#ifndef ACCU64_RDP_RETAINED
    struct snapshot cuts[CUTS];
#endif
    struct snapshot terminal;
    uint32_t ack, pixels[4], depths[4], color_hash, depth_hash, guard_errors;
    struct offer offers[OFFER_LOG];
#ifdef ACCU64_RDP_POST_SP
    struct bracket sp_release, final_sp;
    struct snapshot at_sp;
    uint32_t sp_status, sp_ack;
#ifdef ACCU64_RDP_PRE_YIELD
    struct bracket first_release, second_request, yield_request;
    struct yield_cursor backlog[PRE_YIELD_CUTS];
    struct bracket first_sp;
    uint32_t yield_status, yield_pc, yield_ack;
#endif
#ifdef ACCU64_RDP_POST_SP_DEPTH
    uint32_t depth_clear, stop_vi, vertical;
#endif
#elif defined(ACCU64_RDP_VISITS)
    uint32_t readout;
    struct landmark marks[LANDMARKS];
#elif defined(ACCU64_RDP_RETAINED)
    uint32_t readout, raw_mi, polls, max_late;
    struct cursor_read first, last_nonterminal, first_terminal;
#ifdef ACCU64_RDP_UPLOAD_CUTS
    uint32_t keep_uploads, observe_uploads, command_hash, texture_hash, tmem_start, tmem_end;
    struct bracket tmem_start_count;
    struct upload_cut upload_cuts[UPLOAD_CUTS];
#ifdef ACCU64_RDP_UPLOAD_VISIBILITY
    struct visibility_cut visibility;
#endif
#endif
#ifdef ACCU64_RDP_AA_CURSOR
    struct aa_sample aa_samples[AA_WINDOWS][AA_SAMPLES];
#endif
#endif
};
_Static_assert(sizeof(struct snapshot) == 28, "Snapshot layout");
#ifdef ACCU64_RDP_VISITS
_Static_assert(sizeof(struct trial) == 1204, "Visit trial layout");
#elif defined(ACCU64_RDP_POST_SP_DEPTH)
_Static_assert(sizeof(struct trial) == 364, "Post-SP depth trial layout");
#elif defined(ACCU64_RDP_PRE_YIELD)
_Static_assert(sizeof(struct trial) == 492, "Pre-yield trial layout");
#elif defined(ACCU64_RDP_POST_SP)
_Static_assert(sizeof(struct trial) == 352, "Post-SP trial layout");
#elif defined(ACCU64_RDP_AA_CURSOR)
_Static_assert(sizeof(struct trial) == 2096, "Retained AA cursor trial layout");
#elif defined(ACCU64_RDP_UPLOAD_VISIBILITY)
_Static_assert(sizeof(struct trial) == 868, "Upload visibility trial layout");
#elif defined(ACCU64_RDP_UPLOAD_CUTS)
_Static_assert(sizeof(struct trial) == 832, "Upload cuts trial layout");
#elif defined(ACCU64_RDP_TEXTURE_ROWS)
_Static_assert(sizeof(struct trial) == 776, "Texture row helper layout");
#elif defined(ACCU64_RDP_RETAINED)
_Static_assert(sizeof(struct trial) == 560, "Retained trial layout");
#else
_Static_assert(sizeof(struct trial) == 600, "Trial layout");
#endif

struct rdp_vi_fetch_report {
    uint32_t magic, version, ready, failed, tv, attempted, complete, warm_complete,
             base, end, texture, color, depth, scan, group_count, step, first, offered,
#ifdef ACCU64_RDP_RETAINED
             first_poll, poll_step, visits,
#else
             delays[CUTS],
#endif
             launch_lines[PHASES], vi[VI_REGS], checksum;
#ifdef ACCU64_RDP_VISITS
    uint32_t offsets[LANDMARKS];
#endif
    struct trial warm[MODES];
#ifdef ACCU64_RDP_UPLOAD_VISIBILITY
    struct tag_reference tags[PLACEMENTS];
    struct trial trials[PHASES][WATCH_VISITS][PLACEMENTS][WATCH_OBSERVERS][MODES];
#elif defined(ACCU64_RDP_POST_SP_DEPTH)
    struct trial trials[PHASES][VISITS][VIDEO_MODES][MODES];
#elif defined(ACCU64_RDP_VISITS)
    struct trial trials[PHASES][OBS_VISITS][READOUTS][MODES];
#elif defined(ACCU64_RDP_RETAINED_AA)
    struct trial trials[PHASES][VISITS][AA_MODES][READOUTS][MODES];
#elif defined(ACCU64_RDP_RETAINED)
    struct trial trials[PHASES][VISITS][READOUTS][MODES];
#else
    struct trial trials[PHASES][VISITS][MODES];
#endif
};
#define report (*(struct rdp_vi_fetch_report *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof report <= ACCU_probe_packet_BYTES, "Probe packet scratch capacity");
#ifdef ACCU64_RDP_VISITS
_Static_assert(sizeof report == 31476, "Visit USB layout");
#elif defined(ACCU64_RDP_POST_SP_DEPTH)
_Static_assert(sizeof report == 12528, "Post-SP depth USB layout");
#elif defined(ACCU64_RDP_PRE_YIELD)
_Static_assert(sizeof report == 9008, "Pre-yield USB layout");
#elif defined(ACCU64_RDP_POST_SP)
_Static_assert(sizeof report == 6488, "Post-SP USB layout");
#elif defined(ACCU64_RDP_AA_CURSOR)
_Static_assert(sizeof report == 138488, "Retained AA cursor USB layout");
#elif defined(ACCU64_RDP_RETAINED_AA)
_Static_assert(sizeof report == 37112, "Retained AA USB layout");
#elif defined(ACCU64_RDP_UPLOAD_VISIBILITY)
_Static_assert(sizeof report == 196736, "Upload visibility USB layout");
#elif defined(ACCU64_RDP_UPLOAD_CUTS)
_Static_assert(sizeof report == 28440, "Upload cuts USB layout");
#elif defined(ACCU64_RDP_TEXTURE_ROWS)
_Static_assert(sizeof report == 26536, "Texture row helper storage");
#elif defined(ACCU64_RDP_RETAINED)
_Static_assert(sizeof report == 19192, "Retained USB layout");
#else
_Static_assert(sizeof report == 10952, "USB layout");
#endif


#ifdef ACCU64_RDP_POST_SP_DEPTH
enum {
    DEPTH_PRELOADED_VERSION = 12, DEPTH_PRELOADED_MAGIC = 0x44545031, /* DTP1 */
    DEPTH_FIRST_VERSION = 13, DEPTH_FIRST_MAGIC = 0x44545032, /* DTP2 */
    DEPTH_PLACEMENT_VERSION = 14, DEPTH_PLACEMENT_MAGIC = 0x44545033, /* DTP3 */
    DEPTH_MIXED_VERSION = 15, DEPTH_MIXED_RECIPROCAL_VERSION = 16,
    DEPTH_PLACEMENTS = 4, DEPTH_REGION_SHIFT = 0x400000,
    DEPTH_CLEAR_IMAGE_WORD = 9, DEPTH_Z_IMAGE_WORD = 7, DEPTH_COLOR_IMAGE_WORD = 17,
    DEPTH_PRIMER_WORDS = 38, DEPTH_PLACEMENT_TRIALS = PHASES * VISITS * DEPTH_PLACEMENTS * MODES,
    DEPTH_TMEM_SECOND = 0x20, DEPTH_RENDER_TILE = 1 << 16, DEPTH_RENDER_TILE_MASK = 7 << 16,
    DEPTH_HEADER_WORDS = 10, DEPTH_GROUP_WORDS = 10 + TRI_WORDS * DRAWS,
    DEPTH_LOAD = 0xf3000000u, DEPTH_LOAD_ARGS = (7u << 24) | (63u << 12) | 256,
    DEPTH_BAD_LIST = 1 << 10, DEPTH_BAD_COUNTER_WINDOW = 1 << 11,
    DEPTH_BAD_COUNTER_CONTRAST = 1 << 12, DEPTH_BAD_PHASE = 1 << 13,
    DEPTH_BAD_PLACEMENT_CONTRAST = 1 << 14, DEPTH_BAD_CADENCE_CONTRAST = 1 << 15,
};
enum depth_treatment { DEPTH_UPLOADS, DEPTH_PRELOAD_ALL, DEPTH_PRELOAD_FIRST };
struct depth_counter_sample { struct bracket count; uint32_t value; };
struct depth_counter_record { struct depth_counter_sample baseline, terminal; };
struct depth_counter_report {
    struct depth_counter_record warm[MODES];
    struct depth_counter_record trials[PHASES][VISITS][VIDEO_MODES][MODES];
};
struct depth_texture_scratch {
    struct trial trial;
    struct depth_counter_record counter;
};
struct depth_texture_witness {
    uint32_t hash, canonical_hash, loads, tile1_draws, source_errors;
};
struct depth_texture_report {
    uint32_t magic, second_tmem, stride;
    struct depth_texture_witness warm[MODES];
    struct depth_texture_witness trials[PHASES][VISITS][VIDEO_MODES][MODES];
    uint32_t live;
};
struct depth_placement_row {
    struct trial trial;
    struct depth_texture_witness texture;
    struct depth_counter_record counter;
    uint32_t sequence, color, depth, clear_image, primer_hash;
};
struct depth_placement_report {
    uint32_t header[offsetof(struct rdp_vi_fetch_report, warm) / sizeof(uint32_t)];
    uint32_t magic, stride, placements, shift, live, treatment;
    struct depth_placement_row warm[MODES];
    struct depth_placement_row trials[PHASES][VISITS][DEPTH_PLACEMENTS][MODES];
};
#define depth_placement (*(struct depth_placement_report *)ACCU_SCRATCH(depth_placement_raw))
ACCU_SCRATCH_CHECK(depth_placement_raw, 0x8000, 32);
ACCU_SCRATCH_BEFORE(depth_texture_live, depth_placement_raw);
_Static_assert(sizeof depth_placement <= ACCU_depth_placement_raw_BYTES &&
               sizeof(struct depth_placement_row) == 428 &&
               offsetof(struct depth_placement_report, warm) == 176,
               "Depth placement packet is disjoint from the fixed timing record");
_Static_assert(ARENA_PHYSICAL + DEPTH_REGION_SHIFT + offsetof(struct fetch_arena, color) >= ACCU_EXPANSION_FIXTURE_BASE &&
               ARENA_PHYSICAL + DEPTH_REGION_SHIFT + offsetof(struct fetch_arena, depth) + sizeof arena.depth <= 0x7f0000,
               "Relocated color and Z fit in guarded Expansion Pak scratch");

#define depth_scratch (*(struct depth_texture_scratch *)ACCU_SCRATCH(depth_texture_live))
#define depth_textures (*(struct depth_texture_report *)(ACCU_SCRATCH(probe_packet) + sizeof report))
#define depth_counters (*(struct depth_counter_report *)(ACCU_SCRATCH(probe_packet) + sizeof report + sizeof depth_textures))
_Static_assert(sizeof report + sizeof depth_textures + sizeof depth_counters <=
                   ACCU_depth_texture_live_OFFSET - ACCU_probe_packet_OFFSET &&
               sizeof depth_scratch <= ACCU_depth_texture_live_BYTES &&
               sizeof depth_textures == 696 && sizeof depth_counters == 816,
               "Depth preload packet and live record layout");
#endif

static uint32_t bus(const void *p)
{
    return PhysicalAddr(p);
}

#if defined(ACCU64_RDP_UPLOAD_VISIBILITY) || defined(ACCU64_RDP_POST_SP_DEPTH)
static volatile uint32_t *surface(uint32_t address)
{
    return (void *)(uintptr_t)(0xa0000000u | address);
}
#endif

#ifdef ACCU64_RDP_UPLOAD_VISIBILITY
static uint32_t watch_address(unsigned tag, bool dummy)
{
    const unsigned x = dummy ? watches[tag].dummy_x : watches[tag].x;
    return report.depth + 2 * (watches[tag].y * WIDTH + x);
}

static void select_placement(unsigned placement)
{
    report.color = bus((placement & 2 ? high_color : arena.color) + GUARD_COUNT);
    report.depth = bus((placement & 1 ? high_depth : arena.depth) + GUARD_COUNT);
}
#endif

static void sync_bus(void)
{
    __asm__ volatile("sync" ::: "memory");
}

static void device_state(uint32_t out[DEVICE_WORDS])
{
    out[SP_STATE] = *sp;
    out[AI_LENGTH] = ai[AI_LEN];
    out[AI_STATE] = ai[AI_STATUS];
    out[PI_STATE] = *pi;
    out[SI_STATE] = *si;
}

static bool quiet(const uint32_t state[DEVICE_WORDS])
{
    return (state[SP_STATE] & 0xd) == 1 && !state[AI_LENGTH] &&
           !(state[AI_STATE] & 0xc0000000u) && !((state[PI_STATE] | state[SI_STATE]) & 3);
}

static bool drain_empty_ai(void)
{
    if (ai[AI_LEN] || (ai[AI_STATUS] & 0x80000000u))
        return false;
    ai[AI_RATE] = 0x05f0;
    ai[AI_CONTROL] = 1;
    const uint32_t start = TICKS_READ();
    uint32_t idle = start;
    do {
        const uint32_t status = ai[AI_STATUS], len = ai[AI_LEN], now = TICKS_READ();

        if ((status & 0xc0000000u) || len)
            idle = now;
        else if (now - idle >= TICKS_FROM_MS(1)) {
            ai[AI_CONTROL] = 0;
            ai[AI_STATUS] = 0;
            return true;
        }
    } while (TICKS_READ() - start < TICKS_FROM_MS(10));
    ai[AI_CONTROL] = 0;
    return false;
}

static void ack_dp(void)
{
    *mi_mode = 0x800;
    sync_bus();
}

static bool wait_line(unsigned target)
{
    const uint32_t start = TICKS_READ();
    do {
        if ((vi[4] & 0x3fe) == target)
            return true;
    } while (TICKS_READ() - start < TICKS_FROM_MS(40));
    return false;
}

static bool configure_video(void)
{
    const uint32_t mode[VI_REGS] = {
        CONTROL, bus(arena.scan), SCAN_WIDTH, 1023, 0, 0x03e52239,
        525, 3093, 0x0c150c15, 0, 0x03ff0000, 0x000e0204, 512, 1024,
    };
    if ((vi[0] & 3) && vi[9] && !wait_line(2))
        return false;
    vi[0] = 0;

    for (unsigned i = 1; i < VI_REGS; ++i)
        if (i != 4)
            vi[i] = mode[i];
    vi[0] = CONTROL;
    sync_bus();
    if (!wait_line(2) || !wait_line(0))
        return false;
    vi[10] = VISIBLE_V;
    sync_bus();

    for (unsigned i = 0; i < VI_REGS; ++i)
        report.vi[i] = vi[i];
    return true;
}

static bool settle_video(struct trial *r, bool visible)
{
    if (!wait_line(522))
        return false;
    r->mode_write_beam = vi[4];
#ifdef ACCU64_RDP_RETAINED_AA
    vi[0] = r->control;
#endif
    vi[9] = visible ? VISIBLE_H : 0;
#ifdef ACCU64_RDP_POST_SP_DEPTH
    vi[10] = r->stop_vi ? EMPTY_V : VISIBLE_V;
#endif
    sync_bus();
    return wait_line(0) && wait_line(522);
}

static bool align_launch(struct trial *r, unsigned target)
{
    uint32_t last = TICKS_READ();
    const uint32_t start = last;
    uint32_t prior = vi[4];
    do {
        const uint32_t before = TICKS_READ();
        const uint32_t current = vi[4];
        if ((prior & 0x3fe) == target - 2 && (current & 0x3fe) == target) {
            r->epoch = TICKS_READ();
            r->edge_lo = last;
            r->previous_line = prior;
            r->launch_line = current;
            return true;
        }
        last = before;
        prior = current;
    } while (TICKS_READ() - start < TICKS_FROM_MS(40));
    return false;
}

static void command(uint32_t **p, uint32_t hi, uint32_t lo)
{
    *(*p)++ = hi;
    *(*p)++ = lo;
}

static void triangle(uint32_t **p, const struct footprint *f, unsigned index)
{
    const unsigned bottom = (f->y + f->rows) * 4;
#if defined(ACCU64_RDP_POST_SP) || defined(ACCU64_RDP_TEXTURE_ROWS)
    const uint32_t z = (0x28000u - index * 0x180u) << 13;
#else
    const uint32_t z = (0x28000u - index * 0x600u) << 13;
#endif
    const uint32_t words[TRI_WORDS] = RDP_RETAINED_TRIANGLE(f, bottom, z);

    memcpy(*p, words, sizeof words);
    *p += TRI_WORDS;
}

static uint32_t hash_words(const volatile uint32_t *data, unsigned words)
{
    uint32_t hash = 2166136261u;
    for (unsigned i = 0; i < words; ++i)
        hash = (hash ^ data[i]) * 16777619u;
    return hash;
}

static uint32_t stream_hash(const volatile uint32_t *data, unsigned words)
{
    enum { FIRST_TEXTURE_ADDRESS = 13, GROUP_WORDS = 10 + TRI_WORDS * DRAWS };
    uint32_t hash = 2166136261u;
    for (unsigned i = 0; i < words; ++i) {
        uint32_t word = data[i];
        /* Keep the archived command fingerprint address-normalized. */
        if (i >= FIRST_TEXTURE_ADDRESS && (i - FIRST_TEXTURE_ADDRESS) % GROUP_WORDS == 0)
            word -= ARENA_PHYSICAL - ORIGINAL_PHYSICAL;
        hash = (hash ^ word) * 16777619u;
    }
    return hash;
}

static void prepare(void)
{
    for (unsigned i = 0; i < sizeof arena.scan / sizeof *arena.scan; ++i)
        arena.scan[i] = (i / SCAN_WIDTH & 16) ? 0x5295 : 0x318d;
    for (unsigned bank = 0; bank < 2; ++bank)
        for (unsigned i = 0; i < TEX_WORDS; ++i)
            arena.texture[bank][i] = colors[bank];

    uint32_t *p = arena.list;
    const uint64_t combiner = RDPQ_COMBINER_TEX_SHADE;
    command(&p, 0xe7000000, 0);
    command(&p, 0xfc000000 | ((combiner >> 32) & 0xffffff), (uint32_t)combiner);
    command(&p, 0xef882c3f, 0x00552078);
    command(&p, 0xf5101000, 0x00080200);
    command(&p, 0xf2000000, (31 * 4 << 12) | 4);
    ends[0] = bus(p);
    for (unsigned g = 0; g < GROUPS; ++g) {
#ifdef ACCU64_RDP_TEXTURE_ROWS
        const unsigned bank = g >= ACCU64_RDP_TEXTURE_ROWS;
#else
        const unsigned bank = g >= GROUPS / 2;
#endif
        command(&p, 0xe7000000, 0);
        command(&p, 0xfd10001f, bus(arena.texture[bank]));
        command(&p, 0xf5100000, 7u << 24);
        command(&p, 0xe6000000, 0);
        command(&p, 0xf3000000, (7u << 24) | (63u << 12) | 256);

        for (unsigned i = 0; i < DRAWS; ++i)
            triangle(&p, &footprints[2 * bank + (i & 1)], g * DRAWS + i);
        ends[g + 1] = bus(p);
    }
    command(&p, 0xe9000000, 0);
    ends[OFFERS - 1] = report.end = bus(p);
    report.checksum = stream_hash(arena.list, p - arena.list);
    data_cache_hit_writeback(arena.list, (p - arena.list) * 4);
    data_cache_hit_writeback(arena.texture, sizeof arena.texture);

    data_cache_hit_writeback(arena.scan, sizeof arena.scan);
    sync_bus();
}

#ifdef ACCU64_RDP_UPLOAD_CUTS
static void select_uploads(struct trial *r)
{
    for (unsigned g = 0; g < REPEATED_UPLOADS; ++g) {
        /* The fifth qword is the only changed slot in each first-half group. */
        uint32_t *const upload = arena.list + (ends[g] - report.base) / 4 + 8;
        upload[0] = r->keep_uploads ? LOADBLOCK : 0;
        upload[1] = r->keep_uploads ? LOADBLOCK_TILE7 : 0;
    }
    data_cache_hit_writeback(arena.list, report.end - report.base);
    sync_bus();
    r->command_hash = stream_hash(UncachedAddr(arena.list), (report.end - report.base) / 4);
}
#endif


#ifdef ACCU64_RDP_POST_SP_DEPTH
#define DEPTH_SCOPE_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.3.depth_texture")))

static inline bool omit_depth_load(unsigned group, enum depth_treatment treatment)
{
    return treatment == DEPTH_PRELOAD_ALL || (treatment == DEPTH_PRELOAD_FIRST && group < GROUPS / 2);
}

DEPTH_SCOPE_CODE static void depth_read_counter(struct depth_counter_sample *sample)
{
    const uint32_t lo = TICKS_READ();
    const uint32_t value = dp[TMEM];
    const uint32_t hi = TICKS_READ();
    *sample = (struct depth_counter_sample){{lo, hi}, value};
}

DEPTH_SCOPE_CODE static void depth_select_textures(enum depth_treatment treatment)
{
    for (unsigned g = 0; g < GROUPS; ++g) {
        uint32_t *const group = arena.list + (ends[g] - report.base) / 4;
        const bool omit = omit_depth_load(g, treatment);
        group[8] = omit ? 0 : DEPTH_LOAD;
        group[9] = omit ? 0 : DEPTH_LOAD_ARGS;
        const uint32_t tile = treatment == DEPTH_PRELOAD_ALL && g >= GROUPS / 2 ? DEPTH_RENDER_TILE : 0;
        for (unsigned d = 0; d < DRAWS; ++d) {
            uint32_t *const edge = group + 10 + d * TRI_WORDS;
            *edge = (*edge & ~DEPTH_RENDER_TILE_MASK) | tile;
        }
    }

    data_cache_hit_writeback(arena.list, report.end - report.base);
    sync_bus();
}

/* Both treatments have the first texture resident at the original
   TMEM address. DTP1 also seeds a second slot for its alternate tile. */
DEPTH_SCOPE_CODE static void depth_prime_textures(uint32_t **p, bool both)
{
    command(p, 0xe7000000, 0);
    command(p, 0xef882c3f, 0x00552078);
    for (unsigned bank = 0; bank < (both ? 2u : 1u); ++bank) {
        command(p, 0xfd10001f, bus(arena.texture[bank]));
        command(p, 0xf5100000 | (bank ? DEPTH_TMEM_SECOND : 0), 7u << 24);
        command(p, 0xe6000000, 0);
        command(p, DEPTH_LOAD, DEPTH_LOAD_ARGS);
        command(p, 0xe7000000, 0);
    }

    if (both) {
        command(p, 0xf5101000 | DEPTH_TMEM_SECOND, 0x01080200);
        command(p, 0xf2000000, 0x01000000 | (31 * 4 << 12) | 4);
    }
}
#endif

#ifdef ACCU64_RDP_POST_SP_DEPTH
enum { DEPTH_MIXED_PATTERNS = 2, DEPTH_MIXED_SEEDS = 4 };
static inline bool depth_mixed_seed(uint32_t seed)
{
    return seed && seed <= DEPTH_MIXED_SEEDS;
}

static inline uint32_t depth_scalar_seed(uint32_t seed)
{
    return depth_mixed_seed(seed) ? CLEAR_DEPTH : seed;
}

static bool depth_mixed_near(uint32_t seed, unsigned footprint, unsigned row);
static void depth_prime_mixed(uint32_t seed);
#endif

static bool prime(uint32_t depth_clear)
{
#ifdef ACCU64_RDP_POST_SP_DEPTH
    const uint32_t seed = depth_clear;
    depth_clear = depth_scalar_seed(seed);
#endif
    const uint32_t extent = ((WIDTH - 1) * 4 << 12) | (HEIGHT - 1) * 4;
    uint32_t *p = arena.prime;
    command(&p, 0xe7000000, 0);
    command(&p, 0xed000000, (WIDTH * 4 << 12) | HEIGHT * 4);
    command(&p, 0xef300000, 0);
    command(&p, 0xfe000000, report.depth);
    command(&p, 0xff100000 | (WIDTH - 1), report.depth);
    command(&p, 0xf7000000, depth_clear);
    command(&p, 0xf6000000 | extent, 0);
    command(&p, 0xe7000000, 0);
    command(&p, 0xff100000 | (WIDTH - 1), report.color);
    command(&p, 0xf7000000, CLEAR_COLOR);
    command(&p, 0xf6000000 | extent, 0);
#ifdef ACCU64_RDP_UPLOAD_CUTS
    /* Both timed lists start with the same first-half texture resident. */
    command(&p, 0xe7000000, 0);
    command(&p, 0xef882c3f, 0x00552078);
    command(&p, 0xfd10001f, bus(arena.texture[0]));
    command(&p, 0xf5100000, 7u << 24);
    command(&p, 0xe6000000, 0);
    command(&p, LOADBLOCK, LOADBLOCK_TILE7);
#endif
#ifdef ACCU64_RDP_POST_SP_DEPTH
    if (report.version >= DEPTH_PRELOADED_VERSION)
        depth_prime_textures(&p, report.version == DEPTH_PRELOADED_VERSION);
#endif
    command(&p, 0xe9000000, 0);

    data_cache_hit_writeback(arena.prime, (p - arena.prime) * 4);
#if defined(ACCU64_RDP_UPLOAD_VISIBILITY) || defined(ACCU64_RDP_POST_SP_DEPTH)
    volatile uint32_t *const color = surface(report.color) - GUARD_COUNT;
    volatile uint32_t *const depth = surface(report.depth) - GUARD_COUNT;
#else
    volatile uint32_t *const color = UncachedAddr(arena.color);
    volatile uint32_t *const depth = UncachedAddr(arena.depth);
#endif
    for (unsigned i = 0; i < GUARD_COUNT; ++i) {
        color[i] = depth[i] = GUARD;
        color[GUARD_COUNT + FRAME_WORDS + i] = depth[GUARD_COUNT + FRAME_WORDS + i] = GUARD;
    }
    sync_bus();
    dp[START] = bus(arena.prime);
    sync_bus();
    dp[END] = bus(p);
    sync_bus();

    const uint32_t started = TICKS_READ();
    do {
        if (*mi & MI_DP) {
            ack_dp();
            const bool idle = !(*mi & MI_DP) && dp[CURRENT] == bus(p) && !(dp[STATUS] & (DPC_BUSY | FREEZE));
#ifdef ACCU64_RDP_POST_SP_DEPTH
            if (idle && depth_mixed_seed(seed))
                depth_prime_mixed(seed);
#endif
            return idle;
        }
    } while (TICKS_READ() - started < LIMIT);
    return false;
}

#ifdef ACCU64_RDP_UPLOAD_VISIBILITY
static bool submit_prefix(unsigned draws)
{
    /* Only the calibration uses a copied prefix and its own FullSync. */
    const unsigned words = 20 + draws * TRI_WORDS;
    memcpy(prefix, arena.list, words * sizeof *prefix);
    uint32_t *end = prefix + words;
    command(&end, 0xe9000000, 0);
    data_cache_hit_writeback(prefix, (end - prefix) * sizeof *prefix);
    sync_bus();
    dp[START] = bus(prefix);
    sync_bus();
    dp[END] = bus(end);
    sync_bus();

    const uint32_t start = TICKS_READ();
    do {
        if (*mi & MI_DP) {
            ack_dp();
            return !(*mi & MI_DP) && dp[CURRENT] == bus(end) && !(dp[STATUS] & (DPC_BUSY | FREEZE));
        }
    } while (TICKS_READ() - start < LIMIT);
    return false;
}

static bool calibrate_tags(void)
{
    static const unsigned draws[TAG_STATES] = {0, 1, 2, 4};
    for (unsigned placement = 0; placement < PLACEMENTS; ++placement) {
        struct tag_reference *const ref = &report.tags[placement];
        select_placement(placement);
        ref->color = report.color;
        ref->depth = report.depth;
        for (unsigned stream = 0; stream < MODES; ++stream) {
            struct trial settings = {.keep_uploads = stream};
            select_uploads(&settings);
            for (unsigned state = 0; state < TAG_STATES; ++state) {
                if (!prime(CLEAR_DEPTH) || (draws[state] && !submit_prefix(draws[state])))
                    return false;
                for (unsigned tag = 0; tag < WATCHES; ++tag)
                    ref->words[stream][state][tag] = *surface(watch_address(tag, false));
            }
        }
    }
    select_placement(0);
    return true;
}
#endif

#ifdef ACCU64_RDP_UPLOAD_CUTS
static struct snapshot sample_at(uint32_t epoch, unsigned cursor)
#else
static struct snapshot sample(uint32_t epoch)
#endif
{
    struct snapshot s;
    s.count.lo = TICKS_READ() - epoch;
#ifdef ACCU64_RDP_UPLOAD_CUTS
    s.current = dp[cursor];
#else
    s.current = dp[CURRENT];
#endif
    s.end = dp[END];
    s.status = dp[STATUS];
    s.mi = *mi;
    s.beam = vi[4];
    s.count.hi = TICKS_READ() - epoch;
    return s;
}

#ifdef ACCU64_RDP_UPLOAD_CUTS
static struct snapshot sample(uint32_t epoch)
{
    return sample_at(epoch, CURRENT);
}

#ifdef ACCU64_RDP_UPLOAD_VISIBILITY
static struct snapshot sample_watch(struct trial *r)
{
    struct visibility_cut *const read = &r->visibility;
    const volatile uint32_t *const word = surface(read->address);
    struct snapshot s;
    uint32_t lo, hi, value;
    s.count.lo = TICKS_READ() - r->epoch;
    s.current = dp[CURRENT];
    __asm__ volatile(
        ".set push\n\t.set noreorder\n\t"
        "mfc0 %0,$9\n\tlw %1,0(%3)\n\tmfc0 %2,$9\n\t"
        ".set pop"
        : "=&r"(lo), "=&r"(value), "=&r"(hi) : "r"(word) : "memory");
    /* A stable cursor on both sides bounds fetch independently of the word. */
    read->current_after = dp[CURRENT];
    read->mi_after = *mi;
    read->after_count = TICKS_READ() - r->epoch;
    read->access = (struct bracket){lo - r->epoch, hi - r->epoch};
    read->value = value;
    s.end = dp[END];
    s.status = dp[STATUS];
    s.mi = read->mi_after;
    s.beam = vi[4];
    s.count.hi = TICKS_READ() - r->epoch;
    return s;
}
#endif

static void sample_upload(struct trial *r, unsigned cut)
{
    struct upload_cut *const mark = &r->upload_cuts[cut];
    const bool final = cut == UPLOAD_CUTS - 1;
    /* Retain the original final CURRENT in both observers. Earlier
     * dummy apertures replace CURRENT and TMEM with reads of DPC START. */
#ifdef ACCU64_RDP_UPLOAD_VISIBILITY
    if (upload_offers[cut] == WATCH_OFFER && r->visibility.address)
        mark->state = sample_watch(r);
    else
#endif
        mark->state = sample_at(r->epoch, final || r->observe_uploads ? CURRENT : START);
    mark->counter.lo = TICKS_READ() - r->epoch;
    mark->tmem_or_start = dp[r->observe_uploads ? TMEM : START];
    mark->counter.hi = TICKS_READ() - r->epoch;

    if (final)
        r->pre_final = mark->state;
}
#endif

static void wait_until(uint32_t epoch, uint32_t ticks)
{
    while (TICKS_READ() - epoch < ticks) {}
}

#if !defined(ACCU64_RDP_RETAINED) && !defined(ACCU64_RDP_POST_SP)
static void record_events(struct trial *r, const struct snapshot *s)
{
    if (!r->fetched.hi) {
        if (s->current == report.end)
            r->fetched.hi = s->count.hi;
        else
            r->fetched.lo = s->count.lo;
    }

    if (!r->irq.hi) {
        if (s->mi & MI_DP)
            r->irq.hi = s->count.hi;
        else
            r->irq.lo = s->count.lo;
    }
}

#endif

#if defined(ACCU64_RDP_VISITS) || defined(ACCU64_RDP_RETAINED) || defined(ACCU64_RDP_POST_SP)
static struct cursor_read read_cursor(uint32_t epoch)
{
    struct cursor_read read;
    read.count.lo = TICKS_READ() - epoch;
    read.current = dp[CURRENT];
    read.count.hi = TICKS_READ() - epoch;
    return read;
}
#endif

#ifdef ACCU64_RDP_VISITS
static void record_landmarks(struct trial *r, struct observer *o, struct cursor_read read,
                             uint32_t offered)
{
    if (read.current < report.base || read.current > offered)
        return;
    if (o->next < LANDMARKS && read.current >= report.base + offsets[o->next]) {
        struct landmark mark = {.below = o->previous, .first = read};
        mark.before = sample(r->epoch);
        mark.readout.lo = TICKS_READ() - r->epoch;

        if (r->readout == COLOR_DEPTH) {
            const volatile uint32_t *const color = UncachedAddr(arena.color);
            const volatile uint32_t *const depth = UncachedAddr(arena.depth);
            for (unsigned i = 0; i < sizeof footprints / sizeof *footprints; ++i) {
                const struct footprint *const f = &footprints[i];
                const unsigned at = GUARD_COUNT + (f->y * WIDTH + f->x + 8) / 2;
                mark.colors[i] = color[at];
                mark.depths[i] = depth[at];
            }
        }
        mark.readout.hi = TICKS_READ() - r->epoch;
        mark.after = sample(r->epoch);
        do {
            r->marks[o->next++] = mark;
        } while (o->next < LANDMARKS && read.current >= report.base + offsets[o->next]);
    }
    o->previous = read;
}

static void observe_final(struct trial *r, struct observer *o)
{
    const unsigned target = FIRST + (OFFERS - 1) * STEP;
    unsigned cut = 0;
    r->fetched.lo = r->irq.lo = r->offers[OFFERS - 1].count.lo;
    do {
        if (cut < CUTS && TICKS_READ() - r->epoch >= target + delays[cut]) {
            const struct snapshot s = sample(r->epoch);
            r->cuts[cut++] = s;
            record_events(r, &s);
            record_landmarks(r, o, (struct cursor_read){s.count, s.current}, report.end);
        } else {
            const struct cursor_read read = read_cursor(r->epoch);
            if (!r->fetched.hi) {
                if (read.current == report.end)
                    r->fetched.hi = read.count.hi;
                else
                    r->fetched.lo = read.count.lo;
            }
            if (!r->irq.hi) {
                const uint32_t before = TICKS_READ() - r->epoch;
                if (*mi & MI_DP)
                    r->irq.hi = TICKS_READ() - r->epoch;
                else
                    r->irq.lo = before;
            }
            record_landmarks(r, o, read, report.end);
        }
    } while ((cut < CUTS || !r->fetched.hi || !r->irq.hi) && TICKS_READ() - r->epoch < LIMIT);
}
#endif

#if !defined(ACCU64_RDP_VISITS)
__attribute__((always_inline)) inline
#endif
static void complete_final(struct trial *r)
{
    r->terminal = sample(r->epoch);
    if (r->irq.hi)
        ack_dp();
    r->ack = *mi;
#ifdef ACCU64_RDP_RETAINED
    if (r->readout == MI_AND_CURRENT && !r->first_terminal.count.hi)
        r->failed |= BAD_DP;

    if (!r->irq.hi || r->terminal.current != report.end ||
#else
    if (!r->fetched.hi || !r->irq.hi || r->terminal.current != report.end ||
#endif
        r->terminal.end != report.end || (r->terminal.status & (DPC_BUSY | FREEZE)) ||
        !(r->terminal.mi & MI_DP) || (r->ack & MI_DP))
        r->failed |= BAD_DP;
}

#ifdef ACCU64_RDP_POST_SP
static volatile uint32_t *const sp_status_write = (void *)0xa4040010u;
static volatile uint32_t *const sp_pc = (void *)0xa4080000u;
static volatile uint32_t *const sp_dmem = (void *)0xa4000000u;
static volatile uint32_t *const sp_imem = (void *)0xa4001000u;
extern const uint32_t post_sp_rsp[], post_sp_rsp_end[];

static void stage_rsp(void)
{
    for (unsigned i = 0; i < (uintptr_t)(post_sp_rsp_end - post_sp_rsp); ++i)
        sp_imem[i] = post_sp_rsp[i];
    sp_dmem[0] = report.end;
#ifdef ACCU64_RDP_PRE_YIELD
    sp_dmem[1] = ends[BURST_GROUPS];
    sp_dmem[2] = ends[2 * BURST_GROUPS];
#endif
    *sp_pc = 0;
    sync_bus();
}

static void record_irq(struct bracket *event, uint32_t raw, uint32_t bit, struct bracket now)
{
    if (!event->hi) {
        if (raw & bit)
            event->hi = now.hi;
        else
            event->lo = now.lo;
    }
}

#ifdef ACCU64_RDP_PRE_YIELD
extern const uint32_t pre_yield_resume[];

static struct yield_cursor read_backlog(uint32_t epoch)
{
    const uint32_t before = TICKS_READ() - epoch;
    const uint32_t start = dp[START];
    struct yield_cursor s = {sample(epoch), start};
    s.range.count.lo = before;
    return s;
}

static bool accepted_end(struct trial *r, unsigned stage, uint32_t end, uint32_t deadline)
{
    while (TICKS_READ() - r->epoch < deadline) {
        if (dp[END] == end) {
            const struct yield_cursor s = read_backlog(r->epoch);
            r->backlog[stage] = s;
            return s.start == report.base && s.range.end == end &&
                   s.range.current >= report.base && s.range.current <= end &&
                   !(s.range.mi & (MI_SP | MI_DP)) && !(s.range.status & FREEZE);
        }
    }
    return false;
}

static bool observe_pre_yield(struct trial *r)
{
    const uint32_t epoch = r->epoch;
    const uint32_t run = SP_WSTATUS_CLEAR_HALT | SP_WSTATUS_CLEAR_BROKE |
                         SP_WSTATUS_SET_INTR_BREAK | SP_WSTATUS_CLEAR_SSTEP |
                         SP_WSTATUS_CLEAR_SIG0 | SP_WSTATUS_CLEAR_SIG1 |
                         SP_WSTATUS_CLEAR_SIG2 | SP_WSTATUS_CLEAR_SIG3;
    wait_until(epoch, SP_RELEASE);
    r->first_release.lo = TICKS_READ() - epoch;
    *sp_status_write = run;
    sync_bus();
    r->first_release.hi = TICKS_READ() - epoch;

    if (!accepted_end(r, 0, ends[BURST_GROUPS], SECOND_BURST - 512))
        return false;

    wait_until(epoch, SECOND_BURST);
    r->second_request.lo = TICKS_READ() - epoch;
    *sp_status_write = SP_WSTATUS_SET_SIG3;
    sync_bus();
    r->second_request.hi = TICKS_READ() - epoch;
    if (!accepted_end(r, 1, ends[2 * BURST_GROUPS], YIELD_RESUME - 1024))
        return false;

    r->yield_request.lo = TICKS_READ() - epoch;
    *sp_status_write = SP_WSTATUS_SET_SIG0;
    sync_bus();
    r->yield_request.hi = TICKS_READ() - epoch;
    r->first_sp.lo = r->yield_request.lo;
    do {
        const uint32_t before = TICKS_READ() - epoch;
        const uint32_t raw = *mi;
        record_irq(&r->first_sp, raw, MI_SP, (struct bracket){before, TICKS_READ() - epoch});
    } while (!r->first_sp.hi && TICKS_READ() - epoch < YIELD_RESUME - 512);

    if (!r->first_sp.hi)
        return false;
    r->backlog[2] = read_backlog(epoch);
    r->yield_status = *sp;
    r->yield_pc = *sp_pc;
    *sp_status_write = SP_WSTATUS_CLEAR_INTR;
    sync_bus();
    r->yield_ack = *mi;
    const uint32_t resume_pc = (uintptr_t)pre_yield_resume - (uintptr_t)post_sp_rsp;

    if ((r->yield_status & 0x7cf) != 0x7c3 || r->yield_pc != resume_pc ||
        !(r->backlog[2].range.mi & MI_SP) || (r->yield_ack & (MI_SP | MI_DP)))
        return false;

    wait_until(epoch, YIELD_RESUME);
    r->sp_release.lo = TICKS_READ() - epoch;
    *sp_status_write = run;
    sync_bus();
    r->sp_release.hi = TICKS_READ() - epoch;
    return true;
}
#endif

static void observe_post_sp(struct trial *r)
{
    const uint32_t epoch = r->epoch;
#ifdef ACCU64_RDP_PRE_YIELD
    const uint32_t release = YIELD_RESUME;
#else
    const uint32_t release = SP_RELEASE;
#endif
    r->final_sp.lo = r->irq.lo = r->fetched.lo = r->sp_release.lo;
    /* Poll raw MI for both edges before reading the RSP or RDP registers. */
    do {
        const uint32_t before = TICKS_READ() - epoch;
        const uint32_t raw = *mi;
        const struct bracket now = {before, TICKS_READ() - epoch};
        record_irq(&r->final_sp, raw, MI_SP, now);
        record_irq(&r->irq, raw, MI_DP, now);
    } while (!r->final_sp.hi && TICKS_READ() - epoch < release + 65536);
    if (!r->final_sp.hi) {
        r->failed |= BAD_DEVICE;
        *sp_status_write = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_INTR;
        return;
    }
    r->at_sp = sample(epoch);
    r->sp_status = *sp;
    *sp_status_write = SP_WSTATUS_CLEAR_INTR;
    sync_bus();
    r->sp_ack = *mi;

    if (r->at_sp.current == report.end)
        r->fetched.hi = r->at_sp.count.hi;
    else
        r->fetched.lo = r->at_sp.count.lo;

    /* Keep the slow observer on fixed deadlines after the final offer. */
    unsigned cut = 0;
    for (uint32_t target = release + POLL_STEP; target < POST_SP_LIMIT; target += POLL_STEP) {
        wait_until(epoch, target);
        if (!r->irq.hi) {
            const uint32_t before = TICKS_READ() - epoch;
            const uint32_t raw = *mi;
            record_irq(&r->irq, raw, MI_DP, (struct bracket){before, TICKS_READ() - epoch});
        }
        if (!r->fetched.hi) {
            const struct cursor_read cursor = read_cursor(epoch);
            if (cursor.current == report.end)
                r->fetched.hi = cursor.count.hi;
            else
                r->fetched.lo = cursor.count.lo;
        }

        if (cut < CUTS && target == release + delays[cut]) {
            r->cuts[cut] = sample(epoch);
            ++cut;
        }
        if (cut == CUTS && r->irq.hi && r->fetched.hi)
            break;
    }
    complete_final(r);
}
#elif defined(ACCU64_RDP_RETAINED)
#ifdef ACCU64_RDP_AA_CURSOR
static void observe_aa_cursor(struct trial *r, const struct cursor_read *cursor, uint32_t raw,
                              unsigned counts[AA_WINDOWS])
{
    if (cursor->current == r->last_nonterminal.current)
        return;

    for (unsigned i = 0; i < AA_WINDOWS; ++i) {
        const uint32_t start = report.base + aa_offsets[i];
        if (cursor->current < start || cursor->current >= start + AA_WINDOW_BYTES || counts[i] == AA_SAMPLES)
            continue;
        struct aa_sample *const s = &r->aa_samples[i][counts[i]++];
        s->below = r->last_nonterminal;
        s->first = *cursor;
        s->mi_before = raw;
        s->status = dp[STATUS];
        s->beam = vi[4];
        s->confirm = dp[CURRENT];
        s->mi_after = *mi;
        s->checked_at = TICKS_READ() - r->epoch;
        break;
    }
}
#endif
static void after_final(struct trial *r)
{
    const unsigned last_offer = FIRST + (OFFERS - 1) * STEP;

    const bool read_current = r->readout == MI_AND_CURRENT;
#ifdef ACCU64_RDP_AA_CURSOR
    unsigned mark_counts[AA_WINDOWS] = {0};
#endif
    r->irq.lo = r->offers[OFFERS - 1].count.lo;
    if (read_current) {
        r->last_nonterminal = (struct cursor_read){r->pre_final.count, r->pre_final.current};
    }

    /* The two observers issue MI reads at the same Count targets. The
     * extra CURRENT load fits within a slot and stops at terminal CURRENT. */
    for (uint32_t target = last_offer + FIRST_POLL; target < LIMIT; target += POLL_STEP) {
        wait_until(r->epoch, target);
        const uint32_t before = TICKS_READ() - r->epoch;
        const uint32_t raw = *mi;
        const uint32_t after = TICKS_READ() - r->epoch;
        const uint32_t late = before - target;
        if (late > r->max_late)
            r->max_late = late;
        ++r->polls;

        if (raw & MI_DP) {
            r->irq.hi = after;
            r->raw_mi = raw;
        } else {
            r->irq.lo = before;
        }
        if (read_current && !r->first_terminal.count.hi) {
            const struct cursor_read cursor = read_cursor(r->epoch);
#ifdef ACCU64_RDP_AA_CURSOR
            observe_aa_cursor(r, &cursor, raw, mark_counts);
#endif
            if (!r->first.count.hi)
                r->first = cursor;
            if (cursor.current == report.end)
                r->first_terminal = cursor;
            else
                r->last_nonterminal = cursor;
        }

        if (r->irq.hi)
            break;
    }

    if (r->max_late >= POLL_STEP)
        r->failed |= BAD_SCHEDULE;
    complete_final(r);
}
#else
static void after_final(struct trial *r)
{
    const uint32_t target = FIRST + (OFFERS - 1) * STEP;
    r->fetched.lo = r->irq.lo = r->offers[OFFERS - 1].count.lo;

    for (unsigned i = 0; i < CUTS; ++i) {
        wait_until(r->epoch, target + delays[i]);
        r->cuts[i] = sample(r->epoch);
        record_events(r, &r->cuts[i]);
    }

    do {
        if (!r->fetched.hi) {
            const uint32_t before = TICKS_READ() - r->epoch;
            if (dp[CURRENT] == report.end)
                r->fetched.hi = TICKS_READ() - r->epoch;
            else
                r->fetched.lo = before;
        }
        if (!r->irq.hi) {
            const uint32_t before = TICKS_READ() - r->epoch;
            if (*mi & MI_DP)
                r->irq.hi = TICKS_READ() - r->epoch;
            else
                r->irq.lo = before;
        }
    } while ((!r->fetched.hi || !r->irq.hi) && TICKS_READ() - r->epoch < LIMIT);

    complete_final(r);
}
#endif

#ifdef ACCU64_RDP_POST_SP_DEPTH
#include "rdp_vi_depth_history.inc"
#endif

static void verify_frame(struct trial *r, uint32_t depth_clear
#ifdef ACCU64_RDP_POST_SP_DEPTH
                         , bool aliased
#endif
                         )
{
#if defined(ACCU64_RDP_UPLOAD_VISIBILITY) || defined(ACCU64_RDP_POST_SP_DEPTH)
    volatile const uint32_t *const c = surface(report.color) - GUARD_COUNT;
    volatile const uint32_t *const z = surface(report.depth) - GUARD_COUNT;
#ifdef ACCU64_RDP_UPLOAD_VISIBILITY
    if (r->visibility.address)
        r->visibility.final = *surface(r->visibility.address);
#endif
#else
    volatile const uint32_t *const c = UncachedAddr(arena.color);

    volatile const uint32_t *const z = UncachedAddr(arena.depth);
#endif
    for (unsigned i = 0; i < sizeof footprints / sizeof *footprints; ++i) {
        const struct footprint *f = &footprints[i];
        const unsigned at = GUARD_COUNT + (f->y * WIDTH + f->x + 8) / 2;
        r->pixels[i] = c[at];
        r->depths[i] = z[at];
        uint32_t initial_z = depth_clear;
#ifdef ACCU64_RDP_POST_SP_DEPTH
        if (aliased && depth_history_row(f->y))
            initial_z = CLEAR_DEPTH;
        else if (depth_mixed_seed(depth_clear))
            initial_z = depth_mixed_near(depth_clear, i, 0) ? 0 : CLEAR_DEPTH;
#endif
        const uint32_t expected = initial_z ? colors[i / 2] : CLEAR_COLOR;

        if (r->pixels[i] != expected || (initial_z ? r->depths[i] == initial_z : r->depths[i] != 0))
            r->failed |= BAD_SURFACE;
    }
    r->color_hash = hash_words(c + GUARD_COUNT, FRAME_WORDS);
    r->depth_hash = hash_words(z + GUARD_COUNT, FRAME_WORDS);
#ifdef ACCU64_RDP_POST_SP_DEPTH
    depth_clear = depth_scalar_seed(depth_clear);
#endif
    r->guard_errors = c[GUARD_COUNT] != CLEAR_COLOR || z[GUARD_COUNT] != depth_clear;

    for (unsigned i = 0; i < GUARD_COUNT; ++i)
        r->guard_errors += c[i] != GUARD || z[i] != GUARD ||
                           c[i + GUARD_COUNT + FRAME_WORDS] != GUARD ||
                           z[i + GUARD_COUNT + FRAME_WORDS] != GUARD;
    if (r->guard_errors)
        r->failed |= BAD_SURFACE;
}

#ifdef ACCU64_RDP_POST_SP_DEPTH
#define measure(row, phase, visible) measure_with_history(row, phase, visible, NULL)
static bool measure_with_history(struct trial *r, unsigned phase, bool visible,
                                 struct depth_history_trial *history)
#else
static bool measure(struct trial *r, unsigned phase, bool visible)
#endif
{
    r->halfline = lines[phase];
#ifdef ACCU64_RDP_RETAINED_AA
    const uint32_t control = r->control;
#else
    const uint32_t control = CONTROL;
#endif
    /* Settle the visible or blank display before priming the draw. The two paths
     * need the same initial graphics state with different scanout traffic. */
    if (!settle_video(r, visible)) {
        r->failed = BAD_BEAM;
        return false;
    }
#ifdef ACCU64_RDP_POST_SP_DEPTH
    const uint32_t depth_clear = r->depth_clear;
#else
    const uint32_t depth_clear = CLEAR_DEPTH;
#endif
#ifdef ACCU64_RDP_UPLOAD_CUTS
    select_uploads(r);
#endif
    if (!prime(depth_clear)) {
        r->failed = BAD_PRIME;
        return false;
    }
#ifdef ACCU64_RDP_POST_SP_DEPTH
    if (history && !depth_history_prepare(r, history)) {
        r->failed = BAD_PRIME;
        return false;
    }
#endif
    r->control = vi[0];
    r->horizontal = vi[9];
    device_state(r->before);

    if (!quiet(r->before) || r->control != control || r->horizontal != (visible ? VISIBLE_H : 0)) {
        r->failed = BAD_DEVICE;
        return false;
    }
#ifdef ACCU64_RDP_POST_SP
    if (*mi & MI_SP) {
        r->failed = BAD_DEVICE;
        return false;
    }
    stage_rsp();
#endif
#ifdef ACCU64_RDP_UPLOAD_CUTS
    r->tmem_start_count.lo = TICKS_READ();
    r->tmem_start = dp[TMEM];
    r->tmem_start_count.hi = TICKS_READ();
#endif
#ifdef ACCU64_RDP_POST_SP_DEPTH
    if (report.version >= DEPTH_FIRST_VERSION)
        depth_read_counter(&depth_scratch.counter.baseline);
#endif
    if (!align_launch(r, r->halfline)) {
        r->failed = BAD_BEAM;
        return false;
    }
#ifdef ACCU64_RDP_POST_SP_DEPTH
    if (r->stop_vi) {
        vi[0] = 0;
        sync_bus();
        r->control = vi[0];
    }
    r->vertical = vi[10];
#endif
    /* START selects the command list. The first END below makes its initial range
     * available. Bracket the writes separately so the delay before offering work
     * is accounted for. */
    r->start.lo = TICKS_READ() - r->epoch;
    dp[START] = report.base;
    sync_bus();
    r->start.hi = TICKS_READ() - r->epoch;

#ifdef ACCU64_RDP_VISITS
    struct observer observer = {.previous = {r->start, report.base}};
#endif
#ifdef ACCU64_RDP_POST_SP
    wait_until(r->epoch, FIRST);
    r->offers[0].count.lo = TICKS_READ() - r->epoch;
    dp[END] = ends[0];
    sync_bus();
    r->offers[0].count.hi = TICKS_READ() - r->epoch;
    r->offers[0].end = ends[0];

    /* Sample the DP cursor before releasing the RSP. Once the next range is
     * offered, later progress can obscure whether the earlier commands had
     * drained. */
    wait_until(r->epoch, SP_RELEASE - PRE_FINAL);
    r->pre_final = sample(r->epoch);
#ifdef ACCU64_RDP_PRE_YIELD
    if (!observe_pre_yield(r)) {
        r->failed |= BAD_RANGE;
        *sp_status_write = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_INTR;
        sync_bus();
        return false;
    }
#else
    wait_until(r->epoch, SP_RELEASE);
    r->sp_release.lo = TICKS_READ() - r->epoch;
    *sp_status_write = SP_WSTATUS_CLEAR_HALT | SP_WSTATUS_CLEAR_BROKE |
                       SP_WSTATUS_SET_INTR_BREAK | SP_WSTATUS_CLEAR_SIG2 | SP_WSTATUS_CLEAR_SSTEP;
    sync_bus();
    r->sp_release.hi = TICKS_READ() - r->epoch;
#endif
    observe_post_sp(r);

    if (!r->final_sp.hi)
        return false;
    if (r->pre_final.end != ends[0] || r->pre_final.current != ends[0] ||
        (r->pre_final.mi & (MI_SP | MI_DP)) || r->at_sp.end != report.end)
        r->failed |= BAD_RANGE;
    if ((r->sp_status & 0x24fu) != 0x243u || (r->sp_ack & MI_SP) || !(r->at_sp.mi & MI_SP))
        r->failed |= BAD_DEVICE;
#else
    const unsigned last = OFFERS - 1;
#ifdef ACCU64_RDP_UPLOAD_CUTS
    unsigned cut = 0;
#endif
    for (unsigned i = 0; i < OFFERS; ++i) {
        const uint32_t target = FIRST + STEP * i;
#ifdef ACCU64_RDP_UPLOAD_CUTS
        if (cut < UPLOAD_CUTS && i == upload_offers[cut]) {
            wait_until(r->epoch, target - PRE_FINAL);
            sample_upload(r, cut++);
        }
#else
        if (i == last) {
            wait_until(r->epoch, target - PRE_FINAL);
            r->pre_final = sample(r->epoch);
#ifdef ACCU64_RDP_VISITS
            if (r->readout != SPARSE) {
                const struct snapshot *s = &r->pre_final;
                record_landmarks(r, &observer, (struct cursor_read){s->count, s->current}, ends[i - 1]);
            }
#endif
        }
#endif
        struct offer *const o = &r->offers[i];
        wait_until(r->epoch, target);
        o->count.lo = TICKS_READ() - r->epoch;
        dp[END] = ends[i];
        sync_bus();
        o->count.hi = TICKS_READ() - r->epoch;
        o->end = ends[i];

        if (o->count.lo < target || o->count.hi > target + 192)
            r->failed |= BAD_SCHEDULE;
#ifdef ACCU64_RDP_VISITS
        if (r->readout != SPARSE && i != last)
            record_landmarks(r, &observer, read_cursor(r->epoch), o->end);
#endif
    }
#ifdef ACCU64_RDP_VISITS
    if (r->readout != SPARSE) {
        observe_final(r, &observer);
        complete_final(r);

        if (observer.next != LANDMARKS)
            r->failed |= BAD_RANGE;
    } else
#endif
        after_final(r);
    if (r->pre_final.end != ends[last - 1] || (r->pre_final.mi & MI_DP) ||
        (r->pre_final.status & FREEZE))
        r->failed |= BAD_RANGE;
#endif
#ifndef ACCU64_RDP_RETAINED
    for (unsigned i = 0; i < CUTS; ++i) {
        const struct snapshot *const s = &r->cuts[i];

        if (s->end != report.end || s->current < report.base || s->current > report.end ||
            (s->status & FREEZE) || (s->current & 7))
            r->failed |= BAD_RANGE;
    }
#endif
#ifdef ACCU64_RDP_UPLOAD_CUTS
    /* Check the TMEM counter and the source image alongside the output frame. A
     * timing difference is ambiguous if the upload or draw itself changed. */
    r->tmem_end = dp[TMEM];
    r->texture_hash = hash_words(UncachedAddr(arena.texture), sizeof arena.texture / sizeof(uint32_t));
#endif
#ifdef ACCU64_RDP_POST_SP_DEPTH
    if (report.version >= DEPTH_FIRST_VERSION && !(r->failed & BAD_DP))
        depth_read_counter(&depth_scratch.counter.terminal);
#endif
    device_state(r->after);
    if (!quiet(r->after))
        r->failed |= BAD_DEVICE;

    if (!(r->failed & BAD_DP))
        verify_frame(r, depth_clear
#ifdef ACCU64_RDP_POST_SP_DEPTH
                     , history && history->treatment == HISTORY_ALIAS
#endif
                     );
    return !(r->failed & BAD_DP);
}

#if (defined(ACCU64_RDP_RETAINED) && !defined(ACCU64_RDP_UPLOAD_CUTS)) || \
    (defined(ACCU64_RDP_POST_SP) && !defined(ACCU64_RDP_PRE_YIELD))

/* Each event happened somewhere between its two polls. The shortest possible
 * duration pairs a late start with an early finish. Reverse the endpoints for the
 * longest duration. */
static struct signed_window elapsed(struct bracket to, struct bracket from)
{
    return (struct signed_window){(int32_t)(to.lo - from.hi), (int32_t)(to.hi - from.lo)};
}

/* Carry the uncertainty from both measurements through the subtraction.
 * Subtracting corresponding endpoints could make a broad timing interval appear
 * precise. */
static struct signed_window contrast(struct signed_window a, struct signed_window b)
{
    return (struct signed_window){a.lo - b.hi, a.hi - b.lo};
}
#endif

#if defined(ACCU64_RDP_RETAINED) && !defined(ACCU64_RDP_UPLOAD_CUTS)
enum { CONTRAST_FETCH, CONTRAST_MI, CONTRAST_JOINT, CONTRAST_TAIL, CONTRASTS };

static struct bracket fetch_aperture(const struct trial *r)
{
    const uint32_t last_end = r->offers[OFFERS - 1].count.lo;
    const uint32_t below = r->last_nonterminal.count.lo;
    return (struct bracket){below > last_end ? below : last_end, r->first_terminal.count.hi};
}

static bool retained_contrasts(const struct trial trials[READOUTS][MODES], struct signed_window *out)
{
    struct signed_window dp_elapsed[READOUTS][MODES], fetched[MODES], tail[MODES];
    for (unsigned arm = 0; arm < MODES; ++arm) {
        const struct trial *const joint = &trials[MI_AND_CURRENT][arm], *const mi_only = &trials[MI_ONLY][arm];
        const struct bracket edge = fetch_aperture(joint);
        if (!joint->last_nonterminal.count.hi || !edge.hi || edge.lo > edge.hi)
            return false;
        fetched[arm] = elapsed(edge, joint->offers[OFFERS - 1].count);
        tail[arm] = elapsed(joint->irq, edge);
        dp_elapsed[MI_AND_CURRENT][arm] = elapsed(joint->irq, joint->offers[OFFERS - 1].count);
        dp_elapsed[MI_ONLY][arm] = elapsed(mi_only->irq, mi_only->offers[OFFERS - 1].count);
    }
    out[CONTRAST_FETCH] = contrast(fetched[1], fetched[0]);
    out[CONTRAST_MI] = contrast(dp_elapsed[MI_ONLY][1], dp_elapsed[MI_ONLY][0]);
    out[CONTRAST_JOINT] = contrast(dp_elapsed[MI_AND_CURRENT][1], dp_elapsed[MI_AND_CURRENT][0]);
    out[CONTRAST_TAIL] = contrast(tail[1], tail[0]);
    return true;
}

static bool in_bands(const struct signed_window actual[CONTRASTS], const struct signed_window bounds[CONTRASTS])
{
    for (unsigned i = 0; i < CONTRASTS; ++i)
        if ((!accu_timing_at_least(actual[i].lo, bounds[i].lo) || !accu_timing_at_most(actual[i].hi, bounds[i].hi) ||
             !accu_timing_at_most(actual[i].lo, actual[i].hi)))
            return false;
    return true;
}

#ifdef ACCU64_RDP_AA_CURSOR
static bool matched_cursor(const struct trial *r, unsigned window, struct signed_window *out)
{
    static const unsigned offsets[AA_WINDOWS] = {6016, 14976};
    const uint32_t cursor = report.base + offsets[window];
    const struct bracket end = r->offers[OFFERS - 1].count;
    for (unsigned i = AA_SAMPLES; i-- > 0;) {
        const struct aa_sample *const s = &r->aa_samples[window][i];
        if (s->first.current != cursor || s->confirm != cursor || ((s->mi_before | s->mi_after) & MI_DP))
            continue;

        const uint32_t lo = s->below.count.lo > end.lo ? s->below.count.lo : end.lo;
        if (!s->below.count.hi || s->first.count.hi < lo)
            return false;
        *out = elapsed((struct bracket){lo, s->first.count.hi}, end);
        return true;
    }
    return false;
}
#endif

__attribute__((cold, noinline)) static bool contrasts_match(void)
{
#ifdef ACCU64_RDP_RETAINED_AA
    static const struct signed_window bounds[3][CONTRASTS] = {
        {{95000, 99000}, {97500, 101000}, {97500, 101500}, {0, 4500}},
        {{28000, 31500}, {28500, 32500}, {28500, 32500}, {-1500, 3000}},
        {{65500, 70000}, {66500, 71500}, {66500, 72000}, {-1000, 4500}},
    };
#else
    static const struct signed_window bounds[CONTRASTS] = {
        {95000, 99500}, {97500, 101500}, {97500, 102000}, {750, 4000},
    };
#endif
    for (unsigned phase = 0; phase < PHASES; ++phase)
        for (unsigned visit = 0; visit < VISITS; ++visit) {
#ifdef ACCU64_RDP_RETAINED_AA
            const struct trial (*const trials)[READOUTS][MODES] = report.trials[phase][visit];
            struct signed_window aa[AA_MODES][CONTRASTS], diff[CONTRASTS];
            for (unsigned a = 0; a < AA_MODES; ++a)
                if (!retained_contrasts(trials[a], aa[a])) {
                    report.failed |= BAD_RANGE;
                    return false;
                } else if (!in_bands(aa[a], bounds[a]))
                    return false;
            for (unsigned i = 0; i < CONTRASTS; ++i)
                diff[i] = contrast(aa[0][i], aa[1][i]);
            if (!in_bands(diff, bounds[2]))
                return false;
#ifdef ACCU64_RDP_AA_CURSOR
            for (unsigned i = 0; i < AA_WINDOWS; ++i) {
                struct signed_window penalty[AA_MODES];
                for (unsigned a = 0; a < AA_MODES; ++a) {
                    const struct trial *const pair = trials[a][MI_AND_CURRENT];
                    struct signed_window blank, visible;
                    if (!matched_cursor(pair, i, &blank) || !matched_cursor(pair + 1, i, &visible)) {
                        report.failed |= BAD_RANGE;
                        return false;
                    }
                    penalty[a] = contrast(visible, blank);
                }
                if (!accu_timing_at_least(penalty[0].lo, 1) || !accu_timing_at_least(penalty[1].lo, 1) ||
                    !accu_timing_at_least(contrast(penalty[0], penalty[1]).lo, 1))
                    return false;
            }
#endif
#else
            struct signed_window actual[CONTRASTS];
            if (!retained_contrasts(report.trials[phase][visit], actual)) {
                report.failed |= BAD_RANGE;
                return false;
            } else if (!in_bands(actual, bounds))
                return false;
#endif
        }
    return true;
}
#elif defined(ACCU64_RDP_POST_SP) && !defined(ACCU64_RDP_PRE_YIELD)
__attribute__((cold, noinline)) static bool contrasts_match(void)
{
    for (unsigned phase = 0; phase < PHASES; ++phase)
        for (unsigned visit = 0; visit < VISITS; ++visit) {
#ifdef ACCU64_RDP_POST_SP_DEPTH
            for (unsigned mode = 0; mode < VIDEO_MODES; ++mode) {
                const struct trial *const far = &report.trials[phase][visit][mode][0], *const near = far + 1;
                if (!accu_timing_at_most(
                        contrast(elapsed(near->fetched, near->final_sp), elapsed(far->fetched, far->final_sp)).hi,
                        -1) ||
                    !accu_timing_at_most(
                        contrast(elapsed(near->irq, near->final_sp), elapsed(far->irq, far->final_sp)).hi, -1))
                    return false;
                for (unsigned i = 1; i < CUTS; ++i) {
                    const struct snapshot *const a = &near->cuts[i], *const b = &far->cuts[i];
                    if (!a->count.hi || !b->count.hi || a->current >= a->end || b->current >= b->end ||
                        ((a->mi | b->mi | a[-1].mi | b[-1].mi) & MI_DP))
                        report.failed |= BAD_RANGE;
                    if (!a->count.hi || !b->count.hi || a->current >= a->end || b->current >= b->end ||
                        ((a->mi | b->mi | a[-1].mi | b[-1].mi) & MI_DP) ||
                        !accu_timing_at_least(
                            (int32_t)(a->current - a[-1].current) - (int32_t)(b->current - b[-1].current), 1))
                        return false;
                }
            }
#else
            const struct trial *const blank = report.trials[phase][visit], *const visible = blank + 1;
            for (unsigned arm = 0; arm < MODES; ++arm) {
                const struct trial *const r = blank + arm;
                const struct snapshot *const last = &r->cuts[CUTS - 1];
                if (r->at_sp.end - r->at_sp.current < 48 * 1024 || last->end - last->current < 32 * 1024 ||
                    ((r->at_sp.mi | last->mi) & MI_DP))
                    report.failed |= BAD_RANGE;
                if (r->at_sp.end - r->at_sp.current < 48 * 1024 || last->end - last->current < 32 * 1024 ||
                    ((r->at_sp.mi | last->mi) & MI_DP) || !accu_timing_at_least(elapsed(r->irq, r->final_sp).lo, 1))
                    return false;
            }
            if (!accu_timing_at_least(
                    contrast(elapsed(visible->fetched, visible->final_sp), elapsed(blank->fetched, blank->final_sp)).lo,
                    1) ||
                !accu_timing_at_least(
                    contrast(elapsed(visible->irq, visible->final_sp), elapsed(blank->irq, blank->final_sp)).lo, 1))
                return false;
#endif
        }
    return true;
}
#endif

#ifdef ACCU64_RDP_POST_SP_DEPTH
static HISTORY_CODE void measure_depth_history(void)
{
    history_report.alias_address = report.depth + HISTORY_FIRST_ROW * WIDTH * sizeof(uint16_t);
    history_report.disjoint_address = HISTORY_DISJOINT_ADDRESS;
    history_report.first_row = HISTORY_FIRST_ROW;
    history_report.rows = HISTORY_ROWS;
    /* The uniform warmups supply the full-frame checks for those modes. */
    if (report.warm[HISTORY_FAR].color_hash != 0x3f4095f7u || report.warm[HISTORY_FAR].depth_hash != 0x96f24d65u) {
        report.failed |= BAD_SURFACE;
        return;
    }
    for (unsigned phase = 0; phase < PHASES && !report.failed; ++phase)
        for (unsigned visit = 0; visit < HISTORY_VISITS && !report.failed; ++visit)
            for (unsigned v = 0; v < VIDEO_MODES && !report.failed; ++v)
                for (unsigned a = 0; a < HISTORY_MODES && !report.failed; ++a) {
                    const bool reverse = (phase + visit) & 1;
                    const unsigned video = reverse ? VIDEO_MODES - 1 - v : v;
                    const unsigned arm = reverse ? HISTORY_MODES - 1 - a : a;
                    struct trial *const r = &report.trials[phase][visit * VIDEO_MODES + video][arm / MODES][arm % MODES];
                    struct depth_history_trial *const h = &history_report.trials[phase][visit][video][arm];
                    h->treatment = arm;
                    r->depth_clear = arm == HISTORY_FAR ? CLEAR_DEPTH : 0;
                    r->stop_vi = video;
                    ++report.attempted;
                    if (measure_with_history(r, phase, false, h)) {
                        ++report.complete;
                        const struct trial *const warm = &report.warm[arm == HISTORY_FAR ? HISTORY_FAR : HISTORY_NEAR];
                        const uint32_t color = arm == HISTORY_ALIAS ? history_report.mixed_color_hash : warm->color_hash;
                        const uint32_t depth = arm == HISTORY_ALIAS ? history_report.mixed_depth_hash : warm->depth_hash;
                        if (r->color_hash != color || r->depth_hash != depth)
                            r->failed |= BAD_SURFACE;
                    }
                    report.failed |= r->failed;
                    if (video) {
                        vi[10] = VISIBLE_V;
                        vi[0] = CONTROL;
                        sync_bus();
                    }
                }
}
#endif


#ifdef ACCU64_RDP_POST_SP_DEPTH
static bool depth_bracket(struct bracket time, uint32_t target, uint32_t slack)
{
    return time.lo >= target && time.lo <= time.hi && time.hi - target <= slack;
}

DEPTH_SCOPE_CODE static void depth_verify_textures(struct trial *r, struct depth_texture_witness *w,
                                                   enum depth_treatment treatment)
{
    const volatile uint32_t *const list = UncachedAddr(arena.list);
    const unsigned words = (report.end - report.base) / 4;
    w->hash = stream_hash(list, words);
    w->canonical_hash = 2166136261u;
    for (unsigned i = 0; i < words; ++i) {
        uint32_t word = list[i];

        if (i >= DEPTH_HEADER_WORDS && i < words - 2) {
            const unsigned group = (i - DEPTH_HEADER_WORDS) / DEPTH_GROUP_WORDS;
            const unsigned slot = (i - DEPTH_HEADER_WORDS) % DEPTH_GROUP_WORDS;
            if (slot == 3) {
                word -= ARENA_PHYSICAL - ORIGINAL_PHYSICAL;
            } else if (slot == 8 || slot == 9) {
                const uint32_t original = slot == 8 ? DEPTH_LOAD : DEPTH_LOAD_ARGS;
                if (slot == 8)
                    w->loads += word == DEPTH_LOAD;
                if (word != (omit_depth_load(group, treatment) ? 0 : original))
                    r->failed |= DEPTH_BAD_LIST;
                word = original;
            } else if (slot >= 10 && (slot - 10) % TRI_WORDS == 0) {
                const uint32_t tile = word & DEPTH_RENDER_TILE_MASK;
                w->tile1_draws += tile == DEPTH_RENDER_TILE;
                if (tile != (treatment == DEPTH_PRELOAD_ALL && group >= GROUPS / 2 ? DEPTH_RENDER_TILE : 0))
                    r->failed |= DEPTH_BAD_LIST;
                word &= ~DEPTH_RENDER_TILE_MASK;
            }
        }
        w->canonical_hash = (w->canonical_hash ^ word) * 16777619u;
    }

    const volatile uint32_t (*const texture)[TEX_WORDS] = UncachedAddr(arena.texture);
    for (unsigned bank = 0; bank < 2; ++bank)
        for (unsigned i = 0; i < TEX_WORDS; ++i)
            w->source_errors += texture[bank][i] != colors[bank];
    const unsigned expected_loads = treatment == DEPTH_PRELOAD_ALL ? 0 :
                                    treatment == DEPTH_PRELOAD_FIRST ? GROUPS / 2 : GROUPS;
    if (w->canonical_hash != 0x333ef487 || w->source_errors || w->loads != expected_loads ||
        w->tile1_draws != (treatment == DEPTH_PRELOAD_ALL ? GROUPS * DRAWS / 2 : 0))
        r->failed |= DEPTH_BAD_LIST;

    if (!depth_mixed_seed(r->depth_clear) &&
        (r->color_hash != (r->depth_clear ? 0x3f4095f7 : 0x3281ddc5) ||
         r->depth_hash != (r->depth_clear ? 0x96f24d65 : 0x38699dc5)))
        r->failed |= BAD_SURFACE;
    if (!depth_bracket(r->offers[0].count, FIRST, 192) ||
        !depth_bracket(r->sp_release, SP_RELEASE, 192) ||
        r->pre_final.count.hi > r->sp_release.lo || r->final_sp.hi < r->final_sp.lo)
        r->failed |= BAD_SCHEDULE;
    const struct snapshot *prior = &r->at_sp;

    for (unsigned i = 0; i < CUTS; ++i) {
        if (!depth_bracket(r->cuts[i].count, SP_RELEASE + delays[i], 384))
            r->failed |= BAD_SCHEDULE;
        if (prior->current > r->cuts[i].current)
            r->failed |= BAD_RANGE;
        prior = &r->cuts[i];
    }
}

DEPTH_SCOPE_CODE static bool depth_measure_textures(struct trial *r, unsigned phase,
                                                   struct depth_texture_witness *w, enum depth_treatment treatment,
                                                   struct depth_counter_record *counter)
{
    /* Keep the latched timestamps and repeated polling stores at one
       address, regardless of the visit's final RAW slot. */
    memset(&depth_scratch, 0, sizeof depth_scratch);
    depth_scratch.trial.depth_clear = r->depth_clear;
    depth_select_textures(treatment);
    const bool done = measure(&depth_scratch.trial, phase, false);
    *r = depth_scratch.trial;
    if (counter) {
        *counter = depth_scratch.counter;
        if (done && (counter->baseline.count.hi - counter->baseline.count.lo > 128 ||
            counter->terminal.count.hi - counter->terminal.count.lo > 128 ||
            (int32_t)(r->epoch - counter->baseline.count.hi) < 0 ||
            (int32_t)(counter->terminal.count.lo - r->epoch - r->terminal.count.hi) < 0))
            r->failed |= DEPTH_BAD_COUNTER_WINDOW;
    }

    if (done)
        depth_verify_textures(r, w, treatment);
    return done;
}

DEPTH_SCOPE_CODE static bool depth_match_phase(const struct trial arms[][MODES], unsigned groups, bool match_cuts)
{
    struct bracket common[4 + CUTS];
    const unsigned count = match_cuts ? sizeof common / sizeof *common : 3;
    for (unsigned i = 0; i < count; ++i)
        common[i] = (struct bracket){0, UINT32_MAX};
    for (unsigned texture = 0; texture < groups; ++texture)
        for (unsigned depth = 0; depth < MODES; ++depth) {
            const struct trial *const r = &arms[texture][depth];
            const struct bracket stamps[] = {
                r->offers[0].count, r->sp_release, r->final_sp, r->at_sp.count,
                r->cuts[0].count, r->cuts[1].count, r->cuts[2].count,
            };
            const uint32_t uncertainty = r->epoch - r->edge_lo;
            for (unsigned i = 0; i < count; ++i) {
                const uint32_t end = stamps[i].hi + uncertainty;
                if (stamps[i].lo > common[i].lo)
                    common[i].lo = stamps[i].lo;
                if (end < common[i].hi)
                    common[i].hi = end;
            }
        }

    for (unsigned i = 0; i < count; ++i)
        if (common[i].lo > common[i].hi)
            return false;
    return true;
}

DEPTH_SCOPE_CODE static void depth_first_contrasts(void)
{
    for (unsigned phase = 0; phase < PHASES; ++phase)
        for (unsigned visit = 0; visit < VISITS; ++visit) {
            const struct trial (*const trials)[MODES] = report.trials[phase][visit];
            if (!depth_match_phase(trials, VIDEO_MODES, false)) {
                report.failed |= DEPTH_BAD_PHASE;
                continue;
            }
            for (unsigned depth = 0; depth < MODES; ++depth) {
                const struct trial *const full = &trials[0][depth], *const resident = &trials[1][depth];
                if (!accu_timing_at_most(
                        contrast(elapsed(resident->fetched, resident->final_sp), elapsed(full->fetched, full->final_sp))
                            .hi,
                        -1) ||
                    !accu_timing_at_most(
                        contrast(elapsed(resident->irq, resident->final_sp), elapsed(full->irq, full->final_sp)).hi,
                        -1))
                    report.failed |= BAD_CONTRAST;
                const struct depth_counter_record *const a = &depth_counters.trials[phase][visit][0][depth];
                const struct depth_counter_record *const b = &depth_counters.trials[phase][visit][1][depth];
                const uint32_t full_ticks = (a->terminal.value - a->baseline.value) & 0xffffffu;
                const uint32_t resident_ticks = (b->terminal.value - b->baseline.value) & 0xffffffu;
                if (!accu_timing_at_most((int32_t)resident_ticks - (int32_t)full_ticks, -1))
                    report.failed |= DEPTH_BAD_COUNTER_CONTRAST;
            }
        }
}

#include "rdp_vi_depth_placement.inc"
#include "rdp_vi_depth_mixed.inc"

#endif

static void test(struct accu_result *result)
{
    accu_timing_relative();
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
#ifdef ACCU64_RDP_POST_SP_DEPTH
    const unsigned profile = accu_test_argument();

    const bool placement_scope = profile == ACCU_RDP_DEPTH_PLACEMENT_SCOPE;
    const bool reciprocal = profile == ACCU_RDP_DEPTH_MIXED_RECIPROCAL_SCOPE;
    const bool mixed_scope = reciprocal || profile == ACCU_RDP_DEPTH_MIXED_SCOPE;
    if ((placement_scope || mixed_scope) && !depth_placement_workspace()) {
        accu_skip(result, ACCU_SKIP_EXPANSION);
        return;
    }
#endif
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    accu_probe_clear_buffers(&arena, sizeof arena);
    size_t report_bytes = sizeof report;
#ifdef ACCU64_RDP_POST_SP_DEPTH
    const bool history = profile == ACCU_RDP_DEPTH_HISTORY_SCOPE;

    if (history) {
        accu_probe_clear_buffers(ACCU_SCRATCH(depth_history_fill), ACCU_depth_history_fill_BYTES);
        report_bytes += sizeof history_report;
    }
#endif
    memset(&report, 0, report_bytes);
#ifdef ACCU64_RDP_POST_SP_DEPTH
    const bool first_resident = profile == ACCU_RDP_DEPTH_FIRST_RESIDENT_SCOPE;
    const bool preload_scope = first_resident || profile == ACCU_RDP_DEPTH_PRELOAD_SCOPE;

    if (mixed_scope)
        depth_mixed_init(reciprocal);
    else if (placement_scope)
        depth_placement_init();
    else if (preload_scope) {
        memset(&depth_textures, 0, sizeof depth_textures);
        depth_textures.magic = first_resident ? DEPTH_FIRST_MAGIC : DEPTH_PRELOADED_MAGIC;
        depth_textures.second_tmem = first_resident ? 0 : DEPTH_TMEM_SECOND;
        if (first_resident)
            memset(&depth_counters, 0, sizeof depth_counters);
        depth_textures.stride = sizeof(struct depth_texture_witness);
        depth_textures.live = (uintptr_t)ACCU_SCRATCH(depth_texture_live);
    }
#endif
    report.magic = MAGIC;
#ifdef ACCU64_RDP_VISITS
    report.version = 2;

    memcpy(report.offsets, offsets, sizeof offsets);
#elif defined(ACCU64_RDP_POST_SP_DEPTH)
    report.version = history ? HISTORY_VERSION : reciprocal ? DEPTH_MIXED_RECIPROCAL_VERSION : mixed_scope ? DEPTH_MIXED_VERSION :
                     placement_scope ? DEPTH_PLACEMENT_VERSION :
                     first_resident ? DEPTH_FIRST_VERSION : preload_scope ? DEPTH_PRELOADED_VERSION : 6;
#elif defined(ACCU64_RDP_PRE_YIELD)
    report.version = 7;
#elif defined(ACCU64_RDP_POST_SP)
    report.version = 5;
#elif defined(ACCU64_RDP_RETAINED)
#ifdef ACCU64_RDP_UPLOAD_VISIBILITY
    report.version = 11;
#elif defined(ACCU64_RDP_UPLOAD_CUTS)
    report.version = 9;
#elif defined(ACCU64_RDP_AA_CURSOR)
    report.version = 8;
#elif defined(ACCU64_RDP_RETAINED_AA)
    report.version = 4;
#else
    report.version = 3;
#endif
    report.first_poll = FIRST_POLL;
    report.poll_step = POLL_STEP;
#ifdef ACCU64_RDP_UPLOAD_VISIBILITY
    report.visits = WATCH_VISITS;
#else
    report.visits = VISITS;
#endif
#else
    report.version = 1;
#endif
    report.tv = get_tv_type();
    report.base = bus(arena.list);
    report.texture = bus(arena.texture);
    report.color = bus(arena.color + GUARD_COUNT);
    report.depth = bus(arena.depth + GUARD_COUNT);
    report.scan = bus(arena.scan);
    report.group_count = GROUPS;
    report.step = STEP;
    report.first = FIRST;
#ifdef ACCU64_RDP_POST_SP
#ifdef ACCU64_RDP_PRE_YIELD
    report.offered = 4;
#else
    report.offered = OFFER_LOG + 1;
#endif
#else
    report.offered = OFFERS;
#endif
#ifndef ACCU64_RDP_RETAINED
    memcpy(report.delays, delays, sizeof delays);
#endif
    memcpy(report.launch_lines, lines, sizeof lines);

    if (report.tv != TV_NTSC
#ifdef ACCU64_RDP_UPLOAD_VISIBILITY
        || get_memory_size() != 0x800000
#endif
    ) {
        report.failed = BAD_REGION;
    } else {
        C0_WRITE_STATUS(C0_STATUS() & ~1u);
        uint32_t saved_vi[VI_REGS], state[DEVICE_WORDS];

        for (unsigned i = 0; i < VI_REGS; ++i)
            saved_vi[i] = vi[i];
        if (!drain_empty_ai()) {
            report.failed = BAD_DEVICE;
        } else {
            device_state(state);
            if (!quiet(state) || dp[STATUS] & (DPC_BUSY | FREEZE)) {
                report.failed = BAD_DEVICE;
            } else {
                prepare();
                dp[STATUS] = 0x15;
                ack_dp();
                if (!configure_video()) {
                    report.failed = BAD_BEAM;
                } else {
                    for (unsigned arm = 0; arm < MODES && !report.failed; ++arm) {
#ifdef ACCU64_RDP_RETAINED_AA
                        report.warm[arm].control = CONTROL;
#endif
#ifdef ACCU64_RDP_UPLOAD_CUTS
                        report.warm[arm].keep_uploads = arm;
                        report.warm[arm].readout = MI_AND_CURRENT;
#ifdef ACCU64_RDP_UPLOAD_VISIBILITY
                        report.warm[arm].observe_uploads = 1;
#endif
                        if (measure(&report.warm[arm], 0, false))
#elif defined(ACCU64_RDP_POST_SP_DEPTH)
                        report.warm[arm].depth_clear = arm ? 0 : CLEAR_DEPTH;
                        const bool done = mixed_scope ? depth_mixed_warm(arm) :
                            placement_scope ? depth_placement_warm(arm) : preload_scope ?
                            depth_measure_textures(&report.warm[arm], 0, &depth_textures.warm[arm], DEPTH_UPLOADS,
                                                   first_resident ? &depth_counters.warm[arm] : NULL) :
                            measure(&report.warm[arm], 0, false);
                        if (done)
#else
                        if (measure(&report.warm[arm], 0, arm))
#endif
                            ++report.warm_complete;
                        report.failed |= report.warm[arm].failed;
#ifdef ACCU64_RDP_POST_SP_DEPTH
                        if (history && !arm && !report.failed)
                            depth_history_reference();
#endif
                    }
#ifdef ACCU64_RDP_VISITS
                    for (unsigned phase = 0; phase < PHASES && !report.failed; ++phase)
                        for (unsigned visit = 0; visit < OBS_VISITS && !report.failed; ++visit)
                            for (unsigned k = 0; k < READOUTS && !report.failed; ++k)
                                for (unsigned i = 0; i < MODES && !report.failed; ++i) {
                                    const unsigned observer = visit ? READOUTS - 1 - k : k;
                                    const unsigned arm = i ^ ((visit + phase) & 1);
                                    struct trial *const r = &report.trials[phase][visit][observer][arm];
                                    r->readout = observer;
                                    ++report.attempted;
                                    if (measure(r, phase, arm))
                                        ++report.complete;
                                    report.failed |= r->failed;
                                }
#elif defined(ACCU64_RDP_POST_SP_DEPTH)
                    if (history) {
                        if (!report.failed)
                            measure_depth_history();
                    } else if (mixed_scope)
                        depth_mixed_runs();
                    else if (placement_scope)
                        depth_placement_runs();
                    else
                        for (unsigned phase = 0; phase < PHASES && !report.failed; ++phase)
                            for (unsigned visit = 0; visit < VISITS && !report.failed; ++visit)
                                for (unsigned mode = 0; mode < VIDEO_MODES && !report.failed; ++mode)
                                    for (unsigned i = 0; i < MODES && !report.failed; ++i) {
                                        const unsigned reversed = (phase + visit) & 1;
                                        const unsigned treatment = mode ^ reversed;
                                        const unsigned depth = i ^ reversed;
                                        struct trial *const r = &report.trials[phase][visit][treatment][depth];
                                        r->depth_clear = depth ? 0 : CLEAR_DEPTH;
                                        r->stop_vi = !preload_scope && treatment;
                                        ++report.attempted;
                                        const bool done = preload_scope ?
                                            depth_measure_textures(r, phase, &depth_textures.trials[phase][visit][treatment][depth],
                                                treatment ? (first_resident ? DEPTH_PRELOAD_FIRST : DEPTH_PRELOAD_ALL)
                                                          : DEPTH_UPLOADS,
                                                first_resident ? &depth_counters.trials[phase][visit][treatment][depth] : NULL) :
                                            measure(r, phase, false);
                                        if (done)
                                            ++report.complete;
                                        report.failed |= r->failed;
                                        if (r->stop_vi) {
                                            vi[10] = VISIBLE_V;
                                            vi[0] = CONTROL;
                                            sync_bus();
                                        }
                                    }
#elif defined(ACCU64_RDP_RETAINED_AA)
                    for (unsigned phase = 0; phase < PHASES && !report.failed; ++phase)
                        for (unsigned visit = 0; visit < VISITS && !report.failed; ++visit)
                            for (unsigned k = 0; k < READOUTS && !report.failed; ++k)
                                for (unsigned a = 0; a < AA_MODES && !report.failed; ++a)
                                    for (unsigned i = 0; i < MODES && !report.failed; ++i) {
                                        const unsigned readout = k ^ (visit & 1);
                                        const unsigned aa = a ^ ((visit + phase) & 1);
                                        const unsigned arm = i ^ ((visit + phase) & 1);
                                        struct trial *const r = &report.trials[phase][visit][aa][readout][arm];
                                        r->control = CONTROL + aa * AA_CONTROL_STEP;
                                        r->readout = readout;
                                        ++report.attempted;
                                        if (measure(r, phase, arm))
                                            ++report.complete;
                                        report.failed |= r->failed;
                                    }
#elif defined(ACCU64_RDP_UPLOAD_VISIBILITY)
                    if (!report.failed && !calibrate_tags())
                        report.failed = BAD_PRIME;
                    for (unsigned phase = 0; phase < PHASES && !report.failed; ++phase)
                        for (unsigned visit = 0; visit < WATCH_VISITS && !report.failed; ++visit)
                            for (unsigned p = 0; p < PLACEMENTS && !report.failed; ++p) {
                                const bool reverse = (phase + visit) & 1;
                                const unsigned placement = reverse ? PLACEMENTS - 1 - p : p;
                                select_placement(placement);
                                for (unsigned k = 0; k < WATCH_OBSERVERS && !report.failed; ++k) {
                                    const unsigned observer = reverse ? WATCH_OBSERVERS - 1 - k : k;
                                    for (unsigned i = 0; i < MODES && !report.failed; ++i) {
                                        const unsigned arm = i ^ reverse;
                                        struct trial *const r = &report.trials[phase][visit][placement][observer][arm];
                                        r->readout = MI_AND_CURRENT;
                                        r->keep_uploads = arm;
                                        r->observe_uploads = 1;
                                        if (observer)
                                            r->visibility.address = watch_address((observer - 1) / 2, !(observer & 1));
                                        r->visibility.sequence = ++report.attempted;
                                        if (measure(r, phase, false))
                                            ++report.complete;
                                        report.failed |= r->failed;
                                    }
                                }
                            }
                    select_placement(0);
#elif defined(ACCU64_RDP_RETAINED)
                    for (unsigned phase = 0; phase < PHASES && !report.failed; ++phase)
                        for (unsigned visit = 0; visit < VISITS && !report.failed; ++visit)
                            for (unsigned k = 0; k < READOUTS && !report.failed; ++k)
                                for (unsigned i = 0; i < MODES && !report.failed; ++i) {
                                    const unsigned readout = k ^ (visit & 1);
                                    const unsigned arm = i ^ ((visit + phase) & 1);
                                    struct trial *const r = &report.trials[phase][visit][readout][arm];
#ifdef ACCU64_RDP_UPLOAD_CUTS
                                    r->readout = MI_AND_CURRENT;
                                    r->keep_uploads = arm;
                                    r->observe_uploads = readout;
#else
                                    r->readout = readout;
#endif
                                    ++report.attempted;
#ifdef ACCU64_RDP_UPLOAD_CUTS
                                    if (measure(r, phase, false))
#else
                                    if (measure(r, phase, arm))
#endif
                                        ++report.complete;
                                    report.failed |= r->failed;
                                }
#else
                    for (unsigned phase = 0; phase < PHASES && !report.failed; ++phase)
                        for (unsigned visit = 0; visit < VISITS && !report.failed; ++visit)
                            for (unsigned i = 0; i < MODES && !report.failed; ++i) {
                                const unsigned arm = i ^ ((visit + phase) & 1);
                                struct trial *const r = &report.trials[phase][visit][arm];
                                ++report.attempted;
                                if (measure(r, phase, arm))
                                    ++report.complete;
                                report.failed |= r->failed;
                            }
#endif
                }
            }
        }

        if ((vi[0] & 3u) && vi[9])
            (void)wait_line(2);
        vi[0] = 0;
        for (unsigned i = 1; i < VI_REGS; ++i)
            if (i != 4)
                vi[i] = saved_vi[i];
        vi[0] = saved_vi[0];
        sync_bus();
    }
#if (defined(ACCU64_RDP_RETAINED) && !defined(ACCU64_RDP_UPLOAD_CUTS)) || \
    (defined(ACCU64_RDP_POST_SP) && !defined(ACCU64_RDP_PRE_YIELD))
#ifdef ACCU64_RDP_POST_SP_DEPTH
    if (mixed_scope) {
        depth_mixed_export(result);
        return;
    }

    if (placement_scope) {
        depth_placement_export(result);
        return;
    }
    if (!preload_scope && !history)
#endif
        if (!report.failed && !contrasts_match())
            report.failed |= BAD_CONTRAST;
#endif
    size_t bytes = report_bytes;
#ifdef ACCU64_RDP_POST_SP_DEPTH
    if (preload_scope)
        bytes += sizeof depth_textures;

    if (first_resident) {
        if (!report.failed)
            depth_first_contrasts();
        bytes += sizeof depth_counters;
    }
#endif
    data_cache_hit_writeback(&report, bytes);
    report.ready = 1;
    data_cache_hit_writeback(&report, 16);

    accu_probe_capture(PROBE_ID, &report, bytes);
    accu_exact_scored(result, report.failed,
                      BAD_CONTRAST
#ifdef ACCU64_RDP_POST_SP_DEPTH
                          | DEPTH_BAD_COUNTER_CONTRAST | DEPTH_BAD_PLACEMENT_CONTRAST | DEPTH_BAD_CADENCE_CONTRAST
#endif
    );
}
