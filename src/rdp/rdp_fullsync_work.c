#include "probe_capture.h"
#include "probe_devices.h"
#include "rdp_fullsync_work_layout.h"
#include "rdp_test.h"
#include "rdp_vi.h"
#include "scratch_code.h"
#include "test_policy.h"

#include <rdk.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

enum {
    ID = 4015, MAGIC = 0x46535731, /* FSW1 */
    SCOPED = 1, DEADLINES = 2, ORDERS = 2, ROWS = DEADLINES * ORDERS * FSW_ARMS,
    LIST = 0x1b4000, SURFACE = 0x1b5000, WIDTH = 96, HEIGHT = 34, RECT_ROWS = 32,
    RECTANGLES = 20, PAINT = 0x07c107c1, CLEAR = 0x00010001, GUARD = 0x518ecb6d,
    WORDS = WIDTH * HEIGHT / 2, END = LIST + (5 + RECTANGLES + 1) * 8,
    QUIET_COUNT = FSW_GROUPS * FSW_ROUNDS * 31 / 2 + 17,
    SETUP = 1, PHASE = 2, WORK = 4, EDGE = 8, IRQ = 16, RENDER = 32, RESTORE = 64,
    CAUSE_IP2 = 0x400, STATUS_ENTRY = 0x403,
};

struct live {
    uint32_t arm, age, end, abort_pc;
    uint32_t beam_pre, beam, anchor_lo, anchor_hi, offer_lo, offer_hi;
    uint32_t raw_last_lo, raw_last_hi, raw_first_lo, raw_first_hi, raw_mi, raw_after;
    uint32_t open_mi, open, close, sum, progress[FSW_GROUPS];
    uint32_t entry, cause, status, epc, irq_step, irq_mi_lo, irq_mi, irq_mi_hi;
    uint32_t ack_lo, ack_hi, ack_mi, eret, resume, resume_step, entries, error;
    uint32_t open_mi_lo, open_mi_hi, close_mi_lo, close_mi, close_mi_hi, close_cause;
    uint32_t reserved[2];
};

struct row {
    uint32_t order, deadline, flags, ri_before, ri_after, settled_beam;
    uint32_t dpc_start, dpc_end, current, dpc_status, final_mi, after_ack, surface_errors, data_errors;
    struct live time;
};

struct packet {
    uint32_t magic, version, expected, count, stride, flags, elapsed, scope;
    uint32_t runner, handler, offer, work, close, list, end, surface, data;
    uint32_t vector_before[2], vector_after[2], mask_before, mask_after, status_before, status_after;
    uint32_t vi_control, h_start, v_start;
    struct row rows[ROWS];
};

static volatile uint32_t *const vi = (void *)0xa4400000u;
static volatile uint32_t *const mask = (void *)0xa430000cu;
static volatile uint32_t *const vector = (void *)0x80000180u;
static volatile const uint32_t *const ai = (void *)0xa4500000u;
static volatile const uint32_t *const ri = (void *)0xa4700010u;
static volatile const uint32_t *const pi = (void *)0xa4600010u;
static volatile const uint32_t *const si = (void *)0xa4800018u;

extern const uint32_t accu_fsw_runner[], accu_fsw_runner_end[], accu_fsw_handler[], accu_fsw_handler_end[];
extern const uint32_t accu_fsw_offer[], accu_fsw_work[], accu_fsw_close[], accu_fsw_abort[];

#define LIVE (*(struct live *)VHC_LIVE)
#define PACKET (*(struct packet *)ACCU_SCRATCH(probe_packet))
#define RUNNER_PC(label) (VHC_RUNNER + 4 * ((label) - accu_fsw_runner))

_Static_assert(sizeof(LIVE) == FSW_LIVE_BYTES && offsetof(struct live, progress) == FSW_PROGRESS &&
               offsetof(struct live, entry) == FSW_IRQ_ENTRY && offsetof(struct live, error) == FSW_ERROR &&
               offsetof(struct live, close_cause) == FSW_CLOSE_CAUSE && sizeof(struct row) == 248 &&
               offsetof(struct packet, rows) == 112 && sizeof PACKET <= ACCU_probe_packet_BYTES,
               "FullSync work packet and assembly agree");
_Static_assert((FSW_DATA & 0x1fff) + FSW_LINES * 16 < (VHC_LIVE & 0x1fff) &&
               VHC_LIVE + sizeof LIVE < (LIST | 0x80000000) &&
               END < SURFACE - 16 && (SURFACE | 0x80000000) + WORDS * 4 + 16 <
               ACCU_SCRATCH_BASE + ACCU_PROBE_PACKET_OFFSET, "FullSync work disjoint scratch");

#include "vi/vi_irq_vector.inc"

static void restore(void)
{
    if (!saved.armed)
        return;
    restore_cpu();
    accu_rdp_restore();
    accu_probe_restore_video();
}

static bool quiet_peers(void)
{
    return (*sp_status & 0xd) == 1 && !ai[1] && !(ai[3] & 0xc0000000u) && !((*pi | *si) & 3);
}

static bool configure_video(void)
{
    static const uint32_t config[] = {
        0x13016, 0, 320, 1023, 0, 0x03e52239, 525, 3093,
        0x0c150c15, 0, 0x03ff0000, 0x000e0204, 512, 1024,
    };
    accu_vi_stop_scanout();
    for (unsigned i = 1; i < sizeof config / sizeof *config; ++i)
        if (i != 4)
            vi[i] = config[i];
    return accu_vi_start_scanout(config[0], config[9], config[10]);
}

static void seed_scene(void)
{
    const uint32_t prefix[] = {
        0xe7000000, 0,
        0xff100000 | (WIDTH - 1), SURFACE,
        0xed000000, (WIDTH << 14) | (HEIGHT << 2),
        0xef300000, 0,
        0xf7000000, PAINT,
    };
    uint32_t *const list = (void *)(LIST | 0x80000000);
    memcpy(list, prefix, sizeof prefix);
    unsigned word = sizeof prefix / sizeof *prefix;
    for (unsigned i = 0; i < RECTANGLES; ++i) {
        list[word++] = 0xf6000000 | ((WIDTH - 1) << 14) | (RECT_ROWS << 2);
        list[word++] = 4; /* Leave a clear row above and below. */
    }
    list[word++] = 0xe9000000;
    list[word] = 0;
    data_cache_hit_writeback(list, END - LIST);

    uint32_t *const pixels = (void *)(SURFACE | 0x80000000);
    data_cache_hit_writeback_invalidate(pixels - 4, WORDS * 4 + 32);
    volatile uint32_t *const surface = UncachedAddr(pixels);
    for (unsigned i = 0; i < WORDS; ++i)
        surface[i] = CLEAR;
    for (unsigned i = 0; i < 4; ++i) {
        surface[-4 + (int)i] = GUARD;
        surface[WORDS + i] = GUARD;
    }
}

static unsigned surface_errors(void)
{
    const volatile uint32_t *const surface = (void *)(SURFACE | 0xa0000000);
    unsigned errors = 0;
    for (unsigned y = 0; y < HEIGHT; ++y)
        for (unsigned x = 0; x < WIDTH / 2; ++x)
            errors += surface[y * (WIDTH / 2) + x] != (y && y <= RECT_ROWS ? PAINT : CLEAR);
    const volatile uint32_t *const before = (void *)((SURFACE - 16) | 0xa0000000);
    for (unsigned i = 0; i < 4; ++i)
        errors += before[i] != GUARD || surface[WORDS + i] != GUARD;
    return errors;
}

static uint32_t data_word(unsigned index)
{
    return index % 4 ? GUARD : 0x315u + index / 4;
}

static unsigned data_errors(void)
{
    const volatile uint32_t *const data = UncachedAddr((const uint32_t *)FSW_DATA);
    unsigned errors = 0;
    for (unsigned i = 0; i < FSW_LINES * 4; ++i)
        errors += data[i] != data_word(i);
    return errors;
}

static bool between(uint32_t first, uint32_t cut, uint32_t last)
{
    return cut - first <= last - first;
}

static bool raw_edge(const struct live *t, uint32_t end)
{
    /* The transition is after the start of the last clear sample and
       no later than the return of the first positive sample. */
    return (t->raw_mi & FSW_DP) &&
           between(t->offer_lo, t->raw_last_lo, end) &&
           between(t->raw_last_lo, t->raw_last_hi, t->raw_first_lo) &&
           between(t->raw_last_hi, t->raw_first_lo, t->raw_first_hi) &&
           between(t->raw_first_lo, t->raw_first_hi, end);
}

static unsigned check(const struct row *r, const struct packet *p)
{
    const struct live *const t = &r->time;
    if (t->error == 1)
        return PHASE;
    if (t->error)
        return EDGE | IRQ;
    unsigned flags = 0;
    if (t->anchor_hi - t->anchor_lo > 128 ||
        (t->beam_pre & 0x3fe) != FSW_ANCHOR - 2 || (t->beam & 0x3fe) != FSW_ANCHOR ||
        (t->beam_pre & 1) != (t->beam & 1) ||
        t->offer_lo - t->anchor_hi - t->age > 64 || t->offer_hi - t->offer_lo > 128 ||
        t->open - t->anchor_hi - FSW_WORK_AGE > 128 || !(r->ri_before & r->ri_after & 0x20000u))
        flags |= PHASE;
    const uint32_t elapsed = t->close - t->open;
    if (!elapsed || elapsed > FSW_WAIT_LIMIT || r->data_errors ||
        t->sum != FSW_GROUPS * FSW_ROUNDS * (FSW_LINES * 0x315u + 28u))
        flags |= WORK;
    uint32_t prior = t->open;
    for (unsigned i = 0; i < FSW_GROUPS; ++i) {
        if (!between(prior, t->progress[i], t->close) || t->progress[i] == prior)
            flags |= WORK;
        prior = t->progress[i];
    }
    const bool held = t->arm >= FSW_HELD;
    if ((t->open_mi & FSW_DP) || !!(t->close_mi & FSW_DP) != held ||
        !!(t->close_cause & CAUSE_IP2) != held ||
        !!(r->final_mi & FSW_DP) != held || (r->after_ack & FSW_DP))
        flags |= EDGE;
    if (t->arm == FSW_DRAINED &&
        (!raw_edge(t, t->open) || (t->raw_after & FSW_DP) ||
         !between(t->raw_first_hi, t->ack_lo, t->ack_hi) ||
         !between(t->ack_lo, t->ack_hi, t->open)))
        flags |= EDGE;
    if (t->arm == FSW_RAW &&
        (!raw_edge(t, t->close) || !between(t->open, t->raw_last_lo, t->close)))
        flags |= EDGE;
    if (t->arm == FSW_DELIVERED) {
        if (t->entries != 1 || !(t->irq_mi & FSW_DP) || (t->ack_mi & FSW_DP) ||
            (t->cause & 0x47c) != CAUSE_IP2 || (t->status & 0xff07) != STATUS_ENTRY ||
            t->epc < p->work || t->epc >= p->close ||
            !between(t->open, t->entry, t->close) ||
            !between(t->entry, t->irq_mi_lo, t->irq_mi_hi) ||
            !between(t->irq_mi_lo, t->irq_mi_hi, t->ack_lo) ||
            !between(t->ack_lo, t->ack_hi, t->eret) ||
            !between(t->eret, t->resume, t->close) ||
            !t->resume_step || t->resume_step > FSW_ROUNDS * FSW_GROUPS ||
            t->resume_step - t->irq_step > 1)
            flags |= IRQ;
    } else if (t->entries || t->resume_step) {
        flags |= IRQ;
    }

    if (r->dpc_start != LIST || r->dpc_end != END || r->current != END ||
        (r->dpc_status & DPC_BUSY) || r->surface_errors)
        flags |= RENDER;
    return flags;
}

static bool measure(struct row *r, const struct packet *p, unsigned arm, uint32_t sr)
{
    static const uint32_t ages[DEADLINES] = {31000, 31744};
    if (!quiet_peers() || (*mi_interrupt & FSW_DP) || (dpc[DPC_STATUS] & DPC_BUSY)) {
        r->flags = SETUP;
        return false;
    }

    seed_scene();
    LIVE = (struct live){
        .arm = arm, .age = arm == FSW_DRAINED ? 256 : ages[r->deadline],
        .end = END, .abort_pc = RUNNER_PC(accu_fsw_abort),
    };
    dpc[DPC_START] = LIST;
    dma_barrier();
    r->ri_before = *ri;
    set_vector(0x08000000 | ((VHC_HANDLER >> 2) & 0x03ffffff), 0x401b4800);
    ((void (*)(struct live *, uint32_t))VHC_RUNNER)(&LIVE, sr);
    set_vector(saved.vector[0], saved.vector[1]);

    /* Keep all endpoint polling and the held-arm ACK out of the work. */
    r->ri_after = *ri;
    r->settled_beam = vi[4];
    r->time = LIVE;
    const uint32_t start = TICKS_READ();
    do {
        r->dpc_end = dpc[DPC_END];
        r->current = dpc[DPC_CURRENT];
        r->dpc_status = dpc[DPC_STATUS];
        r->final_mi = *mi_interrupt;
        if (r->dpc_end == END && r->current == END && !(r->dpc_status & DPC_BUSY) &&
            (arm < FSW_HELD || (r->final_mi & FSW_DP)))
            break;
    } while (TICKS_READ() - start < FSW_WAIT_LIMIT);
    r->dpc_start = dpc[DPC_START];
    *mi_mode = 0x800;
    dma_barrier();
    r->after_ack = *mi_interrupt;
    r->surface_errors = surface_errors();
    r->data_errors = data_errors();
    r->flags = check(r, p);
    return !(r->dpc_status & DPC_BUSY);
}

static const struct live *cohort_arm(const struct packet *p, unsigned first, unsigned arm)
{
    return &p->rows[first + (p->rows[first].order ? FSW_ARMS - 1 - arm : arm)].time;
}

static unsigned check_cohorts(const struct packet *p)
{
    for (unsigned i = 0; i < p->count; i += FSW_ARMS) {
        const struct live *const held = cohort_arm(p, i, FSW_HELD);
        const int32_t held_open = held->open - held->anchor_hi;
        const int32_t held_offer = held->offer_lo - held->anchor_hi;

        for (unsigned arm = 0; arm < FSW_ARMS; ++arm) {
            const struct live *const t = cohort_arm(p, i, arm);
            const int32_t open = t->open - t->anchor_hi;
            const int32_t offer = t->offer_lo - t->anchor_hi;
            if (t->beam != held->beam || open < held_open - 8 || open > held_open + 8 ||
                (arm != FSW_DRAINED && (offer < held_offer - 8 || offer > held_offer + 8)))
                return PHASE;
        }
    }
    return 0;
}

static void score(struct accu_result *result, const struct packet *p)
{
    for (unsigned i = 0; i < p->count; i += FSW_ARMS) {
        const struct live *const drained = cohort_arm(p, i, FSW_DRAINED);
        const struct live *const held = cohort_arm(p, i, FSW_HELD);
        const struct live *const delivered = cohort_arm(p, i, FSW_DELIVERED);
        const struct live *const observer = cohort_arm(p, i, FSW_RAW);
        const int32_t quiet = drained->close - drained->open;
        const int32_t overlap = held->close - held->open;
        const int32_t service = delivered->close - delivered->open;

        /* VR4300 manual §§4.2, 4.6.5, 6.3.3: each quiet round
           issues eight dependent LW/ADDU pairs and seven control
           instructions (31 CPU clocks including the load interlocks).
           The fixed opening and four progress tags add 17 Count. */
        accu_timing_check(result, quiet, QUIET_COUNT - 1, QUIET_COUNT + 1);
        accu_timing_check(result, overlap - quiet, -1, 1);
        /* Allow for interrupted instruction replay and the two MI reads
           and ACK, whose bus timing depends on the delivery aperture. */
        accu_timing_check(result, service - overlap, 24, 112);
        accu_timing_check(result, delivered->eret - delivered->entry, 18, 96);
        /* Check that the independent raw edge intersects the broad
           raster-service band, using interval ends in the correct order. */
        accu_timing_check(result, observer->raw_first_hi - observer->offer_lo, 26000, FSW_WAIT_LIMIT);
        accu_timing_check(result, observer->raw_last_lo - observer->offer_hi, 0, 28000);
    }
}

static void fullsync_work(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    const uint32_t start = TICKS_READ();
    const unsigned scope = accu_test_argument();
    struct packet *const p = &PACKET;
    *p = (struct packet){
        .magic = MAGIC, .version = 2, .scope = scope, .stride = sizeof(struct row),
        .expected = scope ? ROWS : FSW_ARMS,
        .runner = VHC_RUNNER, .handler = VHC_HANDLER, .offer = RUNNER_PC(accu_fsw_offer),
        .work = RUNNER_PC(accu_fsw_work), .close = RUNNER_PC(accu_fsw_close),
        .list = LIST, .end = END, .surface = SURFACE, .data = FSW_DATA,
    };
    if (!quiet_peers() || (*mi_interrupt & FSW_DP) || (dpc[DPC_STATUS] & DPC_BUSY)) {
        p->flags = SETUP;
        goto done;
    }

    saved.status = status_read();
    if (saved.status & 0x40001e) {
        p->flags = SETUP;
        goto done;
    }
    const uint32_t sr = saved.status & ~0xff01u;
    status_write(sr);
    saved.mask = *mask & 0x3f;
    saved.vector[0] = vector[0];
    saved.vector[1] = vector[1];
    __asm__ volatile("mfc0 %0,$14; mfc0 %1,$28; mfc0 %2,$29"
                     : "=r"(saved.epc), "=r"(saved.taglo), "=r"(saved.taghi));
    saved.armed = true;
    accu_on_cleanup(restore_cpu);
    memcpy(p->vector_before, saved.vector, sizeof saved.vector);
    p->mask_before = saved.mask;
    p->status_before = saved.status;

    const size_t runner_bytes = (accu_fsw_runner_end - accu_fsw_runner) * sizeof *accu_fsw_runner;
    const size_t handler_bytes = (accu_fsw_handler_end - accu_fsw_handler) * sizeof *accu_fsw_handler;
    if (runner_bytes > VHC_RUNNER_BYTES || handler_bytes > VHC_I_BYTES ||
        !accu_probe_claim_rdp_video(result)) {
        restore_cpu();
        p->flags = SETUP;
        goto done;
    }
    /* The guard has one cleanup slot. Restore the vector and saved
       CPU state alongside the claimed video and RDP state. */
    accu_on_cleanup(restore);
    if (!configure_video()) {
        p->flags = SETUP;
        goto finish;
    }
    p->vi_control = vi[0];
    p->h_start = vi[9];
    p->v_start = vi[10];
    set_mask(FSW_DP);
    accu_install_code((void *)VHC_RUNNER, accu_fsw_runner, runner_bytes);
    accu_install_code((void *)VHC_HANDLER, accu_fsw_handler, handler_bytes);

    uint32_t *const data = (void *)FSW_DATA;
    for (unsigned i = 0; i < FSW_LINES * 4; ++i)
        data[i] = data_word(i);
    data_cache_hit_writeback(data, FSW_LINES * 16);
    /* All visits use the same leaf, data, beam and workload deadline. */
    for (unsigned i = 0; i < p->expected; ++i) {
        const unsigned cells = DEADLINES * FSW_ARMS, order = i / cells;
        const unsigned index = order ? cells - 1 - i % cells : i;
        struct row *const r = &p->rows[p->count++];
        *r = (struct row){.order = order, .deadline = index / FSW_ARMS};
        const bool complete = measure(r, p, index % FSW_ARMS, sr);
        p->flags |= r->flags;
        if (!complete)
            break;
    }
    if (!p->flags && p->count == p->expected)
        p->flags = check_cohorts(p);

finish:
    restore();
    p->vector_after[0] = vector[0];
    p->vector_after[1] = vector[1];
    p->mask_after = *mask & 0x3f;
    p->status_after = status_read();
    if (memcmp(p->vector_before, p->vector_after, sizeof p->vector_before) ||
        p->mask_before != p->mask_after || p->status_before != p->status_after)
        p->flags |= RESTORE;
done:
    p->elapsed = TICKS_READ() - start;
    accu_probe_capture(ID, p, offsetof(struct packet, rows) + p->count * sizeof(struct row));
    accu_exact(result, p->flags, 0);
    if (!p->flags) {
        accu_exact(result, p->count, p->expected);
        if (p->count == p->expected)
            score(result, p);
    }
}

static const struct accu_parameter_range ranges[] = {{SCOPED, SCOPED, 1, "Reciprocal FullSync deadline sweep"}};
static const struct accu_parameters parameters = {.ranges = ranges, .range_count = 1};
const struct accu_test_meta accu_meta_4015 = {.parameters = &parameters};

ACCU_TEST_TABLE(accu_rdp_fullsync_work_tests) = {
    {ID, "rdp.fullsync-during-cached-work (Count)", fullsync_work,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_4015},
    {0},
};
