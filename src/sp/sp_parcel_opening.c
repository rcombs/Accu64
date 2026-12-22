#include "probe_capture.h"
#include "probe_devices.h"
#include "rdp/rdp_test.h"
#include "rdp/rdp_vi.h"
#include "scratch_code.h"

#include <rdk.h>
#include <stddef.h>
#include <string.h>

enum {
    ID = 2412, MAGIC = 0x50435234, /* PCR4 */
    BAD_SETUP = 1, BAD_PHASE = 2, BAD_DMA = 4, BAD_IRQ = 8, BAD_RENDER = 16,
    PRESS_BAD_TAG = 0x1000, FOOTPRINT_RI = 0xa4700010u,
    DPC_IDLE_MASK = 0x772, GUARD = 0x38e7, BG = 0x296b, FAR_Z = 0xfffc,
    VI_CONTROL = 0x13016, H_OPEN = 0x006c02ec, V_WINDOW = 0x002501ff,
};

#define dp dpc
#define mi mi_interrupt
static volatile const uint32_t *const sp = (void *)0xa4040010u, *const ai = (void *)0xa4500000u;
static volatile const uint32_t *const pi = (void *)0xa4600010u, *const si = (void *)0xa4800018u;
static volatile uint32_t *const vi = (void *)0xa4400000u;

static inline void fence(void) { dma_barrier(); }

static bool quiet(void)
{
    return (*sp & 0xd) == 1 && !ai[1] && !(ai[3] & 0xc0000000u) && !((*pi | *si) & 3);
}

static uint32_t hash(const volatile uint32_t *data, unsigned words)
{
    uint32_t hash = 2166136261u;
    for (unsigned i = 0; i < words; ++i)
        hash = (hash ^ data[i]) * 16777619u;
    return hash;
}

#include "rdp/rdp_cache_pressure_common.inc"
#include "rdp/rdp_sustained_rsp_common.inc"
#define SDC_CODE __attribute__((noipa))
#include "rsp/rsp_descriptor_contention_state.inc"
#include "sp_parcel_opening_symbols.h"

struct pcr_edge;
static bool trace_earlier_edges(struct pcr_edge *edges);
/* Observe extra edges after the original primer, well before the PCR3 gate. */
#define PCR_EARLY_TRACE trace_earlier_edges
#include "sp_parcel_refill_common.inc"

enum {
    ORDERS = 4, RELEASES = 3, OPENINGS = 7, ROLES = 3,
    ROWS = ORDERS * RELEASES * (1 + OPENINGS) * ROLES,
    FIRST_SLOTS = 148, STEP_SLOTS = 4, ANCHOR_SLOTS = 160,
    FIRST_EARLY_EDGE = 134, EARLY_EDGES = 20, LAST_EARLY_EDGE = FIRST_EARLY_EDGE + 2 * (EARLY_EDGES - 1),
};

struct opening_row {
    struct pcr_row load;
    uint32_t length;
    struct pcr_edge near[PCR_NEAR_EDGES];
    struct pcr_edge early[EARLY_EDGES];
};

_Static_assert(sizeof(struct opening_row) == 656 &&
               sizeof(struct pcr_packet) + ROWS * sizeof(struct opening_row) + 64 <= ACCU_probe_packet_BYTES &&
               FIRST_SLOTS + STEP_SLOTS * (OPENINGS - 1) <= PCR_SLED_SLOTS,
               "PCR4 rows fit the mailbox and opening cuts fit the original NOP sled");

static bool video(unsigned horizontal)
{
    const uint32_t mode[] = {
        VI_CONTROL, PRESS_SCAN, PRESS_WIDTH, 1023, 0, 0x03e52239,
        525, 3093, 0x0c150c15, 0, V_WINDOW, 0x000e0204, 512, 1024,
    };
    vi[0] = 0;
    for (unsigned i = 1; i < sizeof mode / sizeof *mode; ++i)
        if (i != 4)
            vi[i] = mode[i];

    if (!accu_vi_start_scanout(VI_CONTROL, 0, V_WINDOW))
        return false;
    vi[0] = 0;
    vi[1] = PRESS_SCAN;
    fence();
    return accu_vi_start_scanout(VI_CONTROL, horizontal, V_WINDOW);
}

static bool trace_earlier_edges(struct pcr_edge *edges)
{
    const uint32_t start = TICKS_READ();
    uint32_t prev = UINT32_MAX, prev_lo = start;
    for (unsigned target = FIRST_EARLY_EDGE; target <= LAST_EARLY_EDGE;) {
        uint32_t lo, beam, hi;
        asm volatile("mfc0 %0,$9\n\tlw %1,0(%3)\n\tmfc0 %2,$9"
                     : "=&r"(lo), "=&r"(beam), "=&r"(hi) : "r"(vi + 4) : "memory");
        if ((prev & 0x3fe) == target - 2 && (beam & 0x3fe) == target) {
            *edges++ = (struct pcr_edge){prev, beam, prev_lo, hi};
            target += 2;
        }

        if (hi - start >= PCR_FIELD_LIMIT)
            return false;
        prev = beam;
        prev_lo = lo;
    }
    return true;
}

static void visit_opening(struct opening_row *row, unsigned h_start, unsigned age)
{
    pcr_visit_length(&row->load, h_start, age, PCR_LENGTH, row->near, row->early);
    if (!row->load.flags) {
        const uint32_t line = row->near[1].hi - row->near[0].hi;
        const uint32_t gap = row->near[0].hi - row->early[EARLY_EDGES - 1].hi;
        /* No field rollover between the new witness and the original sampler. */
        if (gap < 4 * line || gap > 6 * line)
            row->load.flags = BAD_PHASE;
    }
}

/* Follow the last parcel of SP traffic through the status samples. The CPU refill
 * can begin near the handoff, before the next poll reports idle. */
static bool check_poll_states(struct accu_result *result, const struct opening_row *rows, unsigned count)
{
    for (unsigned i = 0; i < count; ++i) {
        const struct pcr_row *const r = &rows[i].load;
        if (!r->video || r->arm != PCR_LIVE_MISS)
            continue;
        if (r->phase == 6 && r->busy_polls != 8) {
            accu_exact(result, r->busy_polls, 8);
            return false;
        }

        if (r->phase == 8 && r->slots == FIRST_SLOTS && r->busy_polls != 15) {
            accu_exact(result, r->busy_polls, 15);
            return false;
        }
    }
    return true;
}

static void score(struct accu_result *result, const struct opening_row *rows, unsigned count)
{
    for (unsigned i = 0; i < count; ++i) {
        const struct pcr_row *const r = &rows[i].load;
        const int32_t span = r->clock.load_hi - r->clock.load_lo;
        if (r->arm == PCR_LIVE_WARM) {
            accu_timing_check(result, span, 2, 2);
        } else if (!r->video) {
            if (r->arm == PCR_LIVE_MISS)
                accu_timing_check(result, span, 29, 30);
            else
                accu_timing_check(result, span, 22, 23);
        } else if (r->arm == PCR_LIVE_MISS) {
            /* Report a deadline on the +83 Count LW axis. The long-return
               states share a deadline across the four-slot sled steps. */
            const int32_t normalized = span + ((int32_t)r->slots - ANCHOR_SLOTS) / 2;
            /* The +8 release gate separates the eight-poll deadline
             * from the short branch. At +16 the first sled cut opens
             * inside the fifteen-poll state. Require both by schedule. */
            if (r->phase == 6) {
                accu_timing_check(result, normalized, 52, 54);
            } else if (r->busy_polls == 15) {
                accu_timing_check(result, normalized, 43, 45);
            } else if (r->busy_polls == 8) {
                accu_timing_check(result, normalized, -(ANCHOR_SLOTS / 2), 54);
            }
        }
    }
}

static void run(struct accu_result *result)
{
    static const unsigned roles[] = {PCR_LIVE_WARM, PCR_DRY_MISS, PCR_LIVE_MISS};
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;

    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    struct pcr_packet *const p = (void *)ACCU_SCRATCH(probe_packet);
    struct opening_row *const rows = (void *)p->rows;
    *p = (struct pcr_packet){
        .magic = MAGIC, .version = 1, .expected = ROWS, .stride = sizeof(*rows),
        .closed_slots = RELEASES, .visible_slots = RELEASES * OPENINGS, .arms = ROLES,
        .code = (uintptr_t)ACCU_SCRATCH(cache_pressure_code), .release = pcr_cpu_pc(accu_pcr_release),
        .demand = pcr_cpu_pc(accu_pcr_load), .live = (uintptr_t)&pcr_live,
        .target = SCA_CPU_FIRST, .alias = SCA_CPU_ALIAS, .source = SCA_SOURCE, .length = PCR_LENGTH,
        .local = PCR_LOCAL, .primer = PCR_PRIME, .sp_start = PCR_RSP_START,
        .sp_offer = pcr_sp_pc(accu_pcr_rsp_offer), .sp_break = pcr_sp_pc(accu_pcr_rsp_break),
        .scan = PRESS_SCAN, .dpc = PRESS_COMMAND, .line = PCR_LINE, .release_age = PCR_RELEASE_AGE,
    };

    if (!pcr_prepare(p))
        goto done;
    unsigned previous_display = 2;
    for (unsigned visit = 0; visit < ORDERS; ++visit) {
        const bool reverse = visit & 1;
        for (unsigned group = 0; group < 2; ++group) {
            const unsigned display = reverse ? group : 1 - group;
            const unsigned h_start = display ? H_OPEN : 0;
            if (!pcr_parked() || *sca_mi_mask != SCA_MI_SP ||
                (display != previous_display && !video(h_start))) {
                p->flags |= BAD_SETUP;
                goto done;
            }
            previous_display = display;
            const unsigned openings = display ? OPENINGS : 1;
            const unsigned cases = RELEASES * openings * ROLES;
            for (unsigned i = 0; i < cases; ++i) {
                const unsigned index = reverse ? cases - 1 - i : i;
                const unsigned release = index / (openings * ROLES);
                const unsigned cut = index / ROLES % openings;
                const unsigned age = PCR_RELEASE_AGE + 8 * release;
                if (!i || i % (openings * ROLES) == 0)
                    pcr_set_gate(age);
                struct opening_row *const row = &rows[p->count++];
                *row = (struct opening_row){
                    .load = {.sequence = p->count, .visit = visit, .video = display, .phase = 4 + 2 * release,
                             .slots = display ? FIRST_SLOTS + STEP_SLOTS * cut : ANCHOR_SLOTS,
                             .arm = roles[index % ROLES]},
                    .length = PCR_LENGTH,
                };
                visit_opening(row, h_start, age);
                p->flags |= row->load.flags;
                if (row->load.flags & (BAD_SETUP | SCA_BAD_SP))
                    goto done;
            }
        }
    }

    if (hash(sca_ram(PRESS_SCAN) - 8, PRESS_PIXELS / 2 + 16) != p->scan_hash)
        p->flags |= BAD_RENDER;
done:
    accu_probe_capture(ID, p, offsetof(struct pcr_packet, rows) + p->count * p->stride);
    accu_exact(result, p->flags, 0);
    if (!p->flags) {
        accu_exact(result, p->count, p->expected);
        if (p->count == p->expected && check_poll_states(result, rows, p->count))
            score(result, rows, p->count);
    }
}

ACCU_TEST_TABLE(accu_sp_parcel_opening_tests) = {
    ACCU_ON_DEMAND(ID, "sp.refill-opening-at-final-parcel", run,
                   .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI),
    {0},
};
