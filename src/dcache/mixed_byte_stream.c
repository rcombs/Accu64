#include "mixed_byte_stream_layout.h"

#include "cpu/count_phase.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdp/rdp_test.h"
#include "rdram_fixtures.h"
#include "refresh.h"
#include "scratch_code.h"
#include "test_policy.h"

#include <rdk.h>
#include <string.h>

enum {
    MVB_ID = 4144, MVB_MAGIC = 0x4d564231, /* MVB1 */
    MVB_REGIONS = 3, MVB_WORDS = MVB_LINES * MVB_LINE / 4, MVB_GUARDS = MVB_LINE / 4,
    MVB_BACKING = MVB_WORDS + 2 * MVB_GUARDS, MVB_CASES = 7, MVB_WORD_CASES = 3,
    MVB_PREFIXES = 8, MVB_VISITS = MVB_CASES * MVB_PREFIXES + MVB_WORD_CASES * MVB_LINES,
    MVB_BAD_SETUP = 1, MVB_BAD_ANCHOR = 2, MVB_BAD_CLOCK = 4, MVB_BAD_TAG = 8,
    MVB_BAD_DATA = 16, MVB_BAD_PREFIX = 32, MVB_BAD_SYNC = 64,
    MVB_TAG_STATE = 0xc0, MVB_TAG_MASK = 0x0fffffc0,
    MVB_HI_BANK = 1u << 16, MVB_RI_ON = 1u << 17,
};
enum { MVB_INVALID, MVB_CLEAN, MVB_DIRTY, MVB_OTHER };
static const uint8_t mvb_cases[MVB_CASES][MVB_LINES] = {
    {MVB_CLEAN, MVB_CLEAN, MVB_CLEAN, MVB_CLEAN},
    {MVB_CLEAN, MVB_DIRTY, MVB_CLEAN, MVB_CLEAN},
    {MVB_CLEAN, MVB_DIRTY, MVB_DIRTY, MVB_CLEAN},
    {MVB_DIRTY, MVB_DIRTY, MVB_DIRTY, MVB_DIRTY},
    {MVB_INVALID, MVB_DIRTY, MVB_CLEAN, MVB_CLEAN},
    {MVB_CLEAN, MVB_OTHER, MVB_DIRTY, MVB_CLEAN},
    {MVB_OTHER, MVB_DIRTY, MVB_DIRTY, MVB_DIRTY},
};
static const uint8_t mvb_word_cases[MVB_WORD_CASES] = {0, 2, 5};
static const uint32_t mvb_addr[MVB_REGIONS] = {MVB_TARGET, MVB_NEAR, MVB_FAR};
/* Absolute first-store closes for the four lines in residue 0. The
   other opening adds one CPU clock from the second line onward. The
   fifteen remaining byte iterations add 60 clocks at either residue. */
static const uint16_t mvb_first_clocks[MVB_CASES][MVB_LINES] = {
    {44, 145, 247, 349}, /* CCCC */
    {44, 145, 257, 358}, /* CDCC */
    {44, 145, 257, 368}, /* CDDC */
    {44, 155, 266, 377}, /* DDDD */
    {44, 145, 257, 358}, /* IDCC */
    {44, 145, 247, 359}, /* CFDC */
    {44, 145, 257, 368}, /* FDDD */
};

struct mvb_victim {
    uint32_t address, mark, dirty;
};
struct mvb_clock {
    uint32_t pre[MVB_LINES], post[MVB_LINES], edge[2], ri[2], primed, stamp[6], synced, drain[2];
};
struct mvb_live {
    struct mvb_victim victim[MVB_LINES];
    uint32_t limit, origin, phase;
    struct mvb_clock clock;
    uint32_t tag_save[2];
    _Alignas(16) uint64_t save[8];
    uint32_t before[2][MVB_LINES];
};
struct mvb_row {
    uint32_t group, word, cut, flags, clocks, errors;
    struct mvb_clock clock;
    uint32_t backing[MVB_REGIONS][MVB_BACKING];
    uint32_t before[2][MVB_LINES];
};
struct mvb_packet {
    uint32_t magic, version, stride, profile, count, flags, elapsed, origin, phase;
    uint32_t code, body, addresses[MVB_REGIONS];
    struct mvb_row rows[MVB_VISITS];
};
#define MVB_PACKET (*(struct mvb_packet *)ACCU_SCRATCH(probe_packet))
#define MVB_LIVE ((volatile struct mvb_live *)UncachedAddr(ACCU_SCRATCH(isolated_fill_live)))
#define MVB_CODE ACCU_SCRATCH(cache_pressure_code)
_Static_assert(offsetof(struct mvb_live, limit) == MVB_LIMIT && offsetof(struct mvb_live, origin) == MVB_ORIGIN &&
               offsetof(struct mvb_live, clock) == MVB_PRE && offsetof(struct mvb_live, clock.post) == MVB_POST &&
               offsetof(struct mvb_live, clock.edge) == MVB_EDGE && offsetof(struct mvb_live, clock.ri) == MVB_RI &&
               offsetof(struct mvb_live, clock.stamp) == MVB_STAMP && offsetof(struct mvb_live, clock.synced) == MVB_SYNC &&
               offsetof(struct mvb_live, clock.drain) == MVB_DRAIN && offsetof(struct mvb_live, save) == MVB_SAVE &&
               offsetof(struct mvb_live, before) == MVB_VICTIM_BAK &&
               sizeof(struct mvb_live) == MVB_LIVE_BYTES && sizeof(struct mvb_live) <= ACCU_isolated_fill_live_BYTES &&
               sizeof(struct mvb_row) == 432 && offsetof(struct mvb_packet, rows) == 56 &&
               sizeof MVB_PACKET <= ACCU_probe_packet_BYTES, "MVB1 runner and packet placement");
ACCU_SCRATCH_BEFORE(cache_pressure_code, isolated_fill_live);
_Static_assert(MVB_TARGET == ACCU_SCRATCH_BASE + 0xa0000 && MVB_NEAR + 80 <= ACCU_SCRATCH_BASE + ACCU_PROBE_PACKET_OFFSET &&
               ((MVB_NEAR ^ MVB_FAR) & 0x1fff) == 0 && (MVB_FAR & 0x1fffffff) >= ACCU_EXPANSION_BASE + 16 &&
               (MVB_FAR & 0x1fffffff) + 80 < ACCU_EXPANSION_FIXTURE_END &&
               (MVB_TARGET ^ MVB_NEAR) < 0x200000 && ((MVB_TARGET ^ MVB_FAR) & 0x600000) != 0 &&
               (MVB_PRIME & 0x1ffff800) == (MVB_TARGET & 0x1ffff800), "MVB1 cache indices and RDRAM rows");

extern const uint32_t mvb_image[], mvb_step[], mvb_word_pad[], mvb_word_step[], mvb_end[];
static volatile const uint32_t *const mvb_vi = (void *)0xa4400000u;

static uint32_t mvb_seed(unsigned region, unsigned word)
{
    static const uint32_t bases[] = {0x486bac17, 0x6594ad23, 0xb58e61d9};
    return bases[region] ^ (word * 0x01010101u);
}

static uint32_t mvb_mark(unsigned line)
{
    return 0x72c14e39u ^ (line * 0x07030101u);
}

static void mvb_prepare(const struct mvb_row *r, unsigned origin, unsigned phase)
{
    /* Publish the old backing values before preparing the measured
       tags. Every address and input is loaded before the row primer. */
    for (unsigned region = 0; region < MVB_REGIONS; ++region) {
        volatile uint32_t *const ram = (void *)(uintptr_t)((mvb_addr[region] | 0xa0000000u) - MVB_LINE);
        data_cache_hit_writeback_invalidate((void *)(uintptr_t)(mvb_addr[region] - MVB_LINE), sizeof r->backing[region]);
        for (unsigned i = 0; i < MVB_BACKING; ++i)
            ram[i] = mvb_seed(region, i);
    }
    volatile struct mvb_live *const live = MVB_LIVE;
    for (unsigned line = 0; line < MVB_LINES; ++line) {
        const unsigned victim = mvb_cases[r->group][line];
        const uint32_t address = (victim == MVB_OTHER ? MVB_FAR : MVB_NEAR) + line * MVB_LINE;
        live->victim[line] = (struct mvb_victim){victim == MVB_INVALID ? 0 : address, mvb_mark(line),
                                                victim >= MVB_DIRTY};
    }
    live->origin = origin;
    live->phase = phase;
    live->limit = MVB_TARGET + r->cut;
    dma_barrier();
}

static bool mvb_tag(uint32_t actual, uint32_t addr, unsigned state)
{
    if (!state)
        return !(actual & MVB_TAG_STATE);
    const uint32_t expected = ((addr & 0x1ffff000u) >> 4) | state;
    return (actual & MVB_TAG_MASK) == expected;
}

static uint32_t mvb_expected(unsigned region, unsigned word, const struct mvb_row *r)
{
    const uint32_t seed = mvb_seed(region, word);
    if (word < MVB_GUARDS || word >= MVB_GUARDS + MVB_WORDS)
        return seed;
    const unsigned offset = 4 * (word - MVB_GUARDS), line = offset / MVB_LINE;
    const unsigned lane = offset % MVB_LINE;
    const unsigned victim = mvb_cases[r->group][line];
    if (region)
        return !lane && ((region == 1 && (victim == MVB_CLEAN || victim == MVB_DIRTY)) ||
                         (region == 2 && victim == MVB_OTHER)) ? mvb_mark(line) : seed;
    if (r->word)
        return !lane && offset < r->cut ? 0 : seed;
    if (offset + 4 <= r->cut)
        return 0;
    return offset < r->cut ? seed & (UINT32_MAX >> (8 * (r->cut - offset))) : seed;
}

static void mvb_grade_row(struct mvb_row *r, uint32_t origin, unsigned phase)
{
    const struct mvb_clock *const c = &r->clock;
    const unsigned half = c->stamp[1] - c->stamp[0] - 1;
    if (!accu_count_phase_cycles(c->stamp, &r->clocks) ||
        accu_count_phase_elapsed(c->stamp[2], origin, half) != phase ||
        c->drain[0] - c->synced > 64 || !(c->drain[1] - c->drain[0]) || c->drain[1] - c->drain[0] > 256)
        r->flags |= MVB_BAD_CLOCK;
    if (c->synced - c->stamp[5] != 1)
        r->flags |= MVB_BAD_SYNC;
    const uint32_t age = c->stamp[2] - c->edge[1];
    if (c->edge[1] - c->edge[0] > 96 || age < MVB_BANK_AGE || age > MVB_BANK_AGE + 96 ||
        c->primed != MVB_PRIME_WORD || c->ri[0] != c->ri[1] ||
        (c->ri[0] & (MVB_RI_ON | MVB_HI_BANK)) != (MVB_RI_ON | MVB_HI_BANK) ||
        c->drain[1] - c->edge[1] > 1200)
        r->flags |= MVB_BAD_ANCHOR;

    for (unsigned line = 0; line < MVB_LINES; ++line) {
        const unsigned victim = mvb_cases[r->group][line];
        const unsigned state = victim == MVB_INVALID ? 0 : MVB_TAG_STATE;
        const uint32_t address = (victim == MVB_OTHER ? MVB_FAR : MVB_NEAR) + line * MVB_LINE;
        const bool allocated = line * MVB_LINE < r->cut;
        if (!mvb_tag(c->pre[line], address, state) ||
            !mvb_tag(c->post[line], allocated ? MVB_TARGET + line * MVB_LINE : address, allocated ? MVB_TAG_STATE : state))
            r->flags |= MVB_BAD_TAG;
        const unsigned word = MVB_GUARDS + 4 * line;
        const uint32_t near = victim == MVB_CLEAN ? mvb_mark(line) : mvb_seed(1, word);
        r->errors += (r->before[0][line] != near) + (r->before[1][line] != mvb_seed(2, word));
    }
    for (unsigned region = 0; region < MVB_REGIONS; ++region) {
        for (unsigned i = 0; i < MVB_BACKING; ++i)
            r->errors += r->backing[region][i] != mvb_expected(region, i, r);
    }
    if (r->errors)
        r->flags |= MVB_BAD_DATA;

    const unsigned line = (r->cut - 1) / MVB_LINE;
    const bool last_byte = !r->word && !(r->cut % MVB_LINE);
    const unsigned expected = mvb_first_clocks[r->group][line] + (phase == 2 && line) + 60 * last_byte;
    if (r->clocks != expected)
        r->flags |= MVB_BAD_PREFIX;
}

static void mvb_grade(struct mvb_packet *p)
{
    uint32_t lo = 0, hi = UINT32_MAX;
    for (unsigned i = 0; i < p->count; ++i) {
        struct mvb_row *const r = &p->rows[i];
        const struct mvb_clock *const c = &r->clock;
        const uint32_t lower = c->stamp[2] - c->edge[1], upper = c->stamp[2] - c->edge[0];
        if (lower > lo)
            lo = lower;
        if (upper < hi)
            hi = upper;
        if (lo > hi || c->ri[0] != p->rows[0].clock.ri[0])
            r->flags |= MVB_BAD_ANCHOR;
        mvb_grade_row(r, p->origin, p->phase);
        p->flags |= r->flags;
    }
}

static void mvb_install_word(bool word)
{
    uint32_t step[4];
    memcpy(step, word ? mvb_word_step : mvb_step, sizeof step);
    if (word) {
        const ptrdiff_t displacement = mvb_word_pad - (mvb_step + 3);
        step[2] = (step[2] & 0xffff0000u) | (displacement & 0xffffu);
    }
    accu_install_code(MVB_CODE + 4 * (mvb_step - mvb_image), step, sizeof step);
}

static void mvb_capture(struct accu_result *result)
{
    (void)result;
    struct mvb_packet *const p = &MVB_PACKET;
    p->elapsed = TICKS_READ() - p->elapsed;
    accu_probe_capture(MVB_ID, p, offsetof(struct mvb_packet, rows) + p->count * sizeof(*p->rows));
}

static void mvb_test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    accu_probe_save_video();
    accu_on_cleanup(accu_probe_restore_video);

    struct mvb_packet *const p = &MVB_PACKET;
    memset(p, 0, offsetof(struct mvb_packet, rows));
    p->magic = MVB_MAGIC;
    p->version = 2;
    p->stride = sizeof(*p->rows);
    p->profile = accu_test_argument();
    p->elapsed = TICKS_READ();
    p->phase = p->profile >= 2 ? 2 : 0;
    p->code = (uintptr_t)MVB_CODE;
    p->body = p->code + 4 * (mvb_step - mvb_image);
    memcpy(p->addresses, mvb_addr, sizeof p->addresses);
    accu_after_cleanup(mvb_capture);

    const unsigned bytes = 4 * (mvb_end - mvb_image);
    if (p->profile > 3 || bytes > ACCU_cache_pressure_code_BYTES ||
        !accu_expansion_workspace((MVB_FAR & 0x1fffffffu) - MVB_LINE, MVB_BACKING * 4) ||
        accu_refresh_devices_busy() || !accu_probe_quiet_ntsc_video() || !accu_rdp_entry_phase(&p->origin)) {
        p->flags |= MVB_BAD_SETUP;
        goto done;
    }
    accu_install_code(MVB_CODE, mvb_image, bytes);
    volatile uint32_t *const prime = (void *)MVB_PRIME;
    data_cache_hit_writeback_invalidate(CachedAddr(prime), MVB_LINE);
    *prime = MVB_PRIME_WORD;

    bool last_word = false;
    for (unsigned i = 0; i < MVB_VISITS; ++i) {
        const unsigned visit = p->profile & 1 ? MVB_VISITS - 1 - i : i;
        const bool word = visit >= MVB_CASES * MVB_PREFIXES;
        const unsigned local = word ? visit - MVB_CASES * MVB_PREFIXES : visit;
        const unsigned step = local % (word ? MVB_LINES : MVB_PREFIXES);
        struct mvb_row *const r = &p->rows[p->count++];
        *r = (struct mvb_row){.group = word ? mvb_word_cases[local / MVB_LINES] : local / MVB_PREFIXES,
                             .word = word, .cut = word ? MVB_LINE * (step + 1) : MVB_LINE * (step / 2) + (step & 1 ? MVB_LINE : 1)};
        if (word != last_word) {
            mvb_install_word(word);
            last_word = word;
        }

        mvb_prepare(r, p->origin, p->phase);
        if (((unsigned (*)(volatile struct mvb_live *, void *))MVB_CODE)(MVB_LIVE, MVB_CODE)) {
            p->flags |= MVB_BAD_ANCHOR;
            break;
        }
        r->clock = MVB_LIVE->clock;
        for (unsigned line = 0; line < MVB_LINES; ++line) {
            r->before[0][line] = MVB_LIVE->before[0][line];
            r->before[1][line] = MVB_LIVE->before[1][line];
        }
        for (unsigned region = 0; region < MVB_REGIONS; ++region) {
            const volatile uint32_t *const ram = (void *)(uintptr_t)((mvb_addr[region] | 0xa0000000u) - MVB_LINE);
            for (unsigned j = 0; j < MVB_BACKING; ++j)
                r->backing[region][j] = ram[j];
        }
    }
    if (accu_refresh_devices_busy() || mvb_vi[0] || mvb_vi[9])
        p->flags |= MVB_BAD_SETUP;

done:
    if (p->count != MVB_VISITS)
        p->flags |= MVB_BAD_SETUP;
    if (!p->flags)
        mvb_grade(p);
    if (result->kind != ACCU_FAULT)
        accu_exact(result, p->flags, 0);
}

static const struct accu_parameter_range mvb_ranges[] = {
    {1, 1, 1, "Reverse the default byte and word prefixes"},
    {2, 3, 1, "Forward and reverse prefixes at the second guarded release residue"},
};
static const struct accu_parameters mvb_parameters = {
    .ranges = mvb_ranges, .range_count = sizeof mvb_ranges / sizeof *mvb_ranges,
};
const struct accu_test_meta accu_meta_4144 = {.parameters = &mvb_parameters};

ACCU_TEST_TABLE(accu_mixed_byte_stream_tests) = {
    ACCU_EXPANSION_TEST(MVB_ID, "cpu.dcache-byte-mixed-victims (CPU clocks)", mvb_test,
                       .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI | ACCU_TEST_IDLE_AI_ENTRY,
                       .meta = &accu_meta_4144),
    {0},
};
