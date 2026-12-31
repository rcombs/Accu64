/* The SDP1 Count, BANK, DMA and tag witnesses also apply to this
 * fixed two-slot train. VR4300 UM §§12.2.3–5 and 12.6 distinguish
 * address and data cycles. Vary just the SP word addresses and
 * inspect the whole local window after draining. */
enum {
    SPLN_TEST_ID = 4105, SPLN_MAGIC = 0x53504c4e, /* SPLN */
    SPLN_DD = 0, SPLN_DI, SPLN_ID, SPLN_II, SPLN_ORDERS,
    SPLN_IMEM_FIRST = 3, SPLN_IMEM_REVERSE, SPLN_MIRROR, SPLN_MIRROR_REVERSE,
    SPLN_STATUS_FORMS = 2, SPLN_FIRST_WORD = SIP_WORD, SPLN_LAST_WORD = SIP_RAM,
    SPLN_WORDS = 8,
};

static const uint16_t spln_leads[] = {
    SDP_NO_DMA, 0, 72, 74, 76, 78, 80, 82, 84, 86, SIP_LEAD,
};

struct spln_placement {
    uint8_t first, last, shift;
    bool repaint;
};

static const struct spln_placement spln_placements[] = {
    {0, 8, 0, false}, {0, 12, 0, false}, {4, 8, 0, false}, {4, 12, 0, false},
    {0, 4, 0, false}, {4, 0, 0, false},
    {0, 8, 32, false}, {0, 8, 0, true},
};

enum {
    SPLN_PLACEMENTS = sizeof spln_placements / sizeof spln_placements[0],
    SPLN_LEADS = sizeof spln_leads / sizeof spln_leads[0],
    SPLN_FORMS = SPLN_STATUS_FORMS + SPLN_PLACEMENTS * SPLN_ORDERS * SDP_BOTH,
    SPLN_ROWS = (SPLN_STATUS_FORMS + SPLN_PLACEMENTS * SDP_BOTH) * SPLN_LEADS * PHASES,
};

struct spln_case {
    unsigned order, placement, posts;
};

static struct spln_case spln_case(unsigned form)
{
    if (form < SPLN_STATUS_FORMS)
        return (struct spln_case){0};
    const unsigned body = form - SPLN_STATUS_FORMS;
    return (struct spln_case){
        .order = body / SDP_BOTH % SPLN_ORDERS,
        .placement = body / (SDP_BOTH * SPLN_ORDERS),
        .posts = body % SDP_BOTH + 1,
    };
}

struct spln_row {
    struct sdp_sample sample;
    uint32_t local[2][SPLN_WORDS];
};

struct spln_packet {
    uint32_t magic, version, stride, id, profile, origin, count, expected, flags, elapsed;
    uint32_t local, first_pc, pending_before, pending_after;
    struct spln_row rows[SPLN_ROWS];
};
#define SPLN_PACKET (*(struct spln_packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof SPLN_PACKET + 64 <= ACCU_probe_packet_BYTES &&
               sizeof(struct spln_row) == 148 && offsetof(struct spln_packet, rows) == 56 &&
               (SPLN_STATUS_FORMS + 3 * SPLN_ORDERS * SDP_BOTH) * 6 * PHASES <= SPLN_ROWS,
               "SP post lane scope and packet capacity");

extern const uint32_t accu_spln_data[];

static void spln_install(bool dma, unsigned form, struct spln_case c, unsigned bytes)
{
    uint32_t image[ACCU_grant_release_code_BYTES / 4];
    memcpy(image, accu_sip_start, bytes);
    if (!dma)
        image[accu_sip_offer - accu_sip_start] = 0;
    image[accu_sdp_first_data - accu_sip_start] = accu_spln_data[0];
    image[accu_sdp_last_data - accu_sip_start] = accu_spln_data[1];

    uint32_t *const slots = image + (accu_sip_first - accu_sip_start);
    if (form < SPLN_STATUS_FORMS) {
        const unsigned slot = form * 2;
        slots[slot] = accu_sdp_ops[5];
        slots[slot + 1] = accu_sip_ops[9];
    } else {
        const struct spln_placement *const p = &spln_placements[c.placement];
        const unsigned a = c.order / 2 * SDP_IMEM + p->shift + p->first;
        const unsigned b = c.order % 2 * SDP_IMEM + p->shift + p->last;
        if (c.posts & 1)
            slots[0] = (accu_sdp_ops[2] & 0xffff0000u) | a;
        if (c.posts & 2)
            slots[1] = (accu_sdp_ops[3] & 0xffff0000u) | b;
    }
    install_cut(image, slots + 4, bytes);
}

static volatile uint32_t *spln_window(const struct spln_placement *p, unsigned bank)
{
    return words(SIP_DMEM + p->shift + bank * SDP_IMEM - 8);
}

static uint32_t spln_seed(const struct spln_placement *p, unsigned bank, unsigned word)
{
    return seed(0x600 + bank * SPLN_WORDS + word) ^ (p->repaint ? 0x5b31d46eu : 0);
}

static void spln_visit(struct spln_packet *p, unsigned lead, unsigned f, unsigned phase,
                       struct spln_case c)
{
    const struct spln_placement *const placement = &spln_placements[c.placement];
    struct spln_row *const r = &p->rows[p->count++];
    memset(r, 0, sizeof *r);
    for (unsigned bank = 0; bank < 2; ++bank)
        for (unsigned word = 0; word < SPLN_WORDS; ++word)
            spln_window(placement, bank)[word] = spln_seed(placement, bank, word);
    sdp_prepare_dma(p->local);
    sdp_acquire(&r->sample, p->local, p->origin, lead, phase, f, DMA_MAX,
                f < SPLN_STATUS_FORMS, (struct sdp_peer){0});
    if (r->sample.end_status & DMA_FLAGS)
        return;

    for (unsigned bank = 0; bank < 2; ++bank)
        for (unsigned word = 0; word < SPLN_WORDS; ++word)
            r->local[bank][word] = spln_window(placement, bank)[word];
    if (verify_dma(p->local, lead == SDP_NO_DMA ? 0 : DMA_MAX))
        r->sample.flags |= BAD_DMA;
}

static unsigned spln_score(const struct spln_row *r)
{
    const struct spln_case c = spln_case(r->sample.form);
    const struct spln_placement *const p = &spln_placements[c.placement];
    const unsigned first_bank = c.order / 2, last_bank = c.order % 2;
    const unsigned first_word = 2 + p->first / 4, last_word = 2 + p->last / 4;
    const bool status = r->sample.form < SPLN_STATUS_FORMS;
    if (status && !!(r->sample.value & 4) != sdp_busy(r->sample.lead, r->sample.form != 0))
        return BAD_RETURN;
    const enum sdp_publication map = c.posts == SDP_BOTH ?
        sdp_expected_pair(&r->sample, first_bank, last_bank, false) : c.posts;

    /* The untouched half of the second doubleword takes the same half
       from the first doubleword. A same-doubleword pair copies a word
       onto itself. The half selected by the first SW is independent. */
    const unsigned companion = last_word ^ 1u;
    const unsigned source = (first_word & ~1u) | (companion & 1u);

    for (unsigned bank = 0; bank < 2; ++bank) {
        for (unsigned word = 0; word < SPLN_WORDS; ++word) {
            uint32_t expected = spln_seed(p, bank, word);
            if (bank == first_bank && word == first_word) {
                if (map == SDP_FIRST || map == SDP_PAIR)
                    expected = SPLN_FIRST_WORD;
                if (map == SDP_LAST_AT_FIRST)
                    expected = SPLN_LAST_WORD;
            }
            if (bank == last_bank && word == last_word &&
                (map == SDP_LAST || map == SDP_PAIR || map == SDP_IMEM_LAST_WITH_COPIED_NEIGHBOR))
                expected = SPLN_LAST_WORD;
            if (bank == last_bank && word == companion && map == SDP_IMEM_LAST_WITH_COPIED_NEIGHBOR)
                expected = spln_seed(p, first_bank, source);
            if (r->local[bank][word] != expected)
                return BAD_POST;
        }
    }
    return 0;
}

static bool spln_default(unsigned lead, unsigned form, struct spln_case c)
{
    const bool same_bank = c.order == SPLN_DD || c.order == SPLN_II;
    switch (lead) {
    case SDP_NO_DMA:
    case 0:
    case SIP_LEAD:
        return c.placement == 0 && same_bank;
    case 76:
        if (c.posts == SDP_BOTH)
            return same_bank || c.placement == 0;
        return c.posts && same_bank && c.placement < 2;
    case 78:
        return c.order == SPLN_DD && c.placement == 0 && c.posts == SDP_BOTH;
    case 80:
        return c.order == SPLN_II && c.posts == SDP_BOTH &&
               (c.placement == 0 || c.placement == 1 || c.placement == 5);
    case 82:
    case 84:
        return form < SPLN_STATUS_FORMS ||
               (c.order == SPLN_II && c.placement == 0 && c.posts == SDP_BOTH);
    default:
        return false;
    }
}

static bool spln_selected(unsigned profile, unsigned lead, unsigned form, struct spln_case c)
{
    if (!profile)
        return spln_default(lead, form, c);
    if (profile >= SPLN_MIRROR)
        return (lead == SDP_NO_DMA || !lead || lead == 76 || lead == 80 || lead == 82 || lead == SIP_LEAD) &&
               (c.placement == 0 || c.placement == 1 || c.placement == 5);
    return form < SPLN_STATUS_FORMS || c.order == (profile >= SPLN_IMEM_FIRST ? SPLN_II : SPLN_DD);
}

static void test_sp_post_lanes(struct accu_result *result)
{
    const unsigned profile = accu_test_argument();
    const bool reverse = profile && !(profile & 1);
    const unsigned bytes = 4 * (accu_sip_end - accu_sip_start);
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    C0_WRITE_STATUS(C0_STATUS() & ~0xff01u);
    struct spln_packet *const p = &SPLN_PACKET;
    memset(p, 0, offsetof(struct spln_packet, rows));
    p->magic = SPLN_MAGIC;
    p->version = 1;
    p->stride = sizeof p->rows[0];
    p->id = SPLN_TEST_ID;
    p->profile = profile;
    p->elapsed = TICKS_READ();
    p->local = DMA_DEST + (profile >= SPLN_MIRROR ? SDP_IMEM : 0);
    p->first_pc = pc(accu_sip_first);

    if (bytes > ACCU_grant_release_code_BYTES || !accu_guard_rcp_origin(&p->origin) ||
        (*ri & ~RI_BANK) != RI_CONFIG || accu_refresh_devices_busy() ||
        !accu_probe_claim_sp_video(result)) {
        p->flags = BAD_SETUP;
    } else {
        *words(0xa440000cu) = 0x3ff; /* Park the saved VI comparator before crossing the field. */
        if (!accu_probe_quiet_ntsc_video()) {
            p->flags = BAD_SETUP;
        } else {
            p->pending_before = *mi;
            seed_memory();
            for (unsigned i = 0; i < SPLN_LEADS; ++i) {
                const unsigned lead = spln_leads[ordered(i, SPLN_LEADS, reverse)];
                for (unsigned j = 0; j < SPLN_FORMS; ++j) {
                    const unsigned f = ordered(j, SPLN_FORMS, reverse);
                    const struct spln_case c = spln_case(f);
                    if (!spln_selected(profile, lead, f, c))
                        continue;
                    spln_install(lead != SDP_NO_DMA, f, c, bytes);
                    for (unsigned k = 0; k < PHASES; ++k) {
                        const unsigned phase = ordered(k, PHASES, reverse);
                        p->expected++;
                        spln_visit(p, lead, f, phase, c);
                        if (p->rows[p->count - 1].sample.end_status & DMA_FLAGS)
                            goto finished;
                    }
                }
            }
finished:
            p->pending_after = *mi;
            if (p->pending_after != p->pending_before || accu_refresh_devices_busy())
                p->flags |= BAD_IRQ;
        }
    }
    p->elapsed = TICKS_READ() - p->elapsed;
    if (result->kind != ACCU_FAULT) {
        for (unsigned i = 0; i < p->count; ++i) {
            struct spln_row *const r = &p->rows[i];
            r->sample.flags |= spln_score(r);
            p->flags |= r->sample.flags;
        }
        accu_exact(result, p->flags, 0);
    }
    accu_probe_capture(SPLN_TEST_ID, p, offsetof(struct spln_packet, rows) + p->count * sizeof p->rows[0]);
}

static const struct accu_parameter_range spln_ranges[] = {
    {FORWARD, REVERSE, 1, "DD lane sweep and reciprocal order"},
    {SPLN_IMEM_FIRST, SPLN_IMEM_REVERSE, 1, "II lane sweep and reciprocal order"},
    {SPLN_MIRROR, SPLN_MIRROR_REVERSE, 1, "IMEM DMA with four bank orders and reciprocal order"},
};
static const struct accu_parameters spln_parameters = {.ranges = spln_ranges, .range_count = 3};
const struct accu_test_meta accu_meta_4105 = {.parameters = &spln_parameters};
