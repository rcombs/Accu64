#include <libdragon.h>
#include <stdint.h>
#include <usb.h>

enum {
    MAGIC = 0x42504831, FIELDS = 4352, EARLY_FIELDS = 8, JOYBUS_ROWS = 12,
    MI_SI = 2, MI_VI = 8, VI_LINE = 8, STARTUP_LIMIT = 2400000,
    SI_LIMIT = 240000, VI_WORDS = 14,
};
enum { CONTROL, ORIGIN, WIDTH, INTR, CURRENT, BURST, V_SYNC, H_SYNC,
       LEAP, H_START, V_START, V_BURST, X_SCALE, Y_SCALE };

static volatile uint32_t *const vi = (void *)0xa4400000u;
static volatile const uint32_t *const mi = (void *)0xa4300008u;
static volatile uint32_t *const si = (void *)0xa4800000u;

struct bracket { uint32_t lo, hi; };
struct beam { uint32_t lo, current, mi, hi; };
struct entry {
    uint32_t lo, hi, current, control, intr, vsync, hsync, burst, leap, mi, cp0_status, metadata;
};
struct write {
    struct bracket count;
    uint32_t value;
};
struct transaction {
    uint32_t command, planned_field, done, response;
    struct beam before, after;
    struct bracket wr_issue, wr_irq, rd_issue, rd_irq;
    uint32_t wr_status, rd_status, wr_ack, rd_ack, rx;
};
extern const struct entry boot_phase_elf;

static _Alignas(64) uint16_t framebuffer[320 * 240];
static _Alignas(64) uint8_t pif_page[64];
static _Alignas(16) struct {
    uint32_t magic, version, ready, failure, tv, fields, transactions, irq_line;
    struct entry elf, main;
    struct write writes[VI_WORDS];
    struct beam before_enable, after_enable, first_step_before, first_step_after;
    struct beam first_wrap_before, first_wrap_after, first_raw_before, first_raw_after;
    struct bracket delivery_enable;
    struct beam serviced[EARLY_FIELDS];
    struct bracket tail_wrap;
    struct transaction joy[JOYBUS_ROWS];
    uint32_t service_count[FIELDS];
} report;

static const unsigned poll_fields[JOYBUS_ROWS] = {0, 3, 4, 5, 6, 7, 64, 256, 1024, 2048, 4096, 4336};
static volatile unsigned handled;

static void sync(void)
{
    __asm__ volatile("sync" ::: "memory");
}

static struct beam sample(void)
{
    struct beam s;
    s.lo = TICKS_READ();
    s.current = vi[CURRENT];
    s.mi = *mi;
    s.hi = TICKS_READ();
    return s;
}

static void vi_callback(void)
{
    const uint32_t count = TICKS_READ();
    const unsigned i = handled;
    if (i < FIELDS) {
        report.service_count[i] = count;
        if (i < EARLY_FIELDS) {
            report.serviced[i] = (struct beam){count, vi[CURRENT], *mi, TICKS_READ()};
        }
        handled = i + 1;
    }
}

static struct entry snapshot(void)
{
    struct entry s;
    s.lo = TICKS_READ();
    s.current = vi[CURRENT];
    s.control = vi[CONTROL];
    s.intr = vi[INTR];
    s.vsync = vi[V_SYNC];
    s.hsync = vi[H_SYNC];
    s.burst = vi[BURST];
    s.leap = vi[LEAP];
    s.mi = *mi;
    __asm__ volatile("mfc0 %0, $12" : "=r"(s.cp0_status));
    s.metadata = *(volatile const uint32_t *)0xa4000008;
    s.hi = TICKS_READ();
    return s;
}

static void write_vi(unsigned reg, uint32_t value)
{
    struct write *const w = &report.writes[reg];
    w->value = value;
    w->count.lo = TICKS_READ();
    vi[reg] = value;
    sync();
    w->count.hi = TICKS_READ();
}

static bool wrapped(struct beam before, struct beam after)
{
    return (before.current & 0x3fe) >= 516 && (after.current & 0x3fe) <= 4;
}

static bool watch_start(void)
{
    struct beam prev = sample();
    bool step = false, wrap = false, raw = false;
    const uint32_t begin = prev.lo;
    do {
        const struct beam now = sample();
        if (!step && ((prev.current ^ now.current) & 0x3fe)) {
            report.first_step_before = prev;
            report.first_step_after = now;
            step = true;
        }
        if (!wrap && wrapped(prev, now)) {
            report.first_wrap_before = prev;
            report.first_wrap_after = now;
            wrap = true;
        }
        if (!raw && (now.mi & MI_VI)) {
            report.first_raw_before = prev;
            report.first_raw_after = now;
            report.delivery_enable.lo = TICKS_READ();
            enable_interrupts();
            report.delivery_enable.hi = TICKS_READ();
            raw = true;
        }
        if (step && wrap && raw)
            return true;
        prev = now;
    } while (prev.hi - begin < STARTUP_LIMIT);
    if (!raw)
        enable_interrupts();
    return false;
}

static bool si_transfer(unsigned reg, struct bracket *issue, struct bracket *irq,
                        uint32_t *status, uint32_t *ack)
{
    if ((si[6] & 3) || (*mi & MI_SI))
        return false;
    si[0] = PhysicalAddr(pif_page);
    sync();
    issue->lo = TICKS_READ();
    si[reg] = 0x1fc007c0;
    sync();
    issue->hi = TICKS_READ();
    irq->lo = issue->lo;
    for (;;) {
        const uint32_t lo = TICKS_READ();
        if (*mi & MI_SI) {
            irq->hi = TICKS_READ();
            break;
        }
        if (lo - issue->lo >= SI_LIMIT)
            return false;
        irq->lo = lo;
    }
    *status = si[6];
    si[6] = 0;
    sync();
    *ack = *mi;
    return !(*ack & MI_SI);
}

static bool joybus(unsigned index)
{
    const uint32_t command = index ? 1 : 0xff;
    volatile uint8_t *const p = UncachedAddr(pif_page);
    for (unsigned i = 0; i < 64; ++i)
        p[i] = 0;
    p[0] = 1;
    p[1] = index ? 4 : 3;
    p[2] = command;
    p[index ? 7 : 6] = 0xfe;
    p[63] = 1;
    sync();
    struct transaction *const t = &report.joy[index];
    t->command = command;
    t->planned_field = poll_fields[index];
    t->before = sample();
    t->done = si_transfer(4, &t->wr_issue, &t->wr_irq, &t->wr_status, &t->wr_ack);
    if (t->done)
        t->done = 1 + si_transfer(1, &t->rd_issue, &t->rd_irq, &t->rd_status, &t->rd_ack);
    t->after = sample();
    t->rx = p[1];
    t->response = (p[3] << 24u) | (p[4] << 16u) | (p[5] << 8u) | p[6];
    ++report.transactions;
    return t->done == 2;
}

static bool wait_field(unsigned field)
{
    const uint32_t start = TICKS_READ();
    // The largest gap in the sparse Joybus schedule is less than 35 seconds.
    while (handled < field)
        if (TICKS_READ() - start >= 1800000000u)
            return false;
    return true;
}

static void measure(void)
{
    // Deliberately keep the same progressive NTSC geometry throughout.
    const uint32_t mode[VI_WORDS] = {
        0x13016, PhysicalAddr(framebuffer), 320, VI_LINE, 0, 0x03e52239,
        525, 3093, 0x0c150c15, 0x006c02ec, 0x002501ff, 0x000e0204, 0x200, 0x400,
    };
    data_cache_hit_writeback(framebuffer, sizeof framebuffer);
    disable_interrupts();
    set_SI_interrupt(0);
    register_VI_handler(vi_callback);
    for (unsigned r = 1; r < VI_WORDS; ++r)
        if (r != CURRENT && r != INTR)
            write_vi(r, mode[r]);
    write_vi(CURRENT, 0);
    struct write *const irq_write = &report.writes[INTR];
    irq_write->value = VI_LINE;
    irq_write->count.lo = TICKS_READ();
    set_VI_interrupt(1, VI_LINE);
    irq_write->count.hi = TICKS_READ();
    report.before_enable = sample();
    write_vi(CONTROL, mode[CONTROL]);
    report.after_enable = sample();

    if (!watch_start()) {
        report.failure |= 1;
        return;
    }
    for (unsigned i = 0; i < JOYBUS_ROWS; ++i) {
        if (i && !wait_field(poll_fields[i])) {
            report.failure |= 2;
            return;
        }
        if (!joybus(i))
            report.failure |= 4;
    }
    if (!wait_field(FIELDS)) {
        report.failure |= 8;
        return;
    }
    struct beam prev = sample();
    const uint32_t begin = prev.lo;
    do {
        const struct beam now = sample();
        if (wrapped(prev, now)) {
            report.tail_wrap = (struct bracket){prev.lo, now.hi};
            break;
        }
        prev = now;
    } while (prev.hi - begin < STARTUP_LIMIT);
    if (!report.tail_wrap.hi)
        report.failure |= 16;
}

int main(void)
{
    report.main = snapshot();
    report.elf = *(const struct entry *)UncachedAddr(&boot_phase_elf);
    report.magic = MAGIC;
    report.version = 1;
    report.tv = get_tv_type();
    report.irq_line = VI_LINE;
    if (report.tv == TV_NTSC)
        measure();
    else
        report.failure = 32;
    set_VI_interrupt(0, VI_LINE);
    unregister_VI_handler(vi_callback);
    report.fields = handled;
    report.ready = 1;
    data_cache_hit_writeback(&report, sizeof report);
    if (usb_initialize())
        usb_write(DATATYPE_RAWBINARY, &report, sizeof report);
    for (;;) {}
}
