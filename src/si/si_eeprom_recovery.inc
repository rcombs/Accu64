#include "si_eeprom_recovery_layout.h"
#include "cpu/count_phase.h"
#include <usb.h>

enum {
    EPR_ID = 4168, EPR_MAGIC = 0x45505231, /* EPR1 */
    EPR_CODE_OFFSET = 0x4800, EPR_PLAN_OFFSET = 0x5000, EPR_DMA_OFFSET = 0x5300,
    EPR_BLOCK = 0x30,
};
enum {
    EPR_STATUS_PADDED, EPR_STATUS_PLAIN, EPR_STATUS_UNADDRESSED, EPR_READ_PREDECESSOR, EPR_NO_DOWNLOAD,
};
enum {
    EPR_SHAPES = 3, EPR_PHASES = 6,
    EPR_STATUS_GAP = 32768, EPR_EARLY_STATUS = 512, EPR_LATE_ACK = 768, EPR_FINAL_GAP = 128,
    EPR_SHORT = 384, EPR_ACK_PROBE = 1152, EPR_LONG = 8192,
    EPR_BAD_SETUP = 1, EPR_BAD_BUS = 2, EPR_BAD_PHASE = 4,
    EPR_BAD_REPLY = 8, EPR_BAD_RESTORE = 16, EPR_BAD_TIMING = 32,
};
static const unsigned epr_shapes[] = {EPR_STATUS_PADDED, EPR_STATUS_PLAIN, EPR_STATUS_UNADDRESSED};
static const uint16_t epr_gaps[] = {EPR_SHORT, 768, EPR_ACK_PROBE, 1408, 1536, 1792, 2560, EPR_LONG};
enum {
    EPR_BASE_ARMS = EPR_SHAPES * (sizeof epr_gaps / sizeof epr_gaps[0]),
    EPR_EXTRA_ARMS = 6, EPR_FULL_ROWS = (EPR_BASE_ARMS + EPR_EXTRA_ARMS) * EPR_PHASES,
    EPR_COMPACT_ROWS = EPR_SHAPES * 2 * EPR_PHASES,
};
struct epr_action {
    uint32_t address, direction, gap, ack_wait;
    uint32_t issue[3], issue_hi, irq[2], irq_mi, status, cursor, ack[2], cleared, ack_mi;
};
struct epr_plan {
    uint32_t origin, phase, bank[2], ri_end, completed, si_error, reserved;
    struct epr_action action[EPR_TRANSFERS];
};
struct epr_row {
    uint32_t shape, failed;
    struct epr_plan plan;
    uint32_t packets[EPR_TRANSFERS][WORDS];
};
struct epr_capture {
    uint32_t magic, version, id, profile, count, planned, failed, cart;
    uint32_t source[2], saved_pif[WORDS], restored, si_error;
    struct epr_row rows[EPR_FULL_ROWS];
};
struct epr_buffer { uint32_t words[WORDS], guard[WORDS]; };
#define EPR_PLAN (*(struct epr_plan *)(accu_scratch + EPR_PLAN_OFFSET))
#define EPR_CAPTURE (*(struct epr_capture *)ACCU_SCRATCH(probe_packet))
_Static_assert(offsetof(struct epr_plan, action) == EPR_ACTIONS &&
               offsetof(struct epr_plan, si_error) == EPR_SI_ERROR &&
               offsetof(struct epr_action, ack_mi) == EPR_ACK_MI &&
               sizeof(struct epr_action) == EPR_ACTION_BYTES && sizeof(EPR_PLAN) <= 320 &&
               EPR_CODE_OFFSET + EPR_CODE_BYTES <= EPR_PLAN_OFFSET &&
               EPR_PLAN_OFFSET + 320 <= EPR_DMA_OFFSET &&
               EPR_DMA_OFFSET + EPR_TRANSFERS * sizeof(struct epr_buffer) <= ACCU_PROBE_PACKET_OFFSET &&
               EPR_DMA_OFFSET % 128 == 0 && sizeof(EPR_CAPTURE) <= ACCU_probe_packet_BYTES,
               "EPR1 independent code, sample and DMA placement");

extern const uint32_t epr_image[EPR_CODE_BYTES / 4];

static unsigned epr_header(unsigned shape)
{
    return shape == EPR_STATUS_PLAIN ? 4 : 5;
}

static void epr_packet(volatile uint32_t *words, unsigned shape, bool read)
{
    volatile uint8_t *const b = (void *)words;
    const unsigned header = read ? 4 : epr_header(shape);
    const unsigned skips = shape == EPR_STATUS_UNADDRESSED && !read ? 5 : 4;
    const unsigned tx = read ? 2 : 1, rx = read ? 8 : 3;
    for (unsigned i = 0; i < 64; ++i)
        b[i] = i < skips ? 0 : 0xff;
    b[header] = tx;
    b[header + 1] = rx;
    b[header + 2] = read ? 4 : 0;
    if (read) {
        b[header + 3] = EPR_BLOCK;
        for (unsigned i = 0; i < rx; ++i)
            b[header + 2 + tx + i] = 0;
    }
    b[header + 2 + tx + rx + (shape != EPR_STATUS_PLAIN && !read)] = 0xfe;
    b[63] = 1;
}

static bool epr_baseline(volatile uint32_t *work, bool read, uint32_t error)
{
    epr_packet(work, EPR_STATUS_PADDED, read);
    if (!write_packet(work))
        return false;
    /* The preflight and postflight are untimed. Leave the input and
       reply separate in the scored sequence instead. */
    const uint32_t start = count_now();
    while (count_now() - start < EPR_STATUS_GAP) {}
    start_dma(SI_READ, physical(work), true);
    if (!wait_completion())
        return false;
    acknowledge();
    return (si[SI_STATUS] & (SI_BUSY | SI_INTERRUPT | SI_ERROR)) == error &&
           !(*mi_irq & MI_SI);
}

static bool epr_action_valid(const struct epr_plan *p, unsigned i)
{
    const struct epr_action *const a = &p->action[i];
    const uint32_t open = a->issue[2];
    const uint32_t half = a->issue[1] - a->issue[0] - 1;
    const struct epr_action *const prior = i ? &p->action[i - 1] : NULL;
    const uint32_t origin = !prior ? p->bank[1] : prior->direction ? prior->irq[1] : p->action[i - 2].irq[1];
    const uint32_t delay = open - origin - a->gap;
    const uint32_t hold = a->ack[0] - a->irq[1];
    return a->issue[2] - a->issue[0] == 4 && half <= 1 &&
           accu_count_phase_elapsed(open, p->origin, half) == p->phase &&
           delay <= 96 && a->issue_hi - open <= 96 &&
           a->irq[0] - open <= a->irq[1] - open && a->irq[1] - a->irq[0] <= 96 &&
           a->irq[1] - open < WINDOW_COUNT && (a->irq_mi & MI_SI) &&
           (a->status & 0x101f) == (SI_INTERRUPT | p->si_error) && a->cursor == a->address + 56 &&
           hold - a->ack_wait <= 256 && a->ack[1] - a->ack[0] <= 96 &&
           (a->cleared & 0x101f) == p->si_error && !(a->ack_mi & MI_SI);
}

static bool epr_reply_valid(const uint32_t tx[WORDS], const uint32_t rx[WORDS],
                            unsigned shape, bool read, bool eeprom)
{
    const uint8_t *const out = (const void *)tx, *const in = (const void *)rx;
    const unsigned header = read ? 4 : epr_header(shape);
    const unsigned first = header + (read ? 4 : 3), size = read ? 8 : 3;
    const bool unaddressed = !read && shape == EPR_STATUS_UNADDRESSED;
    const bool answered = eeprom && !unaddressed;
    for (unsigned i = 0; i < 64; ++i) {
        if (i == header + 1 || (answered && i >= first && i < first + size))
            continue;
        if (in[i] != (i == 63 ? 0 : out[i]))
            return false;
    }
    if (in[header + 1] != (size | (!eeprom && !unaddressed ? 0x80u : 0)))
        return false;
    if (!answered)
        return true;
    if (read)
        return !memcmp(in + first, EPR_CAPTURE.source, 8);
    return !in[first] && in[first + 1] == 0x80 && !in[first + 2];
}

static void epr_visit(struct epr_row *r, unsigned phase, unsigned gap, unsigned status_gap, unsigned ack_wait,
                      uint32_t origin, bool eeprom, uint32_t error)
{
    volatile struct epr_buffer *const dma = UncachedAddr(accu_scratch + EPR_DMA_OFFSET);
    struct epr_plan *const p = &EPR_PLAN;
    *p = (struct epr_plan){.origin = origin, .phase = phase, .si_error = error};
    const bool predecessor_read = r->shape == EPR_READ_PREDECESSOR;
    const bool no_download = r->shape == EPR_NO_DOWNLOAD;
    epr_packet(dma[0].words, r->shape, predecessor_read);
    epr_packet(dma[2].words, r->shape, true);
    const unsigned gaps[] = {128, status_gap, gap, EPR_FINAL_GAP};
    for (unsigned i = 0; i < EPR_TRANSFERS; ++i) {
        for (unsigned j = 0; j < WORDS; ++j) {
            if (i & 1)
                dma[i].words[j] = burst_sentinel(j);
            dma[i].guard[j] = guard_word(i, j);
        }
        p->action[i] = (struct epr_action){
            .address = physical(dma[i].words), .direction = (i & 1 ? SI_READ : SI_WRITE) * 4,
            .gap = gaps[i], .ack_wait = i == 1 ? ack_wait : 0,
        };
        if (no_download && i == 1)
            p->action[i].direction = 0;
    }
    fence();
    changed_packet = true;
    ((void (*)(struct epr_plan *))(accu_scratch + EPR_CODE_OFFSET))(p);
    r->plan = *p;
    if (p->completed != EPR_TRANSFERS)
        r->failed |= EPR_BAD_BUS;
    if (p->bank[1] - p->bank[0] > 96 || (p->ri_end & ~0x10000u) != 0x007e3634)
        r->failed |= EPR_BAD_PHASE;
    for (unsigned i = 0; i < EPR_TRANSFERS; ++i) {
        for (unsigned j = 0; j < WORDS; ++j) {
            if (dma[i].guard[j] != guard_word(i, j) ||
                (no_download && i == 1 && dma[i].words[j] != burst_sentinel(j)))
                r->failed |= EPR_BAD_REPLY;
            r->packets[i][j] = dma[i].words[j];
        }
        if (!(no_download && i == 1) && !epr_action_valid(p, i))
            r->failed |= EPR_BAD_BUS;
    }
    if ((!no_download && !epr_reply_valid(r->packets[0], r->packets[1], r->shape, predecessor_read, eeprom)) ||
        !epr_reply_valid(r->packets[2], r->packets[3], r->shape, true, eeprom))
        r->failed |= EPR_BAD_REPLY;
}

static void epr_grade(struct accu_result *result, struct epr_row *r)
{
    const struct epr_action *const prior = &r->plan.action[1];
    const struct epr_action *const write = &r->plan.action[2];
    /* Short pairs end at the RD64B-completion floor. Beyond the
       transition, or without a download, score ordinary WR64B service.
       The bounds include Count sampling and refresh/serial-slot effects. */
    const bool short_pair = prior->direction && write->gap <= 1408;
    const uint32_t low = write->irq[0] - (short_pair ? prior->irq[1] : write->issue_hi);
    const uint32_t high = write->irq[1] - (short_pair ? prior->irq[0] : write->issue[2]);
    const int min = short_pair ? 3760 : 2210;
    const int max = short_pair ? 4010 : 2480;
    accu_timing_check(result, low, min, max);
    accu_timing_check(result, high, min, max);
    if (low < (unsigned)min || high > (unsigned)max)
        r->failed |= EPR_BAD_TIMING;
}

static void epr_finish(struct accu_result *result)
{
    struct epr_capture *const p = &EPR_CAPTURE;
    bool restored = (si[SI_DRAM] == saved_dram) && !!(*mi_mask & MI_SI) == saved_mask &&
                    !(*mi_irq & MI_SI) &&
                    (si[SI_STATUS] & (SI_BUSY | SI_INTERRUPT | SI_ERROR)) == p->si_error;
    for (unsigned i = 0; i < WORDS; ++i)
        restored &= pif_ram[i] == p->saved_pif[i];
    p->restored = restored;
    if (!restored)
        p->failed |= EPR_BAD_RESTORE;
    if (result->kind != ACCU_FAULT && result->kind != ACCU_SKIPPED) {
        accu_exact(result, p->failed, 0);
        if (!p->failed) {
            for (unsigned i = 0; i < p->count; ++i) {
                epr_grade(result, &p->rows[i]);
                p->failed |= p->rows[i].failed;
            }
        }
    }
    accu_probe_capture(EPR_ID, p, offsetof(struct epr_capture, rows) + p->count * sizeof p->rows[0]);
}

static void epr_scope(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || usb_getcart() != CART_SC64) {
        accu_skip(result, ACCU_SKIP_RUNTIME_CONFIG);
        return;
    }
    if (!claim_si(result))
        return;
    accu_probe_save_video();
    accu_on_cleanup(release_si_and_restore_video);
    C0_WRITE_STATUS(C0_STATUS() & ~1u);

    struct epr_capture *const p = &EPR_CAPTURE;
    const unsigned profile = accu_test_argument();
    const unsigned count = profile ? EPR_FULL_ROWS : EPR_COMPACT_ROWS;
    const bool eeprom = profile <= 2;
    memset(p, 0, offsetof(struct epr_capture, rows) + count * sizeof p->rows[0]);
    p->magic = EPR_MAGIC;
    p->version = 2;
    p->id = EPR_ID;
    p->profile = profile;
    p->planned = count;
    p->cart = usb_getcart();
    /* Earlier busy-write tests can leave DMA error set until reset. */
    p->si_error = si[SI_STATUS] & SI_ERROR;
    for (unsigned i = 0; i < WORDS; ++i)
        p->saved_pif[i] = uncached_scratch()->saved[i];
    accu_after_cleanup(epr_finish);

    uint32_t origin;
    if (!accu_guard_rcp_origin(&origin) || !accu_probe_quiet_ntsc_video() || accu_refresh_devices_busy()) {
        p->failed = EPR_BAD_SETUP;
        return;
    }
    volatile uint32_t *const work = uncached_scratch()->packet;
    volatile const uint8_t *const data = (const void *)work;
    changed_packet = true;
    if (!epr_baseline(work, false, p->si_error)) {
        p->failed = EPR_BAD_SETUP;
        return;
    }
    if ((data[6] == 0x83) == eeprom || (data[6] == 3 && !data[8] && data[9] == 0xc0)) {
        accu_skip(result, ACCU_SKIP_RUNTIME_CONFIG);
        return;
    }
    if ((eeprom && (data[6] != 3 || data[8] || data[9] != 0x80 || data[10])) ||
        !epr_baseline(work, true, p->si_error) || data[5] != (eeprom ? 8 : 0x88)) {
        p->failed = EPR_BAD_SETUP;
        return;
    }
    p->source[0] = work[2];
    p->source[1] = work[3];
    accu_install_code(accu_scratch + EPR_CODE_OFFSET, epr_image, EPR_CODE_BYTES);
    for (unsigned i = 0; i < count; ++i) {
        const unsigned cell = profile && !(profile & 1) ? count - 1 - i : i;
        const unsigned arm = cell / EPR_PHASES;
        const unsigned phase = cell % EPR_PHASES;
        unsigned shape, gap, status_gap = EPR_STATUS_GAP, ack_wait = 0;
        if (!profile) {
            shape = epr_shapes[arm / 2];
            gap = arm % 2 ? EPR_LONG : EPR_SHORT;
        } else if (arm < EPR_BASE_ARMS) {
            shape = epr_shapes[arm % EPR_SHAPES];
            gap = epr_gaps[arm / EPR_SHAPES];
        } else {
            /* Repeat the short and long gaps with an early STATUS
               download. Delay the ACK at the matched mid-gap offer. */
            shape = EPR_STATUS_PADDED;
            if (arm == EPR_BASE_ARMS) {
                gap = EPR_ACK_PROBE;
                ack_wait = EPR_LATE_ACK;
            } else if (arm <= EPR_BASE_ARMS + 2) {
                status_gap = EPR_EARLY_STATUS;
                gap = arm == EPR_BASE_ARMS + 1 ? EPR_SHORT : EPR_LONG;
            } else if (arm <= EPR_BASE_ARMS + 4) {
                shape = EPR_READ_PREDECESSOR;
                gap = arm == EPR_BASE_ARMS + 3 ? EPR_SHORT : EPR_LONG;
            } else {
                /* Match the STATUS-WR-to-next-WR dwell of the short
                   padded arm while omitting its STATUS RD64B. */
                shape = EPR_NO_DOWNLOAD;
                gap = eeprom ? 50912 : 49904;
            }
        }
        struct epr_row *const r = &p->rows[p->count++];
        r->shape = shape;
        epr_visit(r, phase, gap, status_gap, ack_wait, origin, eeprom, p->si_error);
        p->failed |= r->failed;
        if (r->plan.completed != EPR_TRANSFERS)
            break;
    }
    if (p->count != p->planned || !epr_baseline(work, true, p->si_error) || data[5] != (eeprom ? 8 : 0x88) ||
        work[2] != p->source[0] || work[3] != p->source[1])
        p->failed |= EPR_BAD_RESTORE;
}

static const struct accu_parameter_range epr_ranges[] = {
    {1, 2, 1, "Full recovery sweep on 4 Kbit EEPROM in reciprocal order"},
    {3, 4, 1, "Full recovery sweep with no EEPROM in reciprocal order"},
};
static const struct accu_parameters epr_parameters = {.ranges = epr_ranges, .range_count = sizeof epr_ranges / sizeof epr_ranges[0]};
const struct accu_test_meta accu_meta_4168 = {.parameters = &epr_parameters};

ACCU_TEST_TABLE(accu_si_eeprom_recovery_tests) = {
    {EPR_ID, "si.eeprom-status-reply-recovery (Count)", epr_scope,
     .flags = ACCU_TEST_RCP_PHASE_ENTRY | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_4168},
    {0},
};
