#include "hit_writeback_prior_page_layout.h"

enum { HWP_SCOPE = 2, HWP_MAGIC = 0x48575031 }; /* HWP1 */
enum {
    HWP_SHAM, HWP_SINGLE, HWP_NEAR, HWP_SAME, HWP_OTHER, HWP_HISTORIES,
    HWP_ROWS = VISITS * PROFILES * 2 * 2 * HWP_HISTORIES,
};

struct hwp_plan {
    uint32_t primary, early, dirty, lead, gap, read;
};
struct hwp_trace {
    uint32_t edge_lo, edge_hi, edge_ri, prior_ri, final_ri, gate, open, issue, sync;
    uint32_t read_open, read_close, value, witness_close, witness_value;
    uint32_t pre[HWP_SLOTS], post[HWP_SLOTS];
};
struct hwp_row {
    uint32_t visit, lead, history, gap, displaced, flags, backing_errors;
    struct hwp_trace trace;
};
struct hwp_packet {
    uint32_t magic, version, profile, count, expected, stride, flags, elapsed;
    uint32_t code, slot, data, peer;
    struct bus saved, before, after, restored;
    struct hwp_row rows[HWP_ROWS];
};

_Static_assert(HWP_SLOTS == HCM_D_LINES && HWP_LAST == HWP_SLOTS - 1 &&
               (HCM_DATA_OFFSET >> 11) == ((HCM_DATA_OFFSET + HWP_LAST * HWP_STEP) >> 11) &&
               (HCM_DATA_OFFSET >> 11) != (HCM_PEER_OFFSET >> 11) &&
               ((ACCU_SCRATCH_BASE + HCM_DATA_OFFSET) >> 20) == ((ACCU_SCRATCH_BASE + HCM_PEER_OFFSET) >> 20),
               "Writeback placements share a 1 MiB region and cross a 2 KiB page");
_Static_assert(sizeof(struct hwp_plan) == 24 && offsetof(struct hwp_plan, read) == HWP_PLAN_READ &&
               sizeof(struct hwp_trace) == HWP_TRACE_BYTES && offsetof(struct hwp_trace, pre) == HWP_PRE &&
               offsetof(struct hwp_trace, read_open) == HWP_READ_OPEN &&
               sizeof(struct hwp_row) == 284 && offsetof(struct hwp_packet, rows) == 176 &&
               sizeof(struct hwp_packet) <= ACCU_probe_packet_BYTES, "HWP1 sampler and packet layout");

#define HWP_PACKET (*(volatile struct hwp_packet *)UncachedAddr(ACCU_SCRATCH(probe_packet)))
extern const uint32_t hwp_image[], hwp_end[];
typedef void hwp_worker(volatile struct hwp_trace *, const struct hwp_plan *);

static void hwp_measure(volatile struct hwp_row *r)
{
    const uint32_t primary = ACCU_SCRATCH_BASE + HCM_DATA_OFFSET;
    const uint32_t peer = ACCU_SCRATCH_BASE + HCM_PEER_OFFSET;
    const uint32_t last = primary + HWP_LAST * HWP_STEP;
    const uint32_t read = (r->displaced ? peer : primary) + HWP_LAST * HWP_STEP;
    const bool active = r->history != HWP_SHAM;
    const bool other = r->history == HWP_OTHER;
    const uint32_t earlier = r->history == HWP_NEAR ? 1u << (HWP_LAST - 1) :
                             r->history >= HWP_SAME ? 1u << HWP_EARLY : 0;
    const uint32_t dirty = (1u << HWP_LAST) | earlier;
    const struct hwp_plan plan = {primary, other ? peer : primary, dirty, r->lead, r->gap, read | 0x20000000u};
    uint32_t *const data = (void *)(uintptr_t)primary;
    uint32_t *const alternate = (void *)(uintptr_t)peer;
    uint32_t slots[4 * HWP_SLOTS];

    fill(data);
    fill(alternate);
    memcpy(slots, hwp_image + HWP_SLOT / 4, sizeof slots);
    if (!active)
        for (unsigned i = 0; i < HWP_SLOTS; ++i)
            slots[4 * i] = 0;
    accu_install_code(ACCU_SCRATCH(hcm_code) + HWP_SLOT, slots, sizeof slots);
    ((hwp_worker *)ACCU_SCRATCH(hcm_code))(&r->trace, &plan);

    const volatile struct hwp_trace *t = &r->trace;
    const uint32_t gap_count = t->read_open - t->sync;
    const uint32_t gap_floor = r->gap / 2 + 1;
    if (!(t->edge_ri & BANK) || (t->edge_ri ^ t->prior_ri) != BANK ||
        ((t->edge_ri ^ HWP_PACKET.before.ri) & ~BANK) || t->final_ri != t->edge_ri ||
        !(t->edge_hi - t->edge_lo) || t->edge_hi - t->edge_lo > 80 ||
        t->gate != t->edge_hi + plan.lead || t->open - t->gate > 12 ||
        t->issue - t->open > 512 || t->sync - t->issue > 8 ||
        gap_count < gap_floor || gap_count > gap_floor + 2 ||
        t->read_close - t->read_open > 160 || t->witness_close - t->read_close > 192)
        r->flags |= BAD_PHASE;

    for (unsigned i = 0; i < HWP_SLOTS; ++i) {
        const uint32_t addr = (other && i == HWP_EARLY ? peer : primary) + i * HWP_STEP;
        const uint32_t expected = tag(addr, D_VALID);
        if ((t->pre[i] & TAG_MASK) != expected || (t->post[i] & TAG_MASK) != expected)
            r->flags |= BAD_TAG;
    }
    const uint32_t main_written = active ? dirty & ~(other ? earlier : 0) : 0;
    r->backing_errors = backing_errors(data, main_written) + backing_errors(alternate, other ? earlier : 0);
    const uint32_t expected = active && !r->displaced ? HCM_DIRTY_WORD : seed(read);
    if (r->backing_errors || t->value != expected || t->witness_value != (active ? HCM_DIRTY_WORD : seed(last)))
        r->flags |= BAD_BACKING;
}

static int32_t hwp_read_count(const volatile struct hwp_row *r)
{
    return (int32_t)(r->trace.read_close - r->trace.read_open);
}

static void hwp_score(struct accu_result *result, const volatile struct hwp_packet *p)
{
    static const uint8_t immediate[2][HWP_HISTORIES][2] = {
        {{20, 23}, {22, 25}, {25, 28}, {18, 21}, {24, 26}},
        {{20, 23}, {27, 30}, {30, 33}, {24, 26}, {29, 31}},
    };
    static const uint8_t delayed[2][2] = {{17, 19}, {22, 25}};
    static const uint8_t issue[HWP_HISTORIES][2] = {
        {50, 51}, {103, 104}, {106, 107}, {106, 107}, {106, 107},
    };
    for (unsigned start = 0; start < p->count; start += HWP_HISTORIES) {
        const volatile struct hwp_row *const group = &p->rows[start];
        const bool reverse = group->visit != 0;
        int32_t read[HWP_HISTORIES];
        int32_t issued[HWP_HISTORIES];
        for (unsigned h = 0; h < HWP_HISTORIES; ++h) {
            const volatile struct hwp_row *r = &group[reverse ? HWP_HISTORIES - 1 - h : h];
            const volatile struct hwp_trace *t = &r->trace;
            read[h] = hwp_read_count(r);
            issued[h] = (int32_t)(t->issue - t->open);
            const uint8_t *bounds = immediate[r->displaced][h];
            if (h != HWP_SHAM && r->gap)
                bounds = delayed[r->displaced];
            accu_timing_check(result, issued[h], issue[h][0], issue[h][1]);
            accu_timing_check(result, t->sync - t->issue, 1, 1);
            accu_timing_check(result, t->read_open - t->sync, r->gap / 2 + 1, r->gap / 2 + 2);
            accu_timing_check(result, read[h], bounds[0], bounds[1]);
        }
        accu_timing_check(result, issued[HWP_OTHER] - issued[HWP_SAME], -1, 1);
        if (group->gap) {
            /* The delayed active rows converge within Count rounding. */
            for (unsigned h = HWP_NEAR; h < HWP_HISTORIES; ++h)
                accu_timing_check(result, read[h] - read[HWP_SINGLE], -1, 1);
        } else {
            accu_timing_check(result, read[HWP_NEAR] - read[HWP_SAME], 5, 10);
            accu_timing_check(result, read[HWP_OTHER] - read[HWP_SAME], 4, 7);
        }
    }
}

static void hwp_capture(struct accu_result *result)
{
    volatile struct hwp_packet *const p = &HWP_PACKET;
    p->elapsed = TICKS_READ() - p->elapsed;
    p->restored = snapshot();
    if (p->count != p->expected ||
        p->saved.control != p->restored.control || p->saved.h_start != p->restored.h_start ||
        p->saved.v_start != p->restored.v_start || p->saved.h_sync != p->restored.h_sync ||
        p->saved.v_sync != p->restored.v_sync || p->saved.leap != p->restored.leap ||
        ((p->saved.ri ^ p->restored.ri) & ~BANK) || p->restored.busy)
        p->flags |= BAD_SETUP;
    if (result->kind != ACCU_FAULT) {
        if (p->flags) {
            accu_exact(result, p->flags, 0);
        } else {
            hwp_score(result, p);
            if (accu_has_timing(result) && accu_outside(result))
                p->flags |= BAD_TIMING;
        }
    }
    accu_probe_capture(ID, ACCU_SCRATCH(probe_packet),
                       offsetof(struct hwp_packet, rows) + p->count * sizeof(struct hwp_row));
}

static void __attribute__((noipa)) hwp_run(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(probe_packet), sizeof HWP_PACKET);
    volatile struct hwp_packet *const p = &HWP_PACKET;
    *p = (struct hwp_packet){
        .magic = HWP_MAGIC, .version = 1, .profile = HWP_SCOPE, .expected = HWP_ROWS,
        .stride = sizeof(struct hwp_row), .elapsed = TICKS_READ(), .code = HCM_CODE,
        .slot = HCM_CODE + HWP_SLOT, .data = ACCU_SCRATCH_BASE + HCM_DATA_OFFSET,
        .peer = ACCU_SCRATCH_BASE + HCM_PEER_OFFSET, .saved = snapshot(),
    };
    accu_probe_save_video();
    accu_on_cleanup(accu_probe_restore_video);
    accu_after_cleanup(hwp_capture);
    const size_t bytes = (hwp_end - hwp_image) * sizeof(uint32_t);
    if (p->saved.busy || bytes > HCM_CODE_BYTES || !accu_probe_quiet_ntsc_video()) {
        p->flags = BAD_SETUP;
        return;
    }
    p->before = snapshot();
    if (!quiet(&p->before) || ((p->before.ri ^ p->saved.ri) & ~BANK)) {
        p->flags = BAD_SETUP;
        return;
    }

    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(hcm_data), ACCU_hcm_data_BYTES);
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(hcm_peer), ACCU_hcm_peer_BYTES);
    accu_install_code(ACCU_SCRATCH(hcm_code), hwp_image, bytes);
    const unsigned cells = HWP_ROWS / VISITS;
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned slot = 0; slot < cells; ++slot) {
            const unsigned cell = visit ? cells - 1 - slot : slot;
            const unsigned group = cell / HWP_HISTORIES;
            volatile struct hwp_row *const r = &p->rows[p->count++];
            *r = (struct hwp_row){.visit = visit, .lead = leads[group / 4], .history = cell % HWP_HISTORIES,
                                  .gap = group & 2 ? HWP_GAP_SLOTS : 0, .displaced = group & 1};
            hwp_measure(r);
            p->flags |= r->flags;
        }
    p->after = snapshot();
    if (!quiet(&p->after) || ((p->after.ri ^ p->before.ri) & ~BANK))
        p->flags |= BAD_SETUP;
    accu_exact(result, p->flags, 0);
}

#undef HWP_PACKET
