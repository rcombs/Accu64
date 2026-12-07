#include <libdragon.h>
#include <stdint.h>
#include <usb.h>

enum {
    MAGIC = 0x42434e32, EARLY_WORDS = 12, ITERATIONS = 1 << 21,
    THRESHOLD = 23437500, BLOCKS = 32, BLOCK_BYTES = 16 * 1024,
    SOURCE_BYTES = 4 * BLOCK_BYTES, GUARD_WORDS = 8,
    STATUS_PI = 4, MI_PI = 16, PI_ACK = 2, PI_LIMIT = 400000,
};
enum { BAD_SETUP = 1, BAD_PI = 2, BAD_GUARD = 4 };
#define GUARD UINT32_C(0x68ab750f)

static volatile const uint32_t *const vi = (void *)0xa4400000u, *const mi = (void *)0xa4300008u;
static volatile uint32_t *const pi = (void *)0xa4600000u;

struct bracket { uint32_t lo, hi; };
struct snapshot {
    struct bracket count;
    uint32_t compare, cause, status, control, current, intr, v_sync, h_sync, mi, mask, pi;
};
struct pi_event {
    struct bracket issue, raw;
    uint32_t mi, status, after_ack, verified, hash, guards;
};
extern const struct snapshot boot_count_elf;
extern uint32_t boot_count_work(uint32_t iterations, uint32_t step, uint32_t stride);

static _Alignas(64) uint32_t destination[2 * GUARD_WORDS + BLOCK_BYTES / 4];
static _Alignas(16) struct {
    uint32_t magic, version, ready, failed, tv, threshold, iterations, blocks;
    uint32_t early[EARLY_WORDS];
    struct snapshot elf, main, cpu_begin, cpu_end, before_guard, after_guard;
    uint32_t cpu_result, source, pi_config[4], waited, release;
    struct pi_event transfers[BLOCKS];
} report;
_Static_assert(sizeof report == 1704, "Boot Count USB layout");

static void sync_bus(void)
{
    __asm__ volatile("sync" ::: "memory");
}

static struct snapshot snapshot(void)
{
    struct snapshot s;
    s.count.lo = TICKS_READ();
    __asm__ volatile("mfc0 %0,$11" : "=r"(s.compare));
    __asm__ volatile("mfc0 %0,$13" : "=r"(s.cause));
    __asm__ volatile("mfc0 %0,$12" : "=r"(s.status));
    s.control = vi[0];
    s.current = vi[4];
    s.intr = vi[3];
    s.v_sync = vi[6];
    s.h_sync = vi[7];
    s.mi = mi[0];
    s.mask = mi[1];
    s.pi = pi[STATUS_PI];
    s.count.hi = TICKS_READ();
    return s;
}

static bool transfer(unsigned block, volatile uint32_t *buffer)
{
    struct pi_event *const row = &report.transfers[block];
    pi[0] = PhysicalAddr(destination + GUARD_WORDS);
    pi[1] = report.source + block % 4 * BLOCK_BYTES;
    sync_bus();
    row->issue.lo = TICKS_READ();
    pi[3] = BLOCK_BYTES - 1;
    sync_bus();
    row->issue.hi = TICKS_READ();
    row->raw.lo = row->issue.lo;
    for (;;) {
        const uint32_t lo = TICKS_READ();
        const uint32_t raw = mi[0];
        if (raw & MI_PI) {
            row->raw.hi = TICKS_READ();
            row->mi = raw;
            break;
        }
        if (lo - row->issue.lo >= PI_LIMIT)
            return false;
        row->raw.lo = lo;
    }
    row->status = pi[STATUS_PI];
    pi[STATUS_PI] = PI_ACK;
    sync_bus();
    row->after_ack = mi[0];
    uint32_t hash = UINT32_C(2166136261);
    for (unsigned i = 0; i < BLOCK_BYTES / 4; ++i)
        hash = (hash ^ buffer[GUARD_WORDS + i]) * UINT32_C(16777619);
    row->hash = hash;
    for (unsigned i = 0; i < GUARD_WORDS; ++i)
        row->guards += buffer[i] != GUARD || buffer[GUARD_WORDS + BLOCK_BYTES / 4 + i] != GUARD;
    row->verified = TICKS_READ();
    ++report.blocks;
    return !(row->status & 7) && !(row->after_ack & MI_PI) && !row->guards;
}

static void measure(void)
{
    if (report.tv != TV_NTSC || dfs_init(DFS_DEFAULT_LOCATION) != DFS_ESUCCESS ||
        dfs_rom_size("/count.bin") != SOURCE_BYTES) {
        report.failed = BAD_SETUP;
        return;
    }
    report.source = dfs_rom_addr("/count.bin") & 0x1fffffffu;
    if (report.source < 0x10000000u || report.source >= 0x1fc00000u - SOURCE_BYTES ||
        report.source & 1 || pi[STATUS_PI] & 7) {
        report.failed = BAD_SETUP;
        return;
    }
    for (unsigned i = 0; i < 4; ++i)
        report.pi_config[i] = pi[5 + i];
    pi[STATUS_PI] = PI_ACK;
    volatile uint32_t *const buffer = UncachedAddr(destination);
    for (unsigned i = 0; i < GUARD_WORDS; ++i)
        buffer[i] = buffer[GUARD_WORDS + BLOCK_BYTES / 4 + i] = GUARD;
    sync_bus();

    report.cpu_begin = snapshot();
    report.cpu_result = boot_count_work(ITERATIONS, 0x47, 0x25);
    report.cpu_end = snapshot();
    for (unsigned block = 0; block < BLOCKS; ++block) {
        if (!transfer(block, buffer)) {
            report.failed = BAD_PI;
            return;
        }
    }

    report.before_guard = snapshot();
    report.waited = report.before_guard.count.lo < THRESHOLD;
    uint32_t count = report.before_guard.count.hi;
    if (report.waited) {
        do {
            count = TICKS_READ();
        } while (count < THRESHOLD && count - report.before_guard.count.lo <= THRESHOLD);
        if (count < THRESHOLD) {
            report.failed = BAD_GUARD;
            return;
        }
    }
    report.release = count;
    report.after_guard = snapshot();
}

int main(void)
{
    report.main = snapshot();
    report.elf = *(const struct snapshot *)UncachedAddr(&boot_count_elf);
    const volatile uint32_t *const dmem = (void *)0xa4000010u;
    for (unsigned i = 0; i < EARLY_WORDS; ++i)
        report.early[i] = dmem[i];
    report.magic = MAGIC;
    report.version = 1;
    report.tv = get_tv_type();
    report.threshold = THRESHOLD;
    report.iterations = ITERATIONS;
    disable_interrupts();
    measure();
    enable_interrupts();
    report.ready = 1;
    data_cache_hit_writeback(&report, sizeof report);
    if (usb_initialize())
        usb_write(DATATYPE_RAWBINARY, &report, sizeof report);
    for (;;) {}
}
