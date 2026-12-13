#ifndef ACCU_QUIET_VI_CODE
#define ACCU_QUIET_VI_CODE
#endif

static ACCU_QUIET_VI_CODE void fence(void)
{
    __asm__ volatile("sync" ::: "memory");
}

static ACCU_QUIET_VI_CODE void sample_devices(volatile struct devices *d)
{
    *d = (struct devices){
        *sp, dp[3], dp[0], dp[1], dp[2], dp[4], dp[5], dp[6], ai[1], ai[3], *pi, *si, *mi,
    };
}

static ACCU_QUIET_VI_CODE bool quiet(const volatile struct devices *d)
{
    return (d->sp & 0xd) == 1 && !(d->dpc & 0x742) && !d->ai_len &&
           !(d->ai_status & 0xc0000000u) && !((d->pi | d->si) & 3);
}

static ACCU_QUIET_VI_CODE bool drain_empty_ai(void)
{
    if (ai[1] || (ai[3] & 0x80000000u))
        return false;
    ai[4] = 1520;
    ai[2] = 1;
    const uint32_t begin = TICKS_READ();
    uint32_t idle = begin;
    do {
        uint32_t status = ai[3], len = ai[1], now = TICKS_READ();
        if (len || (status & 0xc0000000u))
            idle = now;
        else if (now - idle >= TICKS_FROM_MS(1)) {
            ai[2] = 0;
            ai[3] = 0;
            return true;
        }
    } while (TICKS_READ() - begin < TICKS_FROM_MS(10));
    ai[2] = 0;
    return false;
}

static ACCU_QUIET_VI_CODE bool wait_line(unsigned line)
{
    const uint32_t begin = TICKS_READ();
    do {
        if ((vi[4] & 0x3fe) == line)
            return true;
    } while (TICKS_READ() - begin < TICKS_FROM_MS(40));
    return false;
}

#define configure_vi(trace) configure_vi_at(trace, PhysicalAddr(framebuffer))
static ACCU_QUIET_VI_CODE bool configure_vi_at(volatile uint32_t trace[VI_REGS], uint32_t origin)
{
    const uint32_t registers[] = {
        VI_CONTROL, origin, 320, 1023, 0, 0x03e52239,
        525, 3093, 0x0c150c15, 0, 0x03ff0000, 0x000e0204, 512, 1024,
    };
    if ((vi[0] & 3) && vi[9] && !wait_line(2))
        return false;
    vi[0] = 0;
    for (unsigned i = 1; i < VI_REGS; ++i)
        if (i != 4)
            vi[i] = registers[i];
    vi[0] = VI_CONTROL;
    fence();
    if (!wait_line(2) || !wait_line(0))
        return false;
    vi[10] = 0x002501ff;
    fence();
    for (unsigned i = 0; i < VI_REGS; ++i)
        trace[i] = vi[i];
    return true;
}
