#define FILL_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.85.isolated_fill")))

enum {
    FILL_MAGIC = 0x49465231, /* IFR1 */
    FILL_HIT = 0, FILL_I, FILL_CLEAN, FILL_DIRTY, FILL_MODES,
    FILL_SCHEDULES = 5, FILL_ARMS = FILL_SCHEDULES * FILL_MODES * 2 * 2,
    FILL_BAD_TAG = 0x1000, FILL_BAD_BACKING = 0x2000,
};

struct fill_schedule { uint32_t age, count, step; };
static const struct fill_schedule fill_schedules[FILL_SCHEDULES]
    __attribute__((section(".rodata.accu64.after_scopes.final.85.isolated_fill"))) = {
    {IF_FIRST_AGE, 1, 0}, {IF_SECOND_AGE, 1, 0}, {IF_THIRD_AGE, 1, 0},
    {IF_FIRST_AGE, 2, 0}, {IF_FIRST_AGE, IF_SLOTS, IF_SPARSE_STEP},
};

struct fill_cut {
    uint32_t gate, current_lo, current, current_hi, mi_lo, mi, mi_hi, beam, status, close;
};
struct fill_edge {
    uint32_t prior_lo, prior_value, prior_hi, first_lo, first_value, first_hi, beam, close;
};
struct fill_slot {
    uint32_t gate, open, close, data, pre_i, pre_d, post_i, post_d, backing;
    uint32_t beam_lo, beam, beam_hi;
};
struct fill_sample {
    uint32_t start, end, draw, age, count, step, i, d, seed_i, seed_d, dirty, reserved;
    uint32_t previous, beam, edge_lo, edge_hi, offer_lo, offer_hi, done, reserved2;
    struct fill_cut cuts[IF_CUTS];
    struct fill_edge terminal, irq;
    uint32_t saved_lo, saved_hi;
    struct fill_slot slots[IF_SLOTS];
};
struct fill_row {
    uint32_t visit, schedule, mode, region, draw, errors, command_hash, command_bytes;
    uint32_t color_hash, depth_hash, pixels, guards, ri_before, ri_after, sp_before, sp_after;
    uint32_t dpc_start, dpc_end, dpc_current, dpc_status, pending, ack, vi_control, vi_origin;
    uint32_t vi_width, h_start, v_start;
    struct fill_sample sample;
};
enum {
    FILL_ROW_BYTES = offsetof(struct fill_row, sample.slots),
    FILL_PACKET_BODY = IF_VISITS * (FILL_ARMS * FILL_ROW_BYTES +
                        (FILL_ARMS / FILL_SCHEDULES) * (1 + 1 + 1 + 2 + IF_SLOTS) * IF_SLOT_BYTES),
};
struct fill_packet {
    uint32_t magic, version, completed, errors, count, stride, list, color, depth, texture, scan;
    uint32_t sampler, live, launch, phase, poll, step, near_base, far_base, slots;
    uint8_t rows[FILL_PACKET_BODY];
};
#define fill_report (*(struct fill_packet *)ACCU_SCRATCH(probe_packet))
#define fill_live (*(struct fill_sample *)ACCU_SCRATCH(isolated_fill_live))

extern const uint32_t accu_rdp_isolated_fill_image[];

ACCU_SCRATCH_CHECK(isolated_fill_live, IF_LIVE_BYTES, 16);
ACCU_SCRATCH_BEFORE(cache_pressure_code, isolated_fill_live);
ACCU_SCRATCH_BEFORE(isolated_fill_live, probe_packet);
_Static_assert(IF_CODE_BYTES <= ACCU_cache_pressure_code_BYTES &&
               sizeof(struct fill_sample) == IF_LIVE_BYTES && sizeof(struct fill_slot) == IF_SLOT_BYTES &&
               sizeof(struct fill_cut) == IF_CUT_BYTES &&
               offsetof(struct fill_sample, previous) == IF_EDGE &&
               offsetof(struct fill_sample, offer_lo) == IF_OFFER &&
               offsetof(struct fill_sample, cuts) == IF_CUT &&
               offsetof(struct fill_sample, terminal) == IF_CURRENT &&
               offsetof(struct fill_sample, irq) == IF_IRQ &&
               offsetof(struct fill_sample, saved_lo) == IF_SAVE_LO &&
               offsetof(struct fill_sample, slots) == IF_SLOT,
               "IFR1 sampler and shared scratch placement");
_Static_assert(offsetof(struct fill_packet, rows) == 80 && FILL_ROW_BYTES == 460 &&
               sizeof fill_report + 64 <= ACCU_probe_packet_BYTES,
               "IFR1 packet layout");
_Static_assert(IF_D_ALIAS == PRESS_D_ALIAS &&
               PRESS_D_LINE + PRESS_D_ALIAS + IF_SLOTS * 16 < 0x5000 &&
               PRESS_I_ALIAS + IF_SLOTS * 32 < PRESS_D_LINE + PRESS_D_ALIAS &&
               ((ACCU_SCRATCH_BASE + PRESS_CODE_OFFSET) & 0x3fff) >= IF_SLOTS * 32 &&
               ((ACCU_SCRATCH_BASE + IF_LIVE_OFFSET) & 0x1fff) + IF_LIVE_BYTES <=
                   ((PRESS_CPU + PRESS_D_LINE) & 0x1fff),
               "IFR1 independent I, D, sampler and live indices");

static inline __attribute__((always_inline)) void fill_seed_targets(uint32_t base, unsigned count,
                                                                    const uint32_t *target)
{
    const uint32_t data = base + PRESS_D_LINE;
    uint32_t *const primary = pressure_ram(data), *const alias = pressure_ram(data + IF_D_ALIAS);
    data_cache_hit_writeback_invalidate(primary, count * 16);
    data_cache_hit_writeback_invalidate(alias, count * 16);
    volatile uint32_t *const v = UncachedAddr(primary), *const w = UncachedAddr(alias);
    for (unsigned i = 0; i < count; ++i) {
        accu_install_code(pressure_ram(base + 32 * i), target, 32);
        accu_install_code(pressure_ram(base + PRESS_I_ALIAS + 32 * i), target, 32);
        v[4 * i] = PRESS_DATA + i;
        w[4 * i] = ~PRESS_DATA - i;
        v[4 * i + 1] = w[4 * i + 1] = PRESS_BACKING;
        v[4 * i + 2] = w[4 * i + 2] = PRESS_D_GUARD_0;
        v[4 * i + 3] = w[4 * i + 3] = PRESS_D_GUARD_1;
    }
    fence();
}

static FILL_CODE void fill_seed(uint32_t base, unsigned count)
{
    fill_seed_targets(base, count, accu_cache_pressure_target);
}

static FILL_CODE void fill_validate_cpu(struct fill_row *r)
{
    const struct fill_sample *const sample = &r->sample;
    if (sample->done != sample->count) {
        r->errors |= BAD_DMA;
        return;
    }
    uint32_t due = sample->offer_hi + sample->age;
    for (unsigned i = 0; i < sample->count; ++i) {
        const struct fill_slot *const s = &sample->slots[i];
        const uint32_t i_pre = PhysicalAddr((void *)(uintptr_t)(sample->seed_i + i * 32));
        const uint32_t d_pre = PhysicalAddr((void *)(uintptr_t)(sample->seed_d + i * 16));
        const uint32_t i_post = PhysicalAddr((void *)(uintptr_t)(sample->i + i * 32));
        const uint32_t d_post = PhysicalAddr((void *)(uintptr_t)(sample->d + i * 16));
        if ((s->pre_i & 0xffffffc0) != ((i_pre >> 4 & 0xffffff00) | 0x80) ||
            (s->post_i & 0xffffffc0) != ((i_post >> 4 & 0xffffff00) | 0x80) ||
            (s->pre_d & 0xffffffc0) != ((d_pre >> 4 & 0xffffff00) | 0xc0) ||
            (s->post_d & 0xffffffc0) != ((d_post >> 4 & 0xffffff00) | 0xc0))
            r->errors |= FILL_BAD_TAG;

        const volatile uint32_t *const d = UncachedAddr(pressure_ram(d_post));
        const volatile uint32_t *const victim = UncachedAddr(pressure_ram(d_post + IF_D_ALIAS));
        const uint32_t published = r->mode == FILL_DIRTY ? IF_MARK : PRESS_BACKING;
        if (s->data != ((PRESS_DATA + i) ^ IF_DEP) || s->backing != published || victim[1] != published ||
            d[0] != PRESS_DATA + i || d[1] != PRESS_BACKING || victim[0] != ~PRESS_DATA - i ||
            d[2] != PRESS_D_GUARD_0 || d[3] != PRESS_D_GUARD_1 ||
            victim[2] != PRESS_D_GUARD_0 || victim[3] != PRESS_D_GUARD_1)
            r->errors |= FILL_BAD_BACKING;
        if (s->gate != due || s->open - due > 32 || s->close - s->open > 512)
            r->errors |= BAD_PHASE;
        if (sample->step && (s->beam_lo - (due - IF_BEAM_LEAD) > 32 || s->beam_hi - s->beam_lo > 128))
            r->errors |= BAD_PHASE;
        due = sample->step ? due + sample->step : s->close + IF_SHORT_GAP;
    }
}

static FILL_CODE void fill_trial(struct fill_row *r)
{
    const struct fill_schedule *const setup = &fill_schedules[r->schedule];
    struct pressure_row surface = {.shape = r->draw ? PRESS_WIDE : PRESS_NOP};
    if (!quiet() || !pressure_prime(false)) {
        r->errors |= BAD_SETUP;
        return;
    }
    pressure_list(&surface);
    r->command_hash = surface.command_hash;
    r->command_bytes = surface.command_bytes;
    const uint32_t base = PRESS_CPU + r->region * PRESS_REGION;
    const uint32_t i = (uintptr_t)pressure_ram(base), d = (uintptr_t)pressure_ram(base + PRESS_D_LINE);
    fill_seed(base, setup->count);
    fill_live = (struct fill_sample){
        .start = PRESS_COMMAND, .end = PRESS_COMMAND + r->command_bytes,
        .draw = r->draw, .age = setup->age, .count = setup->count, .step = setup->step,
        .i = i, .d = d, .seed_i = i + (r->mode == FILL_I ? PRESS_I_ALIAS : 0),
        .seed_d = d + (r->mode >= FILL_CLEAN ? IF_D_ALIAS : 0), .dirty = r->mode == FILL_DIRTY,
    };
    r->ri_before = *(const volatile uint32_t *)FOOTPRINT_RI;
    r->sp_before = *sp;
    ((void (*)(struct fill_sample *))(uintptr_t)ACCU_SCRATCH(cache_pressure_code))(&fill_live);
    r->sample = fill_live;
    const struct fill_sample *const s = &r->sample;
    if (!s->offer_hi || (s->previous & 0x3fe) != PRESS_BEAM - 2 || (s->beam & 0x3fe) != PRESS_BEAM ||
        s->edge_hi - s->edge_lo >= 128 || s->offer_lo - s->edge_hi < PRESS_LAUNCH ||
        s->offer_lo - s->edge_hi >= PRESS_LAUNCH + 32 || s->offer_hi - s->offer_lo >= 64)
        r->errors |= BAD_PHASE;
    const struct fill_cut *const pre = &s->cuts[2];
    const struct fill_cut *const post = &s->cuts[3];
    if (r->draw) {
        if (pre->current >= s->end || pre->mi & MI_DP || post->current >= s->end || post->mi & MI_DP)
            r->errors |= BAD_ACCEPTANCE;
        if (s->terminal.first_value != s->end || !(s->irq.first_value & MI_DP))
            r->errors |= BAD_IRQ;
    } else if (pre->current != s->end || !(pre->mi & MI_DP)) {
        r->errors |= BAD_ACCEPTANCE;
    }
    for (unsigned j = 0; j < IF_CUTS; ++j) {
        const struct fill_cut *const cut = &s->cuts[j];
        if (cut->current < s->start || cut->current > s->end || cut->current & 7 ||
            cut->current_hi - cut->current_lo > 128 || cut->mi_hi - cut->mi_lo > 128 ||
            cut->current_lo - cut->gate > 32 ||
            (j && cut->current < s->cuts[j - 1].current))
            r->errors |= BAD_DMA;
    }
    if (!accu_rdp_wait_dp()) {
        r->errors |= BAD_IRQ;
        return;
    }
    r->dpc_start = dp[0];
    r->dpc_end = dp[1];
    r->dpc_current = dp[2];
    r->dpc_status = dp[3];
    r->pending = *mi;
    *mi_mode = 0x800;
    fence();
    r->ack = *mi;
    r->ri_after = *(const volatile uint32_t *)FOOTPRINT_RI;
    r->sp_after = *sp;
    r->vi_control = vi[0];
    r->vi_origin = vi[1];
    r->vi_width = vi[2];
    r->h_start = vi[9];
    r->v_start = vi[10];
    if (r->dpc_start != s->start || r->dpc_end != s->end || r->dpc_current != s->end ||
        r->dpc_status & DPC_IDLE_MASK || !(r->pending & MI_DP) || r->ack & MI_DP || !quiet() ||
        r->vi_control != VI_CONTROL || r->vi_origin != PRESS_SCAN || r->vi_width != PRESS_WIDTH ||
        r->h_start != H_OPEN || r->v_start != V_WINDOW)
        r->errors |= BAD_ORDER;
    fill_validate_cpu(r);
    pressure_check_surface(&surface);
    r->color_hash = surface.color_hash;
    r->depth_hash = surface.depth_hash;
    r->pixels = surface.color_touched;
    r->guards = surface.guards;
    r->errors |= surface.errors;
}

static FILL_CODE void raster_isolated_fill(struct accu_result *result)
{
    if (!accu_probe_claim_rdp_video(result))
        return;
    struct fill_packet *const p = &fill_report;
    memset(p, 0, sizeof *p);
    p->magic = FILL_MAGIC;
    p->version = 1;
    p->count = IF_VISITS * FILL_ARMS;
    p->stride = FILL_ROW_BYTES;
    p->list = PRESS_COMMAND;
    p->color = PRESS_COLOR;
    p->depth = PRESS_DEPTH;
    p->texture = PRESS_TEXTURE;
    p->scan = PRESS_SCAN;
    p->sampler = PhysicalAddr(ACCU_SCRATCH(cache_pressure_code));
    p->live = PhysicalAddr(ACCU_SCRATCH(isolated_fill_live));
    p->launch = PRESS_LAUNCH;
    p->phase = PRESS_BEAM;
    p->poll = IF_POLL_AGE;
    p->step = IF_POLL_STEP;
    p->near_base = PRESS_CPU;
    p->far_base = PRESS_CPU + PRESS_REGION;
    p->slots = IF_SLOTS;
    uint8_t *write = p->rows;
    uint32_t baseline[2][5] = {0};
    const uint32_t status = C0_STATUS();
    C0_WRITE_STATUS(status & ~1u);
    uint32_t *const tex = pressure_ram(PRESS_TEXTURE);
    uint32_t *const scan = pressure_ram(PRESS_SCAN);
    for (unsigned i = 0; i < 16; ++i)
        tex[i] = 0xd687d687;
    for (unsigned i = 0; i < PRESS_PIXELS / 2; ++i)
        scan[i] = 0x39cf39cf;
    data_cache_hit_writeback(tex, 64);
    data_cache_hit_writeback(scan, PRESS_PIXELS * 2);
    fence();
    if (!texture_scanout_video(PRESS_SCAN, H_OPEN)) {
        p->errors = BAD_SETUP;
        goto done;
    }
    accu_install_code(ACCU_SCRATCH(cache_pressure_code), accu_rdp_isolated_fill_image, IF_CODE_BYTES);
    for (unsigned visit = 0; visit < IF_VISITS; ++visit) {
        for (unsigned j = 0; j < FILL_ARMS; ++j) {
            const unsigned index = visit ? FILL_ARMS - 1 - j : j;
            struct fill_row row = {
                .visit = visit, .mode = index % FILL_MODES, .draw = index / FILL_MODES % 2,
                .region = index / (2 * FILL_MODES) % 2, .schedule = index / (4 * FILL_MODES),
            };
            fill_trial(&row);
            const uint32_t signature[] = {row.command_hash, row.command_bytes, row.color_hash,
                                          row.depth_hash, row.pixels};
            if (index == row.draw * FILL_MODES && !visit)
                memcpy(baseline[row.draw], signature, sizeof signature);
            else if (memcmp(baseline[row.draw], signature, sizeof signature))
                row.errors |= BAD_PAIR;
            const unsigned count = fill_schedules[row.schedule].count;
            const size_t bytes = FILL_ROW_BYTES + count * sizeof(struct fill_slot);
            memcpy(write, &row, bytes);
            write += bytes;
            ++p->completed;
            p->errors |= row.errors;
            if (row.errors & (BAD_SETUP | BAD_IRQ))
                goto done;
        }
    }
done:
    C0_WRITE_STATUS(status);
    accu_probe_capture(ACCU_RDP_SECOND_YIELD_PUBLICATION, p,
                       write - (uint8_t *)p);
    accu_exact(result, p->errors, 0);
}

#undef FILL_CODE
