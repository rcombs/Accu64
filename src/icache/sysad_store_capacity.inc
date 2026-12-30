/* Keep the successor at the same PC. A separate copy of the closing
   triplet stops before the successor, after issue, after the dependent
   use, or after an independent later MI_VERSION read. */
enum {
    CAP_DMEM_FORWARD = 0x0b, CAP_DMEM_REVERSE, CAP_RAM_FORWARD, CAP_RAM_REVERSE,
    CAP_MAGIC = 0x53574331, /* SWC1 */
    CAP_STORES = 5, CAP_WORDS = 14, CAP_ROWS = 2800, CAP_SPACED = 80, CAP_HIT_SEED = 0x29487d26,
    CAP_NOMINAL = 7 + SWR_CAP_PRE, CAP_CODE_BYTES = ACCU_refresh_field_code_BYTES,
};
enum { CAP_ALU, CAP_MI, CAP_SP, CAP_HIT };
enum {
    CAP_TRAIN, CAP_ALU_ISSUE, CAP_ALU_USE, CAP_MI_ISSUE, CAP_MI_USE, CAP_SP_ISSUE, CAP_SP_USE,
    CAP_HIT_ISSUE, CAP_HIT_USE, CAP_ALU_LATE, CAP_MI_LATE, CAP_SP_LATE, CAP_HIT_LATE,
    CAP_MI_SETUP, CAP_SP_SETUP, CAP_CUTS,
};
static const struct capacity_cut { uint8_t port, stop; bool setup; } cap_cuts[CAP_CUTS] = {
    {CAP_ALU, 0, false}, {CAP_ALU, 1, false}, {CAP_ALU, 2, false},
    {CAP_MI, 1, false}, {CAP_MI, 2, false}, {CAP_SP, 1, false}, {CAP_SP, 2, false},
    {CAP_HIT, 1, false}, {CAP_HIT, 2, false},
    {CAP_ALU, SWR_CAP_TAIL, false}, {CAP_MI, SWR_CAP_TAIL, false},
    {CAP_SP, SWR_CAP_TAIL, false}, {CAP_HIT, SWR_CAP_TAIL, false},
    {CAP_MI, 2, true}, {CAP_SP, 2, true},
};
static const uint8_t cap_edges[2][CAP_STORES + 1][2] = {
    [TO_SP] = {{0, 0}, {3, 11}, {12, 20}, {22, 30}, {31, 39}, {39, 47}},
    [TO_RAM] = {{0, 0}, {9, 17}, {24, 32}, {40, 48}, {55, 63}, {69, 77}},
};

struct capacity_live {
    uint32_t origin, phase, sink, successor, prime[2], bank[4], stamp[6], value, seeds[2];
    uint32_t tags[SWR_CAP_TAGS], late, pad[2], hit;
};
struct capacity_row {
    uint8_t depth, gap, cut, phase;
    uint16_t flags, bad_tags;
    uint32_t bank[4], stamp[6], value, late, primers[2], bad_words, payload[CAP_STORES];
};
struct capacity_packet {
    uint32_t magic, version, stride, expected, count, flags, profile, origin;
    uint32_t code, successor, elapsed, pending_before, pending_after, sp_status;
    uint32_t saved_dmem[CAP_WORDS], saved_vi[14];
    struct capacity_row rows[CAP_ROWS];
};

#define CAP_LIVE (*(struct capacity_live *)ACCU_SCRATCH(cop1_zero_live))
#define CAP_PACKET (*(struct capacity_packet *)ACCU_SCRATCH(probe_packet))

_Static_assert(sizeof CAP_LIVE <= ACCU_cop1_zero_live_BYTES && sizeof CAP_PACKET + 64 <= ACCU_probe_packet_BYTES &&
               ACCU_SCRATCH_BASE + ACCU_refresh_field_code_OFFSET == SWR_CODE &&
               offsetof(struct capacity_live, prime) == SWR_PRIME &&
               offsetof(struct capacity_live, bank) == SWR_BANK &&
               offsetof(struct capacity_live, stamp) == SWR_STAMP &&
               offsetof(struct capacity_live, tags) == SWR_TAGS &&
               offsetof(struct capacity_live, late) == SWR_CAP_LATE &&
               offsetof(struct capacity_live, hit) == SWR_CAP_HIT &&
               CAP_SPACED + CAP_STORES <= SWR_CAP_PRE &&
               sizeof(struct capacity_row) == 88 && offsetof(struct capacity_packet, rows) == 168,
               "SWC1 fixed scratch and wire layout");

extern const uint32_t accu_swc_image[], accu_swc_end[], accu_swc_slots[], accu_swc_close[], accu_swc_later[];

static unsigned cap_address(unsigned port)
{
    if (port == CAP_HIT)
        return (uintptr_t)&CAP_LIVE.hit;
    return port == CAP_SP ? STATUS_ADDR : MI_VERSION_ADDR;
}

static bool cap_selected(unsigned sink, unsigned depth, unsigned gap, unsigned cut)
{
    if (!depth && gap != 0 && gap != 2 && gap != CAP_SPACED)
        return false;
    if (cap_cuts[cut].setup)
        return gap == 2;
    if (gap == 0 || gap == CAP_SPACED)
        return true;
    const uint8_t *const edge = cap_edges[sink][depth];
    if (gap > 2 && !(gap >= edge[0] && gap <= edge[1]) && !(sink == TO_RAM && depth == 5 && gap == 64))
        return false;
    return cut == CAP_TRAIN || cut == CAP_ALU_USE || cut == CAP_MI_USE || cut == CAP_SP_USE || cut == CAP_HIT_USE;
}

static void cap_install(unsigned depth, unsigned gap, unsigned cut, unsigned bytes)
{
    uint32_t image[CAP_CODE_BYTES / 4];
    const struct capacity_cut *const plan = &cap_cuts[cut];
    memcpy(image, accu_swc_image, bytes);
    uint32_t *const successor = image + (accu_swc_slots - accu_swc_image) + SWR_CAP_PRE;
    for (unsigned i = 0; i < depth; ++i)
        successor[(int)i - (int)(gap + depth)] = accu_swr_ops[SW] | (8 * (CAP_STORES - depth + i));
    if (plan->setup) {
        const unsigned address = cap_address(plan->port);
        successor[-2] = 0x3c060000u | (address >> 16); /* lui a2 */
        successor[-1] = 0x34c60000u | (address & 0xffffu); /* ori a2,a2 */
    }
    if (plan->stop) {
        successor[0] = accu_swr_ops[WIDTHS + (plan->port != CAP_ALU)];
        if (plan->stop > 1)
            successor[1] = accu_swr_ops[WIDTHS + 2];
        if (plan->stop == SWR_CAP_TAIL)
            memcpy(successor + SWR_CAP_TAIL - 2, accu_swc_later, 2 * sizeof *accu_swc_later);
    }
    memcpy(successor + plan->stop, accu_swc_close, 4 * (accu_swc_end - accu_swc_close));
    accu_install_code(CODE, image, bytes);
}

static int cap_clocks(const struct capacity_row *r)
{
    return (int)(2 * (r->stamp[3] - r->stamp[0]) + half(r->stamp + 3) - half(r->stamp));
}

static void cap_visit(struct capacity_packet *p, unsigned sink, unsigned depth, unsigned gap,
                      unsigned cut, unsigned phase)
{
    const struct capacity_cut *const plan = &cap_cuts[cut];
    volatile uint32_t *const words = word(sink) - 2;
    for (unsigned i = 0; i < CAP_WORDS; ++i)
        words[i] = initial_word(i);

    CAP_LIVE = (struct capacity_live){.origin = p->origin, .phase = phase, .sink = sink,
        .successor = cap_address(plan->port), .prime = {PEER, RAM + 64}, .hit = CAP_HIT_SEED};
    ((void (*)(struct capacity_live *))CODE)(&CAP_LIVE);

    struct capacity_row *const r = &p->rows[p->count++];
    *r = (struct capacity_row){.depth = depth, .gap = gap, .cut = cut, .phase = phase,
        .value = CAP_LIVE.value, .late = plan->stop == SWR_CAP_TAIL ? CAP_LIVE.late : 0};
    memcpy(r->bank, CAP_LIVE.bank, sizeof r->bank);
    memcpy(r->stamp, CAP_LIVE.stamp, sizeof r->stamp);
    memcpy(r->primers, CAP_LIVE.seeds, sizeof r->primers);
    const uint32_t cache_tag = ((SWR_CODE & 0x1ffff000) >> 4) | 0x80;
    for (unsigned i = 0; i < SWR_CAP_TAGS; ++i)
        if ((CAP_LIVE.tags[i] & 0x0fffff80u) != cache_tag)
            r->bad_tags |= 1u << i;
    for (unsigned i = 0; i < CAP_WORDS; ++i) {
        const uint32_t got = words[i];
        const bool target = i >= 2 && i < 2 + 2 * CAP_STORES && !(i & 1);
        const bool written = target && (i - 2) / 2 >= CAP_STORES - depth;
        if (got != (written ? SWR_LOW : initial_word(i)))
            r->bad_words |= 1u << i;
        if (target)
            r->payload[(i - 2) / 2] = got;
    }
    const uint32_t *const s = r->stamp, *const b = r->bank;
    if (half(s) > 1 || half(s + 3) > 1 || s[2] - s[0] != 3 || s[5] - s[3] != 3 ||
        (2 * ((s[0] - p->origin) % 3) + half(s)) % PHASES != phase ||
        b[1] - b[0] > 96 || b[2] != (PAIR_REFRESH | RI_BANK) || b[2] != b[3] ||
        s[0] - b[1] < SWR_AGE || s[5] - b[0] > PAIR_LAST_AGE || s[3] - s[0] > 128)
        r->flags |= BAD_OPEN;
    if (r->bad_tags)
        r->flags |= BAD_CACHE;
    const uint32_t values[] = {0, VERSION_WORD, p->sp_status, CAP_HIT_SEED};
    if (r->value != values[plan->port] || (plan->stop == SWR_CAP_TAIL && r->late != VERSION_WORD) ||
        r->primers[0] != PEER_SEED || r->primers[1] != RAM_SEED || r->bad_words)
        r->flags |= BAD_WORD;
    p->flags |= r->flags;
}

static int cap_read_span(unsigned sink, unsigned depth, unsigned port, unsigned rotation, int gap, unsigned arrival)
{
    static const uint8_t isolated[][3] = {[CAP_MI] = {14, 14, 13}, [CAP_SP] = {24, 25, 24}};
    /* Observed release endpoints after subtracting the store-only stop.
       Index each triplet by opening phase minus the nominal gap. */
    static const uint8_t floors[2][CAP_STORES + 1][2][3] = {
        [TO_SP] = {{{0}}, {{22, 23, 22}, {30, 30, 29}}, {{31, 32, 32}, {39, 39, 40}},
                   {{42, 41, 41}, {49, 48, 49}}, {{51, 51, 50}, {58, 59, 58}}, {{59, 58, 59}, {66, 66, 66}}},
        [TO_RAM] = {{{0}}, {{28, 29, 28}, {36, 36, 35}}, {{43, 44, 44}, {51, 51, 52}},
                    {{60, 59, 59}, {67, 66, 67}}, {{75, 75, 74}, {82, 83, 82}}, {{89, 88, 89}, {96, 96, 96}}},
    };
    const int idle = isolated[port][arrival % 3];
    const int occupied = floors[sink][depth][port == CAP_SP][rotation] - gap;
    return occupied > idle ? occupied : idle;
}

static int cap_span(unsigned sink, unsigned depth, unsigned gap, unsigned cut, unsigned rotation, unsigned arrival)
{
    const struct capacity_cut *const plan = &cap_cuts[cut];
    if (!plan->stop)
        return 0;
    const bool external = plan->port == CAP_MI || plan->port == CAP_SP;
    const int use = external ? cap_read_span(sink, depth, plan->port, rotation, gap, arrival) :
                    plan->port == CAP_ALU ? 2 : 3;
    if (plan->stop == 1)
        return external ? use - 2 : 1;
    if (plan->stop == SWR_CAP_TAIL) {
        /* The two ALUs after use overlap any remaining store delay.
           An earlier uncached read already drains the outgoing buffer. */
        const int lead = use + 2;
        return lead + cap_read_span(sink, external ? 0 : depth, CAP_MI, rotation, gap + lead, arrival + lead);
    }
    return use;
}

static void cap_score(struct accu_result *result, struct capacity_packet *p)
{
    const unsigned sink = p->profile >= CAP_RAM_FORWARD ? TO_RAM : TO_SP;
    const struct capacity_row *empty[PHASES][CAP_CUTS] = {0};
    for (unsigned i = 0; i < p->count; ++i) {
        const struct capacity_row *const r = &p->rows[i];
        if (!r->depth && !r->gap)
            empty[r->phase][r->cut] = r;
    }
    for (unsigned start = 0; start < p->count;) {
        const struct capacity_row *const base = &p->rows[start];
        const struct capacity_row *cells[PHASES][CAP_CUTS] = {0};
        unsigned end = start;
        do {
            const struct capacity_row *const r = &p->rows[end++];
            cells[r->phase][r->cut] = r;
        } while (end < p->count && p->rows[end].depth == base->depth && p->rows[end].gap == base->gap);
        for (unsigned phase = 0; phase < PHASES; ++phase) {
            const struct capacity_row *const train = cells[phase][CAP_TRAIN];
            const int train_clocks = cap_clocks(train);
            const unsigned rotation = (phase + 3 - base->gap % 3) % 3;
            const int expect_train = CAP_NOMINAL + (base->depth == CAP_STORES ? 1 + (rotation != 0) : 0);
            accu_timing_check(result, train_clocks, expect_train, expect_train);
            const unsigned arrival = (phase + train_clocks) % PHASES;
            const unsigned isolated_phase = (arrival + PHASES - CAP_NOMINAL % PHASES) % PHASES;
            uint32_t lo = train->stamp[0] - train->bank[1], hi = train->stamp[0] - train->bank[0];
            for (unsigned cut = CAP_TRAIN + 1; cut < CAP_CUTS; ++cut) {
                const struct capacity_row *const r = cells[phase][cut];
                if (!r)
                    continue;
                const unsigned baseline_cut = cut == CAP_MI_SETUP ? CAP_MI_USE : cut == CAP_SP_SETUP ? CAP_SP_USE : cut;
                const struct capacity_row *const controls[] = {r, empty[isolated_phase][CAP_TRAIN],
                                                               empty[isolated_phase][baseline_cut]};
                for (unsigned i = 0; i < sizeof controls / sizeof *controls; ++i) {
                    const struct capacity_row *const c = controls[i];
                    const uint32_t l = c->stamp[0] - c->bank[1], h = c->stamp[0] - c->bank[0];
                    if (l > lo)
                        lo = l;
                    if (h < hi)
                        hi = h;
                }
                const int observed = cap_clocks(r) - train_clocks;
                const int expected = cap_span(sink, r->depth, r->gap, cut, rotation, arrival);
                accu_timing_check(result, observed, expected, expected);
                const int idle = cap_clocks(controls[2]) - cap_clocks(controls[1]);
                const int expect_idle = cap_span(sink, 0, 0, baseline_cut, 0, arrival);
                accu_timing_check(result, observed - idle, expected - expect_idle, expected - expect_idle);
            }
            if (lo > hi)
                p->flags |= BAD_MATCH;
        }
        start = end;
    }
    if (p->flags)
        accu_exact(result, p->flags, 0);
}

static void cap_restore(void)
{
    for (unsigned i = 0; i < CAP_WORDS; ++i)
        (word(DMEM) - 2)[i] = CAP_PACKET.saved_dmem[i];
    accu_probe_restore_video();
}

static void cap_finish(struct accu_result *result)
{
    struct capacity_packet *const p = &CAP_PACKET;
    p->elapsed = TICKS_READ() - p->elapsed;
    for (unsigned i = 0; i < CAP_WORDS; ++i)
        if ((word(DMEM) - 2)[i] != p->saved_dmem[i])
            p->flags |= BAD_RESTORE;
    for (unsigned i = 0; i < 14; ++i)
        if (i != 4 && vi[i] != p->saved_vi[i])
            p->flags |= BAD_RESTORE;
    if (*word(STATUS_ADDR) != p->sp_status)
        p->flags |= BAD_RESTORE;
    if (p->count != p->expected)
        p->flags |= BAD_SETUP;
    if (result->kind != ACCU_FAULT) {
        accu_exact(result, p->flags, 0);
        if (!p->flags)
            cap_score(result, p);
    }
    accu_probe_capture(ID, p, offsetof(struct capacity_packet, rows) + p->count * sizeof p->rows[0]);
}

static void cap_test(struct accu_result *result, unsigned profile)
{
    struct capacity_packet *const p = &CAP_PACKET;
    const unsigned bytes = 4 * (accu_swc_end - accu_swc_image);
    const unsigned sink = profile >= CAP_RAM_FORWARD ? TO_RAM : TO_SP;
    const bool reverse = !(profile & 1);
    *p = (struct capacity_packet){.magic = CAP_MAGIC, .version = 1, .stride = sizeof p->rows[0],
        .profile = profile, .elapsed = TICKS_READ(), .code = SWR_CODE,
        .successor = SWR_CODE + 4 * (accu_swc_slots - accu_swc_image + SWR_CAP_PRE)};
    for (unsigned depth = 0; depth <= CAP_STORES; ++depth)
        for (unsigned gap = 0; gap <= CAP_SPACED; ++gap)
            for (unsigned cut = 0; cut < CAP_CUTS; ++cut)
                p->expected += PHASES * cap_selected(sink, depth, gap, cut);
    if (p->expected > CAP_ROWS || bytes > CAP_CODE_BYTES || !accu_guard_rcp_origin(&p->origin) ||
        (*ri & ~RI_BANK) != PAIR_REFRESH || accu_refresh_devices_busy()) {
        p->flags = BAD_SETUP;
        accu_exact(result, p->flags, 0);
        accu_probe_capture(ID, p, offsetof(struct capacity_packet, rows));
        return;
    }
    for (unsigned i = 0; i < 14; ++i)
        p->saved_vi[i] = vi[i];
    for (unsigned i = 0; i < CAP_WORDS; ++i)
        p->saved_dmem[i] = (word(DMEM) - 2)[i];
    p->sp_status = *word(STATUS_ADDR);
    accu_probe_save_video();
    accu_on_cleanup(cap_restore);
    accu_after_cleanup(cap_finish);
    if (!accu_probe_quiet_ntsc_video()) {
        p->flags = BAD_SETUP;
        return;
    }
    p->pending_before = *mi_pending;
    data_cache_hit_writeback_invalidate((void *)((RAM & 0x9fffffffu) - 16), 96);
    data_cache_hit_writeback_invalidate((void *)((PEER & 0x9fffffffu) - 16), 32);
    *word(RAM + 64) = RAM_SEED;
    *word(PEER) = PEER_SEED;
    for (unsigned d = 0; d <= CAP_STORES; ++d)
        for (unsigned g = 0; g <= CAP_SPACED; ++g)
            for (unsigned t = 0; t < CAP_CUTS; ++t) {
                const unsigned depth = ordered(d, CAP_STORES + 1, reverse);
                const unsigned gap = ordered(g, CAP_SPACED + 1, reverse);
                const unsigned cut = ordered(t, CAP_CUTS, reverse);
                if (!cap_selected(sink, depth, gap, cut))
                    continue;
                cap_install(depth, gap, cut, bytes);
                for (unsigned phase = 0; phase < PHASES; ++phase)
                    cap_visit(p, pair_base[sink], depth, gap, cut, ordered(phase, PHASES, reverse));
            }
    p->pending_after = *mi_pending;
    if (accu_refresh_devices_busy() || p->pending_after != p->pending_before || vi[0])
        p->flags |= BAD_SETUP;
}
