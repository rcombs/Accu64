/* Keep SIP1's offer, warmed opening and quiet readback. This cohort
 * distinguishes replacement of address and data across the two SP banks.
 * VR4300 UM §§12.2.3–5 and 12.6 distinguish bus issue from acceptance.
 * Settled SP memory is the observation here. */
enum {
    SDP_TEST_ID = 4103, SDP_MAGIC = 0x53445031, /* SDP1 */
    SDP_IMEM = 0x1000, SDP_BOTH = 3, SDP_STATUS = 0xff,
    SDP_NO_DMA = 0xffff, SDP_MIRROR = 3, SDP_MIRROR_REVERSE = 4,
};

static const uint16_t sdp_leads[] = {
    SDP_NO_DMA, 0, 32, 56, 64, 66, 68, 70, 72, 74, 76, 78, 80, 82, 84,
    86, 88, 92, 96, 98, 104, 112, SIP_LEAD,
};

struct sdp_form {
    uint8_t posts, first_bank, last_bank, last_slot;
    bool ram;
};

enum sdp_visit_form {
    SDP_BUSY_FIRST, SDP_BUSY_THIRD, SDP_FIRST_D, SDP_FIRST_I, SDP_LAST_D, SDP_LAST_I,
    SDP_DD, SDP_DI, SDP_ID, SDP_II, SDP_DI_GAP, SDP_ID_GAP, SDP_DI_RAM, SDP_ID_RAM,
};

static const struct sdp_form sdp_forms[] = {
    [SDP_BUSY_FIRST] = {SDP_STATUS, 0, 0, 0, false},
    [SDP_BUSY_THIRD] = {SDP_STATUS, 0, 0, 2, false},
    [SDP_FIRST_D] = {1, 0, 0, 1, false}, [SDP_FIRST_I] = {1, 1, 1, 1, false},
    [SDP_LAST_D] = {2, 0, 0, 1, false}, [SDP_LAST_I] = {2, 1, 1, 1, false},
    [SDP_DD] = {SDP_BOTH, 0, 0, 1, false}, [SDP_DI] = {SDP_BOTH, 0, 1, 1, false},
    [SDP_ID] = {SDP_BOTH, 1, 0, 1, false}, [SDP_II] = {SDP_BOTH, 1, 1, 1, false},
    [SDP_DI_GAP] = {SDP_BOTH, 0, 1, 2, false}, [SDP_ID_GAP] = {SDP_BOTH, 1, 0, 2, false},
    [SDP_DI_RAM] = {SDP_BOTH, 0, 1, 2, true}, [SDP_ID_RAM] = {SDP_BOTH, 1, 0, 2, true},
};

enum {
    SDP_LEADS = sizeof sdp_leads / sizeof sdp_leads[0],
    SDP_FORMS = sizeof sdp_forms / sizeof sdp_forms[0],
    SDP_ROWS = SDP_LEADS * SDP_FORMS * PHASES,
};

struct sdp_peer { uint32_t addr, data; };

struct sdp_sample {
    uint16_t lead;
    uint8_t form, requested_phase, phase, accepted;
    uint16_t flags;
    uint32_t bank[4], offer[2], stamp[6], clocks, value;
    uint32_t begin_mem, begin_dram, end_status, end_mem, end_dram;
};

struct sdp_row {
    struct sdp_sample sample;
    uint32_t local[2][5], guards, ram;
};

struct sdp_packet {
    uint32_t magic, version, stride, id, profile, origin, count, expected, flags, elapsed;
    uint32_t local, first_pc, pending_before, pending_after;
    struct sdp_row rows[SDP_ROWS];
};
#define SDP_PACKET (*(struct sdp_packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof SDP_PACKET + 64 <= ACCU_probe_packet_BYTES &&
               sizeof(struct sdp_sample) == 84 && sizeof(struct sdp_row) == 132 && offsetof(struct sdp_packet, rows) == 56,
               "SDP1 packet layout and mailbox capacity");

extern const uint32_t accu_sdp_first_data[], accu_sdp_last_data[], accu_sdp_ops[];

static void sdp_install_offer(uint32_t offer, const struct sdp_form *form, unsigned bytes)
{
    uint32_t image[ACCU_grant_release_code_BYTES / 4];
    memcpy(image, accu_sip_start, bytes);
    image[accu_sip_offer - accu_sip_start] = offer;
    image[accu_sdp_first_data - accu_sip_start] = accu_sdp_ops[0];
    image[accu_sdp_last_data - accu_sip_start] = accu_sdp_ops[1];

    uint32_t *const slots = image + (accu_sip_first - accu_sip_start);
    if (form->posts == SDP_STATUS) {
        slots[form->last_slot] = accu_sdp_ops[5];
        slots[form->last_slot + 1] = accu_sip_ops[9];
    } else {
        if (form->posts & 1)
            slots[0] = accu_sdp_ops[2] | form->first_bank * SDP_IMEM;
        if (form->ram)
            slots[1] = accu_sdp_ops[4];
        if (form->posts & 2)
            slots[form->last_slot] = accu_sdp_ops[3] | form->last_bank * SDP_IMEM;
    }
    install_cut(image, slots + 4, bytes);
}

static void sdp_install(bool dma, const struct sdp_form *form, unsigned bytes)
{
    sdp_install_offer(dma ? *accu_sip_offer : 0, form, bytes);
}

static volatile uint32_t *sdp_bank(unsigned bank)
{
    return words(SIP_DMEM + bank * SDP_IMEM - 4);
}

static uint32_t sdp_seed(unsigned bank, unsigned lane)
{
    return seed(0x500 + bank * 8 + lane);
}

static void sdp_prepare_dma_span_at(unsigned local, unsigned capacity, unsigned source)
{
    for (unsigned i = 0; i < (capacity + 16) / 4; ++i)
        words(0xa4000000u + local - 8)[i] = seed(0x100 + i);
    sp[0] = local;
    sp[1] = source;
    __asm__ volatile("sync" ::: "memory");
    (void)sp[4];
}

static void sdp_prepare_dma_span(unsigned local, unsigned capacity)
{
    sdp_prepare_dma_span_at(local, capacity, DMA_SOURCE & PHYS_MASK);
}

static void sdp_prepare_dma(unsigned local)
{
    sdp_prepare_dma_span(local, DMA_MAX);
}

static void sdp_prepare_posts(void)
{
    for (unsigned bank = 0; bank < 2; ++bank)
        for (unsigned lane = 0; lane < 5; ++lane)
            sdp_bank(bank)[lane] = sdp_seed(bank, lane);
}

static void sdp_prepare_span_at(unsigned local, unsigned capacity, unsigned source)
{
    sdp_prepare_posts();
    *words(SIP_RAM) = seed(0x404);
    sdp_prepare_dma_span_at(local, capacity, source);
}

static void sdp_prepare_span(unsigned local, unsigned capacity)
{
    sdp_prepare_span_at(local, capacity, DMA_SOURCE & PHYS_MASK);
}

static void sdp_prepare(unsigned local)
{
    sdp_prepare_span(local, DMA_MAX);
}

static void sdp_read_posts(struct sdp_row *r, const struct sdp_form *form)
{
    for (unsigned bank = 0; bank < 2; ++bank) {
        for (unsigned lane = 0; lane < 5; ++lane)
            r->local[bank][lane] = sdp_bank(bank)[lane];
    }
    if ((form->posts & 1) && r->local[form->first_bank][1] == SDP_FIRST_WORD)
        r->sample.accepted |= 1;
    if ((form->posts & 2) && r->local[form->last_bank][3] == SDP_LAST_WORD)
        r->sample.accepted |= 2;
}

static void sdp_read_ram(struct sdp_row *r, const struct sdp_form *form)
{
    for (unsigned i = 0; i < 8; ++i) {
        const uint32_t got = words(SIP_RAM - 16)[i];
        if (i == 4)
            r->ram = got;
        if (got != (form->ram && i == 4 ? SDP_RAM_WORD : seed(0x400 + i)))
            r->guards |= 1u << (16 + i);
    }
    if (r->guards >> 16)
        r->sample.flags |= BAD_RAM;
}

static void sdp_acquire(struct sdp_sample *r, unsigned local, unsigned origin,
                        unsigned lead, unsigned phase, unsigned form, unsigned dma_bytes,
                        bool status, struct sdp_peer peer)
{
    const bool dma = lead != SDP_NO_DMA;
    const unsigned runway = dma ? lead : 0;
    /* The address reads expose the old DMA cursors until the new offer.
       A sham preserves them, while an active transfer reaches its end. */
    const uint32_t begin_mem = sp[0], begin_dram = sp[1];
    LIVE = (struct live){.origin = origin, .phase = phase,
        .runway = pc(accu_sip_open) - 4 * runway, .length = dma_bytes - 1,
        .peer_addr = peer.addr, .peer_data = peer.data};
    ((void (*)(struct live *))SIP_CODE)(&LIVE);

    *r = (struct sdp_sample){.lead = lead, .form = form, .requested_phase = phase, .value = LIVE.value,
        .begin_mem = begin_mem, .begin_dram = begin_dram};
    memcpy(r->bank, LIVE.bank, sizeof r->bank);
    memcpy(r->offer, LIVE.offer, sizeof r->offer);
    memcpy(r->stamp, LIVE.stamp, sizeof r->stamp);
    const uint32_t start = TICKS_READ();
    while ((sp[4] & DMA_FLAGS) && TICKS_READ() - start < TICKS_FROM_MS(2)) {}
    r->end_status = sp[4];
    r->end_mem = sp[0];
    r->end_dram = sp[1];
    if (!(r->end_status & DMA_FLAGS))
        r->bank[3] = *ri;

    const uint32_t *const t = r->stamp, *const b = r->bank;
    if (!accu_count_phase_cycles(t, &r->clocks) ||
        b[1] - b[0] > 96 || b[2] != (RI_CONFIG | RI_BANK) || b[3] != b[2] ||
        r->offer[0] - b[1] < SIP_RI_AGE || r->offer[1] - r->offer[0] != 2 ||
        /* The last opening tap is 12 clocks plus the cached runway
         * after the trailing offer tap. All runways have even length. */
        t[2] - r->offer[1] != 6 + runway / 2 || t[5] - b[0] > 800)
        r->flags |= BAD_OPEN;
    else
        r->phase = accu_count_phase_unwrap(2 * ((t[2] - origin) % 3) + t[1] - t[0] - 1,
                                           t[2], origin) % PHASES;
    const unsigned expected_phase = accu_count_phase_unwrap(phase + runway + 2,
                                                            t[2], origin) % PHASES;
    if (r->phase != expected_phase)
        r->flags |= BAD_OPEN;
    if (LIVE.bad_tags)
        r->flags |= BAD_CACHE;
    if ((r->end_status & (HALT | DMA_FLAGS)) != HALT ||
        r->end_mem != (dma ? local + dma_bytes : begin_mem) ||
        r->end_dram != (dma ? (DMA_SOURCE & PHYS_MASK) + dma_bytes : begin_dram))
        r->flags |= BAD_DMA;
    if (status && (r->value & (HALT | 8)) != HALT)
        r->flags |= BAD_RETURN;
}

static void sdp_visit(struct sdp_packet *p, unsigned lead, unsigned f, unsigned phase)
{
    const struct sdp_form *const form = &sdp_forms[f];
    struct sdp_row *const r = &p->rows[p->count++];
    memset(r, 0, sizeof *r);
    sdp_prepare(p->local);
    sdp_acquire(&r->sample, p->local, p->origin, lead, phase, f, DMA_MAX,
                form->posts == SDP_STATUS, (struct sdp_peer){0});
    if (!(r->sample.end_status & DMA_FLAGS)) {
        sdp_read_posts(r, form);
        if (verify_dma(p->local, lead == SDP_NO_DMA ? 0 : DMA_MAX))
            r->sample.flags |= BAD_DMA;
        sdp_read_ram(r, form);
    }
}

enum sdp_publication {
    SDP_SEEDS, SDP_FIRST, SDP_LAST, SDP_PAIR,
    SDP_LAST_AT_FIRST, SDP_IMEM_LAST_WITH_COPIED_NEIGHBOR,
};

static enum sdp_publication sdp_expected_pair(const struct sdp_sample *sample,
                                              unsigned first_bank, unsigned last_bank, bool ram)
{
    if (sample->lead >= 84)
        return SDP_PAIR;
    if (ram)
        return sample->lead >= 56 ? SDP_PAIR : SDP_LAST;
    if (sample->lead < 76)
        return SDP_LAST;

    /* At release, address and payload can resolve from different posts.
     * The independently primed DMA destination bank gives the same map. */
    const unsigned residue = sample->phase % 3;
    if (!first_bank) {
        if (sample->lead == 76)
            return SDP_LAST_AT_FIRST;
        if (sample->lead == 78 && residue != 1)
            return SDP_FIRST;
        return SDP_PAIR;
    }
    if (sample->lead == 82)
        return SDP_FIRST;
    if (sample->lead == 80 && residue != 2)
        return SDP_LAST_AT_FIRST;
    return last_bank ? SDP_IMEM_LAST_WITH_COPIED_NEIGHBOR : SDP_SEEDS;
}

static bool sdp_busy(unsigned lead, bool third)
{
    return lead != SDP_NO_DMA && lead < (third ? 82u : 84u);
}

static unsigned sdp_post_check(const struct sdp_row *r, const struct sdp_form *form,
                               enum sdp_publication map)
{
    for (unsigned bank = 0; bank < 2; ++bank) {
        for (unsigned lane = 0; lane < 5; ++lane) {
            uint32_t expect = sdp_seed(bank, lane);
            if (bank == form->first_bank && lane == 1) {
                if (map == SDP_FIRST || map == SDP_PAIR)
                    expect = SDP_FIRST_WORD;
                if (map == SDP_LAST_AT_FIRST)
                    expect = SDP_LAST_WORD;
            }
            if (bank == form->last_bank && lane == 3 &&
                (map == SDP_LAST || map == SDP_PAIR || map == SDP_IMEM_LAST_WITH_COPIED_NEIGHBOR))
                expect = SDP_LAST_WORD;
            if (bank == 1 && lane == 4 && map == SDP_IMEM_LAST_WITH_COPIED_NEIGHBOR)
                expect = sdp_seed(1, 2);
            if (r->local[bank][lane] != expect)
                return BAD_POST;
        }
    }
    return 0;
}

static unsigned sdp_score(const struct sdp_row *r)
{
    const struct sdp_form *const form = &sdp_forms[r->sample.form];
    if (form->posts == SDP_STATUS) {
        const bool busy = sdp_busy(r->sample.lead, form->last_slot != 0);
        return sdp_post_check(r, form, SDP_SEEDS) | (!!(r->sample.value & 4) != busy ? BAD_RETURN : 0);
    }
    if (form->posts != SDP_BOTH)
        return sdp_post_check(r, form, form->posts);
    return sdp_post_check(r, form, sdp_expected_pair(&r->sample, form->first_bank,
                                                      form->last_bank, form->ram));
}

static bool sdp_default(unsigned lead, unsigned form)
{
    switch (lead) {
    case SDP_NO_DMA:
    case 0:
    case SIP_LEAD:
        return true;
    case 56:
        return form >= SDP_DI_GAP;
    case 76:
        return form >= SDP_DD && form <= SDP_ID_GAP;
    case 78:
        return form == SDP_DD || form == SDP_DI || form == SDP_DI_GAP;
    case 80:
        return form == SDP_ID || form == SDP_II || form == SDP_ID_GAP;
    case 82:
        return form <= SDP_BUSY_THIRD || form == SDP_ID || form == SDP_II || form == SDP_ID_GAP;
    default:
        return false;
    }
}

static void test_sp_post_survivor(struct accu_result *result)
{
    const unsigned profile = accu_test_argument();
    const bool reverse = profile == REVERSE || profile == SDP_MIRROR_REVERSE;
    const unsigned bytes = 4 * (accu_sip_end - accu_sip_start);
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    C0_WRITE_STATUS(C0_STATUS() & ~0xff01u);
    struct sdp_packet *const p = &SDP_PACKET;
    memset(p, 0, offsetof(struct sdp_packet, rows));
    p->magic = SDP_MAGIC;
    p->version = 2;
    p->stride = sizeof p->rows[0];
    p->id = SDP_TEST_ID;
    p->profile = profile;
    p->elapsed = TICKS_READ();
    p->local = DMA_DEST + (profile >= SDP_MIRROR ? SDP_IMEM : 0);
    p->first_pc = pc(accu_sip_first);
    if (bytes > ACCU_grant_release_code_BYTES || !accu_guard_rcp_origin(&p->origin) ||
        (*ri & ~RI_BANK) != RI_CONFIG || accu_refresh_devices_busy() ||
        !accu_probe_claim_sp_video(result) || !accu_probe_quiet_ntsc_video()) {
        p->flags = BAD_SETUP;
    } else {
        p->pending_before = *mi;
        seed_memory();
        for (unsigned i = 0; i < SDP_LEADS; ++i) {
            const unsigned lead = sdp_leads[ordered(i, SDP_LEADS, reverse)];
            for (unsigned j = 0; j < SDP_FORMS; ++j) {
                const unsigned f = ordered(j, SDP_FORMS, reverse);
                if (!profile && !sdp_default(lead, f))
                    continue;
                sdp_install(lead != SDP_NO_DMA, &sdp_forms[f], bytes);
                for (unsigned k = 0; k < PHASES; ++k) {
                    const unsigned phase = ordered(k, PHASES, reverse);
                    p->expected++;
                    sdp_visit(p, lead, f, phase);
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
    p->elapsed = TICKS_READ() - p->elapsed;
    if (result->kind != ACCU_FAULT) {
        for (unsigned i = 0; i < p->count; ++i) {
            struct sdp_row *const r = &p->rows[i];
            r->sample.flags |= sdp_score(r);
            p->flags |= r->sample.flags;
        }
        accu_exact(result, p->flags, 0);
    }
    accu_probe_capture(SDP_TEST_ID, p, offsetof(struct sdp_packet, rows) + p->count * sizeof p->rows[0]);
}

static const struct accu_parameter_range sdp_ranges[] = {
    {FORWARD, REVERSE, 1, "DMEM DMA age sweep and reciprocal order"},
    {SDP_MIRROR, SDP_MIRROR_REVERSE, 1, "IMEM DMA age sweep and reciprocal order"},
};
static const struct accu_parameters sdp_parameters = {.ranges = sdp_ranges, .range_count = 2};
const struct accu_test_meta accu_meta_4103 = {.parameters = &sdp_parameters};
