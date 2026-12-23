#include "uncached_train_primer_layout.h"

#include "probe_capture.h"
#include "probe_devices.h"
#include "rdram_fixtures.h"
#include "refresh.h"
#include "report.h"
#include "scratch_code.h"
#include "test_policy.h"

#include <rdk.h>
#include <string.h>

enum { ID = 2512, MAGIC = 0x55545031, FULL = 1, VISITS = 2, LEADS = 2, BANK = 0x10000, REFRESH = 0x20000 };
enum { SAME, NEAR, OTHER, PLACEMENTS, SPACINGS = 2, LENGTHS = 3, WITNESSES = 2, REFRESH_ARMS = 3 };
enum { ACTIVE_ARMS = PLACEMENTS * SPACINGS * LENGTHS * WITNESSES,
       ARMS = ACTIVE_ARMS + REFRESH_ARMS, ROWS = VISITS * LEADS * ARMS };
enum { BAD_SETUP = 1, BAD_PHASE = 2, BAD_DATA = 4, BAD_RESTORE = 8, BAD_TIMING = 16 };

static const uint32_t primers[PLACEMENTS] = {UTP_SAME, UTP_NEAR, UTP_OTHER};
static const uint8_t lengths[LENGTHS] = {0, 1, UTP_SLOTS};
static const uint16_t leads[LEADS] = {384, 1024};

struct plan {
    uint32_t witness, entry, lead, refresh_only;
};
struct trace {
    uint32_t edge[2], ri[2], prior_edge, gate, train_open;
    uint32_t primer_open, primer_close, witness_open, witness_end, primer_word, witness_word;
    uint32_t final_ri, reset_words[2];
};
struct row {
    uint32_t visit, lead, stores, drained, placement, witness, refresh_only, flags;
    struct trace timing;
    uint32_t backing[UTP_SLOTS], errors;
};
struct bus {
    uint32_t control, h_start, v_start, h_sync, v_sync, leap, ri, busy;
};
struct packet {
    uint32_t magic, version, profile, count, expected, stride, flags, elapsed;
    uint32_t code, train, primer[PLACEMENTS], reset_train, reset_other;
    struct bus saved, quiet, settled, restored;
    struct row rows[];
};

extern const uint32_t utp_image[], utp_end[], utp_short[], utp_drain[], utp_refresh_only[], utp_addresses[], utp_stores[];
typedef void sampler(struct trace *, const struct plan *, void *);

#define CODE ACCU_SCRATCH(paced_wrap_code)
#define PACKET (*(struct packet *)UncachedAddr(ACCU_SCRATCH(probe_packet)))

static volatile const uint32_t *const vi = (void *)0xa4400000u;
static volatile const uint32_t *const ri = (void *)0xa4700010u;

_Static_assert(sizeof(struct plan) == UTP_PLAN_REFRESH_ONLY + 4 &&
               sizeof(struct trace) == UTP_TRACE_BYTES && offsetof(struct trace, primer_open) == UTP_PRIMER_OPEN &&
               offsetof(struct trace, witness_end) == UTP_WITNESS_END &&
               sizeof(struct row) == 120 && offsetof(struct packet, rows) == 188 &&
               sizeof(struct packet) + ROWS * sizeof(struct row) <= ACCU_probe_packet_BYTES,
               "UTP1 sampler and raw packet layout");
_Static_assert(((UTP_TRAIN ^ UTP_SAME) >> 11) == 0 && ((UTP_TRAIN ^ UTP_NEAR) >> 11) != 0 &&
               ((UTP_TRAIN ^ UTP_NEAR) >> 20) == 0 && ((UTP_TRAIN ^ UTP_OTHER) >> 20) != 0 &&
               ((UTP_RESET_TRAIN ^ UTP_TRAIN) >> 20) == 0 && ((UTP_RESET_OTHER ^ UTP_OTHER) >> 20) == 0 &&
               ((UTP_RESET_TRAIN ^ UTP_NEAR) >> 11) != 0 && ((UTP_RESET_OTHER ^ UTP_OTHER) >> 11) != 0 &&
               UTP_OTHER - 16 >= ACCU_SCRATCH_BASE &&
               UTP_RESET_TRAIN + 48 < ACCU_SCRATCH_BASE + ACCU_PROBE_PACKET_OFFSET,
               "UTP1 independent rows and distinct guarded storage");

static volatile uint32_t *ram(uint32_t address)
{
    return (void *)(uintptr_t)(address | 0x20000000u);
}

static uint32_t seed(uint32_t address)
{
    return 0x54a06d3bu ^ (address * 23u);
}

static struct bus snapshot(void)
{
    return (struct bus){vi[0], vi[9], vi[10], vi[7], vi[6], vi[8], *ri, accu_refresh_devices_busy()};
}

static bool quiet(const struct bus *b)
{
    return !b->control && !b->h_start && b->v_start == 0x03ff0000 &&
           b->h_sync == 3093 && b->v_sync == 525 && b->leap == 0x0c150c15 && !b->busy;
}

static void prepare(uint32_t address)
{
    data_cache_hit_writeback_invalidate((void *)(uintptr_t)(address - 16), 64);
    volatile uint32_t *const line = ram(address);
    for (int word = -4; word < 12; ++word)
        line[word] = seed(address + word * 4);
}

static void install(const struct row *r, uint32_t primer)
{
    uint32_t image[ACCU_paced_wrap_code_BYTES / 4];
    const unsigned bytes = 4 * (utp_end - utp_image);
    memcpy(image, utp_image, bytes);
    const unsigned slot = (r->drained ? utp_drain : utp_short) - utp_image;
    for (unsigned i = UTP_SLOTS - r->stores; i < UTP_SLOTS; ++i)
        image[slot + i] = utp_stores[i];
    const unsigned address = utp_addresses - utp_image;

    const uint32_t uncached = primer | 0x20000000u;
    image[address] = (image[address] & 0xffff0000u) | (uncached >> 16);
    image[address + 1] = (image[address + 1] & 0xffff0000u) | (uncached & 0xffffu);
    accu_install_code(CODE, image, bytes);
}

static void inspect(struct row *r, uint32_t primer, uint32_t witness)
{
    const struct trace *const t = &r->timing;
    if (!(t->ri[1] & BANK) || (t->ri[0] ^ t->ri[1]) != BANK ||
        ((t->ri[1] ^ PACKET.quiet.ri) & ~BANK) || t->ri[1] != t->final_ri ||
        !(t->edge[1] - t->edge[0]) || t->edge[1] - t->edge[0] > 80 ||
        t->gate != t->edge[1] + r->lead || t->train_open - t->gate > 20 ||
        t->witness_end - t->witness_open > 128)
        r->flags |= BAD_PHASE;

    if (r->refresh_only) {
        if (!(t->edge[1] - t->prior_edge) || t->edge[1] - t->prior_edge > 60000 ||
            t->primer_open || t->primer_close || t->primer_word)
            r->flags |= BAD_PHASE;
        if (t->reset_words[0] != seed(witness) || t->reset_words[1])
            r->flags |= BAD_DATA;
    } else {
        const unsigned spacing = t->primer_open - t->train_open;
        if (t->prior_edge || (r->drained ? spacing < UTP_DRAIN_SLOTS / 2 : spacing > 64) ||
            t->primer_close - t->primer_open > 256 || t->witness_open - t->primer_close > 4)
            r->flags |= BAD_PHASE;

        if (t->primer_word != seed(primer) || t->reset_words[0] != seed(UTP_RESET_OTHER) ||
            t->reset_words[1] != seed(UTP_RESET_TRAIN))
            r->flags |= BAD_DATA;
    }
    if (t->witness_word != seed(witness))
        r->flags |= BAD_DATA;
    for (unsigned i = 0; i < UTP_SLOTS; ++i)
        r->backing[i] = ram(UTP_TRAIN)[i];
    for (int i = -4; i < 12; ++i) {
        const bool written = i >= 0 && i < UTP_SLOTS && i >= UTP_SLOTS - (int)r->stores;
        r->errors += ram(UTP_TRAIN)[i] != (written ? UTP_STORE_VALUE : seed(UTP_TRAIN + i * 4));
        r->errors += ram(primer)[i] != seed(primer + i * 4);
    }

    if (r->errors)
        r->flags |= BAD_DATA;
}

static void measure(struct row *r)
{
    const uint32_t primer = primers[r->placement];
    /* A first load at A uses the guard beyond all five store words. */
    const uint32_t witness = r->witness ? primer : UTP_TRAIN + 32;
    const uint32_t *const entry = r->refresh_only ? utp_refresh_only : r->drained ? utp_drain : utp_short;
    const struct plan plan = {witness | 0x20000000u, (uintptr_t)CODE + 4 * (entry - utp_image),
                              r->lead, r->refresh_only};
    install(r, primer);
    prepare(UTP_TRAIN);
    prepare(primer);
    ((sampler *)CODE)(&r->timing, &plan, CODE);
    inspect(r, primer, witness);
}

static int32_t witness_count(const struct row *r)
{
    return (int32_t)(r->timing.witness_end - r->timing.witness_open);
}

/* The posted train can leave requests outstanding. Compare the following primer
 * at a common launch age so the train has had the same opportunity to drain. */
static bool same_aperture(const struct row *a, const struct row *b)
{
    const struct trace *const x = &a->timing, *const y = &b->timing;
    return x->ri[1] == y->ri[1] &&
           x->train_open - x->edge[1] <= y->train_open - y->edge[0] &&
           y->train_open - y->edge[1] <= x->train_open - x->edge[0];
}

static void score(struct accu_result *result, struct packet *p)
{
    /* The brackets include the LW and its dependent use. They
       distinguish the witness rows at matched launch apertures. */
    static const uint8_t short_primer[PLACEMENTS][LENGTHS][2] = {
        {{21, 22}, {25, 26}, {55, 56}},
        {{21, 22}, {30, 31}, {60, 61}},
        {{21, 22}, {29, 30}, {59, 60}},
    };
    static const uint8_t drained_primer[PLACEMENTS][2] = {{17, 18}, {23, 24}, {21, 22}};
    for (unsigned i = 0; i < p->count; ++i) {
        const struct row *const r = &p->rows[i];
        const struct trace *const t = &r->timing;

        if (r->refresh_only) {
            accu_timing_check(result, witness_count(r), 17, 18);
            continue;
        }
        const unsigned length = r->stores == UTP_SLOTS ? 2 : r->stores;
        const uint8_t *const primer = r->drained && r->stores
            ? drained_primer[r->placement] : short_primer[r->placement][length];
        accu_timing_check(result, t->primer_close - t->primer_open, primer[0], primer[1]);
        accu_timing_check(result, t->primer_open - t->train_open, r->drained ? 133 : 4, r->drained ? 135 : 6);

        const bool displaced = r->placement == NEAR || (r->placement == OTHER && r->stores == 0);
        const bool slow = displaced && !r->witness;
        accu_timing_check(result, witness_count(r), slow ? 21 : 17, slow ? 22 : 18);
        if (!r->witness) {
            const struct row *const b = r + (r->visit ? -1 : 1);
            if (same_aperture(r, b))
                accu_timing_check(result, witness_count(r) - witness_count(b), displaced ? 3 : -1, displaced ? 5 : 1);
            else
                p->flags |= BAD_PHASE;
        }
    }
}

static void capture(struct accu_result *result)
{
    struct packet *const p = &PACKET;
    p->elapsed = TICKS_READ() - p->elapsed;
    p->restored = snapshot();
    const struct bus *const a = &p->saved, *const b = &p->restored;
    if (p->count != p->expected || a->control != b->control || a->h_start != b->h_start ||
        a->v_start != b->v_start || a->h_sync != b->h_sync || a->v_sync != b->v_sync || a->leap != b->leap ||
        ((a->ri ^ b->ri) & ~BANK) || b->busy)
        p->flags |= BAD_RESTORE;

    if (result->kind != ACCU_FAULT) {
        accu_exact(result, p->flags, 0);
        if (!p->flags) {
            score(result, p);
            if (p->flags)
                accu_exact(result, p->flags, 0);
            else if (accu_has_timing(result) && accu_outside(result))
                p->flags |= BAD_TIMING;
        }
    }

    accu_probe_capture(ID, p, sizeof *p + p->count * sizeof(struct row));
}

static void run(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    const bool full = accu_test_argument() == FULL;
    const unsigned phase_count = full ? LEADS : 1;

    const unsigned expected = phase_count * VISITS * ARMS;
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(probe_packet), sizeof PACKET + expected * sizeof(struct row));
    struct packet *const p = &PACKET;
    *p = (struct packet){
        .magic = MAGIC, .version = 1, .profile = full, .expected = expected, .stride = sizeof(struct row),
        .elapsed = TICKS_READ(), .code = (uintptr_t)CODE, .train = UTP_TRAIN,
        .primer = {UTP_SAME, UTP_NEAR, UTP_OTHER}, .reset_train = UTP_RESET_TRAIN,
        .reset_other = UTP_RESET_OTHER, .saved = snapshot(),
    };
    accu_probe_save_video();
    accu_on_cleanup(accu_probe_restore_video);
    accu_after_cleanup(capture);

    if (p->saved.busy || 4 * (utp_end - utp_image) > ACCU_paced_wrap_code_BYTES ||
        !accu_probe_quiet_ntsc_video()) {
        p->flags = BAD_SETUP;
        return;
    }
    p->quiet = snapshot();
    if (!quiet(&p->quiet) || !(p->quiet.ri & REFRESH)) {
        p->flags = BAD_SETUP;
        return;
    }
    prepare(UTP_RESET_TRAIN);
    prepare(UTP_RESET_OTHER);

    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned phase = 0; phase < phase_count; ++phase)
            for (unsigned slot = 0; slot < ARMS; ++slot) {
                const unsigned cell = visit ? ARMS - 1 - slot : slot;
                struct row *const r = &p->rows[p->count++];
                *r = (struct row){.visit = visit, .lead = leads[visit ? phase_count - 1 - phase : phase]};
                if (cell < ACTIVE_ARMS) {
                    r->stores = lengths[cell / WITNESSES % LENGTHS];
                    r->drained = cell / (WITNESSES * LENGTHS) % SPACINGS;
                    r->placement = cell / (WITNESSES * LENGTHS * SPACINGS);
                    r->witness = cell % WITNESSES;
                } else {
                    r->refresh_only = 1;
                    r->placement = cell == ACTIVE_ARMS + 2 ? OTHER : NEAR;
                    r->witness = cell != ACTIVE_ARMS;
                }
                measure(r);
                p->flags |= r->flags;
            }
    p->settled = snapshot();

    if (!quiet(&p->settled) || ((p->settled.ri ^ p->quiet.ri) & ~BANK))
        p->flags |= BAD_SETUP;
    accu_exact(result, p->flags, 0);
}

static const struct accu_parameter_range ranges[] = {{FULL, FULL, 1, "Both refresh-relative launch ages"}};
static const struct accu_parameters parameters = {.ranges = ranges, .range_count = 1};
const struct accu_test_meta accu_utp_meta = {.parameters = &parameters};

ACCU_TEST_TABLE(accu_uncached_train_primer_tests) = {
    {ID, "memory.uncached-primer-after-posted-train (Count)", run, .flags = ACCU_TEST_QUIET, .meta = &accu_utp_meta},
    {0},
};

#include "uncached_train_primer_ivw.inc"
