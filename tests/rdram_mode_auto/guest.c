#include <libdragon.h>
#include <stdint.h>

enum {
    MAGIC = 0x52414d31, BOOT_LEDGER = 0x41554d31,
    SLOTS = 4, WORDS = 32, STRIDE = 0x800,
    MODE_BASE = 0xa3f0000cu, AUTO_MODE = 0xc6000000u, CURRENT = 0x00c0c0c0u,
    BAD_BOOT = 1, BAD_DEVICE = 2, BAD_MODE = 4, BAD_SCRATCH = 8, BAD_KERNEL = 16,
    BAD_READBACK = 32,
};

#ifdef ACCU64_AUTO_SETTLE
#ifdef ACCU64_AUTO_ACCESS
enum { VERSION = 3, APERTURES = 6, PACKET_SIZE = 15476 };
#else
enum { VERSION = 2, APERTURES = 4, PACKET_SIZE = 10484 };
#endif
enum { VISITS = 2, APPROACHES = 2, ROWS = 1 + VISITS * APPROACHES * APERTURES * 3 };
#else
enum { VERSION = 1, ROWS = 31, PACKET_SIZE = 6740 };
#endif

static volatile const uint32_t *const vi = (void *)0xa4400000u, *const ai = (void *)0xa4500000u;
static volatile const uint32_t *const sp = (void *)0xa4040000u, *const dpc = (void *)0xa410000cu;
static volatile uint32_t *const mi = (void *)0xa4300000u;
static volatile const uint32_t *const ri = (void *)0xa4700000u;
static volatile const uint32_t *const pi = (void *)0xa4600010u, *const si = (void *)0xa4800018u;
static volatile uint32_t *const imem = (void *)0xa4001000u;
extern const uint32_t mode_observer[], mode_observer_end[];

struct bracket { uint32_t lo, hi; };
struct sample { struct bracket count; uint32_t raw; };
struct row { uint32_t command, aperture; struct bracket write; struct sample samples[3]; };
struct quiet {
    uint32_t vi, h_start, beam, ai_ctl, ai_len, ai_status, sp_status, full, busy;
    uint32_t dp_status, pi, si, refresh, mi_mode, mi_intr;
};
struct chip {
    uint32_t address, restore, sentinel_errors;
    struct row rows[ROWS];
};
static volatile struct row *const local = (void *)0xa4000100u;
static _Alignas(16) struct {
    uint32_t magic, version, ready, failed, tv, size, installed, tested;
    struct quiet before, after;
    uint32_t original_hash[SLOTS], restored_hash[SLOTS], restored_errors, active_mi;
    struct row absent;
    struct chip chips[SLOTS];
} report
    ACCU_BOOT_PACKET
    ;
_Static_assert(sizeof(struct row) == 52 && sizeof report == PACKET_SIZE, "MODE current USB layout");
_Static_assert(0x100 + ROWS * sizeof(struct row) <= 0x1000, "DMEM sample record");

static void sync_bus(void)
{
    __asm__ volatile("sync" ::: "memory");
}

static struct quiet state(void)
{
    return (struct quiet){vi[0], vi[9], vi[4], ai[2], ai[1], ai[3], sp[4], sp[5], sp[6],
                          *dpc, *pi, *si, ri[4], mi[0], mi[2]};
}

static bool quiet(struct quiet d)
{
    return !d.vi && !(d.ai_ctl & 1) && !d.ai_len && !(d.ai_status & 0x80000000u) &&
           (d.sp_status & 0xd) == 1 && !d.full && !d.busy && !(d.dp_status & 0x742) &&
           !((d.pi | d.si) & 3) && (d.refresh & (1 << 17)) && !(d.mi_mode & 0x300) &&
           !(d.mi_intr & 0x3f);
}

static void observe(uint32_t address, const struct row *plan, unsigned rows, struct row *result)
{
    for (unsigned i = 0; i < rows; ++i)
        local[i] = plan[i];
    sync_bus();
    typedef void (*kernel)(uint32_t, volatile struct row *, unsigned, uint32_t);
    ((kernel)(uintptr_t)imem)(address, local, rows, report.before.mi_mode & 0x7f);
    for (unsigned i = 0; i < rows; ++i) {
        result[i] = local[i];
        if (result[i].command != plan[i].command || result[i].aperture != plan[i].aperture)
            report.failed |= BAD_READBACK;
    }
}

static uint32_t command(uint32_t original, unsigned seed)
{
    const unsigned c = seed ^ 63;
    return (original & ~((uint32_t)CURRENT)) |
           (c & 1) << 6 | (c & 2) << 13 | (c & 4) << 20 |
           (c & 8) << 4 | (c & 16) << 11 | (c & 32) << 18;
}

static void observe_chip(struct chip *chip, unsigned slot)
{
    struct row plan[ROWS] = {{.aperture = 1}};
    unsigned at = 1;
#ifdef ACCU64_AUTO_SETTLE
    for (unsigned visit = 0; visit < VISITS; ++visit) {
        const unsigned arms = APPROACHES * APERTURES;
        for (unsigned k = 0; k < arms; ++k) {
            const unsigned arm = (visit ^ (slot & 1)) ? arms - 1 - k : k;
            const unsigned prev = arm < APERTURES ? 28 : 34;
            plan[at++].command = command(chip->restore, prev);
            plan[at++] = (struct row){.command = command(chip->restore, 31),
                                      .aperture = 1 + arm % APERTURES};
            plan[at++] = (struct row){.command = chip->restore, .aperture = 1};
        }
    }
#else
    for (unsigned visit = 0; visit < 2; ++visit) {
        for (unsigned k = 0; k < 11; ++k) {
            const unsigned seed = (visit ^ (slot & 1)) ? 36 - k : 26 + k;
            plan[at++].command = command(chip->restore, seed);
        }
        plan[at++] = (struct row){.command = chip->restore, .aperture = 1};
    }
    for (unsigned visit = 0; visit < 2; ++visit) {
        const unsigned prev = (visit ^ (slot & 1)) ? 34 : 28;
        plan[at++].command = command(chip->restore, prev);
        plan[at++] = (struct row){.command = command(chip->restore, 31), .aperture = 1};
        plan[at++] = (struct row){.command = chip->restore, .aperture = 1};
    }
#endif
    if (at != ROWS) {
        report.failed |= BAD_MODE;
        return;
    }
    observe(chip->address, plan, at, chip->rows);
    ++report.tested;
}

static volatile uint32_t *scratch(unsigned slot)
{
    return (void *)(uintptr_t)(0xa0101000u + slot * 0x200000u);
}

static uint32_t pattern(unsigned slot, unsigned word)
{
    return 0x83bdd47bu ^ (slot + 1) * 0x12bda885u ^ (word + 1) * 0x6bc93853u;
}

static bool empty(struct sample s)
{
    return !s.count.lo && !s.count.hi && !s.raw;
}

static bool valid_readback(const struct row *r, bool installed, unsigned slot)
{
    const struct sample *s = r->samples;
    const unsigned aperture = r->aperture;
    if (r->write.hi - r->write.lo >= 20000)
        return false;
    uint32_t previous = r->write.hi;
    const unsigned first = aperture == 2 ? 1 : 0;
    const unsigned end = aperture == 1 ? 3 : 2;
    for (unsigned i = first; i < end; ++i) {
        if (s[i].count.lo - previous >= 20000 || s[i].count.hi - s[i].count.lo >= 20000)
            return false;
        const bool mode = i || aperture <= 3;
        if (mode && installed && !(s[i].raw & 0x02000000u))
            return false;
        previous = s[i].count.hi;
    }
    if (aperture <= 1) {
        if (s[0].count.lo - r->write.hi < 512)
            return false;
        return aperture ? s[2].count.lo - s[1].count.hi >= 4096 : empty(s[2]);
    }
    if ((aperture == 2 && !empty(s[0])) ||
        (aperture != 2 && s[0].count.lo - r->write.hi < 512) ||
        (aperture == 4 && s[0].raw) || (aperture == 6 && s[0].raw != pattern(slot, 0)))
        return false;
    const uint32_t latest = s[1].count.lo - r->write.hi;
    return empty(s[2]) && latest >= 1024 && latest < 20000;
}

#ifndef ACCU64_AUTO_SETTLE
static unsigned current_code(uint32_t mode)
{
    return ((mode >> 6) & 1) | ((mode >> 13) & 2) | ((mode >> 20) & 4) |
           ((mode >> 4) & 8) | ((mode >> 11) & 16) | ((mode >> 18) & 32);
}

static bool sweep_has_non_echo(void)
{
    /* Seeds 27 through 36 each produced a non-echoed pair on the cold references. */
    uint32_t non_echo = 0;
    for (unsigned slot = 0; slot < report.tested; ++slot)
        for (unsigned visit = 0; visit < 2; ++visit)
            for (unsigned k = 0; k < 11; ++k) {
                const struct row *r = &report.chips[slot].rows[1 + visit * 12 + k];
                const unsigned seed = current_code(r->command) ^ 63;
                if (seed < 26 || seed > 36)
                    return false;
                if (current_code(r->samples[0].raw) != seed || current_code(r->samples[1].raw) != seed)
                    non_echo |= 1u << (seed - 26);
            }
    return (non_echo & 0x7fe) == 0x7fe;
}
#endif

static void score_readbacks(void)
{
    if (!valid_readback(&report.absent, false, 0))
        report.failed |= BAD_READBACK;
    for (unsigned i = 0; i < report.tested; ++i)
        for (unsigned j = 0; j < ROWS; ++j)
            if (!valid_readback(&report.chips[i].rows[j], true, i))
                report.failed |= BAD_READBACK;
#ifndef ACCU64_AUTO_SETTLE
    if (!report.failed && !sweep_has_non_echo())
        report.failed |= BAD_READBACK;
#endif
}

static uint32_t hash(volatile const uint32_t *page)
{
    uint32_t h = 2166136261u;
    for (unsigned i = 0; i < WORDS; ++i)
        h = (h ^ page[i]) * 16777619u;
    return h;
}

static void run(unsigned slots)
{
    uint32_t saved[SLOTS][WORDS];
    for (unsigned s = 0; s < slots; ++s) {
        volatile uint32_t *const page = scratch(s);
        report.original_hash[s] = hash(page);
        for (unsigned i = 0; i < WORDS; ++i) {
            saved[s][i] = page[i];
            page[i] = pattern(s, i);
        }
    }
    sync_bus();
    const struct row blank = {.aperture = 1};
    observe(MODE_BASE + slots * STRIDE, &blank, 1, &report.absent);
    for (unsigned s = 0; s < slots; ++s) {
        struct chip *const chip = &report.chips[s];
        observe_chip(chip, s);
        for (unsigned n = 0; n < slots; ++n) {
            volatile const uint32_t *const page = scratch(n);
            for (unsigned i = 0; i < WORDS; ++i)
                chip->sentinel_errors += page[i] != pattern(n, i);
        }
        if (chip->sentinel_errors) {
            report.failed |= BAD_SCRATCH;
            break;
        }
    }
    for (unsigned s = 0; s < slots; ++s) {
        volatile uint32_t *const page = scratch(s);
        for (unsigned i = 0; i < WORDS; ++i)
            page[i] = saved[s][i];
        sync_bus();
        report.restored_hash[s] = hash(page);
        for (unsigned i = 0; i < WORDS; ++i)
            report.restored_errors += page[i] != saved[s][i];
    }
    if (report.restored_errors)
        report.failed |= BAD_SCRATCH;
}

void ACCU_MODE_CAPTURE(void)
{
    report.magic = MAGIC;
    report.version = VERSION;
    report.tv = get_tv_type();
    report.size = get_memory_size();
    const unsigned slots = report.size >> 21;
    const volatile uint32_t *const ledger = (void *)ACCU_IPL3_MODE_ADDRESS;
    report.installed = ledger[1];
    disable_interrupts();
    report.before = state();
    const unsigned words = mode_observer_end - mode_observer;
    bool rejected_device_state = false;
    if (report.tv != TV_NTSC || (report.size != 0x400000 && report.size != 0x800000) ||
        ledger[0] != BOOT_LEDGER || report.installed != (1u << slots) - 1)
        report.failed |= BAD_BOOT;
    else if (!quiet(report.before)) {
        rejected_device_state = true;
        report.failed |= BAD_DEVICE;
    } else if (words * sizeof(uint32_t) > 4096)
        report.failed |= BAD_KERNEL;
    else {
        for (unsigned s = 0; s < slots; ++s) {
            report.chips[s].address = MODE_BASE + s * STRIDE;
            report.chips[s].restore = ledger[s + 2];
            if ((ledger[s + 2] & ~((uint32_t)CURRENT)) != AUTO_MODE)
                report.failed |= BAD_MODE;
        }
        if (!report.failed) {
            uint32_t saved_code[1024];
            uint32_t saved_data[ROWS * sizeof(struct row) / sizeof(uint32_t)];
            volatile uint32_t *const dmem = (void *)local;
            for (unsigned w = 0; w < words; ++w)
                saved_code[w] = imem[w];
            for (unsigned w = 0; w < sizeof saved_data / sizeof *saved_data; ++w)
                saved_data[w] = dmem[w];
            for (unsigned w = 0; w < words; ++w)
                imem[w] = mode_observer[w];
            sync_bus();
            for (unsigned w = 0; w < words; ++w)
                if (imem[w] != mode_observer[w])
                    report.failed |= BAD_KERNEL;
            if (!report.failed) {
                const uint32_t length = report.before.mi_mode & 0x7f;
                /* The boot path can leave MI repeat set. Use single writes
                   during the experiment and restore the incoming latch. */
                mi[0] = length | 0x80;
                sync_bus();
                report.active_mi = mi[0];
                if (report.active_mi != length)
                    report.failed |= BAD_DEVICE;
                else
                    run(slots);
                mi[0] = length | ((report.before.mi_mode & 0x80) ? 0x100 : 0x80);
                sync_bus();
            }
            for (unsigned w = 0; w < words; ++w)
                imem[w] = saved_code[w];
            for (unsigned w = 0; w < sizeof saved_data / sizeof *saved_data; ++w)
                dmem[w] = saved_data[w];
            sync_bus();
        }
    }
    report.after = state();
    if (!quiet(report.after) || report.before.mi_mode != report.after.mi_mode ||
        ((report.before.refresh ^ report.after.refresh) & ~0x10000u))
        report.failed |= BAD_DEVICE;
    if (!report.failed)
        score_readbacks();
    enable_interrupts();
    report.ready = 1;
    data_cache_hit_writeback(&report, sizeof report);
    if (rejected_device_state)
        accu_boot_probe_reject_device_state(ACCU_MODE_ID, &report, sizeof report);
    else
        accu_boot_probe_record(ACCU_MODE_ID, report.failed, &report, sizeof report);
}
