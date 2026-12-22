#include "probe_capture.h"
#include "rdram_fixtures.h"
#include "fault.h"
#include "joybus_short_reply_layout.h"
#include "scratch_code.h"

#include <rdk.h>
#include <stddef.h>

enum {
    DRAM_ADDR = 0, RD64B = 1, WR64B = 4, STATUS = 6,
    SI_BUSY = 3, SI_ERROR = 8, SI_IRQ = 0x1000, MI_SI = 2,
    WORDS = 16, PORTS = 4, SLOT = 8,
    ROWS = 6,
    ACCU_jsr_code_OFFSET = JSR_CODE - ACCU_SCRATCH_BASE, ACCU_jsr_code_BYTES = JSR_CODE_BYTES,
};

enum outcome {
    COMPLETE, NOT_NTSC, SI_OWNED, EXCHANGE_FAILED, NEED_FOUR_PADS, BAD_INFO,
    NEED_SHORT_REPLAY, BAD_READBACK, BAD_TIMING,
};

struct transfer {
    uint32_t address, issue_lo, issue_hi, busy_lo, busy_hi, irq_lo, irq_hi;
    uint32_t pre_status, pre_mi, final_status, final_mi, cursor, ack_status, ack_mi, bad_guards;
    uint32_t packet[WORDS];
};
_Static_assert(offsetof(struct transfer, issue_hi) == JSR_ISSUE_HI &&
               offsetof(struct transfer, busy_lo) == JSR_BUSY_LO &&
               offsetof(struct transfer, busy_hi) == JSR_BUSY_HI &&
               offsetof(struct transfer, irq_lo) == JSR_IRQ_LO &&
               offsetof(struct transfer, irq_hi) == JSR_IRQ_HI &&
               offsetof(struct transfer, final_status) == JSR_FINAL_STATUS &&
               offsetof(struct transfer, final_mi) == JSR_FINAL_MI,
               "Joybus poll report layout");
ACCU_SCRATCH_CHECK(jsr_code, JSR_CODE_BYTES, 32);
ACCU_SCRATCH_BEFORE(vi_setup_scanout, jsr_code);
ACCU_SCRATCH_BEFORE(jsr_code, probe_packet);
extern const uint32_t jsr_image[JSR_CODE_BYTES / 4];
typedef void (*jsr_poll_fn)(struct transfer *, unsigned, uint32_t);

struct joybus_short_reply_report {
    uint32_t magic, version, ready, outcome, connected, unsupported, operations, tv;
    struct transfer rows[ROWS];
};
#define report (*(struct joybus_short_reply_report *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof report <= ACCU_probe_packet_BYTES, "Probe packet scratch capacity");

_Static_assert(sizeof report == 776, "USB packet size");
static volatile uint32_t *const si = (void *)0xa4800000;
static volatile const uint32_t *const mi = (void *)0xa4300008;
static uint32_t saved_dram;
#define arena (*(uint32_t (*)[3 * WORDS])ACCU_SCRATCH(vi_setup_scanout))
_Static_assert(sizeof arena <= ACCU_vi_setup_scanout_BYTES, "SI scratch capacity");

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

static bool check_info(void)
{
    uint32_t expected[WORDS];
    stage_packet(expected, 0);
    if (memcmp(report.rows[0].packet, expected, sizeof expected))
        return false;
    const uint32_t *info = report.rows[1].packet;
    for (unsigned port = 0; port < PORTS; ++port) {
        if (report.connected & (1u << port))
            expected[2 * port + 1] = (info[2 * port + 1] & 0xffffff00u) | 0xff;
        else
            expected[2 * port] |= 0x8000;
    }
    expected[WORDS - 1] = 0;
    return !memcmp(info, expected, sizeof expected);
}

/* An abbreviated reply should leave evidence of its length in the receive area.
 * Inspect the bytes beyond the returned data as well as the reply itself. */
static enum outcome check_reads(void)
{
    static const uint32_t replies[][PORTS] = {
        {0x00000321, 0x00000732, 0x00000b43, 0x00000f54},
        {0x00001231, 0x00001742, 0x00001b53, 0x00001f64},
        {0x000021a1, 0x000026b2, 0x00002bc3, 0x00002ed4},
    };
    static const unsigned masks[][3] = {{0, 4, 7}, {0, 4, 15}, {0, 4, 15}, {0, 12, 15}};
    /* Direct SC64 reference Count bands for the measured short READ. */
    static const unsigned timing[][2] = {{63624, 63680}, {66143, 66215}, {58498, 58558}, {61041, 61118}};
    uint32_t command[WORDS];
    stage_packet(command, 1);
    if (memcmp(report.rows[2].packet, command, sizeof command))
        return BAD_READBACK;

    bool short_reply = false;
    for (unsigned visit = 0; visit < 3; ++visit) {
        const uint32_t *actual = report.rows[3 + visit].packet;
        for (unsigned port = 0; port < PORTS; ++port) {
            const uint32_t frame = actual[2 * port];
            if (frame != command[2 * port] && frame != (command[2 * port] | 0x4000))
                return BAD_READBACK;
            short_reply |= (frame & 0x4000) != 0;
        }

        if (memcmp(actual + 2 * PORTS, command + 2 * PORTS, (WORDS - 2 * PORTS - 1) * 4) ||
            actual[WORDS - 1])
            return BAD_READBACK;
    }
    if (!short_reply)
        return NEED_SHORT_REPLAY;

    for (unsigned arm = 0; arm < sizeof masks / sizeof *masks; ++arm) {
        uint32_t expected[WORDS];
        memcpy(expected, command, sizeof expected);
        expected[WORDS - 1] = 0;
        bool match = true;
        for (unsigned visit = 0; visit < 3 && match; ++visit) {
            for (unsigned port = 0; port < PORTS; ++port) {
                const bool short_port = masks[arm][visit] & (1u << port);
                uint32_t reply = replies[visit][port];
                if (arm >= 2 && visit == 1 && port == 3)
                    reply = 0x00001f54;
                expected[2 * port] = command[2 * port] | (short_port ? 0x4000 : 0);
                expected[2 * port + 1] = short_port
                    ? (reply & 0xffffff00u) | (expected[2 * port + 1] & 0xff) : reply;
            }
            match = !memcmp(expected, report.rows[3 + visit].packet, sizeof expected);
        }

        if (match) {
            const struct transfer *measured = &report.rows[arm >= 2 ? 4 : 5];
            const int32_t earliest = (int32_t)measured->irq_lo - (int32_t)measured->issue_hi;
            return accu_timing_overlaps(earliest, measured->irq_hi, timing[arm][0], timing[arm][1]) ?
                   COMPLETE : BAD_TIMING;
        }
    }
    return BAD_READBACK;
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
    ((jsr_poll_fn)(uintptr_t)JSR_CODE)(r, op * sizeof(uint32_t), r->address);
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
    if (!check_info())
        return BAD_INFO;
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
    return check_reads();
}

static void restore_si(void)
{
    const uint32_t begin = TICKS_READ();
    while ((si[STATUS] & SI_BUSY) && TICKS_READ() - begin < JSR_WINDOW) {}
    if (!(si[STATUS] & SI_BUSY)) {
        si[STATUS] = 0;
        si[DRAM_ADDR] = saved_dram;
        fence();
    }
}

static void test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if ((si[STATUS] & (SI_BUSY | SI_IRQ)) || (*mi & MI_SI)) {
        accu_exact(result, SI_OWNED, COMPLETE);
        return;
    }
    saved_dram = si[DRAM_ADDR];
    accu_on_cleanup(restore_si);

    C0_WRITE_STATUS(C0_STATUS() & ~1u);

    memset(&report, 0, sizeof report);
    report.magic = 0x4a535231;
    report.version = 1;
    report.tv = get_tv_type();
    accu_install_code(ACCU_SCRATCH(jsr_code), jsr_image, sizeof jsr_image);
    const uint32_t inherited_error = si[STATUS] & SI_ERROR;
    const unsigned outcome = run(UncachedAddr(arena + WORDS));
    report.outcome = outcome;
    report.ready = 1;

    accu_probe_capture(ACCU_JOYBUS_SHORT_REPLY, &report, sizeof report);
    unsigned failed = 0;
    for (unsigned i = 0; i < report.operations; ++i) {
        const struct transfer *row = &report.rows[i];
        const uint32_t checked_status = SI_BUSY | SI_ERROR | SI_IRQ;
        failed |= row->bad_guards || (row->address & 63) || row->cursor != row->address + 56 ||
                  row->issue_lo || !row->issue_hi || row->issue_hi >= 1000 ||
                  !row->busy_hi || row->busy_lo > row->busy_hi || row->busy_hi >= 141000 ||
                  !row->irq_hi || row->irq_lo > row->irq_hi || row->irq_hi >= 141000 || (row->pre_mi & MI_SI) ||
                  (row->pre_status & checked_status) != inherited_error ||
                  (row->final_status & checked_status) != (SI_IRQ | inherited_error) ||
                  !(row->final_mi & MI_SI) || (row->ack_mi & MI_SI) ||
                  (row->ack_status & checked_status) != inherited_error;
    }

    if (!failed && (outcome == NEED_FOUR_PADS || outcome == NEED_SHORT_REPLAY))
        accu_skip(result, ACCU_SKIP_TARGETED);
    else
        accu_exact_scored(result, outcome | (failed << 8), BAD_TIMING);
}

ACCU_TEST_TABLE(accu_joybus_short_reply_tests) = {
    ACCU_ON_DEMAND(ACCU_JOYBUS_SHORT_REPLY, "si.joybus-short-reply", test, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI),
    {0},
};
