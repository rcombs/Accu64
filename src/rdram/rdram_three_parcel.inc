/* The parcel scope keeps the RTC1 readiness cells and reuses its RSP
   offer and local observer. The CPU stream worker adds a matched read
   slot and an independent first/second END enable. */
enum {
    PARCEL_FORWARD = 4, PARCEL_REVERSE, PARCEL_MAGIC = 0x52545031, /* RTP1 */
    PARCEL_COLORS = 0x1d3800, PARCEL_SETUP = 0x1d3680, PARCEL_BYTES = 128,
    PARCEL_EARLY = OWNER_LIST + OWNER_BYTES, PARCEL_LATE = PARCEL_EARLY + 512,
    PARCEL_ONCE_END = OWNER_LIST + OWNER_BYTES + 1152,
    PARCEL_A = 0xf801f801, PARCEL_B = 0x003f003f, PARCEL_EMPTY_COLOR = 0xbdefbdef,
    PARCEL_CONTROLS = 8, PARCEL_ROWS = 1124, PARCEL_COLOR_CLOSE = 640, PARCEL_LATE_DELAY = 84,
    PARCEL_PRE_CURRENT = 0x128,
};
enum { PARCEL_PARKED, PARCEL_PREFIX, PARCEL_ONCE, PARCEL_TWICE };
enum { PARCEL_DRY, PARCEL_MARK_A, PARCEL_MARK_B, PARCEL_CPU_OWNER, PARCEL_CPU_OTHER };

struct parcel_plan {
    uint32_t initial, first, second, target, age, origin, phase, prime;
};

struct parcel_clock {
    uint32_t open[3];
    struct span initial, release, extension[2], tap, marker;
    uint32_t word, prime, marker_valid;
};

struct parcel_key {
    uint8_t geometry, window, swap, tagged, sp, observer, probe, read;
    uint16_t slots, age;
};

struct parcel_row {
    struct parcel_key key;
    uint32_t flags, boundary, end, source;
    struct span beam, sp_retire, dp_retire;
    struct parcel_clock clock;
    uint32_t ri_before, ri_after, pre_end, pre_status, offer_status, post_status;
    uint32_t value, peer, tap_status, tap_end, sp_cursor, sp_status, dp_cursor, dp_status, pending, ack;
    uint32_t colors[8];
    uint32_t pre_current;
};

struct parcel_packet {
    uint32_t magic, version, profile, count, flags, stride, origin, phase;
    uint32_t line, code, opening, owner_pc, release_pc, first_pc, second_pc, probe_pc;
    uint32_t rsp_offer, rsp_tap, controls, elapsed;
    struct row control[PARCEL_CONTROLS];
    struct parcel_row rows[PARCEL_ROWS];
};

/* Reserve the parent readiness rows during setup and retain a copy
   in the packet. The parent's complete matrix uses the same arena
   only when the parcel scope is inactive. */
enum { PARCEL_OFFSET = (offsetof(struct packet, rows) + PARCEL_CONTROLS * sizeof(struct row) + 31) & ~31u };
#define PARCEL (*(struct parcel_packet *)(ACCU_SCRATCH(probe_packet) + PARCEL_OFFSET))
_Static_assert(sizeof(struct parcel_plan) == 32 && offsetof(struct parcel_plan, prime) == 28 &&
               sizeof(struct parcel_clock) == 72 && offsetof(struct parcel_clock, marker_valid) == 68 &&
               sizeof(struct parcel_key) == 12 && sizeof(struct parcel_row) == 224 &&
               PARCEL_OFFSET + sizeof(struct parcel_packet) <= ACCU_probe_packet_BYTES, "RTC1 parcel packet layout");

extern const uint32_t rtcp_image[], rtcp_end[], rtcp_open[], rtcp_owner[], rtcp_release[];
extern const uint32_t rtcp_first[], rtcp_second[], rtcp_observe[];

static void parcel_marker(unsigned addr, unsigned tag, unsigned y, bool render)
{
    volatile uint32_t *const words = ram(addr - 16);
    words[0] = render ? 0xe7000000 : 0;              /* PipeSync. */
    words[1] = 0;
    words[2] = render ? 0xf7000000 : 0;              /* SetFillColor. */
    words[3] = render ? tag : 0;
    words[4] = render ? 0xf600c000 | (4 * y) : 0;    /* Four RGBA16 pixels. */
    words[5] = render ? 4 * y : 0;
    words[6] = render ? 0xe7000000 : 0;              /* Publish the fill independently. */
    words[7] = 0;
}

static bool parcel_prepare(unsigned boundary, bool tagged)
{
    static const uint32_t init[] = {
        0xe7000000, 0, 0xff100007, PARCEL_COLORS, 0xed000000, 0x00020008, 0xef300000, 0,
    };
    /* Clear old marker slots when alternating the early and late
       boundary pairs. Initialization is common to the NOP controls. */
    for (unsigned edge = PARCEL_EARLY; edge <= PARCEL_LATE; edge += PARCEL_LATE - PARCEL_EARLY) {
        parcel_marker(edge, PARCEL_A, 0, tagged && edge == boundary);
        parcel_marker(edge + PARCEL_BYTES, PARCEL_B, 1, tagged && edge == boundary);
    }
    for (int i = -1; i <= 8; ++i)
        ram(PARCEL_COLORS)[i] = PARCEL_EMPTY_COLOR;
    for (unsigned i = 0; i < COUNT(init); ++i)
        ram(PARCEL_SETUP)[i] = init[i];
    dma_barrier();
    dp[0] = PARCEL_SETUP;
    dma_barrier();
    dp[1] = PARCEL_SETUP + sizeof init;
    dma_barrier();
    return wait_current(PARCEL_SETUP + sizeof init);
}

/* Separate brackets start after the last dependent sample. The two
   device polls run without RI reads, including after one side drains. */
static bool parcel_retire(struct parcel_row *r, bool offered)
{
    const uint32_t start = TICKS_READ();
    r->sp_retire.lo = r->clock.release.lo;
    r->dp_retire.lo = r->clock.initial.lo;
    bool sp_done = !offered, dp_done = false;
    while (TICKS_READ() - start < LIMIT) {
        if (!sp_done) {
            const uint32_t before = TICKS_READ();
            if (sp[4] & 0xc)
                r->sp_retire.lo = before;
            else {
                r->sp_retire.hi = TICKS_READ();
                sp_done = true;
            }
        }
        if (!dp_done) {
            const uint32_t before = TICKS_READ();
            if (dp[2] != r->end || dp[3] & TLS_IDLE)
                r->dp_retire.lo = before;
            else {
                r->dp_retire.hi = TICKS_READ();
                dp_done = true;
            }
        }
        if (dp_done && sp_done)
            return true;
    }
    return false;
}

static void parcel_observe(struct parcel_row *r, struct row *legacy, uint32_t sp_before)
{
    if (!parcel_retire(r, r->key.sp))
        r->flags |= BAD_DP | BAD_SP;
    observe_end(legacy, sp_before);
    r->ri_after = legacy->ri_after;
    r->pre_end = legacy->pre_end;
    r->pre_status = legacy->pre_status;
    r->offer_status = legacy->offer_status;
    r->post_status = legacy->post_status;
    r->value = legacy->value;
    r->peer = legacy->peer;
    r->tap_status = legacy->tap_status;
    r->tap_end = legacy->tap_end;
    r->sp_cursor = legacy->sp_cursor;
    r->sp_status = legacy->sp_status;
    r->dp_cursor = legacy->dpc_cursor;
    r->dp_status = legacy->dpc_status;
    r->pending = legacy->pending;
    r->ack = legacy->ack;
    r->pre_current = dmem[PARCEL_PRE_CURRENT / 4];
    r->flags |= legacy->flags;
    /* observe_end has completed and acknowledged the separate FullSync.
       Check both tagged qwords and all untouched color words. */
    for (unsigned w = 0; w < COUNT(r->colors); ++w) {
        const bool drawn = r->key.tagged && r->key.geometry >= PARCEL_ONCE && (w & 3) < 2;
        r->colors[w] = ram(PARCEL_COLORS)[w];
        if (r->colors[w] != (drawn ? (w < 4 ? PARCEL_A : PARCEL_B) : PARCEL_EMPTY_COLOR))
            r->flags |= BAD_WORD;
    }
    if (ram(PARCEL_COLORS)[-1] != PARCEL_EMPTY_COLOR || ram(PARCEL_COLORS)[8] != PARCEL_EMPTY_COLOR)
        r->flags |= BAD_WORD;
}

static void parcel_check(struct parcel_row *r, const struct parcel_plan *plan)
{
    const struct parcel_clock *const s = &r->clock;
    const unsigned half = s->open[1] - s->open[0] - 1;
    const uint32_t origin = s->open[2];
    if (half > 1 || s->open[2] - s->open[0] != 4 ||
        2 * ((origin - plan->origin) % 3) + half != plan->phase || !(s->marker_valid & 1) ||
        s->prime != PRIME_TAG || s->extension[0].lo - origin - 48 > 32 ||
        s->extension[1].lo - origin - 112 > 32 || s->tap.lo - origin - plan->age > 32)
        r->flags |= BAD_PHASE;
    if (!(r->ri_before & r->ri_after & RI_ENABLE) || ((r->ri_before ^ r->ri_after) & ~RI_BANK))
        r->flags |= BAD_PHASE;
    const unsigned cursor = r->key.observer == DPC_CURSOR ? r->value : r->peer;
    if (r->pre_current < OWNER_LIST || cursor < r->pre_current || cursor > r->end ||
        ((cursor | r->pre_current) & 7))
        r->flags |= BAD_WORD;
    if (!r->key.read) {
        if (s->word)
            r->flags |= BAD_WORD;
    } else if (r->key.probe == PARCEL_MARK_A || r->key.probe == PARCEL_MARK_B) {
        const uint32_t color = r->key.probe == PARCEL_MARK_A ? PARCEL_A : PARCEL_B;
        if (s->word != PARCEL_EMPTY_COLOR && s->word != color)
            r->flags |= BAD_WORD;
        if (!r->key.sp && r->key.age == PARCEL_COLOR_CLOSE &&
            (s->word != color || r->value < r->boundary + PARCEL_BYTES + 8))
            r->flags |= BAD_TRAIN;
    } else if (s->word != tag(r->key.probe == PARCEL_CPU_OWNER ? OWNER_PAGE + 0x40 : THIRD_PAGE + CPU_WORD)) {
        r->flags |= BAD_WORD;
    }
}

static void parcel_visit(struct parcel_packet *p, struct parcel_key key)
{
    if (p->flags & (BAD_SETUP | BAD_PHASE | BAD_SP | BAD_DP))
        return;
    if (p->count == PARCEL_ROWS) {
        p->flags |= BAD_SETUP;
        return;
    }
    struct parcel_row *const r = &p->rows[p->count++];
    *r = (struct parcel_row){.key = key};
    const unsigned initial = OWNER_LIST + (key.geometry == PARCEL_PARKED ? 0 : OWNER_BYTES);
    r->end = key.geometry == PARCEL_TWICE ? OWNER_LIST + TRAIN_BYTES :
             key.geometry == PARCEL_ONCE ? PARCEL_ONCE_END : initial;
    const uint32_t pages[] = {PAGE_A, PAGE_B};
    struct row legacy = {
        .key = {.owner = PREFIX, .window = key.window, .swap = key.swap,
                .mask = key.sp ? SP : 0, .observer = key.observer, .slots = key.slots},
        .source = pages[key.swap] + SP_WORD, .list = pages[!key.swap] + DPC_WORD, .end = r->end,
    };
    r->source = legacy.source;
    r->boundary = key.window ? PARCEL_LATE : PARCEL_EARLY;
    if (key.slots > PGO_FIRST_LOCAL_SLOTS || (sp[4] & 0xd) != 1 ||
        (dp[3] & TLS_IDLE) || (*mi & (MI_SP | MI_DP)) ||
        !parcel_prepare(r->boundary, key.tagged)) {
        p->flags |= r->flags = BAD_SETUP;
        return;
    }
    stage_rsp(&legacy);
    /* Sample CURRENT before the length write and keep the value in a
       scalar register through the primary tap. Its store follows the
       sticky marker, with the other observer stores. */
    const unsigned offer = accu_rtc_rsp_offer - accu_rtc_rsp;
    const unsigned marker = accu_rtc_rsp_marker - accu_rtc_rsp;
    dmem[PARCEL_PRE_CURRENT / 4] = 0;
    imem[offer - 6] = rsp_cop0(14, 10);
    imem[marker + 8] = rsp_save(14, PARCEL_PRE_CURRENT);
    imem[marker + 9] = 0x08000000u | (accu_rtc_rsp_drain - accu_rtc_rsp);
    imem[marker + 10] = 0;
    if (key.window == 2)
        dmem[RTC_DELAY / 4] = PARCEL_LATE_DELAY;
    dp[0] = OWNER_LIST;
    dma_barrier();
    dp[1] = OWNER_LIST;
    dma_barrier();
    if (!wait_current(OWNER_LIST)) {
        p->flags |= r->flags = BAD_SETUP;
        return;
    }
    dp[0] = OWNER_LIST;
    dma_barrier();
    if (!align_line(&legacy)) {
        p->flags |= r->flags = BAD_PHASE;
        return;
    }
    r->beam = legacy.beam;

    const uint32_t targets[] = {0, PARCEL_COLORS, PARCEL_COLORS + 16, OWNER_PAGE + 0x40, THIRD_PAGE + CPU_WORD};
    const struct parcel_plan plan = {
        .initial = initial, .first = key.geometry >= PARCEL_ONCE ? PARCEL_ONCE_END : 0,
        .second = key.geometry == PARCEL_TWICE ? r->end : 0,
        .target = key.read ? (uintptr_t)ram(targets[key.probe]) : 0, .age = key.age,
        .origin = p->origin, .phase = p->phase, .prime = (uintptr_t)ram(PRIME),
    };
    const uint32_t sp_before = sp[1];
    r->ri_before = *ri;
    typedef void parcel_worker(const struct parcel_plan *, struct parcel_clock *, const void *);
    ((parcel_worker *)(uintptr_t)CODE)(&plan, &r->clock, CODE);
    parcel_observe(r, &legacy, sp_before);
    parcel_check(r, &plan);
    p->flags |= r->flags;
    vi[0] = BEAM_MODE;
    dma_barrier();
}

static void parcel_sweep(struct parcel_packet *p, bool reverse)
{
    static const uint8_t cuts[] = {4, 8, 12, 16, 20, 28, 48, 80, 136};
    static const uint16_t ages[] = {225, 250, 275, 310, 365, 450, PARCEL_COLOR_CLOSE};
    static const uint16_t marker_slots[] = {4, 12, 20, 48, 136, 224, PGO_FIRST_LOCAL_SLOTS};
    for (unsigned g = 0; g < 4; ++g) {
        const unsigned geometry = order(g, 4, reverse);
        const bool stream = geometry >= PARCEL_ONCE;
        const unsigned windows = stream ? 3 : 2;
        for (unsigned w = 0; w < windows; ++w) {
            struct parcel_key key = {
                .geometry = geometry, .window = order(w, windows, reverse), .age = 112,
            };
            for (unsigned t = 0; t < (stream ? 2u : 1u); ++t)
                for (unsigned c = 0; c < COUNT(cuts); ++c)
                    for (unsigned o = 0; o < 2; ++o)
                        for (unsigned s = 0; s < 2; ++s) {
                            key.tagged = order(t, 2, reverse) && stream;
                            key.slots = cuts[order(c, COUNT(cuts), reverse)];
                            key.observer = SP_DATA + order(o, 2, reverse);
                            key.swap = order(s, 2, reverse);
                            key.sp = true;
                            parcel_visit(p, key);
                            if (stream && key.tagged && key.observer == DPC_CURSOR) {
                                key.sp = false;
                                parcel_visit(p, key);
                            }
                        }
            if (!stream)
                continue;
            key.tagged = true;
            key.observer = DPC_CURSOR;
            for (unsigned c = 0; c < COUNT(ages); ++c) {
                const unsigned cut = order(c, COUNT(ages), reverse);
                /* The shifted late offer probes the same two boundary
                   commands with a smaller set of independent reads. */
                if (key.window == 2 && (cut == 0 || cut == 1 || cut == 4))
                    continue;
                for (unsigned b = 0; b < 2; ++b)
                    for (unsigned s = 0; s < 2; ++s) {
                        key.age = ages[cut];
                        key.slots = marker_slots[cut];
                        key.probe = PARCEL_MARK_A + order(b, 2, reverse);
                        key.swap = order(s, 2, reverse);
                        key.read = true;
                        key.sp = false;
                        parcel_visit(p, key);       /* Solo endpoint. */
                        key.sp = true;
                        key.read = false;
                        parcel_visit(p, key);       /* Matched dry slot. */
                        key.read = true;
                        parcel_visit(p, key);
                    }
            }
            if (!key.window) {
                key.observer = SP_DATA;
                key.slots = 20;
                key.age = 209;
                key.tagged = false;
                for (unsigned s = 0; s < 2; ++s)
                    for (unsigned q = 0; q < 2; ++q) {
                        key.swap = order(s, 2, reverse);
                        key.probe = PARCEL_CPU_OWNER + order(q, 2, reverse);
                        key.read = true;
                        key.sp = true;
                        parcel_visit(p, key);
                    }
            }
        }
    }
}

static void parcel_scope(struct packet *legacy, uint32_t state, uint32_t start, struct accu_result *result)
{
    const bool reverse = legacy->profile == PARCEL_REVERSE;
    if (!legacy->flags)
        for (unsigned w = 0; w < 2; ++w)
            for (unsigned c = 0; c < 2; ++c) {
                const unsigned shape = order(c, 2, reverse);
                struct cell key = {.owner = MAPPED, .window = order(w, 2, reverse),
                                   .placement = shape, .mask = SP | DP | (shape ? CPU : 0),
                                   .observer = SP_DATA, .slots = 16, .probe = CPU_PAGE};
                swap_pair(&key, reverse);
            }
    struct parcel_packet *const p = &PARCEL;
    memset(p, 0, offsetof(struct parcel_packet, rows));
    p->magic = PARCEL_MAGIC;
    p->version = 4;
    p->profile = legacy->profile;
    p->stride = sizeof *p->rows;
    p->flags = legacy->flags;
    p->origin = legacy->dpc_origin;
    p->phase = legacy->phase;
    p->line = LINE;
    p->code = (uintptr_t)CODE;
    p->opening = p->code + 4 * (rtcp_open - rtcp_image);
    p->owner_pc = p->code + 4 * (rtcp_owner - rtcp_image);
    p->release_pc = p->code + 4 * (rtcp_release - rtcp_image);
    p->first_pc = p->code + 4 * (rtcp_first - rtcp_image);
    p->second_pc = p->code + 4 * (rtcp_second - rtcp_image);
    p->probe_pc = p->code + 4 * (rtcp_observe - rtcp_image);
    p->rsp_offer = legacy->rsp_offer;
    p->rsp_tap = legacy->rsp_tap;
    p->controls = legacy->count;
    memcpy(p->control, legacy->rows, legacy->count * sizeof legacy->rows[0]);
    const unsigned bytes = 4 * (rtcp_end - rtcp_image);
    if (!(p->flags & (BAD_SETUP | BAD_PHASE | BAD_SP | BAD_DP))) {
        if (bytes > ACCU_grant_inc_code_BYTES || p->controls != PARCEL_CONTROLS) {
            p->flags = BAD_SETUP;
        } else {
            data_cache_hit_writeback_invalidate((void *)0x801d3680u, 32);
            data_cache_hit_writeback_invalidate((void *)0x801d37e0u, 96);
            accu_install_code(CODE, rtcp_image, bytes);
            parcel_sweep(p, reverse);
            if (!p->flags && p->count != PARCEL_ROWS)
                p->flags = BAD_SETUP;
        }
    }
    p->elapsed = TICKS_READ() - start;
    C0_WRITE_STATUS(state);
    accu_exact(result, p->flags, 0);
    const size_t used = offsetof(struct parcel_packet, rows) + p->count * sizeof *p->rows;
    data_cache_hit_writeback(p, used);
    accu_probe_capture(ID, p, used);
}
