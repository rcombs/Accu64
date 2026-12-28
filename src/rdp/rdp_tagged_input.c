#include "fault.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdp_tagged_input.h"
#include "rdp_test.h"
#include "rdram_fixtures.h"
#include "scratch_code.h"
#include "test_policy.h"

#include <rdk.h>
#include <stddef.h>
#include <string.h>

enum {
    ID = 4042, MAGIC = 0x52544931, /* RTI1 */
    PAGE = 0x1d0000, PAGE_BYTES = 0x800, BODY = 0x1d2000, PRIME = 0x1d2f00,
    COLOR = 0x1d3020, DEPTH = 0x1d3820, PREFIX = 0x1d4000, SEED = 0x1d4800,
    WIDTH = 64, HEIGHT = 8, X = 6, RIGHT = 60, TOP = 1, BOTTOM = 7,
    PIXELS = WIDTH * HEIGHT, TEXELS = 64, LOCAL = 0xd00,
    BLUE = 0x003f, RED = 0xf801, GREEN = 0x07c1, BUDDY = 0xf83f,
    FAR = 0xfffc, NEAR = 0, Z_BUDDY = 0x001c,
    SHADE = 0x06c0, BLEND_BLUE = 0x035e, BLEND_RED = 0x7b40,
    GUARD = 0x69784219, PRIME_TAG = 0x37fd549b, PARKED = 0x2bca35dc,
    RI = 0xa4700010, BANK = 0x10000, REFRESH = 0x20000,
    MI_SP = 1, SP_STATE = 0xd, PIPE_BUSY = 0x20, RDP_ACTIVE = 0x770,
    BEFORE = -180, AFTER = 1140, LIMIT = 12000, ROWS = 1444, COMPACT_ROWS = 64, CASES = 118,
};
enum { MASKED_TEXTURE, TEXTURE, BLEND, Z_COMPARE, CLASSES };
enum { OFF, TAGGED, DISJOINT };
enum { NONE, CURRENT, STATUS, DONOR, OUTPUT, TAP_SP_STATUS, SP_CURSOR, INPUT };
enum { BAD_SETUP = 1, BAD_CLOCK = 2, BAD_DP = 4, BAD_SP = 8, BAD_DATA = 16, BAD_GUARD = 32 };

struct key {
    int16_t write_age, tap_age;
    uint8_t mode, actor, parcel, page, phase, tap;
};
struct plan { uint32_t events[3], end, origin, phase, prime, tap; };
struct clock {
    uint32_t open[3], dp_lo, dp_hi, sp_lo, sp_hi, tap_lo, tap_hi, tap_value, prime, ri_lo, ri_hi, ri;
};
struct row {
    struct key k;
    uint32_t color, depth, texture, destination, input, output, end;
    struct clock c;
    uint32_t beam, ri_after, current, status, mi_before, sync_lo, sync_hi, irq_hi, sync_mi, ack;
    uint32_t sp_status, sp_cursor, final_color, final_depth, final_input, final_donor[2], flags, mismatch;
};
struct packet {
    uint32_t magic, version, profile, count, flags, stride, origin, elapsed;
    uint32_t code, open_pc, dp_pc, sp_pc, tap_pc, h, v, control;
    struct row rows[ROWS];
};

#define RAM(addr) ((volatile uint32_t *)(uintptr_t)(0xa0000000u | (addr)))
#define KSEG1(addr) (0xa0000000u | (addr))
#define REG(addr) (*(volatile uint32_t *)(uintptr_t)(addr))
#define CODE ACCU_SCRATCH_ARRAY(grant_inc_code, uint32_t)
#define PACKET (*(struct packet *)ACCU_SCRATCH(probe_packet))
#define COUNT(a) (sizeof(a) / sizeof(*(a)))

_Static_assert(sizeof(struct key) == 10 && offsetof(struct plan, tap) == RTI_PLAN_TAP &&
               offsetof(struct clock, ri) == RTI_RI && sizeof(struct clock) == RTI_CLOCK_SIZE &&
               sizeof(struct row) == 172 && sizeof PACKET <= ACCU_probe_packet_BYTES &&
               X % 4 == 2 && PIXELS * 2 + 32 + 16 < 0x740,
               "RTI1 fixed sampler, tagged qword and capture layout");

extern const uint32_t accu_rti_image[], accu_rti_end[], accu_rti_open[], accu_rti_dp[], accu_rti_sp[], accu_rti_tap[];
static volatile uint32_t *const dp = (void *)0xa4100000u, *const sp = (void *)0xa4040000u;
static volatile uint32_t *const dmem = (void *)0xa4000000u, *const mi = (void *)0xa4300008u;
static volatile const uint32_t *const vi = (void *)0xa4400000u;

static uint32_t duplicate(unsigned half)
{
    return half * 0x10001u;
}

static unsigned xy(unsigned x, unsigned y)
{
    return (x * 4 << 12) | y * 4;
}

static bool texture(unsigned mode)
{
    return mode <= TEXTURE;
}

static void command(volatile uint32_t **out, uint32_t hi, uint32_t lo)
{
    *(*out)++ = hi;
    *(*out)++ = lo;
}

static void seed(uint32_t address, unsigned words, uint32_t value)
{
    volatile uint32_t *const p = RAM(address);
    for (unsigned i = 0; i < words; ++i)
        p[i] = value;
    for (unsigned i = 1; i <= 4; ++i)
        p[-(int)i] = p[words + i - 1] = GUARD;
}

static bool guarded(uint32_t address, unsigned words)
{
    const volatile uint32_t *const p = RAM(address);
    for (unsigned i = 1; i <= 4; ++i)
        if (p[-(int)i] != GUARD || p[words + i - 1] != GUARD)
            return false;
    return true;
}

static bool fullsync(uint32_t end, struct row *r)
{
    if (r)
        r->sync_lo = TICKS_READ();
    dp[1] = end;
    dma_barrier();
    if (r)
        r->sync_hi = TICKS_READ();
    if (!accu_rdp_wait_dp())
        return false;
    if (r) {
        r->irq_hi = TICKS_READ();
        r->sync_mi = *mi;
    }
    REG(0xa4300000u) = 0x800;
    dma_barrier();
    if (r)
        r->ack = *mi;
    return !(*mi & MI_DP) && dp[2] == end && !(dp[3] & RDP_ACTIVE);
}

static bool submit(volatile uint32_t *end)
{
    dp[0] = PREFIX;
    dma_barrier();
    return fullsync(PhysicalAddr((const void *)end), NULL);
}

static void block(volatile uint32_t **p)
{
    command(p, 0xf3000000, (7u << 24) | ((TEXELS - 1) << 12));
}

static bool prepare_list(struct row *r)
{
    /* Retain RRC1's preloaded mask, memory-color blender and separate
       depth compare. Nintendo Programming Manual Chapters 3 and 13
       distinguish the command buffer, TMEM, blender and RDRAM interface. */
    volatile uint32_t *p = RAM(PREFIX);
    command(&p, 0xe7000000, 0);
    command(&p, 0xef300000, 0);
    command(&p, 0xed000000, xy(WIDTH, HEIGHT));
    command(&p, 0xff100000 | (WIDTH - 1), r->color);
    command(&p, 0xf7000000, duplicate(BLUE));
    command(&p, 0xf6000000 | xy(WIDTH - 1, HEIGHT - 1), 0);
    command(&p, 0xe7000000, 0);
    command(&p, 0xfe000000, r->depth);
    command(&p, 0xee000000, 1024u << 16);
    command(&p, 0xfc000000 | ((RDPQ_COMBINER_SHADE >> 32) & 0xffffff), (uint32_t)RDPQ_COMBINER_SHADE);
    const uint32_t color = r->k.mode == BLEND ? 0x00504588 | SOM_READ_ENABLE : SOM_COVERAGE_DEST_ZAP;
    const uint32_t depth = r->k.mode == Z_COMPARE ? SOM_Z_COMPARE : 0;
    command(&p, 0xef882cff, SOM_ZSOURCE_PRIM | depth | color);
    if (texture(r->k.mode)) {
        command(&p, 0xfd100000 | (TEXELS - 1), SEED);
        command(&p, 0xf5100000, 7u << 24);
        command(&p, 0xe6000000, 0);
        block(&p);
        command(&p, 0xe7000000, 0);
        command(&p, 0xfd100000 | (TEXELS - 1), r->texture);
        command(&p, 0xe6000000, 0);
    }
    command(&p, 0xe9000000, 0);
    dma_barrier();
    if (!submit(p))
        return false;

    p = RAM(BODY);
    if (r->k.mode == TEXTURE) {
        block(&p);
    } else if (r->k.mode == MASKED_TEXTURE) {
        command(&p, 0, 0);
    } else {
        /* X=6 places the sampled x=6,7 word beside the untouched
           x=4,5 word of the same DMA qword. */
        const uint32_t draw[28] = {
            [0] = 0x0d800000 | BOTTOM * 4, [1] = (BOTTOM * 4 << 16) | TOP * 4,
            [2] = X << 16, [4] = X << 16, [6] = RIGHT << 16,
            [8] = 0x000000df, [9] = 0x00000080,
        };
        for (unsigned i = 0; i < COUNT(draw); ++i)
            *p++ = draw[i];
    }
    r->end = PhysicalAddr((const void *)p);
    command(&p, 0xe9000000, 0);
    dma_barrier();
    return true;
}

static bool copy_texture(const struct row *r)
{
    volatile uint32_t *p = RAM(PREFIX);
    command(&p, 0xe7000000, 0);
    command(&p, 0xff100000 | (WIDTH - 1), r->color);
    command(&p, 0xed000000, xy(WIDTH, HEIGHT));
    command(&p, 0xf5100000 | ((TEXELS / 4) << 9), 0);
    command(&p, 0xf2000000, xy(TEXELS - 1, 0));
    command(&p, 0xef200000, 0);
    command(&p, 0xe4000000 | xy(TEXELS - 1, 0), 0);
    command(&p, 0, 0x10000400);
    command(&p, 0xe9000000, 0);
    dma_barrier();
    return submit(p);
}

static unsigned donor_tag(unsigned mode, unsigned word)
{
    if (mode == Z_COMPARE)
        return word ? NEAR : Z_BUDDY;
    return mode == BLEND && !word ? BUDDY : RED;
}

static unsigned target_pixel(struct key key)
{
    return texture(key.mode) ? (key.parcel ? 32 : 0) : (key.parcel ? BOTTOM - 1 : TOP) * WIDTH + X;
}

static unsigned old_output(unsigned mode)
{
    return mode == MASKED_TEXTURE ? GREEN : mode == BLEND ? BLEND_BLUE : mode == Z_COMPARE ? SHADE : BLUE;
}

static unsigned new_output(unsigned mode)
{
    return mode == MASKED_TEXTURE ? GREEN : mode == BLEND ? BLEND_RED : mode == Z_COMPARE ? BLUE : RED;
}

static int input_anchor(struct key k, bool fresh)
{
    if (texture(k.mode))
        return k.parcel ? (fresh ? 52 : 72) : (fresh ? 24 : 44);
    if (!k.parcel)
        return fresh ? 52 : 72;
    if (k.mode == BLEND)
        return fresh ? 500 : 550;
    return fresh ? 600 : 650;
}

static bool word_is(uint32_t word, unsigned value, unsigned mask)
{
    return (word & duplicate(mask)) == duplicate(value & mask);
}

static unsigned score_surfaces(struct row *r)
{
    const struct key k = r->k;
    const unsigned index = target_pixel(k);
    const bool tagged = k.actor == TAGGED;
    const volatile uint16_t *const colors = (void *)(uintptr_t)KSEG1(r->color);
    const volatile uint16_t *const depths = (void *)(uintptr_t)KSEG1(r->depth);
    unsigned flags = 0;
    for (unsigned i = 0; i < PIXELS; ++i) {
        const unsigned x = i % WIDTH, y = i / WIDTH;
        const bool inside = !texture(k.mode) && x >= X && x < RIGHT && y >= TOP && y < BOTTOM;
        const bool copied = texture(k.mode) && y == 0;
        const bool subject = tagged && i - index < (texture(k.mode) ? 4u : 2u);
        const bool buddy = tagged && i - (index - 2) < 2;
        const unsigned old = (inside || copied ? old_output(k.mode) : BLUE) & ~1u;
        const unsigned fresh = new_output(k.mode) & ~1u;
        const unsigned color = colors[i] & ~1u;
        const unsigned depth = k.mode == Z_COMPARE && tagged && (buddy || subject) ? donor_tag(k.mode, subject) : FAR;
        bool valid = color == old;
        if (subject) {
            if (k.write_age == BEFORE)
                valid = color == fresh;
            else if (k.write_age == AFTER)
                valid = color == (k.mode == BLEND ? RED & ~1u : old);
            else
                valid |= color == fresh || (k.mode == BLEND && color == (RED & ~1u));
        }
        if (k.mode == BLEND && buddy)
            valid = color == (BUDDY & ~1u);
        if (!valid || depths[i] != depth) {
            if (!(flags & BAD_DATA))
                r->mismatch = i;
            flags |= BAD_DATA;
        }
    }

    const unsigned input = (k.parcel ? 64 : 0) / 4;
    for (unsigned i = 0; i < TEXELS / 2; ++i) {
        const bool written = texture(k.mode) && tagged && i - input < 2;
        if (RAM(r->texture)[i] != duplicate(written ? RED : BLUE))
            flags |= BAD_DATA;
    }
    const unsigned other = PAGE + PAGE_BYTES * k.page + 0x740;
    for (unsigned i = 0; i < 2; ++i) {
        const uint32_t expected = k.actor == DISJOINT ? duplicate(donor_tag(k.mode, i)) : PARKED;
        if (RAM(other)[i] != expected)
            flags |= BAD_DATA;
    }
    if (!guarded(r->color, PIXELS / 2) || !guarded(r->depth, PIXELS / 2) ||
        !guarded(r->texture, TEXELS / 2) || !guarded(other, 2))
        flags |= BAD_GUARD;
    return flags;
}

static void stage(struct row *r)
{
    const struct key k = r->k;
    const unsigned page = PAGE + PAGE_BYTES * k.page;
    const unsigned pix = target_pixel(k);
    const unsigned other = page + 0x740;
    r->color = k.mode == BLEND ? page + 32 : COLOR;
    r->depth = k.mode == Z_COMPARE ? page + 32 : DEPTH;
    r->texture = texture(k.mode) ? page + 32 : SEED + 0x200;
    r->output = r->color + 2 * pix;
    r->input = (texture(k.mode) ? r->texture : k.mode == BLEND ? r->color : r->depth) + 2 * pix;
    r->destination = k.actor == TAGGED ? r->input & ~7u : other;
    seed(r->color, PIXELS / 2, duplicate(BLUE));
    seed(r->depth, PIXELS / 2, duplicate(FAR));
    seed(r->texture, TEXELS / 2, duplicate(BLUE));
    seed(other, 2, PARKED);
    REG(KSEG1(PRIME)) = PRIME_TAG;
    dmem[LOCAL / 4 - 1] = dmem[LOCAL / 4 + 2] = GUARD;
    dmem[LOCAL / 4] = duplicate(donor_tag(k.mode, 0));
    dmem[LOCAL / 4 + 1] = duplicate(donor_tag(k.mode, 1));
    sp[0] = LOCAL;
    sp[1] = r->destination;
    dma_barrier();
}

static struct plan schedule(const struct packet *p, const struct row *r)
{
    static const uintptr_t mmio[] = {0, 0xa4100008u, 0xa410000cu, 0, 0, 0xa4040010u, 0xa4040004u, 0};
    const struct key k = r->k;
    const unsigned tap = k.tap == DONOR ? KSEG1(r->destination) :
                         k.tap == OUTPUT ? KSEG1(r->output) : k.tap == INPUT ? KSEG1(r->input) : mmio[k.tap];
    struct plan plan = {
        .events = {4 * RTI_BODY_AT | RTI_DP, 4 * (RTI_BODY_AT + k.write_age) | RTI_SP,
                   4 * (RTI_BODY_AT + k.tap_age) | RTI_TAP},
        .end = r->end, .origin = p->origin, .phase = k.phase, .prime = KSEG1(PRIME), .tap = tap,
    };
    for (unsigned i = 1; i < COUNT(plan.events); ++i) {
        unsigned j = i;
        const unsigned next = plan.events[i];
        for (; j && plan.events[j - 1] > next; --j)
            plan.events[j] = plan.events[j - 1];
        plan.events[j] = next;
    }
    return plan;
}

static unsigned grade(const struct packet *p, const struct row *r)
{
    const struct clock *c = &r->c;
    const struct key k = r->k;
    const unsigned half = c->open[1] - c->open[0] - 1;
    unsigned flags = 0;
    if (half > 1 || c->open[2] - c->open[0] != 4 ||
        2 * ((c->open[2] - p->origin) % 3) + half != k.phase ||
        c->ri_hi - c->ri_lo > 110 || c->open[2] - c->ri_hi < 250 || c->open[2] - c->ri_hi > 360 ||
        (c->ri & (BANK | REFRESH)) != (BANK | REFRESH) || ((c->ri ^ r->ri_after) & ~BANK) ||
        r->beam || c->prime != PRIME_TAG || c->dp_lo - c->open[2] - RTI_BODY_AT > 30 ||
        c->sp_lo - c->open[2] - (RTI_BODY_AT + k.write_age) > 30 ||
        (k.tap && c->tap_lo - c->open[2] - (RTI_BODY_AT + k.tap_age) > 30))
        flags |= BAD_CLOCK;
    if ((r->sp_status & SP_STATE) != 1 || (k.actor && r->sp_cursor != r->destination + 8))
        flags |= BAD_SP;
    if ((r->mi_before & (MI_DP | MI_SP)) || r->current != r->end ||
        !(r->sync_mi & MI_DP) || (r->ack & (MI_DP | MI_SP)))
        flags |= BAD_DP;
    if (dmem[LOCAL / 4 - 1] != GUARD || dmem[LOCAL / 4 + 2] != GUARD ||
        dmem[LOCAL / 4] != duplicate(donor_tag(k.mode, 0)) ||
        dmem[LOCAL / 4 + 1] != duplicate(donor_tag(k.mode, 1)))
        flags |= BAD_GUARD;
    const unsigned old_donor = k.actor != TAGGED ? PARKED :
                               k.mode == Z_COMPARE ? duplicate(FAR) : duplicate(BLUE);
    if (k.tap == DONOR &&
        (c->tap_value != old_donor && c->tap_value != duplicate(donor_tag(k.mode, 0))))
        flags |= BAD_DATA;
    if (k.tap == DONOR && k.write_age == BEFORE &&
        (c->tap_hi - c->open[2] >= c->dp_lo - c->open[2] || c->tap_value != duplicate(donor_tag(k.mode, 0))))
        flags |= BAD_DATA;
    if (k.tap == OUTPUT && k.write_age == AFTER &&
        (!word_is(c->tap_value, old_output(k.mode), 0xfffe) || c->tap_hi - c->open[2] >= c->sp_lo - c->open[2]))
        flags |= BAD_DATA;
    if (k.actor == OFF && k.tap_age == 96 &&
        ((k.tap == CURRENT && c->tap_value != r->end) ||
         (k.tap == STATUS && !(c->tap_value & PIPE_BUSY))))
        flags |= BAD_DP;
    if (k.actor == TAGGED && k.tap == NONE) {
        if ((k.write_age == input_anchor(k, true) && !word_is(r->final_color, new_output(k.mode), 0xfffe)) ||
            (k.write_age == input_anchor(k, false) && !word_is(r->final_color, old_output(k.mode), 0xfffe)))
            flags |= BAD_DATA;
    }
    return flags;
}

static bool measure(struct packet *p, struct key k)
{
    if (p->count == ROWS) {
        p->flags |= BAD_SETUP;
        return false;
    }
    struct row *const r = &p->rows[p->count++];
    *r = (struct row){.k = k};
    stage(r);
    if (!prepare_list(r)) {
        p->flags |= r->flags = BAD_SETUP;
        return false;
    }
    uint32_t *const offer = CODE + (accu_rti_sp - accu_rti_image);
    *(volatile uint32_t *)UncachedAddr(offer) = k.actor ? *accu_rti_sp : 0;
    dma_barrier();
    inst_cache_hit_invalidate(offer, sizeof *offer);
    dp[0] = BODY;
    dma_barrier();
    r->beam = vi[4];
    const struct plan plan = schedule(p, r);
    typedef void (*worker)(const struct plan *, struct clock *, const void *);
    ((worker)(uintptr_t)CODE)(&plan, &r->c, CODE);
    r->current = dp[2];
    r->status = dp[3];
    r->mi_before = *mi;
    r->ri_after = REG(RI);
    const uint32_t start = TICKS_READ();
    while (sp[6] && TICKS_READ() - start < LIMIT) {}
    r->sp_status = sp[4];
    r->sp_cursor = sp[1];

    if (!fullsync(r->end + 8, r) || (texture(k.mode) && !copy_texture(r))) {
        p->flags |= r->flags = BAD_DP;
        return false;
    }
    r->final_color = *RAM(r->output);
    r->final_depth = *RAM(r->depth + 2 * target_pixel(k));
    r->final_input = *RAM(r->input);
    r->final_donor[0] = RAM(r->destination)[0];
    r->final_donor[1] = RAM(r->destination)[1];
    r->flags = grade(p, r) | score_surfaces(r);
    p->flags |= r->flags;
    return (r->sp_status & SP_STATE) == 1;
}

static unsigned cases(struct key *out, struct key k, bool compact)
{
    static const int16_t tex_ages[][10] = {
        {24, 28, 30, 32, 34, 36, 38, 40, 44, 52},
        {48, 52, 54, 56, 58, 60, 62, 64, 68, 72},
    };
    static const int16_t draw_first[] = {52, 56, 60, 64, 68, 72, 76, 84, 100, 112};
    static const int16_t blend_late[] = {476, 500, 512, 520, 528, 536, 544, 550, 560, 580};
    static const int16_t depth_late[] = {520, 560, 584, 600, 612, 624, 636, 648, 650, 684};
    static const int16_t output_first[] = {78, 86, 94, 102, 110, 118, 126, 142};
    /* The late color taps follow WR_LEN. A dependent uncached LW
       placed just before WR_LEN would otherwise postpone the offer. */
    static const int16_t output_blend[] = {558, 566, 574, 582, 590, 598, 606, 620};
    static const int16_t output_depth[] = {650, 658, 666, 674, 682, 690, 698, 710};
    static const int16_t current[] = {14, 18, 20, 22, 26, 34, 38, 42, 54, 96};
    static const int16_t donor[] = {12, 32, 56};
    unsigned n = 0;
    const bool tex = texture(k.mode);

    k.actor = TAGGED;
    k.write_age = BEFORE;
    k.tap = DONOR;
    k.tap_age = -80;
    out[n++] = k;
    k.write_age = AFTER;
    k.tap_age = 1206;
    out[n++] = k;
    if (!tex) {
        k.tap = OUTPUT;
        k.tap_age = 1000;
        out[n++] = k;
    }
    k.actor = OFF;
    k.write_age = 520;
    k.tap = CURRENT;
    for (unsigned i = compact ? COUNT(current) - 1 : 0; i < COUNT(current); ++i) {
        k.tap_age = current[i];
        out[n++] = k;
    }
    if (!tex) {
        k.tap = STATUS;
        k.tap_age = 96;
        out[n++] = k;
    }

    const int16_t *ages = tex ? tex_ages[k.parcel] : !k.parcel ? draw_first :
                          k.mode == BLEND ? blend_late : depth_late;
    const unsigned ages_count = k.mode == MASKED_TEXTURE ? 2 : COUNT(tex_ages[0]);
    for (unsigned i = 0; i < (compact ? 2u : ages_count); ++i) {
        k.write_age = compact ? input_anchor(k, !i) : ages[i];
        for (unsigned actor = TAGGED; actor <= DISJOINT; ++actor) {
            k.actor = actor;
            k.tap = NONE;
            k.tap_age = 1260;
            out[n++] = k;
            if (compact)
                continue;
            k.tap = DONOR;
            for (unsigned d = 0; d < COUNT(donor); ++d) {
                if (actor == DISJOINT && (d != 1 || (i != 3 && i != 6)))
                    continue;
                k.tap_age = k.write_age + donor[d];
                out[n++] = k;
            }
            if (actor == TAGGED) {
                /* Retain a separate acceptance witness before the
                   writer. The decoder checks the actual apertures. */
                k.tap = CURRENT;
                k.tap_age = tex ? 18 : 38;
                out[n++] = k;
                if (k.mode == MASKED_TEXTURE && !(i & 1)) {
                    k.tap = INPUT;
                    k.tap_age = k.write_age + 24;
                    out[n++] = k;
                }
                if (k.mode != MASKED_TEXTURE && i >= 2 && i <= 6) {
                    k.tap = INPUT;
                    k.tap_age = k.write_age + 8;
                    out[n++] = k;
                    k.tap_age = k.write_age + 18;
                    out[n++] = k;
                }
            }
        }
    }
    if (!compact && !tex) {
        k.tap = OUTPUT;
        k.write_age = !k.parcel ? 72 : k.mode == BLEND ? 546 : 638;
        const int16_t *output = !k.parcel ? output_first : k.mode == BLEND ? output_blend : output_depth;
        for (unsigned i = 0; i < COUNT(output_first); ++i) {
            k.tap_age = output[i];
            for (unsigned actor = OFF; actor <= DISJOINT; ++actor) {
                k.actor = actor;
                out[n++] = k;
            }
        }
    }
    if (!compact) {
        k.actor = TAGGED;
        for (unsigned i = 2; i <= 6; i += 4) {
            k.write_age = ages[i];
            for (unsigned tap = TAP_SP_STATUS; tap <= SP_CURSOR; ++tap) {
                k.tap = tap;
                for (unsigned d = 0; d < 2; ++d) {
                    k.tap_age = k.write_age + donor[d];
                    out[n++] = k;
                }
            }
        }
    }
    return n;
}

static void tagged_inputs(struct accu_result *result)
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
    p->version = 3;
    p->profile = accu_test_argument();
    const bool compact = !p->profile || p->profile == ACCU_RECIPROCAL_COMPACT;
    p->stride = sizeof *p->rows;
    p->code = (uintptr_t)CODE;
    p->open_pc = p->code + 4 * (accu_rti_open - accu_rti_image);
    p->dp_pc = p->code + 4 * (accu_rti_dp - accu_rti_image);
    p->sp_pc = p->code + 4 * (accu_rti_sp - accu_rti_image);
    p->tap_pc = p->code + 4 * (accu_rti_tap - accu_rti_image);
    const unsigned bytes = 4 * (accu_rti_end - accu_rti_image);
    if (!accu_guard_rcp_origin(&p->origin) || !accu_probe_quiet_ntsc_video() ||
        bytes > ACCU_grant_inc_code_BYTES || (*mi & (MI_DP | MI_SP)) || (dp[3] & RDP_ACTIVE) ||
        (sp[4] & SP_STATE) != 1 || (REG(0xa450000cu) & 0xc0000000u) ||
        ((REG(0xa4600010u) | REG(0xa4800018u)) & 3)) {
        p->flags = BAD_SETUP;
    } else {
        p->h = vi[9];
        p->v = vi[10];
        p->control = vi[0];
        seed(SEED, TEXELS / 2, duplicate(GREEN));
        accu_install_code(CODE, accu_rti_image, bytes);
        const bool reverse = p->profile == ACCU_RECIPROCAL_REVERSE;
        struct key plan[CASES];
        bool running = true;
        for (unsigned c = 0; c < CLASSES && running; ++c)
            for (unsigned j = 0; j < 2 && running; ++j)
                for (unsigned s = 0; s < (compact ? 1u : 2u) && running; ++s) {
                    const unsigned cell = reverse ? 1 - s : s;
                    const struct key key = {
                        .mode = reverse ? CLASSES - 1 - c : c, .parcel = j ^ reverse,
                        .page = compact ? j : cell, .phase = 2 * (compact ? j : cell ^ reverse),
                    };
                    const unsigned count = cases(plan, key, compact);
                    for (unsigned i = 0; i < count && running; ++i)
                        running = measure(p, plan[reverse ? count - 1 - i : i]);
                }
        if (!running)
            p->flags |= BAD_SETUP;
    }
    if (p->count != (compact ? COMPACT_ROWS : ROWS))
        p->flags |= BAD_SETUP;
    p->elapsed = TICKS_READ() - start;
    C0_WRITE_STATUS(saved);
    accu_exact(result, p->flags, 0);
    if (p->profile || p->flags)
        accu_probe_capture(ID, p, offsetof(struct packet, rows) + p->count * sizeof *p->rows);
}

ACCU_TEST_TABLE(accu_rdp_tagged_input_tests) = {
    {ID, "rdp.tagged-input-cut", tagged_inputs, .expansion = true,
     .flags = ACCU_TEST_RCP_PHASE_ENTRY | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_reciprocal_scope},
    {0},
};
