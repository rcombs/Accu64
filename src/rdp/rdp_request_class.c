#include "fault.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdp_request_class.h"
#include "rdp_test.h"
#include "rdram_fixtures.h"
#include "scratch_code.h"
#include "test_policy.h"

#include <rdk.h>

enum {
    ID = 4026, MAGIC = 0x52524331, /* RRC1 */
    PAGE = 0x1d0000, PAGE_SIZE = 0x800, PRIME = 0x1d2f00, BODY = 0x1d2000,
    COLOR = 0x1d3020, DEPTH = 0x1d3820, PREFIX = 0x1d4000, SEED = 0x1d4800,
    WIDTH = 64, HEIGHT = 8, X = 4, RIGHT = 60, TOP = 1, BOTTOM = 7,
    PIXELS = WIDTH * HEIGHT, TEXELS = 64, DMEM_DEST = 0xd00,
    GUARD = 0x69784219, PRIME_TAG = 0x37fd549b, CPU_TAG = 0xab421cd3,
    SP_TAG = 0xb921af64, SP_SECOND = 0x392ed5c8, BLUE = 0x003f, RED = 0xf801,
    GREEN = 0x07c1, FAR_Z = 0xfffc, NEAR_Z = 0, DRAW_Z = 0x0200,
    PLAIN = 0x06c0, BLEND_BLUE = 0x035e, BLEND_RED = 0x7b40,
    RDP_ACTIVE = 0x770, PIPE_BUSY = 0x20, MI_SP = 1,
    RI = 0xa4700010, BANK = 0x10000, REFRESH = 0x20000,
    ROWS = 1176, COMPACT_ROWS = 52, LIMIT = 12000,
};
enum { NOOP, TEXTURE_MASK, TEXTURE, COLOR_WRITE, COLOR_READ, Z_DISABLED, Z_READ, Z_WRITE, CLASSES };
enum {
    QUIET, CPU_LOAD, SP_READ, CURRENT, STATUS, COUNTER, SP_LOCAL,
    TAG_EARLY, TAG_LIVE, TAG_LATE, CPU_TARGET, SP_TARGET, CPU_STARTED, SP_STARTED,
    CPU_BEFORE, SP_BEFORE, CPU_AFTER, SP_AFTER,
};
enum { BAD_SETUP = 1, BAD_CLOCK = 2, BAD_DP = 4, BAD_SP = 8, BAD_TAG = 16, BAD_GUARD = 32 };

struct plan {
    uint32_t end, address, data, age, origin, phase, prime, tap, tap_age, gate;
};
struct clock {
    uint32_t open[3], offer_lo, offer_hi, access_lo, access_hi, result, prime;
    uint32_t tap_lo, tap_hi, tap_value, gate_lo, gate_hi, gate_current, gate_status;
};
struct key { uint32_t client, role, place, swap, phase, parcel, age; };
struct row {
    struct key key;
    uint32_t framebuffer, depth, texture, cpu, donor, target, end;
    struct clock clock;
    uint32_t ri_before, ri_after, beam, dpc_before, sp_before, tmem_before, pipe_before;
    uint32_t current, status, mi_before_sync, tmem_after, pipe_after;
    uint32_t sp_status, sp_cursor, sample[2], sync_mi, ack, final_color, final_depth, texel, flags, mismatch;
    uint32_t control_lo, control_hi;
};
struct packet {
    uint32_t magic, version, profile, count, flags, stride, origin, h, v, control;
    uint32_t entry_pc, open_pc, offer_pc, access_pc, tap_pc, elapsed;
    struct row rows[ROWS];
};

#define REG(address) (*(volatile uint32_t *)(uintptr_t)(address))
#define KSEG1(phys) (0xa0000000u | (phys))
#define CODE ACCU_SCRATCH_ARRAY(grant_inc_code, uint32_t)
#define PACKET (*(struct packet *)ACCU_SCRATCH(probe_packet))
#define COUNT(array) (sizeof(array) / sizeof *(array))

_Static_assert(offsetof(struct plan, gate) == RRC_GATE && offsetof(struct clock, gate_status) == RRC_GATE_STATUS &&
               sizeof(struct row) == 220 && sizeof PACKET <= ACCU_probe_packet_BYTES &&
               2 * PIXELS + 32 * 2 < 0x700, "RRC1 report, CPU worker and private surface layout");

extern const uint32_t accu_rrc_image[], accu_rrc_image_end[], accu_rrc_open[];
extern const uint32_t accu_rrc_offer[], accu_rrc_access[], accu_rrc_tap[];
static volatile uint32_t *const dp = (void *)0xa4100000u, *const sp = (void *)0xa4040000u;
static volatile uint32_t *const vi = (void *)0xa4400000u, *const dmem = (void *)0xa4000000u;
static volatile uint32_t *const mi = (void *)0xa4300008u;

static inline void fence(void)
{
    __asm__ volatile("sync" ::: "memory");
}

static inline uint32_t xy(unsigned x, unsigned y)
{
    return (x * 4 << 12) | y * 4;
}

static bool texture_client(unsigned client)
{
    return client == TEXTURE || client == TEXTURE_MASK;
}

static bool raster(unsigned client)
{
    return client >= COLOR_WRITE;
}

static bool writes(unsigned client)
{
    return client == COLOR_WRITE || client == Z_WRITE;
}

static bool tagged_read(unsigned client)
{
    return client == TEXTURE || client == COLOR_READ || client == Z_READ;
}

static void command(volatile uint32_t **p, uint32_t hi, uint32_t lo)
{
    *(*p)++ = hi;
    *(*p)++ = lo;
}

static void combiner(volatile uint32_t **p, uint64_t combine)
{
    command(p, 0xfc000000 | ((combine >> 32) & 0xffffff), combine);
}

static bool drain_irq(uint32_t end, struct row *r)
{
    if (!accu_rdp_wait_dp())
        return false;
    if (r)
        r->sync_mi = *mi;
    REG(0xa4300000u) = 0x800;
    fence();
    if (r)
        r->ack = *mi;
    return !(*mi & MI_DP) && dp[2] == end && !(dp[3] & RDP_ACTIVE);
}

static bool submit(volatile uint32_t *end, uint32_t start)
{
    dp[0] = start;
    fence();
    const uint32_t phys = PhysicalAddr((const void *)end);
    dp[1] = phys;
    fence();
    return drain_irq(phys, NULL);
}

static void seed_words(uint32_t address, unsigned words, uint32_t value)
{
    volatile uint32_t *const mem = (void *)(uintptr_t)KSEG1(address);
    for (unsigned i = 0; i < words; ++i)
        mem[i] = value;
    for (unsigned i = 1; i <= 4; ++i)
        mem[-(int)i] = mem[words + i - 1] = GUARD;
}

static bool guarded(uint32_t addr, unsigned words)
{
    const volatile uint32_t *const mem = (void *)(uintptr_t)KSEG1(addr);
    for (unsigned i = 1; i <= 4; ++i)
        if (mem[-(int)i] != GUARD || mem[words + i - 1] != GUARD)
            return false;
    return true;
}

static void block(volatile uint32_t **p)
{
    command(p, 0xf3000000, (7u << 24) | ((TEXELS - 1) << 12));
}

static bool prime(const struct row *r)
{
    volatile uint32_t *p = (void *)KSEG1(PREFIX);
    command(&p, 0xe7000000, 0);
    command(&p, 0xef300000, 0);
    command(&p, 0xed000000, xy(WIDTH, HEIGHT));
    command(&p, 0xff100000 | (WIDTH - 1), r->framebuffer);
    command(&p, 0xf7000000, BLUE * 0x10001u);
    command(&p, 0xf6000000 | xy(WIDTH - 1, HEIGHT - 1), 0);
    command(&p, 0xe7000000, 0);
    command(&p, 0xfe000000, r->depth);
    command(&p, 0xee000000, 1024u << 16);
    combiner(&p, RDPQ_COMBINER_SHADE);
    const uint32_t depth = (r->key.client == Z_READ ? SOM_Z_COMPARE : 0) |
                           (r->key.client == Z_WRITE ? SOM_Z_WRITE : 0);
    const uint32_t color = r->key.client == COLOR_READ ?
        0x00504588 | SOM_READ_ENABLE : SOM_COVERAGE_DEST_ZAP;
    command(&p, 0xef882cff, SOM_ZSOURCE_PRIM | depth | color);
    if (texture_client(r->key.client)) {
        /* A distinct preloaded tile makes the first and later texture
           words useful even when the load arm races with a tag write. */
        command(&p, 0xfd100000 | (TEXELS - 1), SEED);
        command(&p, 0xf5100000, 7u << 24);
        command(&p, 0xe6000000, 0);
        block(&p);
        command(&p, 0xe7000000, 0);
        command(&p, 0xfd100000 | (TEXELS - 1), r->texture);
        command(&p, 0xe6000000, 0);
    }
    command(&p, 0xe9000000, 0);
    fence();
    return submit(p, PREFIX);
}

static void author_body(struct row *r)
{
    volatile uint32_t *p = (void *)KSEG1(BODY);
    if (r->key.client == TEXTURE) {
        block(&p);
    } else if (raster(r->key.client)) {
        /* One shaded rectangle encoded as a shade/Z triangle with
           independent vertical edges. All raster arms use these bytes. */
        const uint32_t triangle[28] = {
            [0] = 0x0d800000 | BOTTOM * 4, [1] = (BOTTOM * 4 << 16) | TOP * 4,
            [2] = X << 16, [4] = X << 16, [6] = RIGHT << 16,
            [8] = 0x000000df, [9] = 0x00000080,
        };
        for (unsigned i = 0; i < COUNT(triangle); ++i)
            *p++ = triangle[i];
    } else {
        command(&p, 0, 0);
    }
    r->end = PhysicalAddr((const void *)p);
    command(&p, 0xe9000000, 0); /* Appended after the timed END. */
    fence();
}

static bool copy_texture(const struct row *r)
{
    volatile uint32_t *p = (void *)KSEG1(PREFIX);
    command(&p, 0xe7000000, 0);
    command(&p, 0xff100000 | (WIDTH - 1), r->framebuffer);
    command(&p, 0xed000000, xy(WIDTH, HEIGHT));
    command(&p, 0xf5100000 | ((TEXELS / 4) << 9), 0);
    command(&p, 0xf2000000, xy(TEXELS - 1, 0));
    command(&p, 0xef200000, 0);
    command(&p, 0xe4000000 | xy(TEXELS - 1, 0), 0);
    command(&p, 0, 0x10000400);
    command(&p, 0xe9000000, 0);
    fence();
    return submit(p, PREFIX);
}

static uint32_t tag(const struct row *r)
{
    return (r->key.client == Z_READ ? NEAR_Z : RED) * 0x10001u;
}

static bool sp_role(unsigned role)
{
    return role == SP_READ || role == SP_LOCAL || role == SP_TARGET ||
           role == SP_STARTED || role == SP_BEFORE || role == SP_AFTER;
}

static void prepare_sp(uint32_t source)
{
    dmem[DMEM_DEST / 4 - 1] = GUARD;
    dmem[DMEM_DEST / 4] = dmem[DMEM_DEST / 4 + 1] = GUARD;
    dmem[DMEM_DEST / 4 + 2] = GUARD;
    sp[0] = DMEM_DEST;
    sp[1] = source;
    fence();
}

static bool complete_sp(struct row *r, uint32_t source)
{
    const uint32_t start = TICKS_READ();
    while (sp[6] && TICKS_READ() - start < LIMIT) {}
    r->sp_status = sp[4];
    r->sp_cursor = sp[1];
    r->sample[0] = dmem[DMEM_DEST / 4];
    r->sample[1] = dmem[DMEM_DEST / 4 + 1];
    return (r->sp_status & 0xd) == 1 && r->sp_cursor == source + 8 &&
           dmem[DMEM_DEST / 4 - 1] == GUARD && dmem[DMEM_DEST / 4 + 2] == GUARD;
}

static unsigned score_pixels(struct row *r)
{
    const unsigned client = r->key.client, role = r->key.role;
    const unsigned target_i = texture_client(client) ? (r->key.parcel ? 32 : 0) :
                              (r->key.parcel ? BOTTOM - 1 : TOP) * WIDTH + X;
    const volatile uint16_t *const colors = (void *)(uintptr_t)KSEG1(r->framebuffer);
    const volatile uint16_t *const depths = (void *)(uintptr_t)KSEG1(r->depth);
    r->final_color = REG(KSEG1(r->framebuffer + 2 * target_i));
    r->final_depth = REG(KSEG1(r->depth + 2 * target_i));
    r->texel = REG(KSEG1(r->texture + (r->key.parcel ? 64 : 0)));

    unsigned flags = 0;
    for (unsigned i = 0; i < PIXELS; ++i) {
        const unsigned x = i % WIDTH, y = i / WIDTH;
        const bool inside = raster(client) && x >= X && x < RIGHT && y >= TOP && y < BOTTOM;
        const bool special = tagged_read(client) && i - target_i < 2;
        const bool early = special && role == TAG_EARLY, live = special && role == TAG_LIVE;
        const bool written = texture_client(client) && y == 0;
        const unsigned base_color = inside ? client == COLOR_READ ? BLEND_BLUE : PLAIN :
                                    written && client == TEXTURE_MASK ? GREEN & ~1 : BLUE & ~1;
        const unsigned new_color = client == COLOR_READ ? BLEND_RED :
                                   client == Z_READ ? BLUE & ~1 : RED & ~1;
        const unsigned color = colors[i] & ~1;
        const unsigned depth = depths[i];
        const unsigned expected_color = (inside || written) && early ? new_color : base_color;
        const unsigned expected_z = client == Z_WRITE && inside ? DRAW_Z : FAR_Z;
        const unsigned tagged_z = client == Z_READ && special &&
            (role == TAG_EARLY || role == TAG_LIVE) ? NEAR_Z : expected_z;
        const bool live_color = (inside || written) && live &&
            (color == new_color || (client == COLOR_READ && color == (RED & ~1)));
        if ((color != expected_color && !live_color) || depth != tagged_z) {
            if (!(flags & BAD_TAG))
                r->mismatch = i;
            flags |= BAD_TAG;
        }
    }
    if (!guarded(r->framebuffer, PIXELS / 2) || !guarded(r->depth, PIXELS / 2) ||
        !guarded(r->texture, TEXELS / 2) || !guarded(r->cpu, 1) || !guarded(r->donor, 2))
        flags |= BAD_GUARD;
    const unsigned word = r->key.parcel ? 16 : 0;
    for (unsigned i = 0; i < TEXELS / 2; ++i) {
        const unsigned expected = client == TEXTURE && i == word &&
            (role == TAG_EARLY || role == TAG_LIVE) ? RED : BLUE;
        if (REG(KSEG1(r->texture + 4 * i)) != expected * 0x10001u)
            flags |= BAD_TAG;
    }
    return flags;
}

static unsigned expected_write(const struct row *r, uint32_t value, bool before, bool after)
{
    const bool color = r->key.client == COLOR_WRITE;
    const uint32_t mask = color ? 0xfffeu : 0xffffu;
    const unsigned previous = (color ? BLUE : FAR_Z) & mask, next = color ? PLAIN : DRAW_Z;
    for (unsigned shift = 0; shift <= 16; shift += 16) {
        const unsigned pixel = (value >> shift) & mask;
        if (!((!after && pixel == previous) || (!before && pixel == next)))
            return BAD_TAG;
    }
    return 0;
}

static void visit(struct packet *p, struct key key)
{
    if (p->count == ROWS)
        p->flags |= BAD_SETUP;
    if (p->flags & (BAD_SETUP | BAD_DP))
        return;
    struct row *const r = &p->rows[p->count++];
    memset(r, 0, sizeof *r);
    r->key = key;
    const unsigned role = key.role, client = key.client;
    const unsigned page = PAGE + PAGE_SIZE * key.swap;
    const unsigned other = PAGE + PAGE_SIZE * (key.swap ^ key.place);
    r->framebuffer = raster(client) && client < Z_DISABLED ? page + 32 : COLOR;
    r->depth = client >= Z_DISABLED ? page + 32 : DEPTH;
    r->texture = texture_client(client) ? page + 32 : SEED + 0x200;
    r->cpu = other + 0x700;
    r->donor = other + 0x740;
    const unsigned offset = 2 * ((key.parcel ? BOTTOM - 1 : TOP) * WIDTH + X);
    r->target = texture_client(client) ? r->texture + (key.parcel ? 64 : 0) :
                (client >= Z_DISABLED ? r->depth : r->framebuffer) + offset;

    seed_words(r->framebuffer, PIXELS / 2, BLUE * 0x10001u);
    seed_words(r->depth, PIXELS / 2, FAR_Z * 0x10001u);
    seed_words(r->texture, TEXELS / 2, BLUE * 0x10001u);
    seed_words(r->cpu, 1, CPU_TAG);
    seed_words(r->donor, 2, SP_TAG);
    REG(KSEG1(r->donor + 4)) = SP_SECOND;
    REG(KSEG1(PRIME)) = PRIME_TAG;
    fence();
    if (!prime(r)) {
        p->flags |= r->flags = BAD_SETUP;
        return;
    }
    author_body(r);

    const bool target_cpu = role == CPU_TARGET || (role == CPU_STARTED && writes(client));
    const bool target_sp = role == SP_TARGET || role == SP_BEFORE || role == SP_AFTER ||
                           (writes(client) && (role == SP_STARTED || role == SP_LOCAL));
    const uint32_t source = target_sp ? r->target : r->donor;
    if (sp_role(role))
        prepare_sp(source);
    const bool before = role == CPU_BEFORE || role == SP_BEFORE || role == TAG_EARLY;
    const bool after = role == CPU_AFTER || role == SP_AFTER;
    if (before)
        r->control_lo = TICKS_READ();
    if (role == SP_BEFORE) {
        sp[2] = 7;
        fence();
        if (!complete_sp(r, source))
            r->flags |= BAD_SP;
    }
    if (role == CPU_BEFORE)
        r->sample[0] = REG(KSEG1(r->target));
    if (role == TAG_EARLY) {
        REG(KSEG1(r->target)) = tag(r);
        fence();
    }
    if (before)
        r->control_hi = TICKS_READ();

    const bool load = role == CPU_LOAD || role == CPU_TARGET || role == CPU_STARTED;
    const bool offer_sp = role == SP_READ || role == SP_TARGET || role == SP_LOCAL || role == SP_STARTED;
    const bool store = offer_sp || role == TAG_LIVE;
    uint32_t *const access = CODE + (accu_rrc_access - accu_rrc_image);
    /* Fixed SW v1,0(s1), matching the aligned LW slot in the worker. */
    *(volatile uint32_t *)UncachedAddr(access) = store ? 0xae230000 : load ? *accu_rrc_access : 0;
    fence();
    inst_cache_hit_invalidate(access, sizeof *access);
    dp[0] = BODY;
    fence();
    r->ri_before = REG(RI);
    r->beam = vi[4];
    r->dpc_before = dp[3];
    r->sp_before = sp[4];
    r->tmem_before = dp[7];
    r->pipe_before = dp[6];

    const bool probe = role == CURRENT || role == STATUS || role == COUNTER;
    const struct plan plan = {
        .end = r->end, .address = offer_sp ? 0xa4040008 : KSEG1(target_cpu || role == TAG_LIVE ? r->target : r->cpu),
        .data = offer_sp ? 7 : tag(r), .age = key.age, .origin = p->origin,
        .phase = key.phase, .prime = KSEG1(PRIME), .gate = role == CPU_STARTED || role == SP_STARTED,
        .tap = role == SP_LOCAL ? 0xa4000000u + DMEM_DEST : probe ? 0xa4100000u +
            (role == CURRENT ? 8 : role == STATUS ? 12 : texture_client(client) ? 28 : 24) : 0,
        .tap_age = key.age + (role == SP_LOCAL ? 28 : 0),
    };
    typedef void (*worker)(const struct plan *, struct clock *, const void *);
    ((worker)(uintptr_t)CODE)(&plan, &r->clock, CODE);
    r->current = dp[2];
    r->status = dp[3];
    r->mi_before_sync = *mi;
    r->tmem_after = dp[7];
    r->pipe_after = dp[6];
    r->ri_after = REG(RI);
    if ((r->mi_before_sync & (MI_DP | MI_SP)) || r->current != r->end)
        r->flags |= BAD_DP;

    dp[1] = r->end + 8;
    fence();
    if (!drain_irq(r->end + 8, r) || (texture_client(client) && !copy_texture(r)))
        r->flags |= BAD_DP;
    if (after)
        r->control_lo = TICKS_READ();
    if (role == SP_AFTER) {
        sp[2] = 7;
        fence();
    }
    if (sp_role(role) && role != SP_BEFORE && !complete_sp(r, source))
        r->flags |= BAD_SP;
    if (role == CPU_AFTER)
        r->sample[0] = REG(KSEG1(r->target));
    if (after)
        r->control_hi = TICKS_READ();

    const struct clock *const c = &r->clock;
    const uint32_t half = c->open[1] - c->open[0] - 1;
    if (half > 1 || c->open[2] - c->open[0] != 4 ||
        2 * ((c->open[2] - p->origin) % 3) + half != key.phase ||
        (r->ri_before & ~BANK) != (r->ri_after & ~BANK) || !(r->ri_before & REFRESH) ||
        c->prime != (PRIME_TAG ^ RRC_CONSUME) || c->access_lo - c->offer_hi < key.age ||
        c->access_lo - c->offer_hi - key.age > (plan.gate ? 120u : 12u) ||
        (plan.tap && (c->tap_lo - c->offer_hi < plan.tap_age || c->tap_hi - c->tap_lo > LIMIT)))
        r->flags |= BAD_CLOCK;
    if (load && !target_cpu && c->result != (CPU_TAG ^ RRC_CONSUME))
        r->flags |= BAD_TAG;
    if (offer_sp && !target_sp && (r->sample[0] != SP_TAG || r->sample[1] != SP_SECOND))
        r->flags |= BAD_TAG;
    if (role == SP_LOCAL && c->tap_value != GUARD)
        r->flags |= target_sp ? expected_write(r, c->tap_value, false, false) :
                               c->tap_value != SP_TAG ? BAD_TAG : 0;
    if (target_cpu)
        r->flags |= expected_write(r, c->result ^ RRC_CONSUME, false, false);
    if (target_sp || role == CPU_BEFORE || role == CPU_AFTER) {
        r->flags |= expected_write(r, r->sample[0], before, after);
        if (target_sp)
            r->flags |= expected_write(r, r->sample[1], before, after);
    }
    r->flags |= score_pixels(r);
    if (role == TAG_LATE) {
        r->control_lo = TICKS_READ();
        REG(KSEG1(r->target)) = tag(r);
        fence();
        if (REG(KSEG1(r->target)) != tag(r))
            r->flags |= BAD_TAG;
        r->control_hi = TICKS_READ();
    }
    p->flags |= r->flags;
}

static unsigned order(unsigned first, unsigned count, bool reverse)
{
    return reverse ? count - first - 1 : first;
}

static void matrix(struct packet *p, struct key k, bool compact)
{
    static const uint16_t cuts[] = {0, 52, 112, 400};
    static const uint8_t roles[] = {QUIET, CPU_LOAD, SP_READ, CURRENT, STATUS, COUNTER, SP_LOCAL};
    const bool reverse = p->profile == ACCU_RECIPROCAL_REVERSE;
    for (unsigned c = 0; c < (compact ? 1u : COUNT(cuts)); ++c) {
        const unsigned cut = compact ? (raster(k.client) ? 2u : 0u) : order(c, COUNT(cuts), reverse);
        k.parcel = cut >= 2;
        k.age = cuts[cut];
        for (unsigned r = 0; r < (compact ? 3u : COUNT(roles)); ++r) {
            k.role = roles[order(r, COUNT(roles), reverse)];
            if ((k.role == COUNTER && k.client == NOOP) ||
                (k.role == SP_LOCAL && (k.client == TEXTURE_MASK || k.client == Z_DISABLED)))
                continue;
            visit(p, k);
        }
        if (raster(k.client) && (k.age == 52 || k.age == 112)) {
            k.role = CPU_STARTED;
            visit(p, k);
            k.role = SP_STARTED;
            visit(p, k);
        }
        if (writes(k.client)) {
            k.role = CPU_TARGET;
            visit(p, k);
            k.role = SP_TARGET;
            visit(p, k);
        }
        if (tagged_read(k.client) && !compact) {
            k.role = TAG_LIVE;
            visit(p, k);
        }
    }
    if (!compact) {
        k.age = 850;
        k.parcel = 1;
        if (writes(k.client)) {
            k.role = reverse ? SP_TARGET : CPU_TARGET;
            visit(p, k);
            k.role = reverse ? CPU_TARGET : SP_TARGET;
            visit(p, k);
        }
        if (k.client == COLOR_READ || k.client == Z_READ) {
            k.role = TAG_LIVE;
            visit(p, k);
        }
    }
    k.age = 52;
    for (unsigned i = 0; i < (compact ? 1u : 2u); ++i) {
        k.parcel = order(i, 2, reverse);
        if (writes(k.client)) {
            const uint8_t controls[] = {CPU_BEFORE, SP_BEFORE, CPU_AFTER, SP_AFTER};
            for (unsigned j = 0; j < COUNT(controls); ++j) {
                k.role = controls[order(j, COUNT(controls), reverse)];
                visit(p, k);
            }
        }
        if (tagged_read(k.client)) {
            k.role = reverse ? TAG_LATE : TAG_EARLY;
            visit(p, k);
            k.role = reverse ? TAG_EARLY : TAG_LATE;
            visit(p, k);
        }
    }
}

static void request_classes(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    const uint32_t saved = C0_STATUS(), start = TICKS_READ();
    C0_WRITE_STATUS(saved & ~1u);
    struct packet *const p = &PACKET;
    memset(p, 0, offsetof(struct packet, rows));
    p->magic = MAGIC;
    p->version = 1;
    p->profile = accu_test_argument();
    p->stride = sizeof *p->rows;
    p->entry_pc = (uintptr_t)CODE;
    p->open_pc = (uintptr_t)(CODE + (accu_rrc_open - accu_rrc_image));
    p->offer_pc = (uintptr_t)(CODE + (accu_rrc_offer - accu_rrc_image));
    p->access_pc = (uintptr_t)(CODE + (accu_rrc_access - accu_rrc_image));
    p->tap_pc = (uintptr_t)(CODE + (accu_rrc_tap - accu_rrc_image));
    const size_t bytes = (accu_rrc_image_end - accu_rrc_image) * 4;
    if (!accu_guard_rcp_origin(&p->origin) || !accu_probe_quiet_ntsc_video() ||
        bytes > ACCU_grant_inc_code_BYTES || (*mi & (MI_DP | MI_SP)) || (dp[3] & RDP_ACTIVE) ||
        (sp[4] & 0xd) != 1 || REG(0xa450000cu) & 0xc0000000u ||
        (REG(0xa4600010u) | REG(0xa4800018u)) & 3) {
        p->flags = BAD_SETUP;
    } else {
        p->h = vi[9];
        p->v = vi[10];
        p->control = vi[0];
        seed_words(SEED, TEXELS / 2, GREEN * 0x10001u);
        accu_install_code(CODE, accu_rrc_image, bytes);
        const bool compact = !p->profile || p->profile == ACCU_RECIPROCAL_COMPACT;
        const bool reverse = p->profile == ACCU_RECIPROCAL_REVERSE;
        for (unsigned c = 0; c < CLASSES; ++c)
            for (unsigned g = 0; g < (compact ? 1u : 2u); ++g)
                for (unsigned s = 0; s < (compact ? 1u : 2u); ++s) {
                    const unsigned place = order(g, 2, reverse), swap = order(s, 2, reverse);
                    const struct key key = {
                        .client = order(c, CLASSES, reverse), .place = place,
                        .swap = swap, .phase = (place + swap) % 3 * 2,
                    };
                    matrix(p, key, compact);
                }
    }
    if (!p->flags && p->count != (!p->profile || p->profile == ACCU_RECIPROCAL_COMPACT ? COMPACT_ROWS : ROWS))
        p->flags |= BAD_SETUP;
    p->elapsed = TICKS_READ() - start;
    C0_WRITE_STATUS(saved);
    accu_exact(result, p->flags, 0);
    if (p->profile || p->flags) {
        const size_t size = offsetof(struct packet, rows) + p->count * sizeof *p->rows;
        data_cache_hit_writeback(p, size);
        accu_probe_capture(ID, p, size);
    }
}

ACCU_TEST_TABLE(accu_rdp_request_class_tests) = {
    {ID, "rdp.rdram-request-classes", request_classes, .expansion = true,
     .flags = ACCU_TEST_RCP_PHASE_ENTRY | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_reciprocal_scope},
    {0},
};
