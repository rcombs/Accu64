#include <libdragon.h>
#include <usb.h>

enum {
    DRAM_ADDR = 0, RD64B = 1, WR64B = 4, STATUS = 6,
    SI_BUSY = 3, SI_IRQ = 0x1000, MI_SI = 2,
    PIF_DMA = 0x1fc007c0u, WINDOW = 140000,
    WORDS = 16, PORTS = 4, SLOT = 8,
    ROWS = 6,
};

enum outcome { COMPLETE, NOT_NTSC, SI_OWNED, EXCHANGE_FAILED, NEED_FOUR_PADS, BAD_INFO };

struct transfer {
    uint32_t address, issue_lo, issue_hi, busy_lo, busy_hi, irq_lo, irq_hi;
    uint32_t pre_status, pre_mi, final_status, final_mi, cursor, ack_status, ack_mi, bad_guards;
    uint32_t packet[WORDS];
};

static _Alignas(16) struct {
    uint32_t magic, version, ready, outcome, connected, unsupported, operations, tv;
    struct transfer rows[ROWS];
} report;

_Static_assert(sizeof report == 776, "USB packet size");
static volatile uint32_t *const si = (void *)0xa4800000;
static volatile const uint32_t *const mi = (void *)0xa4300008;
static _Alignas(64) uint32_t arena[3 * WORDS];

static void fence(void)
{
    __asm__ volatile("sync" ::: "memory");
}

static uint32_t guard(unsigned i)
{
    return 0xb6720000u + i;
}

static void stage_packet(volatile uint32_t *packet, unsigned command)
{
    for (unsigned p = 0; p < PORTS; ++p) {
        packet[2 * p] = 0xff010000u | ((command ? 4u : 3u) << 8) | command;
        packet[2 * p + 1] = 0xadb0b300u | (command ? 0x91u + p : 0xffu);
    }
    packet[8] = 0xfe000000;
    for (unsigned i = 9; i < WORDS - 1; ++i)
        packet[i] = 0;
    packet[WORDS - 1] = 1;
}

static __attribute__((noinline)) bool transfer(unsigned op, volatile uint32_t *packet)
{
    struct transfer *const r = &report.rows[report.operations++];
    for (unsigned i = 0; i < WORDS; ++i) {
        packet[(int)i - WORDS] = guard(i);
        packet[WORDS + i] = guard(WORDS + i);
        if (op == RD64B)
            packet[i] = 0xdee00000u + i;
    }
    r->address = PhysicalAddr(packet);
    r->pre_status = si[STATUS];
    r->pre_mi = *mi;
    if ((r->pre_status & (SI_BUSY | SI_IRQ)) || (r->pre_mi & MI_SI))
        return false;
    si[DRAM_ADDR] = r->address;
    fence();
    const uint32_t start = TICKS_READ();
    si[op] = PIF_DMA;
    fence();
    r->issue_hi = TICKS_READ() - start;
    do {
        const uint32_t begin = TICKS_READ() - start;
        const uint32_t status = si[STATUS];
        const uint32_t pending = *mi;
        const uint32_t end = TICKS_READ() - start;
        if (!r->busy_hi) {
            if (status & SI_BUSY)
                r->busy_lo = begin;
            else
                r->busy_hi = end;
        }
        if (!r->irq_hi) {
            if (pending & MI_SI)
                r->irq_hi = end;
            else
                r->irq_lo = begin;
        }
        if ((pending & MI_SI) && !(status & SI_BUSY)) {
            r->final_status = status;
            r->final_mi = pending;
            break;
        }
    } while (TICKS_READ() - start < WINDOW);
    r->cursor = si[DRAM_ADDR];
    if (!(r->final_mi & MI_SI))
        return false;
    si[STATUS] = 0;
    fence();
    r->ack_status = si[STATUS];
    r->ack_mi = *mi;
    for (unsigned i = 0; i < WORDS; ++i) {
        r->packet[i] = packet[i];
        r->bad_guards += packet[(int)i - WORDS] != guard(i);
        r->bad_guards += packet[WORDS + i] != guard(WORDS + i);
    }
    return !((r->ack_status & (SI_BUSY | SI_IRQ)) || (r->ack_mi & MI_SI));
}

static enum outcome run(volatile uint32_t *packet)
{
    if (report.tv != TV_NTSC)
        return NOT_NTSC;
    if ((si[STATUS] & (SI_BUSY | SI_IRQ)) || (*mi & MI_SI))
        return SI_OWNED;

    stage_packet(packet, 0);
    if (!transfer(WR64B, packet) || !transfer(RD64B, packet))
        return EXCHANGE_FAILED;
    const volatile uint8_t *const info = (const volatile uint8_t *)packet;
    for (unsigned p = 0; p < PORTS; ++p) {
        const volatile uint8_t *const channel = info + p * SLOT;
        if (channel[2] == 0x83)
            continue;
        if (channel[2] != 3)
            return BAD_INFO;
        report.connected |= 1u << p;
        if (channel[4] != 0x05 || channel[5] != 0)
            report.unsupported |= 1u << p;
    }
    if (report.connected != 15 || report.unsupported)
        return NEED_FOUR_PADS;

    /* Give the external width fixture time to arm after startup INFO. */
    const uint32_t ready = TICKS_READ();
    while (TICKS_READ() - ready < 2u * TICKS_PER_SECOND) {}

    /* Upload once so the omitted bytes have live PIF history. */
    stage_packet(packet, 1);
    if (!transfer(WR64B, packet))
        return EXCHANGE_FAILED;
    for (unsigned visit = 0; visit < 3; ++visit)
        if (!transfer(RD64B, packet))
            return EXCHANGE_FAILED;
    return COMPLETE;
}

int main(void)
{
    disable_interrupts();
    report.magic = 0x4a535231;
    report.version = 1;
    report.tv = get_tv_type();
    report.outcome = run(UncachedAddr(arena + WORDS));
    data_cache_hit_writeback(&report, sizeof report);
    report.ready = 1;
    data_cache_hit_writeback(&report, 16);
    if (usb_initialize())
        usb_write(DATATYPE_RAWBINARY, &report, sizeof report);
    for (;;) {}
}
