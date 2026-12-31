/* An RSP-local SP_DMA_BUSY witness for SIG1's A/gap/B train. Both
 * CPU post sites now target DMEM, away from the executing IMEM bank. */
enum {
    AOW_TEST_ID = 4109, AOW_MAGIC = 0x414f5731, /* AOW1 */
    AOW_PEERS = 4, AOW_MODES = 3, AOW_FORMS = AOW_PEERS * 2 * AOW_MODES,
    AOW_BAD_LAUNCH = 0x400, AOW_BAD_REPORT = 0x800, AOW_BAD_BUSY = 0x1000, AOW_BAD_MARKER = 0x2000,
};
enum aow_mode { AOW_PARKED, AOW_DRY, AOW_OBSERVE };

static const uint16_t aow_leads[] = {SDP_NO_DMA, 32, 38, 39, 40, 48, 56, SIP_LEAD};
static const uint8_t aow_peers[AOW_PEERS] = {SIG_NOP, SIG_VI, SIG_SAME, SIG_CONFLICT};
enum { AOW_LEADS = sizeof aow_leads / sizeof aow_leads[0],
       AOW_ROWS = PHASES * AOW_LEADS * AOW_FORMS };

struct aow_row {
    struct sig_row sig;
    uint32_t release[2], last_no_irq[2], first_irq[2], mi_before, mi_final, report[4];
};

struct aow_packet {
    uint32_t magic, version, stride, id, profile, origin, count, expected, flags, elapsed;
    uint32_t local, first_pc, worker_words, sample_pc, initial_status;
    struct aow_row rows[AOW_ROWS];
};
#define AOW_PACKET (*(struct aow_packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof AOW_PACKET + 64 <= ACCU_probe_packet_BYTES &&
               sizeof(struct aow_row) == 196 && offsetof(struct aow_packet, rows) == 60 &&
               offsetof(struct live, launch) == AOW_LAUNCH &&
               offsetof(struct live, release_lo) == AOW_RELEASE_LO &&
               offsetof(struct live, release_hi) == AOW_RELEASE_HI &&
               AOW_REPORT + 20 < DMA_DEST - 8,
               "AOW1 packet, release and result mailbox layout");

extern const uint32_t accu_aow_release[], accu_aow_release_end[];
extern const uint32_t accu_aow_worker[], accu_aow_samples[], accu_aow_samples_end[];
extern const uint32_t accu_aow_worker_end[], accu_aow_dry[];

static void aow_install_cpu(bool dma, unsigned peer, bool posts, unsigned bytes)
{
    uint32_t image[ACCU_grant_release_code_BYTES / 4];
    sig_init_image(image, dma, bytes);
    sig_patch_prime(image, accu_aow_release, accu_aow_release_end - accu_aow_release);
    uint32_t *const slots = image + (accu_sip_first - accu_sip_start);
    if (posts) {
        slots[0] = accu_sdp_ops[2];
        slots[2] = accu_sdp_ops[3];
    }
    if (peer != SIG_NOP)
        slots[1] = accu_sdp_ops[4];
    install_cut(image, slots + 4, bytes);
}

static uint32_t aow_instruction(unsigned word, enum aow_mode mode)
{
    const unsigned first = accu_aow_samples - accu_aow_worker;
    const unsigned last = accu_aow_samples_end - accu_aow_worker;
    if (mode != AOW_OBSERVE && word >= first && word < last && (word - first) % AOW_STRIDE == 0)
        return *accu_aow_dry;
    return accu_aow_worker[word];
}

static bool aow_install_rsp(unsigned count, enum aow_mode mode)
{
    volatile uint32_t *const imem = words(0xa4001000u);
    for (unsigned i = 0; i < count; ++i)
        imem[i] = aow_instruction(i, mode);
    __asm__ volatile("sync" ::: "memory");
    for (unsigned i = 0; i < count; ++i)
        if (imem[i] != aow_instruction(i, mode))
            return false;
    return true;
}

static void aow_preload_report(void)
{
    volatile uint32_t *const out = words(0xa4000000u + AOW_REPORT);
    for (int i = -1; i <= 4; ++i)
        out[i] = seed(0x700 + i + 1);
}

struct aow_irq {
    uint32_t last[2], first[2], value;
};

static struct aow_irq aow_wait_irq(void)
{
    struct aow_irq tap = {0};
    const uint32_t start = TICKS_READ();
    do {
        const uint32_t lo = TICKS_READ();
        tap.value = *mi;
        const uint32_t hi = TICKS_READ();
        if (tap.value & 1) {
            tap.first[0] = lo;
            tap.first[1] = hi;
            return tap;
        }
        tap.last[0] = lo;
        tap.last[1] = hi;
    } while (tap.last[1] - start < TICKS_FROM_MS(2));
    return tap;
}

struct aow_fixture {
    uint32_t origin, address, word;
};

static void aow_acquire(struct aow_row *r, const struct aow_fixture *fixture,
                        unsigned lead, enum aow_mode mode, unsigned phase)
{
    const bool dma = lead != SDP_NO_DMA;
    const unsigned runway = dma ? lead : 0;
    aow_preload_report();
    *words(0xa4080000u) = 0;
    sp[4] = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_BROKE |
            SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_SET_INTR_BREAK;
    sig_prepare();
    const uint32_t begin_mem = sp[0], begin_dram = sp[1], pending = *mi;
    LIVE = (struct live){.origin = fixture->origin, .phase = phase,
        .runway = pc(accu_sip_open) - 4 * runway, .length = DMA_MAX - 1,
        .peer_addr = fixture->address, .peer_data = fixture->word,
        .launch = mode == AOW_PARKED ? SP_WSTATUS_SET_HALT : SP_WSTATUS_CLEAR_HALT};
    ((void (*)(struct live *))SIP_CODE)(&LIVE);

    /* The cached sampler waits 160 Count after the A/B cut, then
       checks its I-tags. The RSP has finished its 64 scalar samples
       before these independent settled register checks. */
    const uint32_t post_status = sp[4];
    const uint32_t post_bank = post_status & DMA_FLAGS ? 0 : *ri;
    const struct aow_irq irq = mode == AOW_PARKED ? (struct aow_irq){.value = *mi} : aow_wait_irq();
    struct sdp_sample *const s = &r->sig.post.sample;
    *r = (struct aow_row){.sig.post.sample = {.lead = lead, .requested_phase = phase,
        .value = post_status, .begin_mem = begin_mem, .begin_dram = begin_dram},
        .sig.prime = {LIVE.prime_lo, LIVE.prime_hi, LIVE.prime_word},
        .release = {LIVE.release_lo, LIVE.release_hi}, .mi_before = pending, .mi_final = irq.value,
        .last_no_irq = {irq.last[0], irq.last[1]}, .first_irq = {irq.first[0], irq.first[1]}};
    memcpy(s->bank, LIVE.bank, sizeof s->bank);
    s->bank[3] = post_bank;
    memcpy(s->offer, LIVE.offer, sizeof s->offer);
    memcpy(s->stamp, LIVE.stamp, sizeof s->stamp);
    s->end_status = sp[4];
    s->end_mem = sp[0];
    s->end_dram = sp[1];
    if ((post_status & DMA_FLAGS) || (s->end_status & (HALT | DMA_FLAGS)) != HALT ||
        s->end_mem != (dma ? DMA_DEST + DMA_MAX : begin_mem) ||
        s->end_dram != (dma ? (DMA_SOURCE & PHYS_MASK) + DMA_MAX : begin_dram))
        s->flags |= BAD_DMA;

    if ((s->end_status & (HALT | DMA_FLAGS)) == HALT) {
        const volatile uint32_t *const out = words(0xa4000000u + AOW_REPORT);
        for (unsigned i = 0; i < 4; ++i)
            r->report[i] = out[i];
        if (out[-1] != seed(0x700) || out[4] != seed(0x705))
            s->flags |= AOW_BAD_REPORT;
    }
    sig_check_open(&r->sig, fixture->origin, true);
    if (r->release[1] - r->release[0] != 2 ||
        r->release[0] - s->bank[1] < SIP_RI_AGE ||
        r->sig.prime[0] - r->release[1] > 20 ||
        s->offer[0] - r->release[1] > 120)
        s->flags |= AOW_BAD_LAUNCH;

    if (pending & 1 || irq.value != (pending | (mode != AOW_PARKED)) ||
        (s->end_status & (HALT | 2)) != (mode == AOW_PARKED ? HALT : HALT | 2))
        s->flags |= BAD_IRQ;
    sp[4] = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_INTR;
    if (*mi != pending)
        s->flags |= BAD_IRQ;
}

static void aow_visit(struct aow_packet *p, unsigned lead, unsigned peer_idx, bool posts,
                      enum aow_mode mode, unsigned phase)
{
    const unsigned peer = aow_peers[peer_idx];
    const struct aow_fixture fixture = {p->origin, sig_registers[peer],
                                         peer == SIG_VI ? SIG_VI_WRITE : SDP_RAM_WORD};
    struct aow_row *const r = &p->rows[p->count++];
    aow_acquire(r, &fixture, lead, mode, phase);
    struct sdp_sample *const s = &r->sig.post.sample;
    s->form = (2 * mode + posts) * AOW_PEERS + peer_idx;
    if ((s->end_status & (HALT | DMA_FLAGS)) == HALT) {
        sig_readback_peers(&r->sig, peer);
        if (verify_dma(DMA_DEST, lead == SDP_NO_DMA ? 0 : DMA_MAX))
            s->flags |= BAD_DMA;
    }
}

static bool aow_both_visible(const struct sdp_sample *s)
{
    const bool ram = s->form % AOW_PEERS >= 2;
    const unsigned threshold = s->phase % 3 == 1 ? 39 : 40;
    return s->lead == SDP_NO_DMA || s->lead == SIP_LEAD || (ram && s->lead >= threshold);
}

static bool aow_long_busy(const struct sdp_sample *s)
{
    const bool ram = s->form % AOW_PEERS >= 2;
    const bool posts = (s->form / AOW_PEERS) & 1;
    return ram && s->lead < 56 && (!posts || !aow_both_visible(s));
}

static uint64_t aow_history(const struct aow_row *r)
{
    return (uint64_t)r->report[0] << 32 | r->report[1];
}

static unsigned aow_grade_report(const struct aow_row *r, enum aow_mode mode)
{
    const struct sdp_sample *const s = &r->sig.post.sample;
    unsigned flags = 0;
    if (mode == AOW_PARKED) {
        for (unsigned i = 0; i < 4; ++i)
            if (r->report[i] != seed(0x701 + i))
                flags |= AOW_BAD_REPORT;
    } else {
        if (r->report[3] != AOW_TOKEN || r->report[2])
            flags |= AOW_BAD_REPORT;
        const uint32_t low = r->last_no_irq[0] - r->release[1];
        const uint32_t high = r->first_irq[1] - r->release[0];
        if (!(r->last_no_irq[0] | r->last_no_irq[1]) || high > 1200 || low > high || high - low > 80)
            flags |= AOW_BAD_MARKER;
        const uint64_t bits = aow_history(r);
        if (mode == AOW_DRY || s->lead == SDP_NO_DMA) {
            if (bits)
                flags |= AOW_BAD_BUSY;
        } else if (!bits || (bits >> 63) || (bits & 1)) {
            flags |= AOW_BAD_BUSY;
        } else {
            const uint64_t run = bits >> __builtin_ctzll(bits);
            if (run & (run + 1))
                flags |= AOW_BAD_BUSY;
        }
    }
    return flags;
}

static unsigned aow_grade_row(const struct aow_row *r)
{
    const struct sdp_sample *const s = &r->sig.post.sample;
    const enum aow_mode mode = s->form / (2 * AOW_PEERS);
    const bool posts = (s->form / AOW_PEERS) & 1;
    const enum sdp_publication expected = !posts ? SDP_SEEDS :
                                         aow_both_visible(s) ? SDP_PAIR : SDP_LAST;
    return aow_grade_report(r, mode) | sdp_post_check(&r->sig.post, &sdp_forms[SDP_DD], expected);
}

static void aow_score(struct accu_result *result, struct aow_packet *p)
{
    if (p->count != p->expected)
        p->flags |= BAD_SETUP;
    for (unsigned i = 0; i < p->count; ++i) {
        struct aow_row *const r = &p->rows[i];
        struct sdp_sample *const s = &r->sig.post.sample;
        if (!s->flags)
            s->flags = aow_grade_row(r);
        p->flags |= s->flags;
    }
    accu_exact(result, p->flags, 0);
    if (p->flags)
        return;
    for (unsigned i = 0; i < p->count; ++i) {
        const struct aow_row *const r = &p->rows[i];
        const struct sdp_sample *const s = &r->sig.post.sample;
        accu_timing_check(result, s->clocks, 5, 5);
        if (s->form / (2 * AOW_PEERS) != AOW_OBSERVE || s->lead == SDP_NO_DMA)
            continue;
        /* One RSP sample slot is three Count. These are sampled offsets
           relative to the retained CPU offer, not exact retirement clocks. */
        const uint64_t bits = aow_history(r);
        const int age = s->offer[0] - r->release[1];
        const int first = 3 * __builtin_clzll(bits) - age;
        const int last = 3 * (63 - __builtin_ctzll(bits)) - age;
        const bool long_busy = aow_long_busy(s);
        accu_timing_check(result, first, -2, 3);
        accu_timing_check(result, last, long_busy ? 49 : 42, long_busy ? 56 : 47);
    }
}

static bool aow_selected(unsigned lead, unsigned peer, bool posts, enum aow_mode mode, bool compact)
{
    if (!compact)
        return true;
    if (lead == SDP_NO_DMA)
        return !peer;
    if (lead == 39 || lead == 40)
        return posts && mode != AOW_DRY;
    if (lead == 32 || lead == 56)
        return mode == AOW_OBSERVE && (!posts || peer >= 2);
    return false;
}

static void test_sp_post_witness(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    const unsigned profile = accu_test_argument();
    const bool reverse = profile == REVERSE;
    const unsigned bytes = 4 * (accu_sip_end - accu_sip_start);
    C0_WRITE_STATUS(C0_STATUS() & ~0xff01u);
    struct aow_packet *const p = &AOW_PACKET;
    memset(p, 0, offsetof(struct aow_packet, rows));
    p->magic = AOW_MAGIC;
    p->version = 2;
    p->stride = sizeof p->rows[0];
    p->id = AOW_TEST_ID;
    p->profile = profile;
    p->elapsed = TICKS_READ();
    p->first_pc = pc(accu_sip_first);
    p->local = DMA_DEST;
    p->worker_words = accu_aow_worker_end - accu_aow_worker;
    p->sample_pc = 4 * (accu_aow_samples - accu_aow_worker);
    if (bytes > ACCU_grant_release_code_BYTES ||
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
    for (unsigned mode = 0; mode < AOW_MODES; ++mode)
        for (unsigned i = 0; i < AOW_LEADS; ++i)
            for (unsigned f = 0; f < 2 * AOW_PEERS; ++f)
                if (aow_selected(aow_leads[i], f % AOW_PEERS, f >= AOW_PEERS, mode, !profile))
                    p->expected += PHASES;
    for (unsigned m = 0; m < AOW_MODES; ++m) {
        const enum aow_mode mode = ordered(m, AOW_MODES, reverse);
        if (!aow_install_rsp(p->worker_words, mode)) {
            p->flags |= BAD_CACHE;
            break;
        }
        for (unsigned i = 0; i < AOW_LEADS; ++i) {
            const unsigned lead = aow_leads[ordered(i, AOW_LEADS, reverse)];
            for (unsigned j = 0; j < 2 * AOW_PEERS; ++j) {
                const unsigned f = ordered(j, 2 * AOW_PEERS, reverse);
                const bool posts = f >= AOW_PEERS;
                const unsigned peer = f % AOW_PEERS;
                if (!aow_selected(lead, peer, posts, mode, !profile))
                    continue;
                aow_install_cpu(lead != SDP_NO_DMA, aow_peers[peer], posts, bytes);
                for (unsigned k = 0; k < PHASES; ++k) {
                    aow_visit(p, lead, peer, posts, mode, ordered(k, PHASES, reverse));
                    if (p->rows[p->count - 1].sig.post.sample.end_status & DMA_FLAGS)
                        goto finish;
                }
            }
        }
    }
finish:
    p->elapsed = TICKS_READ() - p->elapsed;
    if (result->kind != ACCU_FAULT)
        aow_score(result, p);
    accu_probe_capture(AOW_TEST_ID, p, offsetof(struct aow_packet, rows) + p->count * sizeof p->rows[0]);
}

static const struct accu_parameter_range aow_ranges[] = {
    {FORWARD, REVERSE, 1, "Complete autonomous witness, reciprocal order"},
};
static const struct accu_parameters aow_parameters = {.ranges = aow_ranges, .range_count = 1};
const struct accu_test_meta accu_meta_4109 = {.parameters = &aow_parameters};
