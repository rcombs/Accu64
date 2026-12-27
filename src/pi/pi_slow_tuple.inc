#include "pi_slow_tuple_layout.h"

enum { PST_FORWARD = 2, PST_REVERSE = 3, PST_MAGIC = 0x50535431, PST_ROM_WORD = 0x80371240u,
       PST_BAD_TIMING = 64 };
enum { PST_CACHED, PST_SP, PST_SITES };
enum { PST_STOCK, PST_LAT_ODD, PST_PWD_ODD, PST_LAT_FF, PST_PWD_FF, PST_BOTH, PST_SLOW, PST_TUPLES };
/* Domain fields from N64 Programming Manual §27.1 and PR/rcp.h. The
   aligned word stays inside the configured page in every treatment. */
static const uint8_t pst_tuple[PST_TUPLES][4] = {
    [PST_STOCK] = {0x40, 0x12, 7, 3},
    [PST_LAT_ODD] = {0x41, 0x12, 7, 3},
    [PST_PWD_ODD] = {0x40, 0x13, 7, 3},
    [PST_LAT_FF] = {0xff, 0x12, 7, 3},
    [PST_PWD_FF] = {0x40, 0xff, 7, 3},
    [PST_BOTH] = {0xff, 0xff, 7, 3},
    [PST_SLOW] = {0xff, 0xff, 0xf, 3},
};
static const uint8_t pst_visits[] = {
    PST_STOCK, PST_LAT_ODD, PST_PWD_ODD, PST_LAT_FF, PST_PWD_FF, PST_BOTH, PST_SLOW,
    PST_STOCK, PST_SLOW,
};
enum { PST_PAIRS = LEN(pst_visits) * PST_SITES * PRW_PHASES, PST_ROWS = PST_PAIRS * 2 };

struct pst_sample {
    uint32_t open[3], close[3], edge[2], bank[3], inner[2], word, used;
};
struct pst_row {
    uint32_t tuple, site, posted, phase, load, flags, clocks, pi, sp;
    struct pst_sample sample;
};
struct pst_packet {
    uint32_t magic, version, profile, stride, expected, complete, flags, origin;
    uint32_t gate, cached, imem, cart, word, qualified;
    struct accu_cart_identity identity;
    uint32_t saved[8], restored[8], restore_armed;
    uint32_t imem_saved[PST_BODY_BYTES / 4], imem_restored[PST_BODY_BYTES / 4];
    struct prw_state before, after;
    uint32_t observed[PST_TUPLES][4];
    struct pst_row rows[PST_ROWS];
};

#define PST_PACKET (*(struct pst_packet *)ACCU_SCRATCH(probe_packet))
extern const uint32_t pst_gate[], pst_gate_end[], pst_body[], pst_post[], pst_load[];
typedef void pst_worker(struct pst_sample *, uintptr_t, uint32_t, unsigned);
_Static_assert(PST_CODE == ACCU_SCRATCH_BASE + ACCU_cache_pressure_code_OFFSET &&
               PST_BODY_OFFSET + PST_BODY_BYTES <= ACCU_cache_pressure_code_BYTES &&
               sizeof(struct pst_sample) <= ACCU_isolated_fill_live_BYTES &&
               offsetof(struct pst_sample, inner) == PST_INNER &&
               offsetof(struct pst_sample, used) == PST_USED &&
               sizeof(struct pst_row) == 96 && offsetof(struct pst_packet, rows) == 408 &&
               sizeof PST_PACKET <= ACCU_probe_packet_BYTES,
               "PST1 scratch and packet layout");

static bool pst_profile(unsigned profile)
{
    return profile == PST_FORWARD || profile == PST_REVERSE;
}

static void pst_restore(void)
{
    struct pst_packet *const p = &PST_PACKET;
    for (unsigned i = 0; i < 4; ++i)
        pi[DOM1_LAT + i] = p->saved[i];
    prw_timing(p->restored); /* Drain the writes before returning to the runner. */
    accu_probe_restore_sp_video();
}

static void pst_capture(struct accu_result *result)
{
    struct pst_packet *const p = &PST_PACKET;
    if (p->restore_armed) {
        const volatile uint32_t *const imem = (void *)PST_IMEM;
        for (unsigned i = 0; i < LEN(p->imem_restored); ++i)
            p->imem_restored[i] = imem[i];
        if (memcmp(p->saved, p->restored, sizeof p->saved) || pi[REG_STATUS] & 15 ||
            memcmp(p->imem_saved, p->imem_restored, sizeof p->imem_saved))
            p->flags |= BAD_SETUP;
    }
    if (p->flags && result->kind != ACCU_FAULT)
        accu_exact_scored(result, p->flags, PST_BAD_TIMING);
    accu_probe_capture(PRW_ID, p, offsetof(struct pst_packet, rows) + p->complete * sizeof p->rows[0]);
}

static bool pst_apply_tuple(unsigned tuple, uint32_t observed[4])
{
    if (pi[REG_STATUS] & 15)
        return false;
    for (unsigned i = 0; i < 4; ++i)
        pi[DOM1_LAT + i] = pst_tuple[tuple][i];
    bool valid = true;
    for (unsigned i = 0; i < 4; ++i) {
        observed[i] = pi[DOM1_LAT + i];
        valid &= observed[i] == pst_tuple[tuple][i];
    }
    return valid && !(pi[REG_STATUS] & 15);
}

static void pst_measure(const struct pst_packet *p, struct pst_row *r)
{
    const uintptr_t entry = r->site == PST_SP ? p->imem : p->cached;
    uint32_t body[PST_BODY_BYTES / 4];
    memcpy(body, pst_body, sizeof body);
    if (r->posted)
        body[PST_POST_SLOT / 4] = *pst_post;
    if (r->load)
        body[PST_LOAD_SLOT / 4] = *pst_load;
    volatile uint32_t *const target = (void *)entry;
    if (r->site == PST_SP) {
        for (unsigned i = 0; i < LEN(body); ++i)
            target[i] = body[i];
    } else {
        accu_install_code((void *)entry, body, sizeof body);
    }

    struct pst_sample *const live = (void *)ACCU_SCRATCH(isolated_fill_live);
    ((pst_worker *)CODE)(live, entry, p->origin, r->phase);
    r->sample = *live;
    r->pi = pi[REG_STATUS];
    r->sp = *sp;
    const struct pst_sample *const s = &r->sample;
    const uint32_t stamps[] = {s->open[0], s->open[1], s->open[2], s->close[0], s->close[1], s->close[2]};
    const unsigned half = s->open[1] - s->open[0] - 1;
    const unsigned age = s->open[2] - s->edge[1];
    if (!accu_count_phase_cycles(stamps, &r->clocks) ||
        2 * ((s->open[2] - p->origin) % 3) + half != r->phase ||
        (s->bank[0] ^ s->bank[1]) != RI_BANK || s->bank[1] != s->bank[2] ||
        (s->bank[1] & (RI_BANK | RI_ENABLE)) != (RI_BANK | RI_ENABLE) ||
        ((s->bank[1] ^ p->before.ri) & ~RI_BANK) ||
        !((s->edge[1] - s->edge[0]) && s->edge[1] - s->edge[0] <= 80) ||
        age < PST_LEAD || age > PST_LEAD + 64 || s->close[2] - s->edge[0] > 1600 ||
        s->inner[0] - s->open[2] > s->inner[1] - s->open[2] ||
        s->inner[1] - s->open[2] > s->close[0] - s->open[2])
        r->flags |= BAD_PHASE;
    const uint32_t word = r->load ? p->word : PST_SEED;
    const volatile uint32_t *const checked = (void *)(entry | 0x20000000u);
    if (s->word != word || s->used != (word ^ PST_SALT))
        r->flags |= BAD_DATA;
    for (unsigned i = 0; i < LEN(body); ++i)
        if (checked[i] != body[i])
            r->flags |= BAD_DATA;
    if ((r->pi & 15) || r->sp != p->before.sp || (*mi & MI_PI))
        r->flags |= BAD_SETUP;
}

static void pst_grade(struct pst_packet *p)
{
    /* The matched direct-SC64 clocks repeat every three CPU phases.
       With a halted IMEM caller, the next SP fetch resolves at a
       different boundary than the hot KSEG0 successor. */
    static const uint16_t cached[PST_TUPLES][3] = {
        {214, 214, 215}, {215, 216, 216}, {217, 217, 218},
        {500, 501, 501}, {925, 925, 926}, {1211, 1212, 1212}, {1211, 1212, 1212},
    };
    static const uint16_t imem[PST_TUPLES] = {213, 216, 216, 501, 924, 1212, 1212};
    static const uint16_t posted_cached[2][3] = {{220, 220, 219}, {1217, 1218, 1217}};
    static const uint16_t posted_imem[2] = {216, 1215};
    static const uint8_t imem_sham[3] = {212, 211, 213};
    for (unsigned i = 0; i < p->complete; i += 2) {
        struct pst_row *const a = &p->rows[i];
        struct pst_row *const b = a + 1;
        struct pst_row *const load = a->load ? a : b;
        struct pst_row *const sham = a->load ? b : a;
        const unsigned phase = load->phase % 3;
        const bool sp_site = load->site == PST_SP;
        const int blank = sp_site ? imem_sham[phase] + 3 * load->posted : 10;
        if (!accu_timing_in_range(sham->clocks, blank, blank))
            sham->flags |= PST_BAD_TIMING;
        if (p->qualified) {
            const unsigned slow = load->tuple == PST_SLOW;
            const int expected = load->posted ? (sp_site ? posted_imem[slow] : posted_cached[slow][phase]) :
                                                (sp_site ? imem[load->tuple] : cached[load->tuple][phase]);
            if (!accu_timing_in_range((int)load->clocks - (int)sham->clocks, expected, expected))
                load->flags |= PST_BAD_TIMING;
        }
        p->flags |= sham->flags | load->flags;
    }
}

static bool pst_match(const struct pst_row *a, const struct pst_row *b)
{
    const uint32_t a_lo = a->sample.open[2] - a->sample.edge[1];
    const uint32_t a_hi = a->sample.open[2] - a->sample.edge[0];
    const uint32_t b_lo = b->sample.open[2] - b->sample.edge[1];
    const uint32_t b_hi = b->sample.open[2] - b->sample.edge[0];
    return a_lo <= b_hi && b_lo <= a_hi;
}

static void pst_test(struct accu_result *result, unsigned profile)
{
    struct pst_packet *const p = &PST_PACKET;
    *p = (struct pst_packet){
        .magic = PST_MAGIC, .version = 1, .profile = profile, .stride = sizeof p->rows[0],
        .expected = PST_ROWS, .gate = PST_CODE, .cached = PST_CODE + PST_BODY_OFFSET,
        .imem = PST_IMEM, .cart = PRW_ROM, .word = PST_ROM_WORD,
        .identity = *accu_boot_cart_identity(),
    };
    p->qualified = p->identity.signature == 0x53437632u && p->identity.firmware_version == 0x00020014u &&
                   p->identity.firmware_revision == 2;
    status_write(C0_STATUS() & ~0xff01u);
    accu_after_cleanup(pst_capture);
    if (!accu_probe_claim_sp_video(result) || !accu_probe_quiet_ntsc_video()) {
        p->flags = BAD_SETUP;
        goto done;
    }
    p->before = prw_state();
    if (!prw_quiet(&p->before) || !accu_rdp_entry_phase(&p->origin)) {
        p->flags = BAD_SETUP;
        goto done;
    }
    prw_timing(p->saved);
    const volatile uint32_t *const imem = (void *)PST_IMEM;
    for (unsigned i = 0; i < LEN(p->imem_saved); ++i)
        p->imem_saved[i] = imem[i];
    p->restore_armed = 1;
    accu_on_cleanup(pst_restore);
    if (4 * (pst_gate_end - pst_gate) != PST_BODY_OFFSET ||
        *(const volatile uint32_t *)(uintptr_t)p->cart != p->word) {
        p->flags = BAD_DATA;
        goto done;
    }
    accu_install_code(CODE, pst_gate, PST_BODY_OFFSET);
    accu_install_code(CODE + PST_BODY_OFFSET, pst_body, PST_BODY_BYTES);
    unsigned current = PST_TUPLES;
    for (unsigned i = 0; i < PST_ROWS; ++i) {
        const unsigned k = profile == PST_REVERSE ? PST_ROWS - 1 - i : i;
        const unsigned visit = k / (2 * PRW_PHASES * PST_SITES);
        const unsigned tuple = pst_visits[visit];
        if (current != tuple && !pst_apply_tuple(tuple, p->observed[tuple])) {
            p->flags |= BAD_SETUP;
            goto done;
        }
        current = tuple;
        struct pst_row *const r = &p->rows[p->complete++];
        *r = (struct pst_row){.tuple = tuple, .site = k / (2 * PRW_PHASES) % PST_SITES,
                              .posted = visit >= PST_TUPLES, .phase = k / 2 % PRW_PHASES, .load = k & 1};
        pst_measure(p, r);
        p->flags |= r->flags;
    }
    for (unsigned i = 0; i < p->complete; i += 2)
        if (!pst_match(&p->rows[i], &p->rows[i + 1]))
            p->flags |= BAD_PHASE;
    p->after = prw_state();
    if (!prw_quiet(&p->after) || p->before.sp != p->after.sp || (p->before.ri ^ p->after.ri) & ~RI_BANK)
        p->flags |= BAD_SETUP;
done:
    if (!p->flags && p->complete == p->expected)
        pst_grade(p);
    accu_exact_scored(result, p->flags, PST_BAD_TIMING);
}
