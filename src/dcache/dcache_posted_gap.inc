#include "rdp/rdp_test.h"

#define DPG_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.146.dcache_posted_gap")))
#define DPG_DATA __attribute__((section(".rodata.accu64.after_scopes.final.146.dcache_posted_gap")))

enum { DPG_FULL = 1, DPG_MAGIC = 0x44504731, /* DPG1 */
       DPG_BAD_GAP = 256, DPG_BAD_PRIME = 512 };

struct dpg_case {
    uint8_t gap, settle;
    uint8_t nop, posted;
    int8_t nop_phase2;
};
/* Successor clocks on the original console. The last column applies
   at DPC-relative phases 2 and 5. At the drained cut both arms have
   the same phase correction. */
static const struct dpg_case dpg_cases[] DPG_DATA = {
    { 0,          0, 59, 108, -1},
    { 4,          0, 55, 104, -1},
    {12,          0, 50,  96, -1},
    {16,          0, 50,  92,  0},
    {18,          0, 50,  90, -1},
    {20,          0, 49,  88,  1},
    {24,          0, 50,  84, -1},
    {40,          0, 50,  68,  0},
    {64,          0, 50,  50,  0},
    { 0, DPG_SETTLE, 50,  86,  0},
    {18, DPG_SETTLE, 50,  68,  0},
    {64, DPG_SETTLE, 49,  49,  1},
};
enum {
    DPG_CASES = sizeof dpg_cases / sizeof *dpg_cases,
    DPG_PASS_ROWS = DPG_CASES * 2 * DPA_PHASES, DPG_ROWS = VISITS * DPG_PASS_ROWS,
};

struct dpg_row {
    struct dpa_row sample;
    uint32_t gap, settle, offer[2], prime[3];
};
struct dpg_packet {
    uint32_t magic, version, stride, expected, complete, flags, origin, elapsed;
    uint32_t code, predecessor, posts, successor, target, victim, sink, age;
    uint32_t video[VI_REGS];
    struct dpg_row rows[DPG_ROWS];
};
#define DPG_PACKET (*(struct dpg_packet *)ACCU_SCRATCH(probe_packet))

_Static_assert(sizeof(struct dpg_row) == 220 && offsetof(struct dpg_packet, rows) == 120 &&
               sizeof DPG_PACKET <= ACCU_probe_packet_BYTES && DPG_IMAGE_BYTES <= ACCU_cache_probe_arena_BYTES,
               "DPG1 fixed worker and packet layout");

extern const uint32_t dpg_image[], dpg_predecessor[], dpg_posts[], dpg_offer[], dpg_successor[];

DPG_CODE static void dpg_install(uint32_t *code, bool posted)
{
    uint32_t image[DPG_IMAGE_BYTES / 4];
    memcpy(image, dpg_image, sizeof image);
    if (posted)
        memcpy(image + (dpg_posts - dpg_image), dpa_stores, 3 * sizeof *image);
    accu_install_code(code, image, sizeof image);
}

DPG_CODE static void dpg_capture(struct accu_result *result)
{
    (void)result;
    struct dpg_packet *const p = &DPG_PACKET;
    p->elapsed = TICKS_READ() - p->elapsed;
    accu_probe_capture(DPA_ID, p, offsetof(struct dpg_packet, rows) + p->complete * sizeof p->rows[0]);
}

DPG_CODE static bool dpg_visit(struct dpg_row *r, uint32_t *code, const struct dpg_packet *p)
{
    struct dpa_preparation prep = {
        .post_entry = (uintptr_t)(code + (dpg_posts - dpg_image) - r->settle),
        .gap_entry = (uintptr_t)(code + (dpg_offer - dpg_image) - r->gap),
        .origin = p->origin,
    };
    struct dpa_row *const s = &r->sample;
    const bool ran = dpa_visit_prepared(s, code, p->video[0], p->video[1], p->target + 16, p->sink, &prep);
    memcpy(r->offer, prep.offer, sizeof r->offer);
    memcpy(r->prime, prep.trace, sizeof r->prime);

    /* Adjacent Count reads resolve the half at the close and at the
       successor offer. Exclude both Count reads and the hot runway from
       the successor latency by starting at the last pre-SW stamp. */
    const uint32_t *const c = s->work.stamp;
    const unsigned half = r->offer[1] - r->offer[0];
    const unsigned close_half = c[6] - c[5];
    if (half > 1 || 2 * (r->offer[0] - c[5]) + half - close_half != 4 + r->gap ||
        s->cycles[DPA_ADMISSION] < r->settle + 6)
        s->flags |= DPG_BAD_GAP;
    else {
        s->cycles[DPA_ADMISSION] -= r->settle;
        s->cycles[DPA_SUCCESSOR] =
            2 * (c[7] - r->offer[1]) + (c[8] - c[7]) + half - 1;
    }

    if (r->prime[2] != wvs_seed(2, 0) || r->prime[0] - s->work.ri[1] > 64 ||
        r->prime[1] - r->prime[0] > 128 || c[2] - r->prime[1] > DPA_AGE + 96)
        s->flags |= DPG_BAD_PRIME;
    if (s->work.beam[0] != s->work.beam[1])
        s->flags |= BAD_VIDEO;
    return ran;
}

DPG_CODE static void dpg_score(struct dpg_packet *p, struct accu_result *result)
{
    /* Match the RI aperture in both pass orders and grade both arms
       independently. The two absolute grades also fix their difference. */
    for (unsigned v = 0; v < VISITS; ++v)
        for (unsigned k = 0; k < DPG_CASES; ++k)
            for (unsigned phase = 0; phase < DPA_PHASES; ++phase) {
                const unsigned off = k * 2 * DPA_PHASES + phase;
                const struct dpa_row *const arms[] = {
                    &p->rows[v ? DPG_ROWS - 1 - off : off].sample,
                    &p->rows[v ? DPG_ROWS - 1 - off - DPA_PHASES : off + DPA_PHASES].sample,
                };
                if (!dpa_shared(arms, 2)) {
                    p->flags |= DPA_BAD_PHASE;
                    continue;
                }
                const struct dpg_case a = dpg_cases[k];
                const int correction = phase % 3 == 2 ? a.nop_phase2 : 0;
                const int successor[] = {a.nop + correction, a.posted + (a.gap == DPG_MAX_GAP ? correction : 0)};
                const int predecessor = phase % 3 == 1 ? 46 : 47;
                for (unsigned arm = 0; arm < 2; ++arm) {
                    const uint32_t *const c = arms[arm]->cycles;
                    accu_timing_check(result, c[DPA_PREDECESSOR], predecessor, predecessor);
                    accu_timing_check(result, c[DPA_ADMISSION], 6, 6);
                    accu_timing_check(result, c[DPA_SUCCESSOR], successor[arm], successor[arm]);
                }
            }
    if (p->flags)
        accu_exact(result, p->flags, 0);
}

/* Separate post admission from the cost that remains at a second dirty
   allocation. Both stores and the three post slots have fixed PCs. */
DPG_CODE static void dpg_test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() < 0x700000) {
        accu_skip(result, get_tv_type() != TV_NTSC ? ACCU_SKIP_TV_REGION : ACCU_SKIP_EXPANSION);
        return;
    }
    const uint32_t start = TICKS_READ();
    if (!accu_probe_claim_ai_video(result))
        return;

    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    struct dpg_packet *const p = &DPG_PACKET;
    uint32_t *const code = (void *)ACCU_SCRATCH(cache_probe_arena);
    *p = (struct dpg_packet){
        .magic = DPG_MAGIC, .version = 1, .stride = sizeof p->rows[0], .elapsed = start,
        .expected = DPG_ROWS, .age = DPA_AGE, .code = (uintptr_t)code,
        .predecessor = (uintptr_t)(code + (dpg_predecessor - dpg_image)),
        .posts = (uintptr_t)(code + (dpg_posts - dpg_image)),
        .successor = (uintptr_t)(code + (dpg_successor - dpg_image)),
        .target = LOW_REGION + DWS_TARGET_OFFSET + DPA_TRAIN_OFFSET,
        .victim = LOW_REGION + DWS_VICTIM_OFFSET + DPA_TRAIN_OFFSET, .sink = DSV_SINK_PHYS,
    };
    accu_after_cleanup(dpg_capture);

    /* Empty one field before parking VI. Acquire the DPC phase on the
       quiet bus before the visit's cache warming and sink-row prime. */
    vi[1] = LOW_REGION + SCREEN_OFFSET;
    vi[2] = 320;
    if (!drain_empty_ai() || !accu_probe_quiet_ntsc_video()) {
        p->flags |= BAD_VIDEO;
        goto finish;
    }
    for (unsigned i = 0; i < VI_REGS; ++i)
        p->video[i] = vi[i];
    if (!accu_rdp_entry_phase(&p->origin)) {
        p->flags |= DPA_BAD_PHASE;
        goto finish;
    }

    const unsigned cells = DPG_CASES * 2;
    for (unsigned v = 0; v < VISITS; ++v)
        for (unsigned i = 0; i < cells; ++i) {
            const unsigned cell = v ? cells - 1 - i : i;
            const struct dpg_case a = dpg_cases[cell / 2];
            const bool posted = cell & 1;
            dpg_install(code, posted);
            for (unsigned j = 0; j < DPA_PHASES; ++j) {
                const unsigned phase = v ? DPA_PHASES - 1 - j : j;
                struct dpg_row *const r = &p->rows[p->complete++];
                *r = (struct dpg_row){
                    .sample = {.visit = v, .words = posted ? 3 : 0, .dirty = 1, .phase = phase},
                    .gap = a.gap, .settle = a.settle,
                };
                const bool ran = dpg_visit(r, code, p);
                p->flags |= r->sample.flags;
                if (!ran)
                    goto finish;
            }
        }
finish:
    if (p->complete != p->expected)
        p->flags |= BAD_EDGE;
    accu_exact(result, p->flags, 0);
    if (!p->flags)
        dpg_score(p, result);
}

static void dpa_test(struct accu_result *result)
{
    if (accu_test_argument() == DPG_FULL)
        dpg_test(result);
    else
        dpa_default(result);
}

static const struct accu_parameter_range dpa_ranges[] = {
    {DPG_FULL, DPG_FULL, 1, "Three posted words with a hot gap"},
};
static const struct accu_parameters dpa_parameters = {.ranges = dpa_ranges, .range_count = 1};
const struct accu_test_meta accu_meta_2464 = {.parameters = &dpa_parameters};
