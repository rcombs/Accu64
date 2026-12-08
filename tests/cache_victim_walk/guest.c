#include <assert.h>
#include <libdragon.h>
#include <stdint.h>
#include <usb.h>

enum {
#ifdef ACCU64_WALK_PHASE
    MAGIC = 0x43565733, APERTURES = 7, PHASES = 3, DEMANDS = 2,
    SAMPLE_LEAD = 832, BAD_DEADLINE = 256,
#elif defined(ACCU64_WALK_WINDOW)
    MAGIC = 0x43565732, APERTURES = 4,
#else
    MAGIC = 0x43565731,
#endif
    STEPS = 512, CACHE_BYTES = 8192, ARENA_BYTES = 4 * CACHE_BYTES,
    PRIMARY = 0x180, SHADOW_EARLY = 0x40, SHADOW_LATE = 0x80, STATES = 4,
    VISITS = 2, SCANS = 2, AUDIO = 2, MISSES = 3, DIRTY = 2, SLOTS = 2, ORDERS = 2,
    LINE = 116, AUDIO_LINE = 104, VI_REGS = 14, VI_MODE = 0x13016, H_VISIBLE = 0x006c02ec,
    PCM_BYTES = 512, PCM_GUARD = 16, DACRATE = 1520,
    BAD_REGION = 1, BAD_VIDEO = 2, BAD_AUDIO = 4, BAD_DEVICE = 8,
    BAD_DATA = 16, BAD_SIGNAL = 32, BAD_TIMEOUT = 64, BAD_PCM = 128,
};
enum { AI_ADDR, AI_LEN, AI_CONTROL, AI_STATUS, AI_RATE, AI_BITRATE };
enum { SP, DP, PI, SI, DEVICES };
#define BUSY UINT32_C(0x40000000)
#define FULL UINT32_C(0x80000000)
#define MI_AI UINT32_C(4)
#define GUARD UINT32_C(0x2784b6d1)

static volatile uint32_t *const vi = (void *)0xa4400000u;
static volatile uint32_t *const ai = (void *)0xa4500000u;
static volatile const uint32_t *const mi = (void *)0xa4300008u;

#ifdef ACCU64_WALK_DEPENDENCY
#define PLACEMENT(name) __attribute__((section(".walk_" #name)))
#else
#define PLACEMENT(name)
#endif

static _Alignas(2 * CACHE_BYTES) uint32_t arena[ARENA_BYTES / 4] PLACEMENT(arena);
static _Alignas(CACHE_BYTES) uint32_t pcm[PCM_BYTES / 4 + 2 * PCM_GUARD] PLACEMENT(pcm);
static _Alignas(64) uint16_t scan[320 * 240] PLACEMENT(scan);
static const uint32_t tags[STATES] = {0x113, 0x529, 0x9e1, 0xb43};

struct bracket { uint32_t lo, hi; };
struct edge { struct bracket count; uint32_t previous, current; };
struct sound { struct bracket count; uint32_t status, len, confirmed, beam, mi; };
struct walk {
    uint32_t start, end, checksum, endpoint, before_flush[2];
#ifdef ACCU64_WALK_WINDOW
    struct bracket window;
#endif
};
struct plan {
    uint32_t first, second, early_mask, early_offset, late_mask, late_offset, prime[10];
#ifdef ACCU64_WALK_DEPENDENCY
    uint32_t addresses[STATES][3];
#ifdef ACCU64_WALK_PHASE
    uint32_t deadline, cut_remaining;
#endif
#endif
};
_Static_assert(offsetof(struct plan, prime) == 24 && offsetof(struct walk, before_flush) == 16,
               "Assembly layout");
#ifdef ACCU64_WALK_WINDOW
_Static_assert(offsetof(struct walk, window) == 24 && sizeof(struct walk) == 32, "Split Count layout");
#else
_Static_assert(sizeof(struct walk) == 24, "Full Count layout");
#endif
#ifdef ACCU64_WALK_DEPENDENCY
_Static_assert(offsetof(struct plan, addresses) == 64, "Assembly preload table");
#ifdef ACCU64_WALK_PHASE
_Static_assert(offsetof(struct plan, deadline) == 112 && offsetof(struct plan, cut_remaining) == 116,
               "Assembly phase plan");
static const uint32_t launch_ages[PHASES] = {1008, 1344, 1760};
#endif
extern const uint8_t paired_dependent[], paired_dependent_end[], paired_preloaded[], paired_preloaded_end[];
#ifdef ACCU64_WALK_WINDOW
extern const uint8_t window_first_demand[], window_first_demand_end[];
extern const uint8_t window_second_demand[], window_second_demand_end[];
extern const uint8_t window_second_return[], window_second_return_end[];
#endif
static _Alignas(32) uint8_t executable[1024] PLACEMENT(code);
#define walk_victims ((void (*)(const struct plan *, volatile struct walk *))(uintptr_t)executable)
#else
extern void walk_victims(const struct plan *, volatile struct walk *);
#endif

struct trial {
    uint32_t failed, data_errors;
    struct bracket submit;
    struct edge launch, anchor;
    struct sound before, after;
    struct walk measurement;
    uint32_t after_flush[2];
};
#ifdef ACCU64_WALK_WINDOW
_Static_assert(sizeof(struct trial) == 144, "Split trial packet layout");
#else
_Static_assert(sizeof(struct trial) == 136, "Trial packet layout");
#endif

struct packet {
    uint32_t magic, version, ready, failed, tv, completed, steps, code, arena, pcm, scan, pcm_errors;
    uint32_t vi[VI_REGS], before[DEVICES], after[DEVICES];
#ifdef ACCU64_WALK_PHASE
    struct trial trials[VISITS][SCANS][AUDIO][DEMANDS][DIRTY][SLOTS][PHASES][APERTURES];
#elif defined(ACCU64_WALK_WINDOW)
    struct trial trials[VISITS][SCANS][MISSES][DIRTY][SLOTS][APERTURES];
#else
    struct trial trials[VISITS][SCANS][AUDIO][MISSES][DIRTY][SLOTS][ORDERS];
#endif
};
#ifdef ACCU64_WALK_PHASE
_Static_assert(sizeof(struct packet) == 193672, "Phase sweep USB layout");
#elif defined(ACCU64_WALK_WINDOW)
_Static_assert(sizeof(struct packet) == 27784, "Split USB layout");
#else
_Static_assert(sizeof(struct packet) == 26248, "USB layout");
#endif
#if defined(ACCU64_WALK_DEPENDENCY) && !defined(ACCU64_WALK_WINDOW)
static _Alignas(16) struct packet storage[2];
#else
static _Alignas(16) struct packet storage;
#endif

static void sync_bus(void)
{
    __asm__ volatile("sync" ::: "memory");
}

#ifdef ACCU64_WALK_DEPENDENCY
#ifdef ACCU64_WALK_WINDOW
static void install_schedule(unsigned aperture)
{
    static const uint8_t *const templates[][2] = {
        {paired_preloaded, paired_preloaded_end},
        {window_first_demand, window_first_demand_end},
        {window_second_demand, window_second_demand_end},
        {window_second_return, window_second_return_end},
    };
    const uint8_t *start = templates[aperture][0];
    const uint8_t *end = templates[aperture][1];
#else
static void install_schedule(bool independent)
{
    const uint8_t *start = independent ? paired_preloaded : paired_dependent;
    const uint8_t *end = independent ? paired_preloaded_end : paired_dependent_end;
#endif
    const size_t size = (uintptr_t)end - (uintptr_t)start;
    assert(size <= sizeof executable);
    memcpy(executable, start, size);
    data_cache_hit_writeback(executable, size);
    sync_bus();
    inst_cache_hit_invalidate(executable, size);
}
#endif

static void devices(volatile uint32_t out[DEVICES])
{
    static volatile const uint32_t *const regs[DEVICES] = {
        (void *)0xa4040010u, (void *)0xa410000cu, (void *)0xa4600010u, (void *)0xa4800018u,
    };
    for (unsigned i = 0; i < DEVICES; ++i)
        out[i] = *regs[i];
}

static bool quiet(const volatile uint32_t d[DEVICES])
{
    return (d[SP] & 0xd) == 1 && !(d[DP] & 0x742) && !((d[PI] | d[SI]) & 3);
}

static bool wait_line(unsigned line)
{
    const uint32_t start = TICKS_READ();
    do {
        if ((vi[4] & 0x3fe) == line)
            return true;
    } while (TICKS_READ() - start < TICKS_FROM_MS(40));
    return false;
}

static bool configure_video(volatile struct packet *r)
{
    const uint32_t mode[VI_REGS] = {
        VI_MODE, r->scan, 320, 1023, 0, 0x03e52239, 525, 3093,
        0x0c150c15, 0, 0x03ff0000, 0x000e0204, 512, 1024,
    };
    if ((vi[0] & 3) && vi[9] && !wait_line(2))
        return false;
    vi[0] = 0;
    for (unsigned i = 1; i < VI_REGS; ++i)
        vi[i] = mode[i];
    vi[0] = VI_MODE;
    sync_bus();
    if (!wait_line(2) || !wait_line(0))
        return false;
    vi[10] = 0x002501ff;
    sync_bus();
    for (unsigned i = 0; i < VI_REGS; ++i)
        r->vi[i] = vi[i];
    return true;
}

static bool video_aperture(bool visible)
{
    if (!wait_line(522))
        return false;
    vi[9] = visible ? H_VISIBLE : 0;
    sync_bus();
    return wait_line(0) && wait_line(522) && vi[9] == (visible ? H_VISIBLE : 0);
}

static bool beam_edge(volatile struct edge *edge, unsigned line)
{
    const uint32_t start = TICKS_READ();
    uint32_t previous_time = start, previous = vi[4];
    do {
        const uint32_t before = TICKS_READ(), current = vi[4];
        if ((previous & 0x3fe) == line - 2 && (current & 0x3fe) == line) {
            *edge = (struct edge){{previous_time, TICKS_READ()}, previous, current};
            return true;
        }
        previous_time = before;
        previous = current;
    } while (TICKS_READ() - start < TICKS_FROM_MS(40));
    return false;
}

static bool drain_audio(void)
{
    const uint32_t start = TICKS_READ();
    uint32_t idle_since = start;
    do {
        const uint32_t status = ai[AI_STATUS], len = ai[AI_LEN], now = TICKS_READ();
        if ((status & (BUSY | FULL)) || len)
            idle_since = now;
        else if (now - idle_since >= TICKS_FROM_MS(1))
            return true;
    } while (TICKS_READ() - start < TICKS_FROM_MS(30));
    return false;
}

static struct sound sample(void)
{
    struct sound s;
    s.count.lo = TICKS_READ();
    s.beam = vi[4];
    s.status = ai[AI_STATUS];
    s.len = ai[AI_LEN];
    s.confirmed = ai[AI_STATUS];
    s.mi = *mi;
    s.count.hi = TICKS_READ();
    return s;
}

static uint32_t *primary(unsigned state)
{
    return arena + (PRIMARY + (state & 1) * CACHE_BYTES + (state / 2) * 4) / 4;
}

static uint32_t *walker(unsigned which, unsigned state, unsigned misses)
{
    const unsigned stride = misses > which ? CACHE_BYTES : 16;
    return arena + (0x300 + which * 0x200 + state * stride) / 4;
}

static uint32_t *shadow(unsigned slot)
{
    return arena + (PRIMARY + (slot ? SHADOW_LATE : SHADOW_EARLY)) / 4;
}

static void prepare(struct plan *p, unsigned misses, bool dirty, bool late, bool grouped)
{
    static const unsigned next[ORDERS][STATES] = {{1, 2, 3, 0}, {2, 3, 1, 0}};
    data_cache_hit_writeback_invalidate(arena, sizeof arena);
    for (unsigned bank = 0; bank < 2; ++bank) {
        volatile uint32_t *const w = UncachedAddr(primary(bank));
        w[2] = w[3] = GUARD;
        volatile uint32_t *const scratch = UncachedAddr(shadow(bank));
        for (unsigned i = 0; i < 4; ++i)
            scratch[i] = GUARD;
    }

    for (unsigned i = 0; i < STATES; ++i) {
        uint32_t *const w1 = walker(0, i, misses), *const w2 = walker(1, i, misses);
        volatile uint32_t *const a = UncachedAddr(w1), *const b = UncachedAddr(w2);
        *(volatile uint32_t *)UncachedAddr(primary(i)) = (uintptr_t)w1;
        a[0] = (uintptr_t)w2;
        a[1] = a[2] = a[3] = GUARD;
        b[0] = (uintptr_t)primary(next[grouped][i]);
        b[1] = tags[i];
        b[2] = b[3] = GUARD;
        p->prime[i] = (uintptr_t)w1;
        p->prime[STATES + i] = (uintptr_t)w2;
    }
#ifdef ACCU64_WALK_DEPENDENCY
    for (unsigned i = 0, state = 0; i < STATES; ++i) {
        p->addresses[i][0] = p->prime[state];
        p->addresses[i][1] = p->prime[STATES + state];
        state = next[grouped][state];
        p->addresses[i][2] = (uintptr_t)primary(state);
    }
#endif
    p->first = (uintptr_t)primary(0);
    p->second = (uintptr_t)primary(1);
    p->prime[8] = (uintptr_t)shadow(0);
    p->prime[9] = (uintptr_t)shadow(1);
    p->early_mask = dirty && !late ? ~0x0fu : ~0x200fu;
    p->late_mask = dirty && late ? ~0x0fu : ~0x200fu;
    p->early_offset = dirty && !late ? 0 : SHADOW_EARLY;
    p->late_offset = dirty && late ? 0 : SHADOW_LATE;
    sync_bus();
}

static unsigned verify(const struct plan *p, volatile struct trial *t, unsigned misses,
                       bool dirty, bool late, bool grouped)
{
    static const unsigned next[ORDERS][STATES] = {{1, 2, 3, 0}, {2, 3, 1, 0}};
    uint32_t checksum = 0;
    for (unsigned i = 0; i < STATES; ++i)
        checksum += tags[i] * (STEPS / STATES);

    const uint32_t stamps[2] = {dirty ? (grouped ? 3 : 2) : GUARD, dirty ? 1 : GUARD};
    unsigned failures = (t->measurement.checksum != checksum) + (t->measurement.endpoint != p->first);
    for (unsigned i = 0; i < 2; ++i)
        failures += t->measurement.before_flush[i] != stamps[i];

    data_cache_hit_writeback_invalidate(arena, sizeof arena);
    sync_bus();
    for (unsigned i = 0; i < STATES; ++i) {
        const volatile uint32_t *const a = UncachedAddr(walker(0, i, misses));
        const volatile uint32_t *const b = UncachedAddr(walker(1, i, misses));
        failures += *(const volatile uint32_t *)UncachedAddr(primary(i)) != p->prime[i];
        failures += a[0] != p->prime[STATES + i] || a[1] != GUARD || a[2] != GUARD || a[3] != GUARD;
        failures += b[0] != (uintptr_t)primary(next[grouped][i]) ||
                    b[1] != tags[i] || b[2] != GUARD || b[3] != GUARD;
    }
    for (unsigned i = 0; i < 2; ++i) {
        const volatile uint32_t *const line = UncachedAddr(primary(i));
        const volatile uint32_t *const scratch = UncachedAddr(shadow(i));
        t->after_flush[i] = line[2];
        failures += line[2] != stamps[i] || line[3] != GUARD;
        failures += scratch[0] != GUARD || scratch[1] != GUARD || scratch[3] != GUARD ||
                    scratch[2] != (dirty && late == i ? GUARD : 1);
    }
    return failures;
}

static bool valid_sound(const volatile struct trial *t, bool active)
{
    const uint32_t flags = (active ? BUSY : 0), pending = active ? MI_AI : 0;
    if ((t->before.status & (BUSY | FULL)) != flags || (t->before.confirmed & (BUSY | FULL)) != flags ||
        (t->after.status & (BUSY | FULL)) != flags || (t->after.confirmed & (BUSY | FULL)) != flags ||
        (t->before.mi & MI_AI) != pending || (t->after.mi & MI_AI) != pending)
        return false;
    const uint32_t before = t->before.len, after = t->after.len;
    return active ? before <= PCM_BYTES && before > after && after && !((before | after) & 7) :
                    !before && !after;
}

static unsigned measure(volatile struct trial *t, bool active, unsigned misses, bool dirty,
                        bool late, bool grouped, uint32_t pcm_address
#ifdef ACCU64_WALK_PHASE
                        , unsigned age, unsigned aperture
#endif
)
{
    struct plan plan;
    struct walk warm;
    prepare(&plan, misses, dirty, late, grouped);
#ifdef ACCU64_WALK_PHASE
    /* The same split template opens after four or 504 completed steps. */
    plan.cut_remaining = aperture > 3 ? 8 : STEPS - STATES;
    plan.deadline = TICKS_READ();
#endif
    walk_victims(&plan, &warm);
    prepare(&plan, misses, dirty, late, grouped);

    if (!beam_edge(&t->launch, AUDIO_LINE))
        return BAD_VIDEO;
    t->submit.lo = TICKS_READ();
    if (active) {
        ai[AI_ADDR] = pcm_address;
        ai[AI_LEN] = PCM_BYTES;
    }
    sync_bus();
    t->submit.hi = TICKS_READ();

    unsigned failed = 0;
    if (!beam_edge(&t->anchor, LINE))
        failed = BAD_VIDEO;
    else {
#ifdef ACCU64_WALK_PHASE
        plan.deadline = t->anchor.count.hi + age;
        while ((int32_t)(TICKS_READ() - (plan.deadline - SAMPLE_LEAD)) < 0) {}
#endif
        t->before = sample();
        walk_victims(&plan, &t->measurement);
        t->after = sample();
#ifdef ACCU64_WALK_PHASE
        if (t->measurement.start - plan.deadline > 8)
            failed |= BAD_DEADLINE;
#endif
        if (!valid_sound(t, active))
            failed |= BAD_SIGNAL;
        const uint32_t count = t->measurement.end - t->measurement.start;
        if (!count || count >= 144000)
            failed |= BAD_TIMEOUT;
        t->data_errors = verify(&plan, t, misses, dirty, late, grouped);
        if (t->data_errors)
            failed |= BAD_DATA;
    }
    if (active) {
        if (!drain_audio())
            failed |= BAD_AUDIO;
        ai[AI_STATUS] = 0;
        sync_bus();
    }
    return failed;
}

static void sweep(volatile struct packet *r)
{
    devices(r->before);
    if (!quiet(r->before)) {
        r->failed = BAD_DEVICE;
        return;
    }
#ifdef ACCU64_WALK_PHASE
    for (unsigned visit = 0; visit < VISITS && !r->failed; ++visit)
        for (unsigned scan_step = 0; scan_step < SCANS && !r->failed; ++scan_step) {
            const unsigned mode = scan_step ^ visit;
            if (!video_aperture(mode)) {
                r->failed = BAD_VIDEO;
                break;
            }
            const unsigned trials = AUDIO * DEMANDS * DIRTY * SLOTS * PHASES * APERTURES;
            for (unsigned step = 0; step < trials && !r->failed; ++step) {
                unsigned arm = visit ? trials - 1 - step : step;
                const unsigned aperture = arm % APERTURES;
                const unsigned phase = (arm /= APERTURES) % PHASES;
                const unsigned slot = (arm /= PHASES) % SLOTS;
                const unsigned dirty = (arm /= SLOTS) % DIRTY;
                const unsigned demands = (arm /= DIRTY) % DEMANDS;
                const unsigned active = arm / DEMANDS;
                install_schedule(aperture ? (aperture - 1) % 3 + 1 : 0);
                volatile struct trial *const t = &r->trials[visit][mode][active][demands][dirty][slot][phase][aperture];
                t->failed = measure(t, active, demands + 1, dirty, slot, false, r->pcm,
                                    launch_ages[phase], aperture);
                r->failed = t->failed;
                r->completed += !t->failed;
            }
        }
#elif defined(ACCU64_WALK_WINDOW)
    for (unsigned v = 0; v < VISITS && !r->failed; ++v)
        for (unsigned s = 0; s < SCANS && !r->failed; ++s) {
            const unsigned scan_mode = s ^ v;
            if (!video_aperture(scan_mode)) {
                r->failed = BAD_VIDEO;
                break;
            }
            for (unsigned m = 0; m < MISSES && !r->failed; ++m)
                for (unsigned d = 0; d < DIRTY && !r->failed; ++d)
                    for (unsigned k = 0; k < SLOTS && !r->failed; ++k)
                        for (unsigned a = 0; a < APERTURES && !r->failed; ++a) {
                            const unsigned misses = v ? MISSES - 1 - m : m;
                            const unsigned dirty = d ^ v, late = k ^ v;
                            const unsigned aperture = v ? APERTURES - 1 - a : a;
                            install_schedule(aperture);
                            volatile struct trial *const t = &r->trials[v][scan_mode][misses][dirty][late][aperture];
                            t->failed = measure(t, true, misses, dirty, late, false, r->pcm);
                            r->failed = t->failed;
                            if (!t->failed)
                                ++r->completed;
                        }
        }
#else
#ifdef ACCU64_WALK_DEPENDENCY
    memcpy((void *)(r + 1), (const void *)r, offsetof(struct packet, trials));
#endif
    for (unsigned v = 0; v < VISITS && !r->failed; ++v)
        for (unsigned s = 0; s < SCANS && !r->failed; ++s) {
            const unsigned scan_mode = s ^ v;
            if (!video_aperture(scan_mode)) {
                r->failed = BAD_VIDEO;
                break;
            }
            for (unsigned m = 0; m < MISSES && !r->failed; ++m)
                for (unsigned d = 0; d < DIRTY && !r->failed; ++d)
                    for (unsigned k = 0; k < SLOTS && !r->failed; ++k)
                        for (unsigned o = 0; o < ORDERS && !r->failed; ++o)
                            for (unsigned a = 0; a < AUDIO && !r->failed; ++a) {
                                const unsigned misses = v ? MISSES - 1 - m : m;
                                const unsigned dirty = d ^ v, late = k ^ v, grouped = o ^ v;
                                const unsigned active = a ^ ((m + d + k + o + v) & 1);
#ifdef ACCU64_WALK_DEPENDENCY
                                for (unsigned n = 0; n < 2 && !r->failed; ++n) {
                                    const unsigned schedule = n ^ v;
                                    install_schedule(schedule);
                                    volatile struct packet *const results = r + schedule;
#else
                                volatile struct packet *const results = r;
#endif
                                volatile struct trial *const t = &results->trials[v][scan_mode][active][misses][dirty][late][grouped];
                                t->failed = measure(t, active, misses, dirty, late, grouped, r->pcm);
                                r->failed = t->failed;
                                if (!t->failed)
                                    ++results->completed;
#ifdef ACCU64_WALK_DEPENDENCY
                                }
#endif
                            }
        }
#endif
    devices(r->after);
    if (!quiet(r->after))
        r->failed |= BAD_DEVICE;
}

int main(void)
{
    data_cache_hit_writeback_invalidate(&storage, sizeof storage);
    volatile struct packet *const r = UncachedAddr(&storage);
    r->magic = MAGIC;
    r->version = 1;
    r->tv = get_tv_type();
    r->steps = STEPS;
    r->code = (uintptr_t)walk_victims;
    r->arena = (uintptr_t)arena;
    r->pcm = PhysicalAddr(pcm + PCM_GUARD);
    r->scan = PhysicalAddr(scan);
    if (r->tv != TV_NTSC)
        r->failed = BAD_REGION;
    else if (ai[AI_LEN] || (ai[AI_STATUS] & FULL))
        r->failed = BAD_AUDIO;
    else {
        disable_interrupts();
        uint32_t saved[VI_REGS];
        for (unsigned i = 0; i < VI_REGS; ++i)
            saved[i] = vi[i];
        for (unsigned i = 0; i < sizeof scan / sizeof scan[0]; ++i)
            scan[i] = i / 320 & 16 ? 0x4a53 : 0x294b;
        for (unsigned i = 0; i < sizeof pcm / sizeof pcm[0]; ++i)
            pcm[i] = i >= PCM_GUARD && i < PCM_GUARD + PCM_BYTES / 4 ? 0 : GUARD;
        data_cache_hit_writeback(scan, sizeof scan);
        data_cache_hit_writeback(pcm, sizeof pcm);
        ai[AI_RATE] = DACRATE;
        ai[AI_BITRATE] = 15;
        ai[AI_CONTROL] = 1;
        if (!drain_audio())
            r->failed = BAD_AUDIO;
        else if (!configure_video(r))
            r->failed = BAD_VIDEO;
        else {
            ai[AI_STATUS] = 0;
            sync_bus();
            sweep(r);
            const volatile uint32_t *const audio = UncachedAddr(pcm);
            for (unsigned i = 0; i < sizeof pcm / sizeof pcm[0]; ++i) {
                const uint32_t expected = i >= PCM_GUARD && i < PCM_GUARD + PCM_BYTES / 4 ? 0 : GUARD;
                r->pcm_errors += audio[i] != expected;
            }
            if (r->pcm_errors)
                r->failed |= BAD_PCM;
        }
        if (!drain_audio())
            r->failed |= BAD_AUDIO;
        ai[AI_CONTROL] = 0;
        ai[AI_STATUS] = 0;
        if ((vi[0] & 3) && vi[9])
            (void)wait_line(2);
        vi[0] = 0;
        for (unsigned i = 1; i < VI_REGS; ++i)
            vi[i] = i == 4 ? 0 : saved[i];
        vi[0] = saved[0];
        sync_bus();
        enable_interrupts();
    }
#if defined(ACCU64_WALK_DEPENDENCY) && !defined(ACCU64_WALK_WINDOW)
    r[1].pcm_errors = r->pcm_errors;
    r[1].failed = r->failed;
    for (unsigned i = 0; i < DEVICES; ++i)
        r[1].after[i] = r->after[i];
    r[1].ready = 1;
#endif
    r->ready = 1;
    sync_bus();
    if (usb_initialize())
        usb_write(DATATYPE_RAWBINARY, &storage, sizeof storage);
    for (;;) {}
}
