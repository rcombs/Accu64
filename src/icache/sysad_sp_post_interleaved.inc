/* SDP1's fixed A/gap/B instruction slots, with a separately observed
 * B read path. See VR4300 UM §§12.6.3–4 and 12.7.1–2 for successive
 * processor writes and the different protocol for a subsequent read. */
enum {
    SIG_TEST_ID = 4107, SIG_MAGIC = 0x53494731, /* SIG1 */
    SIG_ID_FORWARD = 3, SIG_ID_REVERSE = 4,
    SIG_MIN_LEAD = 28, SIG_MAX_LEAD = 64, SIG_LEADS = SIG_MAX_LEAD - SIG_MIN_LEAD + 3,
    SIG_HELPER_SLOT = 24, SIG_VI_SEED = 0x3fe, SIG_VI_WRITE = 0x3ff,
    SIG_BAD_PEER = 0x100, SIG_BAD_PRIME = 0x200,
};
enum sig_peer { SIG_NOP, SIG_VI, SIG_LEGACY_RAM, SIG_SAME, SIG_CONFLICT, SIG_OTHER, SIG_PEERS };
enum { SIG_A_ONLY = 2 * SIG_PEERS, SIG_B_ONLY, SIG_FORMS };
static const uint32_t sig_registers[] = {
    [SIG_VI] = 0xa440000cu,
    [SIG_LEGACY_RAM] = SIP_RAM,
    [SIG_SAME] = SIP_RAM,
    [SIG_CONFLICT] = SIP_RAM + 0x800u,
    [SIG_OTHER] = 0xa0201a00u,
};
static const uint32_t sig_ram_targets[] = {SIP_RAM, SIP_RAM + 0x800u, 0xa0201a00u};

struct sig_row {
    struct sdp_row post;
    uint32_t prime[3], compare;
};
enum { SIG_ROWS = (SIG_LEADS * SIG_PEERS + 7 * SIG_PEERS + 10) * PHASES };
struct sig_packet {
    uint32_t magic, version, stride, id, profile, origin, count, expected, flags, elapsed;
    uint32_t local, first_pc, pending_before, pending_after, halted;
    struct sig_row rows[SIG_ROWS];
};
#define SIG_PACKET (*(struct sig_packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof SIG_PACKET + 64 <= ACCU_probe_packet_BYTES &&
               sizeof(struct sig_row) == 148 && offsetof(struct sig_packet, rows) == 60 &&
               offsetof(struct live, peer_addr) == SPP_PEER_ADDR &&
               offsetof(struct live, peer_data) == SPP_PEER_DATA &&
               offsetof(struct live, prime_lo) == SIG_PRIME_LO &&
               offsetof(struct live, prime_hi) == SIG_PRIME_HI &&
               offsetof(struct live, prime_word) == SIG_PRIME_WORD &&
               (SIG_PRIME & ~0x7ffu) == (SIP_RAM & ~0x7ffu),
               "SIG1 wire packet, primer and copied-sampler layout");

extern const uint32_t accu_spp_peer_setup[], accu_spp_peer_setup_end[], accu_spp_peer_load[];
extern const uint32_t accu_sig_gate_setup[], accu_sig_gate[], accu_sig_prime[], accu_sig_prime_end[];

static enum sig_peer sig_peer(unsigned form)
{
    return form < SIG_A_ONLY ? form % SIG_PEERS : SIG_NOP;
}

static bool sig_status_cut(unsigned form)
{
    return form >= SIG_PEERS && form < SIG_A_ONLY;
}

static uint32_t sig_guard(unsigned target, unsigned word)
{
    return seed((target ? 0x600 + 16 * target : 0x400) + word);
}

static uint32_t sig_jump(uint32_t address)
{
    return 0x08000000u | ((address >> 2) & 0x03ffffffu);
}

static void sig_init_image(uint32_t *image, bool dma, unsigned bytes)
{
    memcpy(image, accu_sip_start, bytes);
    if (!dma)
        image[accu_sip_offer - accu_sip_start] = 0;
    image[accu_sdp_first_data - accu_sip_start] = accu_sdp_ops[0];
    image[accu_sdp_last_data - accu_sip_start] = accu_sdp_ops[1];
    uint32_t *const setup = image + (accu_spp_peer_setup - accu_sip_start);
    memset(setup, 0, 4 * (accu_spp_peer_setup_end - accu_spp_peer_setup));
    memcpy(setup, accu_spp_peer_load, 2 * sizeof *setup);
}

static void sig_patch_prelude(uint32_t *image, int helper_slot, const uint32_t *prefix,
                              unsigned prefix_words, bool append_prime)
{
    uint32_t *const slots = image + (accu_sip_first - accu_sip_start);
    uint32_t *const helper = slots + helper_slot;
    const unsigned prime_words = append_prime ? accu_sig_prime_end - accu_sig_prime : 0;
    if (prefix_words)
        memcpy(helper, prefix, 4 * prefix_words);
    memcpy(helper + prefix_words, accu_sig_prime, 4 * prime_words);
    uint32_t *const gate = image + (accu_sig_gate_setup - accu_sip_start);
    const unsigned gate_words = accu_sig_gate - accu_sig_gate_setup;
    memcpy(helper + prefix_words + prime_words, gate, 4 * gate_words);
    helper[prefix_words + prime_words + gate_words] = sig_jump(pc(accu_sig_gate));
    helper[prefix_words + prime_words + gate_words + 1] = 0;
    gate[0] = sig_jump(pc(accu_sip_first) + 4 * helper_slot);
    for (unsigned i = 1; i < gate_words; ++i)
        gate[i] = 0;
}

static void sig_patch_prime(uint32_t *image, const uint32_t *prefix, unsigned prefix_words)
{
    sig_patch_prelude(image, SIG_HELPER_SLOT, prefix, prefix_words, true);
}

static void sig_install_train(bool dma, bool reverse_banks, enum sig_peer peer,
                              unsigned posts, bool gap_store, int observer, unsigned bytes)
{
    uint32_t image[ACCU_grant_release_code_BYTES / 4];
    sig_init_image(image, dma, bytes);
    uint32_t *const slots = image + (accu_sip_first - accu_sip_start);
    if (peer >= SIG_SAME)
        sig_patch_prime(image, NULL, 0);

    if (posts & SDP_FIRST)
        slots[0] = accu_sdp_ops[2] | (reverse_banks ? SDP_IMEM : 0);
    if (gap_store)
        slots[1] = accu_sdp_ops[4];
    if (posts & SDP_LAST)
        slots[2] = accu_sdp_ops[3] | (reverse_banks ? 0 : SDP_IMEM);
    if (observer >= 0) {
        slots[observer] = accu_sdp_ops[5];
        slots[observer + 1] = accu_sip_ops[9];
    }
    install_cut(image, slots + 4, bytes);
}

static void sig_install(bool dma, bool reverse_banks, unsigned form, unsigned bytes)
{
    const enum sig_peer peer = sig_peer(form);
    const bool read = sig_status_cut(form);
    const unsigned posts = form == SIG_B_ONLY ? SDP_LAST :
                           form == SIG_A_ONLY || read ? SDP_FIRST : SDP_PAIR;
    sig_install_train(dma, reverse_banks, peer, posts, peer != SIG_NOP, read ? 2 : -1, bytes);
}

static void sig_prepare_span_at(unsigned capacity, unsigned source)
{
    *words(sig_registers[SIG_VI]) = SIG_VI_SEED;
    for (unsigned target = 1; target < 3; ++target)
        words(sig_ram_targets[target])[0] = sig_guard(target, 4);
    sdp_prepare_span_at(DMA_DEST, capacity, source);
}

static void sig_prepare_span(unsigned capacity)
{
    sig_prepare_span_at(capacity, DMA_SOURCE & PHYS_MASK);
}

static void sig_prepare(void)
{
    sig_prepare_span(DMA_MAX);
}

static void sig_seed_span(unsigned capacity)
{
    seed_memory_span(capacity);
    for (unsigned target = 1; target < 3; ++target) {
        const unsigned address = sig_ram_targets[target] - 16;
        data_cache_hit_writeback_invalidate((void *)(address & 0xdfffffffu), 32);
        for (unsigned i = 0; i < 8; ++i)
            words(address)[i] = sig_guard(target, i);
    }
    data_cache_hit_writeback_invalidate((void *)(SIG_PRIME & 0xdfffffffu), 16);
    *words(SIG_PRIME) = seed(0x680);
}

static void sig_seed(void)
{
    sig_seed_span(DMA_MAX);
}

static void sig_readback_peers(struct sig_row *r, enum sig_peer peer)
{
    struct sdp_sample *const s = &r->post.sample;
    for (unsigned bank = 0; bank < 2; ++bank)
        for (unsigned lane = 0; lane < 5; ++lane)
            r->post.local[bank][lane] = sdp_bank(bank)[lane];
    for (unsigned target = 0; target < 3; ++target)
        for (unsigned word = 0; word < 8; ++word) {
            const uint32_t got = words(sig_ram_targets[target] - 16)[word];
            const bool sink = sig_registers[peer] == sig_ram_targets[target];
            if (word == 4 && (sink || (!target && peer < SIG_LEGACY_RAM)))
                r->post.ram = got;
            if (got != (word == 4 && sink ? SDP_RAM_WORD : sig_guard(target, word)))
                r->post.guards |= 1u << (target * 8 + word);
        }
    if (r->post.guards)
        s->flags |= BAD_RAM;
    if (*words(SIG_PRIME) != seed(0x680))
        s->flags |= SIG_BAD_PRIME;
    r->compare = *words(sig_registers[SIG_VI]);
    if (r->compare != (peer == SIG_VI ? SIG_VI_WRITE : SIG_VI_SEED))
        s->flags |= SIG_BAD_PEER;
}

static void sig_check_open(struct sig_row *r, unsigned origin, bool primed)
{
    struct sdp_sample *const s = &r->post.sample;
    const unsigned runway = s->lead == SDP_NO_DMA ? 0 : s->lead;
    const uint32_t *const t = s->stamp, *const b = s->bank;
    const unsigned half = t[1] - t[0] - 1;
    /* The last opening tap has the same half as the first. For an odd
       runway, an opening on the first half has one extra Count tick. */
    const unsigned age = 6 + runway / 2 + ((runway & 1u) && !half);
    if (!accu_count_phase_cycles(t, &s->clocks) ||
        b[1] - b[0] > 96 || b[2] != (RI_CONFIG | RI_BANK) || b[3] != b[2] ||
        s->offer[0] - b[1] < SIP_RI_AGE || s->offer[1] - s->offer[0] != 2 ||
        t[2] - s->offer[1] != age || t[5] - b[0] > 800)
        s->flags |= BAD_OPEN;
    else
        s->phase = accu_count_phase_elapsed(t[2], origin, half);
    if (s->phase != (s->requested_phase + runway + 2) % PHASES)
        s->flags |= BAD_OPEN;
    if (LIVE.bad_tags)
        s->flags |= BAD_CACHE;
    if (primed && (r->prime[2] != seed(0x680) ||
                   r->prime[1] - r->prime[0] > 40 ||
                   s->offer[0] - r->prime[1] > 80 ||
                   r->prime[0] - b[1] < SIP_RI_AGE))
        s->flags |= SIG_BAD_PRIME;
}

struct sig_fixture {
    unsigned origin, halted, source, length;
};

static void sig_acquire_at(struct sig_row *r, const struct sig_fixture *fixture,
                            unsigned lead, unsigned f, unsigned phase, enum sig_peer peer, bool primed,
                           unsigned local)
{
    const bool dma = lead != SDP_NO_DMA;
    const unsigned runway = dma ? lead : 0;
    const uint32_t begin_mem = sp[0], begin_dram = sp[1];
    LIVE = (struct live){.origin = fixture->origin, .phase = phase,
        .runway = pc(accu_sip_open) - 4 * runway, .length = fixture->length - 1,
        .peer_addr = sig_registers[peer], .peer_data = peer == SIG_VI ? SIG_VI_WRITE : SDP_RAM_WORD};
    ((void (*)(struct live *))SIP_CODE)(&LIVE);
    struct sdp_sample *const s = &r->post.sample;
    *r = (struct sig_row){.post.sample = {.lead = lead, .form = f, .requested_phase = phase,
        .value = LIVE.value, .begin_mem = begin_mem, .begin_dram = begin_dram},
        .prime = {LIVE.prime_lo, LIVE.prime_hi, LIVE.prime_word}};
    memcpy(s->bank, LIVE.bank, sizeof s->bank);
    memcpy(s->offer, LIVE.offer, sizeof s->offer);
    memcpy(s->stamp, LIVE.stamp, sizeof s->stamp);
    const uint32_t start = TICKS_READ();
    while ((sp[4] & DMA_FLAGS) && TICKS_READ() - start < TICKS_FROM_MS(2)) {}
    s->end_status = sp[4];
    s->end_mem = sp[0];
    s->end_dram = sp[1];
    if (!(s->end_status & DMA_FLAGS))
        s->bank[3] = *ri;
    sig_check_open(r, fixture->origin, primed);
    if (s->end_status != fixture->halted || s->end_mem != (dma ? local + fixture->length : begin_mem) ||
        s->end_dram != (dma ? fixture->source + fixture->length : begin_dram))
        s->flags |= BAD_DMA;
}

static void sig_acquire_cut(struct sig_row *r, const struct sig_fixture *fixture,
                            unsigned lead, unsigned f, unsigned phase, enum sig_peer peer, bool primed)
{
    sig_acquire_at(r, fixture, lead, f, phase, peer, primed, DMA_DEST);
}

static void sig_acquire(struct sig_row *r, const struct sig_fixture *fixture,
                        unsigned lead, unsigned f, unsigned phase, enum sig_peer peer)
{
    sig_acquire_cut(r, fixture, lead, f, phase, peer, peer >= SIG_SAME);
}

static void sig_visit(struct sig_packet *p, unsigned lead, unsigned f, unsigned phase)
{
    struct sig_row *const r = &p->rows[p->count++];
    const enum sig_peer peer = sig_peer(f);
    const struct sig_fixture fixture = {p->origin, p->halted, DMA_SOURCE & PHYS_MASK, DMA_MAX};
    sig_prepare();
    sig_acquire(r, &fixture, lead, f, phase, peer);
    if (!(r->post.sample.end_status & DMA_FLAGS)) {
        sig_readback_peers(r, peer);
        if (verify_dma(DMA_DEST, lead == SDP_NO_DMA ? 0 : DMA_MAX))
            r->post.sample.flags |= BAD_DMA;
    }
}

/* BEGIN SIG1 SCORE */
static unsigned sig_publication(const struct sig_row *r, bool reverse_banks)
{
    const struct sdp_sample *const s = &r->post.sample;
    const unsigned f = s->form;
    const struct sdp_form pair = sdp_forms[reverse_banks ? SDP_ID : SDP_DI];
    if (f == SIG_A_ONLY || sig_status_cut(f))
        return sdp_post_check(&r->post, &pair, SDP_FIRST);
    if (f == SIG_B_ONLY)
        return sdp_post_check(&r->post, &pair, SDP_LAST);

    /* The first both-visible cut is one CPU clock earlier at residue 1.
       All four RAM placements have this transition in both bank orders. */
    const unsigned first_pair = s->phase % 3 == 1 ? 39 : 40;
    const bool both = s->lead >= 84 || (sig_peer(f) >= SIG_LEGACY_RAM && s->lead >= first_pair);
    return sdp_post_check(&r->post, &pair, both ? SDP_PAIR : SDP_LAST);
}

static unsigned sig_status_grade(const struct sdp_sample *r, uint32_t halted)
{
    if (!sig_status_cut(r->form))
        return 0;
    const unsigned peer = sig_peer(r->form);
    const bool busy = r->lead != SDP_NO_DMA && (peer < SIG_LEGACY_RAM || r->lead < 40);
    /* The read following A and the gap can also see SP IO_FULL.
       Retain it separately from the checked DMA_BUSY bit. */
    const uint32_t expected = (halted & ~0x10u) | (busy ? 4u : 0u);
    return (r->value & ~0x10u) != expected ? BAD_RETURN : 0;
}

static bool sig_selected(unsigned lead, unsigned f, bool compact)
{
    if (f >= SIG_A_ONLY)
        return lead == SDP_NO_DMA || lead == 28 || lead == 56 ||
               (!compact && (lead == 64 || lead == SIP_LEAD));
    if (sig_status_cut(f))
        return lead == SDP_NO_DMA || lead == 32 || lead == 40 ||
               (!compact && (lead == 28 || lead == 48 || lead == 56 || lead == 64));
    if (!compact)
        return true;
    if (lead == SDP_NO_DMA || lead == 32 || lead == 56 || lead == SIP_LEAD)
        return true;
    return sig_peer(f) >= SIG_LEGACY_RAM && lead >= 38 && lead <= 40;
}

static unsigned sig_lead(unsigned i)
{
    if (!i)
        return SDP_NO_DMA;
    return i + 1 == SIG_LEADS ? SIP_LEAD : SIG_MIN_LEAD + i - 1;
}

static unsigned sig_lead_index(unsigned lead)
{
    if (lead == SDP_NO_DMA)
        return 0;
    return lead == SIP_LEAD ? SIG_LEADS - 1 : lead - SIG_MIN_LEAD + 1;
}

static void sig_score(struct accu_result *result, struct sig_packet *p, bool reverse_banks)
{
    uint16_t same_clocks[SIG_LEADS][PHASES] = {{0}};
    if (p->count != p->expected)
        p->flags |= BAD_SETUP;
    for (unsigned i = 0; i < p->count; ++i) {
        struct sig_row *const r = &p->rows[i];
        struct sdp_sample *const sample = &r->post.sample;
        if (!sample->flags)
            sample->flags |= sig_publication(r, reverse_banks) | sig_status_grade(sample, p->halted);
        if (sample->form == SIG_PEERS + SIG_SAME)
            same_clocks[sig_lead_index(sample->lead)][sample->phase] = sample->clocks;
        p->flags |= sample->flags;
    }
    accu_exact(result, p->flags, 0);
    if (p->flags)
        return;

    for (unsigned i = 0; i < p->count; ++i) {
        const struct sdp_sample *const r = &p->rows[i].post.sample;
        if (!sig_status_cut(r->form)) {
            accu_timing_check(result, r->clocks, 5, 5);
        } else if (sig_peer(r->form) >= SIG_CONFLICT && r->lead >= 40) {
            /* Within a matched B observer, the placement cost is distinct
               from the unchanged pair publication transition. A missing
               same-page observation leaves zero and fails the exact score. */
            const int same = same_clocks[sig_lead_index(r->lead)][r->phase];
            const int expected = r->lead == SDP_NO_DMA ? 7 + (r->phase % 3 == 0) : 3;
            accu_timing_check(result, (int)r->clocks - same, expected, expected);
        }
    }
}

static void test_sp_post_interleaved(struct accu_result *result)
{
    const unsigned profile = accu_test_argument();
    const bool reverse = profile == REVERSE || profile == SIG_ID_REVERSE;
    const bool reverse_banks = profile >= SIG_ID_FORWARD;
    const unsigned bytes = 4 * (accu_sip_end - accu_sip_start);
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    C0_WRITE_STATUS(C0_STATUS() & ~0xff01u);
    struct sig_packet *const p = &SIG_PACKET;
    memset(p, 0, offsetof(struct sig_packet, rows));
    p->magic = SIG_MAGIC;
    p->version = 1;
    p->stride = sizeof p->rows[0];
    p->id = SIG_TEST_ID;
    p->profile = profile;
    p->elapsed = TICKS_READ();
    p->first_pc = pc(accu_sip_first);
    p->local = DMA_DEST;
    if (bytes > ACCU_grant_release_code_BYTES || !accu_guard_rcp_origin(&p->origin) ||
        (*ri & ~RI_BANK) != RI_CONFIG || accu_refresh_devices_busy() ||
        !accu_probe_claim_sp_video(result)) {
        p->flags = BAD_SETUP;
        goto finish;
    }
    *words(sig_registers[SIG_VI]) = SIG_VI_SEED;
    if (!accu_probe_quiet_ntsc_video()) {
        p->flags = BAD_SETUP;
        goto finish;
    }
    p->pending_before = *mi;
    p->halted = sp[4];
    sig_seed();
    for (unsigned i = 0; i < SIG_LEADS; ++i)
        for (unsigned f = 0; f < SIG_FORMS; ++f)
            if (sig_selected(sig_lead(i), f, !profile))
                p->expected += PHASES;
    for (unsigned i = 0; i < SIG_LEADS; ++i) {
        const unsigned lead = sig_lead(ordered(i, SIG_LEADS, reverse));
        for (unsigned j = 0; j < SIG_FORMS; ++j) {
            const unsigned f = ordered(j, SIG_FORMS, reverse);
            if (!sig_selected(lead, f, !profile))
                continue;
            sig_install(lead != SDP_NO_DMA, reverse_banks, f, bytes);
            for (unsigned k = 0; k < PHASES; ++k) {
                sig_visit(p, lead, f, ordered(k, PHASES, reverse));
                if (p->rows[p->count - 1].post.sample.end_status & DMA_FLAGS)
                    goto settled;
            }
        }
    }
settled:
    p->pending_after = *mi;
    if (p->pending_after != p->pending_before || accu_refresh_devices_busy())
        p->flags |= BAD_IRQ;
finish:
    p->elapsed = TICKS_READ() - p->elapsed;
    if (result->kind != ACCU_FAULT)
        sig_score(result, p, reverse_banks);
    accu_probe_capture(SIG_TEST_ID, p, offsetof(struct sig_packet, rows) + p->count * sizeof p->rows[0]);
}

static const struct accu_parameter_range sig_ranges[] = {
    {FORWARD, REVERSE, 1, "DMEM then IMEM, forward and reverse"},
    {SIG_ID_FORWARD, SIG_ID_REVERSE, 1, "IMEM then DMEM, forward and reverse"},
};
static const struct accu_parameters sig_parameters = {.ranges = sig_ranges, .range_count = 2};
const struct accu_test_meta accu_meta_4107 = {.parameters = &sig_parameters};
