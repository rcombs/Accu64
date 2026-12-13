#define SPAN_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.7.rdp_first_span")))
#define SPAN_DATA __attribute__((section(".rodata.accu64.after_scopes.final.7.rdp_first_span")))

enum { SPAN_ENTRY, SPAN_MIDDLE, SPAN_FAR, SPAN_SECOND, SPAN_TAPS };
enum {
    SPAN_MAGIC = 0x52465331, /* RFS1 */
    SPAN_WIDTHS = 2, SPAN_NARROW = SLOT_LARGE_W / 2,
    SPAN_MODE = 0x00552078, SPAN_CLEAR_WORD = (BG << 16) | BG,
    SPAN_BAD_PUBLICATION = 0x100,
};
static const struct span_cut {
    uint16_t age;
    uint8_t tap, observer;
} span_cuts[] SPAN_DATA = {
    {144, SPAN_ENTRY, SLOT_PIXEL}, {176, SPAN_ENTRY, SLOT_PIXEL}, {192, SPAN_ENTRY, SLOT_PIXEL},
    {208, SPAN_ENTRY, SLOT_PIXEL}, {224, SPAN_ENTRY, SLOT_PIXEL}, {240, SPAN_ENTRY, SLOT_PIXEL},
    {256, SPAN_ENTRY, SLOT_PIXEL}, {320, SPAN_ENTRY, SLOT_PIXEL},
    {176, SPAN_MIDDLE, SLOT_PIXEL}, {256, SPAN_MIDDLE, SLOT_PIXEL}, {320, SPAN_MIDDLE, SLOT_PIXEL},
    {352, SPAN_MIDDLE, SLOT_PIXEL}, {384, SPAN_MIDDLE, SLOT_PIXEL}, {448, SPAN_MIDDLE, SLOT_PIXEL},
    {480, SPAN_MIDDLE, SLOT_PIXEL}, {512, SPAN_MIDDLE, SLOT_PIXEL}, {576, SPAN_MIDDLE, SLOT_PIXEL},
    {256, SPAN_FAR, SLOT_PIXEL}, {384, SPAN_FAR, SLOT_PIXEL}, {448, SPAN_FAR, SLOT_PIXEL},
    {480, SPAN_FAR, SLOT_PIXEL}, {512, SPAN_FAR, SLOT_PIXEL}, {576, SPAN_FAR, SLOT_PIXEL},
    {640, SPAN_FAR, SLOT_PIXEL}, {736, SPAN_FAR, SLOT_PIXEL}, {768, SPAN_FAR, SLOT_PIXEL},
    {800, SPAN_FAR, SLOT_PIXEL}, {832, SPAN_FAR, SLOT_PIXEL}, {864, SPAN_FAR, SLOT_PIXEL},
    {896, SPAN_FAR, SLOT_PIXEL}, {1024, SPAN_FAR, SLOT_PIXEL},
    {384, SPAN_SECOND, SLOT_PIXEL}, {512, SPAN_SECOND, SLOT_PIXEL}, {544, SPAN_SECOND, SLOT_PIXEL},
    {576, SPAN_SECOND, SLOT_PIXEL}, {640, SPAN_SECOND, SLOT_PIXEL}, {768, SPAN_SECOND, SLOT_PIXEL},
    {800, SPAN_SECOND, SLOT_PIXEL}, {832, SPAN_SECOND, SLOT_PIXEL}, {864, SPAN_SECOND, SLOT_PIXEL},
    {896, SPAN_SECOND, SLOT_PIXEL}, {1024, SPAN_SECOND, SLOT_PIXEL},
    {128, 0, SLOT_TERMINAL}, {128, 0, SLOT_IRQ},
};
enum { SPAN_CUTS = sizeof span_cuts / sizeof *span_cuts, SPAN_VISIT_ROWS = SPAN_CUTS * SPAN_WIDTHS };

struct span_row {
    struct slot_row trial;
    struct r0e_word before, settled;
    uint32_t width;
};

struct span_report {
    uint32_t magic, count, complete, flags, stride, list, color, depth, texture, texture_hash, code;
    uint32_t vi, h_start, v_start, sp, ai_len, pi_si, mode, pitch, x, y, height;
    struct span_row rows[SLOT_VISITS][SPAN_VISIT_ROWS];
};
#define span_packet (*(struct span_report *)r0e_report)

_Static_assert(sizeof(struct span_row) == 196 && offsetof(struct span_report, rows) == 88 &&
               R0E_PACKET_OFFSET + sizeof span_packet <= ACCU_probe_packet_BYTES &&
               SPAN_NARROW % 4 == 0 && SLOT_LARGE_W % 4 == 0, "RFS1 packet and pixel alignment");

SPAN_CODE static void span_plan(struct span_row *r, unsigned key)
{
    struct slot_row *const q = &r->trial;
    const struct span_cut *const cut = &span_cuts[key % SPAN_CUTS];
    r->width = key / SPAN_CUTS ? SPAN_NARROW : SLOT_LARGE_W;
    q->shape = SLOT_LARGE_Z;
    q->tap = cut->tap;
    q->clock.observer = cut->observer;
    q->clock.age = cut->age;
    q->clock.start = span_packet.list;
    q->clock.final = q->clock.initial = span_packet.list + SLOT_BUF_BYTES;
    if (cut->observer == SLOT_PIXEL) {
        const unsigned x = SLOT_X + (cut->tap == SPAN_MIDDLE ? r->width / 2 :
                                     cut->tap == SPAN_FAR ? r->width - 2 : 2);
        const unsigned y = SLOT_Y + (cut->tap == SPAN_SECOND);
        q->clock.pixel = (uintptr_t)UncachedAddr(arena.color + GUARDS + y * WIDTH + x);
    }
}

static inline struct r0e_word span_word(uint32_t address)
{
    struct r0e_word r;
    r.lo = TICKS_READ();
    r.value = *(volatile const uint32_t *)(uintptr_t)address;
    r.hi = TICKS_READ();
    return r;
}

SPAN_CODE static bool span_run(struct span_row *r)
{
    struct slot_row *const q = &r->trial;
    memset(arena.upper, 0, SLOT_BUF_BYTES);
    slot_draw(arena.upper, SLOT_LARGE_Z);
    /* XL and XM encode the right edge. Keep all other RFC1 words. */
    arena.upper[2] = arena.upper[6] = (SLOT_X + r->width) << 16;
    arena.upper[SLOT_BUF_BYTES / 4 - 2] = 0xe9000000;
    arena.upper[SLOT_BUF_BYTES / 4] = CREDIT_GUARD;
    data_cache_hit_writeback(arena.upper, SLOT_BUF_BYTES + 4);
    const volatile uint32_t *const backing = UncachedAddr(arena.upper);
    const uint32_t expected = hash((const volatile uint16_t *)backing, SLOT_BUF_BYTES / 2);
    if (!r0e_prime(SPAN_MODE, span_packet.color)) {
        q->flags = SLOT_BAD_SETUP;
        return false;
    }
    if (q->clock.observer == SLOT_PIXEL)
        r->before = span_word(q->clock.pixel);

    slot_live = q->clock;
    ((void (*)(struct slot_clock *))ACCU_SCRATCH(rdp_0e_code))(&slot_live);
    q->clock = slot_live;
    const uint32_t start = TICKS_READ();
    while (!(*mi & MI_DP) && TICKS_READ() - start < LIMIT) {}
    q->current = dp[CURRENT];
    q->end = dp[END];
    q->status = dp[STATUS];
    q->raw_mi = *mi;
    if (!(q->raw_mi & MI_DP) || q->current != q->clock.final || q->end != q->clock.final ||
        (q->status & (BUSY | FREEZE))) {
        q->flags = SLOT_BAD_DP;
        return false;
    }
    ack_dp();
    q->ack = *mi;
    if ((q->ack & MI_DP) || !quiet())
        q->flags |= SLOT_BAD_SETUP;

    const volatile uint16_t *const c = UncachedAddr(arena.color + GUARDS);
    const volatile uint16_t *const z = UncachedAddr(arena.depth + GUARDS);
    q->color_hash = hash(c, WIDTH * HEIGHT);
    q->depth_hash = hash(z, WIDTH * HEIGHT);
    const unsigned first = SLOT_Y * WIDTH + SLOT_X + 2;
    const unsigned last = first + (SLOT_LARGE_H - 1) * WIDTH;
    q->first_color = c[first];
    q->last_color = c[last];
    q->first_z = z[first];
    q->last_z = z[last];
    for (int i = 1; i <= GUARDS; ++i)
        if (c[-i] != GUARD || z[-i] != GUARD ||
            c[WIDTH * HEIGHT + i - 1] != GUARD || z[WIDTH * HEIGHT + i - 1] != GUARD)
            q->flags |= SLOT_BAD_PIXELS;
    q->command_hash = hash((const volatile uint16_t *)backing, SLOT_BUF_BYTES / 2);
    if (q->command_hash != expected || backing[SLOT_BUF_BYTES / 4] != CREDIT_GUARD ||
        hash(UncachedAddr(arena.texture[0]), TILE_TEXELS) != span_packet.texture_hash)
        q->flags |= SLOT_BAD_INPUT;
    if (q->clock.observer != SLOT_PIXEL) {
        q->flags |= slot_check(q);
        return true;
    }
    r->settled = span_word(q->clock.pixel);
    const uint32_t value = q->clock.reads[0].value;
    if (r->before.value != SPAN_CLEAR_WORD || (r->settled.value >> 16) == BG ||
        (r->settled.value & 0xffff) == BG || (value != BG && value != r->settled.value >> 16))
        q->flags |= SLOT_BAD_PIXELS;
    if (!q->clock.reads[0].hi)
        q->flags |= SLOT_BAD_SETUP;
    if ((!q->clock.reads[0].hi || !accu_timing_at_most(q->clock.offer.lo - q->clock.gate, 16) ||
         !accu_timing_at_most(q->clock.offer.hi - q->clock.offer.lo, 128) ||
         !accu_timing_at_most(q->clock.reads[0].lo - q->clock.gate - q->clock.age, 32) ||
         !accu_timing_at_most(q->clock.reads[0].hi - q->clock.reads[0].lo, 128)))
        q->flags |= SLOT_BAD_TIMING;
    return true;
}

/* Physical settled images and conservative clear/painted controls.
 * Keep the intervening transition apertures as ungraded observations. */
static const uint32_t span_signatures[SPAN_WIDTHS][3] SPAN_DATA = {
    {0xcd713d71, 0x552bf3c5, 0xda70a5c5}, {0x8ec3bc71, 0x029961c5, 0x1261c1c5},
};
static const uint16_t span_bands[SPAN_WIDTHS][SPAN_TAPS][2] SPAN_DATA = {
    {{176, 240}, {384, 576}, {640, 1024}, {640, 1024}},
    {{176, 240}, {256, 448}, {384, 576}, {384, 768}},
};

SPAN_CODE static unsigned span_score(void)
{
    unsigned flags = 0;
    for (unsigned v = 0; v < SLOT_VISITS; ++v)
        for (unsigned i = 0; i < SPAN_VISIT_ROWS; ++i) {
            struct slot_row *const q = &span_packet.rows[v][i].trial;
            const unsigned width = i / SPAN_CUTS;
            const uint32_t *const image = span_signatures[width];
            if (q->command_hash != image[0] || q->color_hash != image[1] || q->depth_hash != image[2])
                q->flags |= SLOT_BAD_INPUT;
            if (q->clock.observer == SLOT_PIXEL) {
                const uint16_t *const band = span_bands[width][q->tap];
                const bool clear = q->clock.reads[0].value == BG;
                if (clear)
                    (void)accu_timing_at_most(q->clock.age, (int32_t)band[1] - 1);
                else
                    (void)accu_timing_at_least(q->clock.age, (int32_t)band[0] + 1);
                if ((q->clock.age <= band[0] && !clear) || (q->clock.age >= band[1] && clear))
                    q->flags |= SPAN_BAD_PUBLICATION;
            }
            flags |= q->flags;
        }
    return flags;
}

SPAN_CODE static void rdp_first_span_scope(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_rdp_claim(result) || !accu_probe_claim_ai_video(result))
        return;
    accu_on_cleanup(r0e_restore);
    FIXTURE_CLEAR(PROBE_WORKSPACE);
    memset(&span_packet, 0, sizeof span_packet);
    span_packet.magic = SPAN_MAGIC;
    span_packet.count = SLOT_VISITS * SPAN_VISIT_ROWS;
    span_packet.stride = sizeof(struct span_row);
    span_packet.list = PhysicalAddr(arena.upper);
    span_packet.color = report.framebuffer = PhysicalAddr(arena.color + GUARDS);
    span_packet.depth = report.depth = PhysicalAddr(arena.depth + GUARDS);
    span_packet.texture = PhysicalAddr(arena.texture);
    span_packet.code = (uintptr_t)ACCU_SCRATCH(rdp_0e_code);
    span_packet.mode = SPAN_MODE;
    span_packet.pitch = WIDTH;
    span_packet.x = SLOT_X;
    span_packet.y = SLOT_Y;
    span_packet.height = SLOT_LARGE_H;
    const size_t bytes = 4 * (accu_rdp_slot_observer_end - accu_rdp_slot_observer);
    disable_interrupts();
    if (bytes > ACCU_rdp_0e_code_BYTES || (span_packet.list & (CREDIT_PAGE - 1)) ||
        !prepare_ai() || !quiet() || !latch_stop_video()) {
        span_packet.flags = SLOT_BAD_SETUP;
        goto export;
    }
    span_packet.vi = vi[0];
    span_packet.h_start = vi[9];
    span_packet.v_start = vi[10];
    span_packet.sp = *sp;
    span_packet.ai_len = ai[1];
    span_packet.pi_si = (*pi & 3) | ((*si & 3) << 16);
    if (span_packet.vi || span_packet.h_start || span_packet.v_start != R0E_EMPTY_V) {
        span_packet.flags = SLOT_BAD_SETUP;
        goto export;
    }
    for (unsigned i = 0; i < TILE_TEXELS; ++i)
        arena.texture[0][i] = texel[0];
    data_cache_hit_writeback(arena.texture, sizeof arena.texture);
    span_packet.texture_hash = hash(UncachedAddr(arena.texture[0]), TILE_TEXELS);
    accu_install_code(ACCU_SCRATCH(rdp_0e_code), accu_rdp_slot_observer, bytes);
    for (unsigned v = 0; v < SLOT_VISITS; ++v)
        for (unsigned i = 0; i < SPAN_VISIT_ROWS; ++i) {
            const unsigned key = v ? SPAN_VISIT_ROWS - i - 1 : i;
            struct span_row *const r = &span_packet.rows[v][key];
            span_plan(r, key);
            const bool done = span_run(r);
            span_packet.flags |= r->trial.flags;
            if (!done)
                goto export;
            r->trial.sequence = ++span_packet.complete;
        }
    span_packet.flags |= span_score();
export:
    enable_interrupts();
    data_cache_hit_writeback(&span_packet, sizeof span_packet);
    accu_probe_capture(PROBE_ID, &span_packet, sizeof span_packet);
    accu_exact_scored(result, span_packet.flags, SLOT_BAD_TIMING | SPAN_BAD_PUBLICATION);
}
