#include "rdp_horizontal_refill_layout.h"
#include "rsp/dmem_bandwidth.h"

#define HVR_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.92.horizontal_refill")))

enum {
    HVR_MAGIC = 0x48565231, /* HVR1 */
    HRE_MAGIC = 0x48524531, /* HRE1 */
    HRP_MAGIC = 0x48525031, /* HRP1 */
    VFW_MAGIC = 0x56465731, /* VFW1 */
    HVR_TARGET = PRESS_CPU + PRESS_D_LINE,
    HVR_PREDECESSOR = HVR_TARGET + HVR_OTHER_PAGE,
    HRE_SAME_PREDECESSOR = HVR_TARGET + HVR_SAME_PAGE,
    HVR_ORIGIN_SHIFT = 16, HVR_REFRESH_ENABLE = 0x20000,
    HVR_FIRST = 1160, HVR_STEP = 8, HVR_CUTS = 17,
    HVR_COLOR = 0x39cf39cf, HVR_GUARD = 0x862597b4,
    HVR_SCAN_WORDS = (PRESS_PIXELS * 2 + HVR_ORIGIN_SHIFT) / 4,
    VFW_SCAN_WORDS = ACCU_paced_scanout_BYTES / sizeof(uint32_t),
};
enum {
    HVR_CLOSED, HVR_OPEN, HVR_RIGHT_16, HVR_RIGHT_32, HVR_ORIGIN_16, HVR_MODES,
    HVR_ARMS = HVR_MODES * HVR_CUTS * 2, HVR_ROWS = HVR_ARMS * PRESS_VISITS,
    HRE_SHORT_END = HVR_MODES,
};
enum { HRE_SINGLE, HRE_ALTERNATING, HRE_RESIDENT_TAIL };

static const uint16_t hre_row_ages[] = {1160, 1184, 1200, 1208, 1216, 1232, 1248, 1256, 1264, 1272, 1280, 1288};
static const uint16_t hre_end_ages[] = {1200, 1208, 1216, 1248, 1256, 1264, 1272, 1280};
static const uint16_t hre_train_ages[] = {1184, 1208, 1248, 1256, 1264, 1272};
static const uint16_t hrp_ages[] = {1176, 1184, 1192, 1200, 1208, 1232, 1248, 1256, 1264, 1272, 1280};
static const uint16_t hrp_gap_ages[] = {1184, 1208, 1248, 1256, 1264, 1272};
enum { VFW_END_744 = 2, VFW_END_748 };
static const uint16_t vfw_ends[] = {0, 716, [VFW_END_744] = 744, [VFW_END_748] = 748, 752, 780};
/* A 32-unit H_START increment is 128 VI clocks, or about 123 Count on
   NTSC. Sample three candidate trailing bursts and the late flank. */
static const uint16_t vfw_ages[] = {
    2600, 2608, 2616, 2624, 2632, 2640, 2648, 2656, 2664,
    2720, 2728, 2736, 2744, 2752, 2760, 2768, 2776, 2784,
    2840, 2848, 2856, 2864, 2872, 2880, 2888, 2896, 2904, 2920,
};
#define HRE_CUTS(ages) (sizeof ages / sizeof *ages)

struct hre_group {
    uint8_t geometry, workload, count;
    bool same_page;
    const uint16_t *ages;
};

#define HRE_GROUP(geometry, same, work, series) {geometry, work, HRE_CUTS(hre_##series##_ages), same, hre_##series##_ages}
static const struct hre_group hre_groups[] = {
    HRE_GROUP(HVR_CLOSED, false, HRE_SINGLE, row), HRE_GROUP(HVR_CLOSED, true, HRE_SINGLE, row),
    HRE_GROUP(HVR_OPEN, false, HRE_SINGLE, row), HRE_GROUP(HVR_OPEN, true, HRE_SINGLE, row),
    HRE_GROUP(HVR_RIGHT_16, false, HRE_SINGLE, row), HRE_GROUP(HVR_RIGHT_16, true, HRE_SINGLE, row),
    HRE_GROUP(HVR_RIGHT_32, false, HRE_SINGLE, end), HRE_GROUP(HRE_SHORT_END, false, HRE_SINGLE, end),
    HRE_GROUP(HVR_CLOSED, false, HRE_ALTERNATING, train), HRE_GROUP(HVR_CLOSED, false, HRE_RESIDENT_TAIL, train),
    HRE_GROUP(HVR_OPEN, false, HRE_ALTERNATING, train), HRE_GROUP(HVR_OPEN, false, HRE_RESIDENT_TAIL, train),
};
#undef HRE_GROUP
enum {
    HRE_ARMS = 12 * HRE_CUTS(hre_row_ages) + 4 * HRE_CUTS(hre_end_ages) + 4 * HRE_CUTS(hre_train_ages),
    HRE_ROWS = HRE_ARMS * PRESS_VISITS,
    HRP_PREFIXES = HVR_TRAIN_LOADS, HRP_REPEATS = 2,
    HRP_NORMAL_ARMS = HRP_PREFIXES * HRE_CUTS(hrp_ages),
    HRP_WINDOW_ARMS = HRP_NORMAL_ARMS + HRP_PREFIXES * HRE_CUTS(hrp_gap_ages),
    HRP_ROWS = 2 * HRP_WINDOW_ARMS * HRP_REPEATS * PRESS_VISITS,
    VFW_REPEATS = 2,
    VFW_WINDOW_ARMS = HRE_CUTS(vfw_ages) * VFW_REPEATS,
    VFW_ROWS = HRE_CUTS(vfw_ends) * VFW_WINDOW_ARMS * PRESS_VISITS,
};
#undef HRE_CUTS

struct hvr_read { uint32_t lo, value, hi; };
struct hvr_edge { struct hvr_read last, first; };

struct hvr_sample {
    struct hvr_edge prime_edge, before, after;
    uint32_t prime_open, prime_close, prime_value, predecessor;
    uint32_t open, close, value, consumed, gate, progress, pre_tag, post_tag, train_close, train_sum;
};

struct hvr_devices {
    uint32_t refresh, sp_status, ai_len, ai_status, mi, pi, si;
    uint32_t start, end, current, dpc_status;
};

struct hvr_row {
    uint32_t visit, mode, cold, age, errors;
    uint32_t vi_control, vi_origin, vi_width, vi_h, vi_v, vi_x, vi_y, vi_hsync;
    struct hvr_devices before, after;
    struct hvr_sample sample;
};

struct hvr_packet {
    uint32_t magic, version, completed, errors, count, stride;
    uint32_t sampler, live, target, predecessor, scan, beam;
    union {
        struct { uint32_t first, step, cuts; };
        struct { uint32_t same_predecessor, train_loads, reserved; };
        struct { uint32_t tail_loads, gap_slots, repeats; };
    };
    uint32_t scan_hash_before, scan_hash_after, guard_before, guard_after;
    struct hvr_row rows[HRP_ROWS];
};

#define hvr_live (*(struct hvr_sample *)ACCU_SCRATCH(cache_pressure_live))
#define hvr_report (*(struct hvr_packet *)ACCU_SCRATCH(probe_packet))

extern const uint32_t accu_horizontal_refill_image[];
extern const struct {
    uint32_t prime, warm, warm_extension, branch, train_branch;
    uint32_t load[HVR_TRAIN_LOADS - 1], gap_warm_extension, gap_branch;
} accu_horizontal_refill_patches;

_Static_assert((unsigned)HRP_ROWS >= HVR_ROWS && HRP_ROWS >= HRE_ROWS && HRP_ROWS >= VFW_ROWS &&
               HVR_CODE_BYTES <= ACCU_cache_pressure_code_BYTES &&
               HVR_SAMPLE_BYTES <= ACCU_cache_pressure_live_BYTES,
               "HVR1 reuses the DFC1 code and data slots");
ACCU_SCRATCH_BEFORE(cache_pressure_code, cache_pressure_live);
ACCU_SCRATCH_BEFORE(paced_scanout, cache_pressure_code);
ACCU_SCRATCH_BEFORE(paced_scanout, probe_packet);
_Static_assert(((ACCU_SCRATCH_BASE + PRESS_LIVE_OFFSET) & 0x1fff) == 0x1000 &&
               (HVR_TARGET & 0x1fff) == (HVR_PREDECESSOR & 0x1fff) &&
               (HVR_TARGET & 0x1fff) == 0x800 && PRESS_D_ALIAS == HVR_OTHER_PAGE &&
               HVR_SAME_PAGE == 16 && (HRE_SAME_PREDECESSOR & ~0x7ff) == (HVR_TARGET & ~0x7ff),
               "HVR1 live record and data use disjoint cache indices");
_Static_assert(PRESS_SCAN - 4 > HVR_PREDECESSOR + 16 &&
               PRESS_SCAN + HVR_SCAN_WORDS * 4 + 4 < PRESS_CPU + PRESS_REGION,
               "HVR1 scan plane and data lines are disjoint");
_Static_assert(sizeof(struct hvr_sample) == HVR_SAMPLE_BYTES &&
               offsetof(struct hvr_sample, prime_edge) == HVR_PRIME_EDGE &&
               offsetof(struct hvr_sample, before) == HVR_BEFORE_EDGE &&
               offsetof(struct hvr_sample, after) == HVR_AFTER_EDGE &&
               offsetof(struct hvr_sample, prime_open) == HVR_PRIME &&
               offsetof(struct hvr_sample, open) == HVR_DEMAND &&
               offsetof(struct hvr_sample, gate) == HVR_GATE &&
               offsetof(struct hvr_sample, progress) == HVR_PROGRESS &&
               offsetof(struct hvr_sample, pre_tag) == HVR_PRE_TAG &&
               offsetof(struct hvr_sample, post_tag) == HVR_POST_TAG &&
               offsetof(struct hvr_sample, train_close) == HVR_TRAIN_CLOSE &&
               offsetof(struct hvr_sample, train_sum) == HVR_TRAIN_SUM &&
               offsetof(struct hvr_packet, rows) == 76 &&
               sizeof(struct hvr_row) == 268 && sizeof hvr_report + 64 <= ACCU_probe_packet_BYTES,
               "HVR1 sample and packet layout");

static HVR_CODE uint32_t hvr_h_start(unsigned mode)
{
    if (mode == HVR_CLOSED)
        return 0;
    const uint32_t shift = mode == HVR_RIGHT_16 ? 16 : mode == HVR_RIGHT_32 ? 32 : 0;
    return H_OPEN + (shift << 16) + shift;
}

static HVR_CODE void hre_install(bool same_page, int replacements, bool gap)
{
    uint32_t image[HVR_CODE_BYTES / 4];
    memcpy(image, accu_horizontal_refill_image, sizeof image);
    const typeof(accu_horizontal_refill_patches) *const p = &accu_horizontal_refill_patches;
    if (same_page)
        image[p->prime / 4] = (image[p->prime / 4] & 0xffff0000) | HVR_SAME_PAGE;
    if (replacements >= 0) {
        image[p->warm / 4] += gap ? p->gap_warm_extension : p->warm_extension;
        image[p->branch / 4] = gap ? p->gap_branch : p->train_branch;
        for (int i = 0; i < HVR_TRAIN_LOADS - 1; ++i) {
            /* Follow the alternating tags until the prefix ends, then keep that tag. */
            const unsigned last = i < replacements ? i + 1 : replacements;
            uint32_t *const load = &image[p->load[i] / 4];
            *load = (*load & ~HVR_OTHER_PAGE) | ((last & 1) * HVR_OTHER_PAGE);
        }
    }
    accu_install_code(ACCU_SCRATCH(cache_pressure_code), image, sizeof image);
}

static HVR_CODE void hvr_snapshot(struct hvr_devices *d)
{
    d->refresh = *(volatile const uint32_t *)0xa4700010;
    d->sp_status = *sp;
    d->ai_len = ai[1];
    d->ai_status = ai[3];
    d->mi = *mi;
    d->pi = *pi;
    d->si = *si;
    d->start = dp[0];
    d->end = dp[1];
    d->current = dp[2];
    d->dpc_status = dp[3];
}

static HVR_CODE bool hvr_quiet(const struct hvr_devices *d)
{
    /* A drained DPC can retain PIPE_BUSY without retiring any work. */
    return (d->refresh & HVR_REFRESH_ENABLE) && (d->sp_status & 0xd) == 1 && !d->ai_len &&
           !(d->ai_status & 0xc0000000) && !((d->pi | d->si) & 3) &&
           !(d->mi & MI_DP) && d->end == d->current &&
           !(d->dpc_status & 0x757);
}

static HVR_CODE bool hvr_edge_ok(const struct hvr_edge *e, uint32_t line)
{
    return e->last.value == line - 2 && e->first.value == line &&
           e->last.hi - e->last.lo < 128 && e->first.hi - e->last.hi < 256 &&
           e->first.hi - e->first.lo < 128;
}

static HVR_CODE void hvr_visit(struct hvr_row *r, uint32_t origin, uint32_t h, int replacements)
{
    void (*const sample)(struct hvr_sample *, const uint32_t *, unsigned, unsigned) =
        (void (*)(struct hvr_sample *, const uint32_t *, unsigned, unsigned))
        (uintptr_t)ACCU_SCRATCH(cache_pressure_code);
    memset(&hvr_live, 0, sizeof hvr_live);
    hvr_snapshot(&r->before);
    sample(&hvr_live, pressure_ram(HVR_TARGET), r->age, r->cold);
    hvr_snapshot(&r->after);
    r->sample = hvr_live;
    r->vi_control = vi[0];
    r->vi_origin = vi[1];
    r->vi_width = vi[2];
    r->vi_hsync = vi[7];
    r->vi_h = vi[9];
    r->vi_v = vi[10];
    r->vi_x = vi[12];
    r->vi_y = vi[13];
    if (!hvr_quiet(&r->before) || !hvr_quiet(&r->after) ||
        r->before.start != r->after.start || r->before.current != r->after.current ||
        r->vi_control != VI_CONTROL || r->vi_origin != origin || r->vi_width != PRESS_WIDTH ||
        r->vi_hsync != 3093 || r->vi_h != h || r->vi_v != V_WINDOW || r->vi_x != 512 || r->vi_y != 1024)
        r->errors |= BAD_SETUP;
    const struct hvr_sample *const s = &r->sample;
    const bool train = replacements >= 0;
    const uint32_t close = train ? s->train_close : s->close;
    if (s->progress != 3 || !hvr_edge_ok(&s->prime_edge, HVR_BEAM - 2) ||
        !hvr_edge_ok(&s->before, HVR_BEAM) || !hvr_edge_ok(&s->after, HVR_BEAM + 2) ||
        s->prime_open - s->prime_edge.first.hi > 256 || s->prime_close - s->prime_open > 512 ||
        s->before.last.lo - s->prime_close > 4000 ||
        s->gate != s->before.last.lo + (s->before.first.hi - s->before.last.lo) / 2 + r->age ||
        s->open - s->gate >= 32 || s->close - s->open >= 512 || s->after.last.lo - close > 4000 ||
        (train && (s->train_close == s->close || s->train_close - s->close >= 512)))
        r->errors |= BAD_PHASE;
    if (s->prime_value != PRESS_DATA || s->predecessor != PRESS_DATA ||
        s->value != PRESS_DATA || s->consumed != (PRESS_DATA ^ 0xabcd) ||
        (train && s->train_sum != (uint32_t)PRESS_DATA * 3u + (uint32_t)PRESS_BACKING * 2u))
        r->errors |= BAD_DMA;
    const uint32_t tag = ((HVR_TARGET >> 4) & 0xffffff00) | 0xc0;
    const uint32_t end_tag = train && (replacements & 1) ?
        ((HVR_PREDECESSOR >> 4) & 0xffffff00) | 0xc0 : tag;
    if ((r->cold ? (s->pre_tag & 0xc0) != 0 : (s->pre_tag & 0xffffffc0) != tag) ||
        (s->post_tag & 0xffffffc0) != end_tag)
        r->errors |= PRESS_BAD_TAG;
}

static HVR_CODE bool hvr_backing_ok(uint32_t addr)
{
    const volatile uint32_t *const backing = UncachedAddr(pressure_ram(addr));
    return backing[0] == PRESS_DATA && backing[1] == PRESS_BACKING &&
           backing[2] == PRESS_D_GUARD_0 && backing[3] == PRESS_D_GUARD_1;
}

static struct count_window vfw_intersect(struct count_window a, struct count_window b)
{
    return (struct count_window){a.lo > b.lo ? a.lo : b.lo, a.hi < b.hi ? a.hi : b.hi};
}

static struct count_window vfw_opening(const struct hvr_sample *s, struct count_window line)
{
    const struct count_window previous = {
        (int32_t)(s->open - s->before.first.hi), (int32_t)(s->open - s->before.last.lo),
    };
    if (line.lo > line.hi)
        return previous;
    const struct count_window following = {
        (int32_t)(s->open - s->after.first.hi) + line.lo,
        (int32_t)(s->open - s->after.last.lo) + line.hi,
    };
    return vfw_intersect(previous, following);
}

static const struct hvr_row *vfw_row(const struct hvr_packet *p, unsigned visit, unsigned mode,
                                    unsigned cut, unsigned repeat)
{
    const unsigned arms = VFW_ROWS / PRESS_VISITS;
    const unsigned arm = mode * VFW_WINDOW_ARMS + cut * VFW_REPEATS + repeat;
    return &p->rows[visit * arms + (visit ? arms - 1 - arm : arm)];
}

static HVR_CODE void vfw_score(struct hvr_packet *p)
{
    /* Both NTSC cold controls put 748 minus 744 in these signed Count
       bands. Compare the existing openings in each traversal. */
    static const struct { unsigned age; int32_t lo, hi; } checks[] = {
        {2744, 7, 11}, {2864, -1, 1},
    };
    struct count_window line = {INT32_MIN, INT32_MAX};
    for (unsigned i = 0; i < p->completed; ++i) {
        const struct hvr_sample *const s = &p->rows[i].sample;
        line = vfw_intersect(line, (struct count_window){
            (int32_t)(s->after.last.lo - s->before.first.hi),
            (int32_t)(s->after.first.hi - s->before.last.lo),
        });
    }
    for (unsigned c = 0; c < sizeof checks / sizeof *checks; ++c) {
        unsigned cut = 0;
        while (cut < sizeof vfw_ages / sizeof *vfw_ages && vfw_ages[cut] != checks[c].age)
            ++cut;
        if (cut == sizeof vfw_ages / sizeof *vfw_ages) {
            p->errors |= BAD_PHASE;
            return;
        }
        for (unsigned visit = 0; visit < PRESS_VISITS; ++visit) {
            bool control_matched[VFW_REPEATS] = {0}, probe_matched[VFW_REPEATS] = {0};
            for (unsigned i = 0; i < VFW_REPEATS; ++i) {
                const struct hvr_row *const control = vfw_row(p, visit, VFW_END_744, cut, i);
                for (unsigned j = 0; j < VFW_REPEATS; ++j) {
                    const struct hvr_row *const probe = vfw_row(p, visit, VFW_END_748, cut, j);
                    if (control->before.refresh != probe->before.refresh || control->after.refresh != probe->after.refresh)
                        continue;
                    const struct count_window opening = vfw_intersect(vfw_opening(&control->sample, line),
                                                                       vfw_opening(&probe->sample, line));
                    if (opening.lo > opening.hi)
                        continue;
                    control_matched[i] = probe_matched[j] = true;
                    const int32_t a = control->sample.close - control->sample.open;
                    const int32_t b = probe->sample.close - probe->sample.open;
                    accu_timing_in_range(b - a, checks[c].lo, checks[c].hi);
                }
            }
            for (unsigned i = 0; i < VFW_REPEATS; ++i)
                if (!control_matched[i] || !probe_matched[i])
                    p->errors |= BAD_PHASE;
        }
    }
}

static HVR_CODE void raster_horizontal_refill(struct accu_result *result, unsigned profile)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_video(result))
        return;

    const bool row_and_end = profile == ACCU_RDP_PUBLICATION_HORIZONTAL_REFILL_ROW;
    const bool prefix = profile == ACCU_RDP_PUBLICATION_HORIZONTAL_REFILL_PREFIX;
    const bool final_fetch = profile == ACCU_RDP_PUBLICATION_VI_FINAL_FETCH;
    const uint32_t scan_base = final_fetch ? PhysicalAddr(ACCU_SCRATCH(paced_scanout)) : PRESS_SCAN;
    const unsigned scan_words = final_fetch ? VFW_SCAN_WORDS : HVR_SCAN_WORDS;
    struct hvr_packet *const p = &hvr_report;
    *p = (struct hvr_packet){ .magic = final_fetch ? VFW_MAGIC : prefix ? HRP_MAGIC : row_and_end ? HRE_MAGIC : HVR_MAGIC,
        .version = 1, .count = final_fetch ? VFW_ROWS : prefix ? HRP_ROWS : row_and_end ? HRE_ROWS : HVR_ROWS,
        .stride = sizeof(struct hvr_row), .sampler = PhysicalAddr(ACCU_SCRATCH(cache_pressure_code)),
        .live = PhysicalAddr(&hvr_live), .target = HVR_TARGET, .predecessor = HVR_PREDECESSOR,
        .scan = scan_base, .beam = HVR_BEAM, .first = HVR_FIRST, .step = HVR_STEP, .cuts = HVR_CUTS };
    if (row_and_end) {
        p->same_predecessor = HRE_SAME_PREDECESSOR;
        p->train_loads = HVR_TRAIN_LOADS;
        p->reserved = 0;
    } else if (prefix) {
        p->tail_loads = HVR_TRAIN_LOADS - 1;
        p->gap_slots = HRP_GAP_SLOTS;
        p->repeats = HRP_REPEATS;
    } else if (final_fetch) {
        p->first = H_OPEN >> 16;
        p->step = VFW_REPEATS;
        p->cuts = VFW_WINDOW_ARMS / VFW_REPEATS;
    }
    const uint32_t status = C0_STATUS();
    C0_WRITE_STATUS(status & ~1u);
    if (!row_and_end && !prefix)
        accu_install_code(ACCU_SCRATCH(cache_pressure_code), accu_horizontal_refill_image, HVR_CODE_BYTES);
    uint32_t *const scan = pressure_ram(scan_base);
    if (final_fetch) {
        struct dmem_bw_video video;
        accu_dmem_bw_video(&video, true, false);
    } else {
        scan[-1] = scan[HVR_SCAN_WORDS] = HVR_GUARD;
        for (unsigned i = 0; i < HVR_SCAN_WORDS; ++i)
            scan[i] = HVR_COLOR;
        data_cache_hit_writeback(scan - 1, (HVR_SCAN_WORDS + 2) * 4);
    }
    pressure_seed_line(HVR_TARGET);
    pressure_seed_line(HVR_PREDECESSOR);
    if (row_and_end)
        pressure_seed_line(HRE_SAME_PREDECESSOR);
    fence();
    volatile const uint32_t *const ram = UncachedAddr(scan);
    p->scan_hash_before = hash(ram, scan_words);

    unsigned last_mode = ~0u;
    const unsigned arms = p->count / PRESS_VISITS;
    unsigned last_group = ~0u;
    for (unsigned visit = 0; visit < PRESS_VISITS; ++visit) {
        for (unsigned arm = 0; arm < arms; ++arm) {
            unsigned index = visit ? arms - 1 - arm : arm;
            unsigned group = index / (HVR_CUTS * 2);
            unsigned mode = group;
            unsigned age = HVR_FIRST + (index / 2 % HVR_CUTS) * HVR_STEP;
            bool cold = index % 2;
            bool same_page = false, gap = false;
            int replacements = -1;
            if (final_fetch) {
                group = mode = index / VFW_WINDOW_ARMS;
                age = vfw_ages[index % VFW_WINDOW_ARMS / VFW_REPEATS];
                cold = true;
            } else if (prefix) {
                const unsigned key = index / HRP_REPEATS;
                mode = key / HRP_WINDOW_ARMS ? HVR_OPEN : HVR_CLOSED;
                const unsigned within = key % HRP_WINDOW_ARMS;
                gap = within >= HRP_NORMAL_ARMS;
                const unsigned stride = gap ? sizeof hrp_gap_ages / sizeof *hrp_gap_ages :
                                             sizeof hrp_ages / sizeof *hrp_ages;
                const unsigned partial = gap ? within - HRP_NORMAL_ARMS : within;
                replacements = partial / stride;
                age = (gap ? hrp_gap_ages : hrp_ages)[partial % stride];
                group = (mode * 2 + gap) * HRP_PREFIXES + replacements;
                cold = true;
            } else if (row_and_end) {
                for (group = 0; group < sizeof hre_groups / sizeof *hre_groups; ++group) {
                    const struct hre_group *const plan = &hre_groups[group];
                    const unsigned states = plan->workload == HRE_SINGLE ? 2 : 1;
                    if (index < plan->count * states) {
                        mode = plan->geometry;
                        age = plan->ages[index / states];
                        cold = states == 1 || index % states;
                        same_page = plan->same_page;
                        replacements = plan->workload == HRE_SINGLE ? -1 :
                                       plan->workload == HRE_ALTERNATING ? HVR_TRAIN_LOADS - 1 : 0;
                        break;
                    }
                    index -= plan->count * states;
                }
                if (group == sizeof hre_groups / sizeof *hre_groups) {
                    p->errors |= BAD_SETUP;
                    goto done;
                }
            }
            if ((prefix || row_and_end) && group != last_group)
                hre_install(same_page, replacements, gap);
            last_group = group;
            /* Switch only the right edge of the live window. Keep two
               consecutive samples per gate and save both raw RI words. */
            const uint32_t h = final_fetch
                ? (vfw_ends[mode] ? (H_OPEN & 0xffff0000) | vfw_ends[mode] : 0)
                : mode == HRE_SHORT_END ? H_OPEN + (32u << 16) : hvr_h_start(mode);
            const uint32_t origin = scan_base + (!final_fetch && mode == HVR_ORIGIN_16 ? HVR_ORIGIN_SHIFT : 0);
            if (mode != last_mode && !texture_scanout_video(origin, h)) {
                p->errors |= BAD_SETUP;
                goto done;
            }
            last_mode = mode;
            struct hvr_row *const r = &p->rows[p->completed++];
            r->visit = visit;
            r->mode = group;
            r->cold = cold;
            r->age = age;
            hvr_visit(r, origin, h, replacements);
            p->errors |= r->errors;
            if (r->errors & BAD_SETUP || r->sample.progress != 3)
                goto done;
        }
    }
done:
    p->scan_hash_after = hash(ram, scan_words);
    p->guard_before = final_fetch ? ram[0] : ram[-1];
    p->guard_after = final_fetch ? ram[scan_words - 1] : ram[scan_words];
    const uint32_t guard = final_fetch ? 0x00010001 : HVR_GUARD;
    if (p->scan_hash_before != p->scan_hash_after ||
        p->guard_before != guard || p->guard_after != guard ||
        !hvr_backing_ok(HVR_TARGET) || !hvr_backing_ok(HVR_PREDECESSOR) ||
        (row_and_end && !hvr_backing_ok(HRE_SAME_PREDECESSOR)))
        p->errors |= PRESS_BAD_BACKING;
    if (final_fetch && !p->errors && p->completed == p->count)
        vfw_score(p);
    C0_WRITE_STATUS(status);
    accu_probe_capture(ACCU_RDP_SECOND_YIELD_PUBLICATION, p,
                       offsetof(struct hvr_packet, rows) + p->completed * sizeof(struct hvr_row));
    accu_exact(result, p->errors, 0);
}

#undef HVR_CODE
