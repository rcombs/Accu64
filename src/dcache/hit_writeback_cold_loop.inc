#include "hit_writeback_cold_loop_layout.h"

enum {
    HCL_FORWARD = 4, HCL_REVERSE = 5, HCL_MAGIC = 0x48434c31, /* HCL1 */
    HCL_BANKS = 2, HCL_PAGES = 2, HCL_TRIPS = 2, HCL_SHAPES = 3, HCL_TEMPS = 2,
    HCL_PHASES = 3, HCL_AGE = 384, HCL_PAGE = 2048, HCL_TAGS = 2 + HCM_D_LINES,
    HCL_GROUP = HCL_SHAPES * HCL_TEMPS,
    HCL_CELLS = HCL_BANKS * HCL_PAGES * HCL_TRIPS * HCL_PHASES * HCL_GROUP,
    ACCU_hcl_code_OFFSET = HCM_CODE_OFFSET, ACCU_hcl_code_BYTES = HCL_CODE_BYTES,
    ACCU_hcl_local_OFFSET = HWF_LOCAL - 16, ACCU_hcl_remote_OFFSET = HWF_REMOTE - 16,
    ACCU_hcl_local_BYTES = HCL_PAGE + 32, ACCU_hcl_remote_BYTES = HCL_PAGE + 32,
};
static const uint32_t hcl_dirty[HCL_SHAPES] = {0, 1, 0x01010101u};

struct hcl_arm { unsigned bank, displaced, trips, shape, cold; };
struct hcl_plan { uint32_t data, prime, cold, age, phase, dirty, trips, origin; };
struct hcl_trace {
    uint32_t lo, hi, ri_before, ri_prior, ri_after, backing;
    uint32_t open[3], loop[3], read[3], close[3], value;
    uint32_t pre[HCL_TAGS], post[HCL_TAGS];
};
struct hcl_row {
    uint32_t visit, phase, arm, flags, backing_errors;
    struct hcl_trace trace;
};
struct hcl_packet {
    uint32_t magic, version, profile, count, expected, stride, flags, elapsed;
    uint32_t code, slot, follower, local, remote, origin, age;
    struct bus saved, before, after, restored;
    struct hcl_row rows[VISITS * HCL_CELLS];
};

ACCU_SCRATCH_CHECK(hcl_code, HCL_CODE_BYTES, 32);
ACCU_SCRATCH_CHECK(hcl_local, HCL_PAGE + 32, 16);
ACCU_SCRATCH_CHECK(hcl_remote, HCL_PAGE + 32, 16);
ACCU_SCRATCH_BEFORE(hcl_code, hcl_local);
ACCU_SCRATCH_BEFORE(hcl_local, hcl_remote);
ACCU_SCRATCH_BEFORE(hcl_remote, probe_packet);
_Static_assert((HWF_LOCAL & (HCL_PAGE - 1)) + HCM_D_LINES * 16 + 16 <= HCL_PAGE &&
               (HWF_REMOTE & (HCL_PAGE - 1)) == (HWF_LOCAL & (HCL_PAGE - 1)) &&
               16 + HCL_PAGE + 4 <= ACCU_hcl_local_BYTES && 16 + HCL_PAGE + 4 <= ACCU_hcl_remote_BYTES &&
               ((ACCU_SCRATCH_BASE + HWF_LOCAL + HCL_PAGE) >> 20) == HCM_CODE >> 20 &&
               ((ACCU_SCRATCH_BASE + HWF_REMOTE + HCL_PAGE) >> 20) == (ACCU_SCRATCH_BASE + HWF_REMOTE) >> 20 &&
               ((ACCU_SCRATCH_BASE + HWF_REMOTE) >> 20) != HCM_CODE >> 20,
               "HCL1 guarded train and displaced primer stay in their selected banks");
_Static_assert(offsetof(struct hcl_plan, origin) == HCL_PLAN_ORIGIN &&
               offsetof(struct hcl_trace, loop) == HCL_LOOP && offsetof(struct hcl_trace, post) == HCL_TAGS_POST &&
               sizeof(struct hcl_row) == 312 && offsetof(struct hcl_packet, rows) == 188 &&
               sizeof(struct hcl_packet) <= ACCU_probe_packet_BYTES, "HCL1 wire layout");

#define HCL_PACKET (*(volatile struct hcl_packet *)UncachedAddr(ACCU_SCRATCH(probe_packet)))
extern const uint32_t hcl_image[], hcl_end[];
typedef void hcl_worker(volatile struct hcl_trace *, const struct hcl_plan *);

static struct hcl_arm hcl_arm(unsigned index)
{
    return (struct hcl_arm){
        .bank = index / (HCL_GROUP * HCL_TRIPS * HCL_PAGES),
        .displaced = index / (HCL_GROUP * HCL_TRIPS) % HCL_PAGES,
        .trips = index / HCL_GROUP % HCL_TRIPS ? HCM_D_LINES : 1,
        .shape = index / HCL_TEMPS % HCL_SHAPES, .cold = index % HCL_TEMPS,
    };
}

static void hcl_measure(volatile struct hcl_row *r, uint32_t origin)
{
    const struct hcl_arm arm = hcl_arm(r->arm);
    const uint32_t data = ACCU_SCRATCH_BASE + (arm.bank ? HWF_REMOTE : HWF_LOCAL);
    uint32_t *const base = (void *)(uintptr_t)data;
    volatile uint32_t *const parked = UncachedAddr(base + HCL_PAGE / 4);
    const uint32_t parked_word = seed(data + HCL_PAGE);
    const uint32_t dirty = hcl_dirty[arm.shape];
    const uint32_t written = dirty & ((1u << arm.trips) - 1);
    const struct hcl_plan plan = {
        data, (data + arm.displaced * HCL_PAGE) | 0x20000000u,
        HCM_CODE + (arm.cold ? HCL_FOLLOW : HCL_DUMMY), HCL_AGE, r->phase, dirty, arm.trips, origin,
    };
    data_cache_hit_writeback_invalidate(base - GUARD_WORDS, ACCU_hcm_data_BYTES);
    fill(base);
    *parked = parked_word;
    ((hcl_worker *)ACCU_SCRATCH(hcl_code))(&r->trace, &plan);

    const volatile struct hcl_trace *const t = &r->trace;
    const uint32_t age = t->open[2] - t->hi;
    uint32_t loop, read, total;
    if ((t->ri_before & (BANK | ENABLE)) != (BANK | ENABLE) || (t->ri_before ^ t->ri_prior) != BANK ||
        ((t->ri_before ^ HCL_PACKET.before.ri) & ~BANK) || t->ri_before != t->ri_after ||
        !(t->hi - t->lo) || t->hi - t->lo > 80 || age < HCL_AGE || age > HCL_AGE + 112 ||
        2 * ((t->open[2] - origin) % 3) + (t->open[1] - t->open[0] - 1) != r->phase ||
        !hwf_clocks(t->open, t->loop, &loop) || loop > 512 ||
        !hwf_clocks(t->read, t->close, &read) || read > 256 ||
        !hwf_clocks(t->open, t->close, &total) || total <= loop + read)
        r->flags |= BAD_PHASE;

    for (unsigned i = 0; i < 2; ++i) {
        const uint32_t itag = tag(HCM_CODE + HCL_LINE + i * 32, I_VALID);
        const uint32_t pre = t->pre[i] & TAG_MASK;
        if ((arm.cold && i == 1 ? (pre & I_VALID) != 0 : pre != itag) || (t->post[i] & TAG_MASK) != itag)
            r->flags |= BAD_TAG;
    }
    for (unsigned i = 0; i < HCM_D_LINES; ++i) {
        const uint32_t dtag = tag(data + i * 16, D_VALID);
        if ((t->pre[i + 2] & TAG_MASK) != dtag || (t->post[i + 2] & TAG_MASK) != dtag)
            r->flags |= BAD_TAG;
    }
    const uint32_t last = data + 16 * (arm.trips - 1);
    const uint32_t expected = (written & (1u << (arm.trips - 1))) ? HCM_DIRTY_WORD : seed(last);
    r->backing_errors = backing_errors(base, written) + (*parked != parked_word);
    if (t->backing != seed(data) || t->value != expected || r->backing_errors)
        r->flags |= BAD_BACKING;
}

static void hcl_score(struct accu_result *result, volatile struct hcl_packet *p)
{
    static const uint8_t clean_cold[HCL_BANKS][HCL_PHASES] HCM_SCORE_DATA = {{61, 61, 60}, {54, 53, 53}};
    static const uint8_t refill_extra[HCL_BANKS][HCL_PAGES][HCL_PHASES] HCM_SCORE_DATA = {
        {{15, 15, 15}, {23, 22, 23}},
        {{12, 12, 12}, {19, 20, 19}},
    };
    for (unsigned i = 0; i < p->count; i += HCL_GROUP) {
        const volatile struct hcl_row *const group = &p->rows[i];
        const bool reverse = group->visit;
        const struct hcl_arm arm = hcl_arm(group->arm);
        const unsigned phase = group->phase / 2;
        uint32_t loops[HCL_GROUP] = {0};
        uint32_t lower = 0, upper = UINT32_MAX;
        for (unsigned j = 0; j < HCL_GROUP; ++j) {
            const volatile struct hcl_trace *const t = &group[reverse ? HCL_GROUP - 1 - j : j].trace;
            uint32_t read = 0, total = 0;
            hwf_clocks(t->open, t->loop, &loops[j]);
            hwf_clocks(t->read, t->close, &read);
            hwf_clocks(t->open, t->close, &total);
            const bool cold = j % HCL_TEMPS;
            const bool dirty = j >= HCL_TEMPS;
            const bool last_dirty = arm.trips == HCM_D_LINES && j / HCL_TEMPS == HCL_SHAPES - 1;
            /* The cold fetch can displace the data page only in its own
               bank. A final dirty hit in the train reopens that page. */
            const bool fast = last_dirty || ((!cold || arm.bank) && (dirty || !arm.displaced));
            const int read_lower = fast ? 35 : 43;
            accu_timing_check(result, read, read_lower, read_lower + 1);
            accu_timing_check(result, total - loops[j] - read, 16, 16);
            if (t->open[2] - t->hi > lower)
                lower = t->open[2] - t->hi;
            if (t->open[2] - t->lo < upper)
                upper = t->open[2] - t->lo;
        }
        if (lower > upper) {
            p->flags |= BAD_PHASE;
            continue;
        }
        /* Each additional clean trip costs eight clocks. Each spaced
           dirty hit adds six after issuance has reached the hot loop. */
        const int repeat = 8 * (arm.trips - 1);
        const int hot = 10 + repeat;
        const int cold = clean_cold[arm.bank][phase] + repeat;
        accu_timing_check(result, loops[0], hot, hot);
        accu_timing_check(result, loops[1], cold, cold);
        const int clean = (int)loops[1] - (int)loops[0];
        for (unsigned j = HCL_TEMPS; j < HCL_GROUP; j += HCL_TEMPS) {
            const int warm_extra = j / HCL_TEMPS == HCL_SHAPES - 1 && arm.trips == HCM_D_LINES ? 24 : 6;
            accu_timing_check(result, (int)loops[j] - (int)loops[0], warm_extra, warm_extra);
            const int dirty = (int)loops[j + 1] - (int)loops[j];
            const int expected = refill_extra[arm.bank][arm.displaced][phase];
            accu_timing_check(result, dirty - clean, expected, expected);
        }
    }
}

static void hcl_capture(struct accu_result *result)
{
    volatile struct hcl_packet *const p = &HCL_PACKET;
    p->elapsed = TICKS_READ() - p->elapsed;
    p->restored = snapshot();
    if (p->count != p->expected ||
        p->saved.control != p->restored.control || p->saved.h_start != p->restored.h_start ||
        p->saved.v_start != p->restored.v_start || p->saved.h_sync != p->restored.h_sync ||
        p->saved.v_sync != p->restored.v_sync || p->saved.leap != p->restored.leap ||
        ((p->saved.ri ^ p->restored.ri) & ~BANK) || p->restored.busy)
        p->flags |= BAD_SETUP;
    if (result->kind != ACCU_FAULT) {
        accu_exact(result, p->flags, 0);
        if (!p->flags) {
            hcl_score(result, p);
            if (p->flags)
                accu_exact(result, p->flags, 0);
            else if (accu_outside(result))
                p->flags |= BAD_TIMING;
        }
    }
    accu_probe_capture(ID, ACCU_SCRATCH(probe_packet), offsetof(struct hcl_packet, rows) + p->count * sizeof *p->rows);
}

static void __attribute__((noipa)) hcl_run(struct accu_result *result, unsigned profile)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(probe_packet), sizeof HCL_PACKET);
    volatile struct hcl_packet *const p = &HCL_PACKET;
    p->magic = HCL_MAGIC;
    p->version = 1;
    p->profile = profile;
    p->count = 0;
    p->expected = VISITS * HCL_CELLS;
    p->stride = sizeof(struct hcl_row);
    p->flags = 0;
    p->elapsed = TICKS_READ();
    p->code = HCM_CODE;
    p->slot = HCM_CODE + HCL_SLOT;
    p->follower = HCM_CODE + HCL_FOLLOW;
    p->local = ACCU_SCRATCH_BASE + HWF_LOCAL;
    p->remote = ACCU_SCRATCH_BASE + HWF_REMOTE;
    p->origin = 0;
    p->age = HCL_AGE;
    p->saved = snapshot();
    p->before = p->after = (struct bus){0};
    accu_probe_save_video();
    accu_on_cleanup(accu_probe_restore_video);
    accu_after_cleanup(hcl_capture);
    const unsigned bytes = (hcl_end - hcl_image) * sizeof(uint32_t);
    if (p->saved.busy || bytes > HCL_CODE_BYTES || !accu_probe_quiet_ntsc_video()) {
        p->flags = BAD_SETUP;
        return;
    }
    p->before = snapshot();
    uint32_t origin;
    if (!quiet(&p->before) || ((p->before.ri ^ p->saved.ri) & ~BANK) || !accu_rdp_entry_phase(&origin)) {
        p->flags = BAD_SETUP;
        return;
    }
    p->origin = origin;
    accu_install_code(ACCU_SCRATCH(hcl_code), hcl_image, bytes);
    for (unsigned pass = 0; pass < VISITS; ++pass) {
        const unsigned visit = pass ^ (profile == HCL_REVERSE);
        for (unsigned i = 0; i < HCL_CELLS; ++i) {
            const unsigned n = visit ? HCL_CELLS - 1 - i : i;
            const unsigned group = n / HCL_GROUP;
            volatile struct hcl_row *const r = &p->rows[p->count++];
            *r = (struct hcl_row){.visit = visit, .phase = 2 * (group % HCL_PHASES),
                                  .arm = group / HCL_PHASES * HCL_GROUP + n % HCL_GROUP};
            hcl_measure(r, origin);
            p->flags |= r->flags;
        }
    }
    p->after = snapshot();
    if (!quiet(&p->after) || ((p->after.ri ^ p->before.ri) & ~BANK))
        p->flags |= BAD_SETUP;
    accu_exact(result, p->flags, 0);
}
