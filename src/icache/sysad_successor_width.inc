/* SWR1's posted SW followed by a width-selected uncached read. The
   fixed opening, store PC, peer-row primers and dependency stay shared. */
enum {
    SRD_ID = 4067, SRD_MAGIC = 0x53524431, /* SRD1 */
    SRD_FORWARD = 1, SRD_REVERSE = 2, SRD_IMEM_FORWARD = 3, SRD_IMEM_REVERSE = 4,
    SRD_HIGH = 0xa7b9c3d5u, SRD_LOW = 0x496b8dafu,
    SRD_GUARD_LEFT = 0x12386abcu, SRD_GUARD_RIGHT = 0x9c725641u,
    SRD_ALU_CLOCKS = 8 + SRD_SLOTS,
};
enum { SRD_ALU, SRD_LB, SRD_LHU, SRD_LW, SRD_LWU, SRD_LD, SRD_OPS };

static const uint8_t srd_gaps[SINKS][8] = {
    {0, 1, 4, 5, 6, 7, 8, 16},
    {0, 1, 10, 11, 12, 13, 14, 16},
};
enum { SRD_GAPS = sizeof srd_gaps[0], SRD_MAX_ROWS = PHASES * SINKS * 2 * (SRD_GAPS * SRD_OPS + 3 * 3) };
static const uint32_t srd_source[] = {SRD_GUARD_LEFT, SRD_HIGH, SRD_LOW, SRD_GUARD_RIGHT};

struct srd_live {
    struct live base;
    uint64_t data;
    uint32_t later;
};
struct srd_row {
    uint32_t sink, gap, post, op, follow, flags;
    struct srd_live live;
    uint32_t sink_words[6], source_words[4];
};
struct srd_packet {
    uint32_t magic, version, parameter, count, expected, flags, origin, elapsed;
    uint32_t store, slots, read_address, mi_before, mi_after, sp_before, sp_after;
    uint32_t saved_dmem[6], saved_imem[4], saved_vi[14];
    struct srd_row rows[SRD_MAX_ROWS];
};

#define SRD_LIVE (*(struct srd_live *)ACCU_SCRATCH(cop1_zero_live))
#define SRD_PACKET (*(struct srd_packet *)ACCU_SCRATCH(probe_packet))

extern const uint32_t accu_srd_width_image[], accu_srd_width_end[], accu_srd_width_store[], accu_srd_width_slots[], accu_srd_width_ops[];

_Static_assert(offsetof(struct srd_live, data) == SRD_DATA && offsetof(struct srd_live, later) == SRD_LATER &&
               sizeof(struct srd_live) <= ACCU_cop1_zero_live_BYTES &&
               SRD_SLOTS + 8 + 7 <= SRD_TAG_LINES * 8 &&
               offsetof(struct srd_packet, rows) == 160 && sizeof(struct srd_row) == 176 &&
               sizeof(struct srd_packet) <= ACCU_probe_packet_BYTES,
               "SRD1 fixed worker, trace and complete scope");
_Static_assert((PEER & 7) == 0 && (IMEM & 7) == 0 && SRD_GAPS == 8, "SRD1 aligned successor");

static void srd_install(unsigned bytes, unsigned gap, bool post, unsigned op, bool follow)
{
    uint32_t image[ACCU_cop1_zero_code_BYTES / 4];
    memcpy(image, accu_srd_width_image, bytes);
    image[accu_srd_width_store - accu_srd_width_image] = accu_swr_ops[post ? SW : NOP];
    uint32_t *const slots = image + (accu_srd_width_slots - accu_srd_width_image);
    slots[gap] = accu_srd_width_ops[op];
    slots[gap + 1] = accu_swr_ops[WIDTHS + 2];
    slots[gap + 2] = accu_srd_width_ops[SRD_OPS + follow];
    slots[gap + 3] = accu_srd_width_ops[SRD_OPS + 2];
    accu_install_code(CODE, image, bytes);
}

static unsigned srd_inspect(const struct srd_packet *p, const struct srd_row *r)
{
    const struct live *const w = &r->live.base;
    const uint32_t *const s = w->stamp, *const b = w->bank;
    unsigned bad = 0;
    if (half(s) > 1 || half(s + 3) > 1 || s[2] - s[0] != 3 || s[5] - s[3] != 3 ||
        (2 * ((s[0] - w->origin) % 3) + half(s)) % PHASES != w->phase ||
        b[1] - b[0] > 96 || (b[2] & (RI_BANK | RI_ENABLE)) != (RI_BANK | RI_ENABLE) ||
        b[2] != b[3] || s[0] - b[1] < SWR_AGE || s[5] - b[0] > LAST_QUIET_AGE ||
        s[3] - s[0] > 128)
        bad |= BAD_OPEN;
    const uint32_t tag = ((SWR_CODE & 0x1ffff000) >> 4) | 0x80;
    for (unsigned i = 0; i < SRD_TAG_LINES; ++i)
        if ((w->tags[i] & 0x0fffff80u) != tag)
            bad |= BAD_CACHE;

    /* VR4300 UM §17.3. A negative byte and word exercise the high
       register bits. The unsigned half and LWU retain their zero fill. */
    static const uint64_t expected[SRD_OPS] = {
        [SRD_ALU] = 0, [SRD_LB] = UINT64_C(0xffffffffffffffa7),
        [SRD_LHU] = UINT64_C(0xa7b9), [SRD_LW] = UINT64_C(0xffffffffa7b9c3d5),
        [SRD_LWU] = UINT64_C(0xa7b9c3d5), [SRD_LD] = UINT64_C(0xa7b9c3d5496b8daf),
    };
    if (r->live.data != expected[r->op] || r->live.later != (r->follow ? VERSION_WORD : 0) ||
        w->seeds[0] != SRD_HIGH || w->seeds[1] != RAM_SEED || w->successor != p->read_address)
        bad |= BAD_WORD;
    for (unsigned i = 0; i < 6; ++i)
        if (r->sink_words[i] != (i == 2 && r->post ? SWR_LOW : initial_word(i)))
            bad |= BAD_WORD;
    for (unsigned i = 0; i < sizeof srd_source / sizeof srd_source[0]; ++i)
        if (r->source_words[i] != srd_source[i])
            bad |= BAD_WORD;
    return bad;
}

static void srd_visit(struct srd_packet *p, unsigned sink, unsigned gap, unsigned post,
                      unsigned op, unsigned follow, unsigned phase)
{
    const unsigned address = sink == TO_SP ? DMEM : RAM;
    volatile uint32_t *const words = word(address) - 2;
    for (unsigned i = 0; i < 6; ++i)
        words[i] = initial_word(i);
    SRD_LIVE = (struct srd_live){.base = {
        .origin = p->origin, .phase = phase, .sink = address, .successor = p->read_address,
        .prime = {PEER, RAM + 16},
    }};
    ((void (*)(struct srd_live *))CODE)(&SRD_LIVE);

    struct srd_row *const r = &p->rows[p->count++];
    *r = (struct srd_row){.sink = sink, .gap = gap, .post = post, .op = op, .follow = follow, .live = SRD_LIVE};
    for (unsigned i = 0; i < 6; ++i)
        r->sink_words[i] = words[i];
    for (unsigned i = 0; i < sizeof srd_source / sizeof srd_source[0]; ++i)
        r->source_words[i] = (word(p->read_address) - 1)[i];
    r->flags = srd_inspect(p, r);
    p->flags |= r->flags;
}

static int srd_clocks(const struct srd_row *r)
{
    const uint32_t *const s = r->live.base.stamp;
    return (int)(2 * (s[3] - s[0]) + half(s + 3) - half(s));
}

static bool srd_match(const struct srd_row *const *rows, unsigned count)
{
    uint32_t low = 0, high = UINT32_MAX;
    const uint32_t bank = rows[0]->live.base.bank[2];
    for (unsigned i = 0; i < count; ++i) {
        if (!rows[i] || rows[i]->live.base.bank[2] != bank)
            return false;
        const struct live *const w = &rows[i]->live.base;
        const unsigned lo = w->stamp[0] - w->bank[1], hi = w->stamp[0] - w->bank[0];
        if (lo > low)
            low = lo;
        if (hi < high)
            high = hi;
    }
    return low <= high;
}

/* The write/read turn has a common address-transfer shape (VR4300 UM
   §§12.6.2 and 12.7.2). Fit the isolated and occupied return phases
   separately. LD changes the response costs without shifting the
   first sampled zero interaction on peer RDRAM. */
static int srd_expected(const struct srd_row *r, bool imem, bool follow)
{
    static const uint8_t isolated_ld[] = {2, 1, 2};
    static const uint8_t occupied_ld[] = {2, 1, 1};
    const unsigned phase = r->live.base.phase % 3;
    int primary = 0;
    if (r->op != SRD_ALU) {
        const unsigned slot_phase = (phase + r->gap) % 3;
        const unsigned port = imem ? SP_STATUS_READ : OPEN_RAM;
        primary = swr_read_cost(port, slot_phase) + (imem ? 6 : 0);
        if (r->op == SRD_LD)
            primary += isolated_ld[slot_phase];
        if (r->post) {
            int occupied = swr_store_read_floor(r->sink, SW, port, phase) +
                           (imem ? 6 : 18) - (int)r->gap;
            if (r->op == SRD_LD)
                occupied += occupied_ld[phase];
            if (occupied > primary)
                primary = occupied;
        }
    }
    if (!follow)
        return SRD_ALU_CLOCKS + primary;

    /* The MI load follows the first result use. In the ALU sham it
       can still encounter the posted SW. In the load arm its nominal
       slot is displaced by the complete primary read/use cost. */
    const unsigned mi_gap = r->gap + 2;
    int secondary = swr_read_cost(MI, (phase + mi_gap + (unsigned)primary) % 3);
    if (r->op == SRD_ALU && r->post) {
        const int occupied = swr_store_read_floor(r->sink, SW, MI, phase) - (int)mi_gap;
        if (occupied > secondary)
            secondary = occupied;
    }
    return SRD_ALU_CLOCKS + primary + secondary;
}

static void srd_score(struct accu_result *result, struct srd_packet *p)
{
    unsigned i = 0;
    const bool imem = p->read_address == IMEM;
    while (i < p->count) {
        const struct srd_row *const first = &p->rows[i];
        const struct srd_row *cells[PHASES][2][SRD_OPS][2] = {0};
        do {
            const struct srd_row *const r = &p->rows[i++];
            cells[r->live.base.phase][r->post][r->op][r->follow] = r;
            const int n = srd_expected(r, imem, r->follow);
            accu_timing_check(result, srd_clocks(r), n, n);
        } while (i < p->count && p->rows[i].sink == first->sink && p->rows[i].gap == first->gap);
        for (unsigned phase = 0; phase < PHASES; ++phase) {
            for (unsigned op = SRD_LB; op < SRD_OPS; ++op) {
                if (imem && op != SRD_LW)
                    continue;
                const struct srd_row *const group[] = {
                    cells[phase][0][SRD_ALU][0], cells[phase][1][SRD_ALU][0],
                    cells[phase][0][op][0], cells[phase][1][op][0],
                };
                if (!group[0] || !srd_match(group, sizeof group / sizeof group[0])) {
                    p->flags |= BAD_MATCH;
                    continue;
                }
                const int delta = srd_clocks(group[3]) - srd_clocks(group[2]) -
                                  srd_clocks(group[1]) + srd_clocks(group[0]);
                const int n = srd_expected(group[3], imem, false) - srd_expected(group[2], imem, false);
                accu_timing_check(result, delta, n, n);
            }
            for (unsigned post = 0; post < 2; ++post)
                for (unsigned op = 0; op < SRD_OPS; ++op) {
                    const struct srd_row *const pair[] = {cells[phase][post][op][0], cells[phase][post][op][1]};
                    if (!pair[1])
                        continue;
                    if (!pair[0] || !srd_match(pair, 2)) {
                        p->flags |= BAD_MATCH;
                        continue;
                    }
                    const int delta = srd_clocks(pair[1]) - srd_clocks(pair[0]);
                    const int n = srd_expected(pair[1], false, true) - srd_expected(pair[0], false, false);
                    accu_timing_check(result, delta, n, n);
                }
        }
    }
    if (p->flags)
        accu_exact(result, p->flags, 0);
}

static void srd_restore(void)
{
    const struct srd_packet *const p = &SRD_PACKET;
    for (unsigned i = 0; i < 6; ++i)
        (word(DMEM) - 2)[i] = p->saved_dmem[i];
    if (p->read_address == IMEM)
        for (unsigned i = 0; i < 4; ++i)
            (word(IMEM) - 1)[i] = p->saved_imem[i];
    accu_vi_stop_scanout();
    for (unsigned i = 1; i < 14; ++i)
        if (i != 4 && vi[i] != p->saved_vi[i])
            vi[i] = p->saved_vi[i];
    vi[0] = p->saved_vi[0];
}

static void srd_finish(struct accu_result *result)
{
    struct srd_packet *const p = &SRD_PACKET;
    p->elapsed = TICKS_READ() - p->elapsed;
    if (p->count != p->expected)
        p->flags |= BAD_SETUP;
    for (unsigned i = 0; i < 6; ++i)
        if ((word(DMEM) - 2)[i] != p->saved_dmem[i])
            p->flags |= BAD_RESTORE;
    for (unsigned i = 0; i < 14; ++i)
        if (i != 4 && vi[i] != p->saved_vi[i])
            p->flags |= BAD_RESTORE;
    if (p->read_address == IMEM)
        for (unsigned i = 0; i < 4; ++i)
            if ((word(IMEM) - 1)[i] != p->saved_imem[i])
                p->flags |= BAD_RESTORE;
    if (result->kind != ACCU_FAULT) {
        accu_exact(result, p->flags, 0);
        if (!p->flags)
            srd_score(result, p);
    }
    accu_probe_capture(SRD_ID, p, offsetof(struct srd_packet, rows) + p->count * sizeof p->rows[0]);
}

static void srd_sweep(struct srd_packet *p, unsigned bytes)
{
    const bool compact = !p->parameter;
    const bool reverse = p->parameter == SRD_REVERSE || p->parameter == SRD_IMEM_REVERSE;
    const bool imem = p->read_address == IMEM;
    const unsigned last = SRD_GAPS - 1;
    const unsigned gaps = compact ? 3 : imem ? 4 : SRD_GAPS;
    p->expected = PHASES * SINKS * 2 *
                  (gaps * (imem ? 2 : SRD_OPS) + (imem ? 0 : 3 * (compact ? 2 : 3)));
    for (unsigned s = 0; s < SINKS; ++s)
        for (unsigned g = 0; g < SRD_GAPS; ++g) {
            const unsigned sink = ordered(s, SINKS, reverse);
            const unsigned index = ordered(g, SRD_GAPS, reverse);
            if ((compact || imem) && index != 0 && index != 3 && index != last && !(imem && index == 4))
                continue;
            const unsigned gap = srd_gaps[sink][index];
            const bool follow = !imem && (index == 0 || index == last || (!compact && index == 3));
            for (unsigned w = 0; w < 2; ++w)
                for (unsigned t = 0; t < SRD_OPS; ++t)
                    for (unsigned f = 0; f < 2; ++f) {
                        const unsigned post = ordered(w, 2, reverse);
                        const unsigned op = ordered(t, SRD_OPS, reverse);
                        const unsigned later = ordered(f, 2, reverse);
                        const bool endpoint = op == SRD_ALU || op == SRD_LW || op == SRD_LD;
                        /* A canonical uncached IMEM LD can hold the CPU
                           indefinitely (canonical #1298 qualification). Use only LW
                           for this local-port timing control. */
                        if ((imem && op != SRD_ALU && op != SRD_LW) || (later && !(follow && endpoint)))
                            continue;
                        srd_install(bytes, gap, post, op, later);
                        for (unsigned k = 0; k < PHASES; ++k)
                            srd_visit(p, sink, gap, post, op, later, ordered(k, PHASES, reverse));
                    }
        }
}

static void sysad_successor_width(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    struct srd_packet *const p = &SRD_PACKET;
    const unsigned arg = accu_test_argument();
    const unsigned bytes = 4 * (accu_srd_width_end - accu_srd_width_image);
    *p = (struct srd_packet){
        .magic = SRD_MAGIC, .version = 1, .parameter = arg, .elapsed = TICKS_READ(),
        .store = SWR_CODE + 4 * (accu_srd_width_store - accu_srd_width_image),
        .slots = SWR_CODE + 4 * (accu_srd_width_slots - accu_srd_width_image),
        .read_address = arg >= SRD_IMEM_FORWARD ? IMEM : PEER,
    };
    if (arg > SRD_IMEM_REVERSE || bytes > ACCU_cop1_zero_code_BYTES || !accu_guard_rcp_origin(&p->origin) ||
        !(*ri & RI_ENABLE) || accu_refresh_devices_busy()) {
        p->flags = BAD_SETUP;
        accu_exact(result, p->flags, 0);
        accu_probe_capture(SRD_ID, p, offsetof(struct srd_packet, rows));
        return;
    }
    C0_WRITE_STATUS(C0_STATUS() & ~0xff01u);
    p->sp_before = *word(STATUS_ADDR);
    for (unsigned i = 0; i < 14; ++i)
        p->saved_vi[i] = vi[i];
    for (unsigned i = 0; i < 6; ++i)
        p->saved_dmem[i] = (word(DMEM) - 2)[i];
    if (p->read_address == IMEM)
        for (unsigned i = 0; i < 4; ++i)
            p->saved_imem[i] = (word(IMEM) - 1)[i];
    accu_on_cleanup(srd_restore);
    accu_after_cleanup(srd_finish);
    if (!accu_probe_quiet_ntsc_video()) {
        p->flags = BAD_SETUP;
        return;
    }
    p->mi_before = *mi_pending;
    data_cache_hit_writeback_invalidate((void *)((RAM & 0x9fffffffu) - 16), 64);
    data_cache_hit_writeback_invalidate((void *)((PEER & 0x9fffffffu) - 16), 64);
    *word(RAM + 16) = RAM_SEED;
    for (unsigned i = 0; i < sizeof srd_source / sizeof srd_source[0]; ++i) {
        (word(PEER) - 1)[i] = srd_source[i];
        if (p->read_address == IMEM)
            (word(IMEM) - 1)[i] = srd_source[i];
    }
    srd_sweep(p, bytes);
    p->sp_after = *word(STATUS_ADDR);
    p->mi_after = *mi_pending;
    if (accu_refresh_devices_busy() || p->mi_after != p->mi_before || p->sp_after != p->sp_before || vi[0])
        p->flags |= BAD_SETUP;
}

static const struct accu_parameter_range srd_ranges[] = {
    {0, 0, 1, "SRD1 compact open-RAM widths"},
    {SRD_FORWARD, SRD_REVERSE, 1, "SRD1 open-RAM widths, reciprocal orders"},
    {SRD_IMEM_FORWARD, SRD_IMEM_REVERSE, 1, "SRD1 halted IMEM endpoints, reciprocal orders"},
};
static const struct accu_parameters srd_parameters = {
    .ranges = srd_ranges, .range_count = sizeof srd_ranges / sizeof srd_ranges[0],
};
const struct accu_test_meta accu_meta_4067 = {.parameters = &srd_parameters};
