#include "hit_writeback_fetch_layout.h"
#include "cpu/count_phase.h"
#include "rdp/rdp_test.h"

enum {
    HWF_ID = 2531, HWF_SCOPE = 3, HWF_MAGIC = 0x48574631, /* HWF1 */
    HWF_LOCAL = 0x08320, HWF_REMOTE = 0x86320, HWF_DWELL = 160, HWF_PHASES = 3,
    HWF_LINES = 3, HWF_GUARD = 16, HWF_CHUNK = 32,
};
enum { HWF_NOP, HWF_CLEAN, HWF_DIRTY, HWF_OPS };
enum { HWF_NOW, HWF_I, HWF_D, HWF_PRIME_I, HWF_PRIME_D, HWF_PROBES = 3 };
enum {
    HWF_SINGLE = 2 * 3 * HWF_OPS * 2 * HWF_PROBES,
    HWF_PRIMERS = 2 * 2 * 2,
    HWF_TRAINS = 2 * HWF_OPS * 2,
    HWF_ARMS = HWF_SINGLE + HWF_PRIMERS + HWF_TRAINS,
    HWF_ROWS = VISITS * PROFILES * HWF_PHASES * HWF_ARMS,
};

struct hwf_arm { uint32_t bank, slot, operation, cold, probe, train; };
struct hwf_plan { uint32_t data, probe, cold, age, phase, dirty, gap, phase_origin; };
struct hwf_trace {
    uint32_t lo, hi, ri_before, ri_prior, ri_after, backing;
    uint32_t open[3], pre, first[3], read[3], close[3], value;
    uint32_t tags_pre[6], tags_post[6];
};
struct hwf_row {
    uint32_t visit, age, phase, arm, flags, backing_errors;
    struct hwf_trace time;
};
struct hwf_packet {
    uint32_t magic, version, profile, count, expected, stride, flags, elapsed;
    uint32_t code, follow, local, remote;
    struct bus saved, before, after, restored;
    uint32_t phase_origin;
    struct hwf_row rows[HWF_ROWS];
};

enum {
    ACCU_hwf_code_OFFSET = HCM_CODE_OFFSET, ACCU_hwf_code_BYTES = HWF_CODE_BYTES,
    ACCU_hwf_local_OFFSET = HWF_LOCAL - 2 * HWF_STEP - HWF_GUARD,
    ACCU_hwf_local_BYTES = 2 * HWF_STEP + HWF_GUARD + HWF_CHUNK,
    ACCU_hwf_remote_OFFSET = HWF_REMOTE - 2 * HWF_STEP - HWF_GUARD,
    ACCU_hwf_remote_BYTES = ACCU_hwf_local_BYTES,
};
ACCU_SCRATCH_CHECK(hwf_code, HWF_CODE_BYTES, 32);
ACCU_SCRATCH_CHECK(hwf_local, ACCU_hwf_local_BYTES, 16);
ACCU_SCRATCH_CHECK(hwf_remote, ACCU_hwf_remote_BYTES, 16);
ACCU_SCRATCH_BEFORE(hwf_code, hwf_local);
ACCU_SCRATCH_BEFORE(hwf_local, hwf_remote);
ACCU_SCRATCH_BEFORE(hwf_remote, probe_packet);
_Static_assert((HWF_LOCAL & 0x7ff) == HWF_FOLLOW && (HWF_REMOTE & 0x7ff) == HWF_FOLLOW &&
               ((ACCU_SCRATCH_BASE + HWF_LOCAL) >> 20) == HCM_CODE >> 20 &&
               ((ACCU_SCRATCH_BASE + HWF_REMOTE) >> 20) != HCM_CODE >> 20 && HWF_DUMMY + 32 <= HWF_CODE_BYTES,
               "HWF1 cross-page equal-offset placements");
_Static_assert(offsetof(struct hwf_plan, gap) == HWF_PLAN_GAP &&
               offsetof(struct hwf_plan, phase_origin) == HWF_PLAN_ORIGIN &&
               sizeof(struct hwf_trace) == HWF_TRACE_BYTES && offsetof(struct hwf_trace, read) == HWF_READ &&
               offsetof(struct hwf_trace, tags_post) == HWF_TAGS_POST && sizeof(struct hwf_row) == 152 &&
               offsetof(struct hwf_packet, rows) == 180 && sizeof(struct hwf_packet) <= ACCU_probe_packet_BYTES,
               "HWF1 sampler and retained packet layout");

#define HWF_PACKET (*(volatile struct hwf_packet *)UncachedAddr(ACCU_SCRATCH(probe_packet)))
extern const uint32_t hwf_image[], hwf_end[], hwf_write[], hwf_early0[], hwf_early1[], hwf_prime[], hwf_ops[];
typedef void hwf_worker(volatile struct hwf_trace *, const struct hwf_plan *);

static struct hwf_arm hwf_arm(unsigned n)
{
    if (n < HWF_SINGLE) {
        const unsigned probe = n % HWF_PROBES;
        n /= HWF_PROBES;
        return (struct hwf_arm){n / (2 * HWF_OPS * 3), n / (2 * HWF_OPS) % 3,
                                n / 2 % HWF_OPS, n % 2, probe, 0};
    }
    n -= HWF_SINGLE;
    if (n < HWF_PRIMERS)
        return (struct hwf_arm){n / 4, 1, HWF_NOP, n / 2 % 2, HWF_PRIME_I + n % 2, 0};
    n -= HWF_PRIMERS;
    return (struct hwf_arm){n / (2 * HWF_OPS), 1, n / 2 % HWF_OPS, n % 2, HWF_NOW, 1};
}

static unsigned hwf_word_errors(uint32_t base, unsigned written, bool fill_data)
{
    unsigned errors = 0;
    for (unsigned line = 0; line < HWF_LINES; ++line) {
        const uint32_t address = base - (HWF_LINES - 1 - line) * HWF_STEP;
        volatile uint32_t *const ptr = (void *)(uintptr_t)((address - HWF_GUARD) | 0x20000000u);
        if (fill_data)
            data_cache_hit_writeback_invalidate((void *)(uintptr_t)(address - HWF_GUARD), HWF_GUARD + HWF_CHUNK);
        for (unsigned word = 0; word < (HWF_GUARD + HWF_CHUNK) / 4; ++word) {
            const uint32_t original = seed(address - HWF_GUARD + 4 * word);
            if (fill_data)
                ptr[word] = original;
            else
                errors += ptr[word] != ((written & (1u << line)) && word == HWF_GUARD / 4 ? HCM_DIRTY_WORD : original);
        }
    }
    return errors;
}

static void hwf_install(struct hwf_arm arm, unsigned bytes)
{
    uint32_t code[HWF_CODE_BYTES / 4];
    memcpy(code, hwf_image, bytes);
    if (arm.operation != HWF_NOP) {
        code[hwf_write - hwf_image + arm.slot] = hwf_ops[0];
        if (arm.train) {
            code[hwf_early0 - hwf_image] = hwf_ops[1];
            code[hwf_early1 - hwf_image] = hwf_ops[2];
        }
    }
    if (arm.probe >= HWF_PRIME_I)
        code[hwf_prime - hwf_image] = hwf_ops[3];
    accu_install_code(ACCU_SCRATCH(hwf_code), code, bytes);
}

static bool hwf_clocks(const volatile uint32_t *start, const volatile uint32_t *end, uint32_t *value)
{
    const uint32_t stamp[] = {start[0], start[1], start[2], end[0], end[1], end[2]};
    return accu_count_phase_cycles(stamp, value);
}

static void hwf_measure(volatile struct hwf_row *r, struct hwf_arm arm)
{
    const uint32_t data = ACCU_SCRATCH_BASE + (arm.bank ? HWF_REMOTE : HWF_LOCAL);
    const bool code_probe = arm.probe == HWF_I || arm.probe == HWF_PRIME_I;
    const uint32_t probe = code_probe ? HCM_CODE + HWF_FOLLOW : data;
    const uint32_t dirty = arm.operation == HWF_CLEAN ? 0 : arm.train ? 7 : 4;
    const uint32_t written = arm.operation == HWF_DIRTY ? dirty : 0;
    const struct hwf_plan plan = {data, probe | 0x20000000u, HCM_CODE + (arm.cold ? HWF_FOLLOW : HWF_DUMMY),
                                  r->age, r->phase, dirty, arm.probe == HWF_NOW ? 0 : HWF_DWELL, HWF_PACKET.phase_origin};
    hwf_word_errors(data, 0, true);
    ((hwf_worker *)ACCU_SCRATCH(hwf_code))(&r->time, &plan);

    const volatile struct hwf_trace *const t = &r->time;
    const uint32_t age = t->open[2] - t->hi;
    uint32_t first, ordered;
    if ((t->ri_before & (BANK | ENABLE)) != (BANK | ENABLE) || (t->ri_before ^ t->ri_prior) != BANK ||
        ((t->ri_before ^ HWF_PACKET.before.ri) & ~BANK) || t->ri_before != t->ri_after ||
        !((t->hi - t->lo) && t->hi - t->lo <= 80) || age < r->age || age > r->age + 96 ||
        2 * ((t->open[2] - plan.phase_origin) % 3) + (t->open[1] - t->open[0] - 1) != r->phase ||
        !hwf_clocks(t->open, t->first, &first) || first > 512 ||
        !hwf_clocks(t->read, t->close, &ordered) || ordered > 256 ||
        t->read[2] - t->first[2] < plan.gap || t->read[2] - t->first[2] > plan.gap + 128)
        r->flags |= BAD_PHASE;
    for (unsigned i = 0; i < HWF_LINES; ++i) {
        const uint32_t itag = tag(HCM_CODE + HWF_LINE + i * 32, I_VALID);
        const uint32_t dtag = tag(data - (HWF_LINES - 1 - i) * HWF_STEP, D_VALID);
        const uint32_t pre = t->tags_pre[i] & TAG_MASK;
        if ((arm.cold && i == 1 ? (pre & I_VALID) != 0 : pre != itag) ||
            (t->tags_post[i] & TAG_MASK) != itag || (t->tags_pre[3 + i] & TAG_MASK) != dtag ||
            (t->tags_post[3 + i] & TAG_MASK) != dtag)
            r->flags |= BAD_TAG;
    }
    const uint32_t expected = code_probe ? hwf_image[HWF_FOLLOW / 4] : written ? HCM_DIRTY_WORD : seed(data);
    r->backing_errors = hwf_word_errors(data, written, false);
    if (t->backing != seed(data) || t->value != expected || r->backing_errors)
        r->flags |= BAD_BACKING;
}

static bool hwf_compact_arm(struct hwf_arm arm)
{
    return arm.probe < HWF_PRIME_I && (arm.slot != 0 || arm.probe == HWF_NOW);
}

static int hwf_first_expected(struct hwf_arm arm, unsigned phase)
{
    static const uint8_t dirty_cold[2][3][3] = {
        {{104, 104, 105}, {106, 105, 105}, {75, 75, 76}},
        {{97, 96, 97}, {98, 98, 97}, {75, 75, 76}},
    };
    static const uint8_t train_cold[2][3] = {{130, 129, 129}, {122, 122, 121}};
    if (arm.operation == HWF_NOP)
        return arm.cold ? 65 + (phase == 2) : 22;
    if (arm.operation == HWF_CLEAN) {
        if (arm.train)
            return arm.cold ? 77 + (phase == 2) : 34;
        return arm.cold ? 69 + (phase == (arm.slot == 2 ? 2 : 0)) : 26;
    }
    if (arm.train)
        return arm.cold ? train_cold[arm.bank][phase] : 52;
    return arm.cold ? dirty_cold[arm.bank][arm.slot][phase] : 32;
}

static int hwf_read_expected(struct hwf_arm arm)
{
    const int slow = arm.bank ? 46 : 43;
    const bool dirty = arm.operation == HWF_DIRTY;
    const bool data_last = dirty && (!arm.cold || arm.slot == 2);
    if (arm.probe == HWF_PRIME_I)
        return arm.bank ? 35 : 43;
    if (arm.probe == HWF_PRIME_D)
        return 35;
    if (arm.probe == HWF_I)
        return data_last && !arm.bank ? 46 : 35;
    if (!dirty || (!arm.bank && !data_last))
        return slow;
    if (arm.probe == HWF_NOW && !arm.cold && arm.train)
        return arm.bank ? 39 : 36;
    if (arm.probe == HWF_NOW && arm.bank && arm.slot == 2)
        return 36;
    return 35;
}

static bool hwf_aperture(const volatile struct hwf_row *const arms[4])
{
    uint32_t lower = 0, upper = UINT32_MAX;
    for (unsigned i = 0; i < 4; ++i) {
        const volatile struct hwf_trace *const t = &arms[i]->time;
        if (t->ri_before != arms[0]->time.ri_before)
            return false;
        const uint32_t lo = t->open[2] - t->hi, hi = t->open[2] - t->lo;
        if (lower < lo)
            lower = lo;
        if (upper > hi)
            upper = hi;
    }
    return lower <= upper;
}

static void hwf_score(struct accu_result *result, volatile struct hwf_packet *p)
{
    const unsigned phases = p->profile ? HWF_PHASES : 1;
    const unsigned groups = VISITS * (p->profile ? PROFILES : 1);
    const unsigned rows = p->count / groups;
    for (unsigned base = 0; base < p->count; base += rows) {
        const volatile struct hwf_row *cells[HWF_ARMS][HWF_PHASES] = {0};
        for (unsigned i = 0; i < rows; ++i) {
            const volatile struct hwf_row *const r = &p->rows[base + i];
            const struct hwf_arm arm = hwf_arm(r->arm);
            const volatile struct hwf_trace *const t = &r->time;
            const unsigned phase = r->phase / 2;
            cells[r->arm][phase] = r;
            uint32_t first = 0, ordered = 0, total = 0;
            hwf_clocks(t->open, t->first, &first);
            hwf_clocks(t->read, t->close, &ordered);
            hwf_clocks(t->open, t->close, &total);
            const int first_expected = hwf_first_expected(arm, phase);
            const int read_expected = hwf_read_expected(arm);
            const int pre = arm.train && arm.operation != HWF_NOP ? (arm.operation == HWF_DIRTY ? 19 : 13) : 9;
            const int gap = arm.probe == HWF_NOW ? 21 : arm.probe >= HWF_PRIME_I ? 387 + 3 * arm.bank : 347;
            accu_timing_check(result, first, first_expected, first_expected);
            accu_timing_check(result, 2 * (t->pre - t->open[2]), 2 * pre, 2 * pre);
            accu_timing_check(result, ordered, read_expected, read_expected + 1);
            accu_timing_check(result, total - first - ordered, gap, gap + (arm.probe >= HWF_PRIME_I));
        }
        for (unsigned index = 0; index < HWF_ARMS; ++index) {
            const struct hwf_arm arm = hwf_arm(index);
            if (!cells[index][0] || arm.operation == HWF_NOP || arm.cold)
                continue;
            const unsigned step = arm.train ? 1 : HWF_PROBES;
            const unsigned control = index - 2 * step * arm.operation;
            for (unsigned phase = 0; phase < phases; ++phase) {
                const volatile struct hwf_row *const quartet[] = {
                    cells[control][phase], cells[control + step][phase], cells[index][phase], cells[index + step][phase],
                };
                if (!hwf_aperture(quartet)) {
                    p->flags |= BAD_PHASE;
                    continue;
                }
                int32_t sampled[4], expected[4];
                for (unsigned i = 0; i < 4; ++i) {
                    const volatile struct hwf_trace *const t = &quartet[i]->time;
                    uint32_t first = 0;
                    hwf_clocks(t->open, t->first, &first);
                    sampled[i] = first;
                    expected[i] = hwf_first_expected(hwf_arm(quartet[i]->arm), phase);
                }
                const int32_t delta = (sampled[3] - sampled[2]) - (sampled[1] - sampled[0]);
                const int32_t reference = (expected[3] - expected[2]) - (expected[1] - expected[0]);
                accu_timing_check(result, delta, reference, reference);
            }
        }
    }
}

static void hwf_capture(struct accu_result *result)
{
    volatile struct hwf_packet *const p = &HWF_PACKET;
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
            hwf_score(result, p);
            if (p->flags)
                accu_exact(result, p->flags, 0);
            else if (accu_outside(result))
                p->flags |= BAD_TIMING;
        }
    }
    accu_probe_capture(p->profile ? ID : HWF_ID, ACCU_SCRATCH(probe_packet),
                       offsetof(struct hwf_packet, rows) + p->count * sizeof(struct hwf_row));
}

static void __attribute__((noipa)) hwf_run(struct accu_result *result, bool full)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    uint8_t arms[HWF_ARMS];
    unsigned arm_count = 0;
    for (unsigned i = 0; i < HWF_ARMS; ++i)
        if (full || hwf_compact_arm(hwf_arm(i)))
            arms[arm_count++] = i;
    const unsigned phases = full ? HWF_PHASES : 1;
    const unsigned cells = arm_count * phases * (full ? PROFILES : 1);
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(probe_packet), sizeof HWF_PACKET);
    volatile struct hwf_packet *const p = &HWF_PACKET;
    /* Initialize only the header. Each row is initialized before use.
       Assigning the whole volatile packet can put a copy of the RAW arena
       on the guarded stack. */
    p->magic = HWF_MAGIC;
    p->version = 2;
    p->profile = full ? HWF_SCOPE : 0;
    p->count = 0;
    p->expected = VISITS * cells;
    p->stride = sizeof(struct hwf_row);
    p->flags = 0;
    p->elapsed = TICKS_READ();
    p->code = HCM_CODE;
    p->follow = HCM_CODE + HWF_FOLLOW;
    p->local = ACCU_SCRATCH_BASE + HWF_LOCAL;
    p->remote = ACCU_SCRATCH_BASE + HWF_REMOTE;
    p->saved = snapshot();
    p->before = (struct bus){0};
    p->after = (struct bus){0};
    p->phase_origin = 0;
    accu_probe_save_video();
    accu_on_cleanup(accu_probe_restore_video);
    accu_after_cleanup(hwf_capture);
    const unsigned bytes = (hwf_end - hwf_image) * sizeof(uint32_t);
    if (p->saved.busy || bytes > HWF_CODE_BYTES || !accu_probe_quiet_ntsc_video()) {
        p->flags = BAD_SETUP;
        return;
    }
    p->before = snapshot();
    uint32_t origin;
    /* Count can be written by another test without changing the RCP clock. */
    if (!quiet(&p->before) || ((p->before.ri ^ p->saved.ri) & ~BANK) || !accu_rdp_entry_phase(&origin)) {
        p->flags = BAD_SETUP;
        return;
    }
    p->phase_origin = origin;
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned i = 0; i < cells; ++i) {
            const unsigned n = visit ? cells - 1 - i : i;
            const unsigned index = arms[n / phases % arm_count];
            const struct hwf_arm arm = hwf_arm(index);
            if (i % phases == 0)
                hwf_install(arm, bytes);
            volatile struct hwf_row *const r = &p->rows[p->count++];
            *r = (struct hwf_row){.visit = visit, .age = leads[n / (phases * arm_count)],
                                  .phase = 2 * (n % phases), .arm = index};
            hwf_measure(r, arm);
            p->flags |= r->flags;
            if (r->flags & BAD_PHASE)
                goto finish;
        }
finish:
    p->after = snapshot();
    if (!quiet(&p->after) || ((p->after.ri ^ p->before.ri) & ~BANK))
        p->flags |= BAD_SETUP;
    accu_exact(result, p->flags, 0);
}

static void hwf_compact(struct accu_result *result) { hwf_run(result, false); }
