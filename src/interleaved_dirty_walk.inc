#include "interleaved_dirty_walk_layout.h"
#include "test_overlay.h"

enum {
    IPD_ID = 2445, IPD_MAGIC = 0x49504431, /* IPD1 */
    IPD_DELAYS = 4, IPD_GAPS = 2, IPD_HALVES = 2, IPD_CUTS = 2, IPD_MODES = 4,
    IPD_CELLS = IPD_DELAYS * IPD_GAPS * IPD_HALVES * IPD_CUTS * IPD_MODES,
    IPD_VISITS = PASSES * IPD_CELLS,
};
enum { IPD_WARM, IPD_WALK, IPD_DIRTY, IPD_BOTH };

struct ipd_work {
    uint32_t b, cold, iterations, phase, origin, edge[2], beam[2], seed[2], pre[4], post[4];
    uint32_t walk_pre[2][IPD_LINES], walk_post[2][IPD_LINES], stamp[6], values[7];
    uint32_t errors, ordered, backing[2], saved_tag[2], primer;
};

struct ipd_row {
    uint32_t pass, cut, gap, delay, phase, mode, flags, clocks, ri[2], beam_after, final[6];
    struct ipd_work live;
};

struct ipd_packet {
    uint32_t magic, version, stride, count, done, flags, elapsed, code, body, close;
    uint32_t a, b, resident_b, walk[2], spill, hit, prime, origin, h_after;
    uint32_t video[VIDEO_WORDS];
    struct ipd_row rows[IPD_VISITS];
};

#define IPD_REPORT (*(struct ipd_packet *)ACCU_SCRATCH(probe_packet))
#define IPD_WORK (*(struct ipd_work *)IPD_LIVE)
#define IPD_PC(label) (IPD_CODE + 4 * ((label) - ipd_image))

extern const uint32_t ipd_image[], ipd_body[], ipd_close[], ipd_end[], ipd_overlay_limit[];

_Static_assert(offsetof(struct ipd_work, walk_pre) == IPD_WALK_PRE &&
    offsetof(struct ipd_work, walk_post) == IPD_WALK_POST && offsetof(struct ipd_work, stamp) == IPD_STAMPS &&
    offsetof(struct ipd_work, values) == IPD_VALUES && offsetof(struct ipd_work, primer) == IPD_PRIMER &&
    sizeof(struct ipd_work) == IPD_BYTES && sizeof(struct ipd_row) == 352 &&
    offsetof(struct ipd_packet, rows) == 136 && sizeof(IPD_REPORT) + 64 <= ACCU_probe_packet_BYTES,
    "IPD1 fixed report layout");
_Static_assert(IPD_WALK1 >= ACCU_OVERLAY_BASE && IPD_WALK1 + IPD_LINES * 16 <= IPD_PRIME &&
    IPD_PRIME + 16 <= IPD_WALK0 && IPD_WALK0 + IPD_LINES * 16 <= ACCU_OVERLAY_BASE + ACCU_OVERLAY_BYTES &&
    (IPD_WALK0 & 0x1fff) == 0x1000 && (IPD_WALK1 & 0x1fff) == 0x1100 &&
    (IPD_A & 0x1fff) == (IPD_B & 0x1fff) && (IPD_A & 0x1fff) == 0x0af0 &&
    (IPD_B_HIT & 0x1fff) == 0x0aa0 && (IPD_SPILL & 0x1fff) == 0x0b60 && (IPD_HIT & 0x1fff) == 0x0b20 &&
    (IPD_LIVE & 0x1fff) == 0x1c00 && (IPD_LIVE & 0x1fff) + IPD_BYTES < 0x2000,
    "IPD1 pointer, spill and dirty pair cache indices are independent");

enum ipd_gpr {
    R_ZERO, R_V0 = 2, R_V1, R_A0, R_A1, R_A2, R_A3, R_T0, R_T1, R_T2, R_T7 = 15,
    R_S1 = 17, R_S2, R_S3, R_S4, R_S5, R_T9 = 25, R_GP = 28, R_FP = 30,
};

static uint32_t ipd_mem(unsigned op, unsigned base, unsigned reg, unsigned offset)
{
    return op << 26 | base << 21 | reg << 16 | offset;
}

static uint32_t ipd_alu(unsigned op, unsigned a, unsigned b, unsigned dst)
{
    return a << 21 | b << 16 | dst << 11 | op;
}

enum { IPD_PATCH_SLOTS = IPD_PERIOD - 3 };

static unsigned ipd_build_body(uint32_t body[IPD_PATCH_SLOTS], unsigned gap, unsigned delay)
{
    /* VR4300 §§4.6.5–7 and 4.9 distinguish result use, cache-port
       occupancy and refill/write buffering. Keep every witness in
       registers during the fixed-length two-block schedule. */
    enum { LW = 0x23, SW = 0x2b, XOR = 0x26, OR = 0x25, ADDU = 0x21, XORI = 0x0e, ADDIU = 9 };
    const unsigned lead = 5 + gap - 1;
    const unsigned a = lead + 24 + delay, b = a + 5;
    body[0] = ipd_mem(LW, R_S4, R_V0, 0);
    body[gap + 1] = ipd_mem(SW, R_S3, R_V0, 0);
    body[gap + 2] = ipd_mem(LW, R_S3, R_A0, 0);
    body[lead] = ipd_mem(LW, R_S5, R_V1, 4);
    body[lead + gap + 1] = ipd_mem(SW, R_S3, R_V1, 4);
    body[lead + gap + 2] = ipd_mem(LW, R_S3, R_A2, 8);

    const unsigned actual[] = {R_V0, R_A0, R_V1, R_A2};
    const unsigned expected[] = {R_S4, R_V0, R_S5, R_GP};
    for (unsigned i = 0; i < 4; ++i) {
        body[16 + 2 * i] = ipd_alu(XOR, actual[i], expected[i], R_T9);
        body[17 + 2 * i] = ipd_alu(OR, R_T0, R_T9, R_T0);
    }
    body[a - 1] = ipd_mem(SW, R_S3, R_T1, 12);
    body[a] = ipd_mem(SW, R_S1, R_T1, 0);
    body[a + 1] = ipd_mem(SW, R_S3, R_T1, 12);
    body[a + 2] = ipd_alu(ADDU, R_T1, R_T2, R_T9);
    body[a + 3] = ipd_mem(LW, R_FP, R_T7, 0);
    body[a + 4] = ipd_alu(OR, R_T9, R_ZERO, R_T9);
    body[b] = ipd_mem(LW, R_S2, R_A1, 0);
    body[b + 1] = ipd_mem(LW, R_FP, R_A3, 0);
    body[b + 2] = ipd_alu(XOR, R_A1, R_T2, R_T9);
    body[b + 3] = ipd_alu(OR, R_T0, R_T9, R_T0);
    body[b + 4] = ipd_alu(XOR, R_A3, R_GP, R_T9);
    body[b + 5] = ipd_alu(OR, R_T0, R_T9, R_T0);
    body[b + 6] = ipd_mem(XORI, R_T2, R_T2, 1);
    body[b + 7] = ipd_mem(SW, R_S2, R_T2, 0);
    body[b + 8] = ipd_alu(XOR, R_T7, R_GP, R_T9);
    body[b + 9] = ipd_alu(OR, R_T0, R_T9, R_T0);
    body[b + 10] = ipd_mem(XORI, R_T1, R_T1, 1);
    body[b + 11] = ipd_mem(ADDIU, R_S4, R_S4, 16);
    body[b + 12] = ipd_mem(ADDIU, R_S5, R_S5, 16);
    return a;
}

static void ipd_install(unsigned gap, unsigned delay)
{
    uint32_t body[IPD_PATCH_SLOTS] = {0};
    ipd_build_body(body, gap, delay);
    accu_install_code((void *)(uintptr_t)IPD_PC(ipd_body), body, sizeof body);
}

static const uint32_t ipd_walks[] = {IPD_WALK0, IPD_WALK1};

static uint32_t ipd_walk_word(unsigned page, unsigned line, unsigned word)
{
    const uint32_t addr = ipd_walks[page] + 16 * line;
    return page == word ? addr : seed(GUARD ^ addr, word);
}

static void ipd_seed_walks(void)
{
    for (unsigned page = 0; page < 2; ++page) {
        const uint32_t addr = ipd_walks[page];
        data_cache_hit_writeback_invalidate((void *)(uintptr_t)addr, 16 * IPD_LINES);
        for (unsigned i = 0; i < IPD_LINES; ++i)
            for (unsigned word = 0; word < 4; ++word)
                ram(addr)[4 * i + word] = ipd_walk_word(page, i, word);
    }
    data_cache_hit_writeback_invalidate((void *)IPD_PRIME, 16);
    *ram(IPD_PRIME) = IPD_PRIME_WORD;
    dma_barrier();
}

static bool ipd_walks_intact(void)
{
    for (unsigned page = 0; page < 2; ++page)
        for (unsigned i = 0; i < IPD_LINES; ++i)
            for (unsigned word = 0; word < 4; ++word)
                if (ram(ipd_walks[page])[4 * i + word] != ipd_walk_word(page, i, word))
                    return false;
    return *ram(IPD_PRIME) == IPD_PRIME_WORD;
}

static bool ipd_tags(const struct ipd_work *w, bool dirty, bool first_store)
{
    const uint32_t addr[] = {dirty ? w->b : IPD_A, w->b, IPD_SPILL, IPD_HIT};
    for (unsigned i = 0; i < 4; ++i)
        if (!tag(w->pre[i], addr[i]) ||
            !tag(w->post[i], first_store && dirty && i < 2 ? IPD_A : addr[i]))
            return false;
    for (unsigned page = 0; page < 2; ++page)
        for (unsigned i = 0; i < w->iterations; ++i) {
            const uint32_t line = ipd_walks[page] + 16 * i;
            if ((w->cold ? !!(w->walk_pre[page][i] & 0x80) : !tag(w->walk_pre[page][i], line)) ||
                !tag(w->walk_post[page][i], line))
                return false;
        }
    return true;
}

static bool ipd_backing(const struct ipd_work *w, uint32_t final[6], bool dirty,
                        bool first_store, bool partial)
{
    const unsigned last = w->iterations - 1;
    const uint32_t a_mark = XDS_A_MARK ^ (last & 1);
    const uint32_t b_mark = XDS_B_MARK ^ (partial ? 0 : (w->iterations & 1));
    const uint32_t pointer0 = IPD_WALK0 + 16 * last, pointer1 = IPD_WALK1 + 16 * last;
    const uint32_t expected[] = {a_mark, b_mark, pointer0, pointer1, XDS_HIT_WORD, a_mark};
    final[0] = *ram(IPD_A);
    final[1] = *ram(w->b);
    for (unsigned i = 0; i < 4; ++i)
        final[2 + i] = ram(IPD_SPILL)[i];
    const uint32_t values[] = {pointer0, pointer1, pointer0, XDS_HIT_WORD,
                               XDS_B_MARK ^ (last & 1), XDS_HIT_WORD, b_mark};
    if (w->errors || w->primer != IPD_PRIME_WORD || w->seed[0] != XDS_A_SEED || w->seed[1] != XDS_B_SEED ||
        w->backing[0] != (dirty && !first_store ? a_mark : XDS_A_SEED) ||
        w->backing[1] != (dirty ? values[4] : XDS_B_SEED) ||
        memcmp(final, expected, sizeof expected) ||
        memcmp(w->values, values, (partial ? (first_store ? 4 : 5) : 7) * sizeof *values) ||
        w->values[6] != b_mark)
        return false;
    for (int i = -4; i < 8; ++i) {
        if (ram(IPD_A)[i] != (i ? seed(XDS_A_SEED, i) : a_mark) ||
            ram(w->b)[i] != (i ? seed(XDS_B_SEED, i) : b_mark) ||
            ram(IPD_HIT)[i] != seed(XDS_HIT_WORD, i) ||
            ram(IPD_SPILL)[i] != (i < 0 || i >= 4 ? GUARD : expected[2 + i]))
            return false;
    }
    return true;
}

static uint32_t ipd_prepare_memory(bool dirty)
{
    const uint32_t b = dirty ? IPD_B : IPD_B_HIT;
    initialize_line(IPD_A, XDS_A_SEED);
    initialize_line(b, XDS_B_SEED);
    initialize_line(IPD_HIT, XDS_HIT_WORD);
    initialize_line(IPD_SPILL, GUARD);
    ram(IPD_SPILL)[2] = XDS_HIT_WORD;
    return b;
}

static void ipd_validate(struct ipd_row *r, unsigned gate)
{
    const bool dirty = r->mode & IPD_DIRTY;
    const struct ipd_work *const w = &r->live;
    if (!ipd_tags(w, dirty, false))
        r->flags |= BAD_TAG;
    if (!ipd_backing(w, r->final, dirty, false, false))
        r->flags |= BAD_DATA;
    const uint32_t half = w->stamp[1] - w->stamp[0] - 1;
    if (!accu_count_phase_cycles(w->stamp, &r->clocks) || 2 * ((w->stamp[2] - w->origin) % 3) + half != w->phase ||
        w->ordered - w->stamp[5] > 128)
        r->flags |= BAD_STAMP;
    const uint32_t age = w->stamp[2] - w->edge[1];
    if (w->beam[1] != w->beam[0] + 2 || w->edge[1] - w->edge[0] > 150 ||
        age < gate || age > gate + 180)
        r->flags |= BAD_BEAM;
    if (!(r->ri[0] & r->ri[1] & 0x20000) || ((r->ri[0] ^ r->ri[1]) & ~0x10000u))
        r->flags |= BAD_DEVICE;
}

static void ipd_measure(struct ipd_row *r, unsigned iterations, uint32_t origin)
{
    const uint32_t b = ipd_prepare_memory(r->mode & IPD_DIRTY);
    IPD_WORK = (struct ipd_work){.b = b, .cold = !!(r->mode & IPD_WALK),
        .iterations = iterations, .origin = origin, .phase = r->phase};
    dma_barrier();
    r->ri[0] = *ri;
    const unsigned bad = ((unsigned (*)(struct ipd_work *))IPD_CODE)(&IPD_WORK);
    r->ri[1] = *ri;
    r->beam_after = vi[4];
    r->live = IPD_WORK;
    if (bad)
        r->flags |= BAD_BEAM;
    else
        ipd_validate(r, IPD_EDGE_AGE);
}

static void ipd_sweep(void)
{
    for (unsigned pass = 0; pass < PASSES; ++pass)
        for (unsigned i = 0; i < IPD_CELLS; ++i) {
            unsigned cell = pass ? IPD_CELLS - 1 - i : i;
            const unsigned mode = cell % IPD_MODES;
            cell /= IPD_MODES;
            const unsigned phase = cell % IPD_HALVES;
            cell /= IPD_HALVES;
            const unsigned cut = cell % IPD_CUTS;
            cell /= IPD_CUTS;
            const unsigned delay = cell % IPD_DELAYS, gap = 1 + 2 * (cell / IPD_DELAYS);
            if (i % (IPD_MODES * IPD_HALVES * IPD_CUTS) == 0)
                ipd_install(gap, delay);
            struct ipd_row *const r = &IPD_REPORT.rows[IPD_REPORT.done++];
            *r = (struct ipd_row){.pass = pass, .cut = cut, .gap = gap, .delay = delay, .phase = phase, .mode = mode};
            ipd_measure(r, cut ? IPD_LINES : 1, IPD_REPORT.origin);
            IPD_REPORT.flags |= r->flags;
            if (r->flags & (BAD_BEAM | BAD_DEVICE))
                return;
        }
}

static const struct ipd_row *ipd_at(unsigned pass, unsigned cut, unsigned gap,
                                   unsigned delay, unsigned phase, unsigned mode)
{
    const unsigned cell = ((((gap * IPD_DELAYS + delay) * IPD_CUTS + cut) * IPD_HALVES + phase) * IPD_MODES) + mode;
    return &IPD_REPORT.rows[pass * IPD_CELLS + (pass ? IPD_CELLS - 1 - cell : cell)];
}

static bool ipd_score(void)
{
    /* Table 3-1 and §§4.6, 4.9 predict the resident issue path. The
       original-console walk and replacement bounds include the
       observed RDRAM response and post-refill scheduling variation. */
    static const struct band absolute[IPD_CUTS][IPD_GAPS][IPD_MODES] = {
        {{{66, 66}, {149, 154}, {145, 168}, {225, 263}},
         {{66, 66}, {145, 150}, {145, 168}, {221, 258}}},
        {{{521, 521}, {1199, 1204}, {1165, 1217}, {1838, 1910}},
         {{521, 521}, {1174, 1179}, {1165, 1217}, {1809, 1870}}},
    };
    static const struct band contrasts[IPD_CUTS][IPD_GAPS][3] = {
        {{{83, 88}, {79, 102}, {-12, 12}}, {{79, 84}, {79, 102}, {-12, 12}}},
        {{{678, 683}, {644, 696}, {-16, 24}}, {{653, 658}, {644, 696}, {-25, 14}}},
    };
    enum { SAMPLES = PASSES * IPD_HALVES };
    struct band shift_value[SAMPLES] = {0}, shift_open[SAMPLES] = {0};
    unsigned shift_count[SAMPLES] = {0};
    bool enough = true;
    for (unsigned cut = 0; cut < IPD_CUTS; ++cut)
        for (unsigned gap = 0; gap < IPD_GAPS; ++gap)
            for (unsigned delay = 0; delay < IPD_DELAYS; ++delay) {
                struct accu_result spans[IPD_MODES][SAMPLES], effects[3][SAMPLES];
                unsigned n = 0, passes = 0, phases = 0;
                for (unsigned visit = 0; visit < PASSES; ++visit)
                    for (unsigned phase = 0; phase < IPD_HALVES; ++phase) {
                        struct band window = {0, INT32_MAX};
                        bool aligned = true;
                        int32_t clocks[IPD_MODES];
                        for (unsigned mode = 0; mode < IPD_MODES; ++mode) {
                            const struct ipd_row *const r = ipd_at(visit, cut, gap, delay, phase, mode);
                            const struct ipd_work *const w = &r->live;
                            const struct band band = absolute[cut][gap][mode];
                            clocks[mode] = r->clocks;
                            accu_timing(&spans[mode][visit * IPD_HALVES + phase], r->clocks, band.lo, band.hi);
                            const int32_t lo = w->stamp[2] - w->edge[1], hi = w->stamp[2] - w->edge[0];
                            if (lo > window.lo)
                                window.lo = lo;
                            if (hi < window.hi)
                                window.hi = hi;
                            aligned &= window.lo <= window.hi;
                        }
                        if (!aligned)
                            continue;
                        const int32_t walk = clocks[IPD_WALK] - clocks[IPD_WARM];
                        const int32_t dirty = clocks[IPD_DIRTY] - clocks[IPD_WARM];
                        const int32_t values[] = {walk, dirty, clocks[IPD_BOTH] - clocks[IPD_WARM] - walk - dirty};
                        for (unsigned r = 0; r < 3; ++r) {
                            const struct band band = contrasts[cut][gap][r];
                            accu_timing(&effects[r][n], values[r], band.lo, band.hi);
                        }
                        if (cut && !gap) {
                            /* Recover the range across the four SW phases
                               at one boot, visit and opening Count phase. */
                            const unsigned index = visit * IPD_HALVES + phase;
                            const struct band one = {values[2], values[2]};
                            if (shift_count[index]++ == 0) {
                                shift_value[index] = one;
                                shift_open[index] = window;
                            } else {
                                struct band *const range = &shift_value[index], *const open = &shift_open[index];
                                if (one.lo < range->lo)
                                    range->lo = one.lo;
                                if (one.hi > range->hi)
                                    range->hi = one.hi;
                                if (window.lo > open->lo)
                                    open->lo = window.lo;
                                if (window.hi < open->hi)
                                    open->hi = window.hi;
                            }
                        }
                        ++n;
                        passes |= 1u << visit;
                        phases |= 1u << phase;
                    }
                for (unsigned mode = 0; mode < IPD_MODES; ++mode)
                    accu_timing_require(spans[mode], SAMPLES, 3);
                if (n < 3 || passes != (1u << PASSES) - 1 || phases != (1u << IPD_HALVES) - 1) {
                    enough = false;
                } else {
                    for (unsigned r = 0; r < 3; ++r)
                        accu_timing_require(effects[r], n, 3);
                }
            }
    struct accu_result swing[SAMPLES];
    unsigned valid = 0;
    for (unsigned i = 0; i < SAMPLES; ++i)
        if (shift_count[i] == IPD_DELAYS && shift_open[i].lo <= shift_open[i].hi)
            accu_timing(&swing[valid++], shift_value[i].hi - shift_value[i].lo, 8, 40);
    if (valid < 3)
        enough = false;
    else
        accu_timing_require(swing, valid, 3);
    return enough;
}

static void ipd_capture(struct accu_result *result)
{
    (void)result;
    IPD_REPORT.elapsed = TICKS_READ() - IPD_REPORT.elapsed;
    accu_probe_capture(IPD_ID, &IPD_REPORT, offsetof(struct ipd_packet, rows) + IPD_REPORT.done * sizeof(struct ipd_row));
}

static void interleaved_dirty_walk(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    const uint32_t start = TICKS_READ();
    C0_WRITE_STATUS((C0_STATUS() | 0x24000000u) & ~1u);
    if (!accu_probe_claim_ai_video(result))
        return;
    IPD_REPORT = (struct ipd_packet){
        .magic = IPD_MAGIC, .version = 1, .stride = sizeof(struct ipd_row), .count = IPD_VISITS, .elapsed = start,
        .code = IPD_CODE, .body = IPD_PC(ipd_body), .close = IPD_PC(ipd_close),
        .a = IPD_A, .b = IPD_B, .resident_b = IPD_B_HIT, .walk = {IPD_WALK0, IPD_WALK1},
        .spill = IPD_SPILL, .hit = IPD_HIT, .prime = IPD_PRIME, .origin = TICKS_READ(),
    };
    accu_after_cleanup(ipd_capture);
    if ((uintptr_t)ipd_overlay_limit + sizeof *ipd_overlay_limit > IPD_WALK1 ||
        ipd_end - ipd_image > IPD_MAX_CODE / 4 || accu_refresh_devices_busy() || !configure_video(IPD_REPORT.video)) {
        IPD_REPORT.flags |= BAD_SETUP;
    } else {
        ipd_seed_walks();
        accu_install_code((void *)IPD_CODE, ipd_image, 4 * (ipd_end - ipd_image));
        ipd_sweep();
        if (!ipd_walks_intact())
            IPD_REPORT.flags |= BAD_DATA;
    }
    IPD_REPORT.h_after = vi[9];
    if (IPD_REPORT.h_after || accu_refresh_devices_busy())
        IPD_REPORT.flags |= BAD_DEVICE;
    if (!IPD_REPORT.flags && IPD_REPORT.done == IPD_REPORT.count && !ipd_score())
        IPD_REPORT.flags |= BAD_BEAM;
    if (IPD_REPORT.flags)
        accu_exact(result, IPD_REPORT.flags, 0);
    else
        accu_exact(result, IPD_REPORT.done, IPD_REPORT.count);
}
