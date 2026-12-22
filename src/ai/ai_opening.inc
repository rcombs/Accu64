#include "ai_opening_layout.h"

#define AOC_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.122.ai_opening")))
#define AOC_DATA __attribute__((section(".rodata.accu64.after_scopes.final.122.ai_opening")))

enum {
    AOC_SCOPE = 6, AOC_REVERSE = 7, AOC_MAGIC = 0x414f4331, /* AOC1 */
    AOC_BYTES = 128, AOC_GUARD_BYTES = 16, AOC_LIMIT = 120000,
    AOC_BANK = 0x10000, AOC_REFRESH = 0x20000,
};
enum { AOC_SAME, AOC_REMOTE, AOC_ZERO_SAME, AOC_ZERO_REMOTE, AOC_NO_LOAD };
static const uint16_t aoc_leads[] AOC_DATA = {384, 1024};
static const uint8_t aoc_gaps[] AOC_DATA = {0, 2, 4, 6, 8, 10, 12, 16, 20, 24, 28, 32, 34, 36, 38, 40, 48, 56, 64, 80, 96, 128};
static const uint8_t aoc_tap_gaps[] AOC_DATA = {0, 4, 16, 32, 48, 64, 96};
static const uint8_t aoc_taps[] AOC_DATA = {1, 12, 18, 20, 22, 24, 26, 28, 30, 32, 34, 36, 38, 40, 48, 56, 72, 96, 160};
enum {
    AOC_CPU_ROWS = 4 * sizeof aoc_gaps,
    AOC_CUT_ROWS = (2 * sizeof aoc_tap_gaps + 1) * sizeof aoc_taps,
    AOC_PER_LEAD = AOC_CPU_ROWS + AOC_CUT_ROWS,
    AOC_PER_VISIT = AOC_PER_LEAD * (sizeof aoc_leads / sizeof *aoc_leads),
    AOC_ROWS = VISITS * AOC_PER_VISIT,
};

struct aoc_sample {
    struct bracket count;
    uint32_t word;
};
struct aoc_live {
    uint32_t lead, bytes, probe, tap_age;
    struct bracket edge;
    uint32_t ri[2];
    struct aoc_sample dac;
    uint32_t primes[2];
    struct bracket write;
    struct aoc_sample load, len;
    uint32_t ri_after, done;
};
struct aoc_row {
    uint32_t visit, lead, gap, kind, tap_age, bytes, failed;
    struct aoc_live trace;
    struct reading settled;
    struct bracket acknowledge;
    uint32_t mi_after;
};
struct aoc_packet {
    uint32_t magic, version, stride, profile, expected, complete, failed, elapsed;
    uint32_t code, offer_pc, pad_pc, source, near, remote, rate, depth, guard_errors;
    uint32_t vi[4], peers_before[DEVICES], peers_after[DEVICES];
    struct aoc_row rows[AOC_ROWS];
};
#define AOC_WORK (*(struct aoc_live *)ACCU_SCRATCH(isolated_fill_live))
#define AOC_RUNNING_CODE ACCU_SCRATCH(paced_wrap_code)
#define AOC_PACKET (*(struct aoc_packet *)ACCU_SCRATCH(probe_packet))

static volatile const uint32_t *const aoc_ri = (void *)0xa4700010u;
extern const uint32_t aoc_image[], aoc_end[], aoc_pad[], aoc_after[], aoc_load[], aoc_sham[], aoc_offer[];

_Static_assert(AOC_SOURCE == ACCU_SCRATCH_BASE + ACCU_ai_pcm_OFFSET + PCM_STRIDE &&
               ((AOC_NEAR ^ AOC_SOURCE) >> 11) && !((AOC_NEAR ^ AOC_SOURCE) >> 20) &&
               ((AOC_OTHER ^ AOC_SOURCE) >> 20) &&
               AOC_OTHER - AOC_GUARD_BYTES >= ACCU_SCRATCH_BASE + ACCU_semantic_data_OFFSET &&
               AOC_OTHER + AOC_GUARD_BYTES < ACCU_SCRATCH_BASE + ACCU_semantic_data_OFFSET + ACCU_semantic_data_BYTES &&
               AOC_NEAR - AOC_GUARD_BYTES > AOC_SOURCE + AOC_BYTES + AOC_GUARD_BYTES &&
               AOC_NEAR + AOC_GUARD_BYTES < AOC_SOURCE + PCM_STRIDE,
               "AOC1 guarded PCM and separate row primers");
_Static_assert(sizeof AOC_WORK == AOC_LIVE_BYTES && sizeof AOC_WORK <= ACCU_isolated_fill_live_BYTES &&
               offsetof(struct aoc_live, edge) == AOC_EDGE && offsetof(struct aoc_live, write) == AOC_WRITE &&
               offsetof(struct aoc_live, load) == AOC_LOAD && offsetof(struct aoc_live, len) == AOC_LEN &&
               offsetof(struct aoc_live, done) == AOC_DONE &&
               sizeof(struct aoc_row) == 160 && offsetof(struct aoc_packet, rows) == 116 &&
               sizeof AOC_PACKET <= ACCU_probe_packet_BYTES, "AOC1 packet and sampler layout");

AOC_CODE static uint32_t aoc_word(uintptr_t address, int offset, unsigned bytes)
{
    return offset >= 0 && offset < (int)bytes ? 0 : GUARD ^ (address + offset);
}

AOC_CODE static unsigned aoc_memory(bool verify)
{
    const uintptr_t addresses[] = {AOC_SOURCE, AOC_NEAR, AOC_OTHER};
    unsigned errors = 0;
    for (unsigned i = 0; i < sizeof addresses / sizeof *addresses; ++i) {
        const uintptr_t addr = addresses[i];
        const unsigned bytes = i ? 0 : AOC_BYTES;
        uint32_t *const cached = (void *)addr;
        volatile const uint32_t *const uncached = UncachedAddr(cached);
        for (int offset = -AOC_GUARD_BYTES; offset < (int)bytes + AOC_GUARD_BYTES; offset += 4) {
            const uint32_t word = aoc_word(addr, offset, bytes);
            if (verify)
                errors += uncached[offset / 4] != word;
            else
                cached[offset / 4] = word;
        }
        if (!verify)
            data_cache_hit_writeback_invalidate(cached - AOC_GUARD_BYTES / 4, bytes + 2 * AOC_GUARD_BYTES);
    }
    return errors;
}

AOC_CODE static void aoc_install(unsigned gap, bool cpu)
{
    uint32_t image[ACCU_paced_wrap_code_BYTES / 4];
    const unsigned bytes = 4 * (aoc_end - aoc_image);
    const unsigned slot = aoc_pad - aoc_image + gap;
    memcpy(image, aoc_image, bytes);
    memcpy(&image[slot], aoc_load, 4 * sizeof(uint32_t));
    if (!cpu)
        image[slot + 1] = *aoc_sham;
    /* Fixed BEQ $zero,$zero over the unused, resident portion of the sled. */
    image[slot + 4] = 0x10000000u | ((aoc_after - aoc_image - slot - 5) & 0xffff);
    accu_install_code(AOC_RUNNING_CODE, image, bytes);
}

AOC_CODE static void aoc_arm(struct aoc_row *r, unsigned cell)
{
    if (cell < AOC_CPU_ROWS) {
        r->gap = aoc_gaps[cell / 4];
        r->kind = AOC_SAME + cell % 4;
    } else {
        const unsigned cut = (cell - AOC_CPU_ROWS) / sizeof aoc_taps;
        r->tap_age = aoc_taps[(cell - AOC_CPU_ROWS) % sizeof aoc_taps];
        r->kind = cut ? AOC_SAME + (cut - 1) % 2 : AOC_NO_LOAD;
        r->gap = cut ? aoc_tap_gaps[(cut - 1) / 2] : 0;
    }
    r->bytes = r->kind == AOC_ZERO_SAME || r->kind == AOC_ZERO_REMOTE ? 0 : AOC_BYTES;
}

AOC_CODE static unsigned aoc_measure(struct aoc_row *r)
{
    const struct reading entry = sample(0);
    if (!idle(&entry) || (entry.mi & MI_AI))
        return BAD_QUEUE;
    const bool cpu = r->kind != AOC_NO_LOAD;
    const uintptr_t address = (r->kind == AOC_REMOTE || r->kind == AOC_ZERO_REMOTE) ? AOC_OTHER : AOC_NEAR;
    aoc_install(r->gap, cpu);
    ai[AI_ADDR] = PhysicalAddr((void *)AOC_SOURCE);
    sync_bus();
    AOC_WORK = (struct aoc_live){.lead = r->lead, .bytes = r->bytes, .probe = address | 0x20000000u, .tap_age = r->tap_age};
    ((void (*)(struct aoc_live *, void *))AOC_RUNNING_CODE)(&AOC_WORK, AOC_RUNNING_CODE);
    r->trace = AOC_WORK;
    const struct aoc_live *const c = &r->trace;
    if (!c->done)
        return BAD_PHASE | BAD_TIMEOUT;

    do {
        r->settled = sample(0);
        if (idle(&r->settled) && (r->settled.mi & MI_AI))
            break;
        if (((r->settled.status | r->settled.confirmed) & FULL) ||
            r->settled.count.hi - c->write.lo >= AOC_LIMIT)
            return BAD_QUEUE | BAD_TIMEOUT;
    } while (true);
    r->acknowledge = ack(&ai[AI_STATUS], 0);
    r->mi_after = *mi;
    if ((r->mi_after & MI_AI) || r->acknowledge.hi - c->write.lo > AOC_LIMIT)
        return BAD_IRQ;

    unsigned failed = 0;
    const unsigned load_open = c->load.count.lo - c->write.hi;
    if (c->edge.hi == c->edge.lo || c->edge.hi - c->edge.lo > 96 ||
        !(c->ri[1] & AOC_BANK) || (c->ri[0] ^ c->ri[1]) != AOC_BANK || !(c->ri[1] & AOC_REFRESH) ||
        c->ri[1] != c->ri_after || c->write.lo - c->edge.hi - r->lead > 8 ||
        c->write.hi - c->write.lo != 1 || c->dac.count.hi - c->dac.count.lo > 64 ||
        c->write.lo - c->dac.count.hi > 128 || (c->dac.word & (BUSY | FULL)) ||
        load_open < r->gap / 2 || load_open > r->gap / 2 + 1 || c->load.count.hi - c->load.count.lo > 96 ||
        (r->tap_age && (c->len.count.lo - c->write.hi < r->tap_age || c->len.count.hi - c->len.count.lo > 96 ||
                        c->len.count.hi - c->write.lo > r->tap_age + 256 ||
                        (int32_t)(c->len.count.lo - c->load.count.hi) < 0)))
        failed |= BAD_PHASE;
    if (c->primes[0] != aoc_word(AOC_NEAR, 0, 0) || c->primes[1] != aoc_word(AOC_OTHER, 0, 0) ||
        c->load.word != (cpu ? aoc_word(address, 0, 0) : 0))
        failed |= BAD_GUARD;
    if (r->tap_age && (c->len.word < AOC_BYTES - 16 || c->len.word > AOC_BYTES || (c->len.word & 7)))
        failed |= BAD_AUDIO;
    return failed;
}

AOC_CODE static bool aoc_reverse(unsigned profile, unsigned visit)
{
    return (visit != 0) ^ (profile == AOC_REVERSE);
}

AOC_CODE static int aoc_load_count(const struct aoc_row *r)
{
    return r->trace.load.count.hi - r->trace.load.count.lo;
}

AOC_CODE static bool aoc_match(const struct aoc_row *same, int step)
{
    uint32_t first = 0, last = UINT32_MAX, early = UINT32_MAX, late = 0;
    for (int arm = AOC_SAME; arm <= AOC_ZERO_REMOTE; ++arm) {
        const struct aoc_live *const c = &(same + arm * step)->trace;
        const uint32_t lo = c->write.lo - c->edge.hi, hi = c->write.hi - c->edge.lo;
        const uint32_t open = c->load.count.lo - c->write.hi;
        if (lo > first)
            first = lo;
        if (hi < last)
            last = hi;
        if (open < early)
            early = open;
        if (open > late)
            late = open;
    }
    return first <= last && late - early <= 1;
}

AOC_CODE static unsigned aoc_grade_row(const struct aoc_row *r, int step)
{
    unsigned failed = 0;
    if (r->tap_age) {
        unsigned expected = 0;
        if (r->tap_age >= 34)
            expected = 112;
        else if (r->kind == AOC_NO_LOAD && r->tap_age == 1)
            expected = 128;
        else if ((r->kind == AOC_NO_LOAD && r->tap_age == 12) ||
                 (r->kind != AOC_NO_LOAD && r->gap <= 4 && r->tap_age == 1))
            expected = 120;
        if (expected && r->trace.len.word != expected)
            failed |= BAD_AUDIO;
    }
    if (r->kind == AOC_NO_LOAD)
        return failed;

    /* Both contention slopes fall by one Count per elapsed Count.
       Their start and the same-bank row cost are separate checks from
       the fast gates before, between and after those slopes. */
    int lo = 17;
    if (r->gap <= 2) {
        lo = 19 - r->gap / 2;
    } else if (r->bytes) {
        const int turn = r->kind == AOC_SAME ? 4 : 0;
        if (r->gap >= 8 && r->gap <= 32)
            lo = 30 - (r->gap - 8) / 2 + turn;
        else if (r->gap >= 40 && r->gap <= 56)
            lo = 26 - (r->gap - 40) / 2 + turn;
        else if (r->gap >= 34)
            lo += turn;
    }
    const int duration = aoc_load_count(r);
    bool timing = accu_timing_in_range(duration, lo, lo + 1);
    if (!r->tap_age && r->kind == AOC_SAME) {
        if (!aoc_match(r, step))
            failed |= BAD_PHASE;
        const int nearby = duration - aoc_load_count(r + AOC_ZERO_SAME * step);
        const int remote = aoc_load_count(r + AOC_REMOTE * step) - aoc_load_count(r + AOC_ZERO_REMOTE * step);
        if (r->gap == 8 || r->gap == 40) {
            const int minimum = r->gap == 8 ? 12 : 8;
            timing &= accu_timing_in_range(nearby, minimum + 4, minimum + 6);
            timing &= accu_timing_in_range(remote, minimum, minimum + 2);
        }
    }
    if (!timing)
        failed |= BAD_PHASE_TIME;
    return failed;
}

AOC_CODE static void ai_opening(struct accu_result *result, unsigned profile)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    if (!accu_probe_claim_ai_video(result))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    struct aoc_packet *const p = &AOC_PACKET;
    *p = (struct aoc_packet){.magic = AOC_MAGIC, .version = 1, .stride = sizeof(struct aoc_row), .profile = profile,
        .expected = AOC_ROWS, .elapsed = TICKS_READ(), .code = (uintptr_t)AOC_RUNNING_CODE,
        .offer_pc = (uintptr_t)AOC_RUNNING_CODE + 4 * (aoc_offer - aoc_image),
        .pad_pc = (uintptr_t)AOC_RUNNING_CODE + 4 * (aoc_pad - aoc_image),
        .source = PhysicalAddr((void *)AOC_SOURCE), .near = PhysicalAddr((void *)AOC_NEAR),
        .remote = PhysicalAddr((void *)AOC_OTHER), .rate = DACRATE, .depth = PRECISION};

    devices(p->peers_before);
    if (!quiet(p->peers_before) || !(*aoc_ri & AOC_REFRESH) ||
        4 * (aoc_end - aoc_image) > ACCU_paced_wrap_code_BYTES || !accu_probe_quiet_ntsc_video()) {
        p->failed = BAD_DEVICE;
        goto done;
    }
    p->vi[0] = vi[VI_CONTROL];
    p->vi[1] = vi[9];
    p->vi[2] = vi[10];
    p->vi[3] = vi[7];
    if (p->vi[0] || p->vi[1] || p->vi[2] != 0x03ff0000 || p->vi[3] != 3093) {
        p->failed = BAD_BEAM;
        goto done;
    }
    ai[AI_RATE] = DACRATE;
    ai[AI_BITRATE] = PRECISION;
    ai[AI_CONTROL] = 1;
    if (!drain_audio()) {
        p->failed = BAD_AUDIO;
        goto done;
    }
    (void)ack(&ai[AI_STATUS], 0);
    aoc_memory(false);

    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned i = 0; i < AOC_PER_VISIT; ++i) {
            const bool reverse = aoc_reverse(profile, visit);
            const unsigned slot = reverse ? AOC_PER_VISIT - 1 - i : i;
            struct aoc_row *const r = &p->rows[p->complete++];
            *r = (struct aoc_row){.visit = visit, .lead = aoc_leads[slot / AOC_PER_LEAD]};
            aoc_arm(r, slot % AOC_PER_LEAD);
            r->failed = aoc_measure(r);
            p->failed |= r->failed;
            if (r->failed & (BAD_TIMEOUT | BAD_QUEUE | BAD_IRQ))
                goto finish;
        }
finish:
    p->guard_errors = aoc_memory(true);
    if (p->guard_errors)
        p->failed |= BAD_GUARD;
    devices(p->peers_after);
    if (!quiet(p->peers_after))
        p->failed |= BAD_DEVICE;
    if (!p->failed)
        for (unsigned i = 0; i < p->complete; ++i) {
            struct aoc_row *const r = &p->rows[i];
            r->failed = aoc_grade_row(r, aoc_reverse(profile, r->visit) ? -1 : 1);
            p->failed |= r->failed;
        }
done:
    p->elapsed = TICKS_READ() - p->elapsed;
    accu_exact_scored(result, p->failed, BAD_PHASE_TIME);
    accu_probe_capture(ACCU_AI_FIFO_PHASE, p, offsetof(struct aoc_packet, rows) + p->complete * sizeof(struct aoc_row));
}
