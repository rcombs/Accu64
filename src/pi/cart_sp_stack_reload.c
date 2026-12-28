#include "cart_sp_stack_reload_layout.h"

#include "accu64.h"
#include "cpu/count_phase.h"
#include "cpu/semantic.h"
#include "fault.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdp/rdp_test.h"
#include "refresh.h"
#include "report.h"
#include "rdram_fixtures.h"
#include "scratch_code.h"
#include "test_overlay.h"

#include <rdk.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

enum {
    MAGIC = 0x43534a31, /* CSJ1 */
    PHASES = 6, COMPACT_PHASES = 2, REGS = 4, GUARDS = 2, WORDS = REGS + 2 * GUARDS,
};
enum { SOURCE_DMEM, SOURCE_IMEM, STORE_SINK, SP_STUB, WINDOWS };
enum { LOAD_SHAM, LOAD_ONE, LOAD_FOUR, LOAD_FORMS, TAIL_SHAM = 6, TAIL_LOAD,
       USE_INDEPENDENT, USE_DEPENDENT, VARIANTS };
enum { MAIN_CASES = 24, TAIL_CASES = 2, CASES = MAIN_CASES + TAIL_CASES + 2,
       ROWS = CASES * PHASES, TLB_INDEX = 31, VI_HSYNC = 3093, VI_EMPTY = 0x03ff0000 };
enum { BAD_SETUP = 1, BAD_BANK = 2, BAD_STAMP = 4, BAD_DATA = 8, BAD_IRQ = 16,
       BAD_RESTORE = 32, BAD_MATCH = 64 };

struct work {
    uint32_t entry, target, source, origin, phase, expected[REGS];
    uint32_t stamps[6], taps[3], edge[2], ri[2], after, reads[REGS], marker;
};
struct csj_case {
    unsigned variant, source, loads, stores, phase;
    bool to_sp, direct, target_word;
};
struct row {
    uint32_t cell, flags, clocks, beam[2], mi[2], pi[2], sp[2], settled[WORDS];
    struct work w;
};
struct packet {
    uint32_t magic, version, profile, expected, complete, flags, stride;
    uint32_t origin, rom, bias, alias, qualified, mapped, pi_set, video[4];
    struct accu_cart_identity identity;
    uint32_t timing[3][8], saved_words[WINDOWS][WORDS];
    struct row rows[ROWS];
};
struct saved_tlb {
    struct semantic_tlb_entry regs, slot;
};

#define LIVE (*(struct work *)ACCU_SCRATCH(cop1_zero_live))
#define SAVE (*(struct saved_tlb *)(ACCU_SCRATCH(cop1_zero_live) + CSJ_WORK_BYTES))
#define PACKET (*(struct packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof LIVE == CSJ_WORK_BYTES && offsetof(struct work, expected) == CSJ_EXPECTED &&
               offsetof(struct work, stamps) == CSJ_STAMPS && offsetof(struct work, taps) == CSJ_TAPS &&
               offsetof(struct work, edge) == CSJ_EDGE && offsetof(struct work, marker) == CSJ_MARKER &&
               CSJ_WORK_BYTES % _Alignof(struct saved_tlb) == 0 &&
               sizeof LIVE + sizeof SAVE <= ACCU_cop1_zero_live_BYTES &&
               offsetof(struct packet, rows) == 316 && sizeof(struct row) == 188 &&
               sizeof PACKET <= ACCU_probe_packet_BYTES, "CSJ1 scratch and packet layout");
_Static_assert(CDS_CODE == ACCU_SCRATCH_BASE + ACCU_cop1_zero_code_OFFSET &&
               CSJ_STUB + CSJ_STUB_BYTES <= CSJ_COPY && CSJ_COPY * CDS_COPIES <= CSJ_STRIDE &&
               CSJ_COPY % 32 == 16 && !(CSJ_STRIDE % CDS_PAGE), "CSJ1 fixed cartridge entries");

extern const uint32_t csj_runner[], csj_runner_end[], csj_blocks[], csj_blocks_end[];
extern const uint32_t csj_sp_stub[], csj_sp_stub_end[];
static volatile uint32_t *const pi = (void *)0xa4600000;
static const volatile uint32_t *const vi = (void *)0xa4400000;
static const volatile uint32_t *const mi = (void *)0xa4300008;
static const volatile uint32_t *const sp = (void *)0xa4040010;
static const uint32_t dom1[] = {0x40, 0x12, 7, 3};
static const uint32_t window_base[] = {
    [SOURCE_DMEM] = CSJ_DMEM_SOURCE - 4 * (GUARDS + REGS - 1),
    [SOURCE_IMEM] = CSJ_IMEM_SOURCE - 4 * (GUARDS + REGS - 1),
    [STORE_SINK] = CSJ_IMEM_SINK - 4 * (GUARDS + REGS - 1),
    [SP_STUB] = CSJ_SP_TARGET - 4 * GUARDS,
};

static unsigned phase_count(unsigned profile)
{
    return profile == CSJ_COMPACT ? COMPACT_PHASES : PHASES;
}

static struct csj_case describe(unsigned cell, unsigned phases)
{
    const unsigned arm = cell / phases;
    const unsigned phase = cell % phases * (PHASES / phases);
    if (arm >= MAIN_CASES) {
        const unsigned special = arm - MAIN_CASES;
        const bool tail = special < TAIL_CASES;
        return (struct csj_case){
            .variant = TAIL_SHAM + special, .loads = tail ? 4 * special : 1,
            .stores = tail ? 4 : 0, .phase = phase, .to_sp = true,
            .direct = tail, .target_word = true,
        };
    }
    const unsigned load = arm % LOAD_FORMS;
    const unsigned store = arm / LOAD_FORMS % 2;
    return (struct csj_case){
        .variant = store * LOAD_FORMS + load, .source = arm / (2 * LOAD_FORMS) % 2,
        .loads = load == LOAD_FOUR ? REGS : load, .stores = store, .phase = phase,
        .to_sp = arm >= MAIN_CASES / 2,
    };
}

static volatile uint32_t *window(unsigned index)
{
    return (void *)(uintptr_t)window_base[index];
}

static uint32_t seed(unsigned index, unsigned word)
{
    return 0x5d28a361u ^ (index * 0x1020201u) ^ (word * 0x319u);
}

static void pi_timing(uint32_t timing[8])
{
    for (unsigned i = 0; i < 8; ++i)
        timing[i] = pi[5 + i];
}

static struct semantic_tlb_entry tlb_regs(void)
{
    struct semantic_tlb_entry e;
    __asm__ volatile("dmfc0 %0,$10; mfc0 %1,$2; mfc0 %2,$3; mfc0 %3,$5; mfc0 %4,$0"
                     : "=r"(e.hi), "=r"(e.lo0), "=r"(e.lo1), "=r"(e.mask), "=r"(e.index));
    return e;
}

static bool claim_alias(void)
{
    if (C0_WIRED() > TLB_INDEX)
        return false;
    SAVE.regs = tlb_regs();
    /* Check even invalid entries for duplicate virtual pages before TLBWI. */
    for (unsigned i = 0; i < TLB_INDEX; ++i) {
        const struct semantic_tlb_entry e = semantic_tlb_read(i);
        const uint64_t mask = ~((uint64_t)e.mask | 0x1fffu);
        if ((e.hi & mask) == (CDS_VIRTUAL & mask)) {
            semantic_tlb_regs(SAVE.regs);
            return false;
        }
    }
    SAVE.slot = semantic_tlb_read(TLB_INDEX);
    semantic_tlb_regs(SAVE.regs);
    return true;
}

static bool map_alias(unsigned phys)
{
    const uint32_t pfn = (phys & ~(CSJ_STRIDE - 1u)) >> 6;
    /* VR4300 UM §6.3.8. A global read-only uncached even page uses the
       same physical PI request as direct KSEG1. The odd page is invalid. */
    const struct semantic_tlb_entry e = {
        .hi = CDS_VIRTUAL, .lo0 = pfn | 0x13, .lo1 = 1, .index = TLB_INDEX,
    };
    semantic_tlb_write(e);
    const struct semantic_tlb_entry read = semantic_tlb_read(TLB_INDEX);
    return read.hi == e.hi && read.lo0 == e.lo0 && read.lo1 == e.lo1 && !read.mask;
}

static bool cart_entries(struct packet *p)
{
    const unsigned span = 4 * (csj_blocks_end - csj_blocks);
    const unsigned physical = accu_overlay_rom_span(csj_blocks, span);
    if (!physical || (physical & 15) || span != VARIANTS * CSJ_STRIDE)
        return false;
    /* Pick one of the odd-16-spaced copies to anchor all bodies at the
       same PI page offset. A whole virtual-page stride preserves the alias. */
    while (p->bias < CSJ_COPY * CDS_COPIES && ((physical + p->bias) & (CDS_PAGE - 1)))
        p->bias += CSJ_COPY;
    if (p->bias == CSJ_COPY * CDS_COPIES)
        return false;
    p->rom = physical + p->bias;
    p->alias = CDS_VIRTUAL + (p->rom & (CSJ_STRIDE - 1));
    for (unsigned i = 0; i < VARIANTS; ++i) {
        const unsigned offset = i * CSJ_STRIDE;
        const volatile uint32_t *const cart = (void *)(uintptr_t)(p->rom + offset + 0xa0000000u);
        for (unsigned word = 0; word < CSJ_COPY / 4; ++word)
            if (cart[word] != csj_blocks[(p->bias + offset) / 4 + word])
                return false;
    }
    return true;
}

static uint32_t source_word(unsigned word, bool target_word)
{
    return target_word && word == GUARDS + REGS - 1 ? CSJ_SP_TARGET : seed(SOURCE_DMEM, word);
}

static uint32_t stub_word(unsigned word)
{
    return word >= GUARDS && word < GUARDS + CSJ_STUB_BYTES / 4 ?
           csj_sp_stub[word - GUARDS] : seed(SP_STUB, word);
}

static bool stub_matches(void)
{
    for (unsigned i = 0; i < WORDS; ++i)
        if (window(SP_STUB)[i] != stub_word(i))
            return false;
    return true;
}

static bool sources_match(bool target_word)
{
    for (unsigned site = SOURCE_DMEM; site <= SOURCE_IMEM; ++site)
        for (unsigned i = 0; i < WORDS; ++i)
            if (window(site)[i] != source_word(i, target_word))
                return false;
    return true;
}

static unsigned inspect(const struct packet *p, struct row *r, struct csj_case c)
{
    const struct work *w = &r->w;
    const uint32_t *s = w->stamps;
    const uint32_t half = s[1] - s[0] - 1, age = s[2] - w->edge[1];
    if (!accu_count_phase_cycles(s, &r->clocks) || 2 * ((s[2] - p->origin) % 3) + half != c.phase ||
        w->edge[1] - w->edge[0] > 128 || age < CDS_AGE || age > CDS_AGE + 128 ||
        (w->ri[0] & 0x30000) != 0x30000 || w->ri[0] != w->ri[1] ||
        w->after - w->edge[0] >= CDS_QUIET_LIMIT || w->after - s[5] > 128)
        return BAD_BANK;
    if (w->taps[0] - s[2] > 512 || w->taps[1] - w->taps[0] > 2048 ||
        w->taps[2] - w->taps[1] > 2048 || s[3] - w->taps[2] > 512 || w->marker != CSJ_DELAY)
        return BAD_STAMP;
    if (r->mi[0] != r->mi[1] || r->pi[0] != r->pi[1] || (r->pi[0] & 15) ||
        r->sp[0] != r->sp[1] || (r->sp[0] & 13) != 1)
        return BAD_IRQ;
    if (memcmp(w->reads, w->expected, sizeof w->reads) || !sources_match(c.target_word))
        return BAD_DATA;
    for (unsigned i = 0; i < WORDS; ++i) {
        const bool written = i >= GUARDS + REGS - c.stores && i < GUARDS + REGS;
        if (r->settled[i] != (written ? w->expected[1] : seed(STORE_SINK, i)))
            return BAD_DATA;
    }
    return 0;
}

static void measure(const struct packet *p, struct row *r, struct csj_case c, unsigned entry)
{
    for (unsigned i = 0; i < WORDS; ++i) {
        window(SOURCE_DMEM)[i] = source_word(i, c.target_word);
        window(SOURCE_IMEM)[i] = source_word(i, c.target_word);
        window(STORE_SINK)[i] = seed(STORE_SINK, i);
    }
    __asm__ volatile("sync" ::: "memory");
    if (!sources_match(c.target_word)) {
        r->flags = BAD_DATA;
        return;
    }
    /* Prime the same warm instruction translation for both redirect targets
       before acquiring BANK. Both targets execute the same three opcodes. */
    ((void (*)(void))(uintptr_t)(entry + CSJ_STUB))();
    ((void (*)(void))(uintptr_t)CSJ_SP_TARGET)();
    r->beam[0] = vi[4];
    r->mi[0] = *mi;
    r->pi[0] = pi[4];
    r->sp[0] = *sp;
    LIVE = (struct work){
        .entry = entry, .target = c.to_sp ? CSJ_SP_TARGET : entry + CSJ_STUB,
        .source = c.source == SOURCE_IMEM ? CSJ_IMEM_SOURCE : CSJ_DMEM_SOURCE,
        .origin = p->origin, .phase = c.phase,
    };
    for (unsigned i = 0; i < REGS; ++i)
        LIVE.expected[i] = source_word(GUARDS + REGS - 1 - i, c.target_word);
    ((void (*)(struct work *))CDS_CODE)(&LIVE);
    r->w = LIVE;
    r->beam[1] = vi[4];
    r->mi[1] = *mi;
    r->pi[1] = pi[4];
    r->sp[1] = *sp;
    for (unsigned i = 0; i < WORDS; ++i)
        r->settled[i] = window(STORE_SINK)[i];
    r->flags = inspect(p, r, c);
}

static bool matched(const struct packet *p, unsigned phases)
{
    uint32_t lo[PHASES] = {0}, hi[PHASES] = {0}, ri[PHASES] = {0};
    for (unsigned i = 0; i < p->complete; ++i) {
        const struct work *w = &p->rows[i].w;
        const unsigned phase = p->rows[i].cell % phases;
        const uint32_t lower = w->stamps[2] - w->edge[1], upper = w->stamps[2] - w->edge[0];
        if (!hi[phase] || upper < hi[phase])
            hi[phase] = upper;
        if (lower > lo[phase])
            lo[phase] = lower;
        if (!ri[phase])
            ri[phase] = w->ri[0];
        if (lo[phase] > hi[phase] || ri[phase] != w->ri[0])
            return false;
    }
    return true;
}

static const struct row *row_at(const struct packet *p, unsigned cell)
{
    return &p->rows[p->profile == CSJ_REVERSE ? p->expected - 1 - cell : cell];
}

static void exact_time(struct accu_result *result, int actual, int expected)
{
    accu_timing_check(result, actual, expected, expected);
}

static void score(struct accu_result *result, const struct packet *p, unsigned phases)
{
    /* The software intervals include the fetches for the enclosing taps.
       Twelve PI body words cost 216 clocks each, as in CDS1. The primary
       prefix spans nine words. The post-store load adds six clocks once,
       even when three more independent loads follow it. */
    static const int8_t phase_bias[] = {0, -1, 1};
    static const uint16_t entry[] = {323, 323, 324, 324, 323, 324};
    static const uint8_t first_half[] = {1, 1, 0, 0, 0, 1};
    for (unsigned cell = 0; cell < p->expected; ++cell) {
        const struct row *r = row_at(p, cell);
        const struct work *w = &r->w;
        const struct csj_case c = describe(cell, phases);
        const unsigned half = first_half[c.phase];
        int outer, prefix, redirect;
        if (c.variant < TAIL_SHAM) {
            const int load = 27 * c.loads + (c.stores && c.loads ? 6 : 0);
            const int excess = 3 * c.stores + load;
            outer = (c.to_sp ? 2684 : 3242) + excess;
            prefix = (1944 + excess + half) / 2;
            redirect = c.to_sp ? 45 : 324;
            if (c.loads) {
                const struct row *sham = row_at(p, cell - (c.variant % LOAD_FORMS) * phases);
                exact_time(result, (int)r->clocks - (int)sham->clocks, load);
            }
            if (c.stores) {
                const struct row *quiet = row_at(p, cell - LOAD_FORMS * phases);
                exact_time(result, (int)r->clocks - (int)quiet->clocks, 3 + (c.loads ? 6 : 0));
            }
            if (c.to_sp) {
                const struct row *cart = row_at(p, cell - (MAIN_CASES / 2) * phases);
                exact_time(result, (int)r->clocks - (int)cart->clocks, -558);
                exact_time(result, w->taps[1] - w->taps[0], cart->w.taps[1] - cart->w.taps[0]);
            }
        } else if (c.variant <= TAIL_LOAD) {
            /* This tap precedes the four stores. Keep the final LW/JR
               adjacency and grade the restored-target pair as one span. */
            outer = 2696 + (c.loads ? 114 : 0);
            prefix = 108;
            redirect = 915 + (c.loads ? 57 : 0);
            if (c.loads)
                exact_time(result, (int)r->clocks - (int)row_at(p, cell - phases)->clocks, 114);
        } else {
            outer = 2711;
            prefix = 864;
            redirect = (333 + half) / 2;
            if (c.variant == USE_DEPENDENT)
                exact_time(result, (int)r->clocks - (int)row_at(p, cell - phases)->clocks, 0);
        }
        exact_time(result, r->clocks, outer + phase_bias[c.phase % 3]);
        exact_time(result, w->taps[0] - w->stamps[2], entry[c.phase]);
        exact_time(result, w->taps[1] - w->taps[0], prefix);
        exact_time(result, w->taps[2] - w->taps[1], redirect);
        exact_time(result, w->stamps[3] - w->taps[2], 3 - (w->stamps[4] - w->stamps[3]));
    }
}

static void restore(void)
{
    struct packet *p = &PACKET;
    if (p->mapped) {
        semantic_tlb_write(SAVE.slot);
        const struct semantic_tlb_entry actual = semantic_tlb_read(TLB_INDEX);
        if (actual.hi != (SAVE.slot.hi & ~(uint64_t)SAVE.slot.mask) ||
            actual.lo0 != SAVE.slot.lo0 || actual.lo1 != SAVE.slot.lo1 || actual.mask != SAVE.slot.mask)
            p->flags |= BAD_RESTORE;
        semantic_tlb_regs(SAVE.regs);
    }
    if (p->pi_set) {
        for (unsigned i = 0; i < 4; ++i)
            pi[5 + i] = p->timing[0][i];
        __asm__ volatile("sync" ::: "memory");
    }
    accu_probe_restore_rdp_sp_video();
}

static void capture(struct accu_result *result)
{
    struct packet *p = &PACKET;
    pi_timing(p->timing[2]);
    if (memcmp(p->timing[0], p->timing[2], sizeof p->timing[0]))
        p->flags |= BAD_RESTORE;
    for (unsigned site = 0; site < WINDOWS; ++site)
        for (unsigned i = 0; i < WORDS; ++i)
            if (window(site)[i] != p->saved_words[site][i])
                p->flags |= BAD_RESTORE;
    if (p->complete != p->expected)
        p->flags |= BAD_SETUP;
    if (!p->flags && !matched(p, phase_count(p->profile)))
        p->flags |= BAD_MATCH;
    if (result->kind != ACCU_FAULT) {
        accu_exact(result, p->flags, 0);
        if (!p->flags && p->qualified)
            score(result, p, phase_count(p->profile));
    }
    accu_probe_capture(CSJ_ID, p, offsetof(struct packet, rows) + p->complete * sizeof *p->rows);
}

static bool prepare(struct packet *p)
{
    const unsigned bytes = 4 * (csj_runner_end - csj_runner);
    if (bytes > ACCU_cop1_zero_code_BYTES || 4 * (csj_sp_stub_end - csj_sp_stub) != CSJ_STUB_BYTES ||
        (pi[4] & 15) || accu_refresh_devices_busy() || !accu_probe_quiet_ntsc_video() || !claim_alias())
        return false;
    p->mapped = true;
    p->pi_set = true;
    for (unsigned i = 0; i < 4; ++i)
        pi[5 + i] = dom1[i];
    __asm__ volatile("sync" ::: "memory");
    pi_timing(p->timing[1]);
    p->video[0] = vi[0];
    p->video[1] = vi[7];
    p->video[2] = vi[9];
    p->video[3] = vi[10];
    if (p->video[0] || p->video[1] != VI_HSYNC || p->video[2] || p->video[3] != VI_EMPTY ||
        memcmp(p->timing[1], dom1, sizeof dom1) || !cart_entries(p) || !accu_rdp_entry_phase(&p->origin))
        return false;
    p->qualified = p->identity.signature == 0x53437632u && p->identity.firmware_version == 0x00020014u &&
                   p->identity.firmware_revision == 2;
    accu_install_code((void *)CDS_CODE, csj_runner, bytes);
    for (unsigned i = 0; i < WORDS; ++i)
        window(SP_STUB)[i] = stub_word(i);
    __asm__ volatile("sync" ::: "memory");
    return stub_matches();
}

void accu_cart_sp_stack_reload(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    struct packet *p = &PACKET;
    memset(p, 0, offsetof(struct packet, rows));
    p->magic = MAGIC;
    p->version = 1;
    p->profile = accu_test_argument();
    const unsigned phases = phase_count(p->profile);
    p->expected = CASES * phases;
    p->stride = sizeof *p->rows;
    p->identity = *accu_boot_cart_identity();
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    pi_timing(p->timing[0]);
    for (unsigned site = 0; site < WINDOWS; ++site)
        for (unsigned i = 0; i < WORDS; ++i)
            p->saved_words[site][i] = window(site)[i];
    accu_on_cleanup(restore);
    accu_after_cleanup(capture);
    if (!prepare(p)) {
        p->flags = BAD_SETUP;
        return;
    }
    const bool reverse = p->profile == CSJ_REVERSE;
    for (unsigned i = 0; i < p->expected; i += phases) {
        const unsigned first = reverse ? p->expected - 1 - i : i;
        const struct csj_case shape = describe(first, phases);
        const unsigned physical = p->rom + shape.variant * CSJ_STRIDE;
        if (!shape.direct && !map_alias(physical)) {
            p->flags |= BAD_SETUP;
            break;
        }
        const unsigned entry = shape.direct ? physical + 0xa0000000u : p->alias;
        for (unsigned j = 0; j < phases; ++j) {
            struct row *r = &p->rows[p->complete++];
            *r = (struct row){.cell = reverse ? first - j : first + j};
            measure(p, r, describe(r->cell, phases), entry);
            p->flags |= r->flags;
        }
    }
    if (vi[0] || vi[9] || vi[10] != VI_EMPTY || accu_refresh_devices_busy())
        p->flags |= BAD_SETUP;
    if (!stub_matches())
        p->flags |= BAD_DATA;
}
