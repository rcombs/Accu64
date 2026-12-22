#include "cart_fetch_cursor_layout.h"

enum { PFC_ID = 2515, PFC_MAGIC = 0x50464331 }; /* PFC1 */
enum {
    PFC_NOP, PFC_EARLY, PFC_BEFORE_JR, PFC_DELAY, PFC_BRANCH_NOP, PFC_BRANCH_LW,
    PFC_CACHE_NOP, PFC_CACHE_LW, PFC_ARMS,
};
enum { PFC_ROM_BODIES = PFC_CACHE_NOP, PFC_ROWS = PASSES * CPW_PHASES * PFC_ARMS, PFC_MI_PI = 0x10 };

struct pfc_work {
    uint32_t entry, phase, source, ri[3], before[3], opening[3];
    uint32_t cursor, data, marker, final[4], complete;
};
struct pfc_row {
    uint32_t visit, arm, reference, flags;
    struct pfc_work work;
};
struct pfc_packet {
    uint32_t magic, version, stride, expected, complete, flags, elapsed, profile, qualified;
    uint32_t rom, rom_stride, cached, runner, jump, final_read, source_word, age;
    uint32_t vi_control, h_start, v_start, ri_before, mask_before, mask_after;
    struct accu_cart_identity cart;
    uint32_t pi_timing[2][8];
    struct pfc_row rows[PFC_ROWS];
};
#define PFC_PACKET (*(struct pfc_packet *)ACCU_SCRATCH(probe_packet))
#define PFC_LIVE (*(struct pfc_work *)ACCU_SCRATCH(cop1_zero_live))
#define PFC_PC(symbol) (CPW_CODE + 4 * ((symbol) - pfc_runner))

extern const uint32_t pfc_runner[], pfc_jump[], pfc_final_read[], pfc_cached_sham[], pfc_cached_lw[],
    pfc_bodies[], pfc_bodies_end[];

_Static_assert(PFC_CODE_BYTES <= PFC_CACHED_OFFSET &&
               PFC_CACHED_OFFSET + CPW_BODY_BYTES <= ACCU_cop1_zero_code_BYTES &&
               sizeof PFC_LIVE == PFC_WORK_BYTES && sizeof PFC_LIVE <= ACCU_cop1_zero_live_BYTES &&
               offsetof(struct pfc_work, ri) == PFC_RI && offsetof(struct pfc_work, before) == PFC_BEFORE &&
               offsetof(struct pfc_work, opening) == PFC_OPEN && offsetof(struct pfc_work, cursor) == PFC_SAMPLE &&
               offsetof(struct pfc_work, final) == PFC_FINAL && offsetof(struct pfc_work, complete) == PFC_COMPLETE &&
               sizeof(struct pfc_row) == 96 && offsetof(struct pfc_packet, rows) == 176 &&
               sizeof PFC_PACKET <= ACCU_probe_packet_BYTES, "PFC1 caller, cached control and packet layout");

static bool pfc_rom_matches(uintptr_t rom, unsigned bias)
{
    for (unsigned block = 0; block < PFC_ROM_BODIES; ++block) {
        const unsigned offset = block * FST_ROM_STRIDE;
        const volatile uint32_t *const words = (const volatile uint32_t *)(rom + offset);
        for (unsigned i = 0; i < CPW_BODY_BYTES / 4; ++i)
            if (words[i] != pfc_bodies[(bias + offset) / 4 + i])
                return false;
    }
    return true;
}

/* The CPU fetches instructions from the cartridge. Moving the probe changes the
 * fetch address independently of what the instruction does. */
static unsigned pfc_probe_offset(unsigned arm)
{
    static const uint8_t offsets[PFC_ARMS] = {
        [PFC_EARLY] = PFC_EARLY_PC, [PFC_BEFORE_JR] = PFC_BEFORE_JR_PC, [PFC_DELAY] = PFC_DELAY_PC,
        [PFC_BRANCH_LW] = PFC_BRANCH_DELAY, [PFC_CACHE_NOP] = PFC_BEFORE_JR_PC, [PFC_CACHE_LW] = PFC_BEFORE_JR_PC,
    };
    return offsets[arm];
}

static void pfc_visit(const struct pfc_packet *p, struct pfc_row *r, unsigned phase)
{
    const bool cached = r->arm >= PFC_CACHE_NOP;
    const uintptr_t cart = CPW_ROM_BASE + p->rom;
    const uintptr_t entry = cached ? p->cached : cart + r->arm * p->rom_stride;
    const unsigned offset = pfc_probe_offset(r->arm);
    /* Reference the actual LW opcode, or the corresponding delay
       slot in a ROM sham. Cached arms reference the data source. */
    r->reference = PhysicalAddr((void *)(cached ? cart : entry + (offset ? offset : PFC_DELAY_PC)));
    PFC_LIVE = (struct pfc_work){.entry = entry, .phase = phase, .source = cart};
    ((void (*)(struct pfc_work *))CPW_CODE)(&PFC_LIVE);
    r->work = PFC_LIVE;

    const struct pfc_work *const w = &r->work;
    const uint32_t half = w->opening[1] - w->opening[0] - 1;
    const uint32_t age = w->opening[2] - w->ri[1];
    if (!w->complete || (w->ri[2] & 0x30000) != 0x30000 || w->ri[1] - w->ri[0] > 128 ||
        age < p->age || age > p->age + 96 || half > 1 || w->opening[2] - w->opening[0] != 4 ||
        2 * (w->opening[2] % 3) + half != phase)
        r->flags |= BAD_ANCHOR;
    const uint32_t expected = r->arm == PFC_CACHE_LW ? p->source_word : PFC_SENTINEL;
    if (w->data != expected || w->marker != PFC_COOKIE || (!offset && w->cursor != PFC_SENTINEL))
        r->flags |= BAD_SAMPLE;

    if ((w->before[1] & FST_PI_BUSY_ERROR) || w->before[1] != w->final[1] ||
        ((w->before[2] ^ w->final[3]) & PFC_MI_PI))
        r->flags |= BAD_IRQ;
    if (w->final[0] != w->final[2])
        r->flags |= BAD_SAMPLE;
}

static void pfc_grade(struct pfc_packet *p)
{
    /* Original-console openings are relative to the LW opcode, or
       to the cartridge data address in the cached control. The
       branch-delay sample reaches target+4. The hardware readback
       leaves the order of any intermediate bus reads unobserved. */
    static const uint8_t cursor_delta[PFC_ARMS] = {
        [PFC_EARLY] = 8, [PFC_BEFORE_JR] = 8, [PFC_DELAY] = 4,
        [PFC_BRANCH_LW] = 16, [PFC_CACHE_LW] = 4,
    };
    for (unsigned i = 0; i < p->complete; ++i) {
        struct pfc_row *const r = &p->rows[i];
        const struct pfc_work *const w = &r->work;
        const unsigned offset = pfc_probe_offset(r->arm);
        const uint32_t final = r->arm < PFC_CACHE_NOP ? PhysicalAddr((void *)w->entry) + CPW_BODY_BYTES :
            r->arm == PFC_CACHE_NOP ? w->before[0] : r->reference + 4;

        const uint32_t sample = r->arm == PFC_CACHE_NOP ? w->before[0] : r->reference + cursor_delta[r->arm];
        if (w->final[0] != final || (offset && w->cursor != sample)) {
            r->flags |= BAD_FIT;
            p->flags |= BAD_FIT;
        }
    }
}

static void pfc_capture(struct accu_result *result)
{
    struct pfc_packet *const p = &PFC_PACKET;
    p->elapsed = TICKS_READ() - p->elapsed;
    cpw_pi_timing(p->pi_timing[1]);
    p->mask_after = *mask;
    if (p->mask_before != p->mask_after ||
        memcmp(p->pi_timing[0], p->pi_timing[1], sizeof p->pi_timing[0]))
        p->flags |= BAD_RESTORE;

    if (result->kind != ACCU_FAULT) {
        if (p->qualified && !p->flags && p->complete == p->expected)
            pfc_grade(p);
        accu_exact(result, p->flags, 0);
        accu_exact(result, p->complete, p->expected);
    }
    accu_probe_capture(PFC_ID, p, offsetof(struct pfc_packet, rows) + p->complete * sizeof(struct pfc_row));
}

static void pfc_test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    C0_WRITE_STATUS(C0_STATUS() & ~INTERRUPT_MASK);
    struct pfc_packet *const p = &PFC_PACKET;
    const uint32_t cart = accu_overlay_rom_span(pfc_bodies, 4 * (pfc_bodies_end - pfc_bodies));

    unsigned bias = 0;
    while (bias < FST_ROM_STRIDE && ((cart + bias) & (FST_ROM_PAGE - 1)))
        bias += FST_ROM_COPY;
    *p = (struct pfc_packet){
        .magic = PFC_MAGIC, .version = 1, .stride = sizeof(struct pfc_row), .expected = PFC_ROWS,
        .elapsed = TICKS_READ(), .profile = accu_test_argument(), .cart = *accu_boot_cart_identity(),
        .rom = cart ? cart - CPW_PHYS_ROM + bias : 0, .rom_stride = FST_ROM_STRIDE,
        .cached = CPW_CODE + PFC_CACHED_OFFSET, .runner = CPW_CODE, .jump = PFC_PC(pfc_jump),
        .final_read = PFC_PC(pfc_final_read), .source_word = *pfc_bodies, .age = VWT_AGE,
        .ri_before = *vrc_refresh, .mask_before = *mask,
    };
    cpw_pi_timing(p->pi_timing[0]);
    accu_after_cleanup(pfc_capture);

    if (!quiet() || (*PI_STATUS & FST_PI_BUSY_ERROR) || !(p->ri_before & VRC_REFRESH_ENABLE) ||
        !cart || bias == FST_ROM_STRIDE || !pfc_rom_matches(CPW_ROM_BASE + p->rom, bias)) {
        p->flags |= BAD_SETUP;
        return;
    }
    static const uint32_t dom1[] = {0x40, 0x12, 7, 3};
    p->qualified = p->cart.signature == 0x53437632u && p->cart.firmware_version == 0x00020014u &&
                   p->cart.firmware_revision == 2 && !memcmp(p->pi_timing[0], dom1, sizeof dom1);
    accu_probe_save_video();
    accu_on_cleanup(accu_probe_restore_video);

    if (!accu_probe_quiet_ntsc_video()) {
        p->flags |= BAD_SETUP;
        return;
    }
    p->vi_control = vi[0];
    p->h_start = vi[9];
    p->v_start = vi[10];
    if ((p->vi_control & 3) || p->h_start || p->v_start != EMPTY) {
        p->flags |= BAD_SETUP;
        return;
    }
    accu_install_code((void *)CPW_CODE, pfc_runner, PFC_CODE_BYTES);
    accu_install_code((void *)p->cached, pfc_cached_sham, CPW_BODY_BYTES);

    for (unsigned visit = 0; visit < PASSES; ++visit) {
        const bool reverse = visit ^ p->profile;
        for (unsigned i = 0; i < PFC_ARMS; ++i) {
            const unsigned arm = reverse ? PFC_ARMS - 1 - i : i;
            if (arm >= PFC_CACHE_NOP)
                accu_install_code((void *)p->cached, arm == PFC_CACHE_LW ? pfc_cached_lw : pfc_cached_sham, CPW_BODY_BYTES);
            for (unsigned j = 0; j < CPW_PHASES; ++j) {
                const unsigned phase = reverse ? CPW_PHASES - 1 - j : j;
                struct pfc_row *const r = &p->rows[p->complete++];
                *r = (struct pfc_row){.visit = visit, .arm = arm};
                pfc_visit(p, r, phase);
                p->flags |= r->flags;
            }
        }
    }

    if (!quiet() || (*PI_STATUS & FST_PI_BUSY_ERROR))
        p->flags |= BAD_SETUP;
}

const struct accu_test_meta accu_meta_2515 = {.parameters = &fst_parameters};
