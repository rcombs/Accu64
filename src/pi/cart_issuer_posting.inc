#include "cart_issuer_posting_layout.h"
#include "cart_rom.h"
#include "report.h"
#include "test_overlay.h"

enum {
    CPW_ID = 2471, CPW_MAGIC = 0x43505731, /* CPW1 */
    CPW_FULL = 1, CPW_PHASES = 6, CPW_DEFAULT_PHASES = 2,
    CPW_LENGTHS = 3, CPW_BODIES = CPW_LENGTHS * 2, CPW_ARMS = CPW_BODIES * 4,
    CPW_ROWS = PASSES * CPW_PHASES * CPW_ARMS, CPW_GUARDS = 2, CPW_DATA_WORDS = CPW_WORDS + 2 * CPW_GUARDS,
    CPW_ROM_BASE = 0xb0000000u, CPW_PHYS_ROM = 0x10000000u,
};

struct cpw_work {
    uint32_t target, entry, phase, ri[4], beam[2], count[8], loaded, marker;
};
struct cpw_row {
    uint32_t visit, arm, words, writes, cart, imem, flags, rom_offset;
    uint32_t mi_before, mi_after, pi_before, pi_after;
    struct cpw_work work;
    uint32_t settled[CPW_DATA_WORDS];
};
struct cpw_packet {
    uint32_t magic, version, stride, expected, complete, flags, elapsed, full;
    uint32_t runner, rom_offset, rom_stride, body_bytes, age;
    uint32_t header[ACCU_CART_HEADER_BYTES / 4], timing[8], timing_after[8];
    uint32_t video_saved[14], video_live[14], video_restored[14];
    struct mpt_state before, after;
    uint32_t sp_saved[2][CPW_DATA_WORDS], sp_restored[2][CPW_DATA_WORDS];
    struct accu_cart_identity cart;
    uint32_t cart_timing_qualified;
    struct cpw_row rows[CPW_ROWS];
};

#define CPW_LIVE (*(struct cpw_work *)ACCU_SCRATCH(cop1_zero_live))
#define CPW_REPORT (*(struct cpw_packet *)ACCU_SCRATCH(probe_packet))
#define CPW_TEXT __attribute__((section(".text.accu64.after_scopes.final.8.cart_posting")))

_Static_assert(sizeof CPW_LIVE == CPW_WORK_BYTES && sizeof CPW_LIVE <= ACCU_cop1_zero_live_BYTES &&
               offsetof(struct cpw_work, count) == CPW_COUNT && offsetof(struct cpw_work, loaded) == CPW_LOADED &&
               offsetof(struct cpw_work, marker) == CPW_MARKER && sizeof(struct cpw_row) == 172 &&
               offsetof(struct cpw_packet, rows) == 660 && sizeof CPW_REPORT <= ACCU_probe_packet_BYTES,
               "CPW1 packet and worker layout");
_Static_assert(CPW_CODE == ACCU_SCRATCH_BASE + ACCU_cop1_zero_code_OFFSET &&
               CPW_COPY_OFF + 31 + CPW_BODY_BYTES <= ACCU_cop1_zero_code_BYTES &&
               CPW_ROM_STRIDE >= CPW_BODY_BYTES, "CPW1 disjoint worker and copied body");

extern const uint32_t cpw_runner[], cpw_runner_end[], cpw_blocks[], cpw_blocks_end[];
static const uint8_t cpw_lengths[CPW_LENGTHS] = {1, 5, 8};

static volatile uint32_t *cpw_sink(unsigned imem)
{
    return (void *)(uintptr_t)(imem ? CPW_IMEM : CPW_DMEM);
}

static uint32_t cpw_seed(unsigned word)
{
    return 0xd04a1e83u ^ (0x231u * word);
}

static void cpw_pi_timing(uint32_t timing[8])
{
    const volatile uint32_t *const pi = (void *)0xa4600000;
    for (unsigned i = 0; i < 8; ++i)
        timing[i] = pi[5 + i];
}

static unsigned cpw_inspect(const struct cpw_row *r)
{
    const struct cpw_work *const w = &r->work;
    const uint32_t *const c = w->count;
    const uint32_t half = c[1] - c[0] - 1;
    unsigned bad = 0;
    if (half > 1 || c[2] - c[0] != 4 || (2 * (c[2] % 3) + half) % 6 != w->phase ||
        c[7] - c[2] > 4096 || c[4] - c[3] > 2048 || c[5] - c[4] > 1024 ||
        w->marker != CPW_COOKIE + r->words * 2 + r->writes ||
        w->loaded != (r->writes ? CPW_VALUE : cpw_seed(CPW_GUARDS + CPW_WORDS - 1)) ||
        w->beam[0] > 524 || w->beam[1] > 524 || ((w->beam[0] | w->beam[1]) & 1))
        bad |= BAD_SAMPLE;

    const uint32_t age = c[2] - w->ri[1];
    if ((!w->ri[0] && !w->ri[1]) || (w->ri[2] & 0x30000) != 0x30000 ||
        w->ri[1] - w->ri[0] > 128 || age < VWT_AGE || age > VWT_AGE + 96 || w->ri[2] != w->ri[3])
        bad |= MPT_BAD_RI;
    if (r->mi_before != r->mi_after || r->pi_before != r->pi_after || (r->pi_before & 3))
        bad |= BAD_IRQ;
    for (unsigned i = 0; i < CPW_DATA_WORDS; ++i) {
        const bool written = r->writes && i >= CPW_GUARDS + CPW_WORDS - r->words && i < CPW_GUARDS + CPW_WORDS;
        if (r->settled[i] != (written ? CPW_VALUE : cpw_seed(i)))
            bad |= BAD_SAMPLE;
    }
    return bad;
}

static void cpw_visit(struct cpw_row *r, unsigned phase, uintptr_t entry)
{
    volatile uint32_t *const sink = cpw_sink(r->imem);
    for (unsigned i = 0; i < CPW_DATA_WORDS; ++i)
        (sink - CPW_GUARDS)[i] = cpw_seed(i);
    r->mi_before = *pending;
    r->pi_before = *PI_STATUS;
    CPW_LIVE = (struct cpw_work){.target = (uintptr_t)sink, .entry = entry, .phase = phase};
    ((void (*)(struct cpw_work *))CPW_CODE)(&CPW_LIVE);
    r->work = CPW_LIVE;
    r->mi_after = *pending;
    r->pi_after = *PI_STATUS;

    for (unsigned i = 0; i < CPW_DATA_WORDS; ++i)
        r->settled[i] = (sink - CPW_GUARDS)[i];
    r->flags = cpw_inspect(r);
}

static bool cpw_match(const struct cpw_row *a, const struct cpw_row *b)
{
    const struct cpw_work *const x = &a->work, *const y = &b->work;
    return x->phase == y->phase && x->ri[2] == y->ri[2] &&
           x->count[2] - x->ri[1] <= y->count[2] - y->ri[0] &&
           y->count[2] - y->ri[1] <= x->count[2] - x->ri[0];
}

static bool cpw_known_cart(const struct cpw_packet *p)
{
    /* Qualified only for the pinned SC64 firmware, domain settings and
       page-aligned ROM bodies. Other cartridges retain their raw timing. */
    static const uint32_t dom1[] = {0x40, 0x12, 7, 3};
    return p->cart.signature == 0x53437632u && p->cart.firmware_version == 0x00020014u &&
           p->cart.firmware_revision == 2 && !(p->rom_offset & 0x1ff) &&
           !memcmp(p->timing, dom1, sizeof dom1);
}

enum { CPW_ENTRY_TIME, CPW_ISSUE_TIME, CPW_READ_TIME, CPW_TOTAL_TIME, CPW_WINDOWS };
struct cpw_band { int16_t lo, hi; };

static void cpw_spans(const struct cpw_row *r, int32_t span[CPW_WINDOWS])
{
    const uint32_t *const c = r->work.count;
    span[CPW_ENTRY_TIME] = (int32_t)(c[3] - c[2]);
    span[CPW_ISSUE_TIME] = (int32_t)(c[4] - c[3]);
    span[CPW_READ_TIME] = (int32_t)(c[5] - c[4]);
    span[CPW_TOTAL_TIME] = (int32_t)(c[5] - c[3]);
}

/* Execution from cartridge puts instruction fetches on the bus between stores.
 * Check the effects of the posted words independently of the time taken to issue
 * them. */
static void cpw_check(struct accu_result *result, const int32_t sample[CPW_WINDOWS],
                      const struct cpw_band bands[CPW_WINDOWS])
{
    for (unsigned k = 0; k < CPW_WINDOWS; ++k)
        accu_timing_check(result, sample[k], bands[k].lo, bands[k].hi);
}

/* Count windows from two NTSC SummerCart64 cold calibration boots. */
static const struct cpw_band cpw_cached_absolute[2][CPW_BODIES][CPW_WINDOWS] = {
    {
        {{1, 2}, {1, 1}, {15, 16}, {16, 17}}, {{1, 2}, {1, 1}, {17, 18}, {18, 19}},
        {{1, 2}, {3, 3}, {15, 16}, {18, 19}}, {{1, 2}, {3, 4}, {36, 36}, {39, 40}},
        {{1, 2}, {4, 5}, {15, 16}, {20, 21}}, {{1, 2}, {19, 20}, {36, 36}, {55, 56}},
    }, {
        {{1, 2}, {1, 1}, {15, 16}, {16, 17}}, {{1, 2}, {1, 1}, {20, 21}, {21, 22}},
        {{1, 2}, {3, 3}, {15, 16}, {18, 19}}, {{1, 2}, {3, 4}, {38, 39}, {42, 43}},
        {{1, 2}, {4, 5}, {15, 16}, {20, 21}}, {{1, 2}, {19, 20}, {38, 39}, {57, 58}},
    },
};
static const struct cpw_band cpw_cart_absolute[CPW_BODIES][CPW_WINDOWS] = {
    {{323, 324}, {216, 216}, {337, 338}, {553, 554}},
    {{323, 324}, {218, 218}, {338, 339}, {556, 557}},
    {{323, 324}, {648, 648}, {337, 338}, {985, 986}},
    {{323, 324}, {656, 656}, {338, 339}, {994, 995}},
    {{323, 324}, {972, 972}, {337, 338}, {1309, 1310}},
    {{323, 324}, {984, 985}, {338, 339}, {1323, 1323}},
};
static const struct cpw_band cpw_cached_excess[2][CPW_LENGTHS][CPW_WINDOWS] = {
    {
        {{0, 0}, {0, 0}, {2, 3}, {2, 3}},
        {{0, 0}, {0, 1}, {20, 21}, {21, 22}},
        {{0, 0}, {15, 16}, {20, 21}, {35, 36}},
    }, {
        {{0, 0}, {0, 0}, {4, 5}, {4, 5}},
        {{0, 0}, {0, 1}, {22, 24}, {23, 24}},
        {{0, 0}, {15, 16}, {22, 23}, {37, 38}},
    },
};
static const struct cpw_band cpw_cart_excess[CPW_LENGTHS][CPW_WINDOWS] = {
    {{0, 0}, {2, 2}, {1, 1}, {3, 3}},
    {{0, 0}, {8, 8}, {1, 1}, {9, 9}},
    {{0, 0}, {12, 13}, {0, 2}, {13, 14}},
};

static void cpw_score(struct accu_result *result, struct cpw_packet *p)
{
    const struct cpw_row *cells[PASSES][CPW_PHASES][CPW_ARMS] = {0};
    for (unsigned i = 0; i < p->complete; ++i) {
        const struct cpw_row *const r = &p->rows[i];
        cells[r->visit][r->work.phase][r->arm] = r;
    }
    for (unsigned i = 0; i < p->complete; ++i) {
        const struct cpw_row *const r = &p->rows[i];

        const struct cpw_row *const *const group = cells[r->visit][r->work.phase];
        const unsigned other = r->cart ? r->arm - 2 * CPW_BODIES : r->arm + 2 * CPW_BODIES;
        const struct cpw_row *const sham = group[r->arm & ~1u], *const crossed = group[other];
        const unsigned body = r->arm % CPW_BODIES, length = body / 2;
        const struct cpw_row *const short_nop = group[r->arm - body];
        if (!sham || !crossed || !short_nop || !cpw_match(r, sham) || !cpw_match(r, crossed) ||
            !cpw_match(r, short_nop)) {
            p->flags |= BAD_FIT;
            continue;
        }

        if (r->cart && !p->cart_timing_qualified)
            continue;
        int32_t observed[CPW_WINDOWS];
        cpw_spans(r, observed);
        cpw_check(result, observed, r->cart ? cpw_cart_absolute[body] : cpw_cached_absolute[r->imem][body]);
        if (r->writes) {
            int32_t control[CPW_WINDOWS];
            cpw_spans(sham, control);
            for (unsigned k = 0; k < CPW_WINDOWS; ++k)
                observed[k] -= control[k];
            cpw_check(result, observed, r->cart ? cpw_cart_excess[length] : cpw_cached_excess[r->imem][length]);
        } else {
            const int32_t growth = observed[CPW_ISSUE_TIME] -
                (int32_t)(short_nop->work.count[4] - short_nop->work.count[3]);
            const unsigned slots = r->words - 1;
            accu_timing_check(result, growth, r->cart ? slots * 108 : slots / 2,
                              r->cart ? slots * 108 : (slots + 1) / 2);
        }
    }

    if (p->flags)
        accu_exact(result, p->flags, 0);
}

static void cpw_restore(void)
{
    const struct cpw_packet *const p = &CPW_REPORT;
    for (unsigned bank = 0; bank < 2; ++bank) {
        volatile uint32_t *const sink = cpw_sink(bank) - CPW_GUARDS;
        for (unsigned i = 0; i < CPW_DATA_WORDS; ++i)
            sink[i] = p->sp_saved[bank][i];
    }
    accu_vi_stop_scanout();

    for (unsigned i = 1; i < 14; ++i)
        if (i != 4 && vi[i] != p->video_saved[i])
            vi[i] = p->video_saved[i];
    vi[0] = p->video_saved[0];
    __asm__ volatile("sync" ::: "memory");
}

static void cpw_capture(struct accu_result *result)
{
    struct cpw_packet *const p = &CPW_REPORT;
    p->elapsed = TICKS_READ() - p->elapsed;
    mpt_state(&p->after);
    cpw_pi_timing(p->timing_after);
    if (p->before.pi != p->after.pi || memcmp(p->timing, p->timing_after, sizeof p->timing))
        p->flags |= BAD_RESTORE;
    for (unsigned bank = 0; bank < 2; ++bank) {
        const volatile uint32_t *const sink = cpw_sink(bank) - CPW_GUARDS;

        for (unsigned i = 0; i < CPW_DATA_WORDS; ++i) {
            p->sp_restored[bank][i] = sink[i];
            if (p->sp_restored[bank][i] != p->sp_saved[bank][i])
                p->flags |= BAD_RESTORE;
        }
    }
    for (unsigned i = 0; i < 14; ++i) {
        p->video_restored[i] = vi[i];
        if (i != 4 && p->video_restored[i] != p->video_saved[i])
            p->flags |= BAD_RESTORE;
    }

    if (p->before.mi != p->after.mi || p->before.mask != p->after.mask || p->before.cause != p->after.cause)
        p->flags |= BAD_RESTORE;
    if (result->kind != ACCU_FAULT) {
        accu_exact(result, p->flags, 0);
        if (!p->flags && p->complete == p->expected)
            cpw_score(result, p);
    }
    accu_probe_capture(CPW_ID, p, offsetof(struct cpw_packet, rows) + p->complete * sizeof(struct cpw_row));
}

static bool cpw_rom_matches(uint32_t offset)
{
    for (unsigned block = 0; block < CPW_BODIES; ++block) {
        const unsigned at = block * CPW_ROM_STRIDE;
        const volatile uint32_t *const rom = (void *)(uintptr_t)(CPW_ROM_BASE + offset + at);
        for (unsigned i = 0; i < CPW_BODY_BYTES / 4; ++i)
            if (rom[i] != cpw_blocks[at / 4 + i])
                return false;
    }
    return true;
}

#include "cart_data_store.inc"
#include "cart_vi_store.inc"
#include "cart_sp_turn_gap.inc"
#include "cart_load_odd.inc"

static void CPW_TEXT cart_issuer_posting(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    const unsigned profile = accu_test_argument();
    if (profile == CDS_FORWARD || profile == CDS_REVERSE) {
        cds_run(result, profile);
        return;
    }
    if (profile == CVS_FORWARD || profile == CVS_REVERSE || profile == CWM_FORWARD || profile == CWM_REVERSE) {
        cvs_run(result, profile);
        return;
    }
    if (profile == CGT_FORWARD || profile == CGT_REVERSE || profile == CTP_FORWARD || profile == CTP_REVERSE) {
        cgt_run(result, profile);
        return;
    }
    if (profile >= CLO_FORWARD && profile <= CLO_EDGE_REVERSE) {
        clo_run(result, profile);
        return;
    }
    C0_WRITE_STATUS(C0_STATUS() & ~INTERRUPT_MASK);
    struct cpw_packet *const p = &CPW_REPORT;
    const bool full = profile == CPW_FULL;

    const unsigned phases = full ? CPW_PHASES : CPW_DEFAULT_PHASES;
    const uint32_t cart = accu_overlay_rom_span(cpw_blocks, 4 * (cpw_blocks_end - cpw_blocks));
    *p = (struct cpw_packet){
        .magic = CPW_MAGIC, .version = 2, .stride = sizeof(struct cpw_row), .elapsed = TICKS_READ(),
        .expected = PASSES * CPW_ARMS * phases, .full = full, .runner = CPW_CODE,
        .rom_offset = cart ? cart - CPW_PHYS_ROM : 0, .rom_stride = CPW_ROM_STRIDE, .body_bytes = CPW_BODY_BYTES,
        .age = VWT_AGE,
    };
    const unsigned bytes = 4 * (cpw_runner_end - cpw_runner);

    if (!quiet() || !(*vrc_refresh & VRC_REFRESH_ENABLE) || bytes > CPW_COPY_OFF ||
        !cart || (cart & 15) || !cpw_rom_matches(p->rom_offset)) {
        p->flags = BAD_SETUP;
        accu_exact(result, p->flags, 0);
        accu_probe_capture(CPW_ID, p, offsetof(struct cpw_packet, rows));
        return;
    }
    const volatile uint32_t *const header = (void *)CPW_ROM_BASE;
    for (unsigned i = 0; i < sizeof p->header / sizeof *p->header; ++i)
        p->header[i] = header[i];
    cpw_pi_timing(p->timing);
    p->cart = *accu_boot_cart_identity();
    p->cart_timing_qualified = cpw_known_cart(p);
    mpt_state(&p->before);

    for (unsigned i = 0; i < 14; ++i)
        p->video_saved[i] = vi[i];
    for (unsigned bank = 0; bank < 2; ++bank) {
        const volatile uint32_t *const sink = cpw_sink(bank) - CPW_GUARDS;
        for (unsigned i = 0; i < CPW_DATA_WORDS; ++i)
            p->sp_saved[bank][i] = sink[i];
    }
    accu_on_cleanup(cpw_restore);
    accu_after_cleanup(cpw_capture);
    accu_vi_stop_scanout();

    for (unsigned i = 2; i < 14; ++i)
        if (i != 4)
            vi[i] = i == 10 ? EMPTY : vwt_video[i];
    if (!accu_vi_start_scanout(VWT_PREPARED, 0, EMPTY) || *pending != p->before.mi) {
        p->flags = BAD_SETUP;
        return;
    }
    for (unsigned i = 0; i < 14; ++i)
        p->video_live[i] = vi[i];

    accu_install_code((void *)CPW_CODE, cpw_runner, bytes);
    for (unsigned visit = 0; visit < PASSES; ++visit)
        for (unsigned i = 0; i < CPW_ARMS; ++i) {
            const unsigned arm = visit ? CPW_ARMS - 1 - i : i;
            const unsigned body = arm % CPW_BODIES;
            const bool imem = arm / CPW_BODIES & 1;
            const bool from_cart = arm >= 2 * CPW_BODIES;
            const uint32_t offset = p->rom_offset + body * CPW_ROM_STRIDE;
            const uintptr_t cached = CPW_CODE + CPW_COPY_OFF + (offset & 31);
            accu_install_code((void *)cached, cpw_blocks + body * (CPW_ROM_STRIDE / 4), CPW_BODY_BYTES);
            const uintptr_t entry = from_cart ? CPW_ROM_BASE + offset : cached;
            for (unsigned j = 0; j < phases; ++j) {
                const unsigned phase = (visit ? phases - 1 - j : j) * (CPW_PHASES / phases);
                struct cpw_row *const r = &p->rows[p->complete++];
                *r = (struct cpw_row){.visit = visit, .arm = arm, .words = cpw_lengths[body / 2],
                    .writes = body % 2, .cart = from_cart, .imem = imem, .rom_offset = offset};
                cpw_visit(r, phase, entry);
                p->flags |= r->flags;
            }
        }

    if (!quiet())
        p->flags |= BAD_SETUP;
}

static const struct accu_parameter_range cpw_ranges[] = {
    {CPW_FULL, CPW_FULL, 1, "All six CPU launch phases"},
    {CDS_FORWARD, CDS_REVERSE, 1, "Cartridge data and local store in forward or reverse order"},
    {CVS_FORWARD, CVS_REVERSE, 1, "VI read and immediate local store in forward or reverse order"},
    {CWM_FORWARD, CWM_REVERSE, 1, "VI read and independent store masks in forward or reverse order"},
    {CGT_FORWARD, CGT_REVERSE, 1, "SP store and PI LAT with following read in forward or reverse order"},
    {CTP_FORWARD, CTP_REVERSE, 1, "SP store with zero to four NOPs before a cartridge-issued load"},
    {CLO_FORWARD, CLO_REVERSE, 1, "Odd PI LAT load return, opcode position and integer dependency"},
    {CLO_STORE_FORWARD, CLO_STORE_REVERSE, 1, "Odd PI LAT load return with a preceding IMEM store"},
    {CLO_EDGE_FORWARD, CLO_EDGE_REVERSE, 1, "Cartridge load at a return or PI resumption edge"},
};
static const struct accu_parameters cpw_parameters = {
    .ranges = cpw_ranges, .range_count = sizeof cpw_ranges / sizeof *cpw_ranges,
};
const struct accu_test_meta accu_meta_2471 = {.parameters = &cpw_parameters};

#undef CPW_TEXT
