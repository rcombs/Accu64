#include "cpu/count_phase.h"

enum mwr_target { MWR_MI, MWR_VI, MWR_SP, MWR_DP, MWR_RI, MWR_DMEM, MWR_RAM, MWR_REG, MWR_TARGETS };
enum { MWR_CODE_BYTES = 0x800, MWR_LEAD = 352, MWR_PHASES = 3, MWR_HISTORIES = 3 };
static const uint8_t mwr_slots[] __attribute__((section(".rodata.mwr_slots"))) = {0, 2, 4, 8, 12, 24};
enum { MWR_SLOTS = sizeof mwr_slots, MWR_GROUPS = MWR_PHASES * MWR_TARGETS * MWR_HISTORIES * MWR_SLOTS };
enum { MWR_WORD = 0x513eb9a7 };
static const uint32_t mwr_addresses[MWR_TARGETS] = {
    [MWR_MI] = 0xa4300004, [MWR_VI] = 0xa4400008, [MWR_SP] = 0xa4040010,
    [MWR_DP] = 0xa410000c, [MWR_RI] = 0xa4700010, [MWR_DMEM] = 0xa4000e00,
    [MWR_RAM] = (MWB_PRIMARY | 0x20000000u) + MWB_LAST,
};

struct mwr_raw {
    struct hwp_trace hwp;
    uint32_t open0, open1, issue1, close1, close2;
};
struct mwr_row {
    uint32_t arm, lead, phase, flags;
    uint32_t edge_lo, edge_hi, edge_ri, prior_ri, final_ri, gate;
    uint32_t open[3], issue[3], read, close[3];
    uint32_t value, backing, witness_close, early_pre, early_post, last_pre, last_post, backing_errors;
    uint32_t issue_clocks, service_clocks;
};
struct mwr_packet {
    uint32_t magic, version, stride, profile, count, expected, flags, elapsed;
    uint32_t origin, cache_pc, read_pc, data, peer;
    uint32_t expected_word[MWR_TARGETS];
    struct bus saved, before, after, restored;
    struct mwr_row row[MWR_GROUPS * MWB_ARMS];
};
#define MWR_PACKET (*(volatile struct mwr_packet *)UncachedAddr(ACCU_SCRATCH(probe_packet)))
#define MWR_RAW (*(volatile struct mwr_raw *)UncachedAddr(ACCU_SCRATCH(probe_packet) + ACCU_probe_packet_BYTES - 288))
enum { ACCU_mwr_code_OFFSET = HCM_CODE_OFFSET, ACCU_mwr_code_BYTES = MWR_CODE_BYTES };
ACCU_SCRATCH_CHECK(mwr_code, MWR_CODE_BYTES, 32);
ACCU_SCRATCH_BEFORE(mwr_code, hcm_data);
_Static_assert(sizeof(struct mwr_raw) <= 288 && offsetof(struct mwr_raw, open0) == MWR_OPEN0 &&
               offsetof(struct mwr_raw, close2) == MWR_CLOSE2 && sizeof(struct mwr_row) == 120 &&
               offsetof(struct mwr_packet, row) == 212 &&
               sizeof MWR_PACKET <= ACCU_probe_packet_BYTES - 288, "MWR1 capture layout");

extern const uint32_t hwp_warm_end[], hwp_enter[], hwp_after_load[];
extern const uint32_t mwr_gate[], mwr_phase[], mwr_close[], mwr_end[];

static void mwr_install(const struct mwb_group *g, enum mwb_arm arm, unsigned phase, size_t bytes)
{
    uint32_t image[MWR_CODE_BYTES / 4];
    memcpy(image, hwp_image, bytes);
    if (mwb_sham(arm))
        for (unsigned i = 0; i < HWP_SLOTS; ++i)
            image[HWP_SLOT / 4 + 4 * i] = 0;

    /* VR4300 §§4.6.5, 6.3.3 and Chapter 16. Keep CACHE and LW at
       the original MWB1 PCs and count integer slots after the issue
       stamp. The no-SYNC pad supplies a second issue stamp one CPU
       clock later. The sibling's close tail runs after the load-use. */
    const unsigned warm = hwp_warm_end - hwp_image;
    image[warm] = (image[warm] & 0xffff0000) | bytes;
    image[hwp_enter - hwp_image] = 0x10000000 | (mwr_gate - hwp_enter - 1);
    image[mwr_phase - hwp_image] |= phase;
    image[hwp_sync - hwp_image] = 0x40064800; /* MFC0 a2, Count. */
    image[hwp_gap - hwp_image] = 0x10000000 | (hwp_read - hwp_gap - g->slots - 1);
    if (g->target == MWR_REG)
        image[hwp_load - hwp_image] = 0x00001025; /* OR v0, zero, zero. */
    image[hwp_after_load - hwp_image] = 0x10000000 | (mwr_close - hwp_after_load - 1);
    image[hwp_after_load - hwp_image + 1] = 0;
    accu_install_code(ACCU_SCRATCH(mwr_code), image, bytes);
}

static int32_t mwr_read_age(const volatile struct mwr_row *r)
{
    return r->read - r->edge_hi;
}

static unsigned mwr_read_phase(const volatile struct mwr_row *r, uint32_t origin, unsigned slots)
{
    const unsigned half = (r->issue[1] - r->issue[0] + slots + 5) & 1u;
    return 2 * ((r->read - origin) % 3) + half;
}

static volatile struct mwr_row *mwr_measure(volatile struct mwr_packet *p, const struct mwb_group *g,
                                           enum mwb_arm arm, unsigned lead, unsigned phase, size_t bytes)
{
    const bool dirty = arm != MWB_CLEAN && arm != MWB_CLEAN_REF;
    const bool active = !mwb_sham(arm);
    const bool displaced = g->history == MWB_DISPLACED;
    const unsigned prior = g->history == MWB_QUIET ? 0 : MWB_PRIOR;
    const unsigned early = displaced ? MWB_PEER : MWB_PRIMARY;
    /* The copied phase gate reads the former branch selector as the
       Count origin. The gap branch has an installed immediate target. */
    const struct hwp_plan plan = {MWB_PRIMARY, early, prior | (dirty ? MWB_VICTIM : 0),
                                  lead, p->origin, mwr_addresses[g->target]};
    volatile struct mwr_row *const r = &p->row[p->count++];
    uint32_t *const primary = (void *)(uintptr_t)MWB_PRIMARY;
    uint32_t *const peer = (void *)(uintptr_t)MWB_PEER;
    fill(primary);
    fill(peer);
    mwr_install(g, arm, phase, bytes);
    ((hwp_worker *)ACCU_SCRATCH(mwr_code))(&MWR_RAW.hwp, &plan);

    const volatile struct mwr_raw *const raw = &MWR_RAW;
    const volatile struct hwp_trace *const t = &raw->hwp;
    *r = (struct mwr_row){
        .arm = arm, .lead = lead, .phase = phase, .edge_lo = t->edge_lo, .edge_hi = t->edge_hi,
        .edge_ri = t->edge_ri, .prior_ri = t->prior_ri, .final_ri = t->final_ri, .gate = t->gate,
        .open = {raw->open0, raw->open1, t->open}, .issue = {t->issue, raw->issue1, t->sync},
        .read = t->read_open, .close = {t->read_close, raw->close1, raw->close2},
        .value = t->value, .backing = t->witness_value, .witness_close = t->witness_close,
        .early_pre = t->pre[HWP_EARLY], .early_post = t->post[HWP_EARLY],
        .last_pre = t->pre[HWP_LAST], .last_post = t->post[HWP_LAST],
    };

    /* Before the train the phase triplet reads at 0, 3 and 8 clocks.
       The closing triplet uses 0, 3 and 6. The consecutive issue pair
       yields the half directly, and the fixed gap carries it to LW. */
    const unsigned oh = r->open[1] - r->open[0] - 1;
    const unsigned ih = r->issue[1] - r->issue[0];
    const unsigned rh = (ih + g->slots + 5) & 1u;
    const unsigned ch = r->close[1] - r->close[0] - 1;
    r->issue_clocks = 2 * (r->issue[0] - r->open[2]) + ih - oh;
    r->service_clocks = 2 * (r->close[0] - r->read) + ch - rh;
    if (oh > 1 || ih > 1 || ch > 1 || r->open[2] - r->open[0] != 4 ||
        r->issue[2] - r->issue[0] != 1 || r->close[2] - r->close[0] != 3 ||
        2 * ((r->open[2] - p->origin) % 3) + oh != phase ||
        2 * (r->read - r->issue[0]) + rh - ih != g->slots + 5 ||
        r->issue_clocks > 1024 || !r->service_clocks || r->service_clocks > 320 ||
        r->witness_close - r->close[0] > 192 || r->gate != r->edge_hi + lead ||
        r->open[2] - r->gate > 64 || !(r->edge_ri & BANK) ||
        (r->edge_ri ^ r->prior_ri) != BANK || ((r->edge_ri ^ p->before.ri) & ~BANK) ||
        r->final_ri != r->edge_ri || !((r->edge_hi - r->edge_lo) && r->edge_hi - r->edge_lo <= 80))
        r->flags |= BAD_PHASE;

    for (unsigned i = 0; i < HWP_SLOTS; ++i) {
        const uint32_t expected = tag((i == HWP_EARLY ? early : MWB_PRIMARY) + i * HWP_STEP, D_VALID);
        if ((t->pre[i] & TAG_MASK) != expected || (t->post[i] & TAG_MASK) != expected)
            r->flags |= BAD_TAG;
    }
    const bool written = active && dirty;
    const unsigned primary_written = (written ? MWB_VICTIM : 0) | (active && !displaced ? prior : 0);
    const unsigned peer_written = active && displaced ? prior : 0;
    r->backing_errors = backing_errors(primary, primary_written) + backing_errors(peer, peer_written);
    const uint32_t backing = written ? HCM_DIRTY_WORD : seed(MWB_PRIMARY + MWB_LAST);
    const uint32_t expected = g->target == MWR_RAM ? backing : p->expected_word[g->target];
    if (r->backing_errors || r->value != expected || r->backing != backing)
        r->flags |= BAD_BACKING;
    p->flags |= r->flags;
    return r;
}

static void mwr_group(volatile struct mwr_packet *p, const struct mwb_group *g, unsigned phase,
                      bool reverse, size_t bytes)
{
    const volatile struct mwr_row *const sham = mwr_measure(p, g, MWB_SHAM, MWR_LEAD, phase, bytes);
    const unsigned sham_offset = (mwr_read_phase(sham, p->origin, g->slots) + 6 - phase) % 6;
    for (unsigned i = 0; i < 2 && !p->flags; ++i) {
        const bool dirty = (i != 0) ^ reverse;
        const volatile struct mwr_row *const active = mwr_measure(
            p, g, dirty ? MWB_DIRTY : MWB_CLEAN, MWR_LEAD, phase, bytes);
        if (p->flags)
            break;
        const int32_t adjusted = MWR_LEAD + mwr_read_age(active) - mwr_read_age(sham);
        const unsigned read_phase = mwr_read_phase(active, p->origin, g->slots);
        if (adjusted < 0 || adjusted > 4096) {
            p->flags |= BAD_PHASE;
            break;
        }
        volatile struct mwr_row *const ref = mwr_measure(
            p, g, dirty ? MWB_DIRTY_REF : MWB_CLEAN_REF, adjusted, (read_phase + 6 - sham_offset) % 6, bytes);
        const int32_t age_delta = mwr_read_age(active) - mwr_read_age(ref);
        if (age_delta < -5 || age_delta > 5 || mwr_read_phase(ref, p->origin, g->slots) != read_phase) {
            ref->flags |= BAD_PHASE;
            p->flags |= BAD_PHASE;
        }
    }
}

static void mwr_score(struct accu_result *result, const volatile struct mwr_packet *p)
{
    static const uint8_t idle[MWR_TARGETS][MWR_PHASES] HCM_SCORE_DATA = {
        [MWR_MI] = {15, 15, 14}, [MWR_VI] = {26, 25, 25}, [MWR_SP] = {26, 25, 25},
        [MWR_DP] = {26, 25, 25}, [MWR_RI] = {26, 25, 25}, [MWR_DMEM] = {32, 31, 31},
        [MWR_RAM] = {44, 43, 43}, [MWR_REG] = {3, 3, 3},
    };
    /* Dirty minus clean service, in CPU clocks. Each history lists
       launch phases 0, 2 and 4 in order. A late RDRAM read can gain
       locality when the dirty write has reopened the target page. */
    static const int8_t mi[MWR_HISTORIES][MWR_PHASES][MWR_SLOTS] HCM_SCORE_DATA = {
        [MWB_SAME] = {{6, 5, 2, 0, 0, 0}, {6, 3, 1, 0, 0, 0}, {6, 4, 3, 0, 0, 0}},
        [MWB_DISPLACED] = {{16, 15, 12, 9, 4, 0}, {17, 14, 12, 8, 5, 0}, {17, 15, 14, 9, 5, 0}},
        [MWB_QUIET] = {{13, 12, 9, 6, 1, 0}, {14, 11, 9, 5, 2, 0}, {14, 12, 11, 6, 2, 0}},
    };
    static const int8_t external[MWR_HISTORIES][MWR_PHASES][MWR_SLOTS] HCM_SCORE_DATA = {
        [MWB_SAME] = {{3, 1, 0, 0, 0, 0}, {3, 0, 0, 0, 0, 0}, {3, 2, 0, 0, 0, 0}},
        [MWB_DISPLACED] = {{14, 12, 9, 6, 2, 0}, {13, 10, 9, 4, 1, 0}, {13, 12, 10, 6, 1, 0}},
        [MWB_QUIET] = {{11, 9, 6, 3, 0, 0}, {10, 7, 6, 1, 0, 0}, {10, 9, 7, 3, 0, 0}},
    };
    static const int8_t ram[MWR_HISTORIES][MWR_PHASES][MWR_SLOTS] HCM_SCORE_DATA = {
        [MWB_SAME] = {{3, 2, 0, 0, 0, 0}, {3, 0, 0, 0, 0, 0}, {3, 1, 0, 0, 0, 0}},
        [MWB_DISPLACED] = {{3, 1, -2, -5, -9, -10}, {3, 0, -1, -6, -9, -11}, {3, 2, 0, -4, -9, -11}},
        [MWB_QUIET] = {{3, 1, -2, -5, -7, -7}, {3, 0, -1, -6, -8, -8}, {3, 2, 0, -4, -8, -8}},
    };
    for (unsigned start = 0; start < p->count; start += MWB_ARMS) {
        unsigned cell = start / MWB_ARMS;
        if (p->profile == MWR_REVERSE)
            cell = MWR_GROUPS - 1 - cell;
        const unsigned cut = cell % MWR_SLOTS, target = cell / MWR_SLOTS % MWR_TARGETS;
        const unsigned history = cell / (MWR_SLOTS * MWR_TARGETS) % MWR_HISTORIES;
        const unsigned phase = cell / (MWR_SLOTS * MWR_TARGETS * MWR_HISTORIES);
        const volatile struct mwr_row *arms[MWB_ARMS];
        for (unsigned i = 0; i < MWB_ARMS; ++i) {
            const volatile struct mwr_row *const r = &p->row[start + i];
            arms[r->arm] = r;
            const bool sham = mwb_sham(r->arm);
            const int issue = sham ? 101 : 207 - 6 * (history == MWB_QUIET) + 6 * (r->arm == MWB_DIRTY);
            dvr_score_clocks(result, r->issue_clocks, issue);
            if (sham || (target != MWR_RAM && r->arm == MWB_CLEAN)) {
                const unsigned read_phase = mwr_read_phase(r, p->origin, mwr_slots[cut]);
                dvr_score_clocks(result, r->service_clocks, idle[target][read_phase / 2]);
            }
        }
        const int32_t observed = (int32_t)arms[MWB_DIRTY]->service_clocks - (int32_t)arms[MWB_CLEAN]->service_clocks;
        int expected = 0;
        if (target == MWR_MI)
            expected = mi[history][phase][cut];
        else if (target == MWR_RAM)
            expected = ram[history][phase][cut];
        else if (target != MWR_REG)
            expected = external[history][phase][cut];
        dvr_score_clocks(result, observed, expected);
    }
}

static void mwr_capture(struct accu_result *result)
{
    volatile struct mwr_packet *const p = &MWR_PACKET;
    p->elapsed = TICKS_READ() - p->elapsed;
    p->restored = snapshot();
    if (p->count != p->expected || p->saved.control != p->restored.control ||
        p->saved.h_start != p->restored.h_start || p->saved.v_start != p->restored.v_start ||
        p->saved.h_sync != p->restored.h_sync || p->saved.v_sync != p->restored.v_sync ||
        p->saved.leap != p->restored.leap || ((p->saved.ri ^ p->restored.ri) & ~BANK) || p->restored.busy)
        p->flags |= BAD_SETUP;
    if (result->kind != ACCU_FAULT) {
        accu_exact(result, p->flags, 0);
        if (!p->flags) {
            mwr_score(result, p);
            if (accu_has_timing(result) && accu_outside(result))
                p->flags |= BAD_TIMING;
        }
    }
    accu_probe_capture(MWB_ID, ACCU_SCRATCH(probe_packet),
                       offsetof(struct mwr_packet, row) + p->count * sizeof p->row[0]);
}

static void mwr_run(struct accu_result *result, unsigned profile)
{
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(probe_packet), ACCU_probe_packet_BYTES);
    volatile struct mwr_packet *const p = &MWR_PACKET;
    memset((void *)p, 0, offsetof(struct mwr_packet, row));
    p->magic = 0x4d575231; /* MWR1 */
    p->version = 2;
    p->stride = sizeof *p->row;
    p->profile = profile;
    p->expected = MWR_GROUPS * MWB_ARMS;
    p->elapsed = TICKS_READ();
    p->cache_pc = HCM_CODE + HWP_SLOT + 16 * HWP_LAST;
    p->read_pc = HCM_CODE + 4 * (hwp_load - hwp_image);
    p->data = MWB_PRIMARY;
    p->peer = MWB_PEER;
    p->saved = snapshot();
    accu_after_cleanup(mwr_capture);

    const size_t bytes = (mwr_end - hwp_image) * sizeof(uint32_t);
    uint32_t origin;
    if (p->saved.busy || bytes > MWR_CODE_BYTES || !accu_guard_rcp_origin(&origin) ||
        !accu_probe_claim_sp_video(result) || !accu_probe_quiet_ntsc_video()) {
        p->flags = BAD_SETUP;
        return;
    }
    p->origin = origin;
    p->before = snapshot();
    if (!quiet(&p->before) || ((p->before.ri ^ p->saved.ri) & ~BANK)) {
        p->flags = BAD_SETUP;
        return;
    }
    volatile uint32_t *const dmem = (void *)(uintptr_t)mwr_addresses[MWR_DMEM];
    *dmem = MWR_WORD;
    for (unsigned target = MWR_MI; target <= MWR_DMEM; ++target)
        p->expected_word[target] = *(volatile const uint32_t *)(uintptr_t)mwr_addresses[target];
    p->expected_word[MWR_RI] = p->before.ri | BANK;
    if (p->expected_word[MWR_MI] != 0x02020102 || p->expected_word[MWR_DMEM] != MWR_WORD) {
        p->flags = BAD_SETUP;
        return;
    }
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(hcm_data), ACCU_hcm_data_BYTES);
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(hcm_peer), ACCU_hcm_peer_BYTES);

    const bool reverse = profile == MWR_REVERSE;
    for (unsigned i = 0; i < MWR_GROUPS && !p->flags; ++i) {
        const unsigned cell = reverse ? MWR_GROUPS - 1 - i : i;
        const struct mwb_group g = {
            .target = cell / MWR_SLOTS % MWR_TARGETS, .slots = mwr_slots[cell % MWR_SLOTS],
            .history = cell / (MWR_SLOTS * MWR_TARGETS) % MWR_HISTORIES,
        };
        const unsigned phase = 2 * (cell / (MWR_SLOTS * MWR_TARGETS * MWR_HISTORIES));
        mwr_group(p, &g, phase, reverse, bytes);
    }
    p->after = snapshot();
    if (!quiet(&p->after) || ((p->before.ri ^ p->after.ri) & ~BANK))
        p->flags |= BAD_SETUP;
    for (unsigned target = MWR_MI; target <= MWR_DMEM; ++target)
        if (target != MWR_RI &&
            *(volatile const uint32_t *)(uintptr_t)mwr_addresses[target] != p->expected_word[target])
            p->flags |= BAD_BACKING;
}

#undef MWR_RAW
#undef MWR_PACKET
