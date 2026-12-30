/* Compare three external reads and an allocating SW at the same PC.
   The independent issue cut replaces the demand with the closing
   triplet. The recovery cut ends at the slot after the dependent use,
   and the later cut keeps two ALUs and a separate MI_VERSION read. */
enum {
    RELEASE_DMEM_FORWARD = 0x13, RELEASE_DMEM_REVERSE, RELEASE_RAM_FORWARD, RELEASE_RAM_REVERSE,
    RELEASE_MAGIC = 0x53445431, /* SDT1 */
    RELEASE_NOMINAL = 7 + SRD_PAD, RELEASE_CODE_BYTES = ACCU_refresh_field_code_BYTES,
};
enum { RELEASE_ALU, RELEASE_MI, RELEASE_SP, RELEASE_FILL, RELEASE_ALLOC, RELEASE_ARMS };
enum { RELEASE_ISSUE, RELEASE_RECOVERY, RELEASE_LATER, RELEASE_CUTS };
static const uint8_t release_gaps[] = {
    0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 20, 48,
};
enum { RELEASE_ROWS = sizeof release_gaps * 2 * PHASES * (1 + 2 * RELEASE_ARMS) };

struct release_row {
    uint8_t post, gap, arm, cut, phase, flags;
    uint16_t bad_tags;
    uint32_t bank[4], stamp[6], value, later, primers[2], tag_before, tag_after, cached, bad_words, posted;
    uint32_t backing, backing_after;
};
struct release_packet {
    uint32_t magic, version, stride, expected, count, flags, profile, origin;
    uint32_t code, demand, elapsed, pending_before, pending_after, sp_status;
    uint32_t saved_dmem[6], saved_vi[14];
    struct release_row rows[RELEASE_ROWS];
};

#define RELEASE_PACKET (*(struct release_packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof RELEASE_PACKET + 64 <= ACCU_probe_packet_BYTES && sizeof(struct release_row) == 92 &&
               offsetof(struct release_packet, rows) == 136 && RELEASE_NOMINAL > 48 + 8 &&
               ACCU_SCRATCH_BASE + ACCU_refresh_field_code_OFFSET == SRW_CODE &&
               SRF_PEER_WORD < PEER_STORE - 8, "SDT1 fixed scratch and packet layout");

extern const uint32_t accu_srd_image[], accu_srd_end[], accu_srd_demand[], accu_srd_close[], accu_srd_record[];
extern const uint32_t accu_srd_allocate[], accu_srd_use[];

static void release_install(unsigned gap, bool post, unsigned arm, unsigned cut, unsigned bytes)
{
    uint32_t image[RELEASE_CODE_BYTES / 4];
    memcpy(image, accu_srd_image, bytes);
    uint32_t *const demand = image + (accu_srd_demand - accu_srd_image);
    uint32_t *const record = image + (accu_srd_record - accu_srd_image);
    if (post)
        demand[-1 - (int)gap] = accu_srw_ops[0];
    if (cut != RELEASE_ISSUE) {
        demand[0] = arm == RELEASE_ALLOC ? *accu_srd_allocate : accu_srw_ops[arm == RELEASE_ALU ? 1 : 2];
        demand[1] = *accu_srd_use;
    }
    if (cut == RELEASE_LATER) {
        demand[SRD_LATER] = accu_srw_ops[4];
        demand[SRD_LATER + 1] = accu_srw_ops[5];
    } else {
        uint32_t *const stop = demand + (cut == RELEASE_RECOVERY ? 2 : 0);
        memcpy(stop, accu_srd_close, 7 * sizeof *stop);
        /* Transfer to the fixed audit only after the closing triplet. */
        stop[7] = 0x10000000u | ((record - (stop + 8)) & 0xffffu);
        stop[8] = 0;
    }
    accu_install_code(CODE, image, bytes);
}

static int release_clocks(const struct release_row *r)
{
    const uint32_t *const s = r->stamp;
    return (int)(2 * (s[3] - s[0]) + half(s + 3) - half(s));
}

static void release_visit(struct release_packet *p, unsigned sink, unsigned gap, bool post,
                          unsigned arm, unsigned cut, unsigned phase)
{
    const unsigned read[] = {MI_VERSION_ADDR, MI_VERSION_ADDR, SP_STATUS_ADDR, SRF_LINE, SRF_LINE};
    volatile uint32_t *const words = word(sink) - 2;
    volatile uint32_t *const backing = word(SRF_LINE | 0x20000000u);
    const bool allocated = cut != RELEASE_ISSUE && arm >= RELEASE_FILL;
    for (unsigned i = 0; i < 6; ++i)
        words[i] = initial_word(i);
    LIVE = (struct live){.origin = p->origin, .phase = phase, .sink = sink, .first = read[arm],
                         .prime = {PEER, RAM + 16}, .victim.prime = allocated};
    ((void (*)(struct live *))CODE)(&LIVE);

    struct release_row *const r = &p->rows[p->count++];
    *r = (struct release_row){.post = post, .gap = gap, .arm = arm, .cut = cut, .phase = phase,
        .value = LIVE.words[0], .later = LIVE.words[1], .tag_before = LIVE.victim.data.tag_before,
        .tag_after = LIVE.victim.data.tag_after, .bad_tags = srw_bad_code_tags(), .posted = words[2],
        .cached = LIVE.post_cached, .backing = LIVE.post_backing};
    memcpy(r->bank, LIVE.bank, sizeof r->bank);
    memcpy(r->stamp, LIVE.stamp, sizeof r->stamp);
    memcpy(r->primers, LIVE.seeds, sizeof r->primers);
    const unsigned expected_cached = arm == RELEASE_ALLOC ? SRW_PATTERN : line_data[0];
    if (!srw_aperture(p->origin, phase, r->stamp, r->bank))
        r->flags |= BAD_OPEN;
    if (r->bad_tags || !demand_tag(r->tag_before, false) || !demand_tag(r->tag_after, allocated))
        r->flags |= BAD_CACHE;
    if (allocated) {
        const uint32_t cached[] = {r->cached, LIVE.victim.backing_before, LIVE.victim.cached_before,
                                   LIVE.victim.prime};
        for (unsigned i = 0; i < 4; ++i)
            if (cached[i] != (i ? line_data[i] : expected_cached))
                r->bad_words |= 1u << (i + 12);
    }
    if (r->backing != line_data[0])
        r->bad_words |= 1u << 16;
    for (unsigned i = 0; i < 6; ++i) {
        if (words[i] != (i == 2 && post ? SRW_PATTERN : initial_word(i)))
            r->bad_words |= 1u << i;
        const uint32_t expected = i == 0 ? BEFORE_GUARD : i == 5 ? AFTER_GUARD :
                                  i == 1 && arm == RELEASE_ALLOC ? SRW_PATTERN : line_data[i - 1];
        const uint32_t got = (backing - 1)[i];
        if (i == 1)
            r->backing_after = got;
        if (got != expected)
            r->bad_words |= 1u << (i + 6);
    }
    if (arm == RELEASE_ALLOC)
        backing[0] = line_data[0];
    const uint32_t values[] = {0, VERSION_WORD, p->sp_status, line_data[0], 0};
    if (r->value != values[arm] || r->later != (cut == RELEASE_LATER ? VERSION_WORD : MI_VERSION_ADDR) ||
        r->primers[0] != PEER_SEED || r->primers[1] != RAM_SEED || r->bad_words)
        r->flags |= BAD_WORD;
    p->flags |= r->flags;
}

static int release_span(unsigned arm, bool ram, bool post, unsigned gap, unsigned rotation, unsigned arrival)
{
    /* The isolated fill adds 12 clocks to SP_STATUS and allocation
       adds another three. The same offsets apply in the occupied
       interval. Score the sampled CPU spans, independent of which
       internal command timing produced them. */
    static const uint8_t isolated[][3] = {{2, 2, 2}, {14, 14, 13}, {24, 25, 24}};
    static const uint8_t floor[][3] = {{0}, {22, 23, 22}, {30, 30, 29}};
    const unsigned port = arm >= RELEASE_FILL ? RELEASE_SP : arm;
    const int refill = arm == RELEASE_FILL ? 12 : arm == RELEASE_ALLOC ? 15 : 0;
    const int idle = isolated[port][arrival % 3];
    const int busy = floor[port][rotation] + (ram ? 6 : 0) - (int)gap;
    return refill + (post && port != RELEASE_ALU && busy > idle ? busy : idle);
}

static bool release_matched(const struct release_row *const rows[], unsigned count)
{
    uint32_t lo = 0, hi = UINT32_MAX;
    for (unsigned i = 0; i < count; ++i) {
        const struct release_row *const r = rows[i];
        const uint32_t l = r->stamp[0] - r->bank[1], h = r->stamp[0] - r->bank[0];
        if (l > lo)
            lo = l;
        if (h < hi)
            hi = h;
    }
    return lo <= hi;
}

static void release_score(struct accu_result *result, struct release_packet *p)
{
    const bool ram = p->profile >= RELEASE_RAM_FORWARD;
    const unsigned per_gap = 2 * PHASES * (1 + 2 * RELEASE_ARMS);
    for (unsigned start = 0; start < p->count; start += per_gap) {
        const struct release_row *cells[2][PHASES][RELEASE_ARMS][RELEASE_CUTS] = {0};
        for (unsigned i = start; i < start + per_gap; ++i) {
            const struct release_row *const r = &p->rows[i];
            cells[r->post][r->phase][r->arm][r->cut] = r;
        }
        const unsigned gap = p->rows[start].gap;
        for (unsigned post = 0; post < 2; ++post)
            for (unsigned phase = 0; phase < PHASES; ++phase) {
                const struct release_row *const issue = cells[post][phase][RELEASE_ALU][RELEASE_ISSUE];
                const int issue_clocks = release_clocks(issue);
                accu_timing_check(result, issue_clocks, RELEASE_NOMINAL, RELEASE_NOMINAL);
                const unsigned rotation = (phase + 3 - gap % 3) % 3;
                const unsigned arrival = (phase + issue_clocks) % PHASES;
                const unsigned sham_phase = (arrival + PHASES - RELEASE_NOMINAL % PHASES) % PHASES;
                const struct release_row *const sham_issue = cells[0][sham_phase][RELEASE_ALU][RELEASE_ISSUE];
                for (unsigned arm = 0; arm < RELEASE_ARMS; ++arm) {
                    const struct release_row *const recovery = cells[post][phase][arm][RELEASE_RECOVERY];
                    const struct release_row *const later = cells[post][phase][arm][RELEASE_LATER];
                    const struct release_row *const sham = cells[0][sham_phase][arm][RELEASE_RECOVERY];
                    const int recovery_clocks = release_clocks(recovery);
                    const int actual = recovery_clocks - issue_clocks;
                    const int idle = release_span(arm, ram, false, gap, rotation, arrival);
                    const int expected = release_span(arm, ram, post, gap, rotation, arrival);
                    const int baseline = release_clocks(sham) - release_clocks(sham_issue);
                    accu_timing_check(result, actual, expected, expected);
                    accu_timing_check(result, actual - baseline, expected - idle, expected - idle);

                    const unsigned later_phase = (phase + recovery_clocks + SRD_LATER - 2) % PHASES;
                    const unsigned empty_phase = (later_phase + PHASES - (RELEASE_NOMINAL + SRD_LATER) % PHASES) % PHASES;
                    const struct release_row *const reference = cells[0][empty_phase][RELEASE_ALU][RELEASE_RECOVERY];
                    const struct release_row *const reference_later = cells[0][empty_phase][RELEASE_ALU][RELEASE_LATER];
                    const int follow = release_clocks(later) - recovery_clocks - (SRD_LATER - 2);
                    const int follow_expected = release_span(RELEASE_MI, ram, post && arm == RELEASE_ALU,
                                                            gap + SRD_LATER, rotation, later_phase);
                    const int follow_idle = release_span(RELEASE_MI, ram, false, 0, rotation, later_phase);
                    const int follow_baseline = release_clocks(reference_later) - release_clocks(reference) -
                                                (SRD_LATER - 2);
                    accu_timing_check(result, follow, follow_expected, follow_expected);
                    accu_timing_check(result, follow - follow_baseline,
                                      follow_expected - follow_idle, follow_expected - follow_idle);
                    const struct release_row *const pairs[] = {issue, recovery, later, sham_issue, sham,
                                                              reference, reference_later};
                    if (!release_matched(pairs, sizeof pairs / sizeof *pairs))
                        p->flags |= BAD_MATCH;
                }
            }
    }
    if (p->flags)
        accu_exact(result, p->flags, 0);
}

static void release_restore(void)
{
    for (unsigned i = 0; i < 6; ++i)
        (word(DMEM) - 2)[i] = RELEASE_PACKET.saved_dmem[i];
    accu_probe_restore_video();
}

static void release_finish(struct accu_result *result)
{
    struct release_packet *const p = &RELEASE_PACKET;
    p->elapsed = TICKS_READ() - p->elapsed;
    for (unsigned i = 0; i < 6; ++i)
        if ((word(DMEM) - 2)[i] != p->saved_dmem[i])
            p->flags |= BAD_RESTORE;
    for (unsigned i = 0; i < 14; ++i)
        if (i != 4 && vi[i] != p->saved_vi[i])
            p->flags |= BAD_RESTORE;
    if (*word(SP_STATUS_ADDR) != p->sp_status)
        p->flags |= BAD_RESTORE;
    if (p->count != p->expected)
        p->flags |= BAD_SETUP;
    if (result->kind != ACCU_FAULT) {
        accu_exact(result, p->flags, 0);
        if (!p->flags)
            release_score(result, p);
    }
    accu_probe_capture(ID, p, offsetof(struct release_packet, rows) + p->count * sizeof p->rows[0]);
}

static void release_test(struct accu_result *result, unsigned profile)
{
    struct release_packet *const p = &RELEASE_PACKET;
    const unsigned bytes = 4 * (accu_srd_end - accu_srd_image);
    const unsigned sink = profile >= RELEASE_RAM_FORWARD ? PEER_STORE : DMEM;
    const bool reverse = !(profile & 1);
    *p = (struct release_packet){.magic = RELEASE_MAGIC, .version = 2, .stride = sizeof p->rows[0],
        .profile = profile, .elapsed = TICKS_READ(), .expected = RELEASE_ROWS, .code = SRW_CODE,
        .demand = SRW_CODE + 4 * (accu_srd_demand - accu_srd_image)};
    if (bytes > RELEASE_CODE_BYTES || !accu_guard_rcp_origin(&p->origin) ||
        (*ri & ~RI_BANK) != RI_NTSC_REFRESH || accu_refresh_devices_busy()) {
        p->flags = BAD_SETUP;
        accu_exact(result, p->flags, 0);
        accu_probe_capture(ID, p, offsetof(struct release_packet, rows));
        return;
    }
    for (unsigned i = 0; i < 14; ++i)
        p->saved_vi[i] = vi[i];
    for (unsigned i = 0; i < 6; ++i)
        p->saved_dmem[i] = (word(DMEM) - 2)[i];
    p->sp_status = *word(SP_STATUS_ADDR);
    accu_probe_save_video();
    accu_on_cleanup(release_restore);
    accu_after_cleanup(release_finish);
    if (!accu_probe_quiet_ntsc_video()) {
        p->flags = BAD_SETUP;
        return;
    }
    p->pending_before = *mi_pending;
    data_cache_hit_writeback_invalidate((void *)((RAM & 0x9fffffffu) - 16), 112);
    data_cache_hit_writeback_invalidate((void *)((PEER & 0x9fffffffu) - 16), 64);
    *word(RAM + 16) = RAM_SEED;
    *word(PEER) = PEER_SEED;
    volatile uint32_t *const line = word(SRF_LINE | 0x20000000u);
    line[-1] = BEFORE_GUARD;
    for (unsigned i = 0; i < 4; ++i)
        line[i] = line_data[i];
    line[4] = AFTER_GUARD;
    for (unsigned g = 0; g < sizeof release_gaps; ++g)
        for (unsigned w = 0; w < 2; ++w)
            for (unsigned a = 0; a < RELEASE_ARMS; ++a)
                for (unsigned t = 0; t < RELEASE_CUTS; ++t) {
                    const unsigned gap = release_gaps[ordered(g, sizeof release_gaps, reverse)];
                    const bool post = ordered(w, 2, reverse);
                    const unsigned arm = ordered(a, RELEASE_ARMS, reverse);
                    const unsigned cut = ordered(t, RELEASE_CUTS, reverse);
                    if (cut == RELEASE_ISSUE && arm != RELEASE_ALU)
                        continue;
                    release_install(gap, post, arm, cut, bytes);
                    for (unsigned phase = 0; phase < PHASES; ++phase)
                        release_visit(p, sink, gap, post, arm, cut, ordered(phase, PHASES, reverse));
                }
    p->pending_after = *mi_pending;
    if (accu_refresh_devices_busy() || p->pending_after != p->pending_before || vi[0])
        p->flags |= BAD_SETUP;
}
