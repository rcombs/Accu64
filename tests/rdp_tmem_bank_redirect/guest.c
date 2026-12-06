#include "../rdp_tmem_upload_order/tmem_upload.h"
/* Preserve the source coordinates in the qualified ROM symbol table. */
#line 157 "guest.c"
/* Observe both TMEM destination banks before and after one changed command
 * slot. Each bank's seed LoadTile retires before the next seed submission. */
#include <string.h>

enum {
    FIRST_ONLY, IMAGE_ONLY, TILE_ONLY, SECOND_ONLY,
    DOUBLE_NOP, DOUBLE_PIPE, DOUBLE_LOAD, DOUBLE_TILE, PROBES
};
enum { SPLIT_MAGIC = 0x54505331, TEXELS = PIXELS * PIXELS, BAD_RESEED = 16 };

static _Alignas(64) uint16_t sentinel[2][TEXELS];

struct completion {
    uint32_t length, status;
    struct interval fetched, interrupt;
};

struct split_probe {
    uint32_t stage, source_before[4], source_after[4];
    uint32_t seed_errors[2], seed_guards[2], output_guards[2];
    struct completion upload;
    uint16_t bank[2][TEXELS];
};

static _Alignas(16) struct {
    uint32_t magic, version, ready, failed, completed, physical[4], reserved;
    struct split_probe probes[PROBES];
} report;

_Static_assert(sizeof(struct split_probe) == 1108, "Split arm wire format");
_Static_assert(sizeof report == 8904, "Split packet wire format");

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

static void select_upload(unsigned arm)
{
    static const uint32_t barrier[PROBES] = {
        [DOUBLE_PIPE] = 0xe7000000,
        [DOUBLE_LOAD] = 0xe6000000,
        [DOUBLE_TILE] = 0xe8000000,
    };
    /* Keep the original SETTIMG/SETTILE/LoadSync/LoadBlock positions after
     * one inserted qword. All eight arms retain the same list extent. */
    prime();
    memmove(commands + 14, commands + 12, (words - 12) * sizeof *commands);
    words += 2;
    commands[12] = barrier[arm];
    commands[13] = 0;
    if (arm >= DOUBLE_NOP)
        return;
    if (arm != IMAGE_ONLY)
        erase(7);
    if (arm != TILE_ONLY)
        erase(8);
    if (arm == SECOND_ONLY)
        commands[21] = 0x060ff200;
    else
        erase(10);
}

static unsigned run_probe(unsigned arm, struct split_probe *p)
{
    struct trial upload = {0};
    inspect_sources(p->source_before);
    for (unsigned bank = 0; bank < 2; ++bank) {
        if (!reseed(bank))
            return BAD_PRIME;
        p->stage++;
    }
    for (unsigned bank = 0; bank < 2; ++bank) {
        if (!copy_bank(bank, NULL, &p->seed_errors[bank], &p->seed_guards[bank]))
            return BAD_SERVICE;
        if (p->seed_errors[bank] || p->seed_guards[bank])
            return BAD_RESEED;
        p->stage++;
    }
    select_upload(arm);
    if (!submit(&upload, false))
        return BAD_SERVICE;
    p->upload = (struct completion){upload.length, upload.flags, upload.fetched, upload.interrupt};
    p->stage++;
    for (unsigned bank = 0; bank < 2; ++bank) {
        if (!copy_bank(bank, p->bank[bank], NULL, &p->output_guards[bank]))
            return BAD_SERVICE;
        p->stage++;
    }
    inspect_sources(p->source_after);
    return 0;
}

int main(void)
{
    report.magic = SPLIT_MAGIC;
    report.version = 1;
    for (unsigned bank = 0; bank < 2; ++bank) {
        report.physical[bank] = PhysicalAddr(source[bank]);
        report.physical[bank + 2] = PhysicalAddr(sentinel[bank]);
    }
    disable_interrupts();
    if (get_tv_type() != TV_NTSC || (*sp & 0xd) != 1 || (*mi & (MI_SP | MI_DP)) ||
        (dpc[STATUS] & 0x742) || (*pi & 3) || (*si & 3) || ai[1] || (ai[3] & 0x80000000u)) {
        report.failed = BAD_ENTRY;
    } else {
        const uint32_t hstart = vi[9];
        vi[9] = 0;
        ai[2] = 0;
        dpc[STATUS] = 0x15;
        for (unsigned i = 0; i < TEXELS; ++i)
            for (unsigned bank = 0; bank < 2; ++bank) {
                source[bank][i] = value(bank, i);
                sentinel[bank][i] = value(bank + 2, i);
            }
        data_cache_hit_writeback(source, sizeof source);
        data_cache_hit_writeback(sentinel, sizeof sentinel);
        sync_bus();
        for (unsigned arm = 0; arm < PROBES && !report.failed; ++arm) {
            report.failed = run_probe(arm, &report.probes[arm]);
            if (!report.failed)
                report.completed++;
        }
        vi[9] = hstart;
        sync_bus();
    }
    data_cache_hit_writeback(&report, sizeof report);
    report.ready = 1;
    data_cache_hit_writeback(&report, 16);
    enable_interrupts();
    if (usb_initialize())
        usb_write(DATATYPE_RAWBINARY, &report, sizeof report);
    for (;;) {}
}
