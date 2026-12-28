#include "ifetch_sp_copy_layout.h"
#include "ifetch_sp_loop_timing.h"
#include "report.h"
#include "test_overlay.h"

/* The C2S1 caller supplies a fixed quiet launch and reads back the
   three interior Count stamps and checksum through its return slots. */
enum {
    SCS_MAGIC = 0x53435331, /* SCS1 */
    SCS_FORWARD = 0x44, SCS_REVERSE = 0x48,
};
enum { SCS_ALU, SCS_LOAD, SCS_STORE, SCS_INDEPENDENT, SCS_COPY, SCS_ARMS };
enum { SCS_SOURCES = 2, SCS_BANKS = 2 };
static const uint8_t scs_counts[] __attribute__((section(".rodata.scs_counts"))) = {
    1, 4, 16, SCS_WORDS,
};
static const uint32_t scs_dom1[] = {0x40, 0x12, 7, 3};
enum { SCS_COUNTS = sizeof scs_counts, SCS_CELL = SCS_COUNTS * SCS_ARMS,
       SCS_ROWS = SCS_BANKS * SCS_SOURCES * SCR_PHASES * SCS_CELL };
_Static_assert(SCS_SOURCE + 4 * (SCS_WORDS + 1) <= SCS_DEST - 4 &&
               SCS_DEST + 4 * (SCS_WORDS + 1) <= SCR_DMEM,
               "SCS1 guarded buffers are separate from the fixed instruction image");

struct scs_row {
    uint32_t pc, phase, source, count, arm, flags, clocks;
    struct scr_sample s;
    uint32_t terminal, sp[2], pi[2];
};
struct scs_cart_timing {
    uint32_t cart, first, page, set, saved[4], live[4], restored[4];
};
struct scs_packet {
    uint32_t magic, version, profile, expected, complete, flags, stride;
    uint32_t runner, origin, source, dest;
    struct scs_cart_timing pi;
    uint32_t busy[2], compare[2];
    struct accu_cart_identity identity;
    uint32_t cart_scored;
    struct scs_row rows[SCS_ROWS];
};
#define SCS_PACKET (*(struct scs_packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof SCS_PACKET <= ACCU_probe_packet_BYTES &&
               sizeof(struct scs_row) == 120 && offsetof(struct scs_packet, rows) == 148,
               "SCS1 packet and original SCR1 return slots");

extern const uint32_t scs_body[], scs_slots[], scs_cart_words[];
static volatile uint32_t *const scs_pi = (void *)0xa4600014;
static volatile uint32_t *const scs_source = (void *)SCS_SOURCE;
static volatile uint32_t *const scs_dest = (void *)SCS_DEST;

static uint32_t scs_word(unsigned index)
{
    return 0x5f217f64u ^ (index * 0x183du);
}

static bool scs_loads(unsigned arm)
{
    return arm & SCS_LOAD || arm == SCS_COPY;
}

static bool scs_stores(unsigned arm)
{
    return arm & SCS_STORE || arm == SCS_COPY;
}

static bool scs_prepare_cart(struct scs_cart_timing *p)
{
    const unsigned bytes = SCS_CART_WORDS * sizeof scs_cart_words[0];
    const unsigned phys = accu_overlay_rom_span(scs_cart_words, bytes);
    if (!phys || (phys & 3) || (*PI_STATUS & 15))
        return false;

    /* N64 Programming Manual §27.1: fix Domain 1 latency, pulse,
       page and release timing and preserve the loader's settings. */
    for (unsigned i = 0; i < 4; ++i) {
        p->saved[i] = scs_pi[i];
        scs_pi[i] = scs_dom1[i];
    }
    p->set = 1;
    __asm__ volatile("sync" ::: "memory");
    for (unsigned i = 0; i < 4; ++i) {
        p->live[i] = scs_pi[i];
        if (p->live[i] != scs_dom1[i])
            return false;
    }

    const unsigned aligned = (phys + SCS_PI_PAGE - 1) & ~(SCS_PI_PAGE - 1);
    p->cart = aligned | 0xa0000000u;
    p->first = (aligned - phys) / sizeof scs_cart_words[0];
    const volatile uint32_t *const rom = (void *)(uintptr_t)p->cart;
    for (unsigned i = 0; i < SCS_WORDS; ++i)
        if (rom[i] != SCS_CART_FIRST + (p->first + i) * SCS_CART_STEP)
            return false;
    return !(*PI_STATUS & 15);
}

static bool scs_stage(struct scs_row *r, const uint32_t code[SCR_BODY_BYTES / sizeof(uint32_t)])
{
    if (r->pc == SCR_BODY) {
        accu_install_code((void *)SCR_BODY, code, SCR_BODY_BYTES);
    } else {
        volatile uint32_t *const target = (void *)(uintptr_t)r->pc;
        for (unsigned i = 0; i < SCR_BODY_BYTES / sizeof *code; ++i)
            target[i] = code[i];
    }
    for (int i = -1; i <= SCS_WORDS; ++i) {
        scs_source[i] = scs_word(i + 1);
        scs_dest[i] = ~scs_word(i + 1);
    }
    *(volatile uint32_t *)UncachedAddr((void *)SCR_PRIME) = SCR_PRIME_WORD;
    scr_ledger[0] = SCR_SENTINEL;
    SCR_LIVE.sample = (struct scr_sample){.seed = r->count};
    __asm__ volatile("sync" ::: "memory");
    r->sp[0] = *cbi_sp_status;
    r->pi[0] = *PI_STATUS;
    if (!cbi_halted(r->sp[0]) || (r->pi[0] & 15)) {
        r->flags = SCR_BAD_SETUP;
        return false;
    }
    return true;
}

static void scs_source_address(uint32_t code[], unsigned address)
{
    code[1] = (code[1] & 0xffff0000u) | (address >> 16);
    code[2] = (code[2] & 0xffff0000u) | (address & 0xffffu);
}

static bool scs_prepare(struct scs_row *r, uint32_t code[SCR_BODY_BYTES / sizeof(uint32_t)])
{
    memcpy(code, scs_body, SCR_BODY_BYTES);
    if (r->source != SCS_SOURCE)
        scs_source_address(code, r->source);
    if (scs_loads(r->arm))
        code[SCS_LOAD_OFF / 4] = scs_slots[0];
    if (scs_stores(r->arm))
        code[SCS_STORE_OFF / 4] = scs_slots[r->arm == SCS_COPY ? 2 : 1];
    return scs_stage(r, code);
}

static void scs_launch(uint32_t pc, uint32_t origin, unsigned phase)
{
    /* The warm caller acquires the rising BANK bracket and last RAM
       primer after setup. The SP image uses registers
       alone except for the uncached data operations in the loop. */
    ((void (*)(struct scr_live *, uintptr_t, uint32_t, unsigned))SCR_RUNNER)
        (&SCR_LIVE, pc, origin, phase);
}

static bool scs_collect_timing(struct scs_row *r, uint32_t origin, unsigned bank_age)
{
    r->s = SCR_LIVE.sample;
    r->terminal = SCR_LIVE.early_copy;
    r->sp[1] = *cbi_sp_status;
    r->pi[1] = *PI_STATUS;
    const struct scr_sample *const s = &r->s;
    if (!s->done) {
        r->flags = SCR_BAD_EDGE;
        return false;
    }
    const uint32_t stamps[] = {s->open[0], s->open[1], s->open[2], s->close[0], s->close[1], s->close[2]};
    const unsigned half = s->open[1] - s->open[0] - 1;
    if (!accu_count_phase_cycles(stamps, &r->clocks) ||
        2 * ((s->open[2] - origin) % 3) + half != r->phase)
        r->flags |= SCR_BAD_PHASE;
    if (s->edge[1] - s->edge[0] > 96 || s->open[2] - s->edge[1] < bank_age ||
        s->open[2] - s->edge[0] > bank_age + 128 ||
        (s->ri[0] & (RI_ENABLE | RI_BANK)) != (RI_ENABLE | RI_BANK) ||
        ((s->ri[1] ^ s->ri[0]) & ~RI_BANK) || s->vi || s->prime != SCR_PRIME_WORD)
        r->flags |= SCR_BAD_EDGE;
    if (r->sp[0] != r->sp[1] || r->pi[0] != r->pi[1])
        r->flags |= SCR_BAD_SETUP;
    return true;
}

static void scs_verify(struct scs_row *r, uint32_t cart_first,
                       const uint32_t code[SCR_BODY_BYTES / sizeof(uint32_t)])
{
    const bool load = scs_loads(r->arm), store = scs_stores(r->arm), copy = r->arm == SCS_COPY;
    uint32_t sum = 0;
    for (int i = -1; i <= SCS_WORDS; ++i) {
        const uint32_t seed = scs_word(i + 1);
        uint32_t dest = ~seed;
        if (i >= 0 && i < (int)r->count) {
            const uint32_t word = r->source == SCS_SOURCE ? seed : SCS_CART_FIRST + (cart_first + i) * SCS_CART_STEP;
            sum += load ? word : SCR_PRIME_WORD;
            if (store)
                dest = copy ? word : SCR_PRIME_WORD;
        }
        if (scs_source[i] != seed || scs_dest[i] != dest)
            r->flags |= SCR_BAD_WORD;
    }
    if (r->s.marker != sum)
        r->flags |= SCR_BAD_WORD;
    const volatile uint32_t *const target = (void *)(uintptr_t)(r->pc | 0x20000000u);
    for (unsigned i = 0; i < SCR_BODY_BYTES / sizeof *code; ++i)
        if (target[i] != code[i])
            r->flags |= SCR_BAD_CODE;
}

static void scs_collect(struct scs_row *r, uint32_t origin, uint32_t cart_first,
                        const uint32_t code[SCR_BODY_BYTES / sizeof(uint32_t)], unsigned bank_age)
{
    if (scs_collect_timing(r, origin, bank_age)) {
        scs_verify(r, cart_first, code);
        if (r->s.early != SCR_SENTINEL)
            r->flags |= SCR_BAD_WORD;
    }
}

static void scs_measure(struct scs_row *r, uint32_t origin, unsigned cart_first)
{
    uint32_t code[SCR_BODY_BYTES / sizeof(uint32_t)];
    if (scs_prepare(r, code)) {
        scs_launch(r->pc, origin, r->phase);
        scs_collect(r, origin, cart_first, code, SCR_AGE);
    }
}

static bool scs_matched(const struct scs_row *rows)
{
    uint32_t lower = 0, upper = UINT32_MAX;
    for (unsigned i = 0; i < SCS_ARMS; ++i) {
        const struct scr_sample *const s = &rows[i].s;
        if (rows[i].flags || s->ri[0] != rows[0].s.ri[0])
            return false;
        const uint32_t lo = s->open[2] - s->edge[1], hi = s->open[2] - s->edge[0];
        if (lo > lower)
            lower = lo;
        if (hi < upper)
            upper = hi;
    }
    return lower <= upper;
}

static bool scs_timing(const struct scs_row *r, bool cart, bool cart_scored, unsigned cut, bool grade_padding)
{
    /* Direct NTSC calibration at all six guarded phases. Count runs
       at half PClock (VR4300 UM §6.3.3). The 64-word body can acquire
       additional clocks even with both data slots in their ALU mode. */
    static const uint8_t entry[] = {44, 46, 45, 45, 45, 45};
    const struct scr_sample *const s = &r->s;
    if (s->late - s->open[2] != entry[r->phase] || (grade_padding && s->gpr - r->terminal != 150))
        return false;
    if (r->count == SCS_WORDS || (cart && scs_loads(r->arm) && !cart_scored))
        return true;

    /* Measured totals at 1, 4 and 16, normalized to phase zero.
       The qualified PI tuple alone does not identify a cartridge's
       internal response time, so gate its load totals by firmware. */
    static const uint16_t outer[SCS_SOURCES][SCS_ARMS][SCS_COUNTS - 1] = {
        {{842, 1472, 3992}, {869, 1580, 4424}, {845, 1484, 4040},
         {872, 1592, 4472}, {872, 1592, 4472}},
        {{842, 1472, 3992}, {1055, 2324, 7400}, {845, 1484, 4040},
         {1058, 2336, 7448}, {1058, 2336, 7448}},
    };
    static const uint16_t quiet_body[] = {225, 540, 1800};
    static const uint8_t phase_bias[] = {0, 2, 1};
    const unsigned total = outer[cart][r->arm][cut];
    const unsigned excess = total - outer[cart][SCS_ALU][cut];
    const bool high = r->phase == 0 || r->phase >= 4;
    return r->clocks == total + phase_bias[r->phase % 3] &&
           r->terminal - s->late == quiet_body[cut] + ((excess + high) >> 1) &&
           s->close[0] - s->gpr == 1u + (high ^ (excess & 1u));
}

static void scs_restore_pi(const struct scs_cart_timing *pi)
{
    if (pi->set)
        for (unsigned i = 0; i < 4; ++i)
            scs_pi[i] = pi->saved[i];
}

static bool scs_check_pi_restore(struct scs_cart_timing *pi)
{
    bool restored = true;
    if (pi->set)
        for (unsigned i = 0; i < 4; ++i) {
            pi->restored[i] = scs_pi[i];
            restored &= pi->restored[i] == pi->saved[i];
        }
    return restored;
}

static bool scs_known_cart(struct accu_cart_identity identity)
{
    return identity.signature == 0x53437632u && identity.firmware_version == 0x00020014u &&
           identity.firmware_revision == 2;
}

static void scs_restore(void)
{
    scs_restore_pi(&SCS_PACKET.pi);
    accu_probe_restore_rdp_sp_video();
}

static void scs_capture(struct accu_result *result)
{
    struct scs_packet *const p = &SCS_PACKET;
    p->compare[1] = C0_COMPARE();
    if (p->compare[0] != p->compare[1])
        p->flags |= SCR_BAD_RESTORE;
    if (!scs_check_pi_restore(&p->pi))
        p->flags |= SCR_BAD_RESTORE;
    if (p->flags && result->kind != ACCU_FAULT)
        accu_exact(result, p->flags, 0);
    accu_probe_capture(PROBE_ID, p, offsetof(struct scs_packet, rows) + p->complete * sizeof p->rows[0]);
}

static void scs_run(struct accu_result *result, unsigned profile)
{
    struct accu_scope_selection selection;
    if (!accu_scope_read_selection(&selection) || selection.version != ACCU_SCOPE_CONFIG_VERSION ||
        selection.id != PROBE_ID || selection.parameter != profile || sys_reset_type() != RESET_COLD) {
        accu_skip(result, ACCU_SKIP_BOOT_FIXTURE);
        return;
    }
    struct scs_packet *const p = &SCS_PACKET;
    memset(p, 0, offsetof(struct scs_packet, rows));
    p->magic = SCS_MAGIC;
    p->version = 2;
    p->profile = profile;
    p->expected = SCS_ROWS;
    p->stride = sizeof p->rows[0];
    p->runner = SCR_RUNNER;
    p->source = SCS_SOURCE;
    p->dest = SCS_DEST;
    p->pi.page = SCS_PI_PAGE;
    p->compare[0] = C0_COMPARE();
    accu_after_cleanup(scs_capture);
    if (!accu_probe_claim_rdp_sp_video(result)) {
        p->flags = SCR_BAD_SETUP;
        return;
    }
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    accu_on_cleanup(scs_restore);
    if (!accu_probe_quiet_ntsc_video() || !scs_prepare_cart(&p->pi) ||
        (p->busy[0] = accu_refresh_devices_busy()) || !accu_rdp_entry_phase(&p->origin)) {
        p->flags = SCR_BAD_SETUP;
        return;
    }
    p->identity = *accu_boot_cart_identity();
    p->cart_scored = scs_known_cart(p->identity);
    accu_install_code((void *)SCR_RUNNER, scr_runner, SCR_RUN_BYTES);
    for (unsigned i = 0; i < SCS_ROWS; ++i) {
        const unsigned k = profile == SCS_REVERSE ? SCS_ROWS - 1 - i : i;
        struct scs_row *const r = &p->rows[p->complete++];
        *r = (struct scs_row){
            .pc = k / (SCS_SOURCES * SCR_PHASES * SCS_CELL) ? SCR_IMEM : SCR_DMEM,
            .phase = k / SCS_CELL % SCR_PHASES,
            .source = k / (SCR_PHASES * SCS_CELL) % SCS_SOURCES ? p->pi.cart : SCS_SOURCE,
            .count = scs_counts[k / SCS_ARMS % SCS_COUNTS],
            .arm = k % SCS_ARMS,
        };
        scs_measure(r, p->origin, p->pi.first);
        p->flags |= r->flags;
    }
    for (unsigned i = 0; i < p->complete; i += SCS_ARMS)
        if (!scs_matched(p->rows + i))
            p->flags |= SCR_BAD_MATCH;
    for (unsigned i = 0; i < p->complete; ++i) {
        struct scs_row *const row = &p->rows[i];
        const unsigned k = profile == SCS_REVERSE ? SCS_ROWS - 1 - i : i;
        if (!row->flags && !scs_timing(row, row->source == p->pi.cart, p->cart_scored, k / SCS_ARMS % SCS_COUNTS, true)) {
            row->flags |= CBI_BAD_TIMING;
            p->flags |= CBI_BAD_TIMING;
        }
    }
    p->busy[1] = accu_refresh_devices_busy();
    if (p->busy[1])
        p->flags |= SCR_BAD_SETUP;
    accu_exact(result, p->flags, 0);
}
