/* Read hidden RGBA16 coverage through a second draw. Both seed triangles
 * produce the same visible halfword. Only their left edges differ. */
#define COVERAGE_RESTORE_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.56.rdp_cpu_coverage_restore")))

enum {
    RESTORE_MAGIC = 0x43565231, /* CVR1 */
    RESTORE_WIDTH = 32, RESTORE_HEIGHT = 8, RESTORE_X = 11, RESTORE_Y = 3,
    RESTORE_PIXEL = RESTORE_Y * RESTORE_WIDTH + RESTORE_X,
    RESTORE_PAIR = RESTORE_PIXEL / 4 * 4, RESTORE_WORDS = 4,
    RESTORE_COLOR = FOOTPRINT_COLOR + 2 * GUARDS, RESTORE_TEX = FOOTPRINT_TEXELS,
    RESTORE_INITIAL = 0x0805, RESTORE_TEXEL = 0xf801,
    RESTORE_SEED_INSET = 0x4000, RESTORE_EDGE_INSET = 0xc000,
    RESTORE_SEED_MODE = 0x00552008, RESTORE_DRAW_MODE = 0x00552048,
    RESTORE_SEEDS = 2, RESTORE_VISITS = 2,
    RESTORE_BLEND = 0xb003, RESTORE_REPLACE = 0xf800, RESTORE_BAD_COVERAGE = 1 << 12,
};
enum restore_store { RESTORE_NONE, RESTORE_SD, RESTORE_SW, RESTORE_SH,
                     RESTORE_SB_HIGH, RESTORE_SB_LOW, RESTORE_CACHE, RESTORE_SP, RESTORE_STORES };
enum { RESTORE_ARMS = RESTORE_SEEDS * RESTORE_STORES };

struct restore_dp {
    uint32_t end, current, status, pending, ack;
};
struct restore_row {
    uint32_t sequence, seed, store, errors;
    struct restore_dp primer, consumer;
    uint32_t before[RESTORE_WORDS], restored[RESTORE_WORDS], after[RESTORE_WORDS];
    uint32_t command_hash, sp_dram, sp_status;
};
struct restore_packet {
    uint32_t magic, version, completed, errors, color, texture, pixel, width;
    uint32_t seed_mode, draw_mode, seed_inset, edge_inset;
    struct restore_row runs[RESTORE_VISITS][RESTORE_ARMS];
};
#define restore_report (*(struct restore_packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(RESTORE_PIXEL % 4 == 3 && RESTORE_COLOR % 16 == 0 &&
               RESTORE_PAIR + 2 * RESTORE_WORDS <= (RESTORE_Y + 1) * RESTORE_WIDTH &&
               sizeof(struct restore_row) == 116 && offsetof(struct restore_packet, runs) == 48 &&
               sizeof restore_report <= ACCU_probe_packet_BYTES,
               "CVR1 word pair, adjacent guards and raw packet layout");

static COVERAGE_RESTORE_CODE bool coverage_restore_send(const uint32_t *list, size_t bytes,
                                                          struct restore_dp *sample)
{
    const uint32_t start = PhysicalAddr(COMMANDS);
    memcpy(COMMANDS, list, bytes);
    data_cache_hit_writeback(COMMANDS, bytes);
    fence();
    dp[0] = start;
    dp[1] = start + bytes;
    fence();
    const bool irq = accu_rdp_wait_dp();
    *sample = (struct restore_dp){dp[1], dp[2], dp[3], *mi, 0};
    *mi_mode = 0x800;
    fence();
    sample->ack = *mi;
    return irq && sample->end == start + bytes && sample->current == sample->end &&
           !(sample->status & DPC_IDLE_MASK) && (sample->pending & MI_DP) && !(sample->ack & MI_DP);
}

static COVERAGE_RESTORE_CODE bool coverage_restore_prime(struct restore_row *r)
{
    const uint64_t combiner = RDPQ_COMBINER_FLAT;
    const uint32_t right = (RESTORE_X + 1) << 16;
    const uint32_t bottom = (RESTORE_Y + 1) * 4;
    const uint32_t list[] = {
        0xe7000000, 0, 0xed000000, (RESTORE_WIDTH * 4 << 12) | (RESTORE_HEIGHT * 4),
        0xff100000 | (RESTORE_WIDTH - 1), RESTORE_COLOR, 0xef300000, 0,
        0xf7000000, RESTORE_INITIAL * 0x10001u,
        0xf6000000 | (((RESTORE_WIDTH - 1) * 4) << 12) | ((RESTORE_HEIGHT - 1) * 4), 0,
        0xe7000000, 0, 0xef882c3f, RESTORE_SEED_MODE,
        0xfa000000, 0x080010ff, 0xfc000000 | ((combiner >> 32) & 0xffffff), (uint32_t)combiner,
        0x08800000 | bottom, (bottom << 16) | (RESTORE_Y * 4),
        right, 0, (RESTORE_X << 16) + (r->seed ? 0 : RESTORE_SEED_INSET), 0, right, 0,
        0xe9000000, 0,
    };
    return coverage_restore_send(list, sizeof list, &r->primer);
}

static COVERAGE_RESTORE_CODE bool coverage_restore_draw(struct restore_row *r)
{
    const uint64_t combiner = RDPQ_COMBINER_TEX;
    const uint32_t right = (RESTORE_X + 1) << 16;
    const uint32_t bottom = (RESTORE_Y + 1) * 4;
    /* A left-major shaded/textured 0E triangle with constant S, T and W. */
    const uint32_t triangle[40] = {
        [0] = 0x0e800000 | bottom, [1] = (bottom << 16) | (RESTORE_Y * 4),
        [2] = right, [4] = (RESTORE_X << 16) + RESTORE_EDGE_INSET, [6] = right,
        [8] = 0x00ff00ff, [9] = 0x00ff00ff, [25] = 0x40000000,
    };
    const uint32_t mode[] = {
        0xe7000000, 0, 0xef882c3f, RESTORE_DRAW_MODE,
        0xfd100007, RESTORE_TEX, 0xf5100000, 0x07000000,
        0xe6000000, 0, 0xf3000000, 0x07007000, 0xe7000000, 0,
        0xf5100400, 0x00080200, 0xf2000000, 0x0001c000,
        0xfc000000 | ((combiner >> 32) & 0xffffff), (uint32_t)combiner,
    };
    uint32_t list[sizeof mode / 4 + sizeof triangle / 4 + 2];
    memcpy(list, mode, sizeof mode);
    memcpy(list + sizeof mode / 4, triangle, sizeof triangle);
    list[sizeof list / 4 - 2] = 0xe9000000;
    list[sizeof list / 4 - 1] = 0;
    r->command_hash = hash(list, sizeof list / 4);
    return coverage_restore_send(list, sizeof list, &r->consumer);
}

static COVERAGE_RESTORE_CODE bool coverage_restore_sp(struct restore_row *r, uint32_t destination)
{
    volatile uint32_t *const dmem = (void *)0xa4000000u;
    volatile uint32_t *const dma = (void *)0xa4040000u;
    dmem[0] = r->before[0];
    dmem[1] = r->before[1];
    fence();
    dma[0] = 0;
    dma[1] = destination;
    dma[3] = 7; /* One eight-byte row from halted SP DMEM to RDRAM. */
    fence();
    const uint32_t deadline = TICKS_READ() + TICKS_FROM_MS(10);
    do {
        r->sp_status = dma[4];
        r->sp_dram = dma[1];
        if ((r->sp_status & 0xd) == 1 && r->sp_dram == destination + 8)
            return dma[0] == 8 && !(*mi & 1u) &&
                   dmem[0] == r->before[0] && dmem[1] == r->before[1];
    } while ((int32_t)(TICKS_READ() - deadline) < 0);
    return false;
}

static COVERAGE_RESTORE_CODE void coverage_restore_store(struct restore_row *r,
                                                         volatile uint32_t *pair)
{
    const uint32_t word = r->before[1];
    switch (r->store) {
    case RESTORE_NONE:
        break;
    case RESTORE_SD: {
        const uint64_t value = (uint64_t)r->before[0] << 32 | word;
        __asm__ volatile("sd %0,0(%1)" :: "r"(value), "r"(pair) : "memory");
        break;
    }
    case RESTORE_SW:
        pair[1] = word;
        break;
    case RESTORE_SH:
        ((volatile uint16_t *)pair)[3] = word;
        break;
    case RESTORE_SB_HIGH:
        ((volatile uint8_t *)pair)[6] = word >> 8;
        break;
    case RESTORE_SB_LOW:
        ((volatile uint8_t *)pair)[7] = word;
        break;
    case RESTORE_CACHE: {
        uint32_t *const line = (void *)(uintptr_t)(0x80000000u | (PhysicalAddr(pair) & ~15u));
        data_cache_hit_invalidate(line, 16);
        ((volatile uint32_t *)line)[(PhysicalAddr(pair) & 15) / 4 + 1] = word;
        data_cache_hit_writeback_invalidate(line, 16);
        break;
    }
    case RESTORE_SP:
        if (!coverage_restore_sp(r, PhysicalAddr(pair)))
            r->errors |= BAD_DMA;
        break;
    }
    fence();
}

/* Both reciprocal visits agree on the full color halfword on the
 * original console. These are visible results, not hidden-bit values. */
static const uint16_t restore_color[RESTORE_SEEDS][RESTORE_STORES]
    __attribute__((section(".rodata.accu64.after_scopes.final.56.rdp_cpu_coverage_restore"))) = {
    {RESTORE_BLEND, RESTORE_REPLACE, RESTORE_REPLACE, RESTORE_REPLACE,
     RESTORE_BLEND, RESTORE_BLEND, RESTORE_REPLACE, RESTORE_REPLACE},
    {RESTORE_REPLACE, RESTORE_REPLACE, RESTORE_REPLACE, RESTORE_REPLACE,
     RESTORE_BLEND, RESTORE_REPLACE, RESTORE_REPLACE, RESTORE_REPLACE},
};

static COVERAGE_RESTORE_CODE bool coverage_restore_trial(struct restore_row *r)
{
    volatile uint16_t *const surface = UncachedAddr(footprint_surface(RESTORE_COLOR));
    volatile uint16_t *const color = surface + GUARDS;
    volatile uint32_t *const pair = (volatile uint32_t *)(color + RESTORE_PAIR);
    const unsigned pixels = RESTORE_WIDTH * RESTORE_HEIGHT;
    data_cache_hit_invalidate(footprint_surface(RESTORE_COLOR), (pixels + 2 * GUARDS) * 2);
    for (unsigned i = 0; i < GUARDS; ++i) {
        color[pixels + i] = GUARD;
        surface[i] = GUARD;
    }
    if (!coverage_restore_prime(r)) {
        r->errors |= BAD_DMA;
        return false;
    }
    for (unsigned i = 0; i < RESTORE_WORDS; ++i)
        r->before[i] = pair[i];
    coverage_restore_store(r, pair);
    if (r->errors & BAD_DMA)
        return false;
    for (unsigned i = 0; i < RESTORE_WORDS; ++i) {
        r->restored[i] = pair[i];
        if (r->before[i] != RESTORE_INITIAL * 0x10001u || r->restored[i] != r->before[i])
            r->errors |= BAD_RENDER;
    }
    if (!coverage_restore_draw(r)) {
        r->errors |= BAD_DMA;
        return false;
    }
    for (unsigned i = 0; i < RESTORE_WORDS; ++i)
        r->after[i] = pair[i];
    if ((uint16_t)r->after[1] != restore_color[r->seed][r->store])
        r->errors |= RESTORE_BAD_COVERAGE;
    for (unsigned i = 0; i < pixels; ++i)
        if (i != RESTORE_PIXEL && color[i] != RESTORE_INITIAL)
            r->errors |= BAD_RENDER;
    for (unsigned i = 0; i < GUARDS; ++i)
        if (color[pixels + i] != GUARD || surface[i] != GUARD)
            r->errors |= BAD_RENDER;
    return true;
}

static COVERAGE_RESTORE_CODE void raster_cpu_coverage_restore(struct accu_result *result)
{
    if (get_memory_size() != 0x800000 || get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    struct restore_packet *const p = &restore_report;
    memset(p, 0, sizeof *p);
    p->magic = RESTORE_MAGIC;
    p->version = 1;
    p->color = RESTORE_COLOR;
    p->texture = RESTORE_TEX;
    p->pixel = RESTORE_PIXEL;
    p->width = RESTORE_WIDTH;
    p->seed_mode = RESTORE_SEED_MODE;
    p->draw_mode = RESTORE_DRAW_MODE;
    p->seed_inset = RESTORE_SEED_INSET;
    p->edge_inset = RESTORE_EDGE_INSET;
    if (!quiet() || !accu_probe_quiet_ntsc_video()) {
        p->errors = BAD_SETUP;
        goto finished;
    }
    uint32_t *const tex = (void *)(uintptr_t)(0x80000000u | RESTORE_TEX);
    for (unsigned i = 0; i < 4; ++i)
        tex[i] = RESTORE_TEXEL * 0x10001u;
    data_cache_hit_writeback_invalidate(tex, 16);
    fence();
    for (unsigned visit = 0; visit < RESTORE_VISITS; ++visit) {
        for (unsigned i = 0; i < RESTORE_ARMS; ++i) {
            const unsigned index = visit ? RESTORE_ARMS - 1 - i : i;
            struct restore_row *const r = &p->runs[visit][index];
            r->sequence = visit * RESTORE_ARMS + i + 1;
            r->seed = index / RESTORE_STORES;
            r->store = index % RESTORE_STORES;
            const bool drawn = coverage_restore_trial(r);
            if (drawn && r->command_hash != p->runs[0][0].command_hash)
                r->errors |= BAD_PAIR;
            p->errors |= r->errors;
            ++p->completed;
            if (!drawn)
                goto finished;
        }
    }
finished:
    data_cache_hit_writeback(p, sizeof *p);
    accu_probe_capture(ACCU_RDP_SECOND_YIELD_PUBLICATION, p, sizeof *p);
    accu_exact(result, p->errors, 0);
}
