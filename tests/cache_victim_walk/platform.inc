#ifndef CACHE_PROBE_PLATFORM
#define CACHE_PROBE_PLATFORM(name)
#define CACHE_PROBE_PLATFORM_LOCAL
#endif

static CACHE_PROBE_PLATFORM(devices) void devices(volatile uint32_t out[DEVICES])
{
    static volatile const uint32_t *const regs[DEVICES] = {
        (void *)0xa4040010u, (void *)0xa410000cu, (void *)0xa4600010u, (void *)0xa4800018u,
    };
    for (unsigned i = 0; i < DEVICES; ++i)
        out[i] = *regs[i];
}

static CACHE_PROBE_PLATFORM(quiet) bool quiet(const volatile uint32_t d[DEVICES])
{
    return (d[SP] & 0xd) == 1 && !(d[DP] & 0x742) && !((d[PI] | d[SI]) & 3);
}

static CACHE_PROBE_PLATFORM(wait_line) bool wait_line(unsigned line)
{
    const uint32_t start = TICKS_READ();
    do {
        if ((vi[4] & 0x3fe) == line)
            return true;
    } while (TICKS_READ() - start < TICKS_FROM_MS(40));
    return false;
}

static CACHE_PROBE_PLATFORM(video_setup) bool configure_video(volatile struct packet *r)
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

static CACHE_PROBE_PLATFORM(video_aperture) bool video_aperture(bool visible)
{
    if (!wait_line(522))
        return false;
    vi[9] = visible ? H_VISIBLE : 0;
    sync_bus();
    return wait_line(0) && wait_line(522) && vi[9] == (visible ? H_VISIBLE : 0);
}

static CACHE_PROBE_PLATFORM(beam_edge) bool beam_edge(volatile struct edge *edge, unsigned line)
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

static CACHE_PROBE_PLATFORM(drain_audio) bool drain_audio(void)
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

static CACHE_PROBE_PLATFORM(sample) struct sound sample(void)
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

#ifdef CACHE_PROBE_PLATFORM_LOCAL
#undef CACHE_PROBE_PLATFORM_LOCAL
#undef CACHE_PROBE_PLATFORM
#endif
