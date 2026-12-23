#include "console_output.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "report.h"
#include "rdram_fixtures.h"
#include "scratch_code.h"
#include "test_policy.h"

#include <mi.h>
#include <rdk.h>

enum {
    ID = 2678, MAGIC = 0x4d524432, /* MRD2 */
    REGISTER_MAP = 1, CPU_MAP = 2, REPEAT_MAP = 3, PI_MAP = 4, SP_MAP = 5,
    WORKING = 1, IGNORED, MIRRORED, UNVERIFIED, REGISTER_ONLY, OCCUPIED, UNREFRESHED,
    BAD_CONTROL = 1, BAD_RESTORE = 2, BAD_REPEAT = 4, BAD_DMA = 8,
    BAD_SCOPE = 16, BAD_SETUP = 32,
    LOW = 0x1b8900, CODE = 0x801b8700, CODE_BYTES = 0x100,
    SPARE_ID = 4, SPARE = 2, MIB = 0x100000, SLOTS = 4,
    MARGIN = 16, WINDOW = 160, WORDS = WINDOW / 4,
    CODES = 128, LANES = 8, REPEAT_ROWS = LANES + 3 + CODES * LANES + 8,
    DMA_ROWS = 15, MAX_ALIAS_BYTES = 4 * WINDOW,
    SB = 0, SW = 1, SD = 2,
};
#define PATTERN UINT64_C(0xa7c3f16d59350bee)

static volatile uint32_t *const ri = (void *)0xa4700000u;
static volatile uint32_t *const pi = (void *)0xa4600000u;
static volatile uint32_t *const sp = (void *)0xa4040000u;
static volatile uint32_t *const dmem = (void *)0xa4000000u;
static volatile const uint32_t *const vi = (void *)0xa4400000u;
static volatile const uint32_t *const ai = (void *)0xa4500000u;
static volatile const uint32_t *const si = (void *)0xa4800018u;
static volatile const uint32_t *const dp = (void *)0xa410000cu;

extern const uint32_t accu_repeat_device_sb[], accu_repeat_device_sw[];
extern const uint32_t accu_repeat_device_sd[], accu_repeat_device_end[];
static const uint32_t *const stores[] = {
    accu_repeat_device_sb, accu_repeat_device_sw, accu_repeat_device_sd,
};

struct chip { uint32_t type, id, mode, maker; };
struct repeat_row {
    uint32_t width, lane, command, mode, issue_lo, drain_hi;
    uint8_t image[WINDOW];
};
struct dma_row {
    uint32_t client, lane, length, programmed, source, start_ram, start_source, end_ram, end_source;
    uint32_t start_status, end_status, pending, issue_lo, issued_hi, last_busy, first_idle;
    uint8_t image[SLOTS + 1][WINDOW];
};
struct alias_byte { uint16_t slot, offset; uint32_t value; };
struct packet {
    uint32_t magic, scope, physical, verdict, errors, refresh_before, refresh_after;
    uint32_t complete, alias_count, alias_trial, cpu_first_bad, got_word, restore_diff, source;
    struct chip installed[SLOTS], vacant, moved, restored;
    uint32_t installed_refrow[2], moved_refrow[2], spare_crc[2];
    union {
        struct chip alternate[SLOTS];
        struct repeat_row repeat[REPEAT_ROWS];
        struct dma_row dma[DMA_ROWS];
    } data;
    struct alias_byte aliases[MAX_ALIAS_BYTES];
};
#define raw (*(struct packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof raw <= ACCU_probe_packet_BYTES, "Repeat map packet fits shared RAW workspace");
_Static_assert(LOW - MARGIN >= (ACCU_SCRATCH_BASE & 0x1fffffffu) &&
               LOW - MARGIN + WINDOW < (ACCU_SCRATCH_BASE & 0x1fffffffu) + ACCU_PROBE_PACKET_OFFSET &&
               LOW + 2 * MIB - MARGIN >= ACCU_EXPANSION_FIXTURE_BASE &&
               LOW + 6 * MIB - MARGIN + WINDOW <= ACCU_EXPANSION_FIXTURE_END &&
               (LOW & 0x7ff) == 0x100 && MARGIN + 128 <= WINDOW,
               "Guarded windows fit in reserved RAM and the forward repeat stays in one row");
_Static_assert(CODE >= ACCU_SCRATCH_BASE && (CODE & 31) == 0 &&
               (CODE & 0x1fffffffu) + CODE_BYTES <= LOW - MARGIN,
               "Repeat entry lines fit outside the guarded destination");

/* All live state is in the base-RAM overlay, test stack, RAW arena or SP
 * local memory. The original owner at 4 MiB contains only its scratch
 * window. No allocator or USB path runs while that owner is moved. */
static struct {
    uint32_t save[SLOTS][WORDS];
    uint32_t mode, pi_ram, pi_cart, target_id;
    uint32_t cart_tag[33];
    bool windows, pi_owned, moved, used_repeat, check_spare;
} saved;

static void fence(void)
{
    __asm__ volatile("sync" ::: "memory");
}

static uint32_t window_address(unsigned slot)
{
    return LOW + slot * 2 * MIB;
}

static volatile uint32_t *window(uint32_t address)
{
    return (void *)(uintptr_t)(0xa0000000u | (address - MARGIN));
}

static uint32_t tag(unsigned slot, unsigned index)
{
    uint32_t word = 0;
    for (unsigned lane = 0; lane < 4; ++lane)
        word = (word << 8) | (0x10u + ((index + slot * 5 + lane * 3) & 31));
    return word;
}

static void snapshot_windows(void)
{
    for (unsigned slot = 0; slot < SLOTS; ++slot) {
        unsigned address = window_address(slot);
        data_cache_hit_writeback_invalidate((void *)(uintptr_t)(0x80000000u | (address - MARGIN)), WINDOW);
        volatile uint32_t *const p = window(address);
        for (unsigned i = 0; i < WORDS; ++i)
            saved.save[slot][i] = p[i];
    }
    saved.windows = true;
}

static void fill_window(uint32_t address, unsigned slot)
{
    volatile uint32_t *const p = window(address);
    for (unsigned i = 0; i < WORDS; ++i)
        p[i] = tag(slot, i);
    fence();
}

static unsigned different(uint32_t address, unsigned slot)
{
    volatile const uint32_t *const p = window(address);
    unsigned n = 0;
    for (unsigned i = 0; i < WORDS; ++i)
        if (p[i] != tag(slot, i)) {
            if (raw.cpu_first_bad == UINT32_MAX) {
                raw.cpu_first_bad = (address - MARGIN) + i * 4;
                raw.got_word = p[i];
            }
            ++n;
        }
    return n;
}

/* The pinned IPL3 documents RAC2's 1 KiB stride and byte-swapped words.
 * Match the runtime memory-map probes by selecting
 * upper mode around the access. DEVICE_ID changes its own register address.
 * Every write here is to one ID's register slot. All proposed IDs fit in
 * bits 5:0 and therefore in DEVICE_ID bits 7:2. */
static volatile uint32_t *registers(unsigned id)
{
    return (void *)(uintptr_t)(0xa3f00000u + (id << 10));
}

static uint32_t read_reg(unsigned id, unsigned reg)
{
    uint32_t value;
    __asm__ volatile("sw %[select],0(%[mi])\n\tsync\n\tlw %[value],0(%[reg])\n\t"
                     "sw %[restore],0(%[mi])\n\tsync"
                     : [value] "=&r"(value)
                     : [mi] "r"(MI_MODE), [reg] "r"(registers(id) + reg),
                       [select] "r"(MI_WMODE_SET_UPPER), [restore] "r"(MI_WMODE_CLR_UPPER)
                     : "memory");
    return __builtin_bswap32(value);
}

static struct chip read_chip(unsigned id)
{
    return (struct chip){read_reg(id, 0), read_reg(id, 1), read_reg(id, 3), read_reg(id, 9)};
}

static bool geometry(uint32_t type)
{
    return (type & 0xfff4) == 0x19b4;
}

static bool same_chip(struct chip chip, unsigned id)
{
    const struct chip original = raw.installed[SPARE];
    /* MODE includes automatic current readback. Compare identity and DE. */
    return chip.type == original.type && chip.maker == original.maker &&
           chip.id == id * 4 && (chip.mode & 2);
}

static void write_id(unsigned from, uint32_t encoded)
{
    registers(from)[1] = __builtin_bswap32(encoded);
    fence();
}

static bool restore_map(void)
{
    if (!saved.moved)
        return true;
    if (same_chip(read_chip(saved.target_id), saved.target_id))
        write_id(saved.target_id, raw.installed[SPARE].id);
    raw.restored = read_chip(SPARE_ID);
    saved.moved = !same_chip(raw.restored, SPARE_ID);
    return !saved.moved;
}

static void observe_refresh(unsigned id, uint32_t sample[2])
{
    sample[0] = read_reg(id, 5);
    const uint32_t start = TICKS_READ();
    while (TICKS_READ() - start < TICKS_FROM_US(220)) {}
    sample[1] = read_reg(id, 5);
}

static bool seen_refresh(const uint32_t sample[2])
{
    /* NEC uPD488170L RefRow holds the refresh row and bank. Use progress
       of the device-local field as a prerequisite, without counting events. */
    return ((sample[0] ^ sample[1]) & 0x000308feu) != 0;
}

static uint32_t spare_checksum(void)
{
    uint8_t *const data = (void *)(uintptr_t)(0x80000000u | SPARE_ID * MIB);
    data_cache_hit_writeback_invalidate(data, 2 * MIB);
    return accu_report_crc32(data, 2 * MIB);
}

static uint32_t store(uint32_t address, unsigned width, uint64_t value, uint32_t command)
{
    typedef uint32_t (*worker)(volatile void *, uint64_t, uint32_t);
    uintptr_t pc = CODE + (stores[width] - accu_repeat_device_sb) * 4;
    return ((worker)pc)((void *)(uintptr_t)(0xa0000000u | address), value, command);
}

/* The register and window verifications precede any return to the suite.
 * A CPU load that never returns has no in-ROM recovery. The scope runner
 * can power off an isolated direct boot after its last arm marker. */
static void drain_clients(void)
{
    if (saved.pi_owned && (pi[4] & 3)) {
        pi[4] = 1;
        fence();
    }
    while ((sp[5] | sp[6]) || (saved.pi_owned && (pi[4] & 3))) {}
}

static void cleanup(void)
{
    drain_clients();
    if (!restore_map())
        for (;;) {}

    if (saved.used_repeat) {
        const uint32_t mode = store(LOW, SD, 0, MI_WMODE_SET_REPEAT | saved.mode);
        if (mode != saved.mode)
            raw.errors |= BAD_RESTORE;
    }

    if (saved.windows) {
        for (unsigned slot = 0; slot < SLOTS; ++slot) {
            volatile uint32_t *const p = window(window_address(slot));
            for (unsigned i = 0; i < WORDS; ++i)
                p[i] = saved.save[slot][i];
        }
        fence();
        for (unsigned slot = 0; slot < SLOTS; ++slot) {
            volatile const uint32_t *const p = window(window_address(slot));
            for (unsigned i = 0; i < WORDS; ++i)
                raw.restore_diff += p[i] != saved.save[slot][i];
        }
        if (raw.restore_diff || *MI_MODE != saved.mode)
            raw.errors |= BAD_RESTORE;
    }
    if (saved.check_spare) {
        raw.spare_crc[1] = spare_checksum();
        if (raw.spare_crc[0] != raw.spare_crc[1])
            raw.errors |= BAD_RESTORE;
    }
    if (saved.pi_owned) {
        pi[4] = 2;
        pi[0] = saved.pi_ram;
        pi[1] = saved.pi_cart;
        fence();
        if (pi[0] != saved.pi_ram || pi[1] != saved.pi_cart || (pi[4] & 15))
            raw.errors |= BAD_RESTORE;
    }
    raw.refresh_after = ri[4];
    /* Refresh bank is a live phase bit. Match the programmed configuration. */
    if ((raw.refresh_before ^ raw.refresh_after) & ~0x10000u)
        raw.errors |= BAD_RESTORE;
    saved = (__typeof__(saved)){0};
    accu_probe_restore_sp_video();
}

static bool quiet(void)
{
    return vi[0] == 0 && (ai[2] & 1) == 0 && ai[1] == 0 && !(ai[3] & 0xc0000000u) &&
           (sp[4] & 0xd) == 1 && !sp[5] && !sp[6] && !(*dp & 0x742) &&
           !(pi[4] & 15) && !(*si & 3) && !(*MI_INTERRUPT & (MI_INTERRUPT_PI | MI_INTERRUPT_SP)) &&
           (ri[4] & 0x20000) && !(*MI_MODE & ~MI_MODE_REPEAT_COUNT);
}

static void arm_marker(unsigned scope)
{
    accu_console_printf("ACCU64/1 PROGRESS MI-DEVICE-ARM %u\n", scope);
}

/* First guard each installed window and establish an uncached read/write
 * control. On a relocated map check for the spare's distinct tag before
 * issuing a store, then verify its new contents after restoring the ID. */
static bool installed_control(void)
{
    snapshot_windows();
    for (unsigned i = 0; i < SLOTS; ++i)
        fill_window(window_address(i), i);
    for (unsigned i = 0; i < SLOTS; ++i)
        if (different(window_address(i), i))
            return false;
    return true;
}

static bool select_map(unsigned id)
{
    raw.vacant = read_chip(id);
    if (geometry(raw.vacant.type)) {
        raw.verdict = OCCUPIED;
        for (unsigned slot = 0; slot < SLOTS; ++slot)
            if (raw.vacant.type == raw.installed[slot].type &&
                raw.vacant.id == raw.installed[slot].id && raw.vacant.maker == raw.installed[slot].maker)
                raw.verdict = MIRRORED;
        return false;
    }

    saved.moved = true;
    write_id(SPARE_ID, id * 4);
    raw.moved = read_chip(id);
    if (same_chip(raw.moved, id))
        return true;

    raw.verdict = IGNORED;
    raw.restored = read_chip(SPARE_ID);
    if (!same_chip(raw.restored, SPARE_ID))
        raw.verdict = UNVERIFIED;
    else
        saved.moved = false;
    return false;
}

static bool mapped_control(uint32_t address)
{
    if (different(address, SPARE)) {
        raw.verdict = UNVERIFIED;
        for (unsigned slot = 0; slot < SLOTS; ++slot)
            if (slot != SPARE && !different(address, slot)) {
                raw.verdict = MIRRORED;
                break;
            }
        return false;
    }

    fill_window(address, SLOTS);
    if (different(address, SLOTS)) {
        raw.verdict = UNVERIFIED;
        return false;
    }
    for (unsigned slot = 0; slot < SLOTS; ++slot)
        if (slot != SPARE && different(window_address(slot), slot)) {
            raw.verdict = MIRRORED;
            return false;
        }
    raw.verdict = WORKING;
    return true;
}

static void capture_image(uint32_t address, uint8_t image[WINDOW])
{
    volatile const uint32_t *const p = window(address);
    for (unsigned i = 0; i < WORDS; ++i) {
        uint32_t word = p[i];
        for (unsigned b = 0; b < 4; ++b)
            image[i * 4 + b] = word >> (24 - b * 8);
    }
}

static uint8_t tag_byte(unsigned slot, unsigned i)
{
    return tag(slot, i / 4) >> (24 - 8 * (i & 3));
}

static bool aliases_intact(unsigned owner)
{
    for (unsigned slot = 0; slot < SLOTS; ++slot) {
        if (slot == owner)
            continue;
        uint8_t image[WINDOW];
        capture_image(window_address(slot), image);
        for (unsigned i = 0; i < WINDOW; ++i)
            if (image[i] != tag_byte(slot, i))
                raw.aliases[raw.alias_count++] = (struct alias_byte){slot, i, image[i]};
    }
    if (raw.alias_count)
        raw.alias_trial = raw.complete;
    return raw.alias_count == 0;
}

static bool repeat_arm(uint32_t address, unsigned owner, unsigned width, unsigned lane, uint32_t command)
{
    fill_window(address, owner);
    struct repeat_row *const row = &raw.data.repeat[raw.complete];
    row->width = width;
    row->lane = lane;
    row->command = command;
    const uint32_t before = *MI_MODE;
    row->issue_lo = TICKS_READ();
    row->mode = store(address + lane, width, PATTERN, command);
    row->drain_hi = TICKS_READ();
    capture_image(address, row->image);

    /* The installed trials use the raw count as the last byte relative to
     * the aligned doubleword. A count below the starting lane writes
     * nothing. SB places the low word on the bus shifted into its word
     * lane, and that word repeats. SW repeats its low word and SD its
     * full doubleword. Ordinary stores independently check the lanes. */
    unsigned period = width == SD ? 8 : width == SW ? 4 : 1;
    uint64_t pattern = PATTERN;
    if (command && width == SB) {
        period = 4;
        pattern = (uint32_t)PATTERN << (8 * (3 - (lane & 3)));
    }
    const unsigned first = MARGIN + lane;
    const unsigned end = command ? MARGIN + (command & 127) + 1 : first + period;
    if (row->mode != (command ? command & 127 : before))
        raw.errors |= BAD_REPEAT;

    for (unsigned i = 0; i < WINDOW; ++i) {
        uint8_t expected = tag_byte(owner, i);
        if (i >= first && i < end)
            expected = pattern >> (8 * (period - 1 - ((i - MARGIN) & (period - 1))));
        if ((!command || address == LOW || width == SD || i < MARGIN || i >= MARGIN + 128) &&
            row->image[i] != expected)
            raw.errors |= BAD_REPEAT;
    }

    const bool clean = aliases_intact(owner);
    if (!clean)
        raw.errors |= BAD_REPEAT;
    ++raw.complete;
    return clean;
}

static void run_repeat(uint32_t address, unsigned owner)
{
    saved.used_repeat = true;
    for (unsigned lane = 0; lane < LANES; ++lane)
        if (!repeat_arm(address, owner, SB, lane, 0))
            return;
    if (!repeat_arm(address, owner, SW, 0, 0) ||
        !repeat_arm(address, owner, SW, 4, 0) ||
        !repeat_arm(address, owner, SD, 0, 0))
        return;
    for (unsigned code = 0; code < CODES; ++code)
        for (unsigned lane = 0; lane < LANES; ++lane)
            if (!repeat_arm(address, owner, SB, lane, MI_WMODE_SET_REPEAT | code))
                return;
    const unsigned controls[] = {0, 7, 8, 127};
    for (unsigned i = 0; i < sizeof controls / sizeof *controls; ++i) {
        if (!repeat_arm(address, owner, SW, 0, MI_WMODE_SET_REPEAT | controls[i]) ||
            !repeat_arm(address, owner, SD, 0, MI_WMODE_SET_REPEAT | controls[i]))
            return;
    }
}

static uint8_t sp_source(unsigned i)
{
    return (i * 19 + 0x35) ^ (i >> 2);
}

static void prepare_sp_source(void)
{
    for (unsigned i = 0; i < 136; i += 4)
        dmem[(0x100 + i) / 4] = (uint32_t)sp_source(i) << 24 |
                                (uint32_t)sp_source(i + 1) << 16 |
                                (uint32_t)sp_source(i + 2) << 8 | sp_source(i + 3);
    fence();
}

static bool wait_dma(struct dma_row *row, bool use_pi)
{
    const unsigned busy = use_pi ? 3 : 4;
    volatile const uint32_t *const status = use_pi ? pi + 4 : sp + 4;
    row->last_busy = row->issue_lo;
    do {
        const uint32_t before = TICKS_READ();
        row->end_status = *status;
        row->first_idle = TICKS_READ();
        if (!(row->end_status & busy))
            return true;
        row->last_busy = before;
    } while (row->first_idle - row->issue_lo < TICKS_FROM_MS(20));
    return false;
}

static void dma_images(struct dma_row *row, uint32_t address, unsigned owner)
{
    capture_image(address, row->image[0]);
    for (unsigned slot = 0; slot < SLOTS; ++slot)
        if (slot != owner)
            capture_image(window_address(slot), row->image[slot + 1]);
}

static bool dma_arm(uint32_t address, unsigned owner, bool use_pi, unsigned lane, unsigned length)
{
    /* Reset every alias because a DMA result can legitimately land in the
     * 24-bit or 23-bit truncation window. The comparison reads all peers. */
    fill_window(address, owner);
    for (unsigned slot = 0; slot < SLOTS; ++slot)
        if (slot != owner)
            fill_window(window_address(slot), slot);

    struct dma_row *const row = &raw.data.dma[raw.complete++];
    row->client = use_pi ? PI_MAP : SP_MAP;
    row->lane = lane;
    row->length = length;
    row->programmed = address + lane;
    row->source = use_pi ? raw.source : 0x100;
    if (use_pi) {
        pi[0] = row->programmed;
        pi[1] = row->source;
        fence();
        row->start_ram = pi[0];
        row->start_source = pi[1];
        row->start_status = pi[4];
        row->issue_lo = TICKS_READ();
        pi[3] = length - 1;
    } else {
        sp[0] = row->source;
        sp[1] = row->programmed;
        fence();
        row->start_ram = sp[1];
        row->start_source = sp[0];
        row->start_status = sp[4];
        row->issue_lo = TICKS_READ();
        sp[3] = length - 1;
    }
    fence();
    row->issued_hi = TICKS_READ();
    const bool done = wait_dma(row, use_pi);
    row->end_ram = use_pi ? pi[0] : sp[1];
    row->end_source = use_pi ? pi[1] : sp[0];
    row->pending = *MI_INTERRUPT;
    if (!done || (use_pi && ((row->end_status & 15) != 8 || !(row->pending & MI_INTERRUPT_PI)))) {
        raw.errors |= BAD_DMA;
        return false;
    }

    dma_images(row, address, owner);
    if (use_pi) {
        pi[4] = 2;
        fence();
    }

    if (address != LOW)
        return true;
    /* Match #2001's DRAM boundary footprint, independently of the cursor.
     * Lengths here are even and the window stays inside one RDRAM row. */
    const unsigned first = 128 - lane;
    const unsigned written = length >= first ? length : length - lane;
    const unsigned end_ram = address + ((written + lane + 7) & ~7u);
    const unsigned end_source = row->source + length;
    if (row->end_ram != end_ram || row->end_source != end_source ||
        (!use_pi && (row->end_status & 0xd) != 1))
        raw.errors |= BAD_DMA;
    for (unsigned i = 0; i < WINDOW; ++i) {
        uint8_t want = tag_byte(owner, i);
        unsigned x = i - (MARGIN + lane);
        if (x < written && (!use_pi || x < first - lane || x >= first))
            want = use_pi ? saved.cart_tag[x / 4] >> (24 - (x & 3) * 8) : sp_source(x);
        if (row->image[0][i] != want)
            raw.errors |= BAD_DMA;
        for (unsigned slot = 1; slot < SLOTS; ++slot)
            if (row->image[slot + 1][i] != tag_byte(slot, i))
                raw.errors |= BAD_DMA;
    }
    return true;
}

static void run_dma(uint32_t address, unsigned owner, bool do_pi, bool do_sp)
{
    const unsigned pi_lengths[] = {126, 128, 130};
    const unsigned sp_lengths[] = {120, 128, 136};
    if (do_pi)
        for (unsigned lane = 0; lane < 8; lane += 2)
            for (unsigned i = 0; i < sizeof pi_lengths / sizeof *pi_lengths; ++i)
                if (!dma_arm(address, owner, true, lane, pi_lengths[i]))
                    return;
    if (do_sp) {
        prepare_sp_source();
        for (unsigned i = 0; i < sizeof sp_lengths / sizeof *sp_lengths; ++i)
            if (!dma_arm(address, owner, false, 0, sp_lengths[i]))
                return;
    }
}

static void finish(struct accu_result *result, bool skip)
{
    size_t bytes = offsetof(struct packet, data);
    unsigned phase = raw.scope >> 4;
    if (raw.alias_count) {
        bytes = offsetof(struct packet, aliases) + raw.alias_count * sizeof *raw.aliases;
    } else if (raw.scope == 0x10) {
        bytes += sizeof raw.data.alternate;
    } else if (phase == REPEAT_MAP) {
        bytes += raw.complete * sizeof *raw.data.repeat;
    } else if (phase == PI_MAP || phase == SP_MAP) {
        bytes += raw.complete * sizeof *raw.data.dma;
    }
    data_cache_hit_writeback(&raw, bytes);
    accu_probe_capture(ID, &raw, bytes);
    if (result->kind != ACCU_PENDING)
        return;
    if (skip && !raw.errors)
        accu_skip(result, ACCU_SKIP_BOOT_DEVICE_STATE);
    else
        accu_exact(result, raw.errors, 0);
}

static void finish_after_cleanup(struct accu_result *result)
{
    finish(result, raw.verdict != WORKING && raw.verdict != REGISTER_ONLY);
}

static void run(struct accu_result *result)
{
    const unsigned scope = accu_test_argument();
    const unsigned phase = scope >> 4;
    unsigned map = scope & 15;
    if (scope && (!phase || phase > SP_MAP || map > 7 ||
                  (!map && (phase == CPU_MAP || phase == SP_MAP)))) {
        accu_exact(result, BAD_SCOPE, 0);
        return;
    }
    if (get_tv_type() != TV_NTSC || get_memory_size() != 8 * MIB) {
        accu_skip(result, ACCU_SKIP_BOOT_DEVICE_STATE);
        return;
    }
    if (!accu_probe_claim_sp_video(result))
        return;

    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    memset(&raw, 0, sizeof raw);
    raw.magic = MAGIC;
    raw.scope = scope;
    raw.cpu_first_bad = UINT32_MAX;
    raw.physical = LOW + (map << 23);
    raw.refresh_before = ri[4];
    if (!accu_probe_quiet_ntsc_video() || !quiet()) {
        raw.errors = BAD_SETUP;
        finish(result, false);
        return;
    }

    const bool pi_scope = phase == PI_MAP;
    if (pi_scope && dfs_init(DFS_DEFAULT_LOCATION) == DFS_ESUCCESS &&
        dfs_rom_size("/payload.bin") == 16384)
        raw.source = ((dfs_rom_addr("/payload.bin") & 0x1fffffffu) + 127) & ~127u;
    if (pi_scope && !raw.source) {
        raw.errors = BAD_SETUP;
        finish(result, false);
        return;
    }
    if (pi_scope) {
        volatile const uint32_t *const cart = (void *)(uintptr_t)(0xa0000000u | raw.source);
        for (unsigned i = 0; i < sizeof saved.cart_tag / sizeof *cart; ++i)
            saved.cart_tag[i] = cart[i];
    }

    if (!quiet()) {
        raw.errors = BAD_SETUP;
        finish(result, false);
        return;
    }
    arm_marker(scope);
    saved.mode = *MI_MODE;
    saved.pi_ram = pi[0];
    saved.pi_cart = pi[1];
    saved.pi_owned = pi_scope;
    saved.target_id = map * 8;
    accu_on_cleanup(cleanup);
    accu_after_cleanup(finish_after_cleanup);
    if (!quiet()) {
        raw.errors = BAD_SETUP;
    } else {
        if (map || phase == REGISTER_MAP) {
            for (unsigned slot = 0; slot < SLOTS; ++slot)
                raw.installed[slot] = read_chip(slot * 2);
            for (unsigned slot = 0; slot < SLOTS; ++slot)
                if (!geometry(raw.installed[slot].type) || raw.installed[slot].id != slot * 8 ||
                    !(raw.installed[slot].mode & 2))
                    raw.verdict = UNVERIFIED;
            if (!map)
                for (unsigned slot = 0; slot < SLOTS; ++slot)
                    raw.data.alternate[slot] = read_chip(slot * 2 + 1);
        }

        if (!raw.verdict) {
            if (map) {
                raw.spare_crc[0] = spare_checksum();
                saved.check_spare = true;
                observe_refresh(SPARE_ID, raw.installed_refrow);
            }
            if (!installed_control())
                raw.errors = BAD_CONTROL;
        }
    }

    if (!raw.verdict && !raw.errors) {
        unsigned owner = map ? SPARE : 0;
        if (phase == REPEAT_MAP &&
            (accu_repeat_device_end - accu_repeat_device_sb) * 4 > CODE_BYTES)
            raw.errors |= BAD_SETUP;
        if (phase == REPEAT_MAP && !raw.errors)
            accu_install_code((void *)CODE, accu_repeat_device_sb,
                              (accu_repeat_device_end - accu_repeat_device_sb) * 4);
        if (!raw.errors && map && select_map(saved.target_id)) {
            observe_refresh(saved.target_id, raw.moved_refrow);
            if (!restore_map())
                for (;;) {}
            if (different(window_address(SPARE), SPARE))
                raw.errors |= BAD_RESTORE;
            else if (phase == REGISTER_MAP)
                raw.verdict = REGISTER_ONLY;
            else if (phase != CPU_MAP &&
                     (!seen_refresh(raw.installed_refrow) || !seen_refresh(raw.moved_refrow)))
                raw.verdict = UNREFRESHED;
        }
        if (!raw.verdict && !raw.errors &&
            (!map || (select_map(saved.target_id) && mapped_control(raw.physical)))) {
            raw.verdict = WORKING;
            if (phase == REPEAT_MAP)
                run_repeat(raw.physical, owner);
            if (phase == PI_MAP || phase == SP_MAP)
                run_dma(raw.physical, owner, phase == PI_MAP, phase == SP_MAP || !map);
        }

        /* Check the bytes in the chip's original window after register-only
         * restoration. For DMA compare against the observations made before
         * restoration, including the original-position slots of other chips. */
        drain_clients();
        if (!restore_map())
            for (;;) {}
        if (map && raw.verdict == WORKING) {
            uint8_t restored[WINDOW];
            capture_image(window_address(SPARE), restored);
            for (unsigned i = 0; i < WINDOW; ++i) {
                uint8_t expected = tag_byte(SLOTS, i);
                if (phase == REPEAT_MAP && raw.complete)
                    expected = raw.data.repeat[raw.complete - 1].image[i];
                if ((phase == PI_MAP || phase == SP_MAP) && raw.complete && !(raw.errors & BAD_DMA))
                    expected = raw.data.dma[raw.complete - 1].image[0][i];
                if (!(raw.errors & BAD_DMA) && restored[i] != expected)
                    raw.errors |= BAD_RESTORE;
            }
        }
    }
}

static const struct accu_parameter_range ranges[] = {
    {0x10, 0x10, 1, "Read-only register inventory"},
    {0x11, 0x17, 1, "Register round trip"},
    {0x21, 0x27, 1, "Normal CPU mapping"},
    {0x30, 0x37, 1, "Repeat SB matrix"},
    {0x40, 0x47, 1, "PI across a 128-byte boundary"},
    {0x51, 0x57, 1, "SP across a 128-byte boundary"},
};
static const struct accu_parameters parameters = {.ranges = ranges, .range_count = sizeof ranges / sizeof *ranges};
const struct accu_test_meta accu_meta_repeat_device = {.parameters = &parameters};
ACCU_TEST_TABLE(accu_mi_repeat_device_tests) = {
    ACCU_ON_DEMAND(ID, "mi.repeat-device-map", run, .expansion = true,
                   .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_repeat_device),
    {0},
};
