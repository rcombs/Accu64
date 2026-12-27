#include "probe_capture.h"
#include "probe_devices.h"
#include "rdp/rdp_test.h"
#include "rdp/rdp_vi.h"
#include "refresh.h"
#include "scratch_code.h"
#include "sp_parcel_refill_clock.h"
#include "sp_parcel_refill_layout.h"
#include "sp_short_packet_layout.h"
#include "test_policy.h"

#include <rdk.h>
#include <stddef.h>

enum {
    ID = 1596, MAGIC = 0x53504332, /* SPC2 */
    COMMAND = 0x500000, SCAN = 0x560000, VI_CONTROL = 0x13016, V_START = 0x002501ff,
    DP_ACTIVE = 0x752, MI_SP = 1, BANK = 0x10000, RI_ENABLE = 0x20000,
    RDRAM_REGS = 0xa3f00000u, MI_READ = 0x200, MI_SET_READ = 0x2000, MI_CLEAR_READ = 0x1000,
    PRIMER = 0x45ff00, PRIME_LOCAL = 0x100, WORDS = 4,
    GUARD = 0x3851e2cd, PRIME_WORD = 0xa5d7f163, CPU_WORD = 0x48c59ea1,
    BAD_SETUP = 1, BAD_PHASE = 2, BAD_SP = 4, BAD_IRQ = 8, BAD_CACHE = 16, BAD_DATA = 32, BAD_DP = 64,
    BAD_CROSSOVER = 128, FULL = 1, ROW_CROSS = 2, PREVIOUS = 3, PREVIOUS_DPC = 4,
};
enum { DRY, READ8, READ16, WRITE8, MARK, MODES = MARK };
enum { RESIDENT, CLEAN, TAGS };

static const uint16_t slots[] = {
    40, 64, 76, 84, 86, 88, 90, 92, 94, 96, 98, 100, 102, 104, 120,
};
static const uint16_t mark_slots[] = {60, 64, 68, 72, 76, 80, 84, 88};
static const uint16_t score_slots[] = {88, 96};
static const uint32_t sources[] = {SHORT_SOURCE, SHORT_REMOTE};
enum {
    PLACES = sizeof sources / sizeof *sources,
    PHASES = sizeof slots / sizeof *slots, MARKS = sizeof mark_slots / sizeof *mark_slots,
    CELLS = PHASES * MODES * TAGS, PER_VISIT = PLACES * (CELLS + MARKS), ROWS = 2 * PER_VISIT,
    SCORE_ARMS = 2 * TAGS, COMPACT_ROWS = 2 * SCORE_ARMS,
};

struct sp_state { uint32_t status, pc, mem, dram, rd, wr; };
struct device { uint32_t type, id, delay, address_select, maker, bank_before, bank_after; };
struct prime { uint32_t lo, hi, source, demand; };
struct live {
    struct pcr_clock clock;
    uint64_t saved[8];
    uint32_t source;
    struct prime prime;
    uint32_t sp_first, cpu_first, sp_last, cpu_last, release_pc, timeout_pc;
    uint32_t bank_lo, bank_hi, ri_lo, ri_hi, sp_prime_hi;
    uint32_t sp_prime_lo, cpu_prime_lo, sp_neutral, cpu_neutral;
};
struct row {
    uint32_t visit, place, phase, slots, mode, tag, flags, ri_before, ri_after;
    struct sp_state before, after;
    uint32_t pending, ack, mi_lo, mi_hi, polls, dpc[4];
    struct pcr_clock clock;
    struct prime prime;
};
struct packet {
    uint32_t magic, version, expected, complete, stride, flags;
    uint32_t code, demand_pc, release_pc, live_address, sp_start, offer, marker, sp_break;
    uint32_t demand, alias, local, scan, command, beam, control, h_start, v_start, h_sync, leap;
    uint32_t mi_version, mapping, elapsed;
    struct device chips[2];
    struct row rows[];
};

extern const uint32_t accu_short_packet_cpu[], accu_short_packet_cpu_end[];
extern const uint32_t accu_short_packet_release[], accu_short_packet_sled_end[], accu_short_packet_load[];
extern const uint32_t accu_short_packet_rsp[], accu_short_packet_rsp_end[], accu_short_packet_rsp_offer[];
extern const uint32_t accu_short_packet_rsp_length[], accu_short_packet_pre_marker[], accu_short_packet_rsp_break[];

static volatile uint32_t *const sp = (void *)0xa4040000u;
static volatile uint32_t *const pc = (void *)0xa4080000u;
static volatile uint32_t *const imem = (void *)0xa4001000u;
static volatile uint32_t *const dmem = (void *)0xa4000000u;
static volatile uint32_t *const vi = (void *)0xa4400000u;
static volatile uint32_t *const mi_mask = (void *)0xa430000cu;
static volatile const uint32_t *const mi_version = (void *)0xa4300004u;
static volatile const uint32_t *const ri = (void *)0xa4700010u;
static volatile const uint32_t *const bank_status = (void *)0xa470001cu;
static uint32_t restore_mode;

#define REPORT (*(struct packet *)ACCU_SCRATCH(probe_packet))
#define LIVE (*(struct live *)ACCU_SCRATCH(cache_pressure_live))
#define CODE ((void *)ACCU_SCRATCH(cache_pressure_code))
#define CPU_PC(symbol) ((uintptr_t)CODE + 4 * ((symbol) - accu_short_packet_cpu))
#define RSP_PC(symbol) (PCR_RSP_START + 4 * ((symbol) - accu_short_packet_rsp))

_Static_assert(sizeof(struct pcr_clock) == PCR_SAVED && offsetof(struct pcr_clock, load_lo) == PCR_LOAD &&
    offsetof(struct pcr_clock, reserved) == SHORT_LAUNCH_RI &&
    offsetof(struct live, source) == SHORT_PRIME_SOURCE && offsetof(struct live, prime) == SHORT_PRIME_REPORT &&
    sizeof(LIVE) <= ACCU_cache_pressure_live_BYTES && PCR_CODE_BYTES <= ACCU_cache_pressure_code_BYTES &&
    sizeof(struct row) == 232 && offsetof(struct packet, rows) == 168 &&
    sizeof(REPORT) + ROWS * sizeof(struct row) + 64 <= ACCU_probe_packet_BYTES,
    "SPC2 sampler, DMA and mailbox layout");
_Static_assert((SHORT_DEMAND & 0x1fff) == (SHORT_ALIAS & 0x1fff) &&
    (SHORT_DEMAND ^ SHORT_ALIAS) < 0x100000 && (SHORT_SOURCE ^ SHORT_REMOTE) == 0x200000 &&
    (SHORT_SOURCE >> 21) == (SHORT_DEMAND >> 21) && ((SHORT_SOURCE ^ SHORT_DEMAND) & 0x100000) &&
    SHORT_REMOTE + SHORT_ROW_BYTES + 16 < ACCU_EXPANSION_FIXTURE_END &&
    PCR_RSP_POLL_COUNT + 4 < PRIME_LOCAL - 4 && PRIME_LOCAL + 8 < PCR_LOCAL - 4,
    "Same-index demand and alternate SP device at unchanged bank/row bits");

static inline void *cached(unsigned address)
{
    return (void *)(uintptr_t)(0x80000000u | address);
}

static inline volatile uint32_t *ram(unsigned address)
{
    return UncachedAddr(cached(address));
}

static uint32_t source_word(unsigned i)
{
    return 0x37b689fau ^ (i * 0x1132060fu);
}

static uint32_t local_word(unsigned i)
{
    return 0xc19b426eu ^ (i * 0x07110543u);
}

static struct sp_state sp_state(void)
{
    return (struct sp_state){sp[4], *pc, sp[0], sp[1], sp[2], sp[3]};
}

static bool parked(void)
{
    return dpc[0] == COMMAND && dpc[1] == COMMAND && dpc[2] == COMMAND && !(dpc[3] & DP_ACTIVE);
}

static void restore_mi(void)
{
    *mi_mode = restore_mode;
    dma_barrier();
}

static uint32_t read_device(unsigned address, uint32_t enable)
{
    uint32_t value;
    /* The guarded read-mode sequence also used by the memory-map fixture.
       Return to normal memory access before the compiler can spill. */
    __asm__ volatile("sw %[enable],0(%[mi])\n\tsync\n\tlw %[value],0(%[reg])\n\t"
                     "sw %[restore],0(%[mi])\n\tsync"
        : [value] "=&r"(value)
        : [enable] "r"(enable), [restore] "r"(restore_mode), [mi] "r"(mi_mode), [reg] "r"(address)
        : "memory");
    return value;
}

static void observe_mapping(void)
{
    REPORT.mi_version = *mi_version;
    if ((REPORT.mi_version & 0xff) != 2)
        return;
    const uint32_t initial = *mi_mode;
    const uint32_t enable = (initial & 0x7f) | MI_SET_READ;
    restore_mode = (initial & 0x7f) | (initial & MI_READ ? MI_SET_READ : MI_CLEAR_READ);
    accu_on_cleanup(restore_mi);

    unsigned known = 0;
    for (unsigned chip = 0; chip < 2; ++chip) {
        /* RI v2 uses 0x400 per MiB device ID, configured at IDs 4 and 6.
           MSM5718B70 Fig. 15 gives the A20 bank and zero-swap geometry. */
        const unsigned id = (SHORT_SOURCE >> 20 & ~1u) + 2 * chip;
        const unsigned reg = RDRAM_REGS + 0x400 * id;
        struct device *const d = &REPORT.chips[chip];
        d->type = read_device(reg, enable);
        d->id = read_device(reg + 4, enable);
        d->delay = read_device(reg + 8, enable);
        d->address_select = read_device(reg + 0x20, enable);
        d->maker = read_device(reg + 0x24, enable);
        if (d->type == 0xb4190010u && d->id == __builtin_bswap32(id << 2) && d->address_select == 0)
            known |= 1u << chip;
    }
    REPORT.mapping = known;
}

static void observe_banks(void)
{
    for (unsigned i = 0; i < PLACES; ++i) {
        const unsigned address = sources[i];
        struct device *const d = &REPORT.chips[i];
        (void)*ram(address + SHORT_ROW_BYTES);
        const uint32_t word = *ram(address);
        dma_barrier();
        d->bank_before = *bank_status;
        *ram(address) = word;
        dma_barrier();
        d->bank_after = *bank_status;
        /* Compare with the write-tracking behavior in RBS1. The
           device register addresses and the observed bank bits are
           separate witnesses for the placement interpretation. */
        if ((~d->bank_before & d->bank_after) & (0x100u << (address >> 20)))
            REPORT.mapping |= 1u << (8 + i);
    }
}

static void seed_ram(void)
{
    const unsigned cpu[] = {SHORT_DEMAND, SHORT_ALIAS};
    for (unsigned i = 0; i < 2; ++i) {
        data_cache_hit_writeback_invalidate(cached(cpu[i] - 4), 32);
        volatile uint32_t *const p = ram(cpu[i]);
        p[-1] = p[WORDS] = GUARD;
        for (unsigned j = 0; j < WORDS; ++j)
            p[j] = CPU_WORD ^ cpu[i] ^ j;
    }

    volatile uint32_t *const primer = ram(PRIMER);
    primer[0] = PRIME_WORD;
    primer[1] = ~PRIME_WORD;
    /* Establish known displaced rows for the register-only priming hook. */
    *ram(SHORT_DEMAND + SHORT_ROW_BYTES) = GUARD;
    for (unsigned i = 0; i < PLACES; ++i) {
        data_cache_hit_writeback_invalidate(cached(sources[i] - 4), 32);
        *ram(sources[i] + SHORT_ROW_BYTES) = GUARD;
    }
    dma_barrier();
}

static void copy_worker(void)
{
    for (unsigned i = 0; i < accu_short_packet_rsp_end - accu_short_packet_rsp; ++i)
        imem[PCR_RSP_START / 4 + i] = accu_short_packet_rsp[i];
}

static unsigned bytes(unsigned mode)
{
    return mode == READ16 ? 16 : mode == READ8 || mode == WRITE8 ? 8 : 0;
}

static bool stage(unsigned mode, unsigned source, bool prepared)
{
    if (accu_refresh_devices_busy() || !parked() || (*mi_interrupt & (MI_DP | MI_SP)))
        return false;

    volatile uint32_t *const src = ram(source);
    volatile uint32_t *const local = dmem + PCR_LOCAL / 4;
    local[-1] = local[WORDS] = GUARD;
    if (!prepared)
        src[-1] = src[WORDS] = GUARD;
    for (unsigned i = 0; i < WORDS; ++i) {
        if (!prepared)
            src[i] = source_word(i);
        local[i] = local_word(i);
    }

    const unsigned length = bytes(mode);
    imem[RSP_PC(accu_short_packet_rsp_length) / 4] =
        (*accu_short_packet_rsp_length & 0xffff0000u) | (length ? length - 1 : 7);
    imem[RSP_PC(accu_short_packet_rsp_offer) / 4] =
        length ? (*accu_short_packet_rsp_offer | (mode == WRITE8 ? 0x800u : 0)) : 0;

    const unsigned marker = RSP_PC(accu_short_packet_pre_marker) / 4;
    imem[marker] = mode == MARK ? 0x34040400u : 0;     /* ORI r4, zero, SET_SIG0. */
    imem[marker + 1] = mode == MARK ? 0x40842000u : 0; /* MTC0 r4, SP_STATUS. */
    imem[marker + 2] = mode == MARK ? 0x34040000u : 0; /* Restore BUSY count. */
    dmem[(PCR_RSP_SAVED + 16) / 4] = source;
    dmem[PCR_RSP_POLL_COUNT / 4] = GUARD;
    dmem[PRIME_LOCAL / 4] = dmem[PRIME_LOCAL / 4 + 1] = GUARD;
    *sp_status = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR |
        SP_WSTATUS_CLEAR_SSTEP | SP_WSTATUS_SET_INTR_BREAK | SP_WSTATUS_CLEAR_SIG0;
    *pc = PCR_RSP_START;
    sp[0] = PRIME_LOCAL;
    sp[1] = PRIMER;
    dma_barrier();
    sp[2] = 7;
    dma_barrier();

    const uint32_t start = TICKS_READ();
    while ((sp[5] | sp[6]) && TICKS_READ() - start < TICKS_FROM_MS(2)) {}
    return !(sp[5] | sp[6]) && dmem[PRIME_LOCAL / 4] == PRIME_WORD && dmem[PRIME_LOCAL / 4 + 1] == ~PRIME_WORD;
}

static bool data_ok(unsigned mode, unsigned source)
{
    const volatile uint32_t *const src = ram(source);
    const volatile uint32_t *const local = dmem + PCR_LOCAL / 4;
    bool good = src[-1] == GUARD && src[WORDS] == GUARD && local[-1] == GUARD && local[WORDS] == GUARD &&
        dmem[PRIME_LOCAL / 4] == PRIME_WORD && dmem[PRIME_LOCAL / 4 + 1] == ~PRIME_WORD;
    for (unsigned i = 0; i < WORDS; ++i) {
        const bool moved = i < bytes(mode) / 4;
        good &= src[i] == (mode == WRITE8 && moved ? local_word(i) : source_word(i));
        good &= local[i] == (mode != WRITE8 && moved ? source_word(i) : local_word(i));
    }

    const unsigned addresses[] = {SHORT_DEMAND, SHORT_ALIAS};
    for (unsigned i = 0; i < 2; ++i) {
        const volatile uint32_t *const p = ram(addresses[i]);
        good &= p[-1] == GUARD && p[WORDS] == GUARD;
        for (unsigned j = 0; j < WORDS; ++j)
            good &= p[j] == (CPU_WORD ^ addresses[i] ^ j);
    }
    return good;
}

static uint32_t tag(unsigned address)
{
    return (address & ~0xfffu) >> 4 | 0xc0u;
}

static unsigned check(const struct row *r, unsigned source)
{
    const struct pcr_clock *const c = &r->clock;
    const struct sp_state *const a = &r->after, *const b = &r->before;
    const unsigned length = bytes(r->mode);
    unsigned flags = 0;
    if ((b->status & 15) != 1 || (a->status & 15) != 3 ||
        a->pc != RSP_PC(accu_short_packet_rsp_break) + 4 || a->rd != b->rd || a->wr != b->wr ||
        (length && (a->mem != PCR_LOCAL + length || a->dram != source + length)) ||
        (!length && ((a->mem != b->mem && a->mem != PCR_LOCAL) || (a->dram != b->dram && a->dram != source))) ||
        (!!(a->status & SP_STATUS_SIG0) != (r->mode == MARK)) || (!length && r->polls != 0))
        flags |= BAD_SP;

    if ((r->pending & (MI_DP | MI_SP)) != MI_SP || (r->ack & (MI_SP | MI_DP)) ||
        !(c->cause & 0x400) || c->positive_hi - c->release_hi >= PCR_IRQ_LIMIT)
        flags |= BAD_IRQ;
    if ((c->tag_before & 0xffffffc0u) != tag(r->tag == CLEAN ? SHORT_ALIAS : SHORT_DEMAND) ||
        (c->tag_after & 0xffffffc0u) != tag(SHORT_DEMAND))
        flags |= BAD_CACHE;
    if ((r->mode != MARK && c->value != (CPU_WORD ^ SHORT_DEMAND)) ||
        r->prime.source != source_word(0) || r->prime.demand != (CPU_WORD ^ SHORT_DEMAND) ||
        !data_ok(r->mode, source))
        flags |= BAD_DATA;

    if ((c->previous & 0x3fe) != PCR_LINE - 2 || (c->beam & 0x3fe) != PCR_LINE ||
        c->edge_hi - c->edge_lo >= 128 || c->release_lo - c->edge_hi < PCR_RELEASE_AGE ||
        c->release_lo - c->edge_hi >= PCR_RELEASE_AGE + 64 || c->release_hi - c->release_lo >= 64 ||
        c->load_lo - c->release_hi < r->slots / 2 || c->load_lo - c->release_hi > r->slots / 2 + 24 ||
        c->load_hi - c->load_lo >= 256 || c->release_lo - r->prime.hi >= SHORT_PRIME_LEAD ||
        r->prime.hi - r->prime.lo > SHORT_PRIME_LEAD)
        flags |= BAD_PHASE;
    if (!(r->ri_before & c->reserved & r->ri_after & RI_ENABLE) ||
        (((r->ri_before ^ r->ri_after) | (c->reserved ^ r->ri_after)) & ~BANK))
        flags |= BAD_SETUP;

    if (r->dpc[0] != COMMAND || r->dpc[1] != COMMAND || r->dpc[2] != COMMAND || (r->dpc[3] & DP_ACTIVE))
        flags |= BAD_DP;
    return flags;
}

static void visit(struct row *r)
{
    const unsigned source = sources[r->place];
    if (!stage(r->mode, source, false)) {
        r->flags = BAD_SETUP;
        return;
    }
    LIVE = (struct live){.clock = {
        .address = r->mode == MARK ? 0xa4040010u : (uintptr_t)cached(SHORT_DEMAND),
        .seed = (uintptr_t)cached(r->tag == CLEAN ? SHORT_ALIAS : SHORT_DEMAND),
        .entry = CPU_PC(accu_short_packet_sled_end) - 4 * r->slots,
        .release_word = SP_WSTATUS_CLEAR_HALT, .expect_irq = 1,
    }, .source = (uintptr_t)ram(source)};
    r->before = sp_state();
    r->ri_before = *ri;
    typedef unsigned (*sampler)(struct pcr_clock *, void *);

    if (((sampler)(uintptr_t)CODE)(&LIVE.clock, CODE)) {
        r->flags = BAD_PHASE;
        return;
    }
    r->mi_lo = TICKS_READ();
    r->pending = *mi_interrupt;
    r->mi_hi = TICKS_READ();
    r->ri_after = *ri;
    r->after = sp_state();
    r->clock = LIVE.clock;
    r->prime = LIVE.prime;
    r->polls = dmem[PCR_RSP_POLL_COUNT / 4];

    for (unsigned i = 0; i < 4; ++i)
        r->dpc[i] = dpc[i];
    *sp_status = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR;
    dma_barrier();
    r->ack = *mi_interrupt;
    r->flags = check(r, source);
}

static void capture(struct accu_result *result)
{
    REPORT.elapsed = TICKS_READ() - REPORT.elapsed;
    accu_probe_capture(ID, &REPORT, offsetof(struct packet, rows) + REPORT.complete * REPORT.stride);
}

static bool overlap(unsigned alo, unsigned ahi, unsigned blo, unsigned bhi)
{
    return alo <= bhi && blo <= ahi;
}

static bool aligned(const struct row *a, const struct row *b)
{
    const struct pcr_clock *const x = &a->clock, *const y = &b->clock;
    return x->beam == y->beam &&
        overlap(x->load_lo - x->release_hi, x->load_lo - x->release_lo,
                y->load_lo - y->release_hi, y->load_lo - y->release_lo) &&
        overlap(x->release_lo - x->edge_hi, x->release_hi - x->edge_lo,
                y->release_lo - y->edge_hi, y->release_hi - y->edge_lo);
}

static bool dry_match(const struct row *live, const struct row *dry)
{
    return live->clock.reserved == dry->clock.reserved && live->ri_after == dry->ri_after && aligned(live, dry);
}

/* Subtract the matched dry run to isolate the delay seen by the CPU load when it
 * overlaps the short packet. */
static int load_delta(const struct row *live, const struct row *dry)
{
    return (int)(live->clock.load_hi - live->clock.load_lo) -
           (int)(dry->clock.load_hi - dry->clock.load_lo);
}

static bool score_cut(unsigned visit_id, unsigned place, unsigned cut)
{
    const struct row *cells[SCORE_ARMS] = {0};
    for (unsigned i = 0; i < REPORT.complete; ++i) {
        const struct row *r = &REPORT.rows[i];
        if (r->visit == visit_id && r->place == place && r->slots == score_slots[cut] && r->mode <= READ8)
            cells[r->mode * TAGS + r->tag] = r;
    }
    const struct row *dry_resident = cells[0], *dry_clean = cells[1];

    const struct row *live_resident = cells[2], *live_clean = cells[3];
    if (!dry_resident || !dry_clean || !live_resident || !live_clean ||
        !dry_match(live_resident, dry_resident) || !dry_match(live_clean, dry_clean) ||
        !aligned(live_clean, live_resident))
        return false;
    const int warm = load_delta(live_resident, dry_resident), clean = load_delta(live_clean, dry_clean);
    const int polls = (int)live_clean->polls - (int)live_resident->polls;
    if (warm < -1 || warm > 1)
        return false;
    /* Qualify the switch in the delayed requester, without assigning
       an RI transaction to a particular phase of either sampler. */
    return cut == 0 ? clean >= -2 && clean <= 2 && polls >= 1 :
                      clean >= 4 && clean <= 10 && polls >= -1 && polls <= 1;
}

static bool prepare(void)
{
    seed_ram();
    accu_install_code(CODE, accu_short_packet_cpu, PCR_CODE_BYTES);
    copy_worker();
    *mi_mask = 0x556;
    dpc[0] = COMMAND;
    dpc[1] = COMMAND;
    dma_barrier();

    const uint32_t start = TICKS_READ();
    while (!parked() && TICKS_READ() - start < TICKS_FROM_MS(2)) {}

    static const uint32_t video[] = {
        VI_CONTROL, SCAN, 320, 1023, 0, 0x03e52239, 525, 3093, 0x0c150c15, 0, V_START, 0x000e0204, 512, 1024,
    };
    vi[0] = 0;
    for (unsigned i = 1; i < sizeof video / sizeof *video; ++i)
        if (i != 4)
            vi[i] = video[i];
    dma_barrier();
    if (!parked() || !accu_vi_start_scanout(VI_CONTROL, 0, V_START)) {
        return false;
    }
    REPORT.beam = PCR_LINE;
    REPORT.control = vi[0];
    REPORT.h_start = vi[9];
    REPORT.v_start = vi[10];
    REPORT.h_sync = vi[7];
    REPORT.leap = vi[8];
    observe_banks();

    return true;
}

#include "sp_short_row_cross.inc"
#include "sp_short_predecessor.inc"

static void run(struct accu_result *result)
{
    const unsigned profile = accu_test_argument();
    const bool full = profile == FULL;
    const uint32_t entry = TICKS_READ();
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }

    if (accu_refresh_devices_busy()) {
        accu_exact(result, BAD_SETUP, 0);
        return;
    }
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    const bool rows = profile == ROW_CROSS;
    const bool previous_dpc = profile == PREVIOUS_DPC;
    const bool previous = previous_dpc || profile == PREVIOUS;
    REPORT = (struct packet){
        .magic = previous_dpc ? OWN_DPC_MAGIC : previous ? OWN_MAGIC : rows ? RC_MAGIC : MAGIC, .version = 1,
        .expected = previous ? own_count(previous_dpc) : rows ? 2 * RC_VISIT : full ? ROWS : COMPACT_ROWS,
        .stride = previous_dpc ? sizeof(struct own_dpc_row) : previous ? sizeof(struct own_row) : rows ? sizeof(struct rc_row) : sizeof(struct row),
        .code = (uintptr_t)CODE, .demand_pc = CPU_PC(accu_short_packet_load),
        .release_pc = CPU_PC(accu_short_packet_release), .live_address = (uintptr_t)&LIVE,
        .sp_start = PCR_RSP_START, .offer = RSP_PC(accu_short_packet_rsp_offer),
        .marker = RSP_PC(accu_short_packet_pre_marker) + 4, .sp_break = RSP_PC(accu_short_packet_rsp_break),
        .demand = SHORT_DEMAND, .alias = SHORT_ALIAS, .local = PCR_LOCAL, .scan = SCAN, .command = COMMAND,
        .elapsed = entry,
    };
    accu_after_cleanup(capture);
    observe_mapping();

    if (!accu_probe_claim_rdp_sp_video(result))
        return;

    if (4 * (accu_short_packet_cpu_end - accu_short_packet_cpu) != PCR_CODE_BYTES ||
        RSP_PC(accu_short_packet_rsp_end) > 4096) {
        REPORT.flags = BAD_SETUP;
        goto done;
    }
    if (!prepare()) {
        REPORT.flags = BAD_SETUP;
        goto done;
    }

    if (previous) {
        run_previous(result, previous_dpc);
        return;
    }
    if (rows) {
        run_row_cross(result);
        return;
    }

    if (!full) {
        for (unsigned i = 0; i < COMPACT_ROWS; ++i) {
            struct row *const r = &REPORT.rows[REPORT.complete++];
            *r = (struct row){.phase = i / SCORE_ARMS, .slots = score_slots[i / SCORE_ARMS],
                .mode = i / TAGS % 2, .tag = i % TAGS};
            visit(r);
            REPORT.flags |= r->flags;
            if (REPORT.flags)
                goto done;
        }
        goto score;
    }

    for (unsigned order = 0; order < 2; ++order)
        for (unsigned i = 0; i < PER_VISIT; ++i) {
            const unsigned ordinal = order ? PER_VISIT - 1 - i : i;
            const unsigned cell = ordinal % (CELLS + MARKS);
            struct row *const r = &REPORT.rows[REPORT.complete++];
            *r = (struct row){.visit = order, .place = ordinal / (CELLS + MARKS)};
            if (cell < CELLS) {
                r->phase = cell / (MODES * TAGS);
                r->slots = slots[r->phase];
                r->mode = (cell / TAGS) % MODES;
                r->tag = cell % TAGS;
            } else {
                r->phase = cell - CELLS;
                r->slots = mark_slots[r->phase];
                r->mode = MARK;
            }
            visit(r);
            REPORT.flags |= r->flags;
            if (r->flags & (BAD_SETUP | BAD_SP | BAD_IRQ | BAD_DP))
                goto done;
        }
score:
    for (unsigned order = 0; order < (full ? 2u : 1u); ++order)
        for (unsigned place = 0; place < (full ? PLACES : 1u); ++place)
            for (unsigned cut = 0; cut < 2; ++cut)
                if (!score_cut(order, place, cut))
                    REPORT.flags |= BAD_CROSSOVER;
done:
    accu_exact(result, REPORT.flags, 0);

    if (!REPORT.flags)
        accu_exact(result, REPORT.complete, REPORT.expected);
}

static const struct accu_parameter_range ranges[] = {
    {FULL, FULL, 1, "Reciprocal short-packet sweep"},
    {ROW_CROSS, ROW_CROSS, 1, "Fixed-device clean-row crossover"},
    {PREVIOUS, PREVIOUS, 1, "Previous CPU or SP reader at the short-packet crossover"},
    {PREVIOUS_DPC, PREVIOUS_DPC, 1, "Previous CPU, SP or mapped DPC reader"},
};
static const struct accu_parameters parameters = {.ranges = ranges, .range_count = sizeof ranges / sizeof *ranges};
const struct accu_test_meta accu_meta_1596 = {.parameters = &parameters};

#include "sp_cpu_request_class.inc"

ACCU_TEST_TABLE(accu_sp_short_packet_tests) = {
    {ID, "rsp.short-packet-cpu-crossover", run, .expansion = true,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_1596},
    {CRC_ID, "rdram.cpu-request-class-grants", crc_run, .expansion = true,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI | ACCU_TEST_IDLE_AI_ENTRY | ACCU_TEST_RCP_PHASE_ENTRY,
     .meta = &accu_meta_reciprocal_scope},
    {0},
};
