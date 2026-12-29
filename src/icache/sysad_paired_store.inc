/* #4061 paired single-word offers. Both store slots use the original
   SWR1 BANK gate with a separate fixed-length body for the gap sweep. */
enum {
    PAIR_SAME_FORWARD = 7, PAIR_SAME_REVERSE, PAIR_MIXED_FORWARD, PAIR_MIXED_REVERSE,
    PAIR_MAGIC = 0x53575031, /* SWP1 */
    PAIR_GAPS = 21, PAIR_ARMS = 4, PAIR_SINKS = 2, PAIR_WORDS = 8,
    PAIR_FIRST = 1, PAIR_SECOND = 2, PAIR_BOTH = PAIR_FIRST | PAIR_SECOND,
    PAIR_REFRESH = 0x007e3634, PAIR_LAST_AGE = 752,
    PAIR_ALU_CLOCKS = 7 + 2 + SWR_PAIR_SLOTS,
};
enum { PAIR_ALU, PAIR_MI, PAIR_SP, PAIR_PORTS };
enum { PAIR_PER_GAP = PHASES * PAIR_ARMS * PAIR_PORTS, PAIR_ROWS = PAIR_SINKS * PAIR_GAPS * PAIR_PER_GAP };

static const unsigned pair_base[] = {DMEM, RAM};
static const uint8_t pair_routes[][PAIR_SINKS] = {{0, 3}, {2, 1}};
/* Keep each drain boundary and the preceding clock for both Count
   halves and read ports, with a 48-slot quiet control for each route. */
static const uint8_t pair_gaps[][PAIR_GAPS] = {
    {0, 1, 3, 4, 5, 6, 7, 8, 9, 10, 12, 13, 14, 15, 16, 17, 18, 19, 20, 24, 48},
    {0, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 19, 20, 21, 22, 23, 24, 48},
    {0, 3, 4, 5, 6, 7, 8, 10, 11, 12, 13, 14, 15, 16, 19, 20, 21, 22, 23, 24, 48},
    {0, 4, 8, 9, 10, 11, 12, 13, 14, 15, 16, 20, 24, 25, 26, 27, 28, 29, 30, 31, 48},
};

struct pair_live {
    uint32_t origin, phase, first, successor, prime[2], bank[4], stamp[6], value, seeds[2];
    uint32_t tags[SWR_PAIR_TAGS], second;
};
struct pair_row {
    uint8_t route, gap, arm, port, phase, flags;
    uint16_t bad_tags;
    uint32_t bank[4], stamp[6], value, primers[2], payload[4], bad_words;
};
struct pair_packet {
    uint32_t magic, version, stride, expected, count, flags, profile, origin;
    uint32_t code, first, second, slots, elapsed, pending_before, pending_after, sp_status;
    uint32_t saved_dmem[PAIR_WORDS], saved_vi[14], gap_count, gaps[PAIR_GAPS];
    struct pair_row rows[PAIR_ROWS];
};

#define PAIR_LIVE (*(struct pair_live *)ACCU_SCRATCH(cop1_zero_live))
#define PAIR_PACKET (*(struct pair_packet *)ACCU_SCRATCH(probe_packet))

_Static_assert(sizeof PAIR_LIVE <= ACCU_cop1_zero_live_BYTES &&
               sizeof PAIR_PACKET + 64 <= ACCU_probe_packet_BYTES &&
               offsetof(struct pair_live, prime) == SWR_PRIME &&
               offsetof(struct pair_live, bank) == SWR_BANK &&
               offsetof(struct pair_live, stamp) == SWR_STAMP &&
               offsetof(struct pair_live, tags) == SWR_TAGS &&
               offsetof(struct pair_live, second) == SWR_PAIR_SINK &&
               sizeof(struct pair_row) == 80 && offsetof(struct pair_packet, rows) == 240,
               "SWP1 fixed scratch and wire layout");

extern const uint32_t accu_swp_image[], accu_swp_end[], accu_swp_store[], accu_swp_slots[], accu_swp_second[];

static void pair_install(unsigned gap, unsigned arm, unsigned port, unsigned bytes)
{
    uint32_t image[ACCU_cop1_zero_code_BYTES / 4];
    memcpy(image, accu_swp_image, bytes);
    uint32_t *const store = image + (accu_swp_store - accu_swp_image);
    uint32_t *const slots = image + (accu_swp_slots - accu_swp_image);
    if (arm & PAIR_FIRST)
        store[0] = accu_swr_ops[SW];
    if (arm & PAIR_SECOND)
        store[1] = accu_swp_second[0];
    slots[gap] = accu_swr_ops[WIDTHS + (port != PAIR_ALU)];
    slots[gap + 1] = accu_swr_ops[WIDTHS + 2];
    accu_install_code(CODE, image, bytes);
}

static int pair_clocks(const struct pair_row *r)
{
    return (int)(2 * (r->stamp[3] - r->stamp[0]) + half(r->stamp + 3) - half(r->stamp));
}

static void pair_visit(struct pair_packet *p, unsigned route, unsigned gap, unsigned arm,
                       unsigned port, unsigned phase)
{
    const unsigned first = route & 1, second = route >> 1;
    const unsigned successor = port == PAIR_SP ? STATUS_ADDR : MI_VERSION_ADDR;
    for (unsigned sink = 0; sink < PAIR_SINKS; ++sink)
        for (unsigned i = 0; i < PAIR_WORDS; ++i)
            (word(pair_base[sink]) - 2)[i] = initial_word(i);

    PAIR_LIVE = (struct pair_live){.origin = p->origin, .phase = phase,
        .first = pair_base[first], .second = pair_base[second] + 8,
        .successor = successor, .prime = {PEER, RAM + 32}};
    ((void (*)(struct pair_live *))CODE)(&PAIR_LIVE);

    struct pair_row *const r = &p->rows[p->count++];
    *r = (struct pair_row){.route = route, .gap = gap, .arm = arm, .port = port,
        .phase = phase, .value = PAIR_LIVE.value};
    memcpy(r->bank, PAIR_LIVE.bank, sizeof r->bank);
    memcpy(r->stamp, PAIR_LIVE.stamp, sizeof r->stamp);
    memcpy(r->primers, PAIR_LIVE.seeds, sizeof r->primers);
    const uint32_t code_tag = ((SWR_CODE & 0x1ffff000) >> 4) | 0x80;
    for (unsigned i = 0; i < SWR_PAIR_TAGS; ++i)
        if ((PAIR_LIVE.tags[i] & 0x0fffff80u) != code_tag)
            r->bad_tags |= 1u << i;

    /* The post-close RI read orders the stores before the settled snapshot.
       The low and high words of each destination are retained separately. */
    for (unsigned sink = 0; sink < PAIR_SINKS; ++sink)
        for (unsigned i = 0; i < PAIR_WORDS; ++i) {
            const uint32_t got = (word(pair_base[sink]) - 2)[i];
            uint32_t expected = initial_word(i);
            if ((arm & PAIR_FIRST) && sink == first && i == 2)
                expected = SWR_LOW;
            if ((arm & PAIR_SECOND) && sink == second && i == 4)
                expected = SWR_HIGH;
            if (got != expected)
                r->bad_words |= 1u << (sink * PAIR_WORDS + i);
            if (sink == first && (i == 2 || i == 3))
                r->payload[i - 2] = got;
            if (sink == second && (i == 4 || i == 5))
                r->payload[i - 2] = got;
        }
    const uint32_t *const s = r->stamp, *const b = r->bank;
    if (half(s) > 1 || half(s + 3) > 1 || s[2] - s[0] != 3 || s[5] - s[3] != 3 ||
        (2 * ((s[0] - p->origin) % 3) + half(s)) % PHASES != phase ||
        b[1] - b[0] > 96 || b[2] != (PAIR_REFRESH | RI_BANK) || b[2] != b[3] ||
        s[0] - b[1] < SWR_AGE || s[5] - b[0] > PAIR_LAST_AGE || s[3] - s[0] > 128)
        r->flags |= BAD_OPEN;
    if (r->bad_tags)
        r->flags |= BAD_CACHE;
    const uint32_t readback[] = {0, VERSION_WORD, p->sp_status};
    if (r->value != readback[port] || r->primers[0] != PEER_SEED || r->primers[1] != RAM_SEED || r->bad_words)
        r->flags |= BAD_WORD;
    p->flags |= r->flags;
}

static void pair_sweep(struct pair_packet *p, unsigned bytes)
{
    const bool reverse = !(p->profile & 1);
    const bool mixed = p->profile >= PAIR_MIXED_FORWARD;
    for (unsigned r = 0; r < PAIR_SINKS; ++r)
        for (unsigned g = 0; g < p->gap_count; ++g)
            for (unsigned a = 0; a < PAIR_ARMS; ++a)
                for (unsigned t = 0; t < PAIR_PORTS; ++t) {
                    const unsigned route = pair_routes[mixed][ordered(r, PAIR_SINKS, reverse)];
                    const unsigned gap = pair_gaps[route][ordered(g, p->gap_count, reverse)];
                    const unsigned arm = ordered(a, PAIR_ARMS, reverse);
                    const unsigned port = ordered(t, PAIR_PORTS, reverse);
                    pair_install(gap, arm, port, bytes);
                    for (unsigned phase = 0; phase < PHASES; ++phase)
                        pair_visit(p, route, gap, arm, port, ordered(phase, PHASES, reverse));
                }
}

/* Match each single offer to the same position in SWR1. The second
   slot rotates the store phase by one and the first-only arm has one
   extra ALU before the observed gap. In the pair, each RAM offer adds
   six clocks to the occupied envelope on hardware. These floors
   describe the enclosing CPU span and leave the SysAD edges unresolved. */
static int pair_expected(const struct pair_row *r)
{
    static const uint8_t pair_floor[][3] = {
        [PAIR_MI] = {30, 30, 29}, [PAIR_SP] = {37, 38, 37},
    };
    if (r->port == PAIR_ALU)
        return PAIR_ALU_CLOCKS;
    const unsigned phase = r->phase % 3, second_phase = (phase + 1) % 3;
    const unsigned port = r->port == PAIR_SP ? SP_STATUS_READ : MI;
    const int isolated = swr_read_cost(port, (second_phase + r->gap) % 3);
    const unsigned first_sink = r->route & 1, second_sink = r->route >> 1;
    int floor = 0;
    if (r->arm == PAIR_FIRST)
        floor = swr_store_read_floor(first_sink, SW, port, phase) - 1;
    if (r->arm == PAIR_SECOND)
        floor = swr_store_read_floor(second_sink, SW, port, second_phase);
    if (r->arm == PAIR_BOTH)
        floor = pair_floor[r->port][phase] + 6 * (first_sink + second_sink);
    const int busy = floor - (int)r->gap;
    return PAIR_ALU_CLOCKS + (busy > isolated ? busy : isolated);
}

static void pair_score(struct accu_result *result, struct pair_packet *p)
{
    for (unsigned i = 0; i < p->count; i += PAIR_PER_GAP) {
        int observed[PHASES][PAIR_PORTS][PAIR_ARMS], expected[PHASES][PAIR_PORTS][PAIR_ARMS];
        uint32_t lo[PHASES] = {0}, hi[PHASES];
        for (unsigned f = 0; f < PHASES; ++f)
            hi[f] = UINT32_MAX;
        for (unsigned j = i; j < i + PAIR_PER_GAP; ++j) {
            const struct pair_row *const r = &p->rows[j];
            const int actual = pair_clocks(r), want = pair_expected(r);
            const unsigned phase = r->phase;
            observed[phase][r->port][r->arm] = actual;
            expected[phase][r->port][r->arm] = want;
            accu_timing_check(result, actual, want, want);
            const uint32_t start = r->stamp[0] - r->bank[1], end = r->stamp[0] - r->bank[0];
            if (start > lo[phase])
                lo[phase] = start;
            if (end < hi[phase])
                hi[phase] = end;
        }
        for (unsigned phase = 0; phase < PHASES; ++phase) {
            if (lo[phase] > hi[phase]) {
                p->flags |= BAD_MATCH;
                continue;
            }
            for (unsigned port = PAIR_MI; port < PAIR_PORTS; ++port)
                for (unsigned arm = 0; arm < PAIR_BOTH; ++arm) {
                    const int actual = observed[phase][port][PAIR_BOTH] - observed[phase][PAIR_ALU][PAIR_BOTH] -
                                       observed[phase][port][arm] + observed[phase][PAIR_ALU][arm];
                    const int want = expected[phase][port][PAIR_BOTH] - expected[phase][PAIR_ALU][PAIR_BOTH] -
                                     expected[phase][port][arm] + expected[phase][PAIR_ALU][arm];
                    accu_timing_check(result, actual, want, want);
                }
        }
    }
    if (p->flags)
        accu_exact(result, p->flags, 0);
}

static void pair_restore(void)
{
    for (unsigned i = 0; i < PAIR_WORDS; ++i)
        (word(DMEM) - 2)[i] = PAIR_PACKET.saved_dmem[i];
    accu_probe_restore_video();
}

static void pair_finish(struct accu_result *result)
{
    struct pair_packet *const p = &PAIR_PACKET;
    p->elapsed = TICKS_READ() - p->elapsed;
    for (unsigned i = 0; i < PAIR_WORDS; ++i)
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
            pair_score(result, p);
    }
    accu_probe_capture(ID, p, offsetof(struct pair_packet, rows) + p->count * sizeof(struct pair_row));
}

static void pair_test(struct accu_result *result, unsigned profile)
{
    struct pair_packet *const p = &PAIR_PACKET;
    const unsigned bytes = 4 * (accu_swp_end - accu_swp_image);
    *p = (struct pair_packet){.magic = PAIR_MAGIC, .version = 2, .stride = sizeof(struct pair_row),
        .expected = PAIR_ROWS, .profile = profile, .elapsed = TICKS_READ(),
        .code = SWR_CODE, .first = SWR_CODE + 4 * (accu_swp_store - accu_swp_image),
        .slots = SWR_CODE + 4 * (accu_swp_slots - accu_swp_image), .gap_count = PAIR_GAPS};
    p->second = p->first + 4;
    const uint8_t *const routes = pair_routes[profile >= PAIR_MIXED_FORWARD];
    for (unsigned i = 0; i < p->gap_count; ++i)
        p->gaps[i] = (uint32_t)pair_gaps[routes[1]][i] << 16 | pair_gaps[routes[0]][i];
    if (bytes > ACCU_cop1_zero_code_BYTES || !accu_guard_rcp_origin(&p->origin) ||
        (*ri & ~RI_BANK) != PAIR_REFRESH || accu_refresh_devices_busy()) {
        p->flags = BAD_SETUP;
        accu_exact(result, p->flags, 0);
        accu_probe_capture(ID, p, offsetof(struct pair_packet, rows));
        return;
    }
    for (unsigned i = 0; i < 14; ++i)
        p->saved_vi[i] = vi[i];
    for (unsigned i = 0; i < PAIR_WORDS; ++i)
        p->saved_dmem[i] = (word(DMEM) - 2)[i];
    p->sp_status = *word(STATUS_ADDR);
    accu_probe_save_video();
    accu_on_cleanup(pair_restore);
    accu_after_cleanup(pair_finish);
    if (!accu_probe_quiet_ntsc_video()) {
        p->flags = BAD_SETUP;
        return;
    }
    p->pending_before = *mi_pending;
    data_cache_hit_writeback_invalidate((void *)((RAM & 0x9fffffffu) - 16), 64);
    data_cache_hit_writeback_invalidate((void *)((PEER & 0x9fffffffu) - 16), 32);
    *word(RAM + 32) = RAM_SEED;
    *word(PEER) = PEER_SEED;
    pair_sweep(p, bytes);
    p->pending_after = *mi_pending;
    if (accu_refresh_devices_busy() || p->pending_after != p->pending_before || vi[0])
        p->flags |= BAD_SETUP;
}
