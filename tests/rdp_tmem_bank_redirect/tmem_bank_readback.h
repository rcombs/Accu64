/* Shared two-bank seed, COPY and source witnesses. Both ROMs retain their original symbol coordinates. */
#line TMEM_BANK_READBACK_LINE "guest.c"
static uint16_t value(unsigned image, unsigned texel)
{
    static const uint16_t tags[4] = {0x4001, 0x8001, 0x2001, 0xc001};
    return tags[image] | (texel << 1);
}

static void inspect_sources(uint32_t errors[4])
{
    for (unsigned i = 0; i < TEXELS; ++i)
        for (unsigned n = 0; n < 2; ++n) {
            const volatile uint16_t *in = UncachedAddr(source[n]);
            const volatile uint16_t *seed = UncachedAddr(sentinel[n]);
            errors[n] += in[i] != value(n, i);
            errors[n + 2] += seed[i] != value(n + 2, i);
        }
}

static bool reseed(unsigned bank)
{
    struct trial r = {0};
    words = 0;
    emit(0xe7000000, 0);
    emit(0xef000000, 0);
    /* The isolated second-LoadBlock arm can choose another already
     * programmed load tile without a SETTILE inside the measured list. */
    emit(0xf5100100, 6u << 24);
    emit(0xfd100000 | (PIXELS - 1), PhysicalAddr(sentinel[bank]));
    emit(0xf5100800 | (bank << 8), 7u << 24);
    emit(0xe6000000, 0);
    emit(0xf4000000, (7u << 24) | xy(15, 15));
    emit(0xe9000000, 0);
    return submit(&r, false);
}

static bool copy_bank(unsigned bank, uint16_t *output, uint32_t *errors, uint32_t *guard_errors)
{
    struct trial r = {0};
    volatile uint16_t *const pixels = UncachedAddr(frame);
    for (unsigned i = 0; i < WIDTH * HEIGHT; ++i)
        pixels[i] = guard;
    /* Identical COPY for both banks. The existing list changes only the
     * render tile selector, and all of its LoadBlock slots remain NOPs. */
    timed_list(bank);
    if (!submit(&r, false))
        return false;
    for (unsigned i = 0; i < WIDTH * HEIGHT; ++i) {
        const unsigned x = i % WIDTH - 4, y = i / WIDTH - 2;
        const uint16_t actual = pixels[i];
        if (x < PIXELS && y < PIXELS) {
            const unsigned texel = y * PIXELS + x;
            if (output)
                output[texel] = actual;
            else
                *errors += actual != value(bank + 2, texel);
        } else {
            *guard_errors += actual != guard;
        }
    }
    return true;
}

static void erase(unsigned slot)
{
    commands[2 * slot] = commands[2 * slot + 1] = 0;
}
