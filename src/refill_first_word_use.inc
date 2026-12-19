enum {
    RFW_ID = 2440, RFW_MAGIC = 0x52465731, /* RFW1 */
    RFW_WORDS = 2, RFW_GAPS = 3, RFW_STATES = DHR_STATES,
};
enum { RFW_ALU, RFW_USE, RFW_HIT, RFW_BASE, RFW_SAME4, RFW_SAME8, RFW_FIRST };
enum {
    RFW_FORMS = RFW_FIRST * RFW_GAPS + 1,
    RFW_CELLS = RFW_FORMS * RFW_WORDS * RFW_STATES,
    RFW_VISITS = RFW_CELLS * RHT_PHASES * RHT_REPEATS,
};

struct rfw_row {
    uint32_t visit, cell, word, state, op, gap, phase, line;
    uint32_t flags, clocks, first_clocks, ri[2], victim_backing;
    struct rht_sample s;
};

struct rfw_packet {
    uint32_t magic, version, stride, count, done, flags, elapsed;
    uint32_t code, body, close, demand, victim, hit, primer, scan, origin;
    uint32_t video[14];
    struct rfw_row rows[RFW_VISITS];
};

#define RFW_REPORT (*(struct rfw_packet *)ACCU_SCRATCH(probe_packet))
extern const uint32_t rfw_image[], rfw_end[];
_Static_assert(sizeof(struct rfw_row) == 200 && offsetof(struct rfw_packet, rows) == 120 &&
               sizeof RFW_REPORT <= ACCU_probe_packet_BYTES, "RFW1 raw packet");

static uint32_t rfw_seed(unsigned address, unsigned word)
{
    if (address == LRS_DEMAND && word < RFW_WORDS)
        return RHT_HIT + 4 * word;
    return rht_seed(address, word);
}

static void rfw_select(struct rfw_row *r, unsigned visit, unsigned i)
{
    static const unsigned gaps[] = {0, 1, 3};
    const unsigned slot = visit ? RFW_CELLS * RHT_PHASES - 1 - i : i;
    const unsigned cell = slot / RHT_PHASES;
    const unsigned form = cell / (RFW_STATES * RFW_WORDS);
    const unsigned op = form / RFW_GAPS;
    *r = (struct rfw_row){.visit = visit, .cell = cell, .word = cell / RFW_STATES % RFW_WORDS,
        .state = cell % RFW_STATES, .op = op, .gap = op == RFW_FIRST ? 0 : gaps[form % RFW_GAPS],
        .phase = slot % RHT_PHASES, .line = RHT_LINE_BASE + 4 * (i % RHT_LINES_PER_FIELD)};
}

static void rfw_install(const struct rfw_row *r)
{
    /* VR4300 §§4.6.5–4.6.7 and §4.9. The lead starts a refill and the
       next instruction can be limited by its input or by cache service.
       Keep the lead, runway length and final Count PC fixed. */
    static const uint32_t successor[] = {
        0x00c04821, /* addu t1,a2,zero */
        0x01004821, /* addu t1,t0,zero */
        0x8cc90000, /* lw t1,0(a2) */
        0x8d090000, /* lw t1,0(t0), at the same effective address */
        0x8c890004, /* lw t1,4(a0) */
        0x8c890008, /* lw t1,8(a0) */
    };
    uint32_t body[LRS_BODY_CLOCKS] = {0x8c880000 | (4 * r->word)};
    if (r->op == RFW_FIRST) {
        body[1] = 0x40104800; /* First independent MFC0 in slot one. */
        body[4] = 0x40114800;
        body[7] = 0x40124800;
    } else {
        body[1 + r->gap] = successor[r->op];
    }
    accu_install_code((void *)(LRS_CODE + LRS_BODY_OFF), body, sizeof body);
}

static unsigned rfw_prime(const struct rfw_row *r)
{
    volatile uint32_t *const demand = (void *)LRS_DEMAND;
    volatile uint32_t *const victim = (void *)DHR_VICTIM;
    const uint32_t demand_seed = demand[r->word], victim_seed = victim[0];
    RHT_WORK.seed = r->state == DHR_HIT ? LRS_DEMAND : DHR_VICTIM;
    RHT_WORK.s.first[0] = r->state == DHR_DIRTY ? LRS_STORE_WORD : 0;
    return demand_seed == rfw_seed(LRS_DEMAND, r->word) &&
           victim_seed == rfw_seed(DHR_VICTIM, 0) ? 0 : BAD_DATA;
}

static unsigned rfw_guards(struct rfw_row *r)
{
    const unsigned addresses[] = {LRS_DEMAND, DHR_VICTIM, RHT_HIT};
    unsigned flags = 0;
    for (unsigned i = 0; i < sizeof addresses / sizeof *addresses; ++i) {
        const unsigned address = addresses[i];
        volatile uint32_t *const ram = UncachedAddr((void *)address);
        for (unsigned word = 0; word < 4; ++word) {
            const bool evicted = address == DHR_VICTIM && !word && r->state == DHR_DIRTY;
            const uint32_t value = ram[word];
            if (evicted) {
                r->victim_backing = value;
                ram[word] = rfw_seed(address, word);
            } else if (address == DHR_VICTIM && !word) {
                r->victim_backing = value;
            }
            if (value != (evicted ? LRS_STORE_WORD : rfw_seed(address, word)))
                flags |= BAD_DATA;
        }
    }
    return flags;
}

static unsigned rfw_inspect(struct rfw_row *r)
{
    const struct rht_sample *const s = &r->s;
    const unsigned pretag = r->state == DHR_HIT ? LRS_DEMAND : DHR_VICTIM;
    unsigned flags = 0;
    if (!tag_is(s->d_pre[0], pretag, 0xc0) || !tag_is(s->d_post[0], LRS_DEMAND, 0xc0) ||
        !tag_is(s->d_pre[1], RHT_HIT, 0xc0) || !tag_is(s->d_post[1], RHT_HIT, 0xc0))
        flags |= BAD_TAG;
    for (unsigned i = 0; i < LRS_I_LINES; ++i) {
        const uintptr_t pc = LRS_CODE + LRS_FIRST_I_LINE + 32 * i;
        if (!tag_is(s->i_pre[i], pc, 0x80) || !tag_is(s->i_post[i], pc, 0x80))
            flags |= BAD_TAG;
    }
    uint32_t successor = RHT_SENTINEL;
    if (r->op <= RFW_USE)
        successor = RHT_HIT + 4 * r->word;
    else if (r->op <= RFW_BASE)
        successor = rfw_seed(RHT_HIT, r->word);
    else if (r->op < RFW_FIRST)
        successor = rfw_seed(LRS_DEMAND, r->op - RFW_SAME4 + 1);
    if (s->values[0] != rfw_seed(LRS_DEMAND, r->word) || s->values[1] != successor ||
        s->values[2] != RHT_SENTINEL || s->values[3] != RHT_SENTINEL ||
        s->prime[2] != LRS_PRIME_WORD)
        flags |= BAD_DATA;
    const uint32_t half = s->stamp[1] - s->stamp[0] - 1;
    if (!accu_count_phase_cycles(s->stamp, &r->clocks) ||
        2 * ((s->stamp[2] - RFW_REPORT.origin) % 3) + half != r->phase ||
        s->ordered - s->stamp[5] > 64)
        flags |= BAD_CLOCK;
    if (r->op == RFW_FIRST) {
        const uint32_t first[] = {s->stamp[0], s->stamp[1], s->stamp[2], s->first[0], s->first[1], s->first[2]};
        if (!accu_count_phase_cycles(first, &r->first_clocks) || r->clocks - r->first_clocks != 13)
            flags |= BAD_CLOCK;
    }
    if ((s->beam[0] & 0x3feu) != r->line - 2 || (s->beam[1] & 0x3feu) != r->line ||
        (s->beam[2] & 0x3feu) != r->line || s->edge[1] - s->edge[0] > 150 ||
        s->prime[0] - (s->edge[1] + RHT_EDGE_AGE - RHT_PRIME_LEAD) > 32 ||
        s->stamp[2] - (s->edge[1] + RHT_EDGE_AGE) > 70)
        flags |= BAD_EDGE;
    if (!(r->ri[0] & 0x20000u) || ((r->ri[0] ^ r->ri[1]) & ~0x10000u))
        flags |= BAD_DEVICE;
    return flags | rfw_guards(r);
}

static const struct rfw_row *rfw_row(unsigned cell, unsigned visit, unsigned phase)
{
    const unsigned length = RFW_CELLS * RHT_PHASES;
    const unsigned slot = cell * RHT_PHASES + phase;
    return &RFW_REPORT.rows[visit * length + (visit ? length - 1 - slot : slot)];
}

static bool rfw_opening(const struct rfw_row *r)
{
    /* The prescribed opening follows the 960-Count gate. The scout's
       two deferred openings began at 1,015 Count or later, with the
       ordinary openings bracketed within 993–1,027. Keep the raw late
       visits and require both prescribed Count phases for each grade. */
    return r->s.stamp[2] - r->s.edge[1] <= RHT_EDGE_AGE + 48;
}

static int32_t rfw_span(const struct rfw_row *r)
{
    return r->op == RFW_FIRST ? r->first_clocks : r->clocks;
}

static bool rfw_band(struct accu_result *result, unsigned cell, int peer, struct band limits)
{
    unsigned phases = 0;
    for (unsigned visit = 0; visit < RHT_REPEATS; ++visit)
        for (unsigned phase = 0; phase < RHT_PHASES; ++phase) {
            const struct rfw_row *const r = rfw_row(cell, visit, phase);
            if (!rfw_opening(r))
                continue;
            int32_t span = rfw_span(r);
            if (peer >= 0) {
                const struct rfw_row *const s = rfw_row(peer, visit, phase);
                if (!rfw_opening(s) || r->s.stamp[2] - r->s.edge[1] > s->s.stamp[2] - s->s.edge[0] ||
                    s->s.stamp[2] - s->s.edge[1] > r->s.stamp[2] - r->s.edge[0])
                    continue;
                span -= rfw_span(s);
            }
            phases |= 1u << phase;
            accu_timing_check(result, span, limits.min, limits.max);
        }
    return phases == (1u << RHT_PHASES) - 1;
}

static bool rfw_score(struct accu_result *result)
{
    static const int peer_op[] = {[RFW_USE] = RFW_ALU, [RFW_HIT] = RFW_ALU, [RFW_BASE] = RFW_HIT,
                                   [RFW_SAME4] = RFW_HIT, [RFW_SAME8] = RFW_HIT};
    bool matched = true;
    for (unsigned cell = 0; cell < RFW_CELLS; ++cell) {
        const struct rfw_row *const r = rfw_row(cell, 0, 0);
        const bool warm = r->state == DHR_HIT;
        const unsigned form_width = RFW_GAPS * RFW_WORDS * RFW_STATES;
        if (r->op == RFW_FIRST) {
            matched &= rfw_band(result, cell, -1, warm ? (struct band){3, 3} : (struct band){36, 37});
            if (!warm)
                matched &= rfw_band(result, cell, cell - r->state, (struct band){33, 34});
        } else {
            const int32_t interlock = !r->gap && (r->op == RFW_USE || (warm && r->op == RFW_BASE));
            const int32_t recovery = !warm && r->op >= RFW_HIT ? 3 - r->gap : 0;
            const int32_t first = (warm ? 16 : 49) + interlock + recovery;
            matched &= rfw_band(result, cell, -1, (struct band){first, first + !warm});
            if (r->op != RFW_ALU) {
                const unsigned peer = cell - (r->op - peer_op[r->op]) * form_width;
                const int32_t delta = interlock + (r->op == RFW_HIT ? recovery : 0);
                matched &= rfw_band(result, cell, peer, (struct band){delta, delta});
            }
        }
        if (r->word)
            matched &= rfw_band(result, cell, cell - RFW_STATES, (struct band){0, 0});
    }
    return matched;
}

static void rfw_capture(struct accu_result *result)
{
    (void)result;
    RFW_REPORT.elapsed = TICKS_READ() - RFW_REPORT.elapsed;
    accu_probe_capture(RFW_ID, &RFW_REPORT, offsetof(struct rfw_packet, rows) +
                       RFW_REPORT.done * sizeof(struct rfw_row));
}

static void rfw_test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    const uint32_t start = TICKS_READ();
    memset(&RFW_REPORT, 0, offsetof(struct rfw_packet, rows));
    RFW_REPORT.magic = RFW_MAGIC;
    RFW_REPORT.version = 1;
    RFW_REPORT.stride = sizeof(struct rfw_row);
    RFW_REPORT.count = RFW_VISITS;
    RFW_REPORT.elapsed = start;
    RFW_REPORT.code = LRS_CODE;
    RFW_REPORT.body = LRS_CODE + LRS_BODY_OFF;
    RFW_REPORT.close = LRS_CODE + RHT_CLOSE;
    RFW_REPORT.demand = LRS_DEMAND;
    RFW_REPORT.victim = DHR_VICTIM;
    RFW_REPORT.hit = RHT_HIT;
    RFW_REPORT.primer = LRS_DEMAND + LRS_PRIME;
    RFW_REPORT.scan = RHT_FB;
    RFW_REPORT.origin = TICKS_READ();
    C0_WRITE_STATUS((C0_STATUS() | 0x24000000u) & ~1u);
    accu_probe_save_video();
    accu_on_cleanup(accu_probe_restore_video);
    accu_after_cleanup(rfw_capture);
    if (4 * (rfw_end - rfw_image) != LRS_CODE_BYTES || accu_refresh_devices_busy() || !rht_configure(RHT_FB)) {
        RFW_REPORT.flags = BAD_SETUP;
        goto done;
    }
    rht_prepare(RHT_FB);
    volatile uint32_t *const demand = UncachedAddr((void *)LRS_DEMAND);
    for (unsigned word = 0; word < RFW_WORDS; ++word)
        demand[word] = rfw_seed(LRS_DEMAND, word);
    accu_install_code((void *)LRS_CODE, rfw_image, LRS_CODE_BYTES);
    if (!rht_video(RHT_CLOSED, RFW_REPORT.video)) {
        RFW_REPORT.flags = BAD_SETUP;
        goto done;
    }
    for (unsigned visit = 0; visit < RHT_REPEATS; ++visit)
        for (unsigned i = 0; i < RFW_CELLS * RHT_PHASES; ++i) {
            if ((visit || i) && i % RHT_LINES_PER_FIELD == 0 && !rht_wait_line(0)) {
                RFW_REPORT.flags |= BAD_EDGE;
                goto done;
            }
            struct rfw_row *const r = &RFW_REPORT.rows[RFW_REPORT.done++];
            rfw_select(r, visit, i);
            if (i % RHT_PHASES == 0)
                rfw_install(r);
            RHT_WORK.line = r->line;
            RHT_WORK.s.prime[2] = RFW_REPORT.origin;
            r->flags = rfw_prime(r);
            r->ri[0] = *rht_ri;
            const unsigned completed =
                ((unsigned (*)(const void *, struct rht_live *, const void *, unsigned))LRS_CODE)
                ((const void *)LRS_DEMAND, &RHT_WORK, (const void *)(RHT_HIT + 4 * r->word), r->phase);
            r->ri[1] = *rht_ri;
            r->s = RHT_WORK.s;
            r->flags |= completed ? rfw_inspect(r) : BAD_EDGE;
            RFW_REPORT.flags |= r->flags;
            if (!completed)
                goto done;
        }
done:
    if (accu_refresh_devices_busy() || rht_vi[9])
        RFW_REPORT.flags |= BAD_DEVICE;
    accu_exact(result, RFW_REPORT.flags, 0);
    if (!RFW_REPORT.flags) {
        accu_exact(result, RFW_REPORT.done, RFW_VISITS);
        if (RFW_REPORT.done == RFW_VISITS && !rfw_score(result))
            accu_exact(result, BAD_EDGE, 0);
    }
}

#undef RFW_REPORT
