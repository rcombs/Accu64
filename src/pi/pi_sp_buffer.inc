#include "pi_sp_buffer_layout.h"
#include "sp/sp_parcel_refill_layout.h"
#include "refresh.h"

/* PSB1. Each replay may sample one PI register or one guarded word.
   An SP word tap uses its local DMEM and occupies a fixed RSP slot.
   The raw MI and Cause observations can lag the first RAM service. */
enum {
    PSB_ID = 4029, PSB_MAGIC = 0x50534231,
    PSB_FORWARD = 1, PSB_REVERSE = 2, PSB_DEST = 0x422800, PSB_PRIME_ADDRESS = 0x422b00,
    PSB_SP_SOURCE = 0x422940, PSB_SP_OTHER = 0x422140, PSB_SP_WORD = 0xa7c15d39, PSB_SP_GUARD = 0xf3248abc,
    PSB_MI_SP = 1, PSB_SAME = 0, PSB_CROSSED = 1,
    PSB_PI = 0, PSB_SP, PSB_PAIR, PSB_DONOR,
    PSB_SHAM = 0, PSB_FIRST_WORD, PSB_LATER_WORD, PSB_CART, PSB_DRAM, PSB_STATUS, PSB_MI, PSB_IRQ_ONLY,
    PSB_BAD_SETUP = 1, PSB_BAD_PHASE = 2, PSB_BAD_PI = 4, PSB_BAD_SP = 8,
    PSB_BAD_DATA = 16, PSB_BAD_TAP = 32, PSB_BAD_IRQ = 64, PSB_BAD_ORDER = 128,
    PSB_CAPACITY = 720,
};
static const uint8_t psb_rsp_taps[] = {12, 20, 28};
static const uint16_t psb_corner[][4] = {{1046, 1070, 1100, 1232}, {2174, 2210, 2240, 2372}};
static const uint16_t psb_old_age[] = {1132, 2260};
static const uint16_t psb_final_age[] = {1140, 2280};
static const uint16_t psb_stage_age[][7] = {
    {1088, 1104, 1116, 1124, 1132, 1144, 1180},
    {2224, 2240, 2252, 2260, 2268, 2280, 2320},
};

struct psb_trace {
    uint32_t bank[3], primed[3], pi[3], pi_close, sp[3], sp_close, tap[3], close[3], value;
    uint32_t irq[2], cause;
};
struct psb_live {
    uint32_t length, origin, phase, prime, sp_age, tap_age, address;
    struct psb_trace trace;
    uint64_t saved[8];
};
struct psb_state { uint32_t dram, cart, status, mi; };
struct psb_row {
    uint32_t bytes, layout, role, source, sp_age, tap_age, phase, probe, rsp_tap, flags;
    uint32_t ri_before, ri_after;
    struct psb_state pi_before, pi_end, pi_ack;
    uint32_t sp_status, sp_pc, sp_mem, sp_dram, sp_head, sp_tail, sp_observation, mismatch;
    uint32_t mi_at_return, mi_before_ack, cause_after_ack;
    struct psb_trace trace;
};
struct psb_packet {
    uint32_t magic, version, stride, expected, count, flags, profile, elapsed;
    uint32_t origin, asset, cart, dram, code, pi_offer, sp_release, cpu_tap, live;
    uint32_t rsp_entry, rsp_offer, rsp_break, beam, vi_control, v_start, ri, domain[4];
    struct psb_row rows[PSB_CAPACITY];
};
struct psb_plan {
    uint16_t bytes, sp_age, tap_age, shift;
    uint8_t layout, role, phase, probe, rsp_tap;
};

#define PSB_REPORT (*(struct psb_packet *)ACCU_SCRATCH(probe_packet))
#define PSB_LIVE (*(struct psb_live *)ACCU_SCRATCH(cache_pressure_live))

extern const uint32_t psb_image[], psb_end[], psb_pi_offer[], psb_sp_release[], psb_tap[];
extern const uint32_t psb_rsp[], psb_rsp_end[], psb_rsp_length[], psb_rsp_offer[], psb_rsp_break[];
static volatile uint32_t *const psb_sp = (void *)0xa4040000u;
static volatile uint32_t *const psb_pc = (void *)0xa4080000u;
static volatile uint32_t *const psb_dmem = (void *)0xa4000000u;
static volatile uint32_t *const psb_imem = (void *)0xa4001000u;

_Static_assert(sizeof PSB_REPORT <= ACCU_probe_packet_BYTES && sizeof PSB_LIVE <= ACCU_cache_pressure_live_BYTES &&
    offsetof(struct psb_live, trace.bank) == PSB_BANK && offsetof(struct psb_live, trace.pi) == PSB_PI_OPEN &&
    offsetof(struct psb_live, trace.sp) == PSB_SP_OPEN && offsetof(struct psb_live, trace.tap) == PSB_TAP_OPEN &&
    offsetof(struct psb_live, trace.close) == PSB_TAP_CLOSE && offsetof(struct psb_live, trace.irq) == PSB_IRQ &&
    offsetof(struct psb_live, saved) == PSB_SAVE && !(PSB_SAVE % 16) &&
    (PSB_SP_SOURCE & ~0x7ffu) == (PSB_DEST & ~0x7ffu) &&
    (PSB_SP_OTHER ^ PSB_SP_SOURCE) == 0x800 &&
    PSB_DEST + 256 + 16 <= PSB_SP_SOURCE && PSB_SP_OTHER + 16 < ACCU_EXPANSION_FIXTURE_END &&
    sizeof(struct psb_row) == 236 && offsetof(struct psb_packet, rows) == 112,
    "PSB1 live trace, fixed rows and packet layout");

static uint32_t psb_cpu_pc(const uint32_t *label)
{
    return PSB_CODE + 4 * (label - psb_image);
}

static uint32_t psb_rsp_pc(const uint32_t *label)
{
    return PCR_RSP_START + 4 * (label - psb_rsp);
}

static volatile uint32_t *psb_ram(uint32_t address)
{
    return (void *)(uintptr_t)(0xa0000000u | address);
}

static bool psb_pi_active(unsigned role)
{
    return role == PSB_PI || role == PSB_PAIR;
}

static struct psb_state psb_state(void)
{
    return (struct psb_state){pi[REG_DRAM], pi[REG_CART], pi[REG_STATUS], *mi};
}

static void psb_restore(void)
{
    if (!idle())
        pi[REG_STATUS] = 1;
    pi[REG_STATUS] = 2;
    pi[REG_DRAM] = WORKSPACE.saved.dram;
    pi[REG_CART] = WORKSPACE.saved.cart;
    for (unsigned i = 0; i < LEN(domain); ++i)
        pi[DOM1_LAT + i] = WORKSPACE.saved.domain[i];
    dma_barrier();
    accu_probe_restore_rdp_sp_video();
}

static uint32_t psb_word(unsigned source, unsigned offset)
{
    const unsigned index = (source - PSB_REPORT.asset + offset) / 2;
    return (uint32_t)payload(index) << 16 | payload(index + 1);
}

static bool psb_prepare(struct accu_result *result)
{
    if (accu_refresh_devices_busy() || dfs_init(DFS_DEFAULT_LOCATION) != DFS_ESUCCESS ||
        dfs_rom_size("/payload.bin") != ASSET_BYTES || !idle() ||
        pi[REG_STATUS] & 15 || *mi & MI_PI)
        return false;
    PSB_REPORT.asset = dfs_rom_addr("/payload.bin") & 0x1fffffffu;
    PSB_REPORT.cart = (PSB_REPORT.asset + PAGE_BYTES - 1) & ~(PAGE_BYTES - 1);
    if (PSB_REPORT.asset < 0x10000000u || PSB_REPORT.cart + PAGE_BYTES + 256 > PSB_REPORT.asset + ASSET_BYTES)
        return false;
    if (!accu_probe_claim_rdp_sp_video(result))
        return false;
    WORKSPACE.saved.dram = pi[REG_DRAM];
    WORKSPACE.saved.cart = pi[REG_CART];
    for (unsigned i = 0; i < LEN(domain); ++i)
        WORKSPACE.saved.domain[i] = pi[DOM1_LAT + i];
    accu_on_cleanup(psb_restore);
    status_write(C0_STATUS() & ~1u);
    for (unsigned i = 0; i < LEN(domain); ++i) {
        pi[DOM1_LAT + i] = domain[i];
        PSB_REPORT.domain[i] = pi[DOM1_LAT + i];
        if (PSB_REPORT.domain[i] != domain[i])
            return false;
    }
    if (!accu_probe_quiet_ntsc_video())
        return false;
    PSB_REPORT.beam = vi[4];
    PSB_REPORT.vi_control = vi[0];
    PSB_REPORT.v_start = vi[10];
    PSB_REPORT.ri = *ri;
    return !(vi[0] & 3) && !vi[9] && vi[10] == 0x03ff0000u && (PSB_REPORT.ri & RI_ENABLE);
}

static void psb_stage_rsp(const struct psb_row *r, unsigned source)
{
    volatile uint32_t *const slot = psb_imem + psb_rsp_pc(psb_rsp_offer) / 4;
    const unsigned offer = psb_rsp_offer - psb_rsp;
    const bool donor = r->role == PSB_DONOR;

    psb_imem[psb_rsp_pc(psb_rsp_length) / 4] = 0x34030000 | (donor ? SP_WSTATUS_SET_INTR : 7);
    slot[0] = donor ? (r->rsp_tap ? 0 : 0x40832000) : *psb_rsp_offer; /* MTC0 r3, STATUS or RD_LEN. */
    for (unsigned i = 1; i <= 6; ++i)
        slot[i] = r->rsp_tap ? 0 : psb_rsp[offer + i];
    for (unsigned i = 0; i < LEN(psb_rsp_taps); ++i) {
        const unsigned tap = psb_rsp_taps[i];
        const bool sample = r->rsp_tap == tap;
        slot[tap] = sample && !donor ? 0x8c040000u | PCR_LOCAL : 0;
        slot[tap + 1] = sample && !donor ? 0xac040000u | PCR_RSP_POLL_COUNT : 0;
        slot[tap + 2] = sample ? 0x34040000u | SP_WSTATUS_SET_INTR : 0;
        /* In a word visit the marker follows the committed sample.
           The matching donor keeps the same marker instruction PC. */
        slot[tap + 3] = sample ? 0x40842000u : 0; /* MTC0 r4, STATUS. */
    }
    psb_dmem[(PCR_RSP_SAVED + 16) / 4] = source;
    psb_dmem[PCR_RSP_POLL_COUNT / 4] = 0;
    for (unsigned i = 0; i < 4; ++i)
        psb_dmem[PCR_LOCAL / 4 - 1 + i] = PSB_SP_GUARD;
    *psb_pc = PCR_RSP_START;
    psb_sp[4] = SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_SET_INTR_BREAK |
                SP_WSTATUS_CLEAR_SSTEP;
}

static unsigned psb_later_word(unsigned bytes)
{
    return bytes == 128 ? 124 : 128;
}

static uint32_t psb_observer(const struct psb_row *r)
{
    switch (r->probe) {
    case PSB_FIRST_WORD: return 0xa0000000u | PSB_DEST;
    case PSB_LATER_WORD: return 0xa0000000u | (PSB_DEST + psb_later_word(r->bytes));
    case PSB_CART: return 0xa4600004;
    case PSB_DRAM: return 0xa4600000;
    case PSB_STATUS: return 0xa4600010;
    case PSB_MI: return 0xa4300008;
    case PSB_IRQ_ONLY: return 1; /* Register-only Cause loop. */
    default: return 0;
    }
}

static bool psb_stamp(const uint32_t v[3])
{
    return v[1] - v[0] - 1 <= 1 && v[2] - v[0] == 4;
}

static unsigned psb_phase(const uint32_t stamp[3])
{
    return 2 * ((stamp[0] - PSB_REPORT.origin) % 3) + stamp[1] - stamp[0] - 1;
}

static unsigned psb_check_phase(const struct psb_row *r)
{
    const struct psb_trace *const t = &r->trace;
    const uint32_t sp_lead = t->sp[0] - t->pi[0];
    if (!psb_stamp(t->pi) || !psb_stamp(t->sp) ||
        psb_phase(t->pi) != r->phase || psb_phase(t->sp) != r->phase ||
        t->bank[1] - t->bank[0] > 100 || t->pi[0] - t->bank[1] < PSB_LEAD ||
        t->pi[0] - t->bank[1] > PSB_LEAD + 40 || sp_lead < r->sp_age || sp_lead > r->sp_age + 40 ||
        t->primed[0] - t->bank[1] < PSB_LEAD - 80 || t->primed[2] - t->primed[0] > 45 ||
        t->primed[1] != PSB_SP_GUARD || (t->bank[2] & (RI_ENABLE | RI_BANK)) != (RI_ENABLE | RI_BANK) ||
        ((t->bank[2] ^ r->ri_before) | (t->bank[2] ^ r->ri_after)) & ~RI_BANK)
        return PSB_BAD_PHASE;
    if (r->probe == PSB_IRQ_ONLY) {
        const bool late_pi = psb_pi_active(r->role) && !r->rsp_tap &&
            sp_lead >= (r->bytes == 128 ? 1160u : 2280u);
        if (t->irq[0] ? t->irq[1] - t->irq[0] > 10 : !late_pi)
            return PSB_BAD_PHASE;
    } else {
        const uint32_t tap_lead = t->tap[0] - t->pi[0];
        if (!psb_stamp(t->tap) || !psb_stamp(t->close) || psb_phase(t->tap) != r->phase ||
            tap_lead < r->tap_age || tap_lead > r->tap_age + 40)
            return PSB_BAD_PHASE;
    }
    return 0;
}

static unsigned psb_check_tap(const struct psb_row *r)
{
    const uint32_t value = r->trace.value;
    const unsigned count = psb_pi_active(r->role) ? r->bytes : 0;
    switch (r->probe) {
    case PSB_FIRST_WORD:
    case PSB_LATER_WORD:
        return value == SENTINEL_WORD || (count &&
            value == psb_word(r->source, r->probe == PSB_FIRST_WORD ? 0 : psb_later_word(r->bytes))) ? 0 : PSB_BAD_TAP;
    case PSB_CART: return value - r->source <= count && !(value & 1) ? 0 : PSB_BAD_TAP;
    case PSB_DRAM: return value - PSB_DEST <= count && !(value & 7) ? 0 : PSB_BAD_TAP;
    case PSB_STATUS: return !(value & (PI_ERROR | IO_BUSY)) ? 0 : PSB_BAD_TAP;
    case PSB_MI: return !(value & ~(MI_PI | PSB_MI_SP)) ? 0 : PSB_BAD_TAP;
    default: return value ? PSB_BAD_TAP : 0;
    }
}

static void psb_visit(struct psb_row *r)
{
    const bool inbound = psb_pi_active(r->role);
    const bool start_sp = r->role != PSB_PI;
    const bool sp_dma = start_sp && r->role != PSB_DONOR;
    const unsigned source = r->layout == PSB_CROSSED ? PSB_SP_OTHER : PSB_SP_SOURCE;
    const uint32_t before_status = psb_sp[4];
    if ((before_status & (SP_STATUS_HALTED | SP_STATUS_DMA_BUSY | SP_STATUS_DMA_FULL)) != SP_STATUS_HALTED ||
        !idle() || *mi & (MI_PI | PSB_MI_SP)) {
        r->flags = PSB_BAD_SETUP;
        return;
    }

    const unsigned words = r->bytes / 4;
    volatile uint32_t *const buffer = psb_ram(PSB_DEST);
    data_cache_hit_writeback_invalidate((void *)(0x80000000u | (PSB_DEST - 16)), r->bytes + 32);
    for (unsigned i = 0; i < words + 8; ++i)
        (buffer - 4)[i] = SENTINEL_WORD;
    volatile uint32_t *const src = psb_ram(source);
    src[-1] = src[2] = PSB_SP_GUARD;
    src[0] = PSB_SP_WORD;
    src[1] = ~PSB_SP_WORD;
    *psb_ram(PSB_PRIME_ADDRESS) = PSB_SP_GUARD;
    pi[REG_DRAM] = PSB_DEST;
    pi[REG_CART] = r->source;
    *mi_mask = inbound && !r->rsp_tap ? 0x655 : 0x556;
    psb_stage_rsp(r, source);
    dma_barrier();
    r->pi_before = psb_state();
    r->ri_before = *ri;
    if (r->pi_before.dram != PSB_DEST || r->pi_before.cart != r->source || r->pi_before.status & 15 ||
        r->pi_before.mi & (MI_PI | PSB_MI_SP)) {
        r->flags = PSB_BAD_SETUP;
        return;
    }
    PSB_LIVE = (struct psb_live){.length = r->bytes - 1, .origin = PSB_REPORT.origin,
        .phase = (r->phase + 2) % 6, /* The common gate selects the last stamp of the triplet. */
        .prime = 0xa0000000u | PSB_PRIME_ADDRESS, .sp_age = r->sp_age,
        .tap_age = r->tap_age, .address = psb_observer(r)};
    const uint32_t offer = inbound ? *psb_pi_offer : 0;
    const uint32_t release = start_sp ? *psb_sp_release : 0;
    const uint32_t tap = r->probe && r->probe != PSB_IRQ_ONLY ? *psb_tap : 0;
    accu_install_code((void *)(uintptr_t)PSB_REPORT.pi_offer, &offer, sizeof offer);
    accu_install_code((void *)(uintptr_t)PSB_REPORT.sp_release, &release, sizeof release);
    accu_install_code((void *)(uintptr_t)PSB_REPORT.cpu_tap, &tap, sizeof tap);
    typedef unsigned (*psb_worker)(struct psb_live *);
    const unsigned error = ((psb_worker)(uintptr_t)PSB_CODE)(&PSB_LIVE);
    r->trace = PSB_LIVE.trace;
    if (error) {
        r->flags = PSB_BAD_SETUP;
        return;
    }

    /* An SP-local word arm returns on its SP marker, possibly while PI
       is still busy. Record raw MI before waiting for final device state. */
    r->mi_at_return = *mi;
    if (r->rsp_tap && inbound) {
        const uint32_t begin = TICKS_READ();
        while (!(*mi & MI_PI) && TICKS_READ() - begin < 4000) {}
        if (!(*mi & MI_PI)) {
            r->flags = PSB_BAD_SETUP;
            return;
        }
    }
    r->pi_end = psb_state();
    const uint32_t begin = TICKS_READ();
    while (!(psb_sp[4] & SP_STATUS_HALTED) && TICKS_READ() - begin < 1800) {}
    r->sp_status = psb_sp[4];
    r->sp_pc = *psb_pc;
    r->sp_mem = psb_sp[0];
    r->sp_dram = psb_sp[1];
    r->sp_head = psb_dmem[PCR_LOCAL / 4];
    r->sp_tail = psb_dmem[PCR_LOCAL / 4 + 1];
    r->sp_observation = psb_dmem[PCR_RSP_POLL_COUNT / 4];
    r->ri_after = *ri;
    r->mi_before_ack = *mi;
    pi[REG_STATUS] = 2;
    psb_sp[4] = SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_BROKE;
    dma_barrier();
    r->pi_ack = psb_state();
    r->cause_after_ack = cause_read();

    for (unsigned i = 0; i < words + 8; ++i) {
        const uint32_t want = inbound && i >= 4 && i - 4 < words ?
            psb_word(r->source, 4 * (i - 4)) : SENTINEL_WORD;
        /* Index from the first guard to avoid unsigned address wrap. */
        r->mismatch += (buffer - 4)[i] != want;
    }

    r->flags = psb_check_phase(r) | psb_check_tap(r);
    const unsigned count = inbound ? r->bytes : 0;
    if (r->pi_end.dram != PSB_DEST + count || r->pi_end.cart != r->source + count ||
        (r->pi_end.status & 15) != (inbound ? PI_IRQ : 0) || r->pi_ack.status & 15)
        r->flags |= PSB_BAD_PI;
    if ((r->mi_before_ack & (PSB_MI_SP | MI_PI)) != ((start_sp ? PSB_MI_SP : 0) | (inbound ? MI_PI : 0)) ||
        (r->pi_ack.mi & (PSB_MI_SP | MI_PI)) || r->cause_after_ack & IP2 || !(r->trace.cause & IP2))
        r->flags |= PSB_BAD_IRQ;
    if ((r->sp_status & 15) != (start_sp ? 3 : 1) ||
        r->sp_pc != (start_sp ? PSB_REPORT.rsp_break + 4 : PCR_RSP_START) ||
        (sp_dma && (r->sp_mem != PCR_LOCAL + 8 || r->sp_dram != source + 8)) ||
        (r->rsp_tap && sp_dma && r->sp_observation != PSB_SP_WORD && r->sp_observation != PSB_SP_GUARD))
        r->flags |= PSB_BAD_SP;
    if (r->mismatch || src[-1] != PSB_SP_GUARD || src[2] != PSB_SP_GUARD ||
        src[0] != PSB_SP_WORD || src[1] != ~PSB_SP_WORD ||
        psb_dmem[PCR_LOCAL / 4 - 1] != PSB_SP_GUARD || psb_dmem[PCR_LOCAL / 4 + 2] != PSB_SP_GUARD ||
        r->sp_head != (sp_dma ? PSB_SP_WORD : PSB_SP_GUARD) || r->sp_tail != (sp_dma ? ~PSB_SP_WORD : PSB_SP_GUARD))
        r->flags |= PSB_BAD_DATA;
}

static void psb_add(struct psb_plan *plan, unsigned *n, unsigned bytes, unsigned layout, unsigned role,
                    unsigned shift, unsigned sp_age, unsigned tap_age, unsigned phase, unsigned probe,
                    unsigned rsp_tap)
{
    plan[(*n)++] = (struct psb_plan){bytes, sp_age, tap_age, shift, layout, role, phase, probe, rsp_tap};
}

static void psb_crossover(struct psb_plan *plan, unsigned *n, unsigned bytes,
                          unsigned buffer, bool compact)
{
    const unsigned last = psb_final_age[buffer];
    const unsigned word = buffer ? PSB_LATER_WORD : PSB_FIRST_WORD;
    if (compact && !buffer) {
        const unsigned age = psb_corner[0][2];
        for (unsigned role = PSB_SP; role <= PSB_DONOR; ++role)
            psb_add(plan, n, bytes, PSB_SAME, role, 0, age, 0, 0, PSB_IRQ_ONLY, psb_rsp_taps[1]);
    }
    for (unsigned layout = 0; layout < (compact ? 1u : 2u); ++layout)
        for (unsigned order = 0; order < LEN(psb_corner[buffer]); ++order) {
            if (compact && order && order != LEN(psb_corner[buffer]) - 1)
                continue;
            const unsigned age = psb_corner[buffer][order];
            psb_add(plan, n, bytes, layout, PSB_DONOR, 0, age, 0, 0, PSB_IRQ_ONLY, 0);
            for (unsigned role = PSB_PI; role <= PSB_PAIR; ++role) {
                psb_add(plan, n, bytes, layout, role, 0, age, last, 0, PSB_SHAM, 0);
                psb_add(plan, n, bytes, layout, role, 0, age, last, 0, word, 0);
                if (order == 0)
                    psb_add(plan, n, bytes, layout, role, 0, age, psb_old_age[buffer], 0, word, 0);
                if (role != PSB_SP)
                    psb_add(plan, n, bytes, layout, role, 0, age, 0, 0, PSB_IRQ_ONLY, 0);
            }
            if (!order || order == LEN(psb_corner[buffer]) - 1) {
                const unsigned tap = order ? psb_rsp_taps[0] : psb_rsp_taps[2];
                const unsigned when = order ? last : psb_old_age[buffer];
                psb_add(plan, n, bytes, layout, PSB_PAIR, 0, age, when, 0, word, tap);
                if (compact)
                    psb_add(plan, n, bytes, layout, PSB_PAIR, 0, age, 0, 0, PSB_IRQ_ONLY, tap);
            }
            if (compact)
                continue;
            const unsigned probes[] = {PSB_STATUS, PSB_MI, PSB_CART, PSB_DRAM};
            for (unsigned i = 0; i < LEN(probes); ++i)
                psb_add(plan, n, bytes, layout, PSB_PAIR, 0, age, last, 0, probes[i], 0);
            for (unsigned i = 0; i < LEN(psb_rsp_taps); ++i) {
                const unsigned tap = psb_rsp_taps[i];
                psb_add(plan, n, bytes, layout, PSB_SP, 0, age, 0, 0, PSB_IRQ_ONLY, tap);
                psb_add(plan, n, bytes, layout, PSB_PAIR, 0, age, 0, 0, PSB_IRQ_ONLY, tap);
                psb_add(plan, n, bytes, layout, PSB_DONOR, 0, age, 0, 0, PSB_IRQ_ONLY, tap);
            }
        }
}

static unsigned psb_plan(struct psb_plan *plan, bool compact)
{
    unsigned n = 0;
    for (unsigned length = 0; length < 2; ++length) {
        const unsigned bytes = 128 * (length + 1);
        for (unsigned buffer = 0; buffer <= length; ++buffer) {
            const unsigned word = buffer ? PSB_LATER_WORD : PSB_FIRST_WORD;
            const unsigned last = psb_final_age[buffer];
            /* Keep the launch residue, cartridge start, destination and
               first gated offer identical across both PI lengths. */
            psb_add(plan, &n, bytes, PSB_SAME, PSB_PI, 0, 16, last - 40, 0, word, 0);
            psb_add(plan, &n, bytes, PSB_SAME, PSB_PI, 0, 16, last + 80, 0, word, 0);
            for (unsigned i = 0; i < LEN(psb_stage_age[buffer]); ++i) {
                const unsigned age = psb_stage_age[buffer][i];
                if (compact && age != psb_old_age[buffer])
                    continue;
                if (age != last - 40 && age != last + 80)
                    psb_add(plan, &n, bytes, PSB_SAME, PSB_PI, 0, 16, age, 0, word, 0);
                psb_add(plan, &n, bytes, PSB_SAME, PSB_PI, 0, 16, age, 0, PSB_CART, 0);
                psb_add(plan, &n, bytes, PSB_SAME, PSB_PI, PAGE_BYTES - CROSS_AT, 16, age, 0, PSB_CART, 0);
            }
            if (!compact) {
                const unsigned probes[] = {PSB_SHAM, PSB_DRAM, PSB_STATUS, PSB_MI, PSB_IRQ_ONLY};
                for (unsigned i = 0; i < LEN(probes); ++i)
                    psb_add(plan, &n, bytes, PSB_SAME, PSB_PI, 0, 16, probes[i] == PSB_IRQ_ONLY ? 0 : last, 0, probes[i], 0);
                psb_add(plan, &n, bytes, PSB_SAME, PSB_PI, 0, 16, last + 80, 2, word, 0);
            }
            psb_crossover(plan, &n, bytes, buffer, compact);
        }
    }
    return n;
}

static unsigned psb_grade(const struct psb_row *r)
{
    if (r->layout == PSB_SAME && r->sp_age == psb_corner[0][2] && r->rsp_tap == psb_rsp_taps[1] &&
        (r->role == PSB_SP || r->role == PSB_PAIR)) {
        /* At this opening the SP-only probe sees the qword. The paired
           probe sees its guard while PI publishes its first buffer. */
        if (r->trace.sp[0] - r->trace.pi[0] != r->sp_age + 31)
            return PSB_BAD_PHASE;
        if (r->sp_observation != (r->role == PSB_PAIR ? PSB_SP_GUARD : PSB_SP_WORD))
            return PSB_BAD_ORDER;
    }
    const bool first = r->probe == PSB_FIRST_WORD;
    const bool word = first || r->probe == PSB_LATER_WORD;
    if (r->role == PSB_PI && r->sp_age == 16 && r->probe == PSB_CART) {
        for (unsigned buffer = 0; buffer < LEN(psb_old_age); ++buffer) {
            if (r->tap_age != psb_old_age[buffer])
                continue;
            /* CART_ADDR may still report the last aligned halfword.
               Both aligned stages are ahead of the crossed-page stage
               at the matched old-data aperture. */
            const bool staged = r->trace.value - r->source >= 128 * (buffer + 1) - 2;
            if (staged != (r->source == PSB_REPORT.cart))
                return PSB_BAD_ORDER;
        }
    }
    if (!word || !psb_pi_active(r->role))
        return 0;

    const unsigned buffer = !first;
    const uint32_t data = psb_word(r->source, first ? 0 : psb_later_word(r->bytes));
    const unsigned last = psb_final_age[buffer];
    /* These PI-only endpoints are separated from the delivery edge.
       Cut samples in the publication aperture still admit OLD or NEW. */
    if (r->role == PSB_PI && r->sp_age == 16) {
        if ((r->tap_age == last - 40 || r->tap_age == psb_old_age[buffer]) &&
            r->trace.value != SENTINEL_WORD)
            return PSB_BAD_ORDER;
        if (r->tap_age == last + 80 && r->trace.value != data)
            return PSB_BAD_ORDER;
    }
    return 0;
}

static uint32_t psb_clocks(const uint32_t from[3], const uint32_t to[3])
{
    return 2 * (to[0] - from[0]) + (to[1] - to[0]) - (from[1] - from[0]);
}

static unsigned psb_order(const struct psb_row *r)
{
    const bool sp_first = r->rsp_tap == psb_rsp_taps[2];
    const struct psb_trace *const t = &r->trace;
    if (!sp_first) {
        const unsigned off = r->probe == PSB_FIRST_WORD ? 0 : psb_later_word(r->bytes);
        /* The dependent NEW PI value is available before SP even leaves
           HALT in this same visit. Its first local sample still reads OLD. */
        return r->trace.value == psb_word(r->source, off) && r->sp_observation == PSB_SP_GUARD &&
            psb_clocks(t->pi, t->close) < psb_clocks(t->pi, t->sp) + 10 ? 0 : PSB_BAD_ORDER;
    }

    /* The paired marker visit executes the same RSP path and publishes its
       qword witness before this CPU tap. Its Cause high is an upper bound,
       rounded out to the following clock of the sampled Count tick. */
    for (unsigned i = 0; i < PSB_REPORT.count; ++i) {
        const struct psb_row *const mark = &PSB_REPORT.rows[i];
        if (mark->role != PSB_PAIR || mark->probe != PSB_IRQ_ONLY || mark->rsp_tap != r->rsp_tap ||
            mark->bytes != r->bytes || mark->layout != r->layout || mark->sp_age != r->sp_age ||
            mark->phase != r->phase)
            continue;
        const struct psb_trace *const m = &mark->trace;
        const uint32_t upper = 2 * (m->irq[1] - m->pi[0]) - (m->pi[1] - m->pi[0] - 1) + 1;
        return !mark->flags && psb_clocks(t->pi, t->sp) == psb_clocks(m->pi, m->sp) &&
            upper < psb_clocks(t->pi, t->tap) + 11 &&
            mark->sp_observation == PSB_SP_WORD && r->sp_observation == PSB_SP_WORD &&
            r->trace.value == SENTINEL_WORD ? 0 : PSB_BAD_ORDER;
    }
    return PSB_BAD_ORDER;
}

static void psb_capture(struct accu_result *result)
{
    PSB_REPORT.elapsed = TICKS_READ() - PSB_REPORT.elapsed;
    accu_probe_capture(PSB_ID, &PSB_REPORT, offsetof(struct psb_packet, rows) +
                       PSB_REPORT.count * sizeof(struct psb_row));
}

#include "pi_sp_handoff.inc"

static void psb_run(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }

    const unsigned profile = accu_test_argument();
    if (profile == PSH_FORWARD || profile == PSH_REVERSE) {
        psh_run(result, profile);
        return;
    }
    const uint32_t entry = TICKS_READ();
    struct psb_plan plan[PSB_CAPACITY];
    const unsigned n = psb_plan(plan, !profile);
    const unsigned bytes = 4 * (psb_end - psb_image);
    PSB_REPORT = (struct psb_packet){.magic = PSB_MAGIC, .version = 3, .stride = sizeof(struct psb_row),
        .expected = n, .profile = profile, .elapsed = entry, .dram = PSB_DEST,
        .code = PSB_CODE, .pi_offer = psb_cpu_pc(psb_pi_offer), .sp_release = psb_cpu_pc(psb_sp_release),
        .cpu_tap = psb_cpu_pc(psb_tap), .live = (uintptr_t)&PSB_LIVE, .rsp_entry = PCR_RSP_START,
        .rsp_offer = psb_rsp_pc(psb_rsp_offer), .rsp_break = psb_rsp_pc(psb_rsp_break)};
    accu_after_cleanup(psb_capture);

    if (n > PSB_CAPACITY || bytes > ACCU_cache_pressure_code_BYTES || psb_rsp_pc(psb_rsp_end) > 4096 ||
        !accu_guard_rcp_origin(&PSB_REPORT.origin) || !psb_prepare(result)) {
        PSB_REPORT.flags = PSB_BAD_SETUP;
        goto done;
    }
    accu_install_code((void *)(uintptr_t)PSB_CODE, psb_image, bytes);
    for (unsigned i = 0; i < (unsigned)(psb_rsp_end - psb_rsp); ++i)
        psb_imem[PCR_RSP_START / 4 + i] = psb_rsp[i];
    dma_barrier();

    for (unsigned i = 0; i < n; ++i) {
        const struct psb_plan *const p = &plan[profile == PSB_REVERSE ? n - 1 - i : i];
        struct psb_row *const r = &PSB_REPORT.rows[PSB_REPORT.count++];
        *r = (struct psb_row){.bytes = p->bytes, .layout = p->layout, .role = p->role,
            .source = PSB_REPORT.cart + p->shift, .sp_age = p->sp_age, .tap_age = p->tap_age,
            .phase = p->phase, .probe = p->probe, .rsp_tap = p->rsp_tap};
        psb_visit(r);
        if (!r->flags)
            r->flags = psb_grade(r);
        PSB_REPORT.flags |= r->flags;
        if (r->flags & PSB_BAD_SETUP)
            break;
    }

    if (!PSB_REPORT.flags) {
        for (unsigned i = 0; i < PSB_REPORT.count; ++i) {
            struct psb_row *const r = &PSB_REPORT.rows[i];
            if (r->role == PSB_PAIR && r->rsp_tap &&
                (r->probe == PSB_FIRST_WORD || r->probe == PSB_LATER_WORD)) {
                r->flags |= psb_order(r);
                PSB_REPORT.flags |= r->flags;
            }
        }
    }

done:
    if (PSB_REPORT.count != PSB_REPORT.expected && !PSB_REPORT.flags)
        PSB_REPORT.flags = PSB_BAD_SETUP;
    accu_exact(result, PSB_REPORT.flags, 0);
}

static const struct accu_parameter_range psb_ranges[] = {
    {PSB_FORWARD, ACCU_RECIPROCAL_COMPACT, 1, "PSB1 reciprocal and compact scopes"},
    {PSH_FORWARD, PSH_REVERSE, 1, "PI buffer handoff with SP data consumer"},
};
static const struct accu_parameters psb_parameters = {.ranges = psb_ranges, .range_count = LEN(psb_ranges)};
const struct accu_test_meta accu_meta_4029 = {.parameters = &psb_parameters};
