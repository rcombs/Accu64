/* Independently timed publication while the first JRA5 END stays held. */
enum {
    JOINT_AGE_MAGIC = 0x4a524136, /* JRA6 */
    JOINT_ROW_MAGIC = 0x4a524137, /* JRA7 */
    JOINT_LATE_AGE_MAGIC = 0x4a524138, /* JRA8 */
    JOINT_BAD_FRONTIER = 1u << 16, AGE_HELD_CURSOR = 440,
};
enum {
    AGE_ROW12_COLOR, AGE_ROW12_DEPTH, AGE_ROW16_COLOR, AGE_ROW16_DEPTH,
    AGE_ROW20_COLOR, AGE_ROW20_DEPTH, AGE_DEPTH_GUARD, AGE_CURRENT, AGE_SP_STATUS, AGE_TAPS,
};
#define AGE_CONST __attribute__((section(".rodata.accu64.after_scopes.final.3.rdp_cpu_sp")))
static const struct joint_site age_sites[AGE_DEPTH_GUARD + 1] AGE_CONST = {
    {20, 12, false}, {20, 12, true}, {20, 16, false}, {20, 16, true},
    {20, 20, false}, {20, 20, true}, {0, 16, true},
};
static const uint16_t joint_ages[] AGE_CONST = {
    96, 192, 320, 480, 720, 960, 1200, 1440, 1632, 1920, 2016,
    2112, 2208, 2496, 2960, 3040, 3200, 3424, 3600, 3808, 4096, 4608,
};
enum { ROW_LEFT, ROW_RIGHT, ROW_GUARD, ROW_CURRENT, ROW_TAPS, ROW_WIDTHS = 2, ROW_NARROW_WIDTH = 76 };
static const struct joint_site row_sites[ROW_GUARD + 1] AGE_CONST = {
    {20, 16, false}, {72, 16, false}, {0, 16, false},
};
static const uint16_t row_ages[] AGE_CONST = {
    1536, 1664, 1792, 1808, 1824, 1840, 1856, 1872, 1888, 1952, 1984, 2016,
    2024, 2032, 2040, 2048, 2064, 2072, 2080, 2088, 2096, 2104, 2112, 2120, 2128, 2136,
    2140, 2144, 2152, 2160, 2168, 2176, 2184, 2192, 2200, 2208, 2216, 2224, 2232, 2236,
    2240, 2248, 2256, 2264, 2272, 2280, 2288, 2296, 2368, 2496,
};
static const uint16_t late_ages[] AGE_CONST = {
    3424, 3528, 3600, 3624, 3648, 3672, 3696, 3720, 3744, 3768, 3792, 3808,
};
static const uint8_t late_leads[] AGE_CONST = {JOINT_AGE_SP_LEAD, 80};
enum { AGE_COUNT = sizeof joint_ages / sizeof joint_ages[0], AGE_ARMS = AGE_COUNT * AGE_TAPS * 2,
       AGE_TRIALS = 2 * AGE_ARMS,
       ROW_AGES = sizeof row_ages / sizeof row_ages[0], ROW_ARMS = ROW_AGES * ROW_TAPS * ROW_WIDTHS,
       ROW_TRIALS = 2 * ROW_ARMS,
       LATE_AGES = sizeof late_ages / sizeof late_ages[0],
       LATE_LEADS = sizeof late_leads / sizeof late_leads[0],
       LATE_TAPS = AGE_TAPS - AGE_ROW20_COLOR,
       LATE_TRIALS = 2 * LATE_AGES * LATE_LEADS * LATE_TAPS * 2 };

struct joint_age_row {
    uint32_t visit, age, observer, active, flags, epoch, edge_lo, beam, address;
    struct joint_offer offers[JOINT_OFFERS];
    struct bracket sp_offer;
    struct joint_read tap, held_end, settled;
    uint32_t mi_held, tap_beam, current, status, raw_mi, sp_ack, dp_ack;
    uint32_t sp_dram, sp_rdlen, sp_status, color_hash, depth_hash, guards, payload_errors, source_errors;
    struct bracket fetched, irq, sp_irq;
};
struct joint_within_row {
    struct joint_age_row timing;
    uint32_t width, commands;
};
struct joint_late_row {
    struct joint_age_row timing;
    uint32_t lead;
};
_Static_assert(sizeof(struct joint_late_row) == 280 &&
               JOINT_PACKET_OFFSET + sizeof(struct joint_header) + LATE_TRIALS * sizeof(struct joint_late_row) <=
                   ACCU_probe_packet_BYTES, "Late publication packet fits shared RAW slot");
_Static_assert(sizeof(struct joint_age_row) == 276 &&
               JOINT_PACKET_OFFSET + sizeof(struct joint_header) + AGE_TRIALS * sizeof(struct joint_age_row) <=
                   ACCU_probe_packet_BYTES, "Publication age packet fits shared RAW slot");
_Static_assert(sizeof(struct joint_within_row) == 284 &&
               JOINT_PACKET_OFFSET + sizeof(struct joint_header) + ROW_TRIALS * sizeof(struct joint_within_row) <=
                   ACCU_probe_packet_BYTES, "Within-row publication packet fits shared RAW slot");

extern const uint32_t accu_rdp_joint_after_accept[], accu_rdp_joint_age[];
extern const uint32_t accu_rdp_joint_age_end[], accu_rdp_joint_age_load[], accu_rdp_joint_age_rdlen[];

extern const uint32_t accu_rdp_joint_age_offer_lead[];

JOINT_CODE_ATTR static uint32_t joint_age_install(uint32_t *sp_pc, unsigned lead)
{
    uint32_t image[JOINT_CODE_BYTES / sizeof(uint32_t)] = {0};
    const size_t prefix = accu_rdp_joint_after_accept - accu_rdp_joint;
    const size_t extension = accu_rdp_joint_age_end - accu_rdp_joint_age;
    const size_t bytes = ((prefix + extension) * sizeof *image + 31) & ~(size_t)31;
    if (bytes > sizeof image)
        return 0;
    memcpy(image, accu_rdp_joint, prefix * sizeof *image);
    memcpy(image + prefix, accu_rdp_joint_age, extension * sizeof *image);
    const size_t warm = accu_rdp_joint_warm_end - accu_rdp_joint;
    image[warm] = (image[warm] & 0xffff0000) | bytes;
    /* Both leads use the same warmed code addresses and instruction slots. */
    const size_t offer = prefix + (accu_rdp_joint_age_offer_lead - accu_rdp_joint_age);
    image[offer] = (image[offer] & 0xffff0000) | (uint16_t)-(int)lead;
    accu_install_code(JOINT_CODE, image, bytes);
    *sp_pc = (uintptr_t)JOINT_CODE + (prefix + (accu_rdp_joint_age_rdlen - accu_rdp_joint_age)) * sizeof *image;
    return (uintptr_t)JOINT_CODE + (prefix + (accu_rdp_joint_age_load - accu_rdp_joint_age)) * sizeof *image;
}

JOINT_CODE_ATTR static bool joint_age_run(struct joint_age_row *r, struct trial *scratch,
                                          const struct joint_site *site, bool guard, unsigned lead)
{
    const uint32_t first_end = ends[BURST_GROUPS];
    const uint32_t source = JOINT_SOURCE_REMOTE;
    struct joint_trial terminal = {.factors = r->active ? JOINT_ACTIVE_SP : 0};
    device_state(scratch->before);
    if (!quiet(scratch->before) || !prime(CLEAR_DEPTH) || !joint_stage(&terminal, source, first_end)) {
        r->flags |= BAD_PRIME | BAD_DEVICE;
        return false;
    }
    memset(&joint_live, 0, sizeof joint_live);
    joint_live.sample = (struct joint_sample){
        .demand = (uintptr_t)joint_demand,
        .sp_reg = (uintptr_t)(joint_sp + JOINT_SP_RD),
        .sp_data = r->active ? JOINT_DONOR_BYTES - 1 : 0,
        /* The fixed first-offer prefix passes the requested age through s4. */
        .order = r->age,
        .tap = r->address,
    };
    if (!align_launch(scratch, JOINT_LINE)) {
        r->flags |= BAD_PRIME | BAD_DEVICE;
        return false;
    }
    r->epoch = scratch->epoch;
    r->edge_lo = scratch->edge_lo;
    r->beam = scratch->launch_line;
    dp[START] = report.base;
    sync_bus();
    if (!joint_offer(r->epoch, 0, FIRST, dp + END, ends[0], ends[0])) {
        r->flags |= BAD_RANGE;
        return false;
    }

    joint_live.sample.gate = r->epoch + JOINT_GATE_AGE;
    ((void (*)(struct joint_sample *, unsigned, uint32_t, struct joint_offer *))JOINT_CODE)(
        &joint_live.sample, 0, first_end, &joint_live.offers[1]);

    r->held_end.lo = TICKS_READ();
    r->held_end.value = dp[END];
    r->held_end.hi = TICKS_READ();
    r->mi_held = *mi;
    r->tap_beam = vi[4];
    r->tap = joint_live.tail;
    r->sp_offer = joint_live.sample.sp_offer;
    const uint32_t accepted = joint_live.offers[1].accept.hi;
    if (!accepted || joint_live.offers[1].end != first_end || r->held_end.value != first_end || (r->mi_held & MI_DP))
        r->flags |= JOINT_BAD_DEFERRED;
    if (!r->tap.hi || r->tap.lo - accepted < r->age || r->tap.lo - accepted > r->age + 16 ||
        r->tap.hi - r->tap.lo > 512 || r->sp_offer.lo - accepted < r->age - lead ||
        r->sp_offer.lo - accepted > r->age - lead + 16 ||
        r->sp_offer.hi - r->sp_offer.lo > 128 || (int32_t)(r->tap.lo - r->sp_offer.hi) < 0)
        r->flags |= JOINT_BAD_WINDOW;
    if (r->address == 0xa4100008u && (r->tap.value < report.base || r->tap.value > first_end || (r->tap.value & 7)))
        r->flags |= JOINT_BAD_TAP;
    if (r->address == 0xa4040010u && ((r->tap.value & (SP_STATUS_HALTED | SP_STATUS_BROKE | SP_STATUS_DMA_FULL)) ||
        (!r->active && (r->tap.value & SP_STATUS_DMA_BUSY))))
        r->flags |= JOINT_BAD_TAP;

    const bool complete = joint_offer(r->epoch, 2, SECOND_BURST + JOINT_END_DELAY,
                                     sp_status_write, SP_WSTATUS_SET_SIG3, ends[2 * BURST_GROUPS]) &&
                          joint_offer(r->epoch, 3, YIELD_RESUME + JOINT_END_DELAY,
                                     sp_status_write, SP_WSTATUS_SET_SIG0, report.end) &&
                          joint_finish(&terminal);
    memcpy(r->offers, joint_live.offers, sizeof r->offers);
    if (!complete) {
        r->flags |= BAD_DP;
        return false;
    }
    if ((int32_t)(r->offers[2].write.lo - r->held_end.hi) < 0 ||
        r->offers[2].write.lo - r->epoch - SECOND_BURST - JOINT_END_DELAY > 128 ||
        r->offers[3].write.lo - r->epoch - YIELD_RESUME - JOINT_END_DELAY > 128)
        r->flags |= JOINT_BAD_DEFERRED;
    device_state(scratch->after);
    if (!quiet(scratch->after))
        r->flags |= BAD_DEVICE;
    joint_witnesses(&terminal, scratch, source, 0);
    r->flags |= terminal.errors;
    r->current = terminal.current;
    r->status = terminal.status;
    r->raw_mi = terminal.raw_mi;
    r->sp_ack = terminal.sp_ack;
    r->dp_ack = terminal.dp_ack;
    r->sp_dram = terminal.sp_post[JOINT_SP_DRAM];
    r->sp_rdlen = terminal.sp_post[JOINT_SP_RD];
    r->sp_status = terminal.sp_post[JOINT_SP_STATE];
    r->color_hash = terminal.color_hash;
    r->depth_hash = terminal.depth_hash;
    r->guards = terminal.guards;
    r->payload_errors = terminal.payload_errors;
    r->source_errors = terminal.source_errors;
    r->fetched = terminal.fetched;
    r->irq = terminal.irq;
    r->sp_irq = terminal.sp_irq;

    if (site) {
        const bool depth = site->depth;
        const uint32_t clear = depth ? CLEAR_DEPTH : CLEAR_COLOR;
        const uint32_t expected = guard ? clear : depth ? terminal.depths[0] : colors[0];
        r->settled.lo = TICKS_READ();
        r->settled.value = *(volatile const uint32_t *)(uintptr_t)r->address;
        r->settled.hi = TICKS_READ();
        if (r->settled.value != expected || r->settled.hi - r->settled.lo > 512 ||
            (guard && r->tap.value != clear))
            r->flags |= JOINT_BAD_PUBLICATION;
    }
    return true;
}

JOINT_CODE_ATTR static bool joint_age_matches(const struct joint_age_row *a, const struct joint_age_row *b,
                                                 const struct joint_age_row *cursor, const struct joint_age_row *guard)
{
    const struct joint_age_row *const rows[] = {a, b, cursor, guard};
    uint32_t issue_lo = 0, issue_hi = UINT32_MAX, accept_lo = 0, accept_hi = UINT32_MAX;
    for (unsigned i = 0; i < (guard ? 4 : 3); ++i) {
        const struct joint_age_row *const r = rows[i];
        const struct joint_offer *const offer = &r->offers[1];
        const uint32_t open = r->tap.lo - offer->accept.hi;
        const uint32_t close = r->tap.lo - offer->accept.lo;
        const uint32_t low = offer->accept.lo - r->epoch;
        const uint32_t high = offer->accept.hi - r->edge_lo;
        if ((r->tap_beam & 0x3fe) != (cursor->tap_beam & 0x3fe) ||
            (offer->accepted_beam & 0x3fe) != (cursor->offers[1].accepted_beam & 0x3fe))
            return false;
        if (open > issue_lo)
            issue_lo = open;
        if (close < issue_hi)
            issue_hi = close;
        if (low > accept_lo)
            accept_lo = low;
        if (high < accept_hi)
            accept_hi = high;
    }
    return issue_lo <= issue_hi && accept_lo <= accept_hi;
}

/* Check independent quiet reads at the same opening while the cursor is
   held. Each pair needs a touched word and the following row still clear. */
JOINT_CODE_ATTR static bool joint_age_frontier(const struct joint_header *h, const struct joint_age_row *rows)
{
    for (unsigned visit = 0; visit < 2; ++visit) {
        unsigned seen = 0;
        for (unsigned age = 0; age < AGE_COUNT; ++age) {
            const unsigned key = age * 2 * AGE_TAPS;
            const struct joint_age_row *const cursor = &rows[visit ? AGE_TRIALS - 1 - key - 2 * AGE_CURRENT
                                                                   : key + 2 * AGE_CURRENT];
            if (cursor->tap.value != h->base + AGE_HELD_CURSOR)
                continue;
            for (unsigned tap = AGE_ROW12_COLOR; tap <= AGE_ROW16_DEPTH; ++tap) {
                const unsigned early_key = key + tap * 2, late_key = early_key + 4;
                const struct joint_age_row *const a = &rows[visit ? AGE_TRIALS - 1 - early_key : early_key];
                const struct joint_age_row *const b = &rows[visit ? AGE_TRIALS - 1 - late_key : late_key];
                const uint32_t clear = age_sites[tap].depth ? CLEAR_DEPTH : CLEAR_COLOR;
                if (a->tap.value != clear && b->tap.value == clear && joint_age_matches(a, b, cursor, NULL))
                    seen |= 1u << tap;
            }
        }
        if (seen != (1u << (AGE_ROW16_DEPTH + 1)) - 1)
            return false;
    }
    return true;
}

JOINT_CODE_ATTR static void joint_row_width(unsigned width)
{
    struct footprint shape = footprints[0];
    shape.width = width;
    /* The priming range is followed by the five texture command qwords. */
    uint32_t *const first = arena.list + (ends[0] - report.base) / 4 + 10;
    uint32_t *out = first;
    triangle(&out, &shape, 0);
    data_cache_hit_writeback(first, TRI_WORDS * sizeof *first);
    sync_bus();
}

JOINT_CODE_ATTR static bool joint_within_row_frontier(const struct joint_header *h, const struct joint_within_row *rows)
{
    for (unsigned visit = 0; visit < 2; ++visit) {
        for (unsigned width = 0; width < ROW_WIDTHS; ++width) {
            bool clear = false, changed = false;
            uint32_t first_left = UINT32_MAX, last_clear_right = 0;
            for (unsigned age = 0; age < ROW_AGES; ++age) {
                const unsigned key = (age * ROW_WIDTHS + width) * ROW_TAPS;
                const struct joint_age_row *taps[ROW_TAPS];
                for (unsigned t = 0; t < ROW_TAPS; ++t)
                    taps[t] = &rows[visit ? ROW_TRIALS - 1 - key - t : key + t].timing;
                const struct joint_age_row *const left = taps[ROW_LEFT], *const right = taps[ROW_RIGHT];
                if (taps[ROW_CURRENT]->tap.value != h->base + AGE_HELD_CURSOR ||
                    !joint_age_matches(left, right, taps[ROW_CURRENT], taps[ROW_GUARD]))
                    continue;
                clear |= left->tap.value == CLEAR_COLOR && right->tap.value == CLEAR_COLOR;
                changed |= left->tap.value == left->settled.value && right->tap.value == right->settled.value;
                const uint32_t left_close = left->tap.hi - left->offers[1].accept.lo;
                const uint32_t right_open = right->tap.lo - right->offers[1].accept.hi;
                if (left->tap.value != CLEAR_COLOR && left_close < first_left)
                    first_left = left_close;
                if (right->tap.value == CLEAR_COLOR && right_open > last_clear_right)
                    last_clear_right = right_open;
            }
            /* A completed left read must precede a separate clear right
               read even after accounting for both acceptance brackets. */
            if (!clear || !changed || first_left >= last_clear_right)
                return false;
        }
    }
    return true;
}

JOINT_CODE_ATTR static void joint_age_profile(struct accu_result *result, unsigned profile)
{
    const bool within = profile == ACCU_RDP_JOINT_WITHIN_ROW;
    const bool late = profile == ACCU_RDP_JOINT_LATE_AGE;
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_expansion_workspace(JOINT_SOURCE_REMOTE - 4, 0x20c)) {
        accu_skip(result, ACCU_SKIP_EXPANSION);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    struct joint_header *const h = (void *)joint_packet;
    uint8_t *const rows = joint_packet + sizeof *h;
    const unsigned total = late ? LATE_TRIALS : within ? ROW_TRIALS : AGE_TRIALS;
    const unsigned stride = late ? sizeof(struct joint_late_row) :
                            within ? sizeof(struct joint_within_row) : sizeof(struct joint_age_row);
    const size_t report_bytes = sizeof *h + total * stride;
    memset(joint_packet, 0, report_bytes);
    *h = (struct joint_header){
        .magic = late ? JOINT_LATE_AGE_MAGIC : within ? JOINT_ROW_MAGIC : JOINT_AGE_MAGIC,
        .stride = stride, .trials = total,
        .base = bus(arena.list), .color = bus(arena.color + GUARD_COUNT),
        .depth = bus(arena.depth + GUARD_COUNT), .scan = bus(arena.scan),
        .code = (uintptr_t)JOINT_CODE,
        .cpu_data = bus(joint_demand), .source = {JOINT_SOURCE_NEAR, JOINT_SOURCE_REMOTE},
        .window = JOINT_AGE_SP_LEAD,
    };
    unsigned installed_lead = JOINT_AGE_SP_LEAD;
    h->cpu_pc = joint_age_install(&h->sp_pc, installed_lead);
    const size_t terminal_bytes = (accu_rdp_joint_terminal_end - accu_rdp_joint_terminal) * sizeof(uint32_t);
    if (!h->cpu_pc || terminal_bytes > JOINT_TERMINAL_BYTES) {
        h->errors = BAD_REGION;
        goto done;
    }
    accu_install_code(JOINT_TERMINAL_CODE, accu_rdp_joint_terminal, terminal_bytes);
    report.base = h->base;
    report.color = h->color;
    report.depth = h->depth;
    prepare();
    h->end = report.end;
    h->commands = report.checksum;
    uint32_t narrow_commands = 0;
    if (within) {
        joint_row_width(ROW_NARROW_WIDTH);
        narrow_commands = stream_hash(UncachedAddr(arena.list), (h->end - h->base) / 4);
    }
    for (unsigned i = 0; i < JOINT_LINES; ++i)
        for (unsigned j = 0; j < 4; ++j)
            joint_demand[4 * i + j] = joint_cpu_word(i);
    data_cache_hit_writeback(joint_demand, JOINT_LINES * 16);
    volatile uint32_t *const source = joint_source(JOINT_SOURCE_REMOTE);
    source[-1] = GUARD;
    source[JOINT_DONOR_BYTES / 4] = GUARD;
    source[0x200 / 4] = source[0x204 / 4] = 0;
    for (unsigned i = 0; i < JOINT_DONOR_BYTES / 4; ++i)
        source[i] = joint_sp_word(i);
    sync_bus();

    struct trial scratch = {0};
    disable_interrupts();
    if (!drain_empty_ai() || !configure_video() || !settle_video(&scratch, true)) {
        h->errors = BAD_BEAM | BAD_DEVICE;
    } else {
        h->h_start = vi[9];
        h->v_start = vi[10];
        h->vi_control = vi[0];
        for (unsigned i = 0; i < total; ++i) {
            struct joint_age_row *const r = (void *)(rows + i * stride);
            const struct joint_age_row *const first = (const void *)rows;
            r->visit = i / (total / 2);
            const unsigned key = r->visit ? total - i - 1 : i;
            const struct joint_site *site = NULL;
            bool guard;
            if (within) {
                struct joint_within_row *const row = (void *)r;
                const bool narrow = key / ROW_TAPS % ROW_WIDTHS;
                row->width = narrow ? ROW_NARROW_WIDTH : footprints[0].width;
                row->commands = narrow ? narrow_commands : h->commands;
                joint_row_width(row->width);
                r->observer = key % ROW_TAPS;
                r->age = row_ages[key / (ROW_WIDTHS * ROW_TAPS)];
                guard = r->observer == ROW_GUARD;
                if (r->observer <= ROW_GUARD)
                    site = &row_sites[r->observer];
            } else {
                r->active = key & 1;
                if (late) {
                    struct joint_late_row *const row = (void *)r;
                    const unsigned age_key = key / (2 * LATE_TAPS);
                    row->lead = late_leads[age_key / LATE_AGES];
                    r->observer = AGE_ROW20_COLOR + key / 2 % LATE_TAPS;
                    r->age = late_ages[age_key % LATE_AGES];
                    if (row->lead != installed_lead) {
                        uint32_t sp_pc;
                        installed_lead = row->lead;
                        if (joint_age_install(&sp_pc, installed_lead) != h->cpu_pc || sp_pc != h->sp_pc) {
                            h->errors |= BAD_REGION;
                            break;
                        }
                    }
                } else {
                    r->observer = key / 2 % AGE_TAPS;
                    r->age = joint_ages[key / (2 * AGE_TAPS)];
                }
                guard = r->observer == AGE_DEPTH_GUARD;
                if (r->observer <= AGE_DEPTH_GUARD)
                    site = &age_sites[r->observer];
            }
            if (site) {
                r->address = 0xa0000000u | ((site->depth ? report.depth : report.color) +
                                          (site->y * WIDTH + site->x) * sizeof(uint16_t));
            } else {
                r->address = within || r->observer == AGE_CURRENT ? 0xa4100008u : 0xa4040010u;
            }
            const bool complete = joint_age_run(r, &scratch, site, guard, installed_lead);
            if (complete && i && (r->color_hash != first->color_hash || r->depth_hash != first->depth_hash))
                r->flags |= BAD_SURFACE;
            h->errors |= r->flags;
            ++h->complete;
            if (!complete)
                break;
        }
    }
    if (!h->errors && !late && !(within ? joint_within_row_frontier(h, (const void *)rows) :
                       joint_age_frontier(h, (const void *)rows)))
        h->errors = JOINT_BAD_FRONTIER;
    enable_interrupts();
done:
    data_cache_hit_writeback(joint_packet, report_bytes);
    accu_probe_capture(ACCU_RDP_VI_PRE_YIELD, joint_packet, report_bytes);
    accu_exact(result, h->errors, 0);
}
