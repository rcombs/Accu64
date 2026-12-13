#define BURST_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.8.rdp_fifo_bursts")))
#define BURST_DATA __attribute__((section(".rodata.accu64.after_scopes.final.8.rdp_fifo_bursts")))

static const uint8_t burst_leading[] BURST_DATA = {6, 8, 9};

enum {
    BURST_MAGIC = 0x52464231, BURST_ADDRESS_MAGIC = 0x52464232, /* RFB1 and RFB2 */
    BURST_CASES = sizeof burst_leading,
    BURST_FIRST = 96, BURST_STEP = 8, BURST_CUTS = (160 - BURST_FIRST) / BURST_STEP + 1,
    BURST_ARMS = 2, BURST_VISIT_ROWS = BURST_CASES * BURST_CUTS * BURST_ARMS,
    BURST_ROWS = SLOT_VISITS * BURST_VISIT_ROWS,
    ADDRESS_START = 0x100, ADDRESS_SHIFT = 16, ADDRESS_PLACEMENTS = 2,
    ADDRESS_CUTS = (144 - BURST_FIRST) / BURST_STEP + 1,
    ADDRESS_SHORT_PAD = 6, ADDRESS_LONG_PAD = 8, ADDRESS_ARMS = 3,
    ADDRESS_PER_START = ADDRESS_CUTS * ADDRESS_ARMS,
    ADDRESS_VISIT_ROWS = ADDRESS_PLACEMENTS * ADDRESS_PER_START,
    ADDRESS_ROWS = SLOT_VISITS * ADDRESS_VISIT_ROWS,
    BURST_BYTES = offsetof(struct rdp_credit_report, rows) + BURST_ROWS * sizeof(struct credit_row),
    ADDRESS_BYTES = offsetof(struct rdp_credit_report, rows) + ADDRESS_ROWS * sizeof(struct credit_row),
};

/* The compact RFB1 packet reuses the RFC1 header and row schema. Keep
   both reciprocal visits in the first array so there is no wire padding. */
_Static_assert((int)BURST_ROWS <= (int)CREDIT_ROWS && (int)ADDRESS_ROWS <= (int)CREDIT_ROWS,
               "RFB packet row storage");
_Static_assert(ADDRESS_SHIFT == 8 * (ADDRESS_LONG_PAD - ADDRESS_SHORT_PAD) &&
               ADDRESS_START + ADDRESS_SHIFT + 6 * 80 <= CREDIT_PAGE &&
               ADDRESS_START + ADDRESS_SHIFT + SLOT_BUF_BYTES + ADDRESS_LONG_PAD * 8 + 4 <= sizeof arena.upper,
               "Shared triangle address, in-page reservations and list storage");

BURST_CODE static void burst_plan(struct credit_row *r, unsigned key)
{
    struct slot_row *const q = &r->trial;
    r->leading = burst_leading[key / (BURST_CUTS * BURST_ARMS)];
    r->next_page = credit_report.aligned + CREDIT_PAGE;
    q->shape = key % BURST_ARMS ? SLOT_LARGE_Z : SLOT_NOP;
    q->clock.observer = SLOT_TUPLE;
    q->clock.age = BURST_FIRST + BURST_STEP * (key / BURST_ARMS % BURST_CUTS);
    q->clock.start = credit_report.aligned;
    q->clock.initial = q->clock.final = q->clock.start + SLOT_BUF_BYTES + 8 * r->leading;
}

BURST_CODE static unsigned burst_score(void)
{
    const struct credit_row *const rows = credit_report.rows[0];
    unsigned flags = 0;
    for (unsigned i = 0; i < BURST_ROWS; ++i) {
        const struct slot_row *const q = &rows[i].trial;
        const struct slot_row *const image = &rows[i % BURST_ARMS].trial;
        const unsigned group = i % BURST_VISIT_ROWS / (BURST_CUTS * BURST_ARMS);
        const struct slot_row *const commands = &rows[group * BURST_CUTS * BURST_ARMS + i % BURST_ARMS].trial;
        if (q->color_hash != image->color_hash || q->depth_hash != image->depth_hash ||
            q->command_hash != commands->command_hash)
            flags |= CREDIT_BAD_GEOMETRY;
        if (i % BURST_ARMS) {
            const struct slot_clock *const draw = &q->clock;
            const struct slot_clock *const nop = &rows[i - 1].trial.clock;
            const int32_t draw_lo = draw->reads[0].lo - draw->offer.hi;
            const int32_t draw_hi = draw->reads[0].hi - draw->offer.lo;
            const int32_t nop_lo = nop->reads[0].lo - nop->offer.hi;
            const int32_t nop_hi = nop->reads[0].hi - nop->offer.lo;
            if (draw_lo > nop_hi || nop_lo > draw_hi)
                flags |= CREDIT_BAD_PHASE;
        }
    }
    return flags;
}

/* The inert arm is one identical list at each START throughout the sweep. */
BURST_CODE static void burst_address_plan(struct credit_row *r, unsigned key)
{
    struct slot_row *const q = &r->trial;
    const unsigned arm = key % ADDRESS_ARMS;
    r->placement = key / ADDRESS_PER_START;
    r->leading = arm == 1 ? ADDRESS_SHORT_PAD : ADDRESS_LONG_PAD;
    r->next_page = credit_report.aligned - ADDRESS_START + CREDIT_PAGE;
    q->shape = arm ? SLOT_LARGE_Z : SLOT_NOP;
    q->clock.observer = SLOT_TUPLE;
    q->clock.age = BURST_FIRST + BURST_STEP * (key / ADDRESS_ARMS % ADDRESS_CUTS);
    q->clock.start = r->placement ? credit_report.shifted : credit_report.aligned;
    q->clock.initial = q->clock.final = q->clock.start + SLOT_BUF_BYTES + 8 * r->leading;
}

BURST_CODE static unsigned burst_address_score(void)
{
    const struct credit_row *const rows = credit_report.rows[0];
    unsigned flags = 0;
    for (unsigned i = 0; i < ADDRESS_ROWS; ++i) {
        const unsigned arm = i % ADDRESS_ARMS;
        const struct slot_row *const q = &rows[i].trial;
        const struct slot_row *const commands = &rows[arm].trial;
        const struct slot_row *const image = &rows[!!arm].trial;
        if (q->command_hash != commands->command_hash ||
            q->color_hash != image->color_hash || q->depth_hash != image->depth_hash)
            flags |= CREDIT_BAD_GEOMETRY;
    }
    return flags;
}

BURST_CODE static void rdp_fifo_bursts_scope(struct accu_result *result, bool crossed)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_rdp_claim(result) || !accu_probe_claim_ai_video(result))
        return;
    accu_on_cleanup(r0e_restore);
    FIXTURE_CLEAR(PROBE_WORKSPACE);
    const unsigned visit_rows = crossed ? ADDRESS_VISIT_ROWS : BURST_VISIT_ROWS;
    const unsigned count = crossed ? ADDRESS_ROWS : BURST_ROWS;
    const unsigned packet_bytes = crossed ? ADDRESS_BYTES : BURST_BYTES;
    memset(&credit_report, 0, packet_bytes);
    credit_report.magic = crossed ? BURST_ADDRESS_MAGIC : BURST_MAGIC;
    credit_report.version = 1;
    credit_report.count = count;
    credit_report.stride = sizeof(struct credit_row);
    credit_report.total_cases = crossed ? ADDRESS_PLACEMENTS * (ADDRESS_ARMS - 1) : BURST_CASES;
    credit_report.aligned = PhysicalAddr(arena.upper) + (crossed ? ADDRESS_START : 0);
    if (crossed)
        credit_report.shifted = credit_report.aligned + ADDRESS_SHIFT;
    report.framebuffer = credit_report.color = PhysicalAddr(arena.color + GUARDS);
    report.depth = credit_report.depth = PhysicalAddr(arena.depth + GUARDS);
    credit_report.texture = PhysicalAddr(arena.texture);
    credit_report.code = (uintptr_t)ACCU_SCRATCH(rdp_0e_code);
    const size_t bytes = 4 * (accu_rdp_slot_observer_end - accu_rdp_slot_observer);
    disable_interrupts();
    const uint32_t page = credit_report.aligned - (crossed ? ADDRESS_START : 0);
    if (bytes > ACCU_rdp_0e_code_BYTES || (page & (CREDIT_PAGE - 1)) ||
        !prepare_ai() || !quiet() || !latch_stop_video()) {
        credit_report.flags = SLOT_BAD_SETUP;
        goto export;
    }
    credit_report.vi = vi[0];
    credit_report.h_start = vi[9];
    credit_report.v_start = vi[10];
    credit_report.sp = *sp;
    credit_report.ai_len = ai[1];
    credit_report.pi_si = (*pi & 3) | ((*si & 3) << 16);
    for (unsigned i = 0; i < TILE_TEXELS; ++i)
        arena.texture[0][i] = texel[0];
    data_cache_hit_writeback(arena.texture, sizeof arena.texture);
    credit_report.texture_hash = hash(UncachedAddr(arena.texture[0]), TILE_TEXELS);
    accu_install_code(ACCU_SCRATCH(rdp_0e_code), accu_rdp_slot_observer, bytes);
    for (unsigned i = 0; i < count; ++i) {
        const unsigned visit = i / visit_rows;
        const unsigned key = visit ? count - i - 1 : i;
        struct credit_row *const r = &credit_report.rows[0][visit * visit_rows + key];
        if (crossed)
            burst_address_plan(r, key);
        else
            burst_plan(r, key);
        const bool done = credit_run(r);
        credit_report.flags |= r->trial.flags;
        if (!done)
            goto export;
        r->trial.sequence = ++credit_report.complete;
    }
    credit_report.flags |= crossed ? burst_address_score() : burst_score();
export:
    enable_interrupts();
    data_cache_hit_writeback(&credit_report, packet_bytes);
    accu_probe_capture(PROBE_ID, &credit_report, packet_bytes);
    accu_exact_scored(result, credit_report.flags, SLOT_BAD_TIMING);
}
