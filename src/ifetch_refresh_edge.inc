#define EDGE_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.90.ifetch_edge")))

enum {
    EDGE_MAGIC = 0x49524632, /* IRF2 */
    EDGE_ORIGIN = 0x560000, EDGE_HORIZONTAL = 0x006c02ec, EDGE_ANCHOR = 192,
    EDGE_SCAN_WORDS = 320 * 240 / 2, EDGE_DATA_WORD = 0x01400008,
};
enum { MODE_I_PASS, MODE_I_VISIBLE, MODE_I_INVERTED, MODE_D_PASS, MODE_D_INVERTED, MODE_COUNT };

struct edge_mode { uint32_t h, v, data; };
static const struct edge_mode edge_modes[MODE_COUNT]
    __attribute__((section(".rodata.accu64.after_scopes.final.90.ifetch_edge"))) = {
        [MODE_I_PASS] = {0, PASS_WINDOW, 0},
        [MODE_I_VISIBLE] = {EDGE_HORIZONTAL, PASS_WINDOW, 0},
        [MODE_I_INVERTED] = {0, CLOSED_WINDOW, 0},
        [MODE_D_PASS] = {0, PASS_WINDOW, 1},
        [MODE_D_INVERTED] = {0, CLOSED_WINDOW, 1},
    };

struct edge_row {
    struct sample clock;
    struct reading next_old, next_new;
    uint32_t sequence, previous_mode, previous_cold, h, v, error;
};

struct edge_report {
    uint32_t magic, version, ready, failed, tv, completed, count, stride, target, caller, data_code, data_target;
    uint32_t origin, width, control, anchor, line_count, scan_seed, ri_initial, ri_final;
    uint32_t quiet_begin, quiet_end, ai_control, phases_count;
    int32_t phases[PHASES];
    struct edge_row rows[PASSES][MODE_COUNT][PHASES][ARMS];
};

#define edge_packet (*(struct edge_report *)ACCU_SCRATCH(probe_packet))
struct edge_live {
    struct sample clock;
    struct reading next_old, next_new;
};
#define edge_state (*(struct edge_live *)ACCU_SCRATCH(ifetch_edge_live))
extern const uint32_t accu_ifetch_edge_image[], accu_ifetch_edge_end[];
extern const uint32_t accu_ifetch_edge_i_count[], accu_ifetch_edge_d_count[];
ACCU_SCRATCH_CHECK(ifetch_edge_code, 0x400, 32);
ACCU_SCRATCH_CHECK(ifetch_edge_live, sizeof(struct edge_live), 16);
ACCU_SCRATCH_BEFORE(ifetch_edge_code, ifetch_edge_live);
ACCU_SCRATCH_BEFORE(ifetch_edge_live, probe_packet);
_Static_assert(sizeof(struct edge_row) == 168 && offsetof(struct edge_report, rows) == 148 &&
               sizeof edge_packet + 64 <= ACCU_probe_packet_BYTES &&
               (TARGET + SLOT * 4) % 16 == 0 &&
               ((ACCU_SCRATCH_BASE + PRESS_LIVE_OFFSET) & 0x1fff) >= 64 &&
               ((ACCU_SCRATCH_BASE + PRESS_LIVE_OFFSET) & 0x1fff) + sizeof(struct edge_live) <= 0x2000 &&
               EDGE_ORIGIN >= ACCU_EXPANSION_FIXTURE_BASE &&
               EDGE_ORIGIN + EDGE_SCAN_WORDS * 4 < 0x7e0000,
               "IRF2 packet, installed code and fixed source");

static EDGE_CODE bool configure_edge_vi(const struct edge_mode *mode)
{
    const uint32_t timing[] = {
        CONTROL, EDGE_ORIGIN, 320, 1023, 0, 0x03e52239, 525, 3093, 0x0c150c15,
        0, CLOSED_WINDOW, 0x000e0204, 512, 1024,
    };
    vi[0] = 0;
    for (unsigned i = 1; i < 14; ++i)
        if (i != 4)
            vi[i] = timing[i];
    return accu_vi_start_scanout(CONTROL, mode->h, mode->v);
}

static EDGE_CODE unsigned edge_measure(struct edge_row *row, int32_t phase, unsigned cold, bool data)
{
    struct sample *const p = &row->clock;
    if (!anchor_line(p, EDGE_ANCHOR))
        return BAD_EDGE;
    p->deadline = p->anchor_hi + LINE_COUNT + phase - PRE_READ_LEAD;
    p->ri_before = *ri;
    if (!(p->ri_before & ENABLE))
        return BAD_REFRESH;
    const int32_t until = (int32_t)(p->deadline - TICKS_READ());
    if (until < 128 || until > 3500)
        return BAD_EDGE;
    edge_state = (struct edge_live){.clock = *p};
    void (*const measure)(uint32_t *, uint32_t *, unsigned, struct edge_live *) =
        (void *)(uintptr_t)ACCU_SCRATCH(ifetch_edge_code);
    uint32_t *const target = (void *)TARGET;
    measure(target, target + SLOT, (data ? 2 : 0) | cold, &edge_state);
    *p = edge_state.clock;
    row->next_old = edge_state.next_old;
    row->next_new = edge_state.next_new;
    const bool transition = row->next_new.hi &&
                            beam_line(row->next_new.value) == beam_line(row->next_old.value) + 2 &&
                            row->next_new.hi - row->next_old.lo < 256;
    p->ri_after = *ri;
    const uint32_t tag = data ? EDGE_DATA_WORD ^ 1 : (0x6100 | SLOT);
    unsigned errors = 0;
    if (!transition || p->anchor_hi - p->anchor_lo >= 256)
        errors |= BAD_EDGE;
    if (!(p->ri_after & ENABLE))
        errors |= BAD_REFRESH;
    if (p->tag != tag || p->end - p->begin == 0 || p->end - p->begin >= 512 ||
        p->length_before.value || p->length_after.value ||
        ((p->ai_before | p->ai_after) & 0xc0000000u))
        errors |= BAD_DEMAND;
    return errors;
}

static EDGE_CODE void edge_sweep(unsigned pass, unsigned mode_index,
                                unsigned *prior_mode, unsigned *prior_cold)
{
    const struct edge_mode *const mode = &edge_modes[mode_index];
    if (!configure_edge_vi(mode) || devices() || vi[0] != CONTROL ||
        vi[1] != EDGE_ORIGIN || vi[9] != mode->h || vi[10] != mode->v) {
        edge_packet.failed |= BAD_DEVICE;
        return;
    }
    for (unsigned i = 0; i < PHASES && !edge_packet.failed; ++i) {
        const unsigned n = pass & 1 ? PHASES - 1 - i : i;
        for (unsigned j = 0; j < ARMS; ++j) {
            const unsigned cold = j ^ ((n + pass) & 1);
            struct edge_row *const row = &edge_packet.rows[pass][mode_index][n][cold];
            row->sequence = ++edge_packet.completed;
            row->previous_mode = *prior_mode;
            row->previous_cold = *prior_cold;
            row->h = vi[9];
            row->v = vi[10];
            row->error = edge_measure(row, phases[n], cold, mode->data);
            if (row->h != mode->h || row->v != mode->v)
                row->error |= BAD_DEVICE;
            edge_packet.failed |= row->error;
            *prior_mode = mode_index;
            *prior_cold = cold;
            if (row->error)
                return;
        }
    }
}

static EDGE_CODE void edge_test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_ai_video(result))
        return;
    struct edge_report *const r = &edge_packet;
    memset(r, 0, sizeof *r);
    r->magic = EDGE_MAGIC;
    r->version = 1;
    r->tv = get_tv_type();
    r->count = PASSES * MODE_COUNT * PHASES * ARMS;
    r->stride = sizeof(struct edge_row);
    r->target = TARGET;
    const uintptr_t sampler = (uintptr_t)ACCU_SCRATCH(ifetch_edge_code);
    const uintptr_t image = (uintptr_t)accu_ifetch_edge_image;
    r->caller = sampler + (uintptr_t)accu_ifetch_edge_i_count - image;
    r->data_code = sampler + (uintptr_t)accu_ifetch_edge_d_count - image;
    r->data_target = TARGET + SLOT * 4;
    r->origin = EDGE_ORIGIN;
    r->width = 320;
    r->control = CONTROL;
    r->anchor = EDGE_ANCHOR;
    r->line_count = LINE_COUNT;
    r->scan_seed = 0x39cf39cf;
    r->ri_initial = *ri;
    r->phases_count = PHASES;
    memcpy(r->phases, phases, sizeof phases);
    if (!(r->ri_initial & ENABLE) || devices()) {
        r->failed = BAD_DEVICE;
        goto export;
    }
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    previous_handler = register_exception_handler(fault);
    accu_on_cleanup(restore);
    ai[2] = 1;
    ai[3] = 0;
    ai[4] = DAC_RATE;
    ai[5] = 15;
    sync_bus();
    r->ai_control = ai[2];
    data_cache_hit_writeback_invalidate((void *)(TARGET - LINE_BYTES), 3 * LINE_BYTES);
    prepare();
    uint32_t *const scan = (void *)(0x80000000u | EDGE_ORIGIN);
    for (unsigned i = 0; i < EDGE_SCAN_WORDS; ++i)
        scan[i] = r->scan_seed;
    data_cache_hit_writeback(scan, EDGE_SCAN_WORDS * 4);
    const size_t bytes = (uintptr_t)accu_ifetch_edge_end - image;
    if (bytes > ACCU_ifetch_edge_code_BYTES) {
        r->failed = BAD_GEOMETRY;
        goto export;
    }
    accu_install_code(ACCU_SCRATCH(ifetch_edge_code), accu_ifetch_edge_image, bytes);
    r->quiet_begin = devices();
    unsigned prior_mode = UINT32_MAX, prior_cold = UINT32_MAX;
    for (unsigned pass = 0; pass < PASSES && !r->failed; ++pass)
        for (unsigned i = 0; i < MODE_COUNT && !r->failed; ++i)
            edge_sweep(pass, pass & 1 ? MODE_COUNT - 1 - i : i, &prior_mode, &prior_cold);
    r->quiet_end = devices();
    if (r->quiet_begin || r->quiet_end ||
        *(volatile const uint32_t *)UncachedAddr((void *)(uintptr_t)r->data_target) != EDGE_DATA_WORD)
        r->failed |= BAD_DEVICE;
export:
    r->ri_final = *ri;
    if (!(r->ri_final & ENABLE))
        r->failed |= BAD_REFRESH;
    r->ready = 1;
    data_cache_hit_writeback(r, sizeof *r);
    accu_probe_capture(ACCU_IFETCH_REFRESH, r, sizeof *r);
    accu_exact(result, r->failed, 0);
}

#undef EDGE_CODE
