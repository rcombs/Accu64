#include "accu64.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdk_sp_clear_layout.h"
#include "rdp/rdp_test.h"
#include "rdram_fixtures.h"
#include "refresh.h"
#include "scratch_code.h"
#include "sp_long_read_layout.h"

#include <mi.h>
#include <stddef.h>
#include <string.h>

enum {
    ID = 2536, MAGIC = 0x52534331, /* RSC1 */
    SHORT_BYTES = 192, WITHIN = 0x4d6108, ACROSS = 0x4d67c8,
    LOADER_FIRST = 0x400408, LOADER_SECOND = 0x3e7008, LOADER_TAIL = 0x3c7008,
    MIB = 1 << 20, LOCAL = 0x1000, RI_AUTO = 0x20000,
    WORKSPACE_ROWS = 56, SPACED = 48,
    BAD_SETUP = 1, BAD_PHASE = 2, BAD_DRAIN = 4, BAD_DATA = 8, BAD_STATE = 16,
    BAD_TIMING = 32,
};

struct span { uint32_t lo, hi; };
struct sample { uint32_t lo, value, hi; };
struct descriptor { uint32_t address, command, value; };
struct work {
    struct descriptor plan[RSC_SLOTS];
    uint32_t phase, reg;
    struct span bank, opening, offer[RSC_SLOTS];
    struct sample last_busy, first_idle;
    uint32_t count, done;
};
struct state {
    struct sample ri;
    uint32_t current, status, mi, vi;
};
struct row {
    uint32_t shape, repeats, live, dwell, pass, error;
    struct work clock;
    struct state before, after;
    uint32_t sp[7], hash, bad_address, bad_value;
};
struct packet {
    uint32_t magic, version, argument, stride, expected, count, flags, origin;
    uint32_t code, offer, full, busy, vi[3], control_time;
    struct row rows[WORKSPACE_ROWS];
};
enum { SHORT_WITHIN, SHORT_ACROSS, BOOT_FIRST, BOOT_SECOND };
struct scenario { uint8_t shape, repeats, dwell; };
struct region { uint32_t first, bytes; };

#define RAW (*(struct packet *)ACCU_SCRATCH(probe_packet))
#define WORK (*(struct work *)(uintptr_t)RSC_WORK)
#define CODE ((void *)(uintptr_t)RSC_CODE)

static const struct scenario matrix[] = {
    {SHORT_WITHIN, 1, 0}, {SHORT_WITHIN, 2, 0}, {SHORT_WITHIN, 4, 0}, {SHORT_WITHIN, 8, 0},
    {SHORT_ACROSS, 1, 0}, {SHORT_ACROSS, 2, 0}, {SHORT_ACROSS, 4, 0}, {SHORT_ACROSS, 8, 0},
    {SHORT_WITHIN, 8, SPACED}, {SHORT_ACROSS, 8, SPACED},
    {BOOT_FIRST, 5, 0}, {BOOT_SECOND, 6, 0},
    {BOOT_FIRST, 5, SPACED}, {BOOT_SECOND, 6, SPACED},
};
static const uint32_t first_sizes[] = {MIB, MIB, MIB, 0xdf000, 0xbf8};
static const uint32_t second_sizes[] = {MIB, MIB, MIB, MIB, 0x10000, 0xff8};
static volatile const uint32_t *const ri = (void *)0xa4700010u;
static volatile const uint32_t *const dpc_reg = (void *)0xa4100000u;
static volatile const uint32_t *const mi = (void *)0xa4300008u;
static volatile const uint32_t *const vi = (void *)0xa4400000u;
static volatile uint32_t *const sp = (void *)0xa4040000u;
static volatile uint32_t *const imem = (void *)0xa4001000u;
extern const uint32_t rsc_image[], rsc_image_end[], rsc_first_offer[], rsc_full_poll[], rsc_busy_poll[];

_Static_assert(sizeof(struct work) == RSC_WORK_BYTES && offsetof(struct work, phase) == RSC_PHASE &&
               offsetof(struct work, bank) == RSC_BANK && offsetof(struct work, opening) == RSC_PHASE_STAMP &&
               offsetof(struct work, offer) == RSC_OFFER && offsetof(struct work, last_busy) == RSC_LAST_BUSY &&
               offsetof(struct work, first_idle) == RSC_FIRST_IDLE && offsetof(struct work, done) == RSC_DONE,
               "RSC1 shared sampler layout");
_Static_assert(RSC_CODE >= ACCU_SCRATCH_BASE && RSC_CODE + RSC_CODE_BYTES <= RSC_WORK &&
               RSC_WORK + sizeof(WORK) <= ACCU_SCRATCH_BASE + ACCU_PROBE_PACKET_OFFSET &&
               sizeof(RAW) <= ACCU_probe_packet_BYTES, "RSC1 fixed scratch placement");
_Static_assert(4 * sizeof matrix / sizeof *matrix <= WORKSPACE_ROWS, "RSC1 full short matrix fits");
_Static_assert(LOADER_FIRST + 0x3dfbf8 + 4 <= ACCU_EXPANSION_FIXTURE_END &&
               LOADER_SECOND + 4 * MIB + 4 <= ACCU_EXPANSION_FIXTURE_END &&
               LOADER_TAIL - 4 >= ACCU_EXPANSION_FIXTURE_BASE &&
               LOADER_TAIL + 0x10ff8 + 4 < LOADER_SECOND - 4 &&
               (WITHIN & 0x7ff) + RSC_SLOTS * SHORT_BYTES < 0x800 &&
               (ACROSS & 0x7ff) + SHORT_BYTES > 0x800, "RSC1 reserved destinations");

static uint32_t image_pc(const uint32_t *label)
{
    return RSC_CODE + (uintptr_t)label - (uintptr_t)rsc_image;
}

static void snapshot(struct state *s)
{
    s->ri.lo = TICKS_READ();
    s->ri.value = *ri;
    s->ri.hi = TICKS_READ();
    s->current = dpc_reg[2];
    s->status = dpc_reg[3];
    s->mi = *mi;
    s->vi = vi[4];
}

static unsigned plan(struct row *r, struct region region[2])
{
    uint32_t address = r->shape == BOOT_FIRST ? LOADER_FIRST :
                       r->shape == BOOT_SECOND ? LOADER_SECOND :
                       r->shape == SHORT_WITHIN ? WITHIN : ACROSS;
    unsigned segment = 0;
    region[0] = (struct region){.first = address};
    for (unsigned i = 0; i < r->repeats; ++i) {
        if (r->shape == BOOT_SECOND && i == 4) {
            address = LOADER_TAIL;
            region[++segment] = (struct region){.first = address};
        }
        /* A full 4096-byte row wraps to the same zeroed IMEM bank. The
           RDK's byte count minus one packs zero SKIP, COUNT and LENGTH. */
        const uint32_t bytes = r->shape == BOOT_FIRST ? first_sizes[i] :
                               r->shape == BOOT_SECOND ? second_sizes[i] : SHORT_BYTES;
        WORK.plan[i] = (struct descriptor){address, bytes - 1, r->live ? bytes - 1 : address};
        address += bytes;
        region[segment].bytes += bytes;
    }
    return segment + 1;
}

static uint32_t old_word(uint32_t address)
{
    return (0x37abd625u ^ (address >> 2) * 0x9e3779b9u) | 1;
}

static bool seed(const struct region *region)
{
    const uint32_t first = region->first - 4;
    const uint32_t bytes = region->bytes + 8;
    uint32_t *const ram = accu_expansion_workspace(first, bytes);
    if (!ram)
        return false;
    for (unsigned i = 0; i < bytes; i += 4)
        ram[i / 4] = old_word(first + i);
    data_cache_hit_writeback_invalidate(ram, bytes);
    return true;
}

static void verify(struct row *r, const struct region *region)
{
    const uint32_t first = region->first - 4;
    const uint32_t bytes = region->bytes + 8;
    const volatile uint32_t *const ram = accu_expansion_workspace(first, bytes);
    for (unsigned i = 0; i < bytes; i += 4) {
        const uint32_t word = ram[i / 4];
        const uint32_t expected = r->live && i && i < bytes - 4 ? 0 : old_word(first + i);
        r->hash = (r->hash ^ word) * 16777619;
        if (word != expected && !(r->error & BAD_DATA)) {
            r->error |= BAD_DATA;
            r->bad_address = first + i;
            r->bad_value = word;
        }
    }
}

static bool elapsed_overlaps(struct span first, struct span last, int32_t min, int32_t max)
{
    return (int32_t)(last.lo - first.hi) <= max && (int32_t)(last.hi - first.lo) >= min;
}

static void score_timing(struct row *r)
{
    const struct work *const w = &r->clock;
    const struct span final = w->offer[r->repeats - 1];
    const struct span idle = {w->first_idle.lo, w->first_idle.hi};
    if (!r->live) {
        if (!elapsed_overlaps(final, idle, 4, 29))
            r->error |= BAD_TIMING;
        return;
    }

    if (!w->last_busy.value)
        r->error |= BAD_TIMING;

    if (r->shape == BOOT_FIRST) {
        if (!elapsed_overlaps(w->offer[0], final, 349000, 352000) ||
            !elapsed_overlaps(final, idle, 101200, 103200))
            r->error |= BAD_TIMING;
    } else if (r->shape == BOOT_SECOND) {
        if (!elapsed_overlaps(w->offer[0], final, 461500, 465000) ||
            !elapsed_overlaps(final, idle, 7350, 8050))
            r->error |= BAD_TIMING;
    } else {
        if (!elapsed_overlaps(final, idle, r->dwell ? 75 : 48, r->dwell ? 103 : 71))
            r->error |= BAD_TIMING;
    }
}

static void measure(struct row *r)
{
    memset(&WORK, 0, sizeof WORK);
    WORK.phase = 3 * r->pass;
    WORK.reg = 0xa4040000u + (r->live ? 12 : 4);
    struct region region[2];
    const unsigned regions = plan(r, region);
    for (unsigned i = 0; i < regions; ++i) {
        if (!seed(&region[i])) {
            r->error = BAD_SETUP;
            return;
        }
    }

    snapshot(&r->before);
    ((void (*)(struct work *, unsigned, unsigned, uint32_t))CODE)(&WORK, r->dwell, r->repeats, RAW.origin);
    snapshot(&r->after);
    for (unsigned i = 0; i < 7; ++i)
        r->sp[i] = sp[i];
    r->clock = WORK;
    if (!WORK.done || WORK.count != r->repeats || WORK.first_idle.value) {
        r->error = BAD_DRAIN;
        return;
    }

    const uint32_t phase_count = WORK.opening.hi - RAW.origin;
    const uint32_t half = WORK.opening.hi - WORK.opening.lo;
    const uint32_t age = WORK.offer[0].lo - WORK.bank.hi;
    const uint32_t phase = 2 * (phase_count % 3) + half - 1;
    if (phase != (r->pass ? 5u : 0u) || half < 1 || half > 2 || WORK.bank.hi - WORK.bank.lo > 64 ||
        age < 205 || age > 221 || phase_count >= 0x80000000u)
        r->error |= BAD_PHASE;

    if (!(r->before.ri.value & RI_AUTO) || !(r->after.ri.value & RI_AUTO) ||
        r->before.current != r->after.current || ((r->before.mi ^ r->after.mi) & ~MI_INTERRUPT_VI) ||
        (r->sp[4] & 0xd) != 1 || r->sp[5] || r->sp[6])
        r->error |= BAD_STATE;

    const struct descriptor *last = &WORK.plan[r->repeats - 1];
    const unsigned bytes = last->command + 1;
    const unsigned local_tail = bytes & 0xfff;
    /* A parked address write need not reach the public DMA cursor. The
       sham must leave BUSY clear and every destination word untouched. */
    if (r->live && ((r->sp[0] & 0x1ff8) != (LOCAL | local_tail) || r->sp[1] != last->address + bytes))
        r->error |= BAD_STATE;
    if (!r->live && WORK.last_busy.value)
        r->error |= BAD_STATE;

    r->hash = 2166136261u;
    for (unsigned i = 0; i < regions; ++i)
        verify(r, &region[i]);
    if (!r->error)
        score_timing(r);
}

static void capture(struct accu_result *result)
{
    (void)result;
    RAW.control_time = TICKS_READ() - RAW.control_time;
    accu_probe_capture(ID, &RAW, offsetof(struct packet, rows) + RAW.count * sizeof *RAW.rows);
}

void accu_rdk_sp_clear(struct accu_result *result, unsigned arg)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }

    const bool reverse = arg == LRP_RDK_CLEAR_REVERSE;
    const bool compact = arg == LRP_RDK_CLEAR_COMPACT;
    const unsigned arms = compact ? 2 : sizeof matrix / sizeof *matrix;
    RAW = (struct packet){
        .magic = MAGIC, .version = 1, .argument = arg, .stride = sizeof(struct row),
        .expected = 4 * arms, .code = RSC_CODE, .offer = image_pc(rsc_first_offer),
        .full = image_pc(rsc_full_poll), .busy = image_pc(rsc_busy_poll), .control_time = TICKS_READ(),
    };
    accu_after_cleanup(capture);

    const size_t code_bytes = (uintptr_t)rsc_image_end - (uintptr_t)rsc_image;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    if (code_bytes > RSC_CODE_BYTES || !(*ri & RI_AUTO) || accu_refresh_devices_busy()) {
        RAW.flags = BAD_SETUP;
        goto finished;
    }
    if (!accu_probe_claim_rdp_sp_video(result)) {
        RAW.flags = BAD_SETUP;
        return;
    }
    if (!accu_probe_quiet_ntsc_video() || !accu_rdp_entry_phase(&RAW.origin)) {
        RAW.flags = BAD_SETUP;
        goto finished;
    }
    RAW.vi[0] = vi[0];
    RAW.vi[1] = vi[9];
    RAW.vi[2] = vi[10];
    if (RAW.vi[0] || RAW.vi[1] || RAW.vi[2] != 0x03ff0000) {
        RAW.flags = BAD_SETUP;
        goto finished;
    }

    for (unsigned i = 0; i < 1024; ++i)
        imem[i] = 0;
    accu_install_code(CODE, rsc_image, code_bytes);
    for (unsigned order = 0; order < 2; ++order) {
        const unsigned pass = order ^ reverse;
        for (unsigned slot = 0; slot < 2 * arms; ++slot) {
            const unsigned arm = pass ? 2 * arms - 1 - slot : slot;
            const struct scenario s = compact ? (struct scenario){.shape = arm / 2, .repeats = 4} : matrix[arm / 2];
            struct row *const r = &RAW.rows[RAW.count++];
            r->shape = s.shape;
            r->repeats = s.repeats;
            r->live = arm & 1;
            r->dwell = s.dwell;
            r->pass = pass;
            measure(r);
            RAW.flags |= r->error;
            if (r->error & (BAD_SETUP | BAD_DRAIN))
                goto finished;
        }
    }
finished:
    accu_exact_scored(result, RAW.flags, BAD_TIMING);
}

