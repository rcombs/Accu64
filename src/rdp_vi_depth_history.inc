/* One pitched RGBA16 fill replaces complete Z rows before the long list. */
enum {
    HISTORY_FAR, HISTORY_NEAR, HISTORY_DISJOINT, HISTORY_ALIAS, HISTORY_MODES,
    HISTORY_VERSION = 12, HISTORY_VISITS = 2, HISTORY_FIRST_ROW = 8, HISTORY_ROWS = 48,
    HISTORY_END_ROW = HISTORY_FIRST_ROW + HISTORY_ROWS, HISTORY_ROW_WORDS = WIDTH / 2,
    HISTORY_FILL_WORDS = HISTORY_ROWS * HISTORY_ROW_WORDS,
    HISTORY_DEPTH_OFFSET = offsetof(struct fetch_arena, depth) + GUARD_COUNT * sizeof(uint32_t),
    HISTORY_DISJOINT_ADDRESS = ((ACCU_SCRATCH_BASE + ACCU_depth_history_fill_OFFSET) & 0x1fffffffu) +
                               GUARD_COUNT * sizeof(uint32_t),
};
ACCU_SCRATCH_CHECK(depth_history_fill, (HISTORY_FILL_WORDS + 2 * GUARD_COUNT) * sizeof(uint32_t), 32);
_Static_assert((unsigned)HISTORY_END_ROW < HEIGHT &&
               HISTORY_DISJOINT_ADDRESS + (HISTORY_FILL_WORDS + 1) * sizeof(uint32_t) <= ARENA_PHYSICAL &&
               HISTORY_DISJOINT_ADDRESS >> 20 == (ARENA_PHYSICAL + HISTORY_DEPTH_OFFSET) >> 20,
               "The history control is disjoint and stays in the same 1 MiB address region");

struct depth_history_trial {
    uint32_t treatment;
    struct bracket offer, done;
    uint32_t final_current, final_status, raw_mi, ack;
    uint32_t depth_words[4], disjoint_words[4];
};
struct depth_history_report {
    uint32_t alias_address, disjoint_address, first_row, rows;
    uint32_t mixed_color_hash, mixed_depth_hash;
    struct depth_history_trial trials[PHASES][HISTORY_VISITS][VIDEO_MODES][HISTORY_MODES];
};
/* The treatment matrix replaces the original 32 measured rows in the
 * same trial layout. Only the new version appends a witness for each row. */
_Static_assert(VISITS == HISTORY_VISITS * VIDEO_MODES && HISTORY_MODES == VIDEO_MODES * MODES &&
               sizeof(struct depth_history_trial) == 68 &&
               sizeof report + sizeof(struct depth_history_report) <= ACCU_probe_packet_BYTES,
               "Depth-history packet layout");
#define history_report (*(struct depth_history_report *)((uint8_t *)&report + sizeof report))

#define HISTORY_CODE __attribute__((noinline, section(".text.accu64.after_scopes.final.3.rdp_depth_history")))

static inline bool depth_history_row(unsigned row)
{
    return row >= HISTORY_FIRST_ROW && row < HISTORY_END_ROW;
}

static HISTORY_CODE bool depth_history_fill(struct depth_history_trial *h)
{
    uint32_t *p = arena.prime;
    const uint32_t target = h->treatment == HISTORY_ALIAS ? history_report.alias_address : history_report.disjoint_address;
    command(&p, 0xe7000000, 0);
    /* The shared texture prime leaves the RDP in its textured draw mode. */
    command(&p, 0xef300000, 0);
    command(&p, 0xff100000 | (WIDTH - 1), target);
    command(&p, 0xf7000000, CLEAR_DEPTH);
    command(&p, 0xf6000000 | ((WIDTH - 1) * 4 << 12) | (HISTORY_ROWS - 1) * 4, 0);
    command(&p, 0xe7000000, 0);
    command(&p, 0xff100000 | (WIDTH - 1), report.color);
    command(&p, 0xef882c3f, 0x00552078);
    command(&p, 0xe9000000, 0);
    data_cache_hit_writeback(arena.prime, (p - arena.prime) * sizeof(uint32_t));
    sync_bus();
    const uint32_t end = bus(p);
    h->offer.lo = TICKS_READ();
    dp[START] = bus(arena.prime);
    sync_bus();
    dp[END] = end;
    sync_bus();
    h->offer.hi = TICKS_READ();
    do {
        const uint32_t before = TICKS_READ();
        const uint32_t raw = *mi;
        if (raw & MI_DP) {
            h->done.hi = TICKS_READ();
            h->raw_mi = raw;
            h->final_current = dp[CURRENT];
            h->final_status = dp[STATUS];
            ack_dp();
            h->ack = *mi;
            return h->final_current == end && !(h->final_status & (DPC_BUSY | FREEZE)) && !(h->ack & MI_DP);
        }
        h->done.lo = before;
    } while (TICKS_READ() - h->offer.lo < LIMIT);
    return false;
}

static HISTORY_CODE bool depth_history_prepare(const struct trial *r, struct depth_history_trial *h)
{
    volatile uint32_t *const disjoint = (void *)(uintptr_t)(0xa0000000u | HISTORY_DISJOINT_ADDRESS);
    const volatile uint32_t *const z = (const volatile uint32_t *)UncachedAddr(arena.depth) + GUARD_COUNT;
    disjoint[-1] = disjoint[0] = disjoint[HISTORY_FILL_WORDS - 1] = disjoint[HISTORY_FILL_WORDS] = GUARD;
    sync_bus();
    if (h->treatment >= HISTORY_DISJOINT && !depth_history_fill(h))
        return false;

    h->depth_words[0] = z[HISTORY_FIRST_ROW * HISTORY_ROW_WORDS - 1];
    h->depth_words[1] = z[HISTORY_FIRST_ROW * HISTORY_ROW_WORDS];
    h->depth_words[2] = z[HISTORY_END_ROW * HISTORY_ROW_WORDS - 1];
    h->depth_words[3] = z[HISTORY_END_ROW * HISTORY_ROW_WORDS];
    h->disjoint_words[0] = disjoint[-1];
    h->disjoint_words[1] = disjoint[0];
    h->disjoint_words[2] = disjoint[HISTORY_FILL_WORDS - 1];
    h->disjoint_words[3] = disjoint[HISTORY_FILL_WORDS];
    const uint32_t inside = h->treatment == HISTORY_ALIAS ? CLEAR_DEPTH : r->depth_clear;
    const uint32_t other = h->treatment == HISTORY_DISJOINT ? CLEAR_DEPTH : GUARD;
    return h->depth_words[0] == r->depth_clear && h->depth_words[1] == inside &&
           h->depth_words[2] == inside && h->depth_words[3] == r->depth_clear &&
           h->disjoint_words[0] == GUARD && h->disjoint_words[1] == other &&
           h->disjoint_words[2] == other && h->disjoint_words[3] == GUARD && !(*mi & (MI_DP | MI_SP));
}

static HISTORY_CODE void depth_history_reference(void)
{
    volatile const uint32_t *const c = (volatile const uint32_t *)UncachedAddr(arena.color) + GUARD_COUNT;
    volatile const uint32_t *const z = (volatile const uint32_t *)UncachedAddr(arena.depth) + GUARD_COUNT;
    uint32_t color = 2166136261u, depth = 2166136261u;
    for (unsigned i = 0; i < FRAME_WORDS; ++i) {
        const bool covered = depth_history_row(i / HISTORY_ROW_WORDS);
        color = (color ^ (covered ? c[i] : CLEAR_COLOR)) * 16777619u;
        depth = (depth ^ (covered ? z[i] : 0)) * 16777619u;
    }
    history_report.mixed_color_hash = color;
    history_report.mixed_depth_hash = depth;
}
