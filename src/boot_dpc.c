#include "boot_probe.h"
#include "rdp_test.h"
#include "boot_dpc_packet.h"

#include <libdragon.h>

static volatile uint32_t *const imem = (void *)0xa4001000;
static volatile uint32_t *const pc = (void *)0xa4080000;

enum { DPC_ACTIVE = 0x747, RSP_BREAK = 3, RSP_STATE_MASK = 0x6f };
enum { BAD_SETUP = 1, BAD_START = 2, BAD_CURSOR = 4, BAD_IRQ = 8, BAD_RSP = 16, BAD_DRAIN = 32 };
enum { START_ADDRESS = 0xc80000, CONTROL_ADDRESS = 0x1a0000 };

static struct dpc_entry_packet packets[3] ACCU_BOOT_PACKET;

void accu_dpc_start_once(volatile struct dpc_entry_packet *report);

static uint32_t check(const volatile struct dpc_entry_packet *report)
{
    if (report->outcome)
        return BAD_SETUP;
    const uint32_t want = report->opcode ? START_VALID : 0;
    const volatile struct dpc_entry_sample *const before = &report->before;
    const volatile struct dpc_entry_sample *const samples[] = {&report->at_break, &report->settled};
    uint32_t failed = before->start == CONTROL_ADDRESS && before->end == CONTROL_ADDRESS &&
                      before->current == CONTROL_ADDRESS ? 0 : BAD_SETUP;
    for (unsigned i = 0; i < sizeof samples / sizeof *samples; ++i) {
        const volatile struct dpc_entry_sample *const s = samples[i];
        if ((s->status & DPC_ACTIVE) != want || s->start != (want ? START_ADDRESS : before->start))
            failed |= BAD_START;
        if (s->end != before->end || s->current != before->current)
            failed |= BAD_CURSOR;
        if ((s->mi ^ before->mi) & 0x21)
            failed |= BAD_IRQ;
        if ((s->sp_status & RSP_STATE_MASK) != RSP_BREAK || s->sp_pc != 0xc)
            failed |= BAD_RSP;
    }
    if (report->settled.count_lo - report->at_break.count_hi < DPC_ENTRY_SETTLE)
        failed |= BAD_SETUP;
    return failed;
}

static bool complete_empty_range(uint32_t address)
{
    dpc[DPC_END] = address;
    __asm__ volatile("sync" ::: "memory");
    const uint32_t then = TICKS_READ();
    do {
        if (!(dpc[DPC_STATUS] & DPC_ACTIVE) && dpc[DPC_CURRENT] == address)
            return true;
    } while (TICKS_READ() - then < TICKS_FROM_MS(10));
    return false;
}

static bool prepare_range(void)
{
    if (dpc[DPC_STATUS] & DPC_ACTIVE)
        return false;
    dpc[DPC_START] = CONTROL_ADDRESS;
    __asm__ volatile("sync" ::: "memory");
    return complete_empty_range(CONTROL_ADDRESS);
}

static bool release_start(void)
{
    if (dpc[DPC_STATUS] & START_VALID)
        return complete_empty_range(dpc[DPC_START]);
    return !(dpc[DPC_STATUS] & DPC_ACTIVE);
}

static void restore_rsp(const uint32_t code[3], uint32_t saved_pc, uint32_t saved_sp)
{
    *sp_status = 2 | 4;
    for (unsigned i = 0; i < 3; ++i) {
        imem[i] = code[i];
    }
    *pc = saved_pc;
    *sp_status = (saved_sp & 0x20 ? 0x40 : 0x20) | (saved_sp & 0x40 ? 0x100 : 0x80);
    __asm__ volatile("sync" ::: "memory");
}

void accu_boot_dpc_capture(void)
{
    static const uint32_t opcodes[] = {0, 0x40814000, 0x44814000};
    static const unsigned ids[] = {ACCU_BOOT_DPC_NOP, ACCU_BOOT_DPC_START, ACCU_BOOT_DPC_ALIAS};
    if ((*sp_status & 0xd) != 1 || dpc[DPC_STATUS] & DPC_ACTIVE) {
        for (unsigned i = 0; i < sizeof ids / sizeof *ids; ++i)
            accu_boot_probe_unavailable(ids[i]);
        return;
    }

    const uint32_t saved_cp0 = C0_STATUS();
    const uint32_t saved_sp = *sp_status, saved_pc = *pc;
    uint32_t saved_code[3];
    C0_WRITE_STATUS(saved_cp0 & ~1u);
    for (unsigned i = 0; i < sizeof saved_code / sizeof *saved_code; ++i)
        saved_code[i] = imem[i];

    bool drained = true;
    for (unsigned i = 0; i < sizeof ids / sizeof *ids; ++i) {
        struct dpc_entry_packet *const cached = &packets[i];
        *cached = (struct dpc_entry_packet){
            .magic = DPC_ENTRY_MAGIC, .version = DPC_ENTRY_VERSION, .opcode = opcodes[i],
        };
        data_cache_hit_writeback_invalidate(cached, sizeof *cached);
        volatile struct dpc_entry_packet *const p = UncachedAddr(cached);
        if (drained && prepare_range()) {
            *sp_status = 2 | 4; /* HALT and clear the previous arm's BROKE. */
            accu_dpc_start_once(p);
            uint32_t failed = check(p);
            drained = release_start();
            if (!drained)
                failed |= BAD_DRAIN;
            accu_boot_probe_record(ids[i], failed, (const void *)p, sizeof *p);
        } else {
            drained = false;
            accu_boot_probe_unavailable(ids[i]);
        }
    }
    restore_rsp(saved_code, saved_pc, saved_sp);
    C0_WRITE_STATUS(saved_cp0);
}
