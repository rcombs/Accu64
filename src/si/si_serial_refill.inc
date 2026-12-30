#include "si_serial_refill.h"
#include "report.h"
#include "cpu/count_phase.h"
#include "rdp/rdp_test.h"
#include "refresh_hw.h"

enum {
    SSF_ID = 2871, SSF_MAGIC = 0x53534631, /* SSF1 */
    SSF_DIRTY_CROSS = 0, SSF_CLEAN_CROSS, SSF_CLEAN_ROW, SSF_COLD_I, SSF_MIXED, SSF_SHAPES,
};
enum {
    SSF_IDLE, SSF_DIRECT, SSF_DMA, SSF_ARMS,
    SSF_BEFORE = 0, SSF_FIRST, SSF_PAIR, SSF_CUTS,
    SSF_PHASES_PER_ORDER = 3, SSF_ORDERS = 2,
    SSF_VISITS = SSF_PHASES_PER_ORDER * SSF_SHAPES * SSF_ARMS * SSF_CUTS,
    SSF_ROWS = SSF_ORDERS * SSF_VISITS,
    SSF_BAD_SETUP = 1, SSF_BAD_PHASE = 2, SSF_BAD_RI = 4, SSF_BAD_SI = 8,
    SSF_BAD_CACHE = 16, SSF_BAD_WORDS = 32, SSF_BAD_MATCH = 64, SSF_BAD_SETTLE = 128,
    ACCU_ssf_code_OFFSET = SSF_CODE_OFFSET, ACCU_ssf_code_BYTES = SSF_OVERLAP_CODE_BYTES,
    ACCU_ssf_data_OFFSET = SSF_TARGET - ACCU_SCRATCH_BASE,
    ACCU_ssf_data_BYTES = SSF_VICTIM - SSF_TARGET + 32,
};
enum {
    SSF_OFFER_SITE, SSF_PROBE_SITE, SSF_WITNESS_SITE, SSF_FIRST_SITE,
    SSF_FIRST_BRANCH, SSF_SECOND_SITE, SSF_CLOSE_SITE, SSF_STATUS_SITE,
};
#define SSF_WORD_A UINT32_C(0x51f9a604)
#define SSF_WORD_B UINT32_C(0x8c370b35)
#define SSF_OLD UINT32_C(0x483129fa)
#define SSF_NEW UINT32_C(0x4ab97ed1)
#define SSF_BANK UINT32_C(0x10000)
#define SSF_REFRESH UINT32_C(0x20000)

struct ssf_sample {
    uint32_t setup, origin, prime, port, payload, dirty_word;
    uint32_t edge[2], ri[2], offer[2], stamps[6], status[3], values[3];
    uint32_t tags_before[3], tags_after[3];
};
struct ssf_row {
    uint32_t order, phase, shape, arm, cut, flags, clocks, backing, pif_word, settled;
    struct ssf_sample sample;
};
struct ssf_packet {
    uint32_t magic, version, phases, expected, count, flags, origin, stride;
    uint32_t code, target, victim, elapsed, vi_sync, vi_leap, saved_word, dma_source, initial_status;
    struct ssf_row rows[SSF_ROWS];
};
#define SSF_PACKET (*(struct ssf_packet *)ACCU_SCRATCH(probe_packet))
ACCU_SCRATCH_CHECK(ssf_code, SSF_OVERLAP_CODE_BYTES, 32);
ACCU_SCRATCH_CHECK(ssf_data, ACCU_ssf_data_BYTES, 16);
ACCU_SCRATCH_BEFORE(ssf_code, ssf_data);
ACCU_SCRATCH_BEFORE(ssf_data, probe_packet);
_Static_assert(((SSF_CODE + SSF_LINE) >> 20) == (SSF_VICTIM >> 20) &&
               (SSF_TARGET >> 11) != ((SSF_CODE + SSF_LINE) >> 11) &&
               (SSF_TARGET >> 11) != (SSF_ALTERNATE >> 11) &&
               (SSF_TARGET & 0x1fff) == (SSF_VICTIM & 0x1fff), "Same-bank separate pages and same-index data");
_Static_assert(offsetof(struct ssf_sample, edge) == SSF_EDGE &&
               offsetof(struct ssf_sample, stamps) == SSF_STAMPS &&
               offsetof(struct ssf_sample, status) == SSF_STATUS &&
               offsetof(struct ssf_sample, tags_after) == SSF_TAG_AFTER &&
               sizeof(struct ssf_sample) == SSF_SAMPLE_BYTES &&
               sizeof(struct ssf_row) == 160 && offsetof(struct ssf_packet, rows) == 68 &&
               sizeof SSF_PACKET <= ACCU_probe_packet_BYTES, "SSF1 assembly record and packet");

extern const uint32_t ssf_image[], ssf_end[], ssf_sites[], ssf_status_read[4];
typedef void ssf_worker(volatile struct ssf_sample *, unsigned);

static uint32_t ssf_branch(unsigned from, unsigned to)
{
    return 0x10000000u | (((to - from - 4) / 4) & 0xffffu);
}

static void ssf_patch(unsigned at, uint32_t instruction)
{
    accu_install_code(ACCU_SCRATCH(ssf_code) + at, &instruction, sizeof instruction);
}

static void ssf_install(unsigned shape, unsigned arm, unsigned cut)
{
    const unsigned offer = ssf_sites[SSF_OFFER_SITE], probe = ssf_sites[SSF_PROBE_SITE];
    const unsigned first = ssf_sites[SSF_FIRST_SITE], second = ssf_sites[SSF_SECOND_SITE];
    const unsigned branch = ssf_sites[SSF_FIRST_BRANCH], status = ssf_sites[SSF_STATUS_SITE];
    const bool witness = cut == SSF_BEFORE;
    ssf_patch(offer, arm == SSF_IDLE ? 0 : ssf_image[offer / 4]);
    ssf_patch(probe, witness ? ssf_branch(probe, ssf_sites[SSF_WITNESS_SITE]) : 0);
    ssf_patch(first, shape == SSF_COLD_I ? 0 : ssf_image[first / 4]);
    ssf_patch(second, shape == SSF_COLD_I ? 0 : ssf_image[second / 4]);
    ssf_patch(branch, cut == SSF_FIRST ? ssf_branch(branch, ssf_sites[SSF_CLOSE_SITE]) : ssf_image[branch / 4]);
    accu_install_code(ACCU_SCRATCH(ssf_code) + status,
                      witness ? ssf_status_read : ssf_image + status / 4, sizeof ssf_status_read);
}

static bool ssf_retire(uint32_t error)
{
    if (!wait_completion())
        return false;
    acknowledge();
    return (si[SI_STATUS] & (SI_BUSY | SI_ERROR | SI_INTERRUPT)) == error && !(*mi_irq & MI_SI);
}

static uint32_t ssf_tag(unsigned address, unsigned state)
{
    return ((address & 0x1ffff000u) >> 4) | state;
}

static void ssf_inspect(volatile struct ssf_row *r, unsigned si_arm, uint32_t error)
{
    volatile const struct ssf_sample *const s = &r->sample;
    const bool body = r->cut != SSF_BEFORE;
    const bool first = body && r->shape != SSF_COLD_I;
    const bool second = first && r->cut == SSF_PAIR;
    const bool cold = s->setup & SSF_COLD;
    const bool dirty = s->setup & SSF_DIRTY;
    const bool hot = s->setup & SSF_HOT;
    const volatile uint32_t *const count = s->stamps;
    const uint32_t half = count[1] - count[0];
    uint32_t clocks = 0;
    if (half < 1 || half > 2 || count[2] - count[0] != 4 ||
        2 * ((count[2] - s->origin) % 3) + half - 1 != r->phase ||
        (body && !accu_count_phase_cycles(count, &clocks)))
        r->flags |= SSF_BAD_PHASE;
    else
        r->clocks = clocks;
    if (!s->edge[1] || s->edge[1] - s->edge[0] > 128 ||
        s->offer[0] - s->edge[1] < 192 || s->status[2] - s->edge[0] > 800 ||
        s->offer[1] - s->offer[0] < 32 || s->offer[1] - s->offer[0] > 128 ||
        s->ri[0] != s->ri[1] || (s->ri[0] & (SSF_BANK | SSF_REFRESH)) != (SSF_BANK | SSF_REFRESH))
        r->flags |= SSF_BAD_RI;

    const uint32_t status = s->status[1] & (SI_BUSY | SI_ERROR | SI_INTERRUPT);
    const uint32_t busy[] = {0, SI_BUSY, 1};
    if (status != (busy[si_arm] | error))
        r->flags |= SSF_BAD_SI;
    const uint32_t itag = ssf_tag(SSF_CODE + SSF_LINE, 0x80);
    const uint32_t victim = ssf_tag(SSF_VICTIM, 0xc0);
    const uint32_t target = ssf_tag(SSF_TARGET, 0xc0);
    const uint32_t mask = 0xffffffc0u;
    if ((s->tags_before[0] & (cold ? 0xc0 : mask)) != (cold ? 0 : itag) ||
        (s->tags_after[0] & (cold && !body ? 0xc0 : mask)) != (cold && !body ? 0 : itag) ||
        (s->tags_before[1] & mask) != (hot ? target : victim) || (s->tags_before[2] & mask) != victim ||
        (s->tags_after[1] & mask) != (first ? target : victim) ||
        (s->tags_after[2] & mask) != (second ? target : victim))
        r->flags |= SSF_BAD_CACHE;
    if (s->values[0] != (body ? SSF_MARK : 0) || s->values[1] != (first ? SSF_WORD_A : 0) ||
        s->values[2] != (second ? SSF_WORD_B : 0) || r->backing != (dirty && first ? SSF_NEW : SSF_OLD))
        r->flags |= SSF_BAD_WORDS;
}

static void ssf_seed(void)
{
    data_cache_hit_writeback_invalidate((void *)SSF_TARGET, 32);
    data_cache_hit_writeback_invalidate((void *)SSF_VICTIM, 32);
    volatile uint32_t *const target = UncachedAddr((void *)SSF_TARGET);
    volatile uint32_t *const victim = UncachedAddr((void *)SSF_VICTIM);
    target[0] = SSF_WORD_A;
    target[4] = SSF_WORD_B;
    victim[0] = SSF_OLD;
    victim[4] = ~SSF_OLD;
}

static void ssf_measure(volatile struct ssf_row *r, uint32_t original, uint32_t error)
{
    const unsigned shape = r->shape, arm = r->arm;
    volatile struct ssf_sample *const s = &r->sample;
    const uint32_t posted = original ^ 0x572c903au;
    const uint32_t pif = (uintptr_t)pif_ram;
    s->setup = (shape == SSF_DIRTY_CROSS || shape == SSF_MIXED ? SSF_DIRTY : 0) |
               (shape == SSF_COLD_I || shape == SSF_MIXED ? SSF_COLD : 0);
    s->prime = 0x20000000u | (shape == SSF_CLEAN_ROW ? SSF_TARGET + 0x40 : SSF_ALTERNATE);
    s->port = arm == SSF_DMA ? (uintptr_t)(si + SI_WRITE) : pif;
    s->payload = arm == SSF_DMA ? PIF_DMA : posted;
    s->dirty_word = SSF_NEW;

    /* SI advances DRAM_ADDR after a block. Rearm the same command-free
       snapshot on every visit before the worker prepares the cache. */
    si[SI_DRAM] = physical(uncached_scratch()->saved);
    fence();
    /* Seeding and code installation finish before the worker owns the
       cache indices. */
    ssf_seed();
    volatile uint32_t *const victim = UncachedAddr((void *)SSF_VICTIM);
    ssf_install(shape, arm, r->cut);
    if (arm != SSF_IDLE)
        changed_packet = true;
    fence();
    ((ssf_worker *)ACCU_SCRATCH(ssf_code))(s, r->phase);
    r->backing = victim[0];
    ssf_inspect(r, arm, error);

    if (arm != SSF_IDLE && !ssf_retire(error)) {
        r->flags |= SSF_BAD_SETTLE;
        return;
    }
    r->pif_word = pif_ram[0];
    if (r->pif_word != (arm == SSF_DIRECT ? posted : original))
        r->flags |= SSF_BAD_WORDS;
    if (arm == SSF_DIRECT) {
        *(volatile uint32_t *)pif = original;
        if (!ssf_retire(error)) {
            r->flags |= SSF_BAD_SETTLE;
            return;
        }
    }
    r->settled = si[SI_STATUS];
    if ((r->settled & (SI_BUSY | SI_ERROR | SI_INTERRUPT)) != error || (*mi_irq & MI_SI)) {
        r->flags |= SSF_BAD_SETTLE;
        return;
    }
    if (arm != SSF_DIRECT || pif_ram[0] == original)
        changed_packet = false;
    else
        r->flags |= SSF_BAD_WORDS;
}

static void ssf_score(struct accu_result *r, volatile struct ssf_packet *p)
{
    /* The phases repeat after three CPU clocks. Both endpoints include
       the same two redirect slots. Subtract the first cut for the second
       interval. The I-only control has a four-clock warm suffix. */
    static const uint8_t expected[SSF_SHAPES][3][2] = {
        {{50, 71}, {51, 70}, {51, 71}},
        {{50, 38}, {51, 39}, {51, 38}},
        {{43, 39}, {43, 38}, {44, 39}},
        {{60, 4},  {60, 4},  {59, 4}},
        {{101, 71}, {102, 70}, {101, 70}},
    };
    const unsigned group_size = SSF_ARMS * SSF_CUTS;
    accu_exact(r, p->flags, 0);
    if (p->flags)
        return;
    for (unsigned i = 0; i < p->count; i += group_size) {
        const volatile struct ssf_row *const group = &p->rows[i];
        const uint8_t *const limit = expected[group->shape][group->phase % 3];
        uint32_t offer_lo = 0, offer_hi = UINT32_MAX, launch_lo = 0, launch_hi = UINT32_MAX;
        for (unsigned j = 0; j < group_size; ++j) {
            const volatile struct ssf_row *const sample = &group[j];
            const volatile struct ssf_sample *const s = &sample->sample;
            const uint32_t young = s->offer[0] - s->edge[1];
            const uint32_t old = s->offer[0] - s->edge[0];
            if (young > offer_lo)
                offer_lo = young;
            if (old < offer_hi)
                offer_hi = old;
            if (sample->cut != SSF_BEFORE) {
                const uint32_t launch_young = s->stamps[2] - s->edge[1];
                const uint32_t launch_old = s->stamps[2] - s->edge[0];
                if (launch_young > launch_lo)
                    launch_lo = launch_young;
                if (launch_old < launch_hi)
                    launch_hi = launch_old;
            }
        }
        if (offer_lo > offer_hi || launch_lo > launch_hi)
            p->flags |= SSF_BAD_MATCH;
        int32_t observed[SSF_ARMS][2];
        for (unsigned arm = 0; arm < SSF_ARMS; ++arm) {
            const unsigned at = group->order ? group_size - 1 - arm * SSF_CUTS : arm * SSF_CUTS;
            const int step = group->order ? -1 : 1;
            const volatile struct ssf_row *const before = group + at;
            const volatile struct ssf_row *const first = before + step;
            const volatile struct ssf_row *const pair = first + step;
            const uint32_t stop = before->sample.status[2] - before->sample.offer[0];
            if (stop + 2 >= first->sample.stamps[2] - first->sample.offer[0] ||
                stop + 2 >= pair->sample.stamps[2] - pair->sample.offer[0])
                p->flags |= SSF_BAD_MATCH;
            observed[arm][0] = first->clocks;
            observed[arm][1] = (int32_t)pair->clocks - (int32_t)first->clocks;
            for (unsigned cut = 0; cut < 2; ++cut)
                accu_timing_check(r, observed[arm][cut], limit[cut], limit[cut]);
        }
        for (unsigned arm = SSF_DIRECT; arm < SSF_ARMS; ++arm) {
            accu_timing_check(r, observed[arm][0] - observed[SSF_IDLE][0], 0, 0);
            accu_timing_check(r, observed[arm][1] - observed[SSF_IDLE][1], 0, 0);
        }
    }
    if (p->flags)
        accu_exact(r, p->flags, 0);
}

static void ssf_capture(struct accu_result *result)
{
    (void)result;
    const struct ssf_packet *const p = &SSF_PACKET;
    accu_probe_capture(SSF_ID, p, offsetof(struct ssf_packet, rows) + p->count * sizeof *p->rows);
}

#include "si_serial_refill_overlap.inc"
#include "si_serial_sp_fetch.inc"
#include "si_serial_poll_turn.inc"
#include "si_sample_aperture.inc"
#include "si_sample_late.inc"
#include "si_serial_first_return.inc"

/* Does an accepted direct PIF word change unrelated cache refill after
   the CPU's posted store has drained? Offer real SI block DMA separately
   as a bus request control (VR4300 UM §§11.3, 12.5.3). */
static void si_serial_refill(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    sfe_saved_sp()->active = false;
    accu_probe_save_video();
    if (!claim_si_at(result, uncached_scratch(), sfe_release))
        return;
    const uint32_t start = count_now();
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(probe_packet), sizeof SSF_PACKET);
    volatile struct ssf_packet *const p = UncachedAddr(&SSF_PACKET);
    memset((void *)p, 0, offsetof(struct ssf_packet, rows));
    p->magic = SSF_MAGIC;
    p->version = 2;
    p->phases = SSF_PHASES_PER_ORDER * SSF_ORDERS;
    p->expected = SSF_ROWS;
    p->stride = sizeof *p->rows;
    p->code = SSF_CODE + SSF_LINE;
    p->target = SSF_TARGET;
    p->victim = SSF_VICTIM;
    p->saved_word = uncached_scratch()->saved[0];
    p->dma_source = physical(uncached_scratch()->saved);
    /* A preceding busy-write test can leave SI_ERROR set. ACK does not
       clear it. Grade changes to the inherited bit in each status sample. */
    p->initial_status = si[SI_STATUS];
    const uint32_t error = p->initial_status & SI_ERROR;
    const unsigned profile = accu_test_argument();

    uint32_t origin;
    if (ssf_end - ssf_image != SSF_CODE_BYTES / 4 || accu_refresh_devices_busy() ||
        !(refresh_read(0xa4700010) & SSF_REFRESH) ||
        !accu_probe_quiet_ntsc_video() || !accu_rdp_entry_phase(&origin)) {
        p->flags = SSF_BAD_SETUP;
        accu_exact(result, p->flags, 0);
        accu_after_cleanup(ssf_capture);
        return;
    }
    if (profile == SSL_FORWARD || profile == SSL_REVERSE) {
        ssl_run(result, profile, origin, p->saved_word, p->initial_status);
        return;
    }
    if (profile) {
        accu_after_cleanup(sfo_capture);
        accu_exact(result, 0, 0);
        volatile struct sfo_packet *const overlap = UncachedAddr(ACCU_SCRATCH(probe_packet));
        const uint32_t original = p->saved_word, initial_status = p->initial_status;
        sfo_run(result, overlap, profile, origin, original, initial_status);
        if (profile == SFE_SCOPE && !changed_packet) {
            const size_t used = offsetof(struct sfo_packet, rows) + overlap->count * sizeof *overlap->rows;
            volatile struct sfe_packet *const fetch = (volatile void *)((volatile uint8_t *)overlap + used);
            accu_after_cleanup(sfe_capture_scope);
            sfe_run(result, fetch, SFE_SCOPE, origin, original, initial_status);
            if (!changed_packet && !fetch->flags) {
                volatile struct spt_packet *const poll =
                    (volatile void *)((volatile uint8_t *)fetch + sfe_packet_bytes(fetch));
                accu_after_cleanup(spt_capture);
                spt_run(result, poll, origin, original, initial_status);
                if (!changed_packet && poll->count == poll->expected) {
                    volatile struct ssa_packet *const shot =
                        (volatile void *)((volatile uint8_t *)poll + spt_bytes(poll));
                    struct accu_result shot_result;
                    accu_after_cleanup(ssa_capture);
                    ssa_run(&shot_result, shot, origin, original, initial_status);
                    if ((result->kind == ACCU_EQUAL ||
                         (accu_has_timing(result) && !accu_outside(result))) &&
                        (shot_result.kind == ACCU_DIFFERENT ||
                         (accu_has_timing(&shot_result) && accu_outside(&shot_result))))
                        *result = shot_result;
                }
            }
        }
        return;
    }
    accu_after_cleanup(ssf_capture);
    p->origin = origin;
    p->vi_sync = refresh_read(0xa440001c);
    p->vi_leap = refresh_read(0xa4400020);
    accu_install_code(ACCU_SCRATCH(ssf_code), ssf_image, SSF_CODE_BYTES);
    bool settled = true;
    for (unsigned order = 0; order < SSF_ORDERS && settled; ++order) {
        for (unsigned i = 0; i < SSF_VISITS; ++i) {
            const unsigned cell = order ? SSF_VISITS - 1 - i : i;
            const unsigned group = cell / (SSF_ARMS * SSF_CUTS);
            const unsigned phase = group % SSF_PHASES_PER_ORDER;
            volatile struct ssf_row *const r = &p->rows[p->count];
            *r = (struct ssf_row){.order = order, .phase = 2 * phase + order,
                .shape = group / SSF_PHASES_PER_ORDER, .arm = cell / SSF_CUTS % SSF_ARMS,
                .cut = cell % SSF_CUTS, .sample.origin = origin};
            ssf_measure(r, p->saved_word, error);
            p->flags |= r->flags;
            ++p->count;
            settled = !changed_packet && !(r->flags & SSF_BAD_SETTLE);
            /* Check the whole restored packet once per three direct
               shots, while all device and cache timing is outside the cut. */
            if (settled && r->arm == SSF_DIRECT && r->cut == (order ? SSF_BEFORE : SSF_PAIR)) {
                for (unsigned word = 0; word < WORDS; ++word)
                    if (pif_ram[word] != uncached_scratch()->saved[word]) {
                        changed_packet = true;
                        p->flags |= SSF_BAD_WORDS;
                        settled = false;
                    }
            }
            if (!settled)
                break;
        }
    }
    if (p->count != p->expected && !p->flags)
        p->flags |= SSF_BAD_SETUP;
    ssf_score(result, p);
    if (!p->flags) {
        /* Preserve the SSF1 raw packet. RUN 2871 3 exports the same
           compact dependency and spacing checks in the SFO1 format. */
        volatile struct sfo_packet *const compact =
            UncachedAddr(ACCU_SCRATCH(probe_packet) + SFO_COMPACT_OFFSET);
        sfo_run(result, compact, SFO_COMPACT, origin, p->saved_word, p->initial_status);
        if (!changed_packet) {
            /* SFO1 has scored its compact visits. Reuse its scratch for
               the SFE1 suffix, leaving all preceding SSF1 bytes intact. */
            volatile struct sfe_packet *const fetch =
                UncachedAddr(ACCU_SCRATCH(probe_packet) + SFE_COMPACT_OFFSET);
            struct accu_result fetch_result;
            accu_exact(&fetch_result, 0, 0);
            accu_after_cleanup(sfe_capture_default);
            sfe_run(&fetch_result, fetch, SFE_COMPACT, origin, p->saved_word, p->initial_status);
            if (fetch_result.kind == ACCU_DIFFERENT ||
                (accu_has_timing(&fetch_result) && accu_outside(&fetch_result)))
                *result = fetch_result;
        }
    }
    p->elapsed = count_now() - start;
}

#undef SSF_PACKET

static const struct accu_parameter_range ssf_ranges[] = {
    {SFO_FORWARD, SFO_REVERSE, 1, "Serial refill reciprocal scope"},
    {SFE_SCOPE, SFE_SCOPE, 1, "Serial fetch and sample aperture"},
    {SSL_FORWARD, SSL_REVERSE, 1, "SI write slot and local interrupt sample"},
};

static const struct accu_parameters ssf_parameters = {
    .ranges = ssf_ranges,
    .range_count = sizeof ssf_ranges / sizeof ssf_ranges[0],
};

const struct accu_test_meta accu_meta_2871 = {.parameters = &ssf_parameters};
