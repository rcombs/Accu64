#include "cpu/count_phase.h"
#include "fault.h"
#include "pi_delay_launch_layout.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdp/rdp_vi.h"
#include "rdram_fixtures.h"
#include "refresh.h"
#include "scratch_code.h"
#include "test_policy.h"

#include <rdk.h>
#include <string.h>

enum { ID = 2853, MAGIC = 0x50444c31, VISITS = 2, PHASES = 6 };
enum { STOPPED, BLANK, VIDEOS };
enum { LINE_24, LINE_0, TARGETS };
enum { NO_STORE, HOT, COLD, MODES };
enum { CELLS = VIDEOS * TARGETS * PHASES * MODES, ROWS = VISITS * CELLS };
enum { BAD_SETUP = 1, BAD_EDGE = 2, BAD_TAG = 4, BAD_CLOCK = 8, BAD_IRQ = 16, BAD_DATA = 32, BAD_PAIR = 64 };
enum { DRAM, CART, RD_LEN, WR_LEN, STATUS, DOM1 };
enum { PI_IRQ = 8, MI_PI = 0x10, IP2 = 0x400, RI_BANK = 0x10000, RI_ENABLE = 0x20000,
       VI_CONTROL = 0x13016, EMPTY_V = 0x03ff0000 };

struct bracket { uint32_t lo, hi; };
struct sample {
    uint32_t time[6];
    struct bracket clear, terminal, edge;
    uint32_t gate, ri[2], tags[2], cause_start, cause_end, mi, pi, mi_after, pi_after, cause_after,
             primes[2], seen_clear, done, cursor[2];
};
struct row {
    struct sample sample;
    uint32_t visit, video, target, phase, mode, flags, clocks, video_before, video_after, bank_status;
    int32_t irq_lo, irq_hi;
};
struct packet {
    uint32_t magic, version, id, parameter, count, flags, origin, elapsed, runner, opening,
             branch, slot, target_line, poll, source, dest, bytes, final_pi, final_mask;
    uint32_t domain[4];
    struct row row[ROWS];
};
struct device_save {
    uint32_t mask, dram, cart, domain[4], taglo, taghi;
};

#define LIVE (*(struct sample *)PDL_LIVE)
#define PACKET (*(struct packet *)ACCU_SCRATCH(probe_packet))
#define PI_DEST_DIRTY (0x100u << (PDL_DEST >> 20))

static volatile uint32_t *const vi = (void *)0xa4400000u;
static volatile uint32_t *const pi = (void *)0xa4600000u;
static volatile uint32_t *const mi_mask = (void *)0xa430000cu;
static volatile const uint32_t *const mi = (void *)0xa4300008u;
static volatile const uint32_t *const bank_status = (void *)0xa470001cu;
static const uint32_t domain[] = {0x40, 0x12, 0x07, 0x03};
static struct device_save saved;
static uint32_t expected[PDL_BYTES / 4];
extern const uint32_t pdl_image[], pdl_open[], pdl_branch[], pdl_store[], pdl_target[], pdl_aligned[], pdl_poll[];

_Static_assert(sizeof(struct sample) == 120 && offsetof(struct sample, edge) == PDL_EDGE &&
               offsetof(struct sample, tags) == PDL_TAGS && offsetof(struct sample, cause_after) == PDL_CAUSE_AFTER &&
               offsetof(struct sample, cursor) == PDL_CURSOR && sizeof(struct row) == 168 &&
               offsetof(struct packet, row) == 92 && sizeof PACKET <= ACCU_probe_packet_BYTES,
               "PDL1 live and packet layout");
_Static_assert(PDL_CODE >= ACCU_SCRATCH_BASE && PDL_DUMMY < PDL_LIVE &&
               (PDL_CODE & 0x3fff) + PDL_CODE_BYTES < 0x4000 &&
               (PDL_CODE & 0x1fffffff) < ACCU_BASE_RAM_BYTES && PDL_DEST >= ACCU_BASE_RAM_BYTES &&
               !(PDL_DEST & 0x7ff) && PDL_DEST + 0x804 < ACCU_EXPANSION_FIXTURE_END &&
               !(PDL_CART & 0x1ff) && PDL_BYTES <= 512,
               "PDL1 code and DMA are in disjoint devices and the transfer stays within each page");

static uintptr_t pc(const uint32_t *label)
{
    return PDL_CODE + (uintptr_t)label - (uintptr_t)pdl_image;
}

static uint32_t cause(void)
{
    uint32_t raw;
    __asm__ volatile("mfc0 %0,$13" : "=r"(raw));
    return raw;
}

static volatile uint32_t *ram(uintptr_t address)
{
    return (void *)(address | 0xa0000000u);
}

static bool wait_idle(void)
{
    const uint32_t start = TICKS_READ();
    do {
        if (!(pi[STATUS] & 3))
            return true;
    } while (TICKS_READ() - start < 6000);
    return false;
}

static void restore(void)
{
    if (!wait_idle())
        pi[STATUS] = 1;
    pi[STATUS] = 2;
    pi[DRAM] = saved.dram;
    pi[CART] = saved.cart;
    for (unsigned i = 0; i < 4; ++i)
        pi[DOM1 + i] = saved.domain[i];
    accu_probe_restore_video();
    uint32_t mask = 0;
    for (unsigned i = 0; i < 6; ++i)
        mask |= ((saved.mask & (1u << i)) ? 2u : 1u) << (2 * i);
    *mi_mask = mask;
    __asm__ volatile("mtc0 %0,$28; mtc0 %1,$29; nop; nop; sync"
                     :: "r"(saved.taglo), "r"(saved.taghi) : "memory");
    PACKET.final_pi = pi[STATUS];
    PACKET.final_mask = *mi_mask;
    if ((PACKET.final_pi & 15) || PACKET.final_mask != saved.mask)
        PACKET.flags |= BAD_SETUP;
    for (unsigned i = 0; i < 4; ++i)
        if (pi[DOM1 + i] != saved.domain[i])
            PACKET.flags |= BAD_SETUP;
}

static bool begin(struct packet *p)
{
    if (accu_refresh_devices_busy() || (pi[STATUS] & 15) || (*mi & MI_PI) ||
        !accu_guard_rcp_origin(&p->origin))
        return false;
    C0_WRITE_STATUS(C0_STATUS() & ~0xff01u);
    accu_probe_save_video();
    saved = (struct device_save){.mask = *mi_mask, .dram = pi[DRAM], .cart = pi[CART]};
    __asm__ volatile("mfc0 %0,$28; mfc0 %1,$29" : "=r"(saved.taglo), "=r"(saved.taghi));
    for (unsigned i = 0; i < 4; ++i)
        saved.domain[i] = pi[DOM1 + i];
    accu_on_cleanup(restore);
    *mi_mask = 0x655; /* Set PI, clear the five other sources. */
    for (unsigned i = 0; i < 4; ++i) {
        pi[DOM1 + i] = domain[i];
        p->domain[i] = pi[DOM1 + i];
        if (p->domain[i] != domain[i])
            return false;
    }
    for (unsigned i = 0; i < PDL_BYTES / 4; ++i)
        expected[i] = ram(PDL_CART)[i];
    return expected[0] == 0x80371240u && *mi_mask == MI_PI && !(cause() & IP2);
}

static bool set_video(unsigned video)
{
    accu_probe_park_ntsc_video();
    if (!accu_vi_start_scanout(VI_CONTROL, 0, EMPTY_V))
        return false;
    if (video == STOPPED)
        accu_vi_stop_scanout();
    return vi[0] == (video == BLANK ? VI_CONTROL : 0) && !vi[9] && vi[10] == EMPTY_V;
}

static void install(unsigned target, unsigned mode)
{
    const uintptr_t entry = pc(pdl_target) + (target == LINE_24 ? 24 : 0);
    const uint32_t redirect[] = {0x08000000u | ((entry >> 2) & 0x03ffffffu),
                                 mode == NO_STORE ? 0 : *pdl_store};
    accu_install_code((void *)PDL_CODE, pdl_image, PDL_CODE_BYTES);
    if (target == LINE_0)
        accu_install_code((void *)pc(pdl_target), pdl_aligned, 64);
    accu_install_code((void *)pc(pdl_branch), redirect, sizeof redirect);
}

static void prepare(struct row *r)
{
    data_cache_hit_writeback_invalidate((void *)(0x80000000u | (PDL_DEST - 16)), PDL_BYTES + 32);
    volatile uint32_t *const dest = ram(PDL_DEST);
    for (int i = -4; i < PDL_BYTES / 4 + 4; ++i)
        dest[i] = PDL_FILL;
    /* Displace the seed's dirty row before the worker's late clean prime. */
    (void)*ram(PDL_DEST + 0x800);
    r->bank_status = *bank_status;
    pi[DRAM] = PDL_DEST;
    pi[CART] = PDL_CART;
    __asm__ volatile("sync" ::: "memory");
}

static unsigned check(struct row *r, uint32_t origin)
{
    const struct sample *const s = &r->sample;
    const bool posted = r->mode != NO_STORE;
    const uint32_t opening = s->time[2], half = s->time[1] - s->time[0] - 1;
    const uint32_t launch_age = opening - s->gate;
    unsigned flags = 0;
    if (s->done != PDL_MARKER || s->edge.hi - s->edge.lo == 0 || s->edge.hi - s->edge.lo > 96 ||
        s->gate != s->edge.hi + PDL_AGE || launch_age > 64 ||
        (s->ri[0] & (RI_BANK | RI_ENABLE)) != (RI_BANK | RI_ENABLE) || s->ri[0] != s->ri[1] ||
        s->terminal.hi - s->edge.lo >= 2700)
        flags |= BAD_EDGE;
    if (!accu_count_phase_cycles(s->time, &r->clocks) ||
        2 * ((opening - origin) % 3) + half != r->phase)
        flags |= BAD_CLOCK;
    const uint32_t tag = ((pc(pdl_target) & 0x1ffff000u) >> 4) | 0x80;
    if ((r->mode == COLD ? s->tags[0] & 0xc0 : (s->tags[0] & 0xffffffc0u) ^ tag) ||
        (s->tags[1] & 0xffffffc0u) != tag)
        flags |= BAD_TAG;
    if (s->cause_start & IP2 || !s->seen_clear || !!(s->cause_end & IP2) != posted ||
        !!(s->mi & MI_PI) != posted || (s->pi & 15) != (posted ? PI_IRQ : 0) ||
        (s->mi_after & MI_PI) || (s->pi_after & 15) || (s->cause_after & IP2))
        flags |= BAD_IRQ;
    if (s->primes[0] != pdl_image[0] || s->primes[1] != PDL_FILL || (r->bank_status & PI_DEST_DIRTY))
        flags |= BAD_SETUP;
    if (r->video_before != r->video_after || r->video_before != (r->video == BLANK ? VI_CONTROL : 0))
        flags |= BAD_SETUP;
    for (int i = -4; i < PDL_BYTES / 4 + 4; ++i)
        if (ram(PDL_DEST)[i] != (posted && i >= 0 && i < PDL_BYTES / 4 ? expected[i] : PDL_FILL))
            flags |= BAD_DATA;
    if (s->clear.hi - s->clear.lo > 8 || s->terminal.hi - s->terminal.lo > 8 ||
        s->clear.lo - s->time[3] > PDL_WAIT + 8 ||
        s->terminal.hi - s->clear.lo > 24 ||
        (posted ? s->terminal.hi - opening >= PDL_WAIT : s->terminal.hi - opening < PDL_WAIT))
        flags |= BAD_CLOCK;
    /* Before the clear read through after the pending read, including the
       unresolved half of the upper Count. Use CPU clocks for both grades. */
    if (posted && !(flags & BAD_CLOCK)) {
        r->irq_lo = 2 * (int32_t)(s->clear.lo - opening) - (int32_t)half;
        r->irq_hi = 2 * (int32_t)(s->terminal.hi - opening) + 1 - (int32_t)half;
    }
    return flags;
}

static bool match_openings(const struct packet *p)
{
    for (unsigned i = 0; i < p->count; i += MODES) {
        uint32_t lo = 0, hi = UINT32_MAX;
        for (unsigned j = 0; j < MODES; ++j) {
            const struct sample *const s = &p->row[i + j].sample;
            const uint32_t earliest = s->time[2] - s->edge.hi;
            const uint32_t latest = s->time[2] - s->edge.lo;
            if (earliest > lo)
                lo = earliest;
            if (latest < hi)
                hi = latest;
        }
        if (lo > hi)
            return false;
    }
    return true;
}

static void score(struct accu_result *result, const struct packet *p)
{
    static const int32_t cold_entry[PHASES] = {50, 51, 50, 50, 51, 50};
    static const int32_t hot_irq[PHASES] = {2382, 2381, 2382, 2381, 2382, 2381};
    static const int32_t cold_irq[PHASES] = {2424, 2425, 2424, 2425, 2426, 2425};
    for (unsigned i = 0; i < p->count; i += MODES) {
        const struct row *const group = &p->row[i];
        const struct row *const no_store = group + (group->visit ? COLD : NO_STORE);
        const struct row *const hot = group + HOT;
        const struct row *const cold = group + (group->visit ? NO_STORE : COLD);
        const unsigned phase = hot->phase;
        const int32_t refill = cold_entry[phase] - 7;
        accu_timing_check(result, no_store->clocks, 7, 7);
        accu_timing_check(result, hot->clocks, 7, 7);
        accu_timing_check(result, cold->clocks, cold_entry[phase], cold_entry[phase]);
        accu_timing_check(result, (int32_t)cold->clocks - (int32_t)hot->clocks, refill, refill);
        accu_timing_overlaps(hot->irq_lo, hot->irq_hi, hot_irq[phase], hot_irq[phase] + 15);
        accu_timing_overlaps(cold->irq_lo, cold->irq_hi, cold_irq[phase], cold_irq[phase] + 15);
        const int32_t lower = cold->irq_lo - hot->irq_hi;
        const int32_t upper = cold->irq_hi - hot->irq_lo;
        /* The signed completion bracket excludes a small or zero shift
           and must admit a shift as large as the observed target refill. */
        accu_timing_at_least(lower, 20);
        accu_timing_overlaps(lower, upper, refill, refill);
    }
}

static void capture(struct accu_result *result)
{
    struct packet *const p = &PACKET;
    p->elapsed = TICKS_READ() - p->elapsed;
    if (p->count != ROWS)
        p->flags |= BAD_SETUP;
    if (!p->flags && !match_openings(p))
        p->flags |= BAD_PAIR;
    if (result->kind != ACCU_FAULT) {
        accu_exact(result, p->flags, 0);
        if (!p->flags)
            score(result, p);
    }
    accu_probe_capture(ID, p, offsetof(struct packet, row) + p->count * sizeof(struct row));
}

/* Compare first-target and absolute PI completion times with the same delay
   slot offer. CPU interrupt delivery stays masked through acknowledgment. */
static void pi_delay_launch(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    if (!accu_expansion_workspace(PDL_DEST - 16, 0x814)) {
        accu_skip(result, ACCU_SKIP_EXPANSION);
        return;
    }
    struct packet *const p = &PACKET;
    *p = (struct packet){.magic = MAGIC, .version = 1, .id = ID, .parameter = accu_test_argument(),
                         .elapsed = TICKS_READ(), .runner = PDL_CODE, .opening = pc(pdl_open),
                         .branch = pc(pdl_branch), .slot = pc(pdl_store), .target_line = pc(pdl_target),
                         .poll = pc(pdl_poll), .source = PDL_CART, .dest = PDL_DEST, .bytes = PDL_BYTES};
    accu_after_cleanup(capture);
    if (!begin(p)) {
        p->flags = BAD_SETUP;
        return;
    }
    unsigned active_video = VIDEOS;
    for (unsigned pass = 0; pass < VISITS; ++pass) {
        const unsigned visit = pass ^ !!p->parameter;
        for (unsigned i = 0; i < CELLS; ++i) {
            const unsigned cell = visit ? CELLS - 1 - i : i;
            struct row *const r = &p->row[p->count++];
            *r = (struct row){.visit = visit, .video = cell / (TARGETS * PHASES * MODES),
                              .target = cell / (PHASES * MODES) % TARGETS,
                              .phase = cell / MODES % PHASES, .mode = cell % MODES};
            if (r->video != active_video) {
                if (!set_video(r->video)) {
                    p->flags |= BAD_SETUP;
                    return;
                }
                active_video = r->video;
            }
            install(r->target, r->mode);
            prepare(r);
            r->video_before = vi[0];
            LIVE = (struct sample){0};
            typedef void (*runner)(struct sample *, uint32_t, uintptr_t, unsigned);
            ((runner)PDL_CODE)(&LIVE, p->origin, r->mode == COLD ? pc(pdl_target) : PDL_DUMMY, r->phase);
            r->sample = LIVE;
            r->video_after = vi[0];
            r->flags = check(r, p->origin);
            p->flags |= r->flags;
            if (r->flags & (BAD_EDGE | BAD_IRQ))
                return;
        }
    }
    if (accu_refresh_devices_busy())
        p->flags |= BAD_SETUP;
}

static const struct accu_parameter_range ranges[] = {{1, 1, 1, "Reverse then forward PI delay-slot visits"}};
static const struct accu_parameters parameters = {.ranges = ranges, .range_count = 1};
const struct accu_test_meta accu_meta_2853 = {.parameters = &parameters};

ACCU_TEST_TABLE(accu_pi_delay_launch_tests) = {
    {ID, "pi.delay-slot-launch-cold-target (CPU clocks)", pi_delay_launch, .expansion = true,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI | ACCU_TEST_RCP_PHASE_ENTRY, .meta = &accu_meta_2853},
    {0},
};
