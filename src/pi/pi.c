#include "test_policy.h"
#include "accu64.h"
#include "memory/memory_map.h"
#include "rdram_fixtures.h"
#include "cart_rom.h"

enum {
    PI_DRAM_ADDR = 0, PI_CART_ADDR = 1, PI_RD_LEN = 2, PI_WR_LEN = 3, PI_STATUS = 4,
    PI_DMA_BUSY = 1, IO_BUSY = 2, PI_ERROR = 4, PI_INTERRUPT = 8,
    PI_ACK = 2, MI_PI = 0x10, MI_MASK_CLEAR_PI = 0x100, MI_MASK_SET_PI = 0x200,
    CART_ROM = 0x10000000u, COPY_BYTES = 512, POLL_LIMIT = 65536,
};

static volatile uint32_t *const pi = (void *)0xa4600000u;
static volatile const uint32_t *const mi_pending = (void *)0xa4300008u;
static volatile uint32_t *const mi_mask = (void *)0xa430000cu;
#define scratch ACCU_SCRATCH_ARRAY(pi_scratch, uint32_t)
ACCU_SCRATCH_CHECK(pi_scratch, (COPY_BYTES / sizeof(uint32_t)) * sizeof(uint32_t), 16);
static uint32_t saved_dram, saved_cart;
static bool saved_mask, saved_irq;

static bool wait_idle(void)
{
    for (unsigned i = 0; i < POLL_LIMIT; ++i)
        if (!(pi[PI_STATUS] & (PI_DMA_BUSY | IO_BUSY)))
            return true;
    return false;
}

static void restore_pi(void)
{
    /* Do not expose a late interrupt or rewrite the cursor on a wedged PI. */
    if (!wait_idle())
        return;
    /* A completion inherited from the launcher or SDK belongs to the caller.
     * Our DMA can share that pending latch without acknowledging it. */
    if (!saved_irq)
        pi[PI_STATUS] = PI_ACK;
    pi[PI_DRAM_ADDR] = saved_dram;
    pi[PI_CART_ADDR] = saved_cart;
    *mi_mask = saved_mask ? MI_MASK_SET_PI : MI_MASK_CLEAR_PI;
}

static bool prepare_pi(struct accu_result *result)
{
    /* Keep SDK interrupt handlers from using PI between the entry check and
     * cleanup. The guarded runner restores CPU Status even on an early skip. */
    uint32_t sr;
    __asm__ volatile("mfc0 %0,$12" : "=r"(sr));
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(sr & ~1u) : "memory");
    /* The UI/USB poll has returned, but its last hardware transfer may still
     * be finishing. Drain it before saving the cursors or claiming PI. */
    if (!wait_idle() || (pi[PI_STATUS] & PI_ERROR)) {
        accu_skip(result, 1);
        return false;
    }
    return true;
}

static bool claim_pi(struct accu_result *result)
{
    if (!prepare_pi(result))
        return false;
    uint32_t status = pi[PI_STATUS];
    saved_dram = pi[PI_DRAM_ADDR];
    saved_cart = pi[PI_CART_ADDR];
    saved_mask = (*mi_mask & MI_PI) != 0;
    saved_irq = (status & PI_INTERRUPT) || (*mi_pending & MI_PI);
    accu_on_cleanup(restore_pi);
    *mi_mask = MI_MASK_CLEAR_PI;
    return true;
}

static void pi_echo_probe(struct accu_result *r, unsigned id, const uint32_t *addresses, unsigned count)
{
    volatile const uint32_t *const rom = (void *)(uintptr_t)(0xa0000000u | CART_ROM);
    accu_memory_map_progress(id, addresses[0]);
    if (!prepare_pi(r))
        return;

    /* A mapped-ROM control brackets the reads. A cartridge or drive may
       drive an address even when a different setup gives an echo. */
    const uint32_t header = 0x80371240;
    uint32_t before = *rom;
    if (before != header) {
        accu_exact(r, before, header);
        return;
    }

    uint32_t echoed = 0;
    for (unsigned i = 0; i < count; ++i) {
        uint32_t address = addresses[i];
        volatile const uint32_t *target = (void *)(uintptr_t)address;
        uint32_t halfword = address & 0xffffu;
        uint32_t expected = (halfword << 16) | halfword;
        uint32_t first = *target;
        uint32_t second = *target;
        accu_memory_map_record(id, address, expected, first, second);
        echoed |= (uint32_t)(first == expected && second == expected) << i;
    }

    uint32_t after = *rom;
    if (after != header)
        accu_exact(r, after, header);
    else if (id == MAP_PI_OPEN_BUS)
        accu_exact(r, echoed, (1u << count) - 1);
    else
        accu_observe(r, echoed);
}

void accu_pi_open_bus(struct accu_result *r)
{
    static const uint32_t addresses[] = {0xa5000508u, 0xa5000540u, 0xa6000004u, 0xa6000124u};
    pi_echo_probe(r, MAP_PI_OPEN_BUS, addresses, sizeof addresses / sizeof *addresses);
}

void accu_pi_save_open_bus(struct accu_result *r)
{
    const uint32_t address = 0xa8000124u;
    pi_echo_probe(r, MAP_PI_SAVE_OPEN_BUS, &address, 1);
}

void accu_pi_read_widths(struct accu_result *r)
{
    const uint32_t address = 0xa0000000u | CART_ROM;
    volatile const uint32_t *const rom = (void *)(uintptr_t)address;
    accu_memory_map_progress(MAP_PI_READ_WIDTHS, address);
    if (!prepare_pi(r))
        return;
    uint32_t word = rom[0], next = rom[1], upper, lower;
    __asm__ volatile("lhu %0,0(%2); lhu %1,2(%2)"
                     : "=&r"(upper), "=r"(lower) : "r"(rom) : "memory");
    accu_memory_map_record(MAP_PI_READ_WIDTHS, address, word, upper, lower);
    accu_memory_map_record(MAP_PI_READ_WIDTHS, address + 4, next, next >> 16, rom[0]);

    unsigned failed = word != 0x80371240u;
    failed |= (unsigned)(upper != word >> 16) << 1;
    failed |= (unsigned)(lower != next >> 16) << 2;
    accu_exact(r, failed, 0);
}

enum { PI_DOM1_LAT = 5, PI_DOM1_PWD = 6, PI_RESET = 1 };
static uint32_t posted_lat, posted_pwd;

static void restore_pi_timing(void)
{
    if (wait_idle() && (pi[PI_STATUS] & PI_ERROR))
        pi[PI_STATUS] = PI_RESET; /* Clear the test's error after the posted transaction drains. */
    pi[PI_DOM1_LAT] = posted_lat;
    pi[PI_DOM1_PWD] = posted_pwd;
}

static void slow_pi_domain1(void)
{
    posted_lat = pi[PI_DOM1_LAT];
    posted_pwd = pi[PI_DOM1_PWD];
    accu_on_cleanup(restore_pi_timing);
    pi[PI_DOM1_LAT] = 0xff;
    pi[PI_DOM1_PWD] = 0xff;
}

void accu_pi_posted_write(struct accu_result *r)
{
    const uint32_t address = 0xbfd00020u;
    volatile uint32_t *const hole = (void *)(uintptr_t)address;
    volatile const uint32_t *const rom = (void *)(uintptr_t)(0xa0000000u | CART_ROM);
    const uint32_t header = 0x80371240u, tag = 0x1379bdf1u;
    accu_memory_map_progress(MAP_PI_POSTED_WRITE, address);
    if (!prepare_pi(r))
        return;

    uint32_t control = *rom;
    if (control != header) {
        accu_exact(r, control, header);
        return;
    }

    uint32_t status_before = pi[PI_STATUS], pending = *mi_pending & MI_PI;
    slow_pi_domain1();
    uint32_t status1, value1, status2, value2;
    __asm__ volatile("sw %[tag],0(%[hole]); lw %[status1],16(%[pi]); lw %[value1],0(%[rom]); "
                     "sw %[other],4(%[hole]); lw %[status2],16(%[pi]); lw %[value2],0(%[rom])"
                     : [status1] "=&r"(status1), [value1] "=&r"(value1),
                       [status2] "=&r"(status2), [value2] "=r"(value2)
                     : [hole] "r"(hole), [pi] "r"(pi), [rom] "r"(rom),
                       [tag] "r"(tag), [other] "r"(~tag) : "memory");
    accu_memory_map_record(MAP_PI_POSTED_WRITE, address, status1, tag, value1);
    accu_memory_map_record(MAP_PI_POSTED_WRITE, address + 4, status2, ~tag, value2);

    if (!wait_idle()) {
        accu_exact(r, 1, 0);
        return;
    }
    restore_pi_timing();
    uint32_t status_after = pi[PI_STATUS], pending_after = *mi_pending & MI_PI;
    accu_memory_map_record(MAP_PI_POSTED_WRITE, 0xa4600010, status_before, status_after,
                           (pending << 16) | pending_after);
    unsigned failed = !(status1 & IO_BUSY) || !(status2 & IO_BUSY);
    failed |= (unsigned)(value1 != tag || value2 != ~tag || !(status2 & PI_ERROR)) << 1;
    failed |= (unsigned)(*rom != header) << 2;
    failed |= (unsigned)((status_after & PI_ERROR) != 0) << 3;
    failed |= (unsigned)(((status_before ^ status_after) & PI_INTERRUPT) != 0 ||
                         pending != pending_after) << 4;

    accu_exact(r, failed, 0);
}

void accu_pi_write_widths(struct accu_result *r)
{
    const uint32_t address = 0xbfd00020u;
    volatile uint32_t *const hole = (void *)(uintptr_t)address;
    volatile const uint32_t *const rom = (void *)(uintptr_t)(0xa0000000u | CART_ROM);
    const uint32_t header = 0x80371240, tag = 0x12345678;
    static const uint32_t expected[] = {0x34567800, 0x12345678, 0x13579be0};
    accu_memory_map_progress(MAP_PI_WRITE_WIDTHS, address);
    if (!prepare_pi(r))
        return;

    uint32_t control = *rom;
    if (control != header) {
        accu_exact(r, control, header);
        return;
    }
    slow_pi_domain1();
    unsigned failed = 0;
    for (unsigned i = 0; i < sizeof expected / sizeof *expected; ++i) {
        if (i == 0) {
            __asm__ volatile("sb %0,2(%1)" :: "r"(tag), "r"(hole) : "memory");
        } else if (i == 1) {
            __asm__ volatile("sh %0,2(%1)" :: "r"(tag), "r"(hole) : "memory");
        } else {
            const uint64_t doubleword = UINT64_C(0x13579be02468acf1);
            __asm__ volatile("sd %0,0(%1)" :: "r"(doubleword), "r"(hole) : "memory");
        }

        uint32_t status = pi[PI_STATUS], value = *rom;
        accu_memory_map_record(MAP_PI_WRITE_WIDTHS, address + (i < 2 ? 2 : 0), status, expected[i], value);
        failed |= (unsigned)(!(status & IO_BUSY) || value != expected[i]) << i;
        if (!wait_idle()) {
            accu_exact(r, failed | 8u, 0);
            return;
        }
    }
    restore_pi_timing();
    failed |= (unsigned)(*rom != header) << 4;

    accu_exact(r, failed, 0);
}

/* Start the copy with the cached alias in PI_DRAM_ADDR. The in-flight
 * cursor must lose its high byte. Verify both ends of the transfer against
 * ROM so an idle or failed DMA cannot supply a convincing zero cursor. */
static void dram_addr_while_busy(struct accu_result *result)
{
    if (!claim_pi(result))
        return;
    uint32_t status;
    const uint32_t dram = (uintptr_t)scratch & 0x00ffffffu;
    volatile uint32_t *const dest = (void *)(uintptr_t)(0xa0000000u | dram);
    volatile const uint32_t *const rom = (void *)(0xa0000000u | CART_ROM);
    const uint32_t first = rom[0], last = rom[COPY_BYTES / 4 - 1];
    dest[0] = ~first;
    dest[COPY_BYTES / 4 - 1] = ~last;

    /* Use a KSEG0 address as IPL3 does. Bracket each cursor read with BUSY
       so the completed cursor cannot stand in for an in-flight sample. */
    __asm__ volatile("sync" ::: "memory");
    pi[PI_DRAM_ADDR] = 0x80000000u | dram;
    pi[PI_CART_ADDR] = CART_ROM;
    pi[PI_WR_LEN] = COPY_BYTES - 1;
    bool busy = false;
    uint32_t failed = 0;
    status = pi[PI_STATUS];
    for (unsigned i = 0; i < POLL_LIMIT && (status & PI_DMA_BUSY); ++i) {
        uint32_t addr = pi[PI_DRAM_ADDR];
        status = pi[PI_STATUS];

        if (status & PI_DMA_BUSY) {
            busy = true;
            failed |= addr & 0xff000000u;
        }
    }
    if (!wait_idle())
        failed |= 1;
    else if ((pi[PI_STATUS] & PI_ERROR) ||
             dest[0] != first || dest[COPY_BYTES / 4 - 1] != last)
        failed |= 2;

    if (!busy && !failed)
        accu_skip(result, 2);
    else
        accu_exact(result, failed, 0);
}

void accu_pi_unmapped_destination(struct accu_result *r)
{
    const uint32_t dram = (uintptr_t)scratch & 0x007fffffu;
    const uint32_t absent = dram | 0x00800000u;
    accu_memory_map_progress(MAP_PI_DESTINATION, 0xa0000000u | absent);
    if (!claim_pi(r))
        return;

    enum { BYTES = 64, WORDS = BYTES / sizeof(uint32_t) };
    volatile uint32_t *dest = (void *)(uintptr_t)(0xa0000000u | dram);
    volatile const uint32_t *rom = (void *)(uintptr_t)(0xa0000000u | CART_ROM);
    uint32_t expected[WORDS];
    for (unsigned i = 0; i < WORDS; ++i)
        expected[i] = rom[i];
    for (unsigned arm = 0; arm < 2; ++arm) {
        for (unsigned i = 0; i < WORDS; ++i)
            dest[i] = ~expected[i];
        __asm__ volatile("sync" ::: "memory");
        pi[PI_DRAM_ADDR] = arm ? absent : dram;
        pi[PI_CART_ADDR] = CART_ROM;
        pi[PI_WR_LEN] = BYTES - 1;
        __asm__ volatile("sync" ::: "memory");

        bool completed = wait_idle();
        uint32_t status = pi[PI_STATUS];
        uint32_t changed = 0, copied = 0;
        for (unsigned i = 0; i < WORDS; ++i) {
            uint32_t word = dest[i];
            changed |= (uint32_t)(word != ~expected[i]) << i;
            copied |= (uint32_t)(word == expected[i]) << i;
        }
        uint32_t address = 0xa0000000u | (arm ? absent : dram);
        accu_memory_map_record(MAP_PI_DESTINATION, address, status, pi[PI_DRAM_ADDR], completed);
        accu_memory_map_record(MAP_PI_DESTINATION, address, *mi_pending, copied, changed);

        if (!arm && (!completed || (status & PI_ERROR) || copied != 0xffffu)) {
            accu_exact(r, 1, 0);
            return;
        }
        if (!arm && !saved_irq)
            pi[PI_STATUS] = PI_ACK;
        if (arm)
            accu_exact(r, (unsigned)(!completed || (status & PI_ERROR)) |
                       ((unsigned)(changed != 0) << 1), 0);
    }
}

static volatile uint32_t *const pi_probe_dmem = (void *)0xa4000000u;
/* Keep the DMEM save area on a D-cache line boundary when the preceding
 * PI working state changes size. */
static _Alignas(16) uint32_t pi_probe_saved_dmem[2];

static void restore_pi_probe(void)
{
    if (wait_idle() && (pi[PI_STATUS] & PI_ERROR))
        pi[PI_STATUS] = PI_RESET;
    pi_probe_dmem[0] = pi_probe_saved_dmem[0];
    pi_probe_dmem[1] = pi_probe_saved_dmem[1];
    restore_pi();
}

enum { PI_PROBE_SINK = 0x04000000u, PI_PROBE_TAG = 0xd268b517u };

static bool claim_pi_probe(struct accu_result *r)
{
    volatile const uint32_t *sp_status = (void *)0xa4040010u;
    if (!claim_pi(r))
        return false;
    if ((*sp_status & 0xdu) != 1) {
        accu_skip(r, 1);
        return false;
    }
    pi_probe_saved_dmem[0] = pi_probe_dmem[0];
    pi_probe_saved_dmem[1] = pi_probe_dmem[1];
    accu_on_cleanup(restore_pi_probe);
    return true;
}

/* Sample the address registers during DMA as well as after completion. An
 * implementation that updates them only at completion could still copy every byte
 * correctly. */
static bool pi_probe_transfer(uint32_t dram, uint32_t cart, bool to_cart)
{
    __asm__ volatile("sync" ::: "memory");
    pi[PI_DRAM_ADDR] = dram;
    pi[PI_CART_ADDR] = cart;
    pi[to_cart ? PI_RD_LEN : PI_WR_LEN] = 7;
    __asm__ volatile("sync" ::: "memory");
    return wait_idle() && !(pi[PI_STATUS] & PI_ERROR);
}

static void pi_dma_mmio(struct accu_result *r, bool to_cart)
{
    const unsigned id = to_cart ? MAP_PI_DMA_MMIO_WRITE : MAP_PI_DMA_MMIO_READ;
    const uint32_t cart = PI_PROBE_SINK;
    const uint32_t dram = (uintptr_t)scratch & 0x007fffffu;
    const uint32_t tag = PI_PROBE_TAG;
    volatile uint32_t *ram = (void *)(uintptr_t)(0xa0000000u | dram);
    volatile const uint32_t *rom = (void *)(uintptr_t)(0xa0000000u | CART_ROM);
    /* USB uses the RDK PI DMA queue, which needs the PI interrupt
       unmasked even when it polls for completion. Log before claiming PI. */
    accu_memory_map_progress(id, 0xa0000000u | CART_ROM);
    if (!claim_pi_probe(r))
        return;

    if (!pi_probe_transfer(dram, CART_ROM, false) || ram[0] != rom[0] || ram[1] != rom[1]) {
        accu_exact(r, 1, 0);
        return;
    }
    pi_probe_dmem[0] = tag;
    pi_probe_dmem[1] = ~tag;
    ram[0] = ~tag;
    ram[1] = tag;
    bool complete = pi_probe_transfer(dram, cart, to_cart);

    uint32_t first = ram[0], second = ram[1];
    accu_memory_map_record(id, (uintptr_t)pi_probe_dmem, pi[PI_STATUS], first, second);
    accu_memory_map_record(id, (uintptr_t)pi_probe_dmem + 4, tag, pi_probe_dmem[0], pi_probe_dmem[1]);
    unsigned failed = !complete;
    failed |= (unsigned)(pi_probe_dmem[0] != tag || pi_probe_dmem[1] != ~tag) << 1;
    failed |= (unsigned)(to_cart ? (first != ~tag || second != tag) :
                         (first == tag || second == ~tag)) << 2;
    accu_exact(r, failed, 0);
}

void accu_pi_dma_mmio_read(struct accu_result *r) { pi_dma_mmio(r, false); }
void accu_pi_dma_mmio_write(struct accu_result *r) { pi_dma_mmio(r, true); }

void accu_pi_cart_rom_write(struct accu_result *r)
{
    /* Dedicated scratch in the packaged Accu64 image. Some carts expose
       writable SDRAM here. Restore its original word if the store takes. */
    const uint32_t address = 0xb0001000u + ACCU_CART_WRITE_ROM_OFFSET;
    const uint32_t tag = 0x13579be0u;
    volatile uint32_t *const target = (void *)(uintptr_t)address;
    volatile const uint32_t *rom = (void *)(uintptr_t)(0xa0000000u | CART_ROM);
    if (!prepare_pi(r))
        return;
    if (rom[0] != 0x80371240u || target[0] || target[1]) {
        accu_skip(r, 1);
        return;
    }
    accu_memory_map_progress(MAP_CART_ROM_WRITE, address);
    *target = tag;

    if (!wait_idle()) {
        accu_exact(r, 1, 0);
        return;
    }
    uint32_t readback = target[0];
    accu_memory_map_record(MAP_CART_ROM_WRITE, address, 0, tag, readback);
    if (readback) {
        *target = 0;
        if (!wait_idle() || target[0]) {
            accu_exact(r, 2, 0);
            return;
        }
    }

    if (target[1] || rom[0] != 0x80371240u)
        accu_exact(r, 4, 0);
    else
        accu_exact(r, readback, 0);
}

static void observe_header(struct accu_result *result, unsigned offset, unsigned bytes)
{
    uint8_t header[ACCU_CART_HEADER_BYTES] __attribute__((aligned(16)));
    if (!accu_read_cart_header(header)) {
        accu_skip(result, ACCU_SKIP_CART_HEADER);
        return;
    }
    uint32_t value = 0;
    for (unsigned i = 0; i < bytes; ++i)
        value = (value << 8) | header[offset + i];

    accu_observe(result, value);
}

#define CART_HEADER_TESTS(X) \
    X(ACCU_CART_TITLE_FIRST,     title_0,  "title.0", ACCU_CART_TITLE_OFFSET,      4) \
    X(ACCU_CART_TITLE_FIRST + 1, title_1,  "title.1", ACCU_CART_TITLE_OFFSET + 4,  4) \
    X(ACCU_CART_TITLE_FIRST + 2, title_2,  "title.2", ACCU_CART_TITLE_OFFSET + 8,  4) \
    X(ACCU_CART_TITLE_FIRST + 3, title_3,  "title.3", ACCU_CART_TITLE_OFFSET + 12, 4) \
    X(ACCU_CART_TITLE_LAST,      title_4,  "title.4", ACCU_CART_TITLE_OFFSET + 16, 4) \
    X(ACCU_CART_CODE_ID,         code,     "product-code", ACCU_CART_CODE_OFFSET, ACCU_CART_CODE_BYTES) \
    X(ACCU_CART_REGION_ID,       region,   "region", ACCU_CART_REGION_OFFSET,     1) \
    X(ACCU_CART_REVISION_ID,     revision, "revision", ACCU_CART_REVISION_OFFSET, 1) \
    X(ACCU_CART_CRC1_ID,         crc1,     "crc1", ACCU_CART_CRC1_OFFSET,         4) \
    X(ACCU_CART_CRC2_ID,         crc2,     "crc2", ACCU_CART_CRC2_OFFSET,         4)

#define HEADER_OBSERVER(id, fn, label, offset, bytes) \
    static void cart_##fn(struct accu_result *result) { observe_header(result, offset, bytes); }
CART_HEADER_TESTS(HEADER_OBSERVER)
#undef HEADER_OBSERVER

static const struct accu_detail detail_601 = {"Value", ACCU_DETAIL_HEX_TEXT};

static const struct accu_detail detail_602 = {"Value", ACCU_DETAIL_HEX_TEXT};

static const struct accu_detail detail_603 = {"Value", ACCU_DETAIL_HEX_TEXT};

static const struct accu_detail detail_604 = {"Value", ACCU_DETAIL_HEX_TEXT};

static const struct accu_detail detail_605 = {"Value", ACCU_DETAIL_HEX_TEXT};

static const struct accu_detail detail_606 = {"Value", ACCU_DETAIL_HEX_TEXT};

static const struct accu_detail detail_607 = {"Value", ACCU_DETAIL_HEX_CHAR};

static const struct accu_detail detail_608 = {"Revision", ACCU_DETAIL_DECIMAL};

const struct accu_test_meta accu_meta_601 = {
    .detail = &detail_601
};

const struct accu_test_meta accu_meta_602 = {
    .detail = &detail_602
};

const struct accu_test_meta accu_meta_603 = {
    .detail = &detail_603
};

const struct accu_test_meta accu_meta_604 = {
    .detail = &detail_604
};

const struct accu_test_meta accu_meta_605 = {
    .detail = &detail_605
};

const struct accu_test_meta accu_meta_606 = {
    .detail = &detail_606
};

const struct accu_test_meta accu_meta_607 = {
    .detail = &detail_607
};

const struct accu_test_meta accu_meta_608 = {
    .detail = &detail_608
};

#include "pi_read_source.inc"
#include "pi_read_admission.inc"
#include "pi_read_chunks.inc"
#include "cart_read_lanes.inc"

ACCU_TEST_TABLE(accu_pi_tests) = {
    {600, "pi.dma.dram-addr-while-busy", dram_addr_while_busy},
    {ACCU_CART_TITLE_FIRST, "pi.rom-header." "title.0", cart_title_0, 1, .meta = &accu_meta_601},
    {ACCU_CART_TITLE_FIRST + 1, "pi.rom-header." "title.1", cart_title_1, 1, .meta = &accu_meta_602},
    {ACCU_CART_TITLE_FIRST + 2, "pi.rom-header." "title.2", cart_title_2, 1, .meta = &accu_meta_603},
    {ACCU_CART_TITLE_FIRST + 3, "pi.rom-header." "title.3", cart_title_3, 1, .meta = &accu_meta_604},
    {ACCU_CART_TITLE_LAST, "pi.rom-header." "title.4", cart_title_4, 1, .meta = &accu_meta_605},
    {ACCU_CART_CODE_ID, "pi.rom-header." "product-code", cart_code, 1, .meta = &accu_meta_606},
    {ACCU_CART_REGION_ID, "pi.rom-header." "region", cart_region, 1, .meta = &accu_meta_607},
    {ACCU_CART_REVISION_ID, "pi.rom-header." "revision", cart_revision, 1, .meta = &accu_meta_608},
    {ACCU_CART_CRC1_ID, "pi.rom-header." "crc1", cart_crc1, 1, },
    {ACCU_CART_CRC2_ID, "pi.rom-header." "crc2", cart_crc2, 1, },
    {PRC_ID, "pi.ram-source-contention (CPU clocks)", prc_test,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_2524},
    {PRA_ID, "pi.outbound-source-admission (CPU clocks)", pra_default,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI},
    {PCC_ID, "pi.outbound-source-chunks (CPU clocks)", pcc_default,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI},
    {PRL_ID, "pi.rom-read-start-lanes", prl_test,
     .flags = ACCU_TEST_QUIET, .meta = &accu_meta_4167},
    {0},
};
