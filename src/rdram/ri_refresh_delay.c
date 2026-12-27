#include "probe_capture.h"
#include "probe_devices.h"
#include "rdp/rdp_test.h"
#include "rdram_fixtures.h"
#include "refresh.h"
#include "refresh_hw.h"
#include "ri_refresh_delay_layout.h"
#include "scratch_code.h"
#include "sp/sp_parcel_refill_layout.h"
#include "test_policy.h"

#include <rdk.h>
#include <stddef.h>

enum {
    ID = 2409, MAGIC = 0x52464431, /* RFD1 */
    RI = 0xa4700000u, VI = 0xa4400000u, SP = 0xa4040000u, MI = 0xa4300000u,
    ENABLE = 0x20000, BANK = 0x10000, BASE = 0x007e3634, MODE_NORMAL = 2,
    CHIP1 = 0xa3f00800u, CHIP2 = 0xa3f01000u, TYPE = 0xb4190010u, MAKER = 0x500,
    ANCHOR = RFD_ANCHOR & 0x1fffffffu, SIBLING = 0x401080, PEER = 0x335080, SOURCE = 0x622840,
    MI_SP = 1, GUARD = 0x697bc355, SENTINEL = 0xc18bae2d,
    PROFILES = 3, VISITS = 2, PREPS = 2, TARGETS = 3, SP_TARGETS = 2,
    BAD_SETUP = 1, BAD_CLOCK = 2, BAD_DATA = 4, BAD_STATE = 8, BAD_MODE = 16, BAD_SP = 32,
};
enum { STOCK, SAME, DIRTY_PLUS, CLEAN_PLUS };
enum { DEMAND, EDGE, LIVE_SP };

static const int16_t ages[] = {-24, 0, 24, 144};
static const unsigned addresses[] = {ANCHOR, SIBLING, PEER};
enum {
    PHASES = sizeof ages / sizeof *ages,
    CPU_ARMS = PHASES * TARGETS * PREPS,
    PER_PROFILE = CPU_ARMS + PREPS + SP_TARGETS * PREPS,
    ROWS = VISITS * PROFILES * PER_PROFILE,
};

struct edge { uint32_t lo, hi, ri; };
struct clock_trace {
    uint32_t target;
    int32_t age;
    uint32_t dirty, release, original, requested, reserved;
    struct edge edge[4], write;
    uint32_t predicted;
    uint32_t prep_lo, prep_hi, primed, status_before, status_after;
    struct edge pre;
    uint32_t release_lo, release_hi, load_lo, load_hi, value, entry_cause;
    uint32_t irq_negative, irq_lo, irq_hi;
    struct edge post;
    uint32_t restored, restore_hi;
};
struct work {
    struct clock_trace trace;
    exception_handler_t previous;
    uint32_t arm_mask, seeded, saved_cpu[TARGETS][3], saved_source[PCR_LENGTH / 4 + 2];
};
struct row {
    uint32_t visit, profile, kind, dirty, address;
    int32_t age;
    uint32_t failed, sampler, error_before, error_after, beam_before, beam_after;
    uint32_t pending, dram, busy_polls, payload_hash;
    struct clock_trace trace;
};
struct ri_state { uint32_t mode, config, select, refresh, error; };
struct chip { uint32_t type, id, select, maker; };
struct packet {
    uint32_t magic, version, parameter, count, expected, stride, flags, tested;
    uint32_t code, program_pc, demand_pc, release_pc, restore_pc, offer_pc, source;
    uint32_t memory, mi_version, vi_control, h_sync, h_start, v_start;
    struct chip chips[2];
    struct ri_state before, after;
    struct row pilot[PROFILES];
    struct row rows[ROWS];
};

#define WORK (*(struct work *)ACCU_SCRATCH(cache_pressure_live))
#define TRACE (*(struct packet *)ACCU_SCRATCH(probe_packet))
#define PC(sym) (RFD_CODE + 4 * ((sym) - rfd_image))
#define RSP_PC(sym) (PCR_RSP_START + 4 * ((sym) - rfd_rsp))

extern const uint32_t rfd_image[], rfd_end[], rfd_write[], rfd_load[], rfd_release[], rfd_restore[];
extern const uint32_t rfd_rsp[], rfd_rsp_end[], rfd_rsp_offer[], rfd_rsp_break[];

_Static_assert(sizeof(struct clock_trace) == RFD_TRACE_BYTES &&
               offsetof(struct clock_trace, edge) == RFD_EDGES &&
               offsetof(struct clock_trace, write) == RFD_OFFER &&
               offsetof(struct clock_trace, predicted) == RFD_PREDICT &&
               offsetof(struct clock_trace, prep_lo) == RFD_PREP &&
               offsetof(struct clock_trace, pre) == RFD_PRE &&
               offsetof(struct clock_trace, release_lo) == RFD_RELEASE &&
               offsetof(struct clock_trace, load_lo) == RFD_LOAD &&
               offsetof(struct clock_trace, irq_negative) == RFD_IRQ &&
               offsetof(struct clock_trace, post) == RFD_POST &&
               offsetof(struct clock_trace, restored) == RFD_RESTORED &&
               sizeof(WORK) <= ACCU_cache_pressure_live_BYTES &&
               sizeof(struct row) == 244 && offsetof(struct packet, rows) == 888 &&
               sizeof(TRACE) + 64 <= ACCU_probe_packet_BYTES, "RI refresh aperture packet and work storage");
_Static_assert(RFD_CODE == ACCU_SCRATCH_BASE + ACCU_cache_pressure_code_OFFSET &&
               RFD_CODE_BYTES <= ACCU_cache_pressure_code_BYTES &&
               ANCHOR - 4 >= ACCU_EXPANSION_FIXTURE_BASE && SIBLING - 4 >= ACCU_EXPANSION_FIXTURE_BASE &&
               PEER - 4 >= ACCU_EXPANSION_CPU_PAGE && PEER + 8 < ACCU_EXPANSION_CPU_PAGE_END &&
               (ANCHOR ^ SIBLING) == 0x100000 && (ANCHOR >> 21) == 2 && (PEER >> 21) == 1 &&
               SOURCE + PCR_LENGTH + 4 < ACCU_EXPANSION_FIXTURE_END &&
               SOURCE % 8 == 0 && (SOURCE & 0x7ff) + PCR_LENGTH < 0x800 &&
               PCR_LOCAL + PCR_LENGTH + 4 <= 0x1000, "RI refresh physical layout");
ACCU_SCRATCH_BEFORE(cache_pressure_code, cache_pressure_live);
ACCU_SCRATCH_BEFORE(cache_pressure_live, probe_packet);

static volatile uint32_t *const ri = (void *)RI, *const mi = (void *)MI, *const sp = (void *)SP;
static volatile const uint32_t *const vi = (void *)VI;
static volatile uint32_t *const dmem = (void *)0xa4000000, *const imem = (void *)0xa4001000;
static volatile uint32_t *const pc = (void *)0xa4080000;

static volatile uint32_t *ram(uint32_t address)
{
    return (void *)(uintptr_t)(0xa0000000u | address);
}

static uint32_t data_word(size_t i)
{
    return 0xdf601bcdu ^ (i * UINT32_C(0x9e3779b9));
}

static struct ri_state state(void)
{
    return (struct ri_state){ri[0], ri[1], ri[3], ri[4], ri[6]};
}

static struct chip chip_at(unsigned address, unsigned mode)
{
    struct chip chip;
    /* Read-only unicast configuration outside the measurement epoch.
     * The same MI read-mode sequence is used by RBS1 and the routing probe. */
    __asm__ volatile(".set push\n\t.set noreorder\n\tsw %[read],0(%[mi])\n\tsync\n\t"
                     "lw %[type],0(%[chip])\n\tlw %[id],4(%[chip])\n\t"
                     "lw %[select],32(%[chip])\n\tlw %[maker],36(%[chip])\n\t"
                     "sw %[restore],0(%[mi])\n\tsync\n\t.set pop"
                     : [type] "=&r"(chip.type), [id] "=&r"(chip.id),
                       [select] "=&r"(chip.select), [maker] "=&r"(chip.maker)
                     : [mi] "r"(mi), [chip] "r"(address), [read] "r"((mode & 0x7f) | 0x2000u),
                       [restore] "r"((mode & 0x7f) | (mode & 0x200 ? 0x2000u : 0x1000u))
                     : "memory");
    return chip;
}

static void restore_refresh(void)
{
    const uint32_t now = ri[4];
    if ((now ^ TRACE.before.refresh) & ~BANK)
        refresh_write(RI + 16, (TRACE.before.refresh & ~BANK) | (now & BANK));
}

static void fault(exception_t *exception)
{
    restore_refresh();
    if (WORK.previous)
        WORK.previous(exception);
}

static void restore(void)
{
    restore_refresh();
    register_exception_handler(WORK.previous);
    accu_probe_restore_sp_video();
    unsigned mask = 0;
    for (unsigned i = 0; i < 6; ++i)
        mask |= (WORK.arm_mask & (1u << i) ? 2u : 1u) << (2 * i);
    mi[3] = mask;

    if (WORK.seeded) {
        for (unsigned t = 0; t < TARGETS; ++t)
            for (unsigned w = 0; w < 3; ++w)
                ram(addresses[t] - 4)[w] = WORK.saved_cpu[t][w];
        for (unsigned w = 0; w < PCR_LENGTH / 4 + 2; ++w)
            ram(SOURCE - 4)[w] = WORK.saved_source[w];
    }
    dma_barrier();
}

static bool state_matches(struct ri_state x)
{
    const struct ri_state b = TRACE.before;
    return x.mode == b.mode && x.config == b.config && x.select == b.select &&
           !((x.refresh ^ b.refresh) & ~BANK) && x.error == b.error;
}

static void capture(struct accu_result *result)
{
    TRACE.after = state();
    if (!state_matches(TRACE.after))
        TRACE.flags |= BAD_STATE;
    if (TRACE.flags && result->kind != ACCU_FAULT)
        accu_exact(result, TRACE.flags, 0);
    accu_probe_capture(ID, &TRACE, offsetof(struct packet, rows) + TRACE.count * sizeof(struct row));
}

static void seed(void)
{
    for (unsigned t = 0; t < TARGETS; ++t) {
        data_cache_hit_writeback_invalidate((void *)(uintptr_t)(0x80000000u | (addresses[t] - 4)), 12);
        for (unsigned w = 0; w < 3; ++w)
            WORK.saved_cpu[t][w] = ram(addresses[t] - 4)[w];
    }
    data_cache_hit_writeback_invalidate((void *)(uintptr_t)(0x80000000u | (SOURCE - 4)), PCR_LENGTH + 8);
    for (unsigned w = 0; w < PCR_LENGTH / 4 + 2; ++w)
        WORK.saved_source[w] = ram(SOURCE - 4)[w];
    WORK.seeded = 1;

    for (unsigned t = 0; t < TARGETS; ++t) {
        volatile uint32_t *const p = ram(addresses[t] - 4);
        p[0] = p[2] = GUARD;
        p[1] = data_word(t);
    }
    ram(SOURCE - 4)[0] = ram(SOURCE)[PCR_LENGTH / 4] = GUARD;
    for (unsigned w = 0; w < PCR_LENGTH / 4; ++w)
        ram(SOURCE)[w] = data_word(w + TARGETS);
    dma_barrier();
}

static bool prepare_rsp(void)
{
    if (accu_refresh_devices_busy() || (mi[2] & MI_SP))
        return false;
    sp[4] = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR |
            SP_WSTATUS_CLEAR_SSTEP | SP_WSTATUS_SET_INTR_BREAK;
    *pc = PCR_RSP_START;
    dmem[(PCR_RSP_SAVED + 16) / 4] = SOURCE;
    dmem[PCR_RSP_POLL_COUNT / 4] = GUARD;

    volatile uint32_t *const local = dmem + PCR_LOCAL / 4;
    local[-1] = local[PCR_LENGTH / 4] = GUARD;
    for (unsigned w = 0; w < PCR_LENGTH / 4; ++w)
        local[w] = SENTINEL;
    dma_barrier();
    return true;
}

/* Check the transfer payload independently of the programmed delay. A missing
 * block would shorten the measured work. */
static bool data_good(struct row *r)
{
    const volatile uint32_t *const local = dmem + PCR_LOCAL / 4;
    bool good = local[-1] == GUARD && local[PCR_LENGTH / 4] == GUARD &&
                ram(SOURCE - 4)[0] == GUARD && ram(SOURCE)[PCR_LENGTH / 4] == GUARD;
    uint32_t hash = 2166136261u;
    for (unsigned w = 0; w < PCR_LENGTH / 4; ++w) {
        const uint32_t value = local[w];
        good &= ram(SOURCE)[w] == data_word(w + TARGETS) &&
                value == (r->kind == LIVE_SP ? data_word(w + TARGETS) : SENTINEL);
        hash = (hash ^ value) * 16777619u;
    }
    r->payload_hash = hash;

    for (unsigned t = 0; t < TARGETS; ++t) {
        const volatile uint32_t *const p = ram(addresses[t] - 4);
        good &= p[0] == GUARD && p[2] == GUARD && p[1] == data_word(t);
    }
    return good;
}

static unsigned requested(unsigned setting, uint32_t original)
{
    if (setting == STOCK)
        return 0;
    if (setting == DIRTY_PLUS)
        return original + (8u << 8);
    if (setting == CLEAN_PLUS)
        return original + 8u;
    return original;
}

static void measure(struct row *r, unsigned index)
{
    r->address = r->kind == EDGE ? 0 : addresses[index];
    r->error_before = ri[6];
    r->beam_before = vi[4];
    if (!prepare_rsp() || !state_matches(state())) {
        r->failed = BAD_SETUP;
        TRACE.flags |= r->failed;
        return;
    }

    const uint32_t original = TRACE.before.refresh & ~BANK;
    WORK.trace = (struct clock_trace){
        .target = r->address ? (uintptr_t)ram(r->address) : 0,
        .age = r->age, .dirty = r->dirty, .release = r->kind == LIVE_SP,
        .original = original, .requested = requested(r->profile, original),
    };
    r->sampler = ((unsigned (*)(struct clock_trace *))RFD_CODE)(&WORK.trace);
    r->trace = WORK.trace;
    if (r->sampler) {
        r->failed = r->sampler == 2 ? BAD_MODE : r->sampler == 3 ? BAD_SP : BAD_CLOCK;
        TRACE.flags |= r->failed;
        return;
    }
    r->error_after = ri[6];
    r->beam_after = vi[4];
    r->pending = mi[2];
    r->dram = sp[1];
    r->busy_polls = dmem[PCR_RSP_POLL_COUNT / 4];

    const uint32_t status = sp[4];
    sp[4] = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR;
    dma_barrier();

    const struct clock_trace *const s = &r->trace;
    const uint32_t expected = s->requested ? s->requested : original;
    if ((s->write.ri & ~BANK) != expected || (s->restored & ~BANK) != original ||
        !(s->post.ri & ENABLE) || !state_matches(state()))
        r->failed |= BAD_MODE;
    if (r->error_before != r->error_after || r->beam_before || r->beam_after)
        r->failed |= BAD_STATE;
    if (s->primed != data_word(0) || (r->address && s->value != data_word(index)) || !data_good(r))
        r->failed |= BAD_DATA;

    if (r->kind == LIVE_SP) {
        if ((r->pending & MI_SP) == 0 || (status & 15) != 3 ||
            r->dram != SOURCE + PCR_LENGTH || sp[0] != PCR_LOCAL + PCR_LENGTH ||
            (sp[2] & 0xfff) != 0xff8 || *pc != RSP_PC(rfd_rsp_break) + 4)
            r->failed |= BAD_SP;
    } else if ((r->pending & MI_SP) || (status & 15) != 1 || r->busy_polls != GUARD) {
        r->failed |= BAD_SP;
    }
    if ((mi[2] & MI_SP) || s->load_hi - s->load_lo >= 512 || s->edge[3].hi - s->write.hi >= 3 * RFD_EDGE_LIMIT ||
        s->edge[0].ri & BANK || !(s->edge[1].ri & BANK) || s->edge[2].ri & BANK || !(s->edge[3].ri & BANK))
        r->failed |= BAD_CLOCK;
    TRACE.flags |= r->failed;
}

static void run(struct accu_result *result)
{
    const unsigned parameter = accu_test_argument();
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000u) {
        accu_skip(result, get_tv_type() != TV_NTSC ? ACCU_SKIP_TV_REGION : ACCU_SKIP_EXPANSION);
        return;
    }
    const unsigned profiles = parameter ? 1 : PROFILES;
    const unsigned cells = profiles * PER_PROFILE;
    TRACE = (struct packet){
        .magic = MAGIC, .version = 1, .parameter = parameter, .expected = VISITS * cells,
        .stride = sizeof(struct row), .code = RFD_CODE, .program_pc = PC(rfd_write),
        .demand_pc = PC(rfd_load), .release_pc = PC(rfd_release), .restore_pc = PC(rfd_restore),
        .offer_pc = RSP_PC(rfd_rsp_offer), .source = SOURCE, .memory = get_memory_size(), .mi_version = mi[1],
        .before = state(),
    };
    accu_after_cleanup(capture);

    if (TRACE.mi_version != 0x02020102u || (TRACE.before.mode & 3) != MODE_NORMAL ||
        (TRACE.before.refresh & ~BANK) != BASE || accu_refresh_devices_busy() || mi[2] & MI_SP) {
        accu_skip(result, ACCU_SKIP_BOOT_DEVICE_STATE);
        return;
    }

    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    TRACE.chips[0] = chip_at(CHIP1, mi[0]);
    TRACE.chips[1] = chip_at(CHIP2, mi[0]);
    for (unsigned i = 0; i < 2; ++i) {
        const struct chip c = TRACE.chips[i];
        if (c.type != TYPE || c.maker != MAKER || c.select != 0) {
            accu_skip(result, ACCU_SKIP_BOOT_DEVICE_STATE);
            return;
        }
    }

    if (TRACE.chips[0].id == TRACE.chips[1].id) {
        accu_skip(result, ACCU_SKIP_BOOT_DEVICE_STATE);
        return;
    }

    WORK.seeded = 0;
    WORK.arm_mask = mi[3];
    if (!accu_probe_claim_sp_video(result))
        return;
    WORK.previous = register_exception_handler(fault);
    accu_on_cleanup(restore);
    if (!accu_probe_quiet_ntsc_video() || 4 * (rfd_end - rfd_image) != RFD_CODE_BYTES ||
        RSP_PC(rfd_rsp_end) >= 4096 || !state_matches(state())) {
        TRACE.flags |= BAD_SETUP;
        return;
    }
    TRACE.vi_control = vi[0];
    TRACE.h_sync = vi[7];
    TRACE.h_start = vi[9];
    TRACE.v_start = vi[10];

    if (TRACE.vi_control || TRACE.h_sync != REFRESH_NTSC_TOTAL || TRACE.h_start) {
        TRACE.flags |= BAD_SETUP;
        return;
    }

    seed();
    mi[3] = 0x556;               /* Only raw MI.SP can raise Cause.IP2. */
    accu_install_code((void *)RFD_CODE, rfd_image, RFD_CODE_BYTES);
    for (unsigned i = 0; i < rfd_rsp_end - rfd_rsp; ++i)
        imem[PCR_RSP_START / 4 + i] = rfd_rsp[i];
    dma_barrier();
    for (unsigned p = 0; p < profiles && !TRACE.flags; ++p) {
        struct row *r = &TRACE.pilot[p];
        *r = (struct row){.profile = parameter ? STOCK : SAME + p, .kind = EDGE, .age = -144};
        measure(r, 0);
        ++TRACE.tested;
    }

    for (unsigned v = 0; v < VISITS && !TRACE.flags; ++v) {
        for (unsigned i = 0; i < cells && !(TRACE.flags & (BAD_SETUP | BAD_MODE | BAD_SP | BAD_CLOCK)); ++i) {
            unsigned n = v ? cells - 1 - i : i;
            struct row *const r = &TRACE.rows[TRACE.count++];
            *r = (struct row){.visit = v, .profile = parameter ? STOCK : SAME + n / PER_PROFILE};
            n %= PER_PROFILE;
            unsigned t = 0;
            r->dirty = n % PREPS;
            if (n < CPU_ARMS) {
                t = n / PREPS % TARGETS;
                r->age = ages[n / (PREPS * TARGETS)];
            } else if (n < CPU_ARMS + PREPS) {
                r->kind = EDGE;
                r->age = -144;
            } else {
                r->kind = LIVE_SP;
                r->age = 24;
                t = (n - CPU_ARMS - PREPS) / PREPS * 2;
            }
            measure(r, t);
        }
    }

    if (TRACE.count != TRACE.expected || TRACE.tested != profiles)
        TRACE.flags |= BAD_SETUP;
    accu_exact(result, TRACE.flags, 0);
}

static const struct accu_parameter_range parameters[] = {{1, 1, 1, "RI control sweep"}};
static const struct accu_parameters parameter_schema = {.ranges = parameters, .range_count = 1};
const struct accu_test_meta accu_meta_ri_control = {.parameters = &parameter_schema};

#include "ri_pending_boundary.inc"

ACCU_TEST_TABLE(accu_ri_refresh_delay_tests) = {
    ACCU_ON_DEMAND(ID, "ri.refresh-programmed-delay", run, .expansion = 1,
                   .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_ri_control),
    {RPN_ID, "ri.refresh-pending-boundary", rpn_run, .expansion = true,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI | ACCU_TEST_IDLE_AI_ENTRY | ACCU_TEST_RCP_PHASE_ENTRY,
     .meta = &accu_meta_reciprocal_scope},
    {0},
};
