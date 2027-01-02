#include "test_policy.h"
#include "si_sp_publication.h"
#include "accu64.h"
#include "boot_ipl3.h"
#include "memory/memory_map.h"
#include "contention/device_overlap.h"
#include "eeprom_timing.h"
#include "si_visibility.h"
#include "rdram_fixtures.h"
#include "si_fixture_data.h"
#include "si_posted_read.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "refresh.h"
#include "refresh_hw.h"
#include "rdp/rdp_test.h"
#include "scratch_code.h"
#include "si_boot_phase.h"
#include "si_count_bridge_layout.h"
#include "si_owner_restore_layout.h"
#include "si_read_recovery_layout.h"
#include "si_upload_successor_layout.h"
#include "si_settled_store_layout.h"
#include "si_upload_read_layout.h"
#include "si_parser_rd64_layout.h"
#include "si_rd64_first_data_layout.h"
#include "si_rd64_steered_layout.h"
#include "si_rd64_row_layout.h"
#include "si_wr64_refresh_layout.h"
#include "si_write_status_layout.h"
#include "si_pif_fetch_layout.h"
#include "si_sp_transition_layout.h"
#include "si_direct_lw_history_layout.h"
#include "si_imem_admission_layout.h"
#include "si_posted_dpc_layout.h"
#include "scope_mailbox.h"

#include <rdk.h>
#include <inttypes.h>

enum {
    SI_DRAM = 0, SI_READ = 1, SI_WRITE = 4, SI_STATUS = 6,
    SI_BUSY = 3, SI_ERROR = 8, SI_INTERRUPT = 0x1000,
    MI_SI = 2, MI_MASK_CLEAR_SI = 4, MI_MASK_SET_SI = 8,
    PIF_DMA = 0x1fc007c0u,
    WORDS = 16,
    ZONE_WORDS = 32,
    MUTATION_COUNT = 512,
    WINDOW_COUNT = 131072,
    QUIET_COUNT = 32768,
    RESET_SETTLE_COUNT = 131072,
    POLL_LIMIT = 65536,
};
enum { SIC_ID = 2529, SIC_SCOPE = 28, SIR_PAUSED_SCOPE = 32, SIR_ENABLED_SCOPE = 36, PWC_SCOPE = 44,
       PXR_SCOPE = 56, PXS_SCOPE = 0x100, PPC_COMPACT = 0xd0, PPC_FULL = 0xd4,
       SNW_FORWARD = 0x15c, SNW_REVERSE = 0x160, PXV_FORWARD = 0x1d8, PXV_REVERSE = 0x1dc };

static volatile uint32_t *const si = (void *)0xa4800000u;
static volatile uint32_t *const mi_irq = (void *)0xa4300008u;
static volatile uint32_t *const mi_mask = (void *)0xa430000cu;
static volatile const uint32_t *const pif_ram = (void *)0xbfc007c0u;

struct si_scratch {
    uint32_t left[ZONE_WORDS];
    uint32_t right[ZONE_WORDS];
    uint32_t packet[WORDS];
    uint32_t saved[WORDS];
};

#define scratch (*(struct si_scratch *)ACCU_SCRATCH(si_scratch))
ACCU_SCRATCH_CHECK(si_scratch, sizeof(struct si_scratch), 16);
enum { ACCU_si_absent_OFFSET = 0xeeba0, ACCU_si_absent_BYTES = sizeof(struct si_scratch) };
ACCU_SCRATCH_CHECK(si_absent, sizeof(struct si_scratch), 16);
static uint32_t saved_dram;
static bool saved_mask, changed_packet;

static void fence(void)
{
    __asm__ volatile("sync" ::: "memory");
}

static uint32_t count_now(void)
{
    uint32_t value;
    __asm__ volatile("mfc0 %0,$9" : "=r"(value) :: "memory");
    return value;
}

static uint32_t physical(volatile const void *ptr)
{
    return (uint32_t)(uintptr_t)ptr & 0x007fffffu;
}

static volatile struct si_scratch *uncached_scratch(void)
{
    return (void *)(uintptr_t)(0xa0000000u | physical(&scratch));
}

static volatile struct si_scratch *unmapped_destination_work(void)
{
    return UncachedAddr(ACCU_SCRATCH(si_absent));
}

/* Direction selects the PIF address register that starts the transfer. Omitting
 * the DRAM address write lets a later command exercise the address left by its
 * predecessor. */
static void start_dma(unsigned operation, uint32_t address, bool set_address)
{
    if (set_address)
        si[SI_DRAM] = address;
    fence();
    si[operation] = PIF_DMA;
    fence();
}

static void acknowledge(void)
{
    si[SI_STATUS] = 0;
    fence();
}

static bool wait_idle(void)
{
    uint32_t start = count_now();
    for (unsigned i = 0; i < POLL_LIMIT && count_now() - start < WINDOW_COUNT; ++i)
        if (!(si[SI_STATUS] & SI_BUSY))
            return true;
    return false;
}

static bool wait_completion(void)
{
    uint32_t start = count_now();
    for (unsigned i = 0; i < POLL_LIMIT && count_now() - start < WINDOW_COUNT; ++i)
        if ((*mi_irq & MI_SI) && !(si[SI_STATUS] & SI_BUSY))
            return true;
    return false;
}

static bool write_packet(volatile const uint32_t *packet)
{
    start_dma(SI_WRITE, physical(packet), true);
    if (!wait_completion())
        return false;
    acknowledge();
    return !(*mi_irq & MI_SI);
}

bool accu_si_restore_idle_packet(volatile const uint32_t *snapshot)
{
    if (snapshot[WORDS - 1] & 0xffu)
        return false;

    volatile uint32_t *const packet = uncached_scratch()->packet;
    /* Configure an empty channel list, then restore the original bytes.
     * The PIF clears bit 0 in RAM, but SI can still expose the last word
     * written through its unused register at offset 0x08. */
    packet[0] = 0xfe000000u;
    for (unsigned i = 1; i < WORDS - 1; ++i)
        packet[i] = 0;
    packet[WORDS - 1] = 1;
    if (!write_packet(packet))
        return false;
    for (unsigned i = 0; i < WORDS; ++i)
        packet[i] = snapshot[i];
    return write_packet(packet);
}

static void release_si_at(volatile struct si_scratch *work)
{
    /* A wedged device must stay masked. Otherwise a late test IRQ could
       reach the SDK's idle Joybus handler after it regains ownership. */
    if (!wait_idle())
        return;
    acknowledge();
    if (changed_packet && !accu_si_restore_idle_packet(work->saved))
        return;
    si[SI_DRAM] = saved_dram;
    fence();
    *mi_mask = saved_mask ? MI_MASK_SET_SI : MI_MASK_CLEAR_SI;
}

static void release_si(void)
{
    release_si_at(uncached_scratch());
}

static void release_si_unmapped_destination(void)
{
    release_si_at(unmapped_destination_work());
}

static void release_si_and_restore_video(void)
{
    accu_probe_restore_video();
    release_si();
}

static bool claim_si_at(struct accu_result *result, volatile struct si_scratch *work,
                        void (*cleanup)(void))
{
    if ((si[SI_STATUS] & (SI_BUSY | SI_INTERRUPT)) || (*mi_irq & MI_SI)) {
        accu_skip(result, 1); /* SI belongs to an in-flight transfer. */
        return false;
    }
    saved_dram = si[SI_DRAM];
    saved_mask = (*mi_mask & MI_SI) != 0;
    changed_packet = false;
    accu_on_cleanup(cleanup);
    *mi_mask = MI_MASK_CLEAR_SI;
    fence();

    for (unsigned i = 0; i < WORDS; ++i)
        work->saved[i] = pif_ram[i];
    uint32_t control = work->saved[WORDS - 1] & 0xffu;
    if (control) {
        /* A write of the saved command byte could repeat a PIF operation.
           Record the exact preflight value without claiming the packet. */
        accu_skip(result, 0x200u | control);
        return false;
    }
    return true;
}

static bool claim_si(struct accu_result *result)
{
    return claim_si_at(result, uncached_scratch(), release_si);
}

void accu_si_widths(struct accu_result *r)
{
    uint32_t address = (uintptr_t)pif_ram;
    volatile uint32_t *const port = (void *)(uintptr_t)address;
    const uint32_t first = 0x91a2b3c4u, second = 0x5a6b7c8du, tag = 0x12345678u;
    static const uint32_t expected[] = {0x34567800, 0x12345678, 0x13579be0};
    accu_memory_map_progress(MAP_SI_WIDTHS, address);
    if (!claim_si(r))
        return;
    changed_packet = true;

    unsigned failed = 0;
    for (unsigned i = 0; i < sizeof expected / sizeof *expected; ++i) {
        port[0] = first;
        if (!wait_idle()) {
            accu_exact(r, 1, 0);
            return;
        }
        port[1] = second;
        if (!wait_idle() || port[0] != first || port[1] != second) {
            accu_exact(r, 1, 0);
            return;
        }

        if (i == 0) {
            uint32_t byte, half;
            __asm__ volatile("lbu %0,2(%2); lhu %1,2(%2)"
                             : "=&r"(byte), "=r"(half) : "r"(port) : "memory");
            accu_memory_map_record(MAP_SI_WIDTHS, address + 2, first, byte, half);
            failed |= (unsigned)(byte != 0xb3u || half != 0xb3c4u) << 1;
            __asm__ volatile("sb %0,2(%1)" :: "r"(tag), "r"(port) : "memory");
        } else if (i == 1) {
            __asm__ volatile("sh %0,2(%1)" :: "r"(tag), "r"(port) : "memory");
        } else {
            const uint64_t doubleword = UINT64_C(0x13579be02468acf1);
            __asm__ volatile("sd %0,0(%1)" :: "r"(doubleword), "r"(port) : "memory");
        }

        uint32_t observed = port[0], adjacent = port[1];
        accu_memory_map_record(MAP_SI_WIDTHS, address + (i < 2 ? 2 : 0), expected[i], observed, adjacent);
        failed |= (unsigned)(observed != expected[i] || adjacent != second) << (2 + i);
    }
    accu_exact(r, failed, 0);
}

void accu_si_posted_write(struct accu_result *r)
{
    uint32_t address = (uintptr_t)pif_ram;
    volatile uint32_t *const port = (void *)(uintptr_t)address;
    const uint32_t tag = 0x71e293a4u, guard = 0x5ac2b83du;
    accu_memory_map_progress(MAP_SI_POSTED_WRITE, address);
    if (!claim_si(r))
        return;
    changed_packet = true;
    port[1] = guard;

    if (!wait_idle() || port[1] != guard) {
        accu_exact(r, 1, 0);
        return;
    }
    uint32_t status, value, end_status;
    __asm__ volatile("sw %[tag],0(%[port]); lw %[status],24(%[si]); "
                     "sw %[other],4(%[port]); lw %[value],0(%[port]); lw %[end],24(%[si])"
                     : [status] "=&r"(status), [value] "=&r"(value), [end] "=r"(end_status)
                     : [port] "r"(port), [si] "r"(si), [tag] "r"(tag), [other] "r"(~guard) : "memory");

    uint32_t after = port[1];
    accu_memory_map_record(MAP_SI_POSTED_WRITE, address, status, tag, value);
    accu_memory_map_record(MAP_SI_POSTED_WRITE, address + 4, end_status, ~guard, after);
    unsigned failed = !(status & 2u);
    failed |= (unsigned)(value != tag || after != guard) << 1;
    failed |= (unsigned)(end_status & SI_BUSY ? 1u : 0u) << 2;
    accu_exact(r, failed, 0);
}

static uint32_t packet_word(unsigned i)
{
    if (!i)
        return 0xfe000000u; /* End before channel zero. */
    if (i == WORDS - 1)
        return 0;
    return 0x5167d81eu + i * 0x34179b53u;
}

static uint32_t guard_word(unsigned bank, unsigned word)
{
    return 0xa36bd50fu + (bank << 24) + word * 0x11u;
}

static bool upload_packet(void)
{
    changed_packet = true;
    return write_packet(uncached_scratch()->packet);
}

static bool prepare_at(volatile struct si_scratch *work)
{
    for (unsigned i = 0; i < WORDS; ++i)
        work->packet[i] = packet_word(i);
    work->packet[WORDS - 1] = 1; /* Parse the terminated packet. */
    for (unsigned i = 0; i < ZONE_WORDS; ++i) {
        work->left[i] = guard_word(0, i);
        work->right[i] = guard_word(1, i);
    }
    changed_packet = true;
    return write_packet(work->packet);
}

static bool prepare(void)
{
    return prepare_at(uncached_scratch());
}

enum mutation { NONE, ADDRESS, RETRIGGER, ADDRESS_AND_RETRIGGER };

/* Keep observing after the first acknowledgement. An incorrectly queued
   request can interrupt again even when both writes used the same DRAM area. */
static unsigned completion_count(void)
{
    uint32_t start = count_now(), last = start;
    unsigned irqs = 0;
    for (unsigned i = 0; i < POLL_LIMIT && count_now() - start < WINDOW_COUNT; ++i) {
        if (*mi_irq & MI_SI) {
            ++irqs;
            last = count_now();
            acknowledge();
        }

        if (irqs && !(si[SI_STATUS] & SI_BUSY) && count_now() - last >= QUIET_COUNT)
            break;
    }
    return irqs;
}

static bool zone_matches(volatile const uint32_t *zone, unsigned bank, bool first, bool overlap)
{
    const unsigned overlap_word = 56 / 4;
    bool equal = true;
    for (unsigned i = 0; i < ZONE_WORDS; ++i) {
        uint32_t expected = guard_word(bank, i);
        if (overlap && i >= overlap_word && i < overlap_word + WORDS)
            expected = packet_word(i - overlap_word);
        else if (first && i < WORDS)
            expected = packet_word(i);
        equal &= zone[i] == expected;
    }
    return equal;
}

void accu_si_unmapped_destination(struct accu_result *r)
{
    /* SI completion above installed RDRAM depends on the physical
     * endpoint. Keep the stall probe at its qualified address. */
    volatile struct si_scratch *const work = unmapped_destination_work();
    const uint32_t dram = physical(work->left), absent = dram | 0x00800000u;
    accu_memory_map_progress(MAP_SI_DESTINATION, 0xa0000000u | dram);
    if (!claim_si_at(r, work, release_si_unmapped_destination))
        return;
    if (!prepare_at(work)) {
        accu_exact(r, 1, 0);
        return;
    }
    start_dma(SI_READ, dram, true);

    if (completion_count() != 1 || si[SI_DRAM] != dram + 56 ||
        !zone_matches(work->left, 0, true, false) ||
        !zone_matches(work->right, 1, false, false)) {
        accu_exact(r, 2, 0);
        return;
    }
    for (unsigned i = 0; i < ZONE_WORDS; ++i)
        work->left[i] = guard_word(0, i);
    fence();

    uint32_t before = si[SI_STATUS];
    accu_memory_map_progress(MAP_SI_DESTINATION, 0xa0000000u | absent);
    start_dma(SI_READ, absent, true);
    bool completed = wait_completion();
    uint32_t after = si[SI_STATUS];
    accu_memory_map_record(MAP_SI_DESTINATION, 0xa0000000u | absent, before, si[SI_DRAM], after);
    uint32_t changed = 0, copied = 0;
    for (unsigned i = 0; i < ZONE_WORDS; ++i) {
        uint32_t word = work->left[i];
        changed |= (uint32_t)(word != guard_word(0, i)) << i;

        if (i < WORDS)
            copied |= (uint32_t)(word == packet_word(i)) << i;
    }
    accu_memory_map_record(MAP_SI_DESTINATION, 0xa0000000u | absent, *mi_irq, copied, changed);
    unsigned failure = 1u | ((unsigned)completed << 1) | ((unsigned)(changed != 0) << 2);
    failure |= (unsigned)!zone_matches(work->right, 1, false, false) << 3;
    accu_exact(r, failure, 0); /* Reaching this point means the high SI transfer did not stall the CPU. */
}

static void si_dma_boot_rom(struct accu_result *r, bool write)
{
    const unsigned id = write ? MAP_SI_DMA_ROM_WRITE : MAP_SI_DMA_ROM_READ;
    const uint32_t rom = 0x1fc00000u;
    volatile struct si_scratch *work = uncached_scratch();
    if (!claim_si(r))
        return;
    if (!prepare()) {
        accu_exact(r, 1, 0);
        return;
    }
    start_dma(SI_READ, physical(work->left), true);

    if (!wait_completion() || !zone_matches(work->left, 0, true, false)) {
        accu_exact(r, 2, 0);
        return;
    }
    acknowledge();
    for (unsigned i = 0; i < WORDS; ++i)
        work->left[i] = write && i != 0 && i != WORDS - 1 ? ~packet_word(i) : packet_word(i);
    uint32_t pif_changed = 0, ram_changed = 0;
    uint32_t before = pif_ram[1];
    accu_memory_map_progress(id, 0xa0000000u | rom);
    si[SI_DRAM] = physical(work->left);
    fence();
    si[write ? SI_WRITE : SI_READ] = rom;
    fence();

    bool completed = wait_completion();
    uint32_t status = si[SI_STATUS];
    if (!(status & SI_BUSY)) {
        for (unsigned i = 0; i < WORDS; ++i)
            pif_changed |= (uint32_t)(pif_ram[i] != packet_word(i)) << i;
    }
    for (unsigned i = 0; i < WORDS; ++i) {
        uint32_t expected = write && i != 0 && i != WORDS - 1 ? ~packet_word(i) : packet_word(i);
        ram_changed |= (uint32_t)(work->left[i] != expected) << i;
    }
    accu_memory_map_record(id, 0xa0000000u | rom, status, si[SI_DRAM], *mi_irq);
    accu_memory_map_record(id, 0xbfc007c4u, before, pif_changed, ram_changed);

    if (!zone_matches(work->right, 1, false, false))
        accu_exact(r, 3, 0);
    else
        accu_observe(r, (uint32_t)completed | ((pif_changed != 0) << 1) | ((ram_changed != 0) << 2));
}

void accu_si_dma_rom_read(struct accu_result *r) { si_dma_boot_rom(r, false); }
void accu_si_dma_rom_write(struct accu_result *r) { si_dma_boot_rom(r, true); }

void accu_si_pif_rom_write(struct accu_result *r)
{
    const uint32_t address = 0xbfc00000u, tag = 0x13579be0u;
    volatile uint32_t *const rom = (void *)(uintptr_t)address;
    if (!claim_si(r))
        return;
    changed_packet = true;
    uint32_t first = rom[0], second = rom[1], ram = pif_ram[0];
    accu_memory_map_progress(MAP_PIF_ROM_WRITE, address);
    rom[0] = tag;

    uint32_t status = si[SI_STATUS];
    if (!wait_idle()) {
        accu_exact(r, 1, 0);
        return;
    }
    uint32_t after = rom[0];
    accu_memory_map_record(MAP_PIF_ROM_WRITE, address, first, tag, after);
    accu_memory_map_record(MAP_PIF_ROM_WRITE, address + 4, second, status, rom[1]);
    accu_exact(r, (after != first) | ((rom[1] != second) << 1) | ((pif_ram[0] != ram) << 2), 0);
}

/* All cases start a PIF read into A. A busy address write or retrigger
 * must set the sticky error while leaving A as the sole completed transfer.
 * A separate idle launch can select B. The overlap cases then omit DRAM_ADDR
 * so the next 64-byte read starts at the retained +56 cursor. Check both
 * buffers to distinguish a rejected write from a redirected transfer. */
static void read_case(struct accu_result *result, enum mutation mutation, bool separated, bool overlap)
{
    if (!claim_si(result))
        return;
    if (!prepare()) {
        accu_exact(result, 1, 0);
        return;
    }
    volatile struct si_scratch *work = uncached_scratch();

    uint32_t a = physical(work->left), b = physical(work->right);
    bool prior_error = (si[SI_STATUS] & SI_ERROR) != 0;
    uint32_t failures = 0;
    start_dma(SI_READ, a, true);
    if (mutation != NONE) {
        uint32_t start = count_now();
        for (unsigned i = 0; i < POLL_LIMIT && count_now() - start < MUTATION_COUNT; ++i) {}
        if (!(si[SI_STATUS] & SI_BUSY)) {
            accu_exact(result, 2, 0);
            return;
        }

        if (mutation == ADDRESS || mutation == ADDRESS_AND_RETRIGGER) {
            si[SI_DRAM] = b;
            fence();
        }
        if (mutation == RETRIGGER || mutation == ADDRESS_AND_RETRIGGER)
            si[SI_READ] = PIF_DMA;
        fence();
        failures |= (uint32_t)((si[SI_STATUS] & SI_ERROR) == 0) << 2;
    }
    failures |= (uint32_t)(completion_count() != 1) << 3;
    failures |= (uint32_t)(si[SI_DRAM] != a + 56) << 4;

    if (separated) {
        start_dma(SI_READ, b, true);
        failures |= (uint32_t)(completion_count() != 1) << 5;
        failures |= (uint32_t)(si[SI_DRAM] != b + 56) << 6;
    }
    if (overlap) {
        start_dma(SI_READ, 0, false);
        failures |= (uint32_t)(completion_count() != 1) << 7;
        failures |= (uint32_t)(si[SI_DRAM] != (separated ? b : a) + 112) << 8;
    }
    failures |= (uint32_t)!zone_matches(work->left, 0, true, overlap && !separated) << 9;
    failures |= (uint32_t)!zone_matches(work->right, 1, separated, overlap && separated) << 10;

    bool sticky = (si[SI_STATUS] & SI_ERROR) != 0;
    failures |= (uint32_t)(sticky != (prior_error || mutation != NONE)) << 11;
    failures |= (uint32_t)((*mi_irq & MI_SI) || (si[SI_STATUS] & (SI_INTERRUPT | SI_BUSY))) << 12;
    accu_exact(result, failures, 0);
}

static void single(struct accu_result *r) { read_case(r, NONE, false, false); }
static void busy_address(struct accu_result *r) { read_case(r, ADDRESS, false, false); }
static void busy_read(struct accu_result *r) { read_case(r, RETRIGGER, false, false); }
static void busy_address_read(struct accu_result *r) { read_case(r, ADDRESS_AND_RETRIGGER, false, false); }
static void separated(struct accu_result *r) { read_case(r, NONE, true, false); }
static void current_overlap(struct accu_result *r) { read_case(r, NONE, false, true); }
static void rejected_overlap(struct accu_result *r) { read_case(r, ADDRESS, false, true); }
static void separate_overlap(struct accu_result *r) { read_case(r, NONE, true, true); }

enum {
    PORTS = 4, ALL_PORTS = 15, PORT_BYTES = 8, PACKET_BYTES = 64,
    JOYBUS_INFO = 0, JOYBUS_READ = 1, JOYBUS_RESET = 0xff,
    INFO_BYTES = 3, READ_BYTES = 4,
    NO_RESPONSE = 0x80, PAD_TYPE = 0x0500, TIMING_SAMPLES = 4,
    POLL_MIN_ID = 520, POLL_MAX_ID = POLL_MIN_ID + PORTS + 1,
    READ_TIMING_ID = POLL_MAX_ID + PORTS + 1,
    INFO_TIMING_ID = READ_TIMING_ID + PORTS + 1,
    RESET_TIMING_ID = INFO_TIMING_ID + PORTS + 1,
    POLL_TESTS = RESET_TIMING_ID + PORTS + 1 - POLL_MIN_ID,
    SHORT_TIMING_ID = 570, SHORT_TESTS = PORTS + 1,
    SHORT23_TIMING_ID = 580,
};

static struct accu_si_poll_window poll_windows[POLL_TESTS][TIMING_SAMPLES];
static struct accu_si_poll_window short_poll_windows[2 * SHORT_TESTS][TIMING_SAMPLES];

static struct accu_si_poll_window *controller_samples(unsigned id)
{
    if (id >= POLL_MIN_ID && id < POLL_MIN_ID + POLL_TESTS)
        return poll_windows[id - POLL_MIN_ID];
    if (id >= SHORT_TIMING_ID && id < SHORT_TIMING_ID + SHORT_TESTS)
        return short_poll_windows[id - SHORT_TIMING_ID];
    if (id >= SHORT23_TIMING_ID && id < SHORT23_TIMING_ID + SHORT_TESTS)
        return short_poll_windows[SHORT_TESTS + id - SHORT23_TIMING_ID];
    return NULL;
}

const struct accu_si_poll_window *accu_si_poll_windows(unsigned id, unsigned *count)
{
    const struct accu_si_poll_window *samples = controller_samples(id);
    if (!samples)
        return NULL;
    *count = TIMING_SAMPLES;
    return samples;
}

struct joybus_info {
    uint32_t reply[PORTS]; /* RX flags above the three ID bytes. */
    unsigned connected;
    unsigned unsupported;
};

static uint8_t rx_guard(unsigned port, unsigned byte)
{
    return 0x31u + 0x17u * port + 9u * byte;
}

static uint8_t controller_packet_byte(unsigned offset, unsigned mask, unsigned command)
{
    if (offset == PACKET_BYTES - 1)
        return 1; /* Arm a new command list on the write DMA. */
    if (offset >= PORTS * PORT_BYTES)
        return offset == PORTS * PORT_BYTES ? 0xfe : 0;
    unsigned port = offset / PORT_BYTES, slot = offset % PORT_BYTES;
    if (!(mask & (1u << port)))
        return slot ? 0xff : 0; /* Advance the channel with no wire request. */
    switch (slot) {
    case 0: return 0xff;
    case 1: return 1;
    case 2: return command == JOYBUS_READ ? READ_BYTES : INFO_BYTES;
    case 3: return command;
    default:
        return command != JOYBUS_READ && slot == 7 ? 0xff : rx_guard(port, slot - 4);
    }
}

static bool controller_window(struct accu_si_poll_window *window)
{
    uint32_t start = count_now();
    si[SI_READ] = PIF_DMA;
    fence();
    uint32_t preceding = 0;
    for (unsigned i = 0; i < POLL_LIMIT; ++i) {
        uint32_t before = count_now() - start;
        uint32_t pending = *mi_irq;

        uint32_t after = count_now() - start;
        if (after >= WINDOW_COUNT)
            return false;
        if (pending & MI_SI) {
            *window = (struct accu_si_poll_window){preceding, after};
            if (!wait_idle())
                return false;
            acknowledge();
            return !(*mi_irq & MI_SI);
        }
        preceding = before;
    }
    return false;
}

static bool stage_controller_read(unsigned mask, unsigned command)
{
    volatile struct si_scratch *work = uncached_scratch();
    volatile uint8_t *packet = (void *)work->packet;
    for (unsigned offset = 0; offset < PACKET_BYTES; ++offset)
        packet[offset] = controller_packet_byte(offset, mask, command);
    for (unsigned i = 0; i < ZONE_WORDS; ++i)
        work->left[i] = guard_word(0, i);
    if (!upload_packet())
        return false;

    const uint32_t addr = physical(work->left);
    si[SI_DRAM] = addr;
    fence();
    return true;
}

static bool controller_exchange(unsigned mask, unsigned command, struct accu_si_poll_window *window)
{
    return stage_controller_read(mask, command) && controller_window(window) &&
           si[SI_DRAM] == physical(uncached_scratch()->left) + 56;
}

static uint32_t controller_guards(volatile const uint32_t *packet, unsigned mask, unsigned command)
{
    volatile const uint8_t *reply = (const void *)packet;
    unsigned bound = command == JOYBUS_READ ? 8 : 7;
    bool changed = false;
    for (unsigned offset = 0; offset < PACKET_BYTES; ++offset) {
        unsigned slot = offset % PORT_BYTES;
        if (offset < PORTS * PORT_BYTES && (mask & (1u << (offset / PORT_BYTES))) &&
            (slot == 2 || (slot >= 4 && slot < bound)))
            continue; /* Only RX flags and the reserved response bytes may move. */
        uint8_t expected = offset == PACKET_BYTES - 1 ? 0 : controller_packet_byte(offset, mask, command);
        changed |= reply[offset] != expected;
    }
    for (unsigned i = WORDS; i < ZONE_WORDS; ++i)
        changed |= packet[i] != guard_word(0, i);
    return (uint32_t)changed << 8;
}

static uint32_t check_identify(volatile const uint32_t *packet, unsigned mask,
                               unsigned command, struct joybus_info *info)
{
    volatile const uint8_t *reply = (const void *)packet;
    uint32_t failures = controller_guards(packet, mask, command);
    *info = (struct joybus_info){0};
    for (unsigned port = 0; port < PORTS; ++port) {
        unsigned lane = 1u << port;
        if (!(mask & lane))
            continue;

        volatile const uint8_t *row = reply + port * PORT_BYTES;
        const uint32_t flags = row[2];
        const uint32_t ids = (uint32_t)row[4] << 16 | (uint32_t)row[5] << 8 | row[6];
        bool unchanged = true;
        for (unsigned i = 0; i < INFO_BYTES; ++i)
            unchanged &= row[4 + i] == rx_guard(port, i);
        info->reply[port] = flags << 24 | ids;
        if (flags == INFO_BYTES) {
            info->connected |= lane;
            if ((ids >> 8) != PAD_TYPE)
                info->unsupported |= lane;
            if (unchanged)
                failures |= lane << 4;
        } else {
            if (flags != (NO_RESPONSE | INFO_BYTES))
                failures |= lane;
            if (!unchanged)
                failures |= lane << 4;
        }
    }
    return failures;
}

static uint32_t identify(unsigned mask, unsigned command, struct joybus_info *info,
                         struct accu_si_poll_window *window)
{
    if (!controller_exchange(mask, command, window))
        return 1u << 9;
    return check_identify(uncached_scratch()->left, mask, command, info);
}

static uint32_t detect_controllers(unsigned mask, struct joybus_info *info,
                                   struct accu_si_poll_window *window)
{
    /* Let the first valid exchange settle the controller bus before using
     * presence as a witness for later commands. */
    uint32_t failed = identify(mask, JOYBUS_INFO, info, window);
    return failed ? failed : identify(mask, JOYBUS_INFO, info, window);
}

static uint32_t check_buttons(volatile const uint32_t *packet, unsigned mask,
                              unsigned connected, bool neutral)
{
    volatile const uint8_t *reply = (const void *)packet;
    uint32_t failures = controller_guards(packet, mask, JOYBUS_READ);
    for (unsigned port = 0; port < PORTS; ++port) {
        unsigned lane = 1u << port;
        if (!(mask & lane))
            continue;

        const bool present = (connected & lane) != 0;
        volatile const uint8_t *row = reply + port * PORT_BYTES;
        if (row[2] != (present ? READ_BYTES : NO_RESPONSE | READ_BYTES))
            failures |= lane;
        for (unsigned i = 0; i < READ_BYTES; ++i)
            if ((!present && row[4 + i] != rx_guard(port, i)) || (present && neutral && row[4 + i]))
                failures |= lane << 4;
    }
    return failures;
}

static uint32_t controller_buttons(unsigned mask, unsigned connected,
                                   bool neutral, struct accu_si_poll_window *window)
{
    if (!controller_exchange(mask, JOYBUS_READ, window))
        return 1u << 9;
    return check_buttons(uncached_scratch()->left, mask, connected, neutral);
}

bool accu_overlap_si_claim(struct accu_result *result, unsigned *connected)
{
    if (!claim_si(result))
        return false;
    struct joybus_info info;
    struct accu_si_poll_window window;
    uint32_t failed = detect_controllers(15, &info, &window);
    if (failed) {
        accu_exact(result, failed, 0);
        return false;
    }

    if (info.unsupported) {
        accu_skip(result, ACCU_SKIP_UNSUPPORTED_CONTROLLER | info.unsupported);
        return false;
    }
    *connected = info.connected;
    return true;
}

bool accu_overlap_si_stage(void)
{
    return stage_controller_read(15, JOYBUS_READ);
}

uint32_t accu_overlap_si_reply(unsigned connected, uint32_t *reply)
{
    volatile const uint32_t *packet = uncached_scratch()->left;
    for (unsigned port = 0; port < PORTS; ++port)
        reply[port] = packet[port * PORT_BYTES / 4 + 1];
    uint32_t failed = check_buttons(packet, 15, connected, false);
    if ((*mi_irq & MI_SI) || si[SI_DRAM] != physical(packet) + 56)
        failed |= 1u << 9;
    return failed;
}

uint32_t accu_overlap_si_finish(unsigned connected, uint32_t *reply)
{
    if (!wait_idle())
        return 1u << 9;
    acknowledge();
    return accu_overlap_si_reply(connected, reply);
}

void accu_overlap_si_restore(void)
{
    release_si();
}

static uint32_t detect_timing_controllers(unsigned mask, struct joybus_info *info,
                                          struct accu_si_poll_window *window);

/* Reuse the parsed command list: no upload or frame wait between reads. */
static void controller_rapid(struct accu_result *result, unsigned mask)
{
    if (!claim_si(result))
        return;
    struct joybus_info info;
    struct accu_si_poll_window window;
    /* Confirm a transient INFO type before deciding whether READ applies. */
    uint32_t failures = detect_timing_controllers(mask, &info, &window);
    if (failures) {
        accu_exact(result, failures | (1u << 10), 0);
        return;
    }
    if (info.unsupported) {
        accu_skip(result, ACCU_SKIP_UNSUPPORTED_CONTROLLER | info.unsupported);
        return;
    }

    const uint32_t address = physical(uncached_scratch()->left);
    const uint32_t prior_error = si[SI_STATUS] & SI_ERROR;
    for (unsigned n = 0; n < 256; ++n) {
        if (!n) {
            failures = controller_buttons(mask, info.connected, false, &window);
        } else {
            /* SI retains the final burst address, so retarget every DMA. */
            si[SI_DRAM] = address;
            fence();
            if (!controller_window(&window) || si[SI_DRAM] != address + 56)
                failures = 1u << 9;
            else
                failures = check_buttons(uncached_scratch()->left, mask, info.connected, false);
        }
        if ((si[SI_STATUS] & (SI_BUSY | SI_INTERRUPT | SI_ERROR)) != prior_error ||
            (*mi_irq & MI_SI))
            failures |= 1u << 9;

        if (failures) {
            /* The high half identifies the first failing read, one-based. */
            accu_exact(result, failures | ((n + 1) << 16), 0);
            return;
        }
    }
    accu_exact(result, 0, 0);
}

enum controller_test { INFO, PRESENCE, BUTTONS, MIN_COUNT, MAX_COUNT };

static void controller_case(struct accu_result *result, unsigned mask, unsigned port, enum controller_test test)
{
    if (!claim_si(result))
        return;
    struct joybus_info info;
    struct accu_si_poll_window window;
    uint32_t failures = test == MIN_COUNT || test == MAX_COUNT
        ? detect_timing_controllers(mask, &info, &window)
        : detect_controllers(mask, &info, &window);

    if (failures) {
        accu_exact(result, failures | (1u << 10), 0);
        return;
    }
    if (test == INFO) {
        accu_observe(result, info.reply[port]);
        return;
    }
    if (test == PRESENCE) {
        accu_observe(result, info.connected | (info.unsupported << 4));
        return;
    }

    if (info.unsupported) {
        /* INFO works for other devices, whose state command can differ. */
        accu_skip(result, ACCU_SKIP_UNSUPPORTED_CONTROLLER | info.unsupported);
        return;
    }
    if (test == BUTTONS) {
        accu_exact(result, controller_buttons(mask, info.connected, true, &window), 0);
        return;
    }

    unsigned base = test == MIN_COUNT ? POLL_MIN_ID : POLL_MAX_ID;
    unsigned id = base + (mask == ALL_PORTS ? PORTS : port);
    struct accu_si_poll_window *samples = poll_windows[id - POLL_MIN_ID];
    uint32_t lowest = UINT32_MAX, highest = 0;
    for (unsigned n = 0; n < TIMING_SAMPLES; ++n) {
        failures = controller_buttons(mask, info.connected, false, &window);
        if (failures) {
            accu_exact(result, failures, 0);
            return;
        }
        samples[n] = window;

        if (window.lower < lowest)
            lowest = window.lower;
        if (window.upper > highest)
            highest = window.upper;
    }
    /* Each endpoint carries the mask observed in its own four-read cohort. */
    accu_observe(result, info.connected << 24 | (test == MIN_COUNT ? lowest : highest));
}

struct count_bounds {
    uint32_t lower, upper;
};

/* NTSC references in test-ID order. Each batch sends a command to every
 * port, so an absent controller contributes a timeout to the measurement. */
static const struct {
    struct count_bounds single[2];
    struct count_bounds batch[PORTS + 1];
} controller_bounds[] = {
    {   /* READ (0x01) */
        .single = {{40900, 41755}, {43240, 44166}},
        .batch = {
            {70732, 71251}, {72928, 73552}, {75508, 75810},
            {77440, 78199}, {80066, 80322},
        },
    },
    {   /* INFO (0x00) */
        .single = {{41812, 42720}, {42748, 43521}},
        .batch = {
            /* Include the measured ~240-Count early INFO mode as well as
             * the slower replies. */
            {74494, 74755}, {75021, 75487}, {75789, 76279},
            {76559, 77258}, {77330, 77826},
        },
    },
    {   /* RESET (0xff) */
        .single = {{41560, 42693}, {42436, 43201}},
        .batch = {
            {74498, 74754}, {75021, 75247}, {75256, 76095},
            {75928, 76384}, {76610, 76821},
        },
    },
    {   /* READ with the optional 3 us fixture. Zero-population entries are
           unused: a missing fixture skips before timing classification. */
        .single = {{0, 0}, {41471, 42514}},
        .batch = {
            {0, 0}, {71256, 72332}, {71892, 72948},
            {72804, 73819}, {74239, 74590},
        },
    },
    {   /* READ with the optional 2.3 us fixture; zero population skips. */
        .single = {{0, 0}, {40777, 41818}},
        .batch = {
            {0, 0}, {70831, 71171}, {70688, 71063},
            {70543, 70895}, {70401, 70739},
        },
    },
};

static void check_poll_bounds(struct accu_result *result,
                              const struct accu_si_poll_window *samples,
                              const struct count_bounds *bounds, unsigned connected)
{
    uint32_t observed = (samples[0].lower + samples[0].upper) / 2;
    if (bounds) {
        bool overlap = false;
        for (unsigned n = 0; n < TIMING_SAMPLES; ++n) {
            uint32_t lower = samples[n].lower, upper = samples[n].upper;
            if (upper < bounds->lower || lower > bounds->upper) {
                accu_timing(result, upper < bounds->lower ? upper : lower,
                            bounds->lower, bounds->upper);
                return;
            }
            if (lower < bounds->lower || upper > bounds->upper) {
                overlap = true;
                observed = (lower + upper) / 2;
            }
        }

        if (!overlap) {
            accu_timing(result, observed, bounds->lower, bounds->upper);
            return;
        }
    }
    /* Keep a boundary overlap as an observation so polling phase cannot
     * turn an in-range completion into a failure. */
    accu_observe(result, connected << 24 | observed);
}

static bool same_controller_types(const struct joybus_info *a, const struct joybus_info *b)
{
    if (a->connected != b->connected)
        return false;
    for (unsigned port = 0; port < PORTS; ++port)
        if ((a->connected & (1u << port)) && ((a->reply[port] ^ b->reply[port]) & 0x00ffff00u))
            return false;
    return true;
}

__attribute__((noipa, section(".text.accu64.after_scopes.final.3.si_timing_preflight")))
static uint32_t detect_timing_controllers(unsigned mask, struct joybus_info *info,
                                          struct accu_si_poll_window *window)
{
    uint32_t failed = detect_controllers(mask, info, window);
    if (failed || !info->unsupported)
        return failed;

    /* Require a stable type before skipping a timing arm. A changed INFO
       type belongs to the preflight, before the scored READ/INFO/RESET. */
    struct joybus_info confirmation;
    failed = identify(mask, JOYBUS_INFO, &confirmation, window);
    if (failed || same_controller_types(info, &confirmation))
        return failed;
    failed = identify(mask, JOYBUS_INFO, info, window);
    if (failed)
        return failed;
    return same_controller_types(&confirmation, info) ? 0 : 1u << 11;
}

static void controller_timing(struct accu_result *result, unsigned mask, unsigned id,
                              unsigned command)
{
    if (!claim_si(result))
        return;
    struct joybus_info initial;
    struct accu_si_poll_window preflight;
    uint32_t failures = detect_timing_controllers(mask, &initial, &preflight);
    if (failures) {
        accu_exact(result, failures | (1u << 10), 0);
        return;
    }

    if (initial.unsupported) {
        accu_skip(result, ACCU_SKIP_UNSUPPORTED_CONTROLLER | initial.unsupported);
        return;
    }

    const bool short_pulse = id >= SHORT_TIMING_ID;
    if (short_pulse && !initial.connected) {
        accu_skip(result, ACCU_SKIP_CONTROLLER_FIXTURE | mask);
        return;
    }

    struct accu_si_poll_window *samples = controller_samples(id);
    for (unsigned n = 0; n < TIMING_SAMPLES; ++n) {
        /* Keep resets spaced from the INFO preflight and preceding resets.
         * Controller recovery time is outside the scored PIF read. */
        if (command == JOYBUS_RESET) {
            uint32_t start = count_now();
            while (count_now() - start < RESET_SETTLE_COUNT) {}
        }
        if (short_pulse) {
            static const unsigned phases[] = {0, 97, 509, 2063};
            uint32_t start = count_now();
            while (count_now() - start < phases[n]) {}
        }

        if (command == JOYBUS_READ) {
            failures = controller_buttons(mask, initial.connected, false, &samples[n]);
        } else {
            struct joybus_info reply;
            failures = identify(mask, command, &reply, &samples[n]);
            if (!failures)
                failures = (reply.connected ^ initial.connected) | reply.unsupported;
        }
        if (failures) {
            accu_exact(result, failures, 0);
            return;
        }
    }

    const struct count_bounds *bounds = NULL;
    if (get_tv_type() == TV_NTSC) {
        unsigned profile = id >= SHORT23_TIMING_ID ? 4 :
            short_pulse ? 3 : (id - READ_TIMING_ID) / (PORTS + 1);
        unsigned connected = __builtin_popcount(initial.connected);
        bounds = mask == ALL_PORTS ? &controller_bounds[profile].batch[connected]
                                   : &controller_bounds[profile].single[connected];
    }
    check_poll_bounds(result, samples, bounds, initial.connected);
}

#define VISIBILITY_SENTINEL UINT32_C(0x8ba7dce1)

#define visibility_packet ACCU_SCRATCH_ARRAY(si_visibility, uint32_t)
ACCU_SCRATCH_CHECK(si_visibility, (ZONE_WORDS) * sizeof(uint32_t), 2048);
static struct si_visibility_trace visibility_traces[2] __attribute__((aligned(16)));
static bool visibility_ready[2];

volatile const struct si_visibility_trace *accu_si_visibility_trace(unsigned id)
{
    if (id < SI_VIS_NO_WIRE || id > SI_VIS_P1 || !visibility_ready[id - SI_VIS_NO_WIRE])
        return NULL;
    return UncachedAddr(&visibility_traces[id - SI_VIS_NO_WIRE]);
}

static inline struct si_visibility_sample visibility_sample(volatile const uint32_t *backing, uint32_t origin)
{
    struct si_visibility_sample sample;
    sample.word_begin = (int32_t)(count_now() - origin);
    sample.word = backing[0];
    sample.word_end = (int32_t)(count_now() - origin);
    sample.status = si[SI_STATUS];
    sample.mi_begin = (int32_t)(count_now() - origin);
    sample.mi = *mi_irq;
    sample.mi_end = (int32_t)(count_now() - origin);
    return sample;
}

static bool measure_visibility(volatile struct si_visibility_trace *trace,
                               volatile const uint32_t *backing)
{
    uint32_t status = si[SI_STATUS];
    uint32_t mi_begin = count_now();
    uint32_t mi = *mi_irq;
    uint32_t mi_end = count_now();
    uint32_t before_begin = count_now();
    uint32_t before_word = backing[0];

    uint32_t before_end = count_now();
    uint32_t origin = count_now();
    si[SI_READ] = PIF_DMA; /* No extra MMIO or sync between trigger and the first backing read. */
    struct si_visibility_sample sample = visibility_sample(backing, origin);
    trace->samples[SI_VIS_BEFORE] = (struct si_visibility_sample){
        (int32_t)(before_begin - origin), (int32_t)(before_end - origin),
        (int32_t)(mi_begin - origin), (int32_t)(mi_end - origin), before_word, status, mi,
    };
    trace->samples[SI_VIS_IMMEDIATE] = sample;
    int32_t last_old = (int32_t)(before_begin - origin);
    int32_t last_clear = (int32_t)(mi_begin - origin);
    unsigned seen = 0;

    for (unsigned i = 0; i < POLL_LIMIT && (uint32_t)sample.mi_end < WINDOW_COUNT; ++i) {
        if (sample.word == VISIBILITY_SENTINEL) {
            last_old = sample.word_begin;
        } else if (!(seen & 1u)) {
            trace->change_lower = last_old;
            trace->samples[SI_VIS_CHANGED] = sample;
            seen |= 1u;
        }
        if (!(sample.mi & MI_SI)) {
            last_clear = sample.mi_begin;
        } else if (!(seen & 2u)) {
            trace->irq_lower = last_clear;
            trace->samples[SI_VIS_IRQ] = sample;
            seen |= 2u;
        }

        if (seen == 3 && !(sample.status & SI_BUSY))
            break;
        sample = visibility_sample(backing, origin);
    }
    trace->seen = seen;
    if (!wait_idle() || !(seen & 2u))
        return false;
    /* The status read preceding the first pending MI read can still
       belong to the busy phase. Sample again after drain, before ACK. */
    trace->irq_status = si[SI_STATUS];
    trace->irq_mi = *mi_irq;
    acknowledge();
    trace->samples[SI_VIS_ACK] = visibility_sample(backing, origin);
    return true;
}

static void visibility_case(struct accu_result *result, unsigned mask)
{
    unsigned arm = mask != 0;
    visibility_ready[arm] = false;
    if (!claim_si(result))
        return;
    struct joybus_info info = {0};
    struct accu_si_poll_window preflight;
    if (mask && identify(mask, JOYBUS_INFO, &info, &preflight)) {
        accu_exact(result, 1, 0);
        return;
    }

    if (info.unsupported) {
        accu_skip(result, ACCU_SKIP_UNSUPPORTED_CONTROLLER | info.unsupported);
        return;
    }

    volatile uint32_t *const cached = visibility_packet;
    volatile uint32_t *const backing = UncachedAddr(visibility_packet);
    volatile uint8_t *const command = (void *)backing;
    volatile struct si_visibility_trace *const trace = UncachedAddr(&visibility_traces[arm]);
    data_cache_hit_writeback_invalidate(visibility_packet, sizeof visibility_packet);
    data_cache_hit_writeback_invalidate(&visibility_traces[arm], sizeof *trace);
    *trace = (struct si_visibility_trace){.connected = info.connected, .info = info.reply[0]};
    for (unsigned i = 0; i < PACKET_BYTES; ++i)
        command[i] = controller_packet_byte(i, mask, JOYBUS_READ);

    for (unsigned i = WORDS; i < ZONE_WORDS; ++i)
        backing[i] = guard_word(0, i);
    changed_packet = true;
    uint32_t address = physical(backing);
    uint32_t prior_error = si[SI_STATUS] & SI_ERROR;
    start_dma(SI_WRITE, address, true);
    if (!wait_completion()) {
        accu_exact(result, 2, 0);
        return;
    }
    trace->write_cursor = si[SI_DRAM] - address;
    acknowledge();
    trace->write_status = si[SI_STATUS];
    trace->write_mi = *mi_irq;

    if ((trace->write_mi & MI_SI) || (trace->write_status & (SI_BUSY | SI_INTERRUPT))) {
        accu_exact(result, 4, 0);
        return;
    }

    uint32_t sr;
    __asm__ volatile("mfc0 %0,$12" : "=r"(sr));
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(sr & ~1u) : "memory");
    for (unsigned i = 0; i < 2; ++i)
        trace->cached_before[i] = cached[i];
    for (unsigned i = 0; i < WORDS; ++i)
        backing[i] = VISIBILITY_SENTINEL ^ i;
    si[SI_DRAM] = address;
    fence();

    bool acknowledged = measure_visibility(trace, backing);
    for (unsigned i = 0; i < 2; ++i)
        trace->cached_after[i] = cached[i];
    data_cache_hit_invalidate(visibility_packet, sizeof visibility_packet);
    for (unsigned i = 0; i < 2; ++i)
        trace->refilled[i] = cached[i];
    visibility_ready[arm] = true;

    const uint32_t header = !mask ? 0x00ffffffu : info.connected ? 0xff010401u : 0xff018401u;
    const uint32_t sent_header = mask ? 0xff010401u : 0x00ffffffu;
    const uint32_t sent_payload = mask ? 0x313a434cu : 0xffffffffu;
    volatile const struct si_visibility_sample *s = trace->samples;
    uint32_t failed = (uint32_t)(trace->write_cursor != 56) << 1;
    failed |= (uint32_t)((trace->write_status & SI_ERROR) != prior_error) << 2;
    failed |= (uint32_t)(s[SI_VIS_BEFORE].word != VISIBILITY_SENTINEL ||
                         (s[SI_VIS_BEFORE].mi & MI_SI) ||
                         (s[SI_VIS_BEFORE].status & (SI_BUSY | SI_INTERRUPT))) << 3;
    failed |= (uint32_t)(s[SI_VIS_IMMEDIATE].word != VISIBILITY_SENTINEL) << 4;
    failed |= (uint32_t)(!(s[SI_VIS_IMMEDIATE].status & SI_BUSY) ||
                         (s[SI_VIS_IMMEDIATE].mi & MI_SI)) << 5;
    failed |= (uint32_t)(!(trace->seen & 1u) || s[SI_VIS_CHANGED].word != header) << 6;
    failed |= (uint32_t)(!acknowledged || !(s[SI_VIS_IRQ].mi & MI_SI) ||
                         !(trace->irq_mi & MI_SI) ||
                         (trace->irq_status & (SI_INTERRUPT | SI_BUSY)) != SI_INTERRUPT ||
                         s[SI_VIS_IRQ].word != header) << 7;
    failed |= (uint32_t)(!acknowledged || (s[SI_VIS_ACK].mi & MI_SI) ||
                         (s[SI_VIS_ACK].status & (SI_BUSY | SI_INTERRUPT)) ||
                         s[SI_VIS_ACK].word != header) << 8;
    failed |= (uint32_t)(trace->cached_before[0] != sent_header || trace->cached_before[1] != sent_payload ||
                         trace->cached_after[0] != sent_header || trace->cached_after[1] != sent_payload) << 9;
    failed |= (uint32_t)(trace->refilled[0] != header || trace->refilled[1] != backing[1]) << 10;

    if (acknowledged) {
        failed |= (uint32_t)(controller_guards(backing, mask, JOYBUS_READ) != 0 ||
                            si[SI_DRAM] != address + 56 ||
                            (mask && !info.connected && backing[1] != sent_payload)) << 11;
    }
    failed |= (uint32_t)((trace->irq_status & SI_ERROR) != prior_error) << 12;
    for (unsigned i = 0; i < SI_VIS_SAMPLES; ++i)
        failed |= (uint32_t)((s[i].status & SI_ERROR) != prior_error) << 12;
    failed |= (uint32_t)(!(s[SI_VIS_CHANGED].status & SI_BUSY) ||
                         (s[SI_VIS_CHANGED].status & SI_INTERRUPT) ||
                         (s[SI_VIS_CHANGED].mi & MI_SI) ||
                         s[SI_VIS_CHANGED].word_end >= trace->irq_lower) << 13;

    accu_exact(result, failed, 0);
}

static void visibility_no_wire(struct accu_result *result) { visibility_case(result, 0); }
static void visibility_p1(struct accu_result *result) { visibility_case(result, 1); }

enum {
    SI_READ_PENDING = 4, BURSTS = 8, BURST_REPEATS = 8, BUS_SAMPLES = 32,
    BURST_UPLOAD = 1, BURST_START = 2, BURST_DATA = 4,
    BURST_IRQ = 8, BURST_CURSOR = 16, BURST_GUARDS = 32,
    BURST_NO_SPLIT = 64, BURST_NO_CURSOR_STEP = 128,
};

struct si_burst_edge {
    int32_t old, begin, end;
    uint64_t value;
};

struct si_bus_sample {
    int32_t begin, end;
    uint32_t cursor, status, mi;
};

struct si_bus_edge {
    int32_t preceding;
    struct si_bus_sample sample;
};

struct si_burst_trial {
    uint32_t ready, failed, count, dropped, traffic, seen;
    uint32_t address, write_cursor, split;
    int32_t split_begin, split_end;
    struct si_bus_sample last, drain, ack;
    struct si_burst_edge beat[BURSTS];
    uint64_t result[BURSTS];
    struct si_bus_edge bus[BUS_SAMPLES];
    uint8_t visible[BUS_SAMPLES]; /* Sampled data mask before each MMIO bracket. */
    int32_t irq_data_begin, irq_data_end;
    uint64_t irq_first, irq_last;
};

struct si_burst_trace {
    unsigned mask, command;
    struct joybus_info info;
    struct si_burst_trial trial[BURST_REPEATS];
};

static struct si_burst_trace *burst_traces[SI_BURST_END - SI_BURST_NO_WIRE];

static uint32_t burst_sentinel(unsigned word)
{
    return 0xe9a30c4du ^ (word * 0x01010203u);
}

static uint64_t burst_sentinel_pair(unsigned beat)
{
    return (uint64_t)burst_sentinel(2 * beat) << 32 | burst_sentinel(2 * beat + 1);
}

static inline uint64_t read_burst(volatile const uint32_t *backing, unsigned beat)
{
    uint64_t value;
    __asm__ volatile("ld %0,0(%1)" : "=r"(value) : "r"(backing + 2 * beat) : "memory");
    return value;
}

static inline struct si_bus_sample sample_si_bus(uint32_t origin)
{
    struct si_bus_sample s;
    s.begin = (int32_t)(count_now() - origin);
    s.cursor = si[SI_DRAM];
    s.status = si[SI_STATUS];
    s.mi = *mi_irq;
    s.end = (int32_t)(count_now() - origin);
    return s;
}

static void record_si_bus(struct si_burst_trial *r, struct si_bus_sample s, bool data_edge)
{
    const struct si_bus_sample *last = &r->last;
    if (!r->count || data_edge || s.cursor != last->cursor ||
        ((s.status ^ last->status) & (SI_BUSY | SI_READ_PENDING | SI_INTERRUPT | SI_ERROR)) ||
        ((s.mi ^ last->mi) & MI_SI)) {
        if (r->count < BUS_SAMPLES) {
            const int32_t preceding = r->count ? last->begin : s.begin;
            r->visible[r->count] = r->seen;
            r->bus[r->count++] = (struct si_bus_edge){preceding, s};
        }
        else
            ++r->dropped;
    }
    r->last = s;
}

static void observe_si_bus(struct si_burst_trial *r, volatile const uint32_t *backing,
                           uint32_t origin, bool data_edge)
{
    const struct si_bus_sample s = sample_si_bus(origin);
    record_si_bus(r, s, data_edge);
    if ((s.mi & MI_SI) && !r->irq_data_end) {
        r->irq_data_begin = (int32_t)(count_now() - origin);
        r->irq_first = read_burst(backing, 0);
        r->irq_last = read_burst(backing, BURSTS - 1);
        r->irq_data_end = (int32_t)(count_now() - origin);
    }
}

__attribute__((always_inline)) static inline void track_beat(struct si_burst_trial *r, unsigned beat,
                              int32_t begin, int32_t end, uint64_t value)
{
    struct si_burst_edge *const e = &r->beat[beat];
    const unsigned bit = 1u << beat;
    if (r->seen & bit)
        return;
    if (value == burst_sentinel_pair(beat)) {
        e->old = begin;
    } else {
        e->begin = begin;
        e->end = end;
        e->value = value;
        r->seen |= bit;
    }
}

static inline void track_split(struct si_burst_trial *r, int32_t begin, int32_t end,
                               uint64_t first, uint64_t last)
{
    /* The CPU sees beat 0 change before it reads beat 7 still old. An
       atomic forward publish cannot produce this ordered observation. */
    if (!r->split && first != burst_sentinel_pair(0) &&
        last == burst_sentinel_pair(BURSTS - 1)) {
        r->split = 1;
        r->split_begin = begin;
        r->split_end = end;
    }
}

__attribute__((noinline)) static void scan_si_bursts(struct si_burst_trial *r,
                           volatile const uint32_t *backing, uint32_t origin)
{
    do {
        uint64_t first = 0, last = 0;
        const unsigned seen = r->seen;
        int32_t begin = (int32_t)(count_now() - origin);
        for (unsigned i = 0; i < BURSTS; ++i) {
            int32_t start = (int32_t)(count_now() - origin);
            uint64_t value = read_burst(backing, i);
            int32_t end = (int32_t)(count_now() - origin);
            track_beat(r, i, start, end, value);
            if (i == 0)
                first = value;
            if (i == BURSTS - 1)
                last = value;
        }
        track_split(r, begin, (int32_t)(count_now() - origin), first, last);
        observe_si_bus(r, backing, origin, r->seen != seen);

        if ((r->last.mi & MI_SI) && !(r->last.status & SI_BUSY) && r->seen == 0xff)
            break;
    } while (count_now() - origin < WINDOW_COUNT);
}

__attribute__((noinline)) static void scan_si_endpoints(struct si_burst_trial *r,
                              volatile const uint32_t *backing, uint32_t origin)
{
    const unsigned end_bits = 1u | (1u << (BURSTS - 1));
    /* Poll the two data locations without SI MMIO until the first change.
       The ordered LD pair gives the shortest split observation. */
    do {
        int32_t begin = (int32_t)(count_now() - origin);
        uint64_t first = read_burst(backing, 0);
        uint64_t last = read_burst(backing, BURSTS - 1);
        int32_t end = (int32_t)(count_now() - origin);
        const unsigned seen = r->seen;
        track_beat(r, 0, begin, end, first);
        track_beat(r, BURSTS - 1, begin, end, last);
        track_split(r, begin, end, first, last);

        if (r->seen)
            observe_si_bus(r, backing, origin, r->seen != seen);
        if (r->seen == end_bits)
            break;
    } while (count_now() - origin < WINDOW_COUNT);
    do {
        observe_si_bus(r, backing, origin, false);
        if ((r->last.mi & MI_SI) && !(r->last.status & SI_BUSY))
            break;
    } while (count_now() - origin < WINDOW_COUNT);
}

static uint32_t run_si_bursts(struct si_burst_trial *r, const struct si_burst_trace *trace)
{
    const unsigned mask = trace->mask, opcode = trace->command;
    const unsigned connected = trace->info.connected & mask;
    volatile struct si_scratch *const work = uncached_scratch();
    volatile uint8_t *const command = (void *)work->packet;
    volatile uint32_t *const backing = UncachedAddr(visibility_packet);
    for (unsigned i = 0; i < PACKET_BYTES; ++i)
        command[i] = controller_packet_byte(i, mask, opcode);

    const uint32_t prior_error = si[SI_STATUS] & SI_ERROR;
    if (!upload_packet())
        return BURST_UPLOAD;
    r->write_cursor = si[SI_DRAM];
    for (unsigned i = 0; i < WORDS; ++i)
        backing[i] = burst_sentinel(i);
    for (unsigned i = WORDS; i < ZONE_WORDS; ++i)
        backing[i] = guard_word(0, i);
    r->address = physical(backing);
    si[SI_DRAM] = r->address;
    fence();

    struct si_bus_sample before = sample_si_bus(0);
    uint32_t origin = count_now();
    si[SI_READ] = PIF_DMA;
    before.begin = (int32_t)((uint32_t)before.begin - origin);
    before.end = (int32_t)((uint32_t)before.end - origin);
    record_si_bus(r, before, false);
    observe_si_bus(r, backing, origin, false);

    if (r->traffic)
        scan_si_bursts(r, backing, origin);
    else
        scan_si_endpoints(r, backing, origin);

    uint32_t failed = (before.cursor != r->address ||
                       (before.status & (SI_BUSY | SI_READ_PENDING | SI_INTERRUPT)) ||
                       (before.mi & MI_SI)) ? BURST_START : 0;
    const bool idle = wait_idle();
    r->drain = sample_si_bus(origin);
    if (!idle || !(r->drain.mi & MI_SI) ||
        (r->drain.status & (SI_BUSY | SI_READ_PENDING | SI_INTERRUPT | SI_ERROR)) !=
            (SI_INTERRUPT | prior_error) || r->dropped)
        failed |= BURST_IRQ;

    if (r->drain.cursor != r->address + 56)
        failed |= BURST_CURSOR;
    if (!idle)
        return failed;
    acknowledge();
    r->ack = sample_si_bus(origin);
    if ((r->ack.mi & MI_SI) ||
        (r->ack.status & (SI_BUSY | SI_READ_PENDING | SI_INTERRUPT | SI_ERROR)) != prior_error)
        failed |= BURST_IRQ;

    if (r->ack.cursor != r->drain.cursor)
        failed |= BURST_CURSOR;
    for (unsigned i = 0; i < BURSTS; ++i)
        r->result[i] = read_burst(backing, i);
    uint32_t packet_failures;
    if (opcode == JOYBUS_READ) {
        packet_failures = check_buttons(backing, mask, connected, false);
    } else {
        struct joybus_info reply;
        packet_failures = check_identify(backing, mask, opcode, &reply);
        packet_failures |= (reply.connected ^ connected) | reply.unsupported;
    }

    if (r->seen != (r->traffic ? 0xffu : 0x81u) || (packet_failures & 0xffu))
        failed |= BURST_DATA;
    if (packet_failures & (1u << 8))
        failed |= BURST_GUARDS;
    return failed;
}

static void si_burst_case(struct accu_result *result, unsigned id,
                          unsigned command, unsigned ports)
{
    if (!claim_si(result))
        return;
    static struct si_burst_trace layout[sizeof burst_traces / sizeof *burst_traces] ACCU_TRACE_LAYOUT;
    const unsigned index = id - SI_BURST_NO_WIRE;
    struct si_burst_trace *const trace = accu_trace_work(&layout[index], sizeof *trace);
    burst_traces[index] = trace;

    memset(trace, 0, sizeof *trace);
    struct accu_si_poll_window preflight;
    if (detect_timing_controllers(ALL_PORTS, &trace->info, &preflight)) {
        accu_exact(result, BURST_UPLOAD, 0);
        return;
    }
    const unsigned available = trace->info.connected & ~trace->info.unsupported;
    if (id == SI_BURST_P1) {
        if (trace->info.unsupported & 1u) {
            accu_skip(result, ACCU_SKIP_UNSUPPORTED_CONTROLLER | 1u);
            return;
        }
        trace->mask = 1; /* Preserve the absent-P1 READ control. */
    } else {
        for (unsigned port = 0; port < PORTS && ports; ++port) {
            const unsigned lane = 1u << port;
            if (available & lane) {
                trace->mask |= lane;
                --ports;
            }
        }
        if (ports) {
            accu_skip(result, ACCU_SKIP_CONTROLLER_FIXTURE | trace->info.connected);
            return;
        }
    }
    trace->command = command;

    uint32_t sr;
    __asm__ volatile("mfc0 %0,$12" : "=r"(sr));
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(sr & ~1u) : "memory");
    uint32_t failed = 0;
    bool split = false, cursor_step = false;
    for (unsigned i = 0; i < BURST_REPEATS; ++i) {
        struct si_burst_trial *const r = &trace->trial[i];
        r->ready = 1;
        r->traffic = i & 1u;

        if (command == JOYBUS_RESET) {
            /* Match the recovery spacing used by the reset timing cases. */
            uint32_t start = count_now();
            while (count_now() - start < RESET_SETTLE_COUNT) {}
        }
        r->failed = run_si_bursts(r, trace);
        failed |= r->failed;
        split |= r->split != 0;
        for (unsigned j = 0; j < r->count; ++j) {
            const struct si_bus_sample *const s = &r->bus[j].sample;
            const uint32_t offset = s->cursor - r->address;
            cursor_step |= offset && offset < 56 && !(offset & 7) &&
                           (s->status & 1u) && !(s->mi & MI_SI);
        }

        if (r->failed & (BURST_UPLOAD | BURST_IRQ))
            break;
    }
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(sr) : "memory");
    data_cache_hit_writeback(trace, sizeof *trace);
    if (!failed)
        failed = (split ? 0 : BURST_NO_SPLIT) | (cursor_step ? 0 : BURST_NO_CURSOR_STEP);
    accu_exact(result, failed, 0);
}

static void score_no_wire_bursts(struct accu_result *result)
{
    if (result->kind != ACCU_EQUAL)
        return;
    const struct si_burst_trace *const trace = burst_traces[0];
    for (unsigned i = 0; i < BURST_REPEATS; ++i) {
        const struct si_burst_trial *const r = &trace->trial[i];
        const struct si_burst_edge *const first = &r->beat[0], *const last = &r->beat[BURSTS - 1];
        const struct si_bus_edge *edge = NULL;

        for (unsigned j = 0; j < r->count; ++j)
            if (r->bus[j].sample.mi & MI_SI) {
                edge = &r->bus[j];
                break;
            }
        if (!edge || !first->old || !last->old) {
            accu_exact(result, BURST_IRQ, 0);
            return;
        }
        (void)accu_timing_overlaps(first->old, first->end, 29500, 30100);
        (void)accu_timing_overlaps(last->old, last->end, 30800, 31550);
        (void)accu_timing_overlaps(last->old - first->end, last->end - first->old, 1000, 1600);
        (void)accu_timing_overlaps(edge->preceding, edge->sample.end, 30850, 31550);
    }
}

static void si_burst_no_wire(struct accu_result *r)
{
    if (get_tv_type() == TV_NTSC)
        accu_after_cleanup(score_no_wire_bursts);
    si_burst_case(r, SI_BURST_NO_WIRE, JOYBUS_READ, 0);
}

static void si_burst_p1(struct accu_result *r) { si_burst_case(r, SI_BURST_P1, JOYBUS_READ, 1); }
static void si_burst_read_2(struct accu_result *r) { si_burst_case(r, SI_BURST_READ_2, JOYBUS_READ, 2); }
static void si_burst_read_3(struct accu_result *r) { si_burst_case(r, SI_BURST_READ_3, JOYBUS_READ, 3); }
static void si_burst_read_4(struct accu_result *r) { si_burst_case(r, SI_BURST_READ_4, JOYBUS_READ, 4); }
__attribute__((noipa)) static void si_burst_reset_1(struct accu_result *r) { si_burst_case(r, SI_BURST_RESET_1, JOYBUS_RESET, 1); }
__attribute__((noipa)) static void si_burst_reset_4(struct accu_result *r) { si_burst_case(r, SI_BURST_RESET_4, JOYBUS_RESET, 4); }

__attribute__((cold)) void accu_si_burst_emit(unsigned id, struct text_chunk *chunk,
                         void (*emit)(struct text_chunk *, const char *, ...))
{
    if (id < SI_BURST_NO_WIRE || id >= SI_BURST_END)
        return;
    const struct si_burst_trace *const trace = burst_traces[id - SI_BURST_NO_WIRE];
    if (!trace || !trace->trial[0].ready)
        return;
    emit(chunk, "ACCU64/1 SIBURSTPORTS %u %02x %x %x %x %08x %08x %08x %08x\n",
         id, trace->command, trace->mask, trace->info.connected, trace->info.unsupported,
         trace->info.reply[0], trace->info.reply[1], trace->info.reply[2], trace->info.reply[3]);

    for (unsigned i = 0; i < BURST_REPEATS; ++i) {
        const struct si_burst_trial *const r = &trace->trial[i];
        if (!r->ready)
            break;
        emit(chunk, "ACCU64/1 SIBURST %u %u %u %u %08x %06x %06x %02x %02x %u %u %u %d %d\n",
             id, i, r->traffic, trace->info.connected & trace->mask,
             trace->mask & 1u ? trace->info.reply[0] : 0,
             r->address, r->write_cursor,
             r->failed, r->seen, r->count, r->dropped, r->split, r->split_begin, r->split_end);

        for (unsigned j = 0; j < BURSTS; ++j) {
            const struct si_burst_edge *e = &r->beat[j];
            emit(chunk, "ACCU64/1 SIBURSTDATA %u %u %u %d %d %d %016" PRIx64 " %016" PRIx64 " %016" PRIx64 "\n",
                 id, i, j, e->old, e->begin, e->end, burst_sentinel_pair(j), e->value, r->result[j]);
        }
        for (unsigned j = 0; j < r->count + 2; ++j) {
            int32_t preceding = 0;
            const struct si_bus_sample *s;
            if (j < r->count) {
                s = &r->bus[j].sample;
                preceding = r->bus[j].preceding;
            } else {
                s = j == r->count ? &r->drain : &r->ack;
                preceding = s->begin;
            }
            emit(chunk, "ACCU64/1 SIBURSTBUS %u %u %u %d %d %d %06x %08x %08x %02x\n",
                 id, i, j, preceding, s->begin, s->end, s->cursor, s->status, s->mi,
                 j < r->count ? r->visible[j] : r->seen);
        }

        if (r->irq_data_end)
            emit(chunk, "ACCU64/1 SIBURSTIRQDATA %u %u %d %d %016" PRIx64 " %016" PRIx64 "\n",
                 id, i, r->irq_data_begin, r->irq_data_end, r->irq_first, r->irq_last);
    }
}

/* These packets are separate from the ordinary eight-byte controller lanes. */
static void fixture_packet(unsigned mask, unsigned command, unsigned receive,
                            unsigned padding, unsigned *headers, unsigned *offsets)
{
    volatile uint8_t *packet = (void *)uncached_scratch()->packet;
    for (unsigned i = 0; i < PACKET_BYTES; ++i)
        packet[i] = 0x69;
    unsigned cursor = 0;
    while (cursor < padding)
        packet[cursor++] = 0xff;

    for (unsigned port = 0; port < PORTS && (mask >> port); ++port) {
        if (!(mask & (1u << port))) {
            packet[cursor++] = 0;
            continue;
        }
        packet[cursor++] = 1;
        headers[port] = cursor;
        packet[cursor++] = receive;
        packet[cursor++] = command;
        offsets[port] = cursor;
        cursor += receive & 63u;
    }

    if (cursor < PACKET_BYTES - 1)
        packet[cursor] = 0xfe;
    packet[PACKET_BYTES - 1] = 1;
}

static bool fixture_guards(unsigned mask, unsigned receive,
                            const unsigned *headers, const unsigned *offsets)
{
    volatile struct si_scratch *work = uncached_scratch();
    volatile const uint8_t *reply = (const void *)work->left;
    volatile const uint8_t *packet = (const void *)work->packet;
    bool equal = true;
    for (unsigned i = 0; i < PACKET_BYTES; ++i) {
        bool response = false;

        for (unsigned port = 0; port < PORTS; ++port)
            if (mask & (1u << port))
                response |= i == headers[port] ||
                    (i >= offsets[port] && i < offsets[port] + receive);
        if (!response)
            equal &= reply[i] == (i == PACKET_BYTES - 1 ? 0 : packet[i]);
    }
    for (unsigned i = WORDS; i < ZONE_WORDS; ++i)
        equal &= work->left[i] == guard_word(0, i);
    return equal;
}

static void fixture_payload(struct accu_result *result, unsigned mask, unsigned receive,
                             unsigned command)
{
    if (!claim_si(result))
        return;
    struct joybus_info info = {0};
    struct accu_si_poll_window window;
    uint32_t failed = detect_controllers(mask, &info, &window);
    if (failed) {
        accu_exact(result, failed | (1u << 10), 0);
        return;
    }

    if (info.connected != mask || info.unsupported) {
        accu_skip(result, ACCU_SKIP_CONTROLLER_FIXTURE | (mask & ~info.connected) | info.unsupported);
        return;
    }
    unsigned headers[PORTS] = {0}, offsets[PORTS] = {0};
    uint16_t previous[PORTS] = {0};
    volatile struct si_scratch *work = uncached_scratch();
    volatile uint8_t *reply = (void *)work->left;
    const uint32_t address = physical(work->left);

    const uint32_t prior_error = si[SI_STATUS] & SI_ERROR;
    fixture_packet(mask, command, receive, 0, headers, offsets);
    for (unsigned i = WORDS; i < ZONE_WORDS; ++i)
        work->left[i] = guard_word(0, i);
    if (!upload_packet()) {
        accu_exact(result, 1u << 5, 0);
        return;
    }
    si_fixture_init();

    for (unsigned sample = 0; sample < 64; ++sample) {
        for (unsigned port = 0; port < PORTS; ++port)
            if (mask & (1u << port))
                for (unsigned i = 0; i < receive; ++i)
                    reply[offsets[port] + i] = 0xb6;
        si[SI_DRAM] = address;
        fence();
        if (!controller_window(&window) || si[SI_DRAM] != address + 56 ||
            (si[SI_STATUS] & (SI_BUSY | SI_INTERRUPT | SI_ERROR)) != prior_error ||
            (*mi_irq & MI_SI))
            failed |= 1u << 5;

        if (failed) {
            accu_exact(result, failed | ((sample + 1) << 16), 0);
            return;
        }
        for (unsigned port = 0; port < PORTS; ++port) {
            if (!(mask & (1u << port)))
                continue;
            uint8_t data[60], expected[60];
            uint32_t lane_failed = 0;
            for (unsigned i = 0; i < receive; ++i)
                data[i] = reply[offsets[port] + i];
            uint16_t sequence = (unsigned)data[0] << 8 | data[1];
            uint32_t crc = 0;
            for (unsigned i = receive - 4; i < receive; ++i)
                crc = crc << 8 | data[i];
            if (reply[headers[port]] != receive)
                lane_failed |= 1;
            if (crc != si_fixture_crc32(data, receive - 4))
                lane_failed |= 1u << 1;
            si_fixture_fill(expected, receive, port, sequence);
            for (unsigned i = 0; i < receive; ++i)
                if (data[i] != expected[i])
                    lane_failed |= 1u << 2;
            if (sample && sequence != (uint16_t)(previous[port] + 1))
                lane_failed |= 1u << 3;
            previous[port] = sequence;
            if (lane_failed)
                failed |= lane_failed | (1u << (8 + port));
        }

        if (!fixture_guards(mask, receive, headers, offsets))
            failed |= 1u << 4;
        if (failed) {
            accu_exact(result, failed | ((sample + 1) << 16), 0);
            return;
        }
    }
    accu_exact(result, 0, 0);
}

static void fixture_single(struct accu_result *r) { fixture_payload(r, 1, 60, 0x26); }
static void fixture_batch(struct accu_result *r) { fixture_payload(r, 15, 12, 0x20); }

static void rx_size_bounds(struct accu_result *result)
{
    if (!claim_si(result))
        return;
    static const unsigned lengths[] = {61, 62, 63, 0x7f, 0xbf, 0xff, 60};
    volatile struct si_scratch *work = uncached_scratch();
    volatile const uint8_t *packet = (const void *)work->packet;
    volatile const uint8_t *reply = (const void *)work->left;
    const uint32_t address = physical(work->left);

    const uint32_t prior_error = si[SI_STATUS] & SI_ERROR;
    for (unsigned sample = 0; sample < sizeof lengths / sizeof *lengths; ++sample) {
        unsigned headers[PORTS] = {0}, offsets[PORTS] = {0};
        fixture_packet(1, JOYBUS_READ, lengths[sample], sample == 6, headers, offsets);
        for (unsigned i = 0; i < ZONE_WORDS; ++i)
            work->left[i] = guard_word(0, i);
        uint32_t failed = 0;
        struct accu_si_poll_window window;
        if (!upload_packet()) {
            accu_exact(result, (1u << 5) | ((sample + 1) << 16), 0);
            return;
        }
        si[SI_DRAM] = address;
        fence();

        if (!controller_window(&window) || si[SI_DRAM] != address + 56 ||
            (si[SI_STATUS] & (SI_BUSY | SI_INTERRUPT | SI_ERROR)) != prior_error ||
            (*mi_irq & MI_SI))
            failed |= 1u << 5;
        for (unsigned i = 0; i < PACKET_BYTES; ++i)
            if (reply[i] != (i == PACKET_BYTES - 1 ? 0 : packet[i]))
                failed |= 1;
        for (unsigned i = WORDS; i < ZONE_WORDS; ++i)
            if (work->left[i] != guard_word(0, i))
                failed |= 1u << 4;

        if (failed) {
            accu_exact(result, failed | ((sample + 1) << 16), 0);
            return;
        }
    }
    accu_exact(result, 0, 0);
}

/* Run INFO immediately before each measured read so reruns use current wiring. */
#define PER_PORT(X) \
    X(0, p1) \
    X(1, p2) \
    X(2, p3) \
    X(3, p4)

#define PORT_FUNCTIONS(port, label) \
    static void short23_timing_##label(struct accu_result *r) { controller_timing(r, 1u << port, SHORT23_TIMING_ID + port, JOYBUS_READ); } \
    static void short_timing_##label(struct accu_result *r) { controller_timing(r, 1u << port, SHORT_TIMING_ID + port, JOYBUS_READ); } \
    static void rapid_##label(struct accu_result *r) { controller_rapid(r, 1u << port); } \
    static void info_##label(struct accu_result *r) { controller_case(r, 1u << port, port, INFO); } \
    static void buttons_##label(struct accu_result *r) { controller_case(r, 1u << port, port, BUTTONS); } \
    static void min_##label(struct accu_result *r) { controller_case(r, 1u << port, port, MIN_COUNT); } \
    static void max_##label(struct accu_result *r) { controller_case(r, 1u << port, port, MAX_COUNT); } \
    static void read_timing_##label(struct accu_result *r) { controller_timing(r, 1u << port, READ_TIMING_ID + port, JOYBUS_READ); } \
    static void info_timing_##label(struct accu_result *r) { controller_timing(r, 1u << port, INFO_TIMING_ID + port, JOYBUS_INFO); } \
    static void reset_timing_##label(struct accu_result *r) { controller_timing(r, 1u << port, RESET_TIMING_ID + port, JOYBUS_RESET); }
PER_PORT(PORT_FUNCTIONS)

static void buttons_batch(struct accu_result *r) { controller_case(r, ALL_PORTS, 0, BUTTONS); }
static void si_read_stream(struct accu_result *r);
static void si_read_dwell(struct accu_result *r);
static void si_read_repeat(struct accu_result *r);
static void rapid_batch(struct accu_result *r)
{
    const unsigned scope = accu_test_argument();
    if (scope == ACCU_SI_READ_STREAM_SCOPE)
        si_read_stream(r);
    else if (scope == ACCU_SI_READ_DWELL_SCOPE)
        si_read_dwell(r);
    else if (scope == ACCU_SI_READ_REPEAT_SCOPE)
        si_read_repeat(r);
    else
        controller_rapid(r, ALL_PORTS);
}

static void presence_batch(struct accu_result *r) { controller_case(r, ALL_PORTS, 0, PRESENCE); }
static void min_batch(struct accu_result *r) { controller_case(r, ALL_PORTS, 0, MIN_COUNT); }
static void max_batch(struct accu_result *r) { controller_case(r, ALL_PORTS, 0, MAX_COUNT); }
static void read_timing_batch(struct accu_result *r) { controller_timing(r, ALL_PORTS, READ_TIMING_ID + PORTS, JOYBUS_READ); }
static void info_timing_batch(struct accu_result *r) { controller_timing(r, ALL_PORTS, INFO_TIMING_ID + PORTS, JOYBUS_INFO); }
static void reset_timing_batch(struct accu_result *r) { controller_timing(r, ALL_PORTS, RESET_TIMING_ID + PORTS, JOYBUS_RESET); }
static void short_timing_batch(struct accu_result *r) { controller_timing(r, ALL_PORTS, SHORT_TIMING_ID + PORTS, JOYBUS_READ); }
static void short23_timing_batch(struct accu_result *r) { controller_timing(r, ALL_PORTS, SHORT23_TIMING_ID + PORTS, JOYBUS_READ); }

static void si_completion_owner(struct accu_result *);
static void sic_compact(struct accu_result *);
static void si_reset_one_scope(struct accu_result *);
static void si_reset_four_profile(struct accu_result *);

void accu_si_report(unsigned, const struct accu_result *, struct text_chunk *, accu_text_line);

static const struct accu_parameter_range ranges_551[] = {
    {0x10, 0x18, 4, "Scope"},
};

static const struct accu_parameters parameters_551 = {
    .ranges = ranges_551,
    .range_count = 1
};

static const struct accu_parameter_range ranges_557[] = {
    {0x4, 0x4, 4, "Scope"},
};

static const struct accu_parameters parameters_557 = {
    .ranges = ranges_557,
    .range_count = 1
};

static const struct accu_parameter_range ranges_558[] = {
    {0x4, 0x8, 4, "Scope"},
};

static const struct accu_parameters parameters_558 = {
    .ranges = ranges_558,
    .range_count = 1
};

static const struct accu_parameter_range ranges_559[] = {
    {0x4, 0x14, 4, "Posted PIF"},
    {ACCU_SI_IDLE_READ_SCOPE, ACCU_SI_IDLE_READ_SCOPE, 1, "Settled PIF reads"},
    {SIC_SCOPE, SIC_SCOPE, 1, "SI/PIF clocks"},
    {SIR_PAUSED_SCOPE, SIR_ENABLED_SCOPE, 4, "PIF recovery"},
    {SI_BOOT_PHASE_SCOPE, SI_BOOT_PHASE_SCOPE, 1, "Cold PIF phase"},
    {SBP_ENTRY_CONTROL_SCOPE, SBP_ENTRY_READ_SCOPE, 1, "ELF-entry PIF anchor"},
    {ACCU_IPL3_EPOCH_CLOCK, ACCU_IPL3_EPOCH_CONTROL, 1, "IPL3 Count epochs"},
    {ACCU_IPL3_EPOCH_RESET, ACCU_IPL3_EPOCH_UNBROKEN, 1, "IPL3 Count reset pair"},
    {PWC_SCOPE, PWC_SCOPE, 1, "PIF store clock"},
    {SCB_FORWARD, SCB_REVERSE, 4, "Cold Count bridge"},
    {SCB_STORE_FORWARD, SCB_STORE_REVERSE, 4, "Cold DMEM Count bridge"},
    /* Includes the WR64B return, history and phase controls. */
    {PXR_SCOPE, WRM_COMPACT, 4, "PIF write timing"},
    {SIR_TRAIN_PAUSED, PPC_FULL, 4, "PIF train and parser"},
    {PUR_SCOPE, PFD_SCOPE, 4, "PIF upload and parser"},
    {PXS_SCOPE, RDS_APERTURE_SCOPE, 4, "PIF IRQ phase"},
    {RDC_SCOPE, PUS_SCOPE, 4, "SI DMA timing"},
    {SNW_FORWARD, SNW_REVERSE, 4, "Neutral PIF word turn"},
    {PFR_FORWARD, PFR_REVERSE, 4, "Settled PIF reads"},
    {SRT_FORWARD, PUI_REVERSE, 4, "SI serial"},
    {PXV_FORWARD, PXV_REVERSE, 4, "PIF first variable interrupt offer"},
    {IFM_FORWARD, IFM_REVERSE, 4, "PIF matched IMEM turn"},
    {SDT_FORWARD, SDT_REVERSE, 4, "Posted PIF write and SP register read"},
};

static const struct accu_parameters parameters_559 = {
    .ranges = ranges_559,
    .range_count = sizeof ranges_559 / sizeof *ranges_559
};

const struct accu_test_meta accu_meta_551 = {
    .parameters = &parameters_551
};

const struct accu_test_meta accu_meta_557 = {
    .parameters = &parameters_557
};

const struct accu_test_meta accu_meta_558 = {
    .parameters = &parameters_558
};

const struct accu_test_meta accu_meta_559 = {
    .parameters = &parameters_559,
    .service = &service_559,
};

#include "si_bank_aperture.inc"
#include "si_write_window.inc"
#include "si_serial_refill.inc"
#include "si_posted_dpc.inc"
#include "si_pif_dma_priority.inc"

ACCU_TEST_TABLE(accu_si_tests) = {
    {500, "si.read.single-destination", single, .emit = accu_si_report, .flags = ACCU_TEST_QUIET},
    {501, "si.read.busy-address-rejected", busy_address, .emit = accu_si_report, .flags = ACCU_TEST_QUIET},
    {502, "si.read.busy-start-rejected", busy_read, .emit = accu_si_report, .flags = ACCU_TEST_QUIET},
    {503, "si.read.busy-address-start-rejected", busy_address_read, .emit = accu_si_report, .flags = ACCU_TEST_QUIET},
    {504, "si.read.separate-destinations", separated, .emit = accu_si_report, .flags = ACCU_TEST_QUIET},
    {505, "si.read.unaddressed-overlap-8", current_overlap, .emit = accu_si_report, .flags = ACCU_TEST_QUIET},
    {506, "si.read.rejected-address-overlap-8", rejected_overlap, .emit = accu_si_report, .flags = ACCU_TEST_QUIET},
    {507, "si.read.separate-then-overlap-8", separate_overlap, .emit = accu_si_report, .flags = ACCU_TEST_QUIET},
    {510 + 0, "si.pif.info." "p1", info_p1, 1, .emit = accu_si_report, .flags = ACCU_TEST_QUIET},
    {510 + 1, "si.pif.info." "p2", info_p2, 1, .emit = accu_si_report, .flags = ACCU_TEST_QUIET},
    {510 + 2, "si.pif.info." "p3", info_p3, 1, .emit = accu_si_report, .flags = ACCU_TEST_QUIET},
    {510 + 3, "si.pif.info." "p4", info_p4, 1, .emit = accu_si_report, .flags = ACCU_TEST_QUIET},
    {514 + 0, "si.pif.neutral-read." "p1", buttons_p1, 0, 1, .emit = accu_si_report, .flags = ACCU_TEST_QUIET},
    {514 + 1, "si.pif.neutral-read." "p2", buttons_p2, 0, 1, .emit = accu_si_report, .flags = ACCU_TEST_QUIET},
    {514 + 2, "si.pif.neutral-read." "p3", buttons_p3, 0, 1, .emit = accu_si_report, .flags = ACCU_TEST_QUIET},
    {514 + 3, "si.pif.neutral-read." "p4", buttons_p4, 0, 1, .emit = accu_si_report, .flags = ACCU_TEST_QUIET},
    {518, "si.pif.neutral-read.batch", buttons_batch, 0, 1, .emit = accu_si_report, .flags = ACCU_TEST_QUIET},
    {519, "si.pif.info.batch-masks", presence_batch, 1, .emit = accu_si_report, .flags = ACCU_TEST_QUIET},
    {POLL_MIN_ID + 0, "si.pif.read-window-min." "p1", min_p1, 1, .emit = accu_si_report, .flags = ACCU_TEST_QUIET},
    {POLL_MIN_ID + 1, "si.pif.read-window-min." "p2", min_p2, 1, .emit = accu_si_report, .flags = ACCU_TEST_QUIET},
    {POLL_MIN_ID + 2, "si.pif.read-window-min." "p3", min_p3, 1, .emit = accu_si_report, .flags = ACCU_TEST_QUIET},
    {POLL_MIN_ID + 3, "si.pif.read-window-min." "p4", min_p4, 1, .emit = accu_si_report, .flags = ACCU_TEST_QUIET},
    {POLL_MIN_ID + PORTS, "si.pif.read-window-min.batch", min_batch, 1, .emit = accu_si_report, .flags = ACCU_TEST_QUIET},
    {POLL_MAX_ID + 0, "si.pif.read-window-max." "p1", max_p1, 1, .emit = accu_si_report, .flags = ACCU_TEST_QUIET},
    {POLL_MAX_ID + 1, "si.pif.read-window-max." "p2", max_p2, 1, .emit = accu_si_report, .flags = ACCU_TEST_QUIET},
    {POLL_MAX_ID + 2, "si.pif.read-window-max." "p3", max_p3, 1, .emit = accu_si_report, .flags = ACCU_TEST_QUIET},
    {POLL_MAX_ID + 3, "si.pif.read-window-max." "p4", max_p4, 1, .emit = accu_si_report, .flags = ACCU_TEST_QUIET},
    {POLL_MAX_ID + PORTS, "si.pif.read-window-max.batch", max_batch, 1, .emit = accu_si_report, .flags = ACCU_TEST_QUIET},
    {READ_TIMING_ID + 0, "si.pif.read-timing." "p1", read_timing_p1, .emit = accu_si_report, .flags = ACCU_TEST_QUIET},
    {READ_TIMING_ID + 1, "si.pif.read-timing." "p2", read_timing_p2, .emit = accu_si_report, .flags = ACCU_TEST_QUIET},
    {READ_TIMING_ID + 2, "si.pif.read-timing." "p3", read_timing_p3, .emit = accu_si_report, .flags = ACCU_TEST_QUIET},
    {READ_TIMING_ID + 3, "si.pif.read-timing." "p4", read_timing_p4, .emit = accu_si_report, .flags = ACCU_TEST_QUIET},
    {READ_TIMING_ID + PORTS, "si.pif.read-timing.batch", read_timing_batch, .emit = accu_si_report, .flags = ACCU_TEST_QUIET},
    {INFO_TIMING_ID + 0, "si.pif.info-timing." "p1", info_timing_p1, .emit = accu_si_report, .flags = ACCU_TEST_QUIET},
    {INFO_TIMING_ID + 1, "si.pif.info-timing." "p2", info_timing_p2, .emit = accu_si_report, .flags = ACCU_TEST_QUIET},
    {INFO_TIMING_ID + 2, "si.pif.info-timing." "p3", info_timing_p3, .emit = accu_si_report, .flags = ACCU_TEST_QUIET},
    {INFO_TIMING_ID + 3, "si.pif.info-timing." "p4", info_timing_p4, .emit = accu_si_report, .flags = ACCU_TEST_QUIET},
    {INFO_TIMING_ID + PORTS, "si.pif.info-timing.batch", info_timing_batch, .emit = accu_si_report, .flags = ACCU_TEST_QUIET},
    {RESET_TIMING_ID + 0, "si.pif.reset-timing." "p1", reset_timing_p1, .emit = accu_si_report, .flags = ACCU_TEST_QUIET},
    {RESET_TIMING_ID + 1, "si.pif.reset-timing." "p2", reset_timing_p2, .emit = accu_si_report, .flags = ACCU_TEST_QUIET},
    {RESET_TIMING_ID + 2, "si.pif.reset-timing." "p3", reset_timing_p3, .emit = accu_si_report, .flags = ACCU_TEST_QUIET},
    {RESET_TIMING_ID + 3, "si.pif.reset-timing." "p4", reset_timing_p4, .emit = accu_si_report, .flags = ACCU_TEST_QUIET},
    {RESET_TIMING_ID + PORTS, "si.pif.reset-timing.batch", reset_timing_batch, .emit = accu_si_report, .flags = ACCU_TEST_QUIET},
    {SI_VIS_NO_WIRE, "si.read.visibility-no-wire", visibility_no_wire, .emit = accu_si_report, .flags = ACCU_TEST_QUIET},
    {SI_VIS_P1, "si.read.visibility-p1", visibility_p1, .emit = accu_si_report, .flags = ACCU_TEST_QUIET},
    {547 + 0, "si.pif.rapid-read." "p1", rapid_p1, .emit = accu_si_report, .flags = ACCU_TEST_QUIET},
    {547 + 1, "si.pif.rapid-read." "p2", rapid_p2, .emit = accu_si_report, .flags = ACCU_TEST_QUIET},
    {547 + 2, "si.pif.rapid-read." "p3", rapid_p3, .emit = accu_si_report, .flags = ACCU_TEST_QUIET},
    {547 + 3, "si.pif.rapid-read." "p4", rapid_p4, .emit = accu_si_report, .flags = ACCU_TEST_QUIET},
    {SI_RAPID_BATCH, "si.pif.rapid-read.batch", rapid_batch, .emit = accu_si_report, .flags = ACCU_TEST_QUIET, .meta = &accu_meta_551},
    {SI_BURST_NO_WIRE, "si.read.burst-no-wire", si_burst_no_wire, .emit = accu_si_report, .flags = ACCU_TEST_QUIET},
    {SI_BURST_P1, "si.read.burst-p1", si_burst_p1, .emit = accu_si_report, .flags = ACCU_TEST_QUIET},
    {SI_BURST_READ_2, "si.read.burst-two", si_burst_read_2, .emit = accu_si_report, .flags = ACCU_TEST_QUIET},
    {SI_BURST_READ_3, "si.read.burst-three", si_burst_read_3, .emit = accu_si_report, .flags = ACCU_TEST_QUIET},
    {SI_BURST_READ_4, "si.read.burst-four", si_burst_read_4, .emit = accu_si_report, .flags = ACCU_TEST_QUIET},
    {SI_BURST_RESET_1, "si.reset.burst-one", si_reset_one_scope, .emit = accu_si_report, .flags = ACCU_TEST_QUIET, .meta = &accu_meta_557},
    {SI_BURST_RESET_4, "si.reset.burst-four", si_reset_four_profile, .emit = accu_si_report, .flags = ACCU_TEST_QUIET, .meta = &accu_meta_558},
    {SHORT_TIMING_ID + 0, "si.pif.read-timing-3us." "p1", short_timing_p1, 0, 1, .emit = accu_si_report, .flags = ACCU_TEST_QUIET},
    {SHORT_TIMING_ID + 1, "si.pif.read-timing-3us." "p2", short_timing_p2, 0, 1, .emit = accu_si_report, .flags = ACCU_TEST_QUIET},
    {SHORT_TIMING_ID + 2, "si.pif.read-timing-3us." "p3", short_timing_p3, 0, 1, .emit = accu_si_report, .flags = ACCU_TEST_QUIET},
    {SHORT_TIMING_ID + 3, "si.pif.read-timing-3us." "p4", short_timing_p4, 0, 1, .emit = accu_si_report, .flags = ACCU_TEST_QUIET},
    {SHORT_TIMING_ID + PORTS, "si.pif.read-timing-3us.batch", short_timing_batch, 0, 1, .emit = accu_si_report, .flags = ACCU_TEST_QUIET},
    {575, "si.pif.fixture-read60.p1", fixture_single, 0, 1, .emit = accu_si_report, .flags = ACCU_TEST_QUIET},
    {576, "si.pif.fixture-read12.batch", fixture_batch, 0, 1, .emit = accu_si_report, .flags = ACCU_TEST_QUIET},
    {577, "si.pif.rx-size-bounds", rx_size_bounds, .emit = accu_si_report, .flags = ACCU_TEST_QUIET},
    {SHORT23_TIMING_ID + 0, "si.pif.read-timing-2.3us." "p1", short23_timing_p1, 0, 1, .emit = accu_si_report, .flags = ACCU_TEST_QUIET},
    {SHORT23_TIMING_ID + 1, "si.pif.read-timing-2.3us." "p2", short23_timing_p2, 0, 1, .emit = accu_si_report, .flags = ACCU_TEST_QUIET},
    {SHORT23_TIMING_ID + 2, "si.pif.read-timing-2.3us." "p3", short23_timing_p3, 0, 1, .emit = accu_si_report, .flags = ACCU_TEST_QUIET},
    {SHORT23_TIMING_ID + 3, "si.pif.read-timing-2.3us." "p4", short23_timing_p4, 0, 1, .emit = accu_si_report, .flags = ACCU_TEST_QUIET},
    {SHORT23_TIMING_ID + PORTS, "si.pif.read-timing-2.3us.batch", short23_timing_batch, 0, 1, .emit = accu_si_report, .flags = ACCU_TEST_QUIET},
    {SBA_ID, "si.read.dependent-ram-load (Count)", sba_test, .expansion = true,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_2517},
    {SIC_ID, "si.idle-register-return (CPU clocks)", sic_compact, .flags = ACCU_TEST_QUIET},
    {SSF_ID, "si.serial-busy-refill", si_serial_refill,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_2871},
    {0},
};

ACCU_TEST_TABLE(accu_si_completion_tests) = {
    {SI_COMPLETION_OWNER, "si.pif.completion-ownership", si_completion_owner,
     .emit = accu_si_report, .flags = ACCU_TEST_QUIET, .meta = &accu_meta_559},
    {0},
};

ACCU_TEST_TABLE(accu_si_write_window_tests) = {
    {SWW_ID, "si.write.source-read-window", sww_test,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_2523},
    {0},
};

ACCU_TEST_TABLE(accu_si_pif_dma_priority_tests) = {
    {PDA_ID, "si.pif-direct-dma-priority", pda_test, .expansion = true,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI | ACCU_TEST_RCP_PHASE_ENTRY, .meta = &accu_meta_reciprocal_scope},
    {PTR_ID, "si.pif-turnaround-release", ptr_test, .expansion = true,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI | ACCU_TEST_RCP_PHASE_ENTRY, .meta = &accu_meta_reciprocal_scope},
    {0},
};

enum { OWNER_SINGLE, OWNER_ADJACENT, OWNER_SPACED, OWNER_ARMS };
enum { OWNER_RECENT, OWNER_SETTLED, OWNER_HISTORIES, OWNER_CELLS = OWNER_HISTORIES * OWNER_ARMS,
       OWNER_TRIALS = 2 * OWNER_CELLS };
enum { OWNER_FIRST, OWNER_SECOND, OWNER_OPERATIONS };
enum { OWNER_START, OWNER_IO, OWNER_DMA, OWNER_IDLE, OWNER_IRQ, OWNER_ACK, OWNER_EDGES };
enum { OWNER_SETUP = 1, OWNER_WORDS = 2, OWNER_DIRECT = 4, OWNER_WR64B = 8, OWNER_TAIL = 16,
       OWNER_TIMING = 32, OWNER_RAW_STATUS = 64 };
enum {
    OWNER_RI_BANK = 0x10000, OWNER_RI_ENABLE = 0x20000,
    OWNER_REFRESH_PERIOD = SOW_GUARD_BANK_PERIOD / PXR_BANK_SCALE,
    OWNER_RECENT_DIRECT_AGE = 128,
};

struct owner_sample { uint32_t lo, hi, status, mi; };
struct owner_recent {
    uint32_t lo, hi, immediate, returned, end_status;
    struct owner_sample first, ack;
};
struct owner_operation {
    uint32_t lo, hi;
    struct owner_sample edge[OWNER_EDGES];
};
struct owner_restore {
    uint32_t words[2], reference, before[2], issue[2];
    struct owner_sample first;
    uint32_t idle[2], irq[2];
    struct owner_sample ack;
};
struct owner_trial {
    struct owner_operation op[OWNER_OPERATIONS];
    struct owner_sample late, settled;
    uint32_t arm, failed, immediate, returned, end_status, words[2], late_irqs, wrong;
    uint32_t delay, direct_ack;
    struct owner_restore restore;
};
struct owner_bank {
    struct accu_refresh_edge edge;
    uint32_t before, after, after_count;
};
struct owner_packet {
    uint32_t magic, version, count, tv, runner, poll;
    struct owner_trial trials[OWNER_TRIALS];
    struct owner_bank bank[OWNER_TRIALS];
    /* Retained for the text report, outside the SOW1 export. */
    uint32_t crossover_count, crossover_flags;
};
_Static_assert(offsetof(struct owner_restore, words) == SOW_WORDS &&
               offsetof(struct owner_restore, reference) == SOW_REFERENCE &&
               offsetof(struct owner_restore, before) == SOW_BEFORE &&
               offsetof(struct owner_restore, issue) == SOW_ISSUE &&
               offsetof(struct owner_restore, first) == SOW_FIRST &&
               offsetof(struct owner_restore, idle) == SOW_IDLE &&
               offsetof(struct owner_restore, irq) == SOW_IRQ &&
               offsetof(struct owner_restore, ack) == SOW_ACK &&
               sizeof(struct owner_restore) == SOW_BYTES &&
               sizeof(struct owner_packet) <= ACCU_probe_packet_BYTES, "SOW1 sampler and trace layout");
_Static_assert(QUIET_COUNT == SOW_FIRST_GUARD_LIMIT, "SOW1 ACK to first guard limit");
extern const uint32_t si_owner_restore_lead[], si_owner_restore_image[], si_owner_restore_poll[], si_owner_restore_end[];
extern const uint32_t si_owner_recent_adjacent[];
_Static_assert(offsetof(struct owner_recent, first) == SOW_ADJ_FIRST &&
               offsetof(struct owner_recent, ack) == SOW_ADJ_ACK &&
               sizeof(struct owner_recent) == SOW_ADJ_BYTES &&
               ACCU_si_scratch_OFFSET + ACCU_si_scratch_BYTES <= ACCU_SI_STREAM_CODE_OFFSET - SOW_PREFIX &&
               SOW_CODE_BYTES <= ACCU_si_stream_code_BYTES &&
               ACCU_SI_STREAM_CODE_OFFSET + SOW_CODE_BYTES + SOW_ADJ_BYTES <= ACCU_probe_packet_OFFSET,
               "SOW1 recent adjacent fixed report");
static struct owner_packet *owner_capture;
static unsigned owner_count;

static struct owner_sample owner_sample(uint32_t origin)
{
    struct owner_sample s;
    s.lo = count_now() - origin;
    s.status = si[SI_STATUS];
    s.mi = *mi_irq;
    s.hi = count_now() - origin;
    return s;
}

static void owner_note(struct owner_sample *edge, struct owner_sample sample, bool seen)
{
    if (edge->hi)
        return;
    if (seen) {
        edge->hi = sample.hi;
        edge->status = sample.status;
        edge->mi = sample.mi;
    } else {
        edge->lo = sample.lo;
    }
}

/* Busy state and interrupt ownership are separate observations. Retain both
 * across the handoff so a pending completion cannot be mistaken for a new
 * transfer. */
static inline void owner_observe(struct owner_operation *op, struct owner_sample s)
{
    if (!op->edge[OWNER_START].hi)
        op->edge[OWNER_START] = s;
    owner_note(&op->edge[OWNER_IO], s, s.status & 2);
    owner_note(&op->edge[OWNER_DMA], s, s.status & 1);
    owner_note(&op->edge[OWNER_IDLE], s, !(s.status & SI_BUSY));
    owner_note(&op->edge[OWNER_IRQ], s, s.mi & MI_SI);
}

static bool owner_wait(struct owner_operation *op, uint32_t origin)
{
    if (!op->edge[OWNER_START].hi)
        for (unsigned i = OWNER_IO; i <= OWNER_IRQ; ++i)
            op->edge[i].lo = op->lo;
    do {
        const struct owner_sample s = owner_sample(origin);
        owner_observe(op, s);
        if (!(s.status & SI_BUSY) && (s.mi & MI_SI)) {
            acknowledge();
            op->edge[OWNER_ACK] = owner_sample(origin);
            return !(op->edge[OWNER_ACK].status & SI_BUSY) && !(op->edge[OWNER_ACK].mi & MI_SI);
        }
    } while (count_now() - origin - op->lo < WINDOW_COUNT);
    return false;
}

/* Keep SI masked and retire every observed late request before SDK cleanup. */
static void owner_quiet(struct owner_trial *r, uint32_t origin)
{
    const uint32_t begin = count_now() - origin;
    do {
        r->settled = owner_sample(origin);
        if (r->settled.mi & MI_SI) {
            if (!r->late_irqs++)
                r->late = r->settled;
            acknowledge();
        }
    } while (r->settled.hi - begin < WINDOW_COUNT);

    if (r->late_irqs || (r->settled.status & SI_BUSY) || (r->settled.mi & MI_SI))
        r->failed |= OWNER_TAIL;
}

__attribute__((noipa, section(".text.accu64.after_scopes.final.4.si_owner_restore")))
static bool owner_bank_edge(struct owner_bank *bank)
{
    const uintptr_t ri = 0xa4700010u;
    const uint32_t start = count_now();
    const uint32_t before = refresh_read(ri);
    bank->before = before;
    bank->edge.lower = start;
    if (!(before & OWNER_RI_ENABLE))
        return false;
    uint32_t lower = start;
    for (;;) {
        const uint32_t stamp = count_now();
        const uint32_t current = refresh_read(ri);
        const uint32_t upper = count_now();
        if ((current ^ before) & OWNER_RI_BANK) {
            bank->edge = (struct accu_refresh_edge){lower, upper};
            bank->before = current;
            return upper - lower <= 96;
        }
        if (upper - start >= 16384) {
            bank->edge.upper = upper;
            bank->after = current;
            bank->after_count = upper;
            return false;
        }
        lower = stamp;
        /* As in the refresh fixture's BANK observer, leave a gap between
           RI reads for the controller to service a pending refresh. */
        __asm__ volatile(".rept 32\n\tnop\n\t.endr" ::: "memory");
    }
}

static void owner_check_restore(struct owner_trial *r, struct owner_bank *bank,
                                bool complete, unsigned max_offer_age)
{
    struct owner_restore *const s = &r->restore;
    if (!s->issue[0] && !s->issue[1]) {
        r->failed |= OWNER_SETUP;
        return;
    }
    bank->after = refresh_read(0xa4700010u);
    bank->after_count = count_now();
    const uint32_t earliest = (s->issue[0] - bank->edge.upper) * PXR_BANK_SCALE;
    const uint32_t latest = (s->issue[1] - bank->edge.lower) * PXR_BANK_SCALE;
    const uint32_t opportunities = earliest / SOW_GUARD_BANK_PERIOD;
    const uint32_t min_age = earliest - opportunities * SOW_GUARD_BANK_PERIOD;
    const uint32_t max_age = latest - opportunities * SOW_GUARD_BANK_PERIOD;
    const uint32_t after = (bank->after_count - bank->edge.lower) * PXR_BANK_SCALE;
    if ((bank->after ^ bank->before) != ((opportunities & 1) ? OWNER_RI_BANK : 0) ||
        min_age < SOW_GUARD_MIN_AGE * PXR_BANK_SCALE ||
        max_age > max_offer_age * PXR_BANK_SCALE ||
        after >= (opportunities + 1) * SOW_GUARD_BANK_PERIOD - 96 * PXR_BANK_SCALE)
        r->failed |= OWNER_SETUP;
    r->words[0] = s->words[0];
    r->words[1] = s->words[1];
    if (!complete || (s->before[0] & (SI_BUSY | SI_INTERRUPT)) || (s->before[1] & MI_SI) ||
        !(s->first.status & 1u) || (s->first.mi & MI_SI) ||
        (s->ack.status & (SI_BUSY | SI_INTERRUPT)) || (s->ack.mi & MI_SI)) {
        r->failed |= OWNER_WR64B;
        return;
    }
    if (s->issue[0] - s->reference - r->delay > 8)
        r->failed |= OWNER_SETUP;
}

static void owner_restore_packet(struct owner_trial *r, struct owner_bank *bank,
                                 volatile struct si_scratch *work)
{
    si[SI_DRAM] = physical(work->saved);
    fence();
    /* The guard search projects a PIF-eligible offer from this
       BANK bracket. The first edge search warms its observer. */
    typedef bool owner_restore_runner(struct owner_restore *, unsigned, uint32_t, unsigned);
    owner_restore_runner *const run = (owner_restore_runner *)ACCU_SCRATCH(si_stream_code);
    const unsigned max_offer_age = r->delay == SOW_SETTLED_DELAY ? SOW_SETTLED_MAX_AGE : SOW_RECENT_MAX_AGE;
    struct owner_bank warm;
    /* The warm-up poll can suppress a BANK transition. Take the next
       witnessed edge as the origin without counting from warm-up. */
    owner_bank_edge(&warm);
    if (owner_bank_edge(bank)) {
        const unsigned uncertainty = bank->edge.upper - bank->edge.lower;
        const unsigned window = (max_offer_age - SOW_GUARD_MIN_AGE -
                                 2 * SOW_GUARD_MARGIN - uncertainty) * PXR_BANK_SCALE;
        r->restore.reference = r->direct_ack;
        const bool complete = run(&r->restore, r->delay, bank->edge.upper, window);
        owner_check_restore(r, bank, complete, max_offer_age);
    } else {
        r->failed |= OWNER_SETUP;
    }
}

static void owner_restore_legacy(struct owner_trial *r, volatile struct si_scratch *work, uint32_t origin)
{
    r->words[0] = pif_ram[0];
    r->words[1] = pif_ram[1];

    struct owner_operation op = {0};
    si[SI_DRAM] = physical(work->saved);
    fence();
    op.lo = count_now() - origin;
    si[SI_WRITE] = PIF_DMA;
    fence();
    op.hi = count_now() - origin;
    if (!owner_wait(&op, origin) || !op.edge[OWNER_DMA].hi) {
        r->failed |= OWNER_WR64B;
        return;
    }
    for (unsigned edge = OWNER_IDLE; edge <= OWNER_IRQ; ++edge) {
        if (!accu_timing_at_least(op.edge[edge].lo, op.hi + 2300) ||
            !accu_timing_at_most(op.edge[edge].hi, op.lo + 3350))
            r->failed |= OWNER_TIMING;
    }
    r->restore.issue[0] = op.lo + origin;
    r->restore.issue[1] = op.hi + origin;
    r->restore.idle[0] = op.edge[OWNER_IDLE].lo + origin;
    r->restore.idle[1] = op.edge[OWNER_IDLE].hi + origin;
    r->restore.irq[0] = op.edge[OWNER_IRQ].lo + origin;
    r->restore.irq[1] = op.edge[OWNER_IRQ].hi + origin;
    r->restore.ack = op.edge[OWNER_ACK];
    r->restore.ack.lo += origin;
    r->restore.ack.hi += origin;
}

static bool owner_restore_edge(const struct owner_restore *s, const uint32_t edge[2], int nominal)
{
    /* The PIF reference supplies the serial phase after the last guard
       read. Admit one 48-Count service period on either side of the
       calibrated edge. The poll and WR64B issue brackets supply their
       own uncertainty and must still intersect that service window. */
    const int lo = (int32_t)(edge[0] - s->issue[1]);
    const int hi = (int32_t)(edge[1] - s->issue[0]);
    return accu_timing_at_least(hi, nominal - SIR_PERIOD_COUNT) &
           accu_timing_at_most(lo, nominal + SIR_PERIOD_COUNT) &
           accu_timing_at_most(hi - lo, 64);
}

static void owner_grade_restore(struct owner_trial *r)
{
    const struct owner_restore *const s = &r->restore;
    /* The quiet WRF1 phase uses the same 8400-Count guard age and
       places retirement near 2328 Count from the offer. Move the
       recent offer a whole serial period earlier to leave room for
       the history comparison at the late settled edge. */
    const int nominal = (r->delay == SOW_RECENT_DELAY ? 55 : 48) * SIR_PERIOD_COUNT + SIR_PERIOD_COUNT / 2;
    if (!(owner_restore_edge(s, s->idle, nominal) & owner_restore_edge(s, s->irq, nominal)))
        r->failed |= OWNER_TIMING;
    /* At the warmed first poll the DMA-state and serializer bits agree
       across the two SOW1 histories. The 0x100 bit varies with phase. */
    const uint32_t error = s->before[0] & SI_ERROR;
    if ((s->first.status & 0x460) != 0x460 ||
        (s->first.status & SI_ERROR) != error || (s->ack.status & SI_ERROR) != error ||
        (r->arm == OWNER_ADJACENT && !error))
        r->failed |= OWNER_RAW_STATUS;
}

static void owner_grade_history(struct owner_trial *recent, const struct owner_trial *settled)
{
    if ((recent->failed | settled->failed) & (OWNER_SETUP | OWNER_DIRECT | OWNER_WR64B))
        return;
    const struct owner_restore *const a = &recent->restore;
    const struct owner_restore *const b = &settled->restore;
    /* Even the closest ends of the two brackets must leave at least
       four serial periods of excess for this arm's recent history. */
    const int idle = (int32_t)(a->idle[0] - a->issue[1]) - (int32_t)(b->idle[1] - b->issue[0]);
    const int irq = (int32_t)(a->irq[0] - a->issue[1]) - (int32_t)(b->irq[1] - b->issue[0]);
    if (!(accu_timing_at_least(idle, 4 * SIR_PERIOD_COUNT) &
          accu_timing_at_least(irq, 4 * SIR_PERIOD_COUNT)))
        recent->failed |= OWNER_TIMING;
}

__attribute__((noinline, section(".text.accu64.after_scopes.final.4.si_owner_restore")))
static void owner_trial(struct owner_trial *r, struct owner_bank *bank, bool ntsc)
{
    volatile struct si_scratch *const work = uncached_scratch();
    volatile uint32_t *const port = (volatile uint32_t *)(uintptr_t)pif_ram;
    const uint32_t tag = SI_POSTED_TAG, guard = SI_POSTED_GUARD;
    for (unsigned i = 0; i < WORDS; ++i)
        work->packet[i] = packet_word(i);
    work->packet[1] = guard;
    if (!upload_packet()) {
        r->failed = OWNER_SETUP;
        return;
    }

    struct owner_operation *const first = &r->op[OWNER_FIRST];
    uint32_t origin;
    bool acknowledged = false;
    if (ntsc && r->arm == OWNER_ADJACENT && r->delay == SOW_RECENT_DELAY) {
        /* The copied predecessor warms before the next BANK-relative
           aperture, then owns the first status/MI sample and ACK. */
        struct owner_bank warm;
        owner_bank_edge(&warm);
        struct owner_bank direct_bank;
        if (!owner_bank_edge(&direct_bank)) {
            r->failed = OWNER_SETUP;
            return;
        }
        origin = direct_bank.edge.upper + OWNER_REFRESH_PERIOD + OWNER_RECENT_DIRECT_AGE;
        void *const code = ACCU_SCRATCH(si_stream_code);
        struct owner_recent *const sample = code + SOW_CODE_BYTES;
        *sample = (struct owner_recent){0};
        const int status = ((int (*)(struct owner_recent *, uint32_t, uint32_t, uint32_t))
            (code + 4 * (si_owner_recent_adjacent - si_owner_restore_image)))(sample, origin, tag, ~guard);
        if (status < 0) {
            r->failed = OWNER_SETUP;
            return;
        }
        first->lo = sample->lo;
        first->hi = sample->hi;
        r->immediate = sample->immediate;
        r->returned = sample->returned;
        r->end_status = sample->end_status;
        for (unsigned i = OWNER_IO; i <= OWNER_IRQ; ++i)
            first->edge[i].lo = first->lo;
        owner_observe(first, sample->first);
        if (sample->ack.hi) {
            first->edge[OWNER_ACK] = sample->ack;
            acknowledged = true;
            if ((sample->ack.status & SI_BUSY) || (sample->ack.mi & MI_SI))
                r->failed |= OWNER_DIRECT;
        }
    } else {
        origin = count_now();
        first->lo = count_now() - origin;
        if (r->arm == OWNER_ADJACENT) {
            __asm__ volatile("sw %[tag],0(%[port]); lw %[status],24(%[si]); "
                             "sw %[other],4(%[port]); lw %[value],0(%[port]); lw %[end],24(%[si])"
                             : [status] "=&r"(r->immediate), [value] "=&r"(r->returned), [end] "=r"(r->end_status)
                             : [port] "r"(port), [si] "r"(si), [tag] "r"(tag), [other] "r"(~guard) : "memory");
        } else {
            __asm__ volatile("sw %[tag],0(%[port]); lw %[status],24(%[si]); "
                             "lw %[value],0(%[port]); lw %[end],24(%[si])"
                             : [status] "=&r"(r->immediate), [value] "=&r"(r->returned), [end] "=r"(r->end_status)
                             : [port] "r"(port), [si] "r"(si), [tag] "r"(tag) : "memory");
        }
        first->hi = count_now() - origin;
    }

    if (!(r->immediate & 2u) || (!acknowledged && !owner_wait(first, origin)))
        r->failed |= OWNER_DIRECT;
    if (r->arm == OWNER_SPACED && !(r->failed & OWNER_DIRECT)) {
        struct owner_operation *const second = &r->op[OWNER_SECOND];
        second->lo = count_now() - origin;
        port[1] = ~guard;
        second->hi = count_now() - origin;
        if (!owner_wait(second, origin))
            r->failed |= OWNER_DIRECT;
    }
    if (!(r->failed & OWNER_DIRECT)) {
        const struct owner_operation *const predecessor = r->arm == OWNER_SPACED ? &r->op[OWNER_SECOND] : first;
        r->direct_ack = origin + predecessor->edge[OWNER_ACK].hi;
        if (ntsc)
            owner_restore_packet(r, bank, work);
        else
            owner_restore_legacy(r, work, origin);
        if (r->returned != tag || r->words[0] != tag ||
            r->words[1] != (r->arm == OWNER_SPACED ? ~guard : guard))
            r->failed |= OWNER_WORDS;
    }

    owner_quiet(r, origin);
    if (!(r->failed & (OWNER_DIRECT | OWNER_WR64B)) && !(r->settled.status & SI_BUSY)) {
        for (unsigned i = 0; i < WORDS; ++i)
            r->wrong += pif_ram[i] != work->saved[i];

        if (r->wrong)
            r->failed |= OWNER_WR64B;
    }
}

#include "si_posted_read.inc"
#include "si_posted_probe.inc"
#include "si_posted_control.inc"
#include "si_posted_phase.inc"
#include "si_idle_read.inc"
#include "si_word_clock.inc"
#include "si_read_recovery.inc"
#include "si_read_recovery_train.inc"
#include "si_store_clock.inc"
#include "si_upload_store.inc"
#include "si_upload_read.inc"
#include "si_parser_rd64.inc"
#include "si_upload_successor.inc"
#include "si_rd64_first_data.inc"
#include "si_posted_return.inc"
#include "si_startup.inc"
#include "si_eeprom_irq.inc"
#include "si_eeprom_recovery.inc"
#include "si_read_stream.inc"
#include "si_read_dwell.inc"
#include "si_repeat.inc"
#include "si_pif_write_crossover.inc"
#include "si_settled_store.inc"
#include "si_rd64_steered.inc"
#include "si_idle_descriptor.inc"
#include "si_rd64_row.inc"
#include "si_wr64_refresh.inc"
#include "si_write_status.inc"
#include "si_parser_padding.inc"
#include "si_neutral_turn.inc"
#include "si_pif_fetch.inc"
#include "si_sp_transition.inc"
#include "si_direct_lw_history.inc"
#include "si_imem_admission.inc"
#include "si_imem_entry.inc"
#include "si_pif_idle_admission.inc"

__attribute__((cold)) static void si_completion_owner(struct accu_result *result)
{
    owner_count = 0;
    puc_compact_recent = NULL;
    const unsigned profile = accu_test_argument();
    if (profile == SDT_FORWARD || profile == SDT_REVERSE) {
        sdt_scope(result, profile);
        return;
    }
    if (profile == SNW_FORWARD || profile == SNW_REVERSE) {
        si_neutral_word_turn(result, profile);
        return;
    }
    if (profile == PFR_FORWARD || profile == PFR_REVERSE) {
        si_pif_fetch_scope(result, profile);
        return;
    }
    if ((profile >= IFA_FORWARD && profile <= IFE_REVERSE) ||
        profile == IFL_ACTIVE_FORWARD || profile == IFL_ACTIVE_REVERSE ||
        profile == IFM_FORWARD || profile == IFM_REVERSE) {
        si_imem_admission(result, profile);
        return;
    }
    if (profile == IFL_FORWARD || profile == IFL_REVERSE ||
        profile == IFL_TURN_FORWARD || profile == IFL_TURN_REVERSE) {
        si_imem_entry(result, profile);
        return;
    }
    if (profile == DLH_FORWARD || profile == DLH_REVERSE) {
        si_direct_lw_history(result, profile);
        return;
    }
    if (profile == SRT_FORWARD || profile == SRT_REVERSE || profile == SRT_COUNT_BRIDGE ||
        profile == SCW_FORWARD || profile == SCW_REVERSE ||
        profile == SNC_FORWARD || profile == SNC_REVERSE ||
        profile == SPP_FORWARD || profile == SPP_REVERSE) {
        si_sp_transition(result, profile);
        return;
    }
    if (profile == PUS_SCOPE) {
        si_upload_successor_scope(result);
        return;
    }
    if (profile == PST_FORWARD || profile == PST_REVERSE) {
        si_settled_store_admission(result, profile);
        return;
    }
    if (profile == PPC_COMPACT || profile == PPC_FULL) {
        si_parser_padding(result, profile == PPC_FULL);
        return;
    }
    if (profile == PUI_FORWARD || profile == PUI_REVERSE) {
        si_pif_idle_admission(result, profile);
        return;
    }
    if (profile == WRF_FORWARD || profile == WRF_REVERSE || profile == WRF_COMPACT ||
        (profile >= WRF_RETURN_FORWARD && profile <= WRM_COMPACT &&
         (profile - WRF_RETURN_FORWARD) % 4 == 0)) {
        wrf_scope(result, profile);
        return;
    }
    if (profile == RDR_FIXED_SCOPE ||
        (profile >= RDR_SCOPE_FIRST && profile <= RDR_SCOPE_LAST && (profile - RDR_SCOPE_FIRST) % 4 == 0)) {
        si_rd64_row_scope(result, profile);
        return;
    }
    if (profile == RDS_SCOPE || profile == RDS_APERTURE_SCOPE || profile == RDS_POSTED_SCOPE ||
        profile == RDS_SUCCESSOR_SCOPE ||
        (profile >= RDC_SCOPE && profile <= RDC_SCOPE_LAST && (profile - RDC_SCOPE) % 4 == 0)) {
        si_rd64_steered_scope(result, profile);
        return;
    }
    if (profile == PXR_SCOPE || profile == PXS_SCOPE || profile == PXV_FORWARD || profile == PXV_REVERSE) {
        si_pif_write_crossover_scope(result);
        return;
    }
    if (profile == SCB_FORWARD || profile == SCB_REVERSE ||
        profile == SCB_STORE_FORWARD || profile == SCB_STORE_REVERSE) {
        accu_si_count_bridge(result, profile);
        return;
    }
    if (profile == SI_BOOT_PHASE_SCOPE || profile == SBP_ENTRY_CONTROL_SCOPE ||
        profile == SBP_ENTRY_READ_SCOPE || accu_ipl3_epoch_profile(profile)) {
        accu_si_boot_phase_result(result);
        return;
    }
    if (profile == SWS_FORWARD || profile == SWS_REVERSE) {
        si_write_status(result, profile);
        return;
    }
    if (profile) {
        si_posted_scope_profiles(result);
        return;
    }
    if (!claim_si(result))
        return;
    const unsigned tv = get_tv_type();
    const bool ntsc = tv == TV_NTSC;
    const unsigned cells = ntsc ? OWNER_CELLS : OWNER_ARMS;
    void *const runner = ACCU_SCRATCH(si_stream_code);
    struct refresh_vi_horizontal saved_horizontal = {0};
    if (ntsc) {
        C0_WRITE_STATUS(C0_STATUS() & ~1u);
        accu_probe_save_video();
        accu_on_cleanup(release_si_and_restore_video);
        const size_t bytes = (const char *)si_owner_restore_end - (const char *)si_owner_restore_image;
        if (bytes > SOW_CODE_BYTES || !accu_probe_quiet_ntsc_video()) {
            accu_exact(result, OWNER_SETUP, 0);
            return;
        }
        accu_install_code(runner - SOW_PREFIX, si_owner_restore_lead, SOW_PREFIX + bytes);
        /* Keep refresh active and drain the inherited line before using
           the longer blank-line cadence for any of the ownership arms. */
        refresh_vi_match_ntsc(&saved_horizontal, SOW_GUARD_TOTAL);
        const uint32_t changed = refresh_count();
        while (refresh_count() - changed < TICKS_FROM_US(180)) {}
    }
    static struct owner_packet layout ACCU_TRACE_LAYOUT;
    struct owner_packet *const packet = accu_trace_work(&layout, sizeof layout);
    owner_capture = packet;
    struct owner_trial *const owner_trials = packet->trials;
    packet->magic = 0x534f5731; /* SOW1 */
    packet->version = 2;
    packet->tv = tv;
    if (ntsc) {
        packet->runner = (uintptr_t)runner;
        packet->poll = packet->runner + ((const char *)si_owner_restore_poll - (const char *)si_owner_restore_image);
    }
    for (unsigned i = 0; i < 2 * cells; ++i) {
        const unsigned cell = i < cells ? i : 2 * cells - 1 - i;
        struct owner_trial *const r = &owner_trials[owner_count++];
        r->arm = cell % OWNER_ARMS;
        if (ntsc)
            r->delay = cell < OWNER_ARMS ? SOW_RECENT_DELAY : SOW_SETTLED_DELAY;
        owner_trial(r, &packet->bank[i], ntsc);
        if (r->failed & (OWNER_SETUP | OWNER_DIRECT | OWNER_WR64B))
            break;
    }
    if (ntsc) {
        refresh_vi_restore_horizontal(&saved_horizontal);
        const uint32_t changed = refresh_count();
        while (refresh_count() - changed < TICKS_FROM_US(180)) {}
    }

    if (ntsc && owner_count == OWNER_TRIALS) {
        for (unsigned i = 0; i < owner_count; ++i)
            if (!(owner_trials[i].failed & (OWNER_SETUP | OWNER_DIRECT | OWNER_WR64B)))
                owner_grade_restore(&owner_trials[i]);
        for (unsigned i = 0; i < OWNER_ARMS; ++i) {
            const unsigned j = OWNER_TRIALS - 1 - i;
            owner_grade_history(&owner_trials[i], &owner_trials[i + OWNER_ARMS]);
            owner_grade_history(&owner_trials[j], &owner_trials[j - OWNER_ARMS]);
        }
    }
    unsigned failed = 0;
    for (unsigned i = 0; i < owner_count; ++i)
        failed |= owner_trials[i].failed << (8 * owner_trials[i].arm);

    const unsigned timing_mask = OWNER_TIMING * UINT32_C(0x01010101);
    packet->count = owner_count;
    accu_probe_capture(SI_COMPLETION_OWNER, packet, offsetof(struct owner_packet, crossover_count));
    const bool run_si_followups = ntsc && owner_count == OWNER_TRIALS && !(failed & ~timing_mask);
    if (run_si_followups) {
        packet->crossover_flags = pxr_sweep(&packet->crossover_count);
        failed |= packet->crossover_flags << 24;
    }
    const unsigned upload_failed = run_si_followups && !packet->crossover_flags ? puc_run_compact() : 0;
    uint32_t si_origin = 0;
    const unsigned refresh_failed = run_si_followups && !packet->crossover_flags && !upload_failed ?
                                    wrf_sweep(0, false, &si_origin) : 0;
    if (refresh_failed) {
        accu_exact(result, refresh_failed | UINT32_C(0x40000000), 0);
        return;
    }
    const unsigned return_failed = run_si_followups && !packet->crossover_flags && !upload_failed ?
                                   wrf_sweep(WRC_COMPACT, false, &si_origin) : 0;
    if (return_failed) {
        accu_exact(result, return_failed | UINT32_C(0x40000000), 0);
        return;
    }
    if (upload_failed)
        accu_exact(result, upload_failed | UINT32_C(0x80000000), 0);
    else
        accu_exact_scored(result, failed, timing_mask);
}

__attribute__((cold)) void accu_si_owner_emit(unsigned id, struct text_chunk *chunk,
                        void (*emit)(struct text_chunk *, const char *, ...))
{
    if (id != SI_COMPLETION_OWNER || !owner_count)
        return;
    if (owner_capture->crossover_count || owner_capture->crossover_flags)
        emit(chunk, "ACCU64/1 SIPIFCROSSOVER %u %02x\n", owner_capture->crossover_count, owner_capture->crossover_flags);
    const struct owner_trial *const owner_trials = owner_capture->trials;
    for (unsigned i = 0; i < owner_count; ++i) {
        const struct owner_trial *const r = &owner_trials[i];
        emit(chunk, "ACCU64/1 SIOWNER %u %u %02x %08x %08x %08x %08x %08x %u %u\n",
             i, r->arm, r->failed, r->immediate, r->returned, r->end_status, r->words[0], r->words[1], r->late_irqs, r->wrong);

        for (unsigned phase = 0; phase < OWNER_OPERATIONS; ++phase) {
            const struct owner_operation *const op = &r->op[phase];
            if (!op->hi)
                continue;
            emit(chunk, "ACCU64/1 SIOWNERISSUE %u %u %u %u\n", i, phase, op->lo, op->hi);
            for (unsigned j = 0; j < OWNER_EDGES; ++j) {
                const struct owner_sample *const s = &op->edge[j];
                emit(chunk, "ACCU64/1 SIOWNEREDGE %u %u %u %u %u %08x %02x\n",
                     i, phase, j, s->lo, s->hi, s->status, s->mi);
            }
        }

        const struct owner_sample *const s = &r->settled;
        emit(chunk, "ACCU64/1 SIOWNERTAIL %u %u %u %08x %02x %u %u %08x %02x\n",
             i, r->late.lo, r->late.hi, r->late.status, r->late.mi, s->lo, s->hi, s->status, s->mi);
    }
    for (unsigned i = 0; i < owner_count; ++i) {
        const struct owner_trial *const r = &owner_trials[i];
        const struct owner_restore *const s = &r->restore;
        emit(chunk, "ACCU64/1 SIOWNERRESTORE %u %u %u %u %u %u %u %u %u %u\n",
             i, r->delay, s->reference, s->issue[0], s->issue[1],
             s->idle[0], s->idle[1], s->irq[0], s->irq[1], s->ack.hi);
        const struct owner_bank *const bank = &owner_capture->bank[i];
        if (bank->before)
            emit(chunk, "ACCU64/1 SIOWNERBANK %u %u %u %08x %08x %u\n", i,
                 bank->edge.lower, bank->edge.upper, bank->before, bank->after, bank->after_count);
    }
    puc_emit(chunk, emit);
}

__attribute__((cold)) bool accu_si_sp_stage_packet(unsigned mask)
{
    volatile struct si_scratch *const work = uncached_scratch();
    volatile uint8_t *const packet = (void *)work->packet;
    for (unsigned i = 0; i < PACKET_BYTES; ++i)
        packet[i] = controller_packet_byte(i, mask, JOYBUS_READ);
    work->packet[SI_SP_TAG_OFFSET / 4] = SI_SP_ORI(SI_SP_NEW);
    work->packet[SI_SP_TAG_OFFSET / 4 + 1] = 0x03e00008;
    return upload_packet();
}

__attribute__((cold)) uint32_t accu_si_sp_check_packet(volatile const uint32_t *packet, unsigned mask)
{
    volatile struct si_scratch *const work = uncached_scratch();
    uint32_t bad = packet[SI_SP_TAG_OFFSET / 4] != SI_SP_ORI(SI_SP_NEW) ||
                   packet[SI_SP_TAG_OFFSET / 4 + 1] != 0x03e00008;
    for (unsigned i = 0; i < WORDS; ++i)
        work->left[i] = packet[i];
    for (unsigned i = WORDS; i < ZONE_WORDS; ++i)
        work->left[i] = guard_word(0, i);
    work->left[SI_SP_TAG_OFFSET / 4] = 0;
    work->left[SI_SP_TAG_OFFSET / 4 + 1] = 0;
    return bad | check_buttons(work->left, mask, mask, true);
}

__attribute__((cold)) volatile uint8_t *accu_si_claim_eeprom(struct accu_result *result)
{
    if (!claim_si(result))
        return NULL;
    changed_packet = true;
    return (volatile uint8_t *)uncached_scratch()->left;
}

void accu_si_report(unsigned id, const struct accu_result *r, struct text_chunk *chunk, accu_text_line line)
{
    if (r->kind == ACCU_SKIPPED || r->kind == ACCU_PENDING)
        return;
    if (r->kind == ACCU_OBSERVED || accu_has_timing(r)) {
        unsigned count = 0;
        const struct accu_si_poll_window *windows = accu_si_poll_windows(id, &count);
        for (unsigned sample = 0; sample < count; ++sample)
            line(chunk, "ACCU64-SI/1 %u %u %" PRIu32 " %" PRIu32 "\n",
                      id, sample, windows[sample].lower, windows[sample].upper);
    }

    volatile const struct si_visibility_trace *visibility = accu_si_visibility_trace(id);
    if (visibility) {
        line(chunk, "ACCU64/1 SIVIS %u %" PRIu32 " %08" PRIx32 " %" PRIu32 " %" PRId32 " %" PRId32 "\n",
                  id, visibility->connected, visibility->info, visibility->seen,
                  visibility->change_lower, visibility->irq_lower);
        for (unsigned j = 0; j < SI_VIS_SAMPLES; ++j) {
            volatile const struct si_visibility_sample *s = &visibility->samples[j];
            line(chunk, "ACCU64/1 SIVISROW %u %u %" PRId32 " %" PRId32 " %" PRId32 " %" PRId32
                      " %08" PRIx32 " %08" PRIx32 " %08" PRIx32 "\n",
                      id, j, s->word_begin, s->word_end, s->mi_begin, s->mi_end, s->word, s->status, s->mi);
        }
        line(chunk, "ACCU64/1 SIVISCACHE %u %08" PRIx32 " %08" PRIx32 " %08" PRIx32 " %08" PRIx32
                  " %08" PRIx32 " %08" PRIx32 "\n", id, visibility->cached_before[0],
                  visibility->cached_before[1], visibility->cached_after[0], visibility->cached_after[1],
                  visibility->refilled[0], visibility->refilled[1]);
        line(chunk, "ACCU64/1 SIVISWRITE %u %" PRIu32 " %08" PRIx32 " %08" PRIx32 "\n",
                  id, visibility->write_cursor, visibility->write_status, visibility->write_mi);
        line(chunk, "ACCU64/1 SIVISIRQ %u %08" PRIx32 " %08" PRIx32 "\n",
                  id, visibility->irq_status, visibility->irq_mi);
    }

    accu_si_burst_emit(id, chunk, line);
    accu_si_owner_emit(id, chunk, line);
}
