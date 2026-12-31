/* AOW1's centered CPU gap writes one candidate SP DMA source word.
 * The fixed issue slots and pre-offer primer are shared with AOW1.
 * VR4300 UM §§12.2.3–5, 12.6.3–4 distinguish CPU request presentation
 * from transfer. The DMA payload can witness a sample of CPU data. */
enum { GSW_ID = 4111, GSW_MAGIC = 0x47535731 }; /* GSW1 */
enum { GSW_FORMS = 4, GSW_DMA_WORDS = DMA_MAX / 4 + 4, GSW_SOURCE_WORDS = DMA_MAX / 4 + 8 };
enum { GSW_BAD_SOURCE = 0x4000, GSW_BAD_COPY = 0x8000 };

static const uint32_t gsw_targets[] = {
    SIP_RAM,
    KSEG1 | ((DMA_SOURCE + DMA_MAX) & PHYS_MASK),
    KSEG1 | ((DMA_SOURCE + 152u) & PHYS_MASK),
    KSEG1 | ((DMA_SOURCE + 256u) & PHYS_MASK),
    KSEG1 | ((DMA_SOURCE + 280u) & PHYS_MASK),
    KSEG1 | ((DMA_SOURCE + 312u) & PHYS_MASK),
};
static const uint16_t gsw_leads[] = {
    SDP_NO_DMA, 0, 32, 36, 38, 39, 40, 41, 44, 48, 49, 50,
    51, 52, 53, 54, 55, 56, 60, SIP_LEAD,
};
enum {
    GSW_GEOMETRIES = sizeof gsw_targets / sizeof *gsw_targets,
    GSW_LEADS = sizeof gsw_leads / sizeof *gsw_leads,
    GSW_ROWS = GSW_LEADS * GSW_FORMS * PHASES,
};

struct gsw_row {
    struct aow_row aow;
    uint32_t source_word, dest[GSW_DMA_WORDS];
};

struct gsw_packet {
    uint32_t magic, version, stride, id, profile, origin, count, expected, flags, elapsed;
    uint32_t local, first_pc, worker_words, sample_pc, initial_status;
    struct gsw_row rows[GSW_ROWS];
};
#define GSW_PACKET (*(struct gsw_packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof GSW_PACKET + 64 <= ACCU_probe_packet_BYTES &&
               sizeof(struct gsw_row) == 536 && offsetof(struct gsw_packet, rows) == 60,
               "GSW1 packet and full DMA destination capture");

static uint32_t gsw_source_base(void)
{
    return KSEG1 | ((DMA_SOURCE - 16) & PHYS_MASK);
}

static void gsw_restore_source(void)
{
    const uint32_t base = gsw_source_base();
    /* Use the same uncached writes in the same order before all variants.
       AOW1's own setup and the fixed primer follow these seed writes. */
    for (unsigned g = 1; g < GSW_GEOMETRIES; ++g)
        *words(gsw_targets[g]) = seed(0x200 + (gsw_targets[g] - base) / 4);
}

static void gsw_readback(struct gsw_row *r, uint32_t target)
{
    const uint32_t base = gsw_source_base();
    struct sdp_sample *const s = &r->aow.sig.post.sample;
    sig_readback_peers(&r->aow.sig, target == SIP_RAM ? SIG_SAME : SIG_NOP);
    r->source_word = *words(target);
    for (unsigned i = 0; i < GSW_SOURCE_WORDS; ++i) {
        const uint32_t address = base + 4 * i;
        const uint32_t expected = address == target ? SDP_RAM_WORD : seed(0x200 + i);
        if (*words(address) != expected)
            s->flags |= GSW_BAD_SOURCE;
    }
    const volatile uint32_t *const dest = words(0xa4000000u + DMA_DEST - 8);
    for (unsigned i = 0; i < GSW_DMA_WORDS; ++i)
        r->dest[i] = dest[i];
}

static void gsw_visit(struct gsw_packet *p, unsigned geo, unsigned lead, unsigned form, unsigned phase)
{
    const enum aow_mode mode = form & 2 ? AOW_OBSERVE : AOW_PARKED;
    const struct aow_fixture fixture = {p->origin, gsw_targets[geo], SDP_RAM_WORD};
    struct gsw_row *const r = &p->rows[p->count++];
    gsw_restore_source();
    aow_acquire(&r->aow, &fixture, lead, mode, phase);
    struct sdp_sample *const s = &r->aow.sig.post.sample;
    s->form = form;
    s->accepted = geo;
    if ((s->end_status & (HALT | DMA_FLAGS)) == HALT)
        gsw_readback(r, fixture.address);
}

/* BEGIN GSW1 SCORE */
static unsigned gsw_release_edge(const struct sdp_sample *s)
{
    /* The first ordinary BUSY sample band is at 39/40 with posts and
       49/50 without. Packet-three data changes at the same runway. */
    const bool phase_one = s->phase % 3 == 1;
    return s->form & 1 ? 40 - phase_one : 49 + phase_one;
}

static bool gsw_copies_store(const struct sdp_sample *s)
{
    /* The packet-two control brackets its earlier change at 0 and 32.
       Each packet-three offset has consecutive samples at its edge. */
    if (s->accepted == 2)
        return s->lead == 0;
    return s->accepted >= 3 && s->lead < gsw_release_edge(s);
}

static unsigned gsw_grade_words(const struct gsw_row *r, uint32_t target, bool updated)
{
    const struct sdp_sample *const s = &r->aow.sig.post.sample;
    const uint32_t source = KSEG1 | (DMA_SOURCE & PHYS_MASK);
    if (r->source_word != SDP_RAM_WORD)
        return GSW_BAD_SOURCE;
    for (unsigned i = 0; i < GSW_DMA_WORDS; ++i) {
        const bool copied = s->lead != SDP_NO_DMA && i >= 2 && i < GSW_DMA_WORDS - 2;
        uint32_t expected = seed(0x100 + i);
        if (copied)
            expected = updated && source + 4 * (i - 2) == target ? SDP_RAM_WORD : seed(0x202 + i);
        if (r->dest[i] != expected)
            return GSW_BAD_COPY;
    }
    return 0;
}

static unsigned gsw_grade_data(const struct gsw_row *r)
{
    const struct sdp_sample *const s = &r->aow.sig.post.sample;
    return gsw_grade_words(r, gsw_targets[s->accepted], gsw_copies_store(s));
}

static unsigned gsw_grade_row(const struct gsw_row *r)
{
    const struct sdp_sample *const s = &r->aow.sig.post.sample;
    const enum aow_mode mode = s->form & 2 ? AOW_OBSERVE : AOW_PARKED;
    const bool posts = s->form & 1;
    const bool both = s->lead >= gsw_release_edge(s);
    const enum sdp_publication map = !posts ? SDP_SEEDS : both ? SDP_PAIR : SDP_LAST;
    return aow_grade_report(&r->aow, mode) | gsw_grade_data(r) |
           sdp_post_check(&r->aow.sig.post, &sdp_forms[SDP_DD], map);
}

static void gsw_score(struct accu_result *result, struct gsw_packet *p)
{
    if (!p->count || p->count != p->expected)
        p->flags |= BAD_SETUP;
    for (unsigned i = 0; i < p->count; ++i) {
        struct gsw_row *const r = &p->rows[i];
        struct sdp_sample *const s = &r->aow.sig.post.sample;
        if (!s->flags)
            s->flags = gsw_grade_row(r);
        p->flags |= s->flags;
    }
    accu_exact(result, p->flags, 0);
    if (p->flags)
        return;
    for (unsigned i = 0; i < p->count; ++i) {
        const struct aow_row *const r = &p->rows[i].aow;
        const struct sdp_sample *const s = &r->sig.post.sample;
        accu_timing_check(result, s->clocks, 5, 5);
        if (!(s->form & 2) || s->lead == SDP_NO_DMA)
            continue;
        const uint64_t bits = aow_history(r);
        const int age = s->offer[0] - r->release[1];
        const int first = 3 * __builtin_clzll(bits) - age;
        const int last = 3 * (63 - __builtin_ctzll(bits)) - age;
        const bool prolonged = s->lead < gsw_release_edge(s);
        accu_timing_check(result, first, -2, 3);
        accu_timing_check(result, last, prolonged ? 49 : 42, prolonged ? 56 : 47);
    }
}
/* END GSW1 SCORE */

static bool gsw_selected(unsigned geo, unsigned lead, unsigned form, bool compact)
{
    if (!compact)
        return true;
    if (lead == SDP_NO_DMA || lead == SIP_LEAD)
        return geo == 3;
    const bool posts = form & 1;
    if (!(form & 2))
        return geo == 3 && (lead == 38 || lead == (posts ? 40 : 50));
    if (geo == 2 && lead == 0)
        return true;
    if (posts)
        return lead >= 38 && lead <= 40;
    return (lead >= 48 && lead <= 50) || (geo == 2 && lead == 32);
}

static void test_sp_gap_source(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    const unsigned profile = accu_test_argument();
    const bool reverse = profile && !(profile & 1);
    const unsigned first = profile ? (profile - 1) / 2 : 0;
    const unsigned geometries = profile ? 1 : GSW_GEOMETRIES;
    const unsigned bytes = 4 * (accu_sip_end - accu_sip_start);
    C0_WRITE_STATUS(C0_STATUS() & ~0xff01u);
    struct gsw_packet *const p = &GSW_PACKET;
    memset(p, 0, offsetof(struct gsw_packet, rows));
    p->magic = GSW_MAGIC;
    p->version = 1;
    p->stride = sizeof p->rows[0];
    p->id = GSW_ID;
    p->profile = profile;
    p->elapsed = TICKS_READ();
    p->local = DMA_DEST;
    p->first_pc = pc(accu_sip_first);
    p->worker_words = accu_aow_worker_end - accu_aow_worker;
    p->sample_pc = 4 * (accu_aow_samples - accu_aow_worker);
    if (first + geometries > GSW_GEOMETRIES || bytes > ACCU_grant_release_code_BYTES ||
        4 * p->worker_words > (SIP_DMEM & 0xfff) - 4 ||
        !accu_guard_rcp_origin(&p->origin) || (*ri & ~RI_BANK) != RI_CONFIG ||
        accu_refresh_devices_busy() || !accu_probe_claim_sp_video(result)) {
        p->flags = BAD_SETUP;
        goto finish;
    }
    *words(sig_registers[SIG_VI]) = SIG_VI_SEED;
    if (!accu_probe_quiet_ntsc_video()) {
        p->flags = BAD_SETUP;
        goto finish;
    }
    p->initial_status = sp[4];
    sig_seed();
    for (unsigned m = 0; m < 2; ++m) {
        const unsigned observe = ordered(m, 2, reverse);
        const enum aow_mode mode = observe ? AOW_OBSERVE : AOW_PARKED;
        if (!aow_install_rsp(p->worker_words, mode)) {
            p->flags |= BAD_CACHE;
            break;
        }
        for (unsigned g = 0; g < geometries; ++g) {
            const unsigned geo = first + ordered(g, geometries, reverse);
            for (unsigned i = 0; i < GSW_LEADS; ++i) {
                const unsigned lead = gsw_leads[ordered(i, GSW_LEADS, reverse)];
                for (unsigned f = 0; f < 2; ++f) {
                    const unsigned form = 2 * observe + ordered(f, 2, reverse);
                    if (!gsw_selected(geo, lead, form, !profile))
                        continue;
                    if (p->expected + PHASES > GSW_ROWS) {
                        p->flags |= BAD_SETUP;
                        goto finish;
                    }
                    p->expected += PHASES;
                    aow_install_cpu(lead != SDP_NO_DMA, SIG_SAME, form & 1, bytes);
                    for (unsigned k = 0; k < PHASES; ++k) {
                        gsw_visit(p, geo, lead, form, ordered(k, PHASES, reverse));
                        if (p->rows[p->count - 1].aow.sig.post.sample.end_status & DMA_FLAGS)
                            goto finish;
                    }
                }
            }
        }
    }
finish:
    p->elapsed = TICKS_READ() - p->elapsed;
    if (result->kind != ACCU_FAULT)
        gsw_score(result, p);
    accu_probe_capture(GSW_ID, p, offsetof(struct gsw_packet, rows) + p->count * sizeof p->rows[0]);
}

static const struct accu_parameter_range gsw_ranges[] = {
    {1, 2, 1, "Independent AOW1 RAM gap, reciprocal orders"},
    {3, 4, 1, "Same source page, adjacent nonalias, reciprocal orders"},
    {5, 6, 1, "Packet-two source +152, reciprocal orders"},
    {7, 8, 1, "Packet-three source +256, reciprocal orders"},
    {9, 10, 1, "Packet-three source +280, reciprocal orders"},
    {11, 12, 1, "Packet-three source +312, reciprocal orders"},
};
static const struct accu_parameters gsw_parameters = {.ranges = gsw_ranges, .range_count = 6};
const struct accu_test_meta accu_meta_4111 = {.parameters = &gsw_parameters};
