/* FRT1 keeps the TRF1 opening and masked control path. Each destination
   instruction can publish Count without entering an exception vector. */
enum {
    FRT_HOT_ID = 4195, FRT_IMEM_ID = 4196, FRT_DMEM_ID = 4197, FRT_DRAM_ID = 4198,
    FRT_MAGIC = 0x46525431, /* FRT1 */
    FRT_PATTERNS = 7, FRT_COMPACT = 5,
    FRT_COMPARE_LEAD = 512,
    FRT_MFC0_T3_COUNT = 0x400b4800, FRT_BRANCH = 0x10000000u,
    FRT_JUMP_OFFSET = UTR_STREAM_OFFSET + UTRD_BODY_WORDS * 4,
    FRT_MARKERS = (1 << (UTRD_BODY_WORDS + 1)) - 1,
};

struct fetch_live {
    struct redirect_live redirect;
    uint32_t tap[UTRD_TARGET_WORDS];
};

extern const uint32_t utrg_image[];
#define FETCH_LIVE (*(struct fetch_live *)UTR_LIVE)
_Static_assert(offsetof(struct fetch_live, tap) == UTRG_TAPS &&
               sizeof FETCH_LIVE <= ACCU_cache_pressure_live_BYTES &&
               offsetof(struct redirect_packet, fetch) == 96 &&
               sizeof(struct fetch_row) == 160, "FRT1 sampler and packet layout");

static const uint8_t fetch_taps[] = {0, 1, 2, 4, 8, 5, 10};

static void fetch_finish(struct accu_result *result)
{
    const struct redirect_packet *const p = &REDIRECT_PACKET;
    if (result->kind != ACCU_FAULT)
        accu_exact(result, p->flags | (p->count == p->expected ? 0 : BAD_SETUP), 0);
    accu_probe_capture(p->id, p, offsetof(struct redirect_packet, fetch) + p->count * sizeof p->fetch[0]);
}

static bool fetch_install(const struct redirect_packet *p, unsigned route, unsigned pattern, bool direct)
{
    uint32_t words[TRF_TARGET_WORDS] = {0};
    memcpy(words + UTRD_TARGET_WORDS,
           utrg_image + UTRD_TARGET_OFFSET / 4 + UTRD_TARGET_WORDS, 2 * sizeof *words);
    for (unsigned i = 0; i < UTRD_TARGET_WORDS; ++i)
        if (fetch_taps[pattern] & (1u << i))
            words[i] = FRT_MFC0_T3_COUNT + (i << 16);

    if (route == TRF_HOT) {
        const uint32_t jump = direct ? FRT_BRANCH | ((UTRD_TARGET_OFFSET - FRT_JUMP_OFFSET - 4) / 4) :
                                       utrg_image[FRT_JUMP_OFFSET / 4];
        /* The direct control changes only the fixed hot JR word. A
           relative transfer stays within the caller's address segment. */
        accu_install_code((void *)(UTR_CODE + FRT_JUMP_OFFSET), &jump, sizeof jump);
    }
    return first_write_target(p->target, words, route == TRF_IMEM || route == TRF_DMEM);
}

static unsigned fetch_period(unsigned route)
{
    return route == TRF_HOT ? 1 : route == TRF_RDRAM ? 33 : 30;
}

static unsigned fetch_inspect(const struct redirect_packet *p, struct fetch_row *r, unsigned route)
{
    const struct sample *const s = &r->time;
    unsigned flags = redirect_opening(p, s, r->phase, FRT_COMPARE_LEAD, &r->clocks, route == TRF_RDRAM);

    const unsigned even = (FRT_MARKERS & EVEN_BITS) | (r->lead == 2 ? TRF_EXTRA_EVEN : 0);
    const unsigned odd = (FRT_MARKERS & ODD_BITS) | (r->lead ? TRF_EXTRA_ODD : 0);
    if (s->done != 1 || s->hit || s->final_status != (p->status & ~STATUS_IM_IE) ||
        ((s->final_cause | s->ack_cause) & UTR_IP7))
        flags |= BAD_FRAME;
    if (s->final_work[0] != even || s->final_work[1] != odd)
        flags |= BAD_RESUME;

    /* The matched NOP body and both tap shapes have the same closing
       clock. The stamps count back from that calibrated clock, with
       three clocks from word 3 to the hot closing tap. The opening
       phase check above fixes which Count half digitizes each sample. */
    const unsigned end = first_clocks(route, r->phase + r->lead).exit + r->lead;
    if (r->clocks != end)
        flags |= BAD_CONTROL_CLOCK;
    const unsigned period = fetch_period(route);
    for (unsigned i = 0; i < UTRD_TARGET_WORDS; ++i) {
        if (fetch_taps[r->pattern] & (1u << i)) {
            const unsigned clock = end - 3 - (UTRD_TARGET_WORDS - 1 - i) * period;
            if (r->tap[i] - s->open[2] != (clock + (r->phase & 1)) / 2)
                flags |= BAD_ENTRY_CLOCK;
        } else if (r->tap[i] != (s->goal ^ UTRG_POISON_BIT)) {
            flags |= BAD_ENTRY_CLOCK;
        }
    }
    return flags;
}

static void fetch_run(struct accu_result *result, unsigned route, unsigned id)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    struct redirect_packet *const p = &REDIRECT_PACKET;
    memset(p, 0, offsetof(struct redirect_packet, fetch));
    p->magic = FRT_MAGIC;
    p->version = 1;
    p->id = id;
    p->profile = accu_test_argument();
    const bool paused = route == TRF_RDRAM;
    const unsigned patterns = p->profile ? FRT_PATTERNS : FRT_COMPACT;
    const unsigned leads = p->profile ? TRF_LEADS : 1;
    const unsigned per_transfer = patterns * leads * PHASES;
    p->expected = per_transfer * (route == TRF_HOT && p->profile ? 2 : 1);
    p->source = UTR_CODE + UTR_STREAM_OFFSET;
    p->target = route == TRF_IMEM ? UTRD_SP_TARGET : route == TRF_DMEM ? TRF_DMEM_TARGET :
                (UTR_CODE + UTRD_TARGET_OFFSET) | (paused ? 0x20000000u : 0);
    first_dmem_installed = false;
    if (!redirect_prepare(result, p, utrg_image, route == TRF_IMEM, paused, first_cleanup))
        return;
    accu_after_cleanup(fetch_finish);

    if (route == TRF_DMEM) {
        const volatile uint32_t *const target = (void *)p->target;
        for (unsigned i = 0; i < TRF_TARGET_WORDS; ++i)
            first_dmem_saved[i] = target[i];
        first_dmem_installed = true;
    }

    void (*const worker)(struct fetch_live *, uint32_t, uintptr_t, unsigned) = (void *)UTR_CODE;
    unsigned installed = p->expected;
    for (unsigned i = 0; i < p->expected; ++i) {
        const unsigned index = p->profile == 2 ? p->expected - 1 - i : i;
        const unsigned phase = index % PHASES;
        const unsigned pattern = index / (PHASES * leads) % patterns;
        const bool direct = index >= per_transfer;
        const unsigned key = pattern + (direct ? FRT_PATTERNS : 0);
        if (key != installed && !fetch_install(p, route, pattern, direct)) {
            p->flags |= BAD_SETUP;
            break;
        }
        installed = key;
        struct fetch_row *const r = &p->fetch[p->count++];
        *r = (struct fetch_row){.phase = phase, .pattern = pattern, .direct = direct,
                               .lead = p->profile ? index / PHASES % leads : phase % TRF_LEADS};
        REDIRECT_LIVE.target = p->target;
        LIVE.origin = p->origin;
        LIVE.ticks = FRT_COMPARE_LEAD;
        memset(&LIVE.sample, 0, sizeof LIVE.sample);
        memset(FETCH_LIVE.tap, 0, sizeof FETCH_LIVE.tap);
        if (paused) {
            struct accu_refresh_edge edge;
            if (!accu_refresh_rising_window(result, false, &edge)) {
                p->flags |= BAD_SETUP;
                break;
            }
            LIVE.sample.bank[0] = edge.lower;
            LIVE.sample.bank[1] = edge.upper;
        }
        const unsigned control = phase | UTR_MASKED | (p->profile == 2 ? UTR_LATE_BANK : 0) |
                                 (paused ? UTR_PAUSED : 0);
        worker(&FETCH_LIVE, p->status & ~STATUS_IM_IE, p->source - 4 * r->lead, control);
        const bool resumed = !paused || accu_refresh_resume(result);
        r->time = LIVE.sample;
        memcpy(r->tap, FETCH_LIVE.tap, sizeof r->tap);
        r->flags = fetch_inspect(p, r, route);
        p->flags |= r->flags;
        if (!resumed) {
            p->flags |= BAD_RESTORE;
            break;
        }
    }
}

static void fetch_hot(struct accu_result *r) { fetch_run(r, TRF_HOT, FRT_HOT_ID); }
static void fetch_imem(struct accu_result *r) { fetch_run(r, TRF_IMEM, FRT_IMEM_ID); }
static void fetch_dmem(struct accu_result *r) { fetch_run(r, TRF_DMEM, FRT_DMEM_ID); }
static void fetch_dram(struct accu_result *r) { fetch_run(r, TRF_RDRAM, FRT_DRAM_ID); }

static const struct accu_parameter_range fetch_ranges[] = {{1, 2, 1, "Expanded forward or reverse target taps"}};
static const struct accu_parameters fetch_params = {.ranges = fetch_ranges, .range_count = 1};
const struct accu_test_meta accu_meta_4195 = {.parameters = &fetch_params};

ACCU_TEST_TABLE(accu_first_fetch_tests) = {
    {FRT_HOT_ID, "cpu.fetch.first-hot", fetch_hot,
     .flags = ACCU_TEST_RCP_PHASE_ENTRY | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_4195},
    {FRT_IMEM_ID, "cpu.fetch.first-imem", fetch_imem,
     .flags = ACCU_TEST_RCP_PHASE_ENTRY | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_4195},
    {FRT_DMEM_ID, "cpu.fetch.first-dmem", fetch_dmem,
     .flags = ACCU_TEST_RCP_PHASE_ENTRY | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_4195},
    {FRT_DRAM_ID, "cpu.fetch.first-uncached-dram", fetch_dram,
     .flags = ACCU_TEST_RCP_PHASE_ENTRY | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_4195},
    {0},
};
