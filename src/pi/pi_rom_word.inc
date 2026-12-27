#include "pi_rom_word_layout.h"

enum {
    PRW_ID = 2509, PRW_MAGIC = 0x50525731, /* PRW1 */
    PRW_PHASES = 6, PRW_VISITS = 2,
    PRW_ROM = 0xb0000000u, PRW_GUARD = 0x9d53a10cu,
};
enum { PRW_SHAM, PRW_USE_NOW, PRW_USE_LATE, PRW_SAME_PAGE, PRW_NEXT_PAGE, PRW_AFTER_STATUS, PRW_ARMS };
/* N64 Programming Manual §27.1. The cold SC64 PGS=7 gives 512-byte pages. */
static const uint32_t prw_addresses[] = {PRW_ROM + 4, PRW_ROM + 8, PRW_ROM + PAGE_BYTES + 4};

struct prw_sample {
    uint32_t open[3], early, late, pre_open, pre_close, pre_status, first, second, used;
    uint32_t bank_lo, bank_hi;
};
struct prw_live {
    uint32_t before;
    struct prw_sample sample;
    uint32_t after;
};
struct prw_row {
    uint32_t visit, arm, phase, second_address, flags;
    struct prw_sample sample;
};
struct prw_state {
    uint32_t sp, dp, ai_len, ai_status, si, pi, mi, ri, control, horizontal, vertical;
};
struct prw_packet {
    uint32_t magic, version, stride, expected, complete, flags, elapsed, profile, qualified;
    uint32_t code, code_bytes, first_pc, next_pc, use_pc, pre_pc;
    struct accu_cart_identity cart;
    uint32_t address[3], words[3], timing[2][8];
    struct prw_state before, after;
    struct prw_row rows[PRW_VISITS * PRW_ARMS * PRW_PHASES];
};
#define PRW_PACKET (*(struct prw_packet *)ACCU_SCRATCH(probe_packet))
#define PRW_LIVE (*(struct prw_live *)ACCU_SCRATCH(isolated_fill_live))
#define PRW_OFFSET(symbol) ((symbol) - prw_image)
#define PRW_PC(symbol) ((uintptr_t)CODE + sizeof(uint32_t) * PRW_OFFSET(symbol))
extern const uint32_t prw_image[], prw_end[], prw_preread[], prw_load[], prw_slot[], prw_use[],
    prw_read_word[], prw_read_second[], prw_consume[], prw_read_status[];

_Static_assert(PRW_CODE_BYTES <= ACCU_cache_pressure_code_BYTES && !(PRW_CODE_BYTES & 31) &&
               offsetof(struct prw_sample, early) == PRW_EARLY &&
               offsetof(struct prw_sample, pre_status) == PRW_PRE_STATUS &&
               offsetof(struct prw_sample, used) == PRW_USED &&
               sizeof(struct prw_live) <= ACCU_isolated_fill_live_BYTES &&
               offsetof(struct prw_sample, bank_hi) == PRW_BANK_HI &&
               sizeof PRW_PACKET <= ACCU_probe_packet_BYTES && sizeof(struct prw_row) == 72 &&
               offsetof(struct prw_packet, rows) == 256, "PRW1 scratch and packet layout");

static struct prw_state prw_state(void)
{
    return (struct prw_state){*sp, *dp, ai[1], ai[3], *si, pi[REG_STATUS], *mi, *ri, vi[0], vi[9], vi[10]};
}

static bool prw_quiet(const struct prw_state *s)
{
    return (s->sp & 0xd) == 1 && !(s->dp & 0x742) && !s->ai_len && !(s->ai_status & 0xc0000000u) &&
           !(s->si & 3) && !(s->pi & 15) && !(s->mi & MI_PI) && (s->ri & 0x20000u) &&
           !(s->control & 3) && !s->horizontal;
}

static void prw_timing(uint32_t tuple[8])
{
    for (unsigned i = 0; i < 8; ++i)
        tuple[i] = pi[DOM1_LAT + i];
}

static void prw_install(unsigned arm)
{
    uint32_t image[PRW_CODE_BYTES / 4];
    memcpy(image, prw_image, sizeof image);
    if (arm != PRW_SHAM)
        image[PRW_OFFSET(prw_load)] = *prw_read_word;
    if (arm == PRW_SAME_PAGE || arm == PRW_NEXT_PAGE)
        image[PRW_OFFSET(prw_slot)] = *prw_read_second;
    if (arm == PRW_USE_NOW || arm == PRW_AFTER_STATUS)
        image[PRW_OFFSET(prw_slot)] = *prw_consume;
    else
        image[PRW_OFFSET(prw_use)] = *prw_consume;

    if (arm == PRW_AFTER_STATUS)
        image[PRW_OFFSET(prw_preread)] = *prw_read_status;
    accu_install_code(CODE, image, sizeof image);
}

static unsigned prw_visit(const struct prw_packet *p, struct prw_row *r)
{
    struct prw_live *const live = &PRW_LIVE;
    const unsigned second = r->arm == PRW_SAME_PAGE ? 1 : r->arm == PRW_NEXT_PAGE ? 2 : 0;
    r->second_address = second ? p->address[second] : 0;
    live->before = PRW_GUARD;
    memset(&live->sample, 0, sizeof live->sample);
    live->after = ~PRW_GUARD;
    ((void (*)(struct prw_sample *, void *, uint32_t, unsigned))CODE)(
        &live->sample, CODE, r->second_address, r->phase);
    r->sample = live->sample;

    const struct prw_sample *const s = &r->sample;
    const uint32_t half = s->open[1] - s->open[0] - 1;
    const uint32_t first = r->arm == PRW_SHAM ? PRW_SEED : p->words[0];
    const uint32_t pre_age = s->pre_close - s->pre_open;
    const uint32_t bank_span = s->bank_hi - s->bank_lo;
    const uint32_t refresh_age = s->pre_open - s->bank_hi;
    if (half > 1 || s->open[2] - s->open[0] != 4 || 2 * (s->open[2] % 3) + half != r->phase ||
        s->late - s->early != 3 || s->open[2] - s->pre_close > 64 ||
        (r->arm != PRW_AFTER_STATUS && pre_age != 1) ||
        !bank_span || bank_span > 64 || refresh_age < PRW_REFRESH_LEAD || refresh_age > PRW_REFRESH_LEAD + 16)
        r->flags |= BAD_PHASE;

    if (s->first != first || s->second != (second ? p->words[second] : PRW_SEED) ||
        s->used != (first ^ PRW_SALT) || live->before != PRW_GUARD || live->after != ~PRW_GUARD)
        r->flags |= BAD_DATA;
    if (r->arm == PRW_AFTER_STATUS ? (s->pre_status & 15) != 0 : s->pre_status != PRW_SEED)
        r->flags |= BAD_SETUP;
    return r->flags;
}

static void prw_capture(struct accu_result *result)
{
    (void)result;
    struct prw_packet *const p = &PRW_PACKET;
    p->elapsed = TICKS_READ() - p->elapsed;
    accu_probe_capture(PRW_ID, p, offsetof(struct prw_packet, rows) + p->complete * sizeof(struct prw_row));
}

/* An idle PI gives the baseline cost of fetching a word directly from ROM. Verify
 * the word along with its return time. */
static void prw_grade(const struct prw_packet *p)
{
    /* The close cuts use the same PCs. On this SC64 tuple the early
       stamp takes 108–109 Count for one LW and 214–215 for two on the
       same page, including the opening scaffold. The new-page pair
       can take longer at the same phase, so its timing remains raw. */
    static const struct band early[] = {
        [PRW_USE_NOW] = {108, 109}, [PRW_USE_LATE] = {108, 109},
        [PRW_SAME_PAGE] = {214, 215},
        [PRW_AFTER_STATUS] = {108, 109},
    };
    for (unsigned i = 0; i < p->complete; ++i) {
        const struct prw_row *const r = &p->rows[i];
        const uint32_t count = r->sample.early - r->sample.open[2];
        if (r->arm == PRW_SHAM) {
            const unsigned expected = 1 + (r->phase & 1);
            accu_timing_in_range(count, expected, expected);
        } else if (p->qualified && r->arm != PRW_NEXT_PAGE)
            accu_timing_in_range(count, early[r->arm].lo, early[r->arm].hi);
    }
}

#include "pi_slow_tuple.inc"
#include "pi_domain_release.inc"

static void prw_test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    const unsigned profile = accu_test_argument();
    if (pst_profile(profile)) {
        pst_test(result, profile);
        return;
    }
    if (pdr_profile(profile)) {
        pdr_test(result, profile);
        return;
    }
    struct prw_packet *const p = &PRW_PACKET;
    *p = (struct prw_packet){
        .magic = PRW_MAGIC, .version = 2, .stride = sizeof(struct prw_row),
        .expected = LEN(p->rows), .elapsed = TICKS_READ(), .profile = accu_test_argument(),
        .code = (uintptr_t)CODE, .code_bytes = PRW_CODE_BYTES, .first_pc = PRW_PC(prw_load),
        .next_pc = PRW_PC(prw_slot), .use_pc = PRW_PC(prw_use), .pre_pc = PRW_PC(prw_preread),
        .cart = *accu_boot_cart_identity(),
    };

    memcpy(p->address, prw_addresses, sizeof p->address);
    accu_after_cleanup(prw_capture);
    status_write(C0_STATUS() & ~0xff01u);
    accu_probe_save_video();
    accu_on_cleanup(accu_probe_restore_video);
    if (PRW_OFFSET(prw_end) * sizeof(uint32_t) != PRW_CODE_BYTES || !accu_probe_quiet_ntsc_video()) {
        p->flags |= BAD_SETUP;
        goto done;
    }
    p->before = prw_state();

    if (!prw_quiet(&p->before)) {
        p->flags |= BAD_SETUP;
        goto done;
    }
    prw_timing(p->timing[0]);
    p->qualified = p->cart.signature == 0x53437632u && p->cart.firmware_version == 0x00020014u &&
                   p->cart.firmware_revision == 2 && !memcmp(p->timing[0], domain, sizeof domain);
    for (unsigned i = 0; i < LEN(p->address); ++i)
        p->words[i] = *(const volatile uint32_t *)(uintptr_t)p->address[i];

    if (*(const volatile uint32_t *)PRW_ROM != 0x80371240u || p->words[0] != 0) {
        p->flags |= BAD_DATA;
        goto done;
    }

    for (unsigned visit = 0; visit < PRW_VISITS; ++visit) {
        const bool reverse = visit ^ p->profile;
        for (unsigned a = 0; a < PRW_ARMS; ++a) {
            const unsigned arm = reverse ? PRW_ARMS - 1 - a : a;
            prw_install(arm);
            for (unsigned j = 0; j < PRW_PHASES; ++j) {
                const unsigned phase = reverse ? PRW_PHASES - 1 - j : j;
                struct prw_row *const r = &p->rows[p->complete++];
                *r = (struct prw_row){.visit = visit, .arm = arm, .phase = phase};
                p->flags |= prw_visit(p, r);
            }
        }
    }
    p->after = prw_state();
    prw_timing(p->timing[1]);

    if (!prw_quiet(&p->after) || memcmp(p->timing[0], p->timing[1], sizeof p->timing[0]))
        p->flags |= BAD_SETUP;
done:
    accu_exact(result, p->flags, 0);
    if (!p->flags)
        prw_grade(p);
}

static const struct accu_parameter_range prw_ranges[] = {
    {1, 1, 1, "Reverse-first reciprocal phase sweep"},
    {PST_FORWARD, PST_REVERSE, 1, "Domain 1 timing from cached RDRAM and halted SP IMEM"},
    {PDR_FORWARD, PDR_REVERSE, 1, "PI timing register release sweep in reciprocal order"},
    {PDH_FORWARD, PDH_REVERSE, 1, "PI write to IMEM fetch horizon in reciprocal order"},
    {PQC_FORWARD, PQC_REVERSE, 1, "PI timing register read and first consumer in reciprocal order"},
};
static const struct accu_parameters prw_parameters = {.ranges = prw_ranges, .range_count = LEN(prw_ranges)};
const struct accu_test_meta accu_meta_2509 = {.parameters = &prw_parameters};
