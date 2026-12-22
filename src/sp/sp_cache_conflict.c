#define PROBE_ID ACCU_SP_CACHE_CONFLICT
#include "probe_devices.h"
#include "probe_capture.h"
#include "rdram_fixtures.h"

#include <rdk.h>
#include <stdint.h>

enum { VISITS = 4, MODES = 2, INDEX_PERIOD = 8192, LINE_BYTES = 16, DMA_LOCAL = 0x6c0 };
enum { SI_DRAM, SI_RD64B, SI_UNUSED2, SI_UNUSED3, SI_WR64B, SI_UNUSED5, SI_STATUS };
#define OLD UINT32_C(0x719435b2)
#define ALIAS UINT32_C(0x5f7829ad)
#define GUARD UINT32_C(0x182fa590)

static const uint32_t payload[] = {OLD, 0xbedc4207, 0x182fa590, 0x4de07631};
#define arena (*(uint32_t (*)[(INDEX_PERIOD + 2 * LINE_BYTES) / 4])(accu_scratch + 0xc000))
#define joybus (*(uint8_t (*)[64])accu_scratch)
static volatile uint32_t *const sp = (void *)0xa4040010u;
static volatile uint32_t *const dmem = (void *)0xa4000000u, *const imem = (void *)0xa4001000u;
static volatile uint32_t *const si = (void *)0xa4800000u, *const vi = (void *)0xa4400000u;
static volatile const uint32_t *const mi = (void *)0xa4300008u;
static volatile const uint32_t *const ai = (void *)0xa4500000u, *const dp = (void *)0xa410000cu;
static volatile const uint32_t *const pi = (void *)0xa4600010u;
extern const uint32_t dma_program[], dma_program_end[];

struct bracket { uint32_t lo, hi; };
struct si_stamp { struct bracket issue, irq, ack; uint32_t status, ack_mi; };
struct sp_stamp {
    struct bracket release, irq, read;
    uint32_t mi, status, mem, dram, len, pc, backing, data[4];
    struct bracket ack;
    uint32_t ack_mi;
};
struct cpu_stamp {
    uint32_t initial;
    struct bracket store;
    uint32_t after_store, cached;
    struct bracket access;
    uint32_t alias, after_access;
    struct sp_stamp phase[2];
};
struct row {
    uint32_t visit, conflict, error;
    struct si_stamp si[2];
    struct cpu_stamp cpu;
};
struct cache_probe_packet {
    uint32_t magic, version, ready, errors, complete, source, control, conflict;
    struct row rows[VISITS][MODES];
};
#define packet (*(struct cache_probe_packet *)(accu_scratch + 0x20000))
_Static_assert(0x20000 + sizeof packet <= ACCU_SCRATCH_BYTES, "Refill packet fits in scratch RAM");
_Static_assert(offsetof(struct cpu_stamp, phase) == 36 && sizeof(struct sp_stamp) == 80, "Assembly trace");
_Static_assert(sizeof packet == 2208, "USB packet layout");

extern bool cache_conflict_probe(uint32_t *cached, volatile uint32_t *uncached, uint32_t *load,
                                 volatile struct cpu_stamp *trace);

static void fence(void)
{
    __asm__ volatile("sync" ::: "memory");
}

static bool si_transfer(unsigned port, volatile struct si_stamp *record)
{
    si[SI_DRAM] = PhysicalAddr(joybus);
    record->issue.lo = TICKS_READ();
    si[port] = 0x1fc007c0u;
    fence();
    record->issue.hi = TICKS_READ();
    uint32_t previous = record->issue.lo;
    do {
        const uint32_t before = TICKS_READ();

        if (*mi & 2) {
            record->irq = (struct bracket){previous, TICKS_READ()};
            record->status = si[SI_STATUS];
            record->ack.lo = TICKS_READ();
            si[SI_STATUS] = 0;
            fence();
            record->ack_mi = *mi;
            record->ack.hi = TICKS_READ();
            return !(record->ack_mi & 2);
        }
        previous = before;
    } while (TICKS_READ() - record->issue.lo < TICKS_FROM_MS(40));
    return false;
}

/* Use the SI reply as a data witness. An interrupt alone cannot establish which
 * bytes survived the cache conflict. */
static bool controller_info(volatile struct row *row)
{
    static const uint8_t info[64] = {[0] = 1, [1] = 3, [2] = 0, [6] = 0xfe, [63] = 1};
    memcpy(joybus, info, sizeof joybus);
    data_cache_hit_writeback_invalidate(joybus, sizeof joybus);
    return si_transfer(SI_WR64B, &row->si[0]) && si_transfer(SI_RD64B, &row->si[1]);
}

static void test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_sp_video(result))
        return;
    if (!accu_probe_quiet_ntsc_video()) {
        accu_exact(result, 1, 0);
        return;
    }

    memset(&packet, 0, sizeof packet);
    data_cache_hit_writeback_invalidate(&packet, sizeof packet);
    volatile struct cache_probe_packet *const out = UncachedAddr(&packet);
    out->magic = 0x53434331;
    out->version = 1;
    out->source = PhysicalAddr(arena);
    out->conflict = out->source + INDEX_PERIOD;
    out->control = out->conflict + LINE_BYTES;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);

    if ((*sp & 0xd) != 1 || (*dp & 0x742) || (*pi & 3) || (si[SI_STATUS] & 3) || ai[1] || (*mi & 0x37)) {
        out->errors = 1;
    } else {
        const uint32_t saved_vi = vi[0], saved_h = vi[9], saved_si = si[SI_DRAM];
        vi[9] = 0;
        vi[0] = 0;
        fence();
        for (unsigned i = 0; i < dma_program_end - dma_program; ++i)
            imem[i] = dma_program[i];
        dmem[0] = out->source;
        dmem[DMA_LOCAL / 4 - 1] = dmem[DMA_LOCAL / 4 + 4] = GUARD;

        for (unsigned visit = 0; visit < VISITS && !out->errors; ++visit) {
            for (unsigned step = 0; step < MODES && !out->errors; ++step) {
                const unsigned conflict = step ^ (visit & 1);
                volatile struct row *const row = &out->rows[visit][conflict];
                row->visit = visit;
                row->conflict = conflict;
                if (!controller_info(row)) {
                    out->errors = row->error = 2;
                    break;
                }
                data_cache_hit_writeback_invalidate(arena, sizeof arena);
                volatile uint32_t *const backing = UncachedAddr(arena);
                for (unsigned i = 0; i < sizeof payload / sizeof *payload; ++i)
                    backing[i] = payload[i];
                backing[4] = GUARD;
                backing[INDEX_PERIOD / 4] = backing[(INDEX_PERIOD + LINE_BYTES) / 4] = ALIAS;
                fence();
                uint32_t *const load = arena + (INDEX_PERIOD + (conflict ? 0 : LINE_BYTES)) / 4;
                if (!cache_conflict_probe(arena, backing, load, &row->cpu))
                    out->errors = row->error = 4;
                if (backing[4] != GUARD || dmem[DMA_LOCAL / 4 - 1] != GUARD ||
                        dmem[DMA_LOCAL / 4 + 4] != GUARD)
                    out->errors |= row->error = 8;
                out->complete += !row->error;
            }
        }

        data_cache_hit_writeback_invalidate(arena, sizeof arena);
        if (!(si[SI_STATUS] & 3)) {
            si[SI_STATUS] = 0;
            si[SI_DRAM] = saved_si;
        }
        vi[9] = saved_h;
        vi[0] = saved_vi;
    }
    *sp = 0x2a;
    fence();
    out->ready = 1;
    fence();

    accu_probe_capture(PROBE_ID, &packet, sizeof packet);
    accu_exact(result, out->errors, 0);
}

ACCU_TEST_TABLE(accu_sp_cache_conflict_tests) = {
    {ACCU_SP_CACHE_CONFLICT, "sp.cache-conflict", test, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI},
    {0},
};
