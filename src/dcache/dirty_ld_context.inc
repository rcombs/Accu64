#include "dirty_ld_context_layout.h"
#include "probe_devices.h"
#include "rdp/rdp_test.h"
#include "refresh.h"
#include "test_policy.h"

enum {
    DLR_ID = 2461, DLR_MAGIC = 0x444c5231, /* DLR1 */
    DLR_FULL = 1, DLR_PASSES = 2, DLR_PHASES = 6, DLR_DEFAULT_PHASES = 3,
    DLR_PLACEMENTS = 2, DLR_WIDTHS = 2, DLR_PREFIXES = 4, DLR_AGES = 4, DLR_STATES = 3,
    DLR_ROWS = DLR_PASSES * DLR_PHASES * DLR_WIDTHS * DLR_STATES *
               (DLR_PLACEMENTS * DLR_PREFIXES + DLR_AGES - 1),
};
enum { DLR_HOT, DLR_CLEAN, DLR_DIRTY };
enum { DLR_LW, DLR_LD };
enum { DLR_BAD_TAG = 32, DLR_BAD_RI = 64, DLR_BAD_PHASE = 128 };

static const unsigned dlr_prefixes[DLR_PREFIXES] = {0, 2, 6, 12}; /* Zero denotes the first-use probe. */
static const unsigned dlr_ages[DLR_AGES] = {512, 2520, 2544, 2568};
static const uintptr_t dlr_victims[DLR_PLACEMENTS] = {DLR_NEAR, DLR_FAR};
static volatile uint32_t *const dlr_vi = (void *)0xa4400000;

struct dlr_work {
    uint32_t phase, age, slots, victim, state;
    uint32_t stamp[6], ri[6], beam;
    uint32_t pre[DLR_TAGS], post[DLR_TAGS];
    uint64_t values[3];
    uint32_t saved_tag[2];
    uint32_t origin;
};

struct dlr_row {
    uint32_t pass, width, prefix, state, placement, launch, phase, flags, beam, busy;
    struct dlr_work work;
};

struct dlr_packet {
    uint32_t magic, version, complete, expected, flags, stride, full, elapsed;
    uint32_t runner, body, frame, tail, victims[DLR_PLACEMENTS];
    uint32_t vi[4], ages[DLR_AGES];
    uint32_t origin;
    struct dlr_row rows[DLR_ROWS];
};

#define DLR_REPORT (*(struct dlr_packet *)ACCU_SCRATCH(probe_packet))
#define DLR_WORK (*(struct dlr_work *)CLR_LIVE)

extern const uint32_t dlr_image[], dlr_end[], dlr_body[], dlr_close[], dlr_report[];

_Static_assert(sizeof(struct dlr_work) == DLR_BYTES && offsetof(struct dlr_work, stamp) == DLR_STAMPS &&
    offsetof(struct dlr_work, pre) == DLR_PRE && offsetof(struct dlr_work, post) == DLR_POST &&
    offsetof(struct dlr_work, values) == DLR_VALUES && offsetof(struct dlr_work, saved_tag) == DLR_TAG_SAVE &&
    offsetof(struct dlr_work, origin) == DLR_ORIGIN &&
    sizeof(struct dlr_row) == 264 && offsetof(struct dlr_packet, rows) == 96 &&
    sizeof DLR_REPORT <= ACCU_probe_packet_BYTES && DLR_BYTES <= ACCU_cop1_zero_live_BYTES,
    "DLR1 sampler and packet placement");
_Static_assert((DLR_FRAME & 0x7ff) == 0x100 &&
    ((DLR_FRAME ^ DLR_NEAR) & 0x1fff) == 0 && ((DLR_FRAME ^ DLR_FAR) & 0x1fff) == 0 &&
    DLR_FRAME + DLR_SLOTS * 16 < DLR_TAIL &&
    (DLR_TAIL & 0x1fff) + 16 <= (CLR_LIVE & 0x1fff), "Demand, victim and observer indices");

static unsigned dlr_slots(unsigned prefix)
{
    return prefix ? prefix + 1 : 1;
}

static void dlr_install(unsigned width, unsigned prefix)
{
    uint32_t image[CODE_MAX / 4];
    const size_t bytes = 4 * (dlr_end - dlr_image);
    memcpy(image, dlr_image, bytes);
    uint32_t *const body = image + (dlr_body - dlr_image);
    const unsigned op = width == DLR_LD ? 0x37 : 0x23;
    const unsigned slots = dlr_slots(prefix);
    for (unsigned i = 0; i < slots; ++i) {
        body[2 * i] = memory_instruction(op, 17, 2, 16 * i);
        body[2 * i + 1] = memory_instruction(op, 17, 3, 16 * i + 8);
    }

    if (!prefix)
        body[1] = 0x00401025; /* Independent first-use visit: or v0,v0,zero. */
    const unsigned end = 2 * slots;
    memcpy(body + end, dlr_close, 5 * 4);
    const unsigned branch = end + 3;
    const unsigned offset = dlr_report - dlr_body - branch - 1;
    body[branch] = 0x10000000u | (offset & 0xffffu);
    accu_install_code((void *)CLR_RUNNER, image, bytes);
}

static uint32_t dlr_word(uintptr_t address, unsigned word)
{
    return 0x9f612b72u ^ (uint32_t)address ^ (0x236107adu * word);
}

static void dlr_seed(uintptr_t address, unsigned lines)
{
    data_cache_hit_writeback_invalidate((void *)(address - 16), (lines + 2) * 16);
    volatile uint32_t *const ram = UncachedAddr((void *)address);
    for (int line = -1; line <= (int)lines; ++line)
        for (unsigned word = 0; word < 4; ++word)
            ram[line * 4 + (int)word] = dlr_word(address + line * 16, word);
}

static bool dlr_words(uintptr_t address, unsigned lines, bool dirty)
{
    const volatile uint32_t *const ram = UncachedAddr((void *)address);
    for (int line = -1; line <= (int)lines; ++line)
        for (unsigned word = 0; word < 4; ++word) {
            const bool evicted = dirty && line >= 0 && line < (int)lines && line != 1;
            const uint32_t expected = evicted && word == 0 ? DLR_DIRT : dlr_word(address + line * 16, word);
            if (ram[line * 4 + (int)word] != expected)
                return false;
        }
    return true;
}

static bool dlr_tag(uint32_t tag, uintptr_t addr)
{
    /* Index Load Tag returns the same valid state for clean and dirty
       D-cache lines (§5.4.8). The backing words distinguish writeback. */
    return (tag & 0x0fffffc0u) == (((addr & 0x1ffff000u) >> 4) | 0xc0);
}

static uint64_t dlr_value(unsigned width, uintptr_t address, unsigned word)
{
    const uint32_t high = dlr_word(address, word);
    return width == DLR_LD ? ((uint64_t)high << 32) | dlr_word(address, word + 1) :
                            (uint64_t)(int64_t)(int32_t)high;
}

static unsigned dlr_inspect(const struct dlr_row *r, unsigned slots, uintptr_t victim)
{
    const struct dlr_work *const w = &r->work;
    const unsigned half = w->stamp[1] - w->stamp[0] - 1;
    unsigned flags = 0;
    if (half > 1 || w->stamp[2] - w->stamp[0] != 4 ||
        (2 * ((w->stamp[2] - w->origin) % 3) + half) % 6 != r->phase)
        flags |= BAD_STAMPS;
    const unsigned age = w->stamp[2] - w->ri[1];

    if ((!w->ri[0] && !w->ri[1]) || (w->ri[2] & 0x30000) != 0x30000 ||
        w->ri[1] - w->ri[0] > 128 || age < w->age || age > w->age + 96 ||
        ((w->ri[2] ^ w->ri[5]) & ~0x10000u) ||
        (!r->launch && (w->ri[2] != w->ri[5] || w->stamp[5] - w->ri[0] >= 1600)))
        flags |= DLR_BAD_RI;
    for (unsigned i = 0; i < slots; ++i) {
        const uintptr_t hit = DLR_FRAME + 16 * i;
        const uintptr_t old = r->state == DLR_HOT || i == 1 ? hit : victim + 16 * i;
        if (!dlr_tag(w->pre[i], old) || !dlr_tag(w->post[i], hit))
            flags |= DLR_BAD_TAG;
    }

    if ((w->pre[DLR_SLOTS] & 0xc0) || !dlr_tag(w->post[DLR_SLOTS], DLR_TAIL))
        flags |= DLR_BAD_TAG;
    const uintptr_t last = DLR_FRAME + 16 * (slots - 1);
    if (w->values[0] != dlr_value(r->width, last, 0) ||
        w->values[1] != (r->prefix ? dlr_value(r->width, last, 2) : 0) ||
        w->values[2] != dlr_value(DLR_LD, DLR_TAIL, 0) ||
        !dlr_words(DLR_FRAME, slots, false) || !dlr_words(victim, slots, r->state == DLR_DIRTY) ||
        !dlr_words(DLR_TAIL, 1, false))
        flags |= BAD_DATA;

    if (r->busy || dlr_vi[0] || dlr_vi[9])
        flags |= BAD_SETUP;
    return flags;
}

static void dlr_visit(struct dlr_row *r, uint32_t origin)
{
    const unsigned slots = dlr_slots(r->prefix);
    const uintptr_t victim = dlr_victims[r->placement];
    dlr_seed(DLR_FRAME, slots);
    dlr_seed(victim, slots);
    dlr_seed(DLR_TAIL, 1);
    r->beam = dlr_vi[4];
    r->busy = accu_refresh_devices_busy();
    DLR_WORK = (struct dlr_work){.phase = r->phase, .age = dlr_ages[r->launch],
        .slots = slots, .victim = victim, .state = r->state, .origin = origin};
    ((void (*)(struct dlr_work *))CLR_RUNNER)(&DLR_WORK);
    r->work = DLR_WORK;
    r->busy |= accu_refresh_devices_busy();
    r->flags = dlr_inspect(r, slots, victim);
}

static void dlr_measure(struct dlr_packet *p)
{
    const unsigned phases = p->full ? DLR_PHASES : DLR_DEFAULT_PHASES;
    const unsigned groups = p->expected / (DLR_PASSES * phases);
    for (unsigned pass = 0; pass < DLR_PASSES; ++pass)
        for (unsigned i = 0; i < groups; ++i) {
            unsigned group = pass ? groups - 1 - i : i;
            const unsigned state = group % DLR_STATES;
            group /= DLR_STATES;
            const unsigned width = group % DLR_WIDTHS;
            group /= DLR_WIDTHS;
            const unsigned placement = group >= DLR_PREFIXES && group < DLR_PLACEMENTS * DLR_PREFIXES;
            const unsigned launch = group < DLR_PLACEMENTS * DLR_PREFIXES ? 0 :
                                    group - DLR_PLACEMENTS * DLR_PREFIXES + 1;
            const unsigned prefix = dlr_prefixes[launch ? DLR_PREFIXES - 1 : group % DLR_PREFIXES];
            dlr_install(width, prefix);
            for (unsigned j = 0; j < phases; ++j) {
                const unsigned phase = (pass ? phases - 1 - j : j) + (p->full ? 0 : pass * phases);
                struct dlr_row *r = &p->rows[p->complete++];
                *r = (struct dlr_row){.pass = pass, .width = width, .prefix = prefix, .state = state,
                                      .placement = placement, .launch = launch, .phase = phase};
                dlr_visit(r, r->launch ? 0 : p->origin);
                p->flags |= r->flags;
            }
        }
}

static void dlr_score_quiet(struct accu_result *result, const struct dlr_row *r, unsigned prefix)
{
    /* Cumulative CPU clocks at the body close and at the trailing LD close.
       On both Count halves LW and LD give the same prediction. */
    static const uint16_t clocks[DLR_PLACEMENTS][DLR_STATES][DLR_PREFIXES][3][2] = {
        {
            {{{4,39}, {4,39}, {4,40}}, {{7,42}, {7,42}, {7,43}},
             {{15,51}, {15,50}, {15,50}}, {{27,63}, {27,62}, {27,62}}},
            {{{45,81}, {44,80}, {45,80}}, {{88,123}, {87,122}, {87,122}},
             {{244,279}, {243,278}, {242,277}}, {{478,513}, {477,512}, {476,511}}},
            {{{45,114}, {44,113}, {45,113}}, {{118,184}, {117,183}, {117,184}},
             {{400,466}, {399,465}, {399,466}}, {{823,889}, {822,888}, {822,889}}},
        }, {
            {{{4,39}, {4,39}, {4,40}}, {{7,42}, {7,42}, {7,43}},
             {{15,51}, {15,50}, {15,50}}, {{27,63}, {27,62}, {27,62}}},
            {{{38,73}, {37,72}, {37,73}}, {{80,115}, {79,114}, {80,115}},
             {{235,270}, {234,269}, {236,271}}, {{469,504}, {468,503}, {470,505}}},
            {{{38,88}, {37,87}, {37,88}}, {{92,141}, {91,140}, {92,140}},
             {{302,351}, {301,350}, {302,350}}, {{617,666}, {616,665}, {617,665}}},
        },
    };
    const uint32_t *const stamp = r->work.stamp;
    const unsigned half = stamp[1] - stamp[0] - 1;
    const uint16_t *const expected = clocks[r->placement][r->state][prefix][r->phase % 3];
    const unsigned endpoints[] = {expected[0], expected[1], expected[1] + 4u};
    for (unsigned i = 0; i < sizeof endpoints / sizeof *endpoints; ++i) {
        const unsigned want = endpoints[i] - ((endpoints[i] + half) & 1);
        const unsigned observed = 2 * (stamp[3 + i] - stamp[2]) - half;
        accu_timing_check(result, observed, want, want);
    }
}

static void dlr_score(struct accu_result *result, const struct dlr_row *r)
{
    /* Warm issue follows VR4300 UM §4.6.5. The cold minima below come
       from the console with VI stopped and normal RI refresh. */
    static const uint16_t body_min[DLR_PLACEMENTS][DLR_STATES][DLR_PREFIXES] = {
        {{2, 3, 7, 13}, {22, 43, 121, 238}, {22, 58, 199, 411}},
        {{2, 3, 7, 13}, {18, 39, 117, 234}, {18, 45, 150, 308}},
    };
    const unsigned i = r->prefix == 12 ? 3 : r->prefix == 6 ? 2 : r->prefix != 0;
    if (!r->launch) {
        dlr_score_quiet(result, r, i);
        return;
    }
    const uint32_t *const count = r->work.stamp;
    const int32_t body = (int32_t)(count[3] - count[2]);
    const int32_t tail = (int32_t)(count[4] - count[3]);
    const int32_t lo = body_min[r->placement][r->state][i];

    const int32_t tail_min = r->state != DLR_DIRTY ? 17 :
                            (r->placement ? 24 : 33) + !r->prefix;
    if (r->state == DLR_DIRTY) {
        /* Near refresh, the extra time can move across the first close
           between the final replacements and the trailing demand. */
        accu_timing_check(result, 2 * body, 2 * lo, 906);
        accu_timing_check(result, 2 * tail, 2 * tail_min, 152);
        accu_timing_check(result, 2 * (body + tail), 940, 976);
    } else {
        accu_timing_check(result, 2 * body, 2 * lo, 2 * (lo + (r->state != DLR_HOT || r->prefix != 0)));
        accu_timing_check(result, 2 * tail, 2 * tail_min, 2 * (tail_min + 1));
    }
    accu_timing_check(result, 2 * (int32_t)(count[5] - count[4]), 4, 4);
}

#include "dirty_ld_blank.inc"

static void dlr_capture(struct accu_result *result)
{
    struct dlr_packet *const p = &DLR_REPORT;
    p->elapsed = TICKS_READ() - p->elapsed;
    if (result->kind != ACCU_FAULT) {
        accu_exact(result, p->complete, p->expected);
        if (p->complete == p->expected)
            accu_exact(result, p->flags, 0);
        if (!p->flags)
            for (unsigned i = 0; i < p->complete; ++i)
                dlr_score(result, &p->rows[i]);
    }

    accu_probe_capture(DLR_ID, p, offsetof(struct dlr_packet, rows) + p->complete * sizeof(struct dlr_row));
}

/* The doubleword load runs in a train of replacements. Earlier writebacks can
 * still affect the load, so keep the leading accesses with the measured case. */
static void dirty_ld_context(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    const uint32_t start = TICKS_READ();
    if (!accu_probe_claim_ai_video(result))
        return;
    set_status(status() & ~1u);
    if (accu_test_argument() == DLB_SCOPE) {
        dlb_run(start);
        return;
    }

    struct dlr_packet *const p = &DLR_REPORT;
    memset(p, 0, offsetof(struct dlr_packet, rows));
    p->magic = DLR_MAGIC;
    p->version = 2;
    p->stride = sizeof(struct dlr_row);
    p->full = accu_test_argument() == DLR_FULL;
    p->expected = p->full ? DLR_ROWS :
                  DLR_PASSES * DLR_DEFAULT_PHASES * DLR_WIDTHS * DLR_PREFIXES * DLR_STATES;
    p->elapsed = start;
    p->runner = CLR_RUNNER;
    p->body = CLR_RUNNER + 4 * (dlr_body - dlr_image);
    p->frame = DLR_FRAME;
    p->tail = DLR_TAIL;

    for (unsigned i = 0; i < DLR_PLACEMENTS; ++i)
        p->victims[i] = dlr_victims[i];
    memcpy(p->ages, dlr_ages, sizeof p->ages);
    accu_after_cleanup(dlr_capture);
    if (!accu_probe_quiet_ntsc_video() || accu_refresh_devices_busy() || !accu_rdp_entry_phase(&p->origin) ||
        dlr_end - dlr_image > CODE_MAX / 4 ||
        !accu_expansion_workspace(PhysicalAddr((void *)DLR_FRAME) - 16, DLR_TAIL - DLR_FRAME + 32) ||
        !accu_expansion_workspace(PhysicalAddr((void *)DLR_NEAR) - 16, 16 * (DLR_SLOTS + 2)) ||
        !accu_expansion_workspace(PhysicalAddr((void *)DLR_FAR) - 16, 16 * (DLR_SLOTS + 2))) {
        p->flags |= BAD_SETUP;
        return;
    }
    p->vi[0] = dlr_vi[0];
    p->vi[1] = dlr_vi[9];
    p->vi[2] = dlr_vi[10];
    p->vi[3] = dlr_vi[7];
    dlr_measure(p);
}

static const struct accu_parameter_range dlr_ranges[] = {
    {DLR_FULL, DLR_FULL, 1, "All phases, victim placements and refresh openings"},
    {DLB_SCOPE, DLB_SCOPE, 1, "Load and store widths with the VI stopped or horizontally blanked"},
};
static const struct accu_parameters dlr_parameters = {
    .ranges = dlr_ranges, .range_count = sizeof dlr_ranges / sizeof *dlr_ranges,
};
const struct accu_test_meta accu_meta_2461 = {.parameters = &dlr_parameters};
