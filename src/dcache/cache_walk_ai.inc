#define FIXTURE_BUFFER(name) ACCU_PROBE_BUFFER(name)
#define FIXTURE_CLEAR(name) ACCU_PROBE_CLEAR_BUFFERS(name)

#include "probe_devices.h"
#include "probe_capture.h"
#include "rdram_fixtures.h"

#include <rdk.h>
#include <stdint.h>

enum {
    MAGIC = 0x43574131, RECORDS = 128, STEPS = 4096, CACHE_BYTES = 8192,
    BANK_SHIFT = 2048, ARENA_BYTES = CACHE_BYTES + 2 * BANK_SHIFT + 16,
    VISITS = 4, STRIDES = 2, PLACEMENTS = 2, ORDERS = 2, MODES = 2, VI_REGS = 14,
    CONTROL = 0x13016, ORIGIN = 0x340000, DAC_RATE = 0x05f0, PCM_BYTES = 4096,
};
enum { AI_ADDR, AI_LEN, AI_CONTROL, AI_STATUS, AI_RATE, AI_BITRATE };
enum { STATE_SP, STATE_DP, STATE_PI, STATE_SI, STATE_CONTROL, STATE_HSTART, STATE_MI, DEVICES };
enum { BAD_REGION = 1, BAD_DEVICE = 2, BAD_AI = 4, BAD_PHASE = 8,
       BAD_SIGNAL = 16, BAD_DATA = 32, BAD_PCM = 64 };
#define BUSY UINT32_C(0x40000000)
#define FULL UINT32_C(0x80000000)
#define GUARD UINT32_C(0xa62c7d83)

static volatile uint32_t *const vi = (void *)0xa4400000u, *const ai = (void *)0xa4500000u;
static volatile const uint32_t *const mi = (void *)0xa4300008u;

static _Alignas(CACHE_BYTES) uint32_t arena[ARENA_BYTES / 4] FIXTURE_BUFFER(PROBE_WORKSPACE);
static _Alignas(CACHE_BYTES) uint32_t pcm[PCM_BYTES / 4 + 32] FIXTURE_BUFFER(PROBE_WORKSPACE);

struct reading { uint32_t lo, value, hi; };
struct edge { uint32_t lo, hi, previous, current; };
struct walk { uint32_t count, checksum, end, start; };

struct trial {
    uint32_t failed, submit_lo, submit_hi;
    struct edge launch, anchor;
    struct reading beam_before, len_before, len_after, beam_after;
    uint32_t status_before, status_after, mi_before, mi_after;
    struct walk warm, measured;
    uint32_t data_errors;
};
_Static_assert(sizeof(struct trial) == 144, "USB trial layout");

struct packet {
    uint32_t magic, version, ready, failed, tv, completed, base, pcm_addr, entry_ai,
             pcm_errors, drained, rate, code, steps;
    uint32_t vi[VI_REGS], devices_before[DEVICES], devices_after[DEVICES];
    struct trial trials[VISITS][STRIDES][PLACEMENTS][ORDERS][MODES];
};
_Static_assert(sizeof(struct packet) == 9384, "USB layout");
#define storage (*(struct packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof storage <= ACCU_probe_packet_BYTES, "Probe packet scratch capacity");
extern void accu_cpu_weighted_walk(uint32_t *, volatile struct walk *);

static void sync_bus(void)
{
    __asm__ volatile("sync" ::: "memory");
}

static void read_devices(volatile uint32_t out[DEVICES])
{
    static volatile const uint32_t *const regs[DEVICES] = {
        (void *)0xa4040010, (void *)0xa410000c, (void *)0xa4600010,
        (void *)0xa4800018, (void *)0xa4400000, (void *)0xa4400024, (void *)0xa4300008,
    };
    for (unsigned i = 0; i < DEVICES; ++i)
        out[i] = *regs[i];
}

static bool quiet(const volatile uint32_t state[DEVICES])
{
    return (state[STATE_SP] & 0xd) == 1 && !(state[STATE_DP] & 0x740) &&
           !((state[STATE_PI] | state[STATE_SI]) & 3) &&
           state[STATE_CONTROL] == CONTROL && state[STATE_HSTART] == 0;
}

static void configure_video(volatile uint32_t out[VI_REGS])
{
    const uint32_t mode[VI_REGS] = {
        CONTROL, ORIGIN, 320, 2, 0, 0x03e52239, 525, 3093,
        0x0c150c15, 0, 0x002501ff, 0x000e0204, 512, 1024,
    };
    vi[0] = 0;
    for (unsigned i = 1; i < VI_REGS; ++i)
        if (i != 4)
            vi[i] = mode[i];
    vi[4] = 0;
    vi[0] = CONTROL;
    sync_bus();

    for (unsigned i = 0; i < VI_REGS; ++i)
        out[i] = vi[i];
}

static bool drain_audio(void)
{
    const uint32_t start = TICKS_READ();
    uint32_t idle_since = start;
    do {
        const uint32_t stat = ai[AI_STATUS], length = ai[AI_LEN];
        const uint32_t now = TICKS_READ();
        if ((stat & (BUSY | FULL)) || length)
            idle_since = now;
        else if (now - idle_since >= TICKS_FROM_MS(1))
            return true;
    } while (TICKS_READ() - start < TICKS_FROM_MS(100));
    return false;
}

static struct reading read_at(volatile const uint32_t *reg)
{
    struct reading r;
    r.lo = TICKS_READ();
    r.value = *reg;
    r.hi = TICKS_READ();
    return r;
}

static bool beam_edge(volatile struct edge *out, unsigned line)
{
    const uint32_t start = TICKS_READ();
    struct reading previous = read_at(vi + 4);
    do {
        const struct reading current = read_at(vi + 4);
        if ((previous.value & 0x3fe) == line - 2 && (current.value & 0x3fe) == line) {
            *out = (struct edge){previous.lo, current.hi, previous.value, current.value};
            return true;
        }
        previous = current;
    } while (TICKS_READ() - start < TICKS_FROM_MS(30));
    return false;
}

static unsigned next_node(unsigned n, bool grouped)
{
    if (!grouped)
        return (n + 1) % RECORDS;
    return n < RECORDS - 2 ? n + 2 : ((n ^ 1) & 1);
}

static uint32_t *node(unsigned index, unsigned stride, bool conflict)
{
    const unsigned bank = CACHE_BYTES + (conflict ? 0 : BANK_SHIFT);
    return &arena[((index & 1) * bank + (index / 2) * stride) / 4];
}

static uint32_t field(unsigned n, unsigned word, unsigned stride, bool conflict, bool grouped)
{
    switch (word) {
        case 0: return (uintptr_t)node(next_node(n, grouped), stride, conflict);
        case 1: return (n * 5 + 1) & 7;
        case 2: return 0x286af139u + 0x004d95b3u * n;
        case 3: return 0x47b1c2a8u ^ (0x00072359u * n);
        default: return GUARD;
    }
}

static uint32_t prepare(unsigned stride, bool conflict, bool grouped)
{
    uint32_t payload[RECORDS];
    for (unsigned i = 0; i < RECORDS; ++i) {
        uint32_t *const base = node(i, stride, conflict);
        volatile uint32_t *const words = UncachedAddr(base);
        data_cache_hit_writeback_invalidate(base, stride);
        for (unsigned word = 0; word < stride / 4; ++word)
            words[word] = field(i, word, stride, conflict, grouped);
        payload[i] = (field(i, 2, stride, conflict, grouped) << field(i, 1, stride, conflict, grouped)) ^
                     field(i, 3, stride, conflict, grouped);
    }

    for (unsigned bank = 0; bank < 2; ++bank) {
        volatile uint32_t *const end = UncachedAddr(node(RECORDS - 2 + bank, stride, conflict) + stride / 4);
        for (unsigned i = 0; i < 4; ++i)
            end[i] = GUARD;
    }
    sync_bus();

    uint32_t signature = 0;
    for (unsigned i = 0, n = 0; i < STEPS; ++i, n = next_node(n, grouped))
        signature = ((signature << 3) | (signature >> 29)) + payload[n];
    return signature;
}

static unsigned verify(unsigned stride, bool conflict, bool grouped)
{
    unsigned bad = 0;
    for (unsigned i = 0; i < RECORDS; ++i) {
        volatile const uint32_t *const words = UncachedAddr(node(i, stride, conflict));
        for (unsigned word = 0; word < stride / 4; ++word)
            bad += words[word] != field(i, word, stride, conflict, grouped);
    }
    for (unsigned bank = 0; bank < 2; ++bank) {
        volatile const uint32_t *const end = UncachedAddr(node(RECORDS - 2 + bank, stride, conflict) + stride / 4);

        for (unsigned i = 0; i < 4; ++i)
            bad += end[i] != GUARD;
    }
    return bad;
}

/* Check AI activity across the walk. A sample that runs after playback drains
 * measures a different memory workload. */
static bool valid_signal(const volatile struct trial *p, bool active)
{
    const uint32_t expected = active ? BUSY : 0;
    if ((p->status_before & (BUSY | FULL)) != expected || (p->status_after & (BUSY | FULL)) != expected)
        return false;
    const uint32_t before = p->len_before.value, after = p->len_after.value;
    return active ? after && before <= PCM_BYTES && before >= after && !((before | after) & 7)
                  : !before && !after;
}

static unsigned measure(volatile struct trial *p, unsigned line, unsigned stride,
                        bool conflict, bool grouped, bool active, unsigned pcm_addr)
{
    const uint32_t signature = prepare(stride, conflict, grouped);
    accu_cpu_weighted_walk(arena, &p->warm);
    if (!beam_edge(&p->launch, line - 12))
        return BAD_PHASE;
    p->submit_lo = TICKS_READ();
    if (active) {
        ai[AI_ADDR] = pcm_addr;
        ai[AI_LEN] = PCM_BYTES;
    }
    sync_bus();
    p->submit_hi = TICKS_READ();

    unsigned failed = 0;
    if (!beam_edge(&p->anchor, line)) {
        failed = BAD_PHASE;
    } else {
        p->status_before = ai[AI_STATUS];
        p->mi_before = *mi;
        p->beam_before = read_at(vi + 4);
        p->len_before = read_at(ai + 1);
        accu_cpu_weighted_walk(arena, &p->measured);
        p->len_after = read_at(ai + 1);
        p->beam_after = read_at(vi + 4);
        p->status_after = ai[AI_STATUS];
        p->mi_after = *mi;

        if (!valid_signal(p, active))
            failed |= BAD_SIGNAL;
        if (p->warm.checksum != signature || p->measured.checksum != signature ||
            p->warm.end != (uintptr_t)arena || p->measured.end != (uintptr_t)arena ||
            !p->measured.count || p->measured.count >= 500000)
            failed |= BAD_DATA;
        p->data_errors = verify(stride, conflict, grouped);
        if (p->data_errors)
            failed |= BAD_DATA;
    }

    if (active) {
        if (!drain_audio())
            failed |= BAD_AI;
        ai[AI_STATUS] = 0;
    }
    return failed;
}

static void sweep(volatile struct packet *r)
{
    read_devices(r->devices_before);
    if (!quiet(r->devices_before)) {
        r->failed = BAD_DEVICE;
        return;
    }

    for (unsigned v = 0; v < VISITS && !r->failed; ++v) {
        const unsigned reverse = v & 1, line = v < 2 ? 116 : 168;
        for (unsigned s = 0; s < STRIDES && !r->failed; ++s)
            for (unsigned c = 0; c < PLACEMENTS && !r->failed; ++c)
                for (unsigned g = 0; g < ORDERS && !r->failed; ++g)
                    for (unsigned a = 0; a < MODES && !r->failed; ++a) {
                        const unsigned stride = s ^ reverse, conflict = c ^ reverse;
                        const unsigned grouped = g ^ reverse, active = a ^ ((v + g + c) & 1);
                        volatile struct trial *const p = &r->trials[v][stride][conflict][grouped][active];
                        p->failed = measure(p, line, 16u << stride, conflict, grouped, active, r->pcm_addr);
                        r->failed = p->failed;
                        if (!p->failed) {
                            ++r->completed;
                            r->drained += active;
                        }
                    }
    }
    read_devices(r->devices_after);

    if (!quiet(r->devices_after))
        r->failed |= BAD_DEVICE;
}

static void test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_ai_video(result))
        return;
    FIXTURE_CLEAR(PROBE_WORKSPACE);

    memset(&storage, 0, sizeof storage);
    data_cache_hit_writeback_invalidate(&storage, sizeof storage);
    volatile struct packet *const r = UncachedAddr(&storage);
    r->magic = MAGIC;
    r->version = 1;
    r->tv = get_tv_type();
    r->base = (uintptr_t)arena;
    r->pcm_addr = PhysicalAddr(pcm + 16);
    r->rate = DAC_RATE;
    r->code = (uintptr_t)accu_cpu_weighted_walk;
    r->steps = STEPS;

    if (r->tv != TV_NTSC) {
        r->failed = BAD_REGION;
    } else {
        C0_WRITE_STATUS(C0_STATUS() & ~1u);
        uint32_t saved_vi[VI_REGS];
        for (unsigned i = 0; i < VI_REGS; ++i)
            saved_vi[i] = vi[i];
        r->entry_ai = ai[AI_STATUS];
        if ((r->entry_ai & FULL) || ai[AI_LEN]) {
            r->failed = BAD_AI;
        } else {
            for (unsigned i = 0; i < sizeof pcm / sizeof *pcm; ++i)
                pcm[i] = i >= 16 && i < 16 + PCM_BYTES / 4 ? 0 : GUARD;
            data_cache_hit_writeback(pcm, sizeof pcm);
            ai[AI_RATE] = DAC_RATE;
            ai[AI_BITRATE] = 15;
            ai[AI_CONTROL] = 1;
            if (!drain_audio()) {
                r->failed = BAD_AI;
            } else {
                ai[AI_STATUS] = 0;
                configure_video(r->vi);
                sweep(r);
                volatile const uint32_t *const pcm_ram = UncachedAddr(pcm);
                unsigned errors = 0;
                for (unsigned i = 0; i < sizeof pcm / sizeof *pcm; ++i)
                    errors += pcm_ram[i] != (i >= 16 && i < 16 + PCM_BYTES / 4 ? 0 : GUARD);
                r->pcm_errors = errors;
                if (errors)
                    r->failed |= BAD_PCM;
            }
            ai[AI_CONTROL] = 0;
            ai[AI_STATUS] = 0;
            vi[0] = 0;
            for (unsigned i = 1; i < VI_REGS; ++i)
                if (i != 4)
                    vi[i] = saved_vi[i];
            vi[0] = saved_vi[0];
            sync_bus();
        }
    }
    r->ready = 1;
    sync_bus();

    accu_probe_capture(PROBE_ID, &storage, sizeof storage);
    accu_exact(result, r->failed, 0);
}
