#include "test_policy.h"
#include "eeprom_timing.h"
#include "rdram_fixtures.h"
#include "report.h"

#include "contention/device_overlap.h"
#include "memory/memory_map.h"
#include "si_visibility.h"

#include <rdk.h>
#include <string.h>
#include <usb.h>

enum {
    SI_DRAM = 0, SI_RD64B = 1, SI_WR64B = 4, SI_STATUS = 6,
    SI_BUSY = 3, SI_INTERRUPT = 0x1000, MI_SI = 2,
    PIF_DMA = 0x1fc007c0, PIF_BYTES = 64, PIF_CART = 4,
    EEPROM_STATUS = 0, EEPROM_READ = 4, EEPROM_WRITE = 5, EEPROM_BUSY = 0x80,
    BLOCK_BYTES = 8, FIRST_BLOCK = 0x30, BLOCKS = 8, PACE_US = 12000,
    PACKET_SHAPES = 2, REPLY_GAPS = 3, SINGLE = 2 * PACKET_SHAPES * REPLY_GAPS,
    TRANSACTION_MS = 8, READY_MS = 40,
    FAILED_IO = 1, FAILED_WRITE = 2, FAILED_DATA = 4, FAILED_RESTORE = 8,
    FAILED_ORIGINAL_READ = 0x100, FAILED_READY_POLL = 0x200, FAILED_VERIFY_READ = 0x300,
    FAILED_STATUS_DMA = 0x10000, FAILED_STATUS_NO_REPLY = 0x20000,
    FAILED_STATUS_REPLY = 0x30000, STATUS_RETRY_ANSWERED = 0x40000,
    STATUS_NO_REPLY = 0x83,
    FIRST_STATUS = 0, LAST_BUSY = 1, FIRST_READY = 2, STATUS_SAMPLES = 3,
    RESTORE_PAGE_BLOCKS = 5, RESTORE_PAGES = 2,
    RESTORE_INLINE_BLOCKS = 2, RESTORE_INLINE_PAGES = (BLOCKS + 2) / RESTORE_INLINE_BLOCKS,
    BULK_BLOCKS = 512 / BLOCK_BYTES, SAVE_BLOCKS = 256, SAVE_PAGE_BLOCKS = 16,
    DIAGNOSTICS_PER_PAGE = 3,
};
enum read_phase {
    READ_BACKUP, READ_RESTORE_BEFORE, READ_RESTORE_AFTER, READ_FINAL, READ_PACED,
    READ_SNAPSHOT, READ_BOUNDARY, READ_WRITEBACK, READ_PREFLIGHT, READ_SINGLE,
};
enum restore_step {
    RESTORE_UNTOUCHED, RESTORE_ALREADY_MATCHED, RESTORE_REWRITTEN,
    RESTORE_BEFORE_READY, RESTORE_BEFORE_READ, RESTORE_WRITE_ACK,
    RESTORE_AFTER_READY, RESTORE_AFTER_READ, RESTORE_MISMATCH,
};
static const uint16_t reply_gaps[REPLY_GAPS] = {0, 8192, 49152};
static volatile uint32_t *const si = (void *)0xa4800000u;

struct bracket { uint32_t lo, hi; };
struct dma {
    struct bracket issue, irq;
    uint32_t status, mi, ack;
};
struct exchange {
    struct dma wr, rd;
    uint32_t response, flags;
    uint16_t gap;
    bool padded, dma_complete;
};
struct status_poll {
    struct exchange transfer;
    uint32_t device;
};
struct readiness {
    struct status_poll samples[STATUS_SAMPLES];
    uint32_t polls, busy_polls;
};
struct single {
    struct exchange write;
    struct readiness ready;
    uint64_t expected, actual;
    bool accepted;
};
struct busy_probe {
    struct exchange write, probe;
    struct status_poll before;
    struct readiness after;
    uint64_t response, payload[2], immediate[2], late[2];
    uint32_t readback[4][3];
    unsigned valid;
    unsigned delay_ms, target;
    bool started, accepted, before_valid, busy, attempted, complete;
};
struct paced {
    struct exchange write[BLOCKS];
    uint32_t wait_end[BLOCKS], elapsed;
    struct status_poll ready;
    uint64_t actual[BLOCKS];
    unsigned valid, busy_boundaries, checked_boundaries;
    unsigned boundary_reply[BLOCKS + 1];
};
struct read_pair {
    uint64_t data[2];
    unsigned flags;
};
struct block_diagnostic {
    struct read_pair read;
    uint64_t sent, expected;
    unsigned block, order, phase, ack;
    bool wrote, has_expected;
};
static const uint64_t read_prefills[] = {UINT64_MAX, UINT64_C(0x0055aa0000aa5500)};
typedef struct block_diagnostic eeprom_detail_records[2 * BULK_BLOCKS];
#define swap_detail (*(eeprom_detail_records *)ACCU_SCRATCH(eeprom_swap_detail))
_Static_assert(sizeof(eeprom_detail_records) <= ACCU_eeprom_swap_detail_BYTES, "EEPROM writeback details fit in scratch");
/* The save backup must survive reuse of the shared trace workspace. */
static struct {
    struct block_diagnostic first, boundary[4];
    uint64_t save[SAVE_BLOCKS];
    unsigned id, capacity, save_count, detail_count, boundary_count;
    bool failed;
} capture __attribute__((section(".accu64_trace_state.eeprom"), aligned(64)));
static unsigned saved_capacity;
static struct {
    unsigned delay_ms;
    bool active, backup, check_backup, detail, alternate;
    enum eeprom_capture_mode mode;
} swap_config;
struct restore_snapshot {
    uint64_t blocks[BLOCKS], guards[2];
    unsigned valid, steps, dirty_before, dirty_after;
    bool idle;
};
struct eeprom_trace {
    struct status_poll initial;
    struct single single[SINGLE];
    struct paced series;
    struct busy_probe busy, control;
    uint64_t original[BLOCKS], guard_before[2];
    struct restore_snapshot first_restore, restore;
    unsigned restore_attempts;
    unsigned test_id, cart, singles, writes, touched, dirty, restore_failed, verified;
    uint32_t failed;
};
static struct eeprom_trace *trace;
static volatile uint8_t *packet;

void accu_eeprom_swap_config(bool backup, bool check_backup, bool detail, unsigned delay_ms, bool alternate,
                            enum eeprom_capture_mode mode)
{
    swap_config.active = true;
    swap_config.backup = backup;
    swap_config.check_backup = check_backup;
    swap_config.detail = detail;
    swap_config.delay_ms = delay_ms;
    swap_config.alternate = alternate;
    swap_config.mode = mode;
    capture.id = 0;
    trace = NULL;
}

static void begin_capture(unsigned id, unsigned capacity)
{
    capture.id = id;
    capture.capacity = capacity;
    capture.detail_count = capture.boundary_count = capture.save_count = 0;
    capture.failed = false;
}

static uint32_t raw_reply(const struct exchange *op)
{
    return (op->flags << 24) | op->response;
}

static uint64_t load_payload(unsigned index)
{
    volatile const uint8_t *const work = packet;
    uint64_t result = 0;
    for (unsigned i = 0; i < BLOCK_BYTES; ++i)
        result = (result << 8) | work[index + i];
    return result;
}

static void build_packet(unsigned opcode, unsigned block, uint64_t value, bool padded)
{
    volatile uint8_t *const work = packet;
    for (unsigned i = 0; i < PIF_BYTES; ++i)
        work[i] = padded ? 0 : 0xff;
    for (unsigned i = 0; i < PIF_CART; ++i)
        work[i] = 0;
    const unsigned tx = opcode == EEPROM_STATUS ? 1 : opcode == EEPROM_READ ? 2 : 10;
    const unsigned rx = opcode == EEPROM_STATUS ? 3 : opcode == EEPROM_READ ? 8 : 1;
    work[PIF_CART] = tx;
    work[PIF_CART + 1] = rx;
    work[PIF_CART + 2] = opcode;

    if (tx >= 2)
        work[PIF_CART + 3] = block;
    if (opcode == EEPROM_WRITE || opcode == EEPROM_READ)
        for (unsigned i = 0; i < BLOCK_BYTES; ++i)
            work[PIF_CART + 4 + i] = value >> (56 - 8 * i);
    /* The padded write begins with FE in the receive slot. Its reply
     * overwrites that byte, while its trailing padding stays zero. */
    work[PIF_CART + 2 + tx + rx - padded] = 0xfe;
    work[PIF_BYTES - 1] = 1;
    dma_barrier();
}

static bool wait_idle(void)
{
    const uint32_t start = TICKS_READ();
    do {
        if (!(si[SI_STATUS] & SI_BUSY))
            return true;
    } while (TICKS_READ() - start < TICKS_FROM_MS(TRANSACTION_MS));
    return false;
}

static bool run_dma(struct dma *out, unsigned direction, uint32_t origin)
{
    if ((si[SI_STATUS] & (SI_BUSY | SI_INTERRUPT)) || (*mi_interrupt & MI_SI))
        return false;
    si[SI_DRAM] = (uintptr_t)packet & 0x007fffffu;
    dma_barrier();
    out->issue.lo = TICKS_READ() - origin;
    si[direction] = PIF_DMA;
    dma_barrier();
    out->issue.hi = TICKS_READ() - origin;
    out->irq.lo = out->issue.lo;
    do {
        const uint32_t before = TICKS_READ() - origin;

        const uint32_t mi = *mi_interrupt;
        if (!out->irq.hi) {
            if (mi & MI_SI) {
                out->irq.hi = TICKS_READ() - origin;
                out->mi = mi;
            } else {
                out->irq.lo = before;
            }
        }

        if (out->irq.hi) {
            out->status = si[SI_STATUS];
            if (!(out->status & SI_BUSY)) {
                si[SI_STATUS] = 0;
                dma_barrier();
                out->ack = *mi_interrupt;
                return (out->status & SI_INTERRUPT) && !(out->ack & MI_SI);
            }
        }
    } while (TICKS_READ() - origin - out->issue.lo < TICKS_FROM_MS(TRANSACTION_MS));
    return false;
}

static bool exchange(unsigned opcode, unsigned block, uint64_t value, uint32_t origin, struct exchange *out)
{
    build_packet(opcode, block, value, out->padded);
    bool complete = run_dma(&out->wr, SI_WR64B, origin);
    if (complete) {
        if (out->gap) {
            const uint32_t anchor = origin + out->wr.irq.hi;
            while (TICKS_READ() - anchor < out->gap) {}
        }
        complete = run_dma(&out->rd, SI_RD64B, origin);
    }

    volatile const uint8_t *const work = packet;
    out->dma_complete = complete;
    out->flags = work[PIF_CART + 1];
    switch (opcode) {
        case EEPROM_STATUS:
            out->response = (uint32_t)work[7] << 16 | (uint32_t)work[8] << 8 | work[9];
            return complete;
        case EEPROM_READ:
            return complete;
        default:
            out->response = work[16];
            return complete;
    }
}

static unsigned device_type(uint32_t response)
{
    const unsigned id = response >> 8;
    return id == 0x80 ? 64 : id == 0xc0 ? 256 : 0;
}

static bool status(uint32_t origin, struct status_poll *poll)
{
    const bool complete = exchange(EEPROM_STATUS, 0, 0, origin, &poll->transfer);
    poll->device = complete && poll->transfer.flags == 3 ? device_type(poll->transfer.response) : 0;
    return poll->device != 0;
}

static bool wait_ready(uint32_t origin, struct readiness *run)
{
    const uint32_t start = TICKS_READ();
    do {
        struct status_poll poll = {0};
        const bool valid = status(origin, &poll);
        if (run && !run->polls++)
            run->samples[FIRST_STATUS] = poll;
        if (!valid)
            return false;
        if (!(poll.transfer.response & EEPROM_BUSY)) {
            if (run)
                run->samples[FIRST_READY] = poll;
            return true;
        }
        if (run) {
            ++run->busy_polls;
            run->samples[LAST_BUSY] = poll;
        }
    } while (TICKS_READ() - start < TICKS_FROM_MS(READY_MS));
    return false;
}

static bool read_pair(unsigned block, struct read_pair *pair)
{
    *pair = (struct read_pair){0};
    for (unsigned i = 0; i < 2; ++i) {
        struct exchange read = {0};
        const bool complete = exchange(EEPROM_READ, block, read_prefills[i], TICKS_READ(), &read);
        pair->flags |= (read.flags << (8 * i)) | ((unsigned)complete << (16 + i));
        pair->data[i] = load_payload(8);
    }
    return pair->flags == (0x30000 | BLOCK_BYTES << 8 | BLOCK_BYTES) && pair->data[0] == pair->data[1];
}

static void capture_failure(const struct block_diagnostic *diag)
{
    if (!capture.failed) {
        capture.first = *diag;
        capture.failed = true;
    }
}

static bool checked_read(unsigned block, uint64_t *value, struct block_diagnostic *diag)
{
    if (!read_pair(block, &diag->read)) {
        capture_failure(diag);
        return false;
    }
    *value = diag->read.data[0];
    return true;
}

static bool write_block(unsigned block, uint64_t value, uint32_t origin, struct exchange *out)
{
    return exchange(EEPROM_WRITE, block, value, origin, out) && out->flags == 1 && out->response == 0;
}

static enum restore_step restore_block(unsigned block, unsigned order, uint64_t original)
{
    uint64_t actual;
    struct exchange wr = {0};
    struct block_diagnostic diag = {
        .block = block, .order = order, .phase = READ_RESTORE_BEFORE,
        .expected = original, .has_expected = true,
    };
    const uint32_t origin = TICKS_READ();
    if (!wait_ready(origin, NULL))
        return RESTORE_BEFORE_READY;
    if (!checked_read(block, &actual, &diag))
        return RESTORE_BEFORE_READ;
    if (actual == original)
        return RESTORE_ALREADY_MATCHED;
    const bool accepted = write_block(block, original, origin, &wr);
    diag.sent = original;
    diag.ack = raw_reply(&wr);
    diag.wrote = wr.wr.issue.hi != 0;
    diag.phase = READ_RESTORE_AFTER;
    if (!accepted) {
        capture_failure(&diag);
        return RESTORE_WRITE_ACK;
    }
    if (!wait_ready(origin, NULL)) {
        capture_failure(&diag);
        return RESTORE_AFTER_READY;
    }
    if (!checked_read(block, &actual, &diag))
        return RESTORE_AFTER_READ;
    if (actual == original)
        return RESTORE_REWRITTEN;
    capture_failure(&diag);
    return RESTORE_MISMATCH;
}

static bool restored(enum restore_step step)
{
    return step == RESTORE_ALREADY_MATCHED || step == RESTORE_REWRITTEN;
}

static bool measure_single(struct eeprom_trace *t, unsigned trial)
{
    struct single *const run = &t->single[trial];
    const unsigned arm = trial < SINGLE / 2 ? trial : SINGLE - 1 - trial;
    run->write.gap = reply_gaps[arm / PACKET_SHAPES];
    run->write.padded = arm % PACKET_SHAPES;
    run->expected = UINT64_C(0x67f4a8315b02cde0);
    if (run->expected == t->original[0])
        run->expected ^= 1;

    const uint32_t origin = TICKS_READ();
    t->touched |= t->dirty |= 1;
    const bool accepted = write_block(FIRST_BLOCK, run->expected, origin, &run->write);
    struct block_diagnostic diag = {
        .block = FIRST_BLOCK, .order = trial, .phase = READ_SINGLE, .sent = run->expected,
        .wrote = run->write.wr.issue.hi != 0, .ack = raw_reply(&run->write),
    };
    if (!accepted) {
        capture_failure(&diag);
        t->failed |= FAILED_WRITE;
        return false;
    }
    run->accepted = true;
    if (!wait_ready(origin, &run->ready) || !checked_read(FIRST_BLOCK, &run->actual, &diag)) {
        capture_failure(&diag);
        t->failed |= FAILED_IO;
        return false;
    }

    if (run->actual != run->expected) {
        capture_failure(&diag);
        t->failed |= FAILED_DATA;
        return false;
    }
    /* Every timed write targets the same block with the same old/new data. */
    if (!restored(restore_block(FIRST_BLOCK, 0, t->original[0]))) {
        t->failed |= FAILED_RESTORE;
        return false;
    }
    return true;
}

static const uint64_t series_words[] = {
    UINT64_C(0x2a10815cbe47d963),
    UINT64_C(0x2b128650b166c458),
    UINT64_C(0x28148f44a005e315),
    UINT64_C(0x2916947893248ed2),
};

static bool paced_boundary(struct paced *run, unsigned step, uint32_t origin)
{
    struct status_poll poll = {0};
    const bool valid = status(origin, &poll);
    run->boundary_reply[step] = raw_reply(&poll.transfer);
    if (!valid)
        return false;
    run->checked_boundaries |= 1u << step;
    if (!(poll.transfer.response & EEPROM_BUSY))
        return true;
    run->busy_boundaries |= 1u << step;
    return wait_ready(origin, NULL);
}

static void measure_series(struct eeprom_trace *t)
{
    struct paced *const run = &t->series;
    const uint32_t origin = TICKS_READ();
    for (unsigned step = 0; step < BLOCKS; ++step) {
        const unsigned i = swap_config.mode == EEPROM_CAPTURE_REVERSE ? BLOCKS - 1 - step : step;
        if (!paced_boundary(run, step, origin)) {
            t->failed |= FAILED_IO;
            return;
        }
        t->touched |= t->dirty |= 1u << i;
        ++t->writes;
        if (!write_block(FIRST_BLOCK + i, series_words[i % 4], origin, &run->write[i])) {
            t->failed |= FAILED_WRITE;
            return;
        }

        const uint32_t accepted = TICKS_READ() - origin;
        uint32_t now;
        do {
            now = TICKS_READ() - origin;
        } while (now - accepted < TICKS_FROM_US(PACE_US));
        run->wait_end[i] = now;
    }
    run->elapsed = TICKS_READ() - origin;
    if (!paced_boundary(run, BLOCKS, origin) || !status(origin, &run->ready)) {
        t->failed |= FAILED_IO;
        return;
    }

    for (unsigned i = 0; i < BLOCKS; ++i) {
        const unsigned order = swap_config.mode == EEPROM_CAPTURE_REVERSE ? BLOCKS - 1 - i : i;
        struct block_diagnostic diag = {
            .block = FIRST_BLOCK + i, .order = order, .phase = READ_PACED, .wrote = true,
            .sent = series_words[i % 4], .ack = raw_reply(&run->write[i]),
        };
        if (!checked_read(FIRST_BLOCK + i, &run->actual[i], &diag)) {
            t->failed |= FAILED_IO;
            return;
        }
        run->valid |= 1u << i;
        if (run->actual[i] != series_words[i % 4]) {
            capture_failure(&diag);
            t->failed |= FAILED_DATA;
        }
    }
}

static void restore_blocks(struct eeprom_trace *t)
{
    if (t->restore_attempts++ == 1)
        t->first_restore = t->restore;
    struct restore_snapshot *const r = &t->restore;
    *r = (struct restore_snapshot){.dirty_before = t->dirty, .dirty_after = t->dirty};
    t->verified = 0;
    t->restore_failed = t->dirty;
    if (!wait_idle())
        return;
    r->idle = true;
    si[SI_STATUS] = 0;
    dma_barrier();
    for (unsigned i = 0; i < BLOCKS; ++i) {
        const unsigned bit = 1u << i;
        if (t->dirty & bit) {
            enum restore_step step = restore_block(FIRST_BLOCK + i, i, t->original[i]);
            r->steps |= (unsigned)step << (4 * i);
        }
    }
    if (!wait_ready(TICKS_READ(), NULL))
        return;
    for (unsigned i = 0; i < BLOCKS; ++i) {
        const unsigned bit = 1u << i;
        struct block_diagnostic diag = {
            .block = FIRST_BLOCK + i, .order = i, .phase = READ_FINAL,
            .expected = t->original[i], .has_expected = true,
        };
        if (checked_read(diag.block, &r->blocks[i], &diag)) {
            r->valid |= 1u << (i + 1);
            if (r->blocks[i] == t->original[i]) {
                t->verified |= bit;
                continue;
            }
            capture_failure(&diag);
        }
    }
    t->dirty = t->touched & ~t->verified;
    t->restore_failed = r->dirty_after = t->dirty;
    const unsigned guard_blocks[] = {FIRST_BLOCK - 1, FIRST_BLOCK + BLOCKS};
    for (unsigned i = 0; i < 2; ++i) {
        struct block_diagnostic diag = {
            .block = guard_blocks[i], .order = i, .phase = READ_FINAL,
            .expected = t->guard_before[i], .has_expected = true,
        };
        if (checked_read(diag.block, &r->guards[i], &diag)) {
            r->valid |= 1u << (guard_blocks[i] - (FIRST_BLOCK - 1));
            if (r->guards[i] == t->guard_before[i])
                continue;
            capture_failure(&diag);
        }
        t->restore_failed |= 1u << BLOCKS;
    }
}

static void release_eeprom(void)
{
    if (trace && trace->dirty)
        restore_blocks(trace);
    accu_overlap_si_restore();
}

static bool probe_eeprom(struct accu_result *result, struct exchange *info)
{
    packet = accu_si_claim_eeprom(result);
    if (!packet)
        return false;

    if (exchange(EEPROM_STATUS, 0, 0, TICKS_READ(), info) &&
        (info->flags == 3 || (swap_config.active && (info->flags & 0xc0u) == 0x80)))
        return true;

    uint32_t failure = FAILED_STATUS_DMA;
    if (info->dma_complete) {
        failure = FAILED_STATUS_REPLY;
        if (info->flags == STATUS_NO_REPLY) {
            failure = FAILED_STATUS_NO_REPLY;
            /* Diagnose a transient miss without hiding the original failure. */
            struct exchange retry = {0};
            if (exchange(EEPROM_STATUS, 0, 0, TICKS_READ(), &retry) &&
                retry.flags == 3 && device_type(retry.response))
                failure |= STATUS_RETRY_ANSWERED;
        }
    }
    accu_exact(result, failure | (info->flags << 8) | FAILED_IO, 0);
    return false;
}

static void eeprom_identity(struct accu_result *result)
{
    struct exchange info = {0};
    if (probe_eeprom(result, &info))
        accu_observe(result, info.flags == 3 ? device_type(info.response) : 0);
}

/* Make sure the device has finished any previous write. Otherwise the measured
 * wait can include time owed to an unrelated command. */
static bool claim_ready_eeprom(struct accu_result *result, unsigned *capacity)
{
    struct exchange info = {0};
    if (!probe_eeprom(result, &info))
        return false;
    if (info.flags != 3 || !device_type(info.response)) {
        accu_skip(result, ACCU_SKIP_NO_EEPROM);
        return false;
    }
    if (capacity)
        *capacity = device_type(info.response);
    if ((info.response & EEPROM_BUSY) && !wait_ready(TICKS_READ(), NULL)) {
        accu_exact(result, FAILED_IO, 0);
        return false;
    }
    return true;
}

static void eeprom_read_count(struct accu_result *result, unsigned count)
{
    if (!claim_ready_eeprom(result, NULL))
        return;
    const uint32_t origin = TICKS_READ();
    uint32_t first_issue = 0, last_irq = 0;
    for (unsigned block = 0; block < count; ++block) {
        struct exchange read = {0};
        if (!exchange(EEPROM_READ, block, read_prefills[0], origin, &read) || read.flags != BLOCK_BYTES) {
            accu_exact(result, FAILED_IO, 0);
            return;
        }
        if (!block)
            first_issue = read.wr.issue.lo;
        last_irq = read.rd.irq.hi;
    }
    accu_observe(result, last_irq - first_issue);
}

__attribute__((noipa)) static void eeprom_read_timing(struct accu_result *result)
{
    eeprom_read_count(result, 1);
}

static void eeprom_full_read(struct accu_result *result)
{
    begin_capture(EEPROM_FULL_READ_ID, 0);
    if (!swap_config.backup && !swap_config.check_backup) {
        eeprom_read_count(result, BULK_BLOCKS);
        return;
    }
    if (swap_config.backup) {
        saved_capacity = 0;
        eeprom_read_count(result, BULK_BLOCKS);
        if (result->kind != ACCU_OBSERVED)
            return;
        struct status_poll poll = {0};
        if (!status(TICKS_READ(), &poll) || poll.transfer.response & EEPROM_BUSY) {
            accu_exact(result, FAILED_IO, 0);
            return;
        }
        capture.capacity = poll.device;
    } else if (!claim_ready_eeprom(result, &capture.capacity)) {
        return;
    }
    if (swap_config.check_backup && saved_capacity != capture.capacity) {
        accu_exact(result, FAILED_DATA, 0);
        return;
    }
    for (unsigned block = 0; block < capture.capacity; ++block) {
        struct block_diagnostic diag = {
            .block = block, .order = block, .phase = swap_config.backup ? READ_SNAPSHOT : READ_PREFLIGHT,
            .expected = swap_config.check_backup ? capture.save[block] : 0,
            .has_expected = swap_config.check_backup,
        };
        uint64_t actual;
        if (!checked_read(block, &actual, &diag)) {
            accu_exact(result, FAILED_IO, 0);
            return;
        }
        if (swap_config.backup) {
            capture.save[block] = actual;
            ++capture.save_count;
        } else if (actual != capture.save[block]) {
            capture_failure(&diag);
            accu_exact(result, FAILED_DATA, 0);
            return;
        }
    }
    if (swap_config.check_backup) {
        accu_exact(result, 0, 0);
        return;
    }
    saved_capacity = capture.capacity;
    if (capture.capacity == 64) {
        static const unsigned addresses[] = {0x3f, 0x40, 0x80, 0xff};
        for (unsigned i = 0; i < sizeof addresses / sizeof *addresses; ++i) {
            struct block_diagnostic diag = {.block = addresses[i], .order = i, .phase = READ_BOUNDARY};
            read_pair(diag.block, &diag.read);
            capture.boundary[capture.boundary_count++] = diag;
        }
    }
}

static void eeprom_writeback(struct accu_result *result, unsigned id, unsigned first, unsigned count)
{
    begin_capture(id, 0);
    if (!claim_ready_eeprom(result, &capture.capacity))
        return;

    uint64_t original[BULK_BLOCKS];
    unsigned ack[BULK_BLOCKS];
    unsigned error = 0, written = 0;
    const bool reverse = swap_config.mode == EEPROM_CAPTURE_REVERSE;
    for (unsigned order = 0; order < count; ++order) {
        const unsigned i = reverse ? count - 1 - order : order;
        struct block_diagnostic diag = {.block = first + i, .order = order, .phase = READ_BACKUP};
        const bool valid = checked_read(diag.block, &original[i], &diag);
        if (swap_config.detail)
            swap_detail[capture.detail_count++] = diag;
        if (!valid) {
            accu_exact(result, FAILED_IO | FAILED_ORIGINAL_READ, 0);
            return;
        }
    }

    const uint32_t origin = TICKS_READ();
    uint32_t first_issue = 0;
    for (unsigned order = 0; order < count; ++order) {
        const unsigned i = reverse ? count - 1 - order : order;
        struct exchange write = {0};
        const bool accepted = write_block(first + i, original[i], origin, &write);
        ack[i] = raw_reply(&write);
        written += write.wr.issue.hi != 0;
        if (!order)
            first_issue = write.wr.issue.lo;
        if (!accepted || !wait_ready(origin, NULL)) {
            const struct block_diagnostic diag = {
                .block = first + i, .order = order, .phase = READ_WRITEBACK, .ack = ack[i],
                .sent = original[i], .wrote = write.wr.issue.hi != 0,
            };
            capture_failure(&diag);
            error = accepted ? FAILED_IO | FAILED_READY_POLL : FAILED_WRITE;
            break;
        }
    }
    const uint32_t elapsed = TICKS_READ() - origin - first_issue;
    if (written && !wait_ready(TICKS_READ(), NULL))
        error |= FAILED_RESTORE;
    for (unsigned order = 0; order < written && !(error & FAILED_RESTORE); ++order) {
        const unsigned i = reverse ? count - 1 - order : order;
        uint64_t actual;
        struct block_diagnostic diag = {
            .block = first + i, .order = order, .phase = READ_WRITEBACK,
            .sent = original[i], .ack = ack[i], .wrote = true,
        };
        const bool valid = checked_read(diag.block, &actual, &diag);
        if (swap_config.detail)
            swap_detail[capture.detail_count++] = diag;
        if (!valid || actual != original[i]) {
            capture_failure(&diag);
            error |= valid ? FAILED_DATA : FAILED_IO | FAILED_VERIFY_READ;
            if (!restored(restore_block(diag.block, order, original[i])))
                error |= FAILED_RESTORE;
        }
    }
    if (error)
        accu_exact(result, error, 0);
    else
        accu_observe(result, elapsed);
}

static void eeprom_quick_write(struct accu_result *result)
{
    eeprom_writeback(result, EEPROM_QUICK_WRITE_ID, FIRST_BLOCK, 1);
}

#define EEPROM_WRITE_SIZE_TESTS(X) \
    X(8, EEPROM_WRITE_8_ID) \
    X(16, EEPROM_WRITE_16_ID) \
    X(32, EEPROM_WRITE_32_ID) \
    X(512, EEPROM_WRITE_512_ID)

#define EEPROM_WRITE_CASE(bytes, id) \
    static void eeprom_write_##bytes(struct accu_result *result) \
    { \
        eeprom_writeback(result, id, 0, bytes / BLOCK_BYTES); \
    }
EEPROM_WRITE_SIZE_TESTS(EEPROM_WRITE_CASE)
#undef EEPROM_WRITE_CASE

static bool begin_study(struct accu_result *result, unsigned test_id)
{
    begin_capture(test_id, 0);
    static __typeof__(*trace) layout ACCU_TRACE_LAYOUT;
    trace = accu_trace_work(&layout, sizeof layout);
    memset(trace, 0, sizeof *trace);
    trace->test_id = test_id;
    packet = accu_si_claim_eeprom(result);
    if (!packet)
        return false;
    accu_on_cleanup(release_eeprom);

    struct eeprom_trace *const t = trace;
    t->cart = (unsigned char)usb_getcart();
    if (!status(TICKS_READ(), &t->initial)) {
        if (t->initial.transfer.rd.irq.hi && (t->initial.transfer.flags & 0xc0u) == 0x80)
            accu_skip(result, 4);
        else
            accu_exact(result, FAILED_IO, 0);
        return false;
    }
    capture.capacity = t->initial.device;
    if (!wait_ready(TICKS_READ(), NULL)) {
        accu_exact(result, FAILED_IO, 0);
        return false;
    }
    for (unsigned order = 0; order < BLOCKS + 2; ++order) {
        const unsigned i = swap_config.mode == EEPROM_CAPTURE_REVERSE ? BLOCKS + 1 - order : order;
        const unsigned block = FIRST_BLOCK - 1 + i;
        uint64_t *const value = i == 0 ? &t->guard_before[0] :
                                i == BLOCKS + 1 ? &t->guard_before[1] : &t->original[i - 1];
        struct block_diagnostic diag = {.block = block, .order = order, .phase = READ_BACKUP};
        if (!checked_read(block, value, &diag)) {
            accu_exact(result, FAILED_IO, 0);
            return false;
        }
    }
    return true;
}

static bool finish_study(struct eeprom_trace *t)
{
    restore_blocks(t);
    if (t->restore_failed || t->verified != (1u << BLOCKS) - 1)
        t->failed |= FAILED_RESTORE;
    return !t->failed;
}

__attribute__((cold)) static void eeprom_timing(struct accu_result *result)
{
    if (!begin_study(result, EEPROM_TIMING_ID))
        return;
    struct eeprom_trace *const t = trace;
    bool complete = true;
    for (unsigned i = 0; i < SINGLE; ++i) {
        ++t->singles;
        if (!measure_single(t, i)) {
            complete = false;
            break;
        }
    }
    if (complete)
        measure_series(t);
    finish_study(t);
    accu_exact(result, t->failed, 0);
}

static void read_probe_targets(struct eeprom_trace *t, struct busy_probe *run, uint64_t *values,
                               unsigned offset, uint32_t origin)
{
    for (unsigned i = 0; i < 2; ++i) {
        struct exchange read = {0};
        const bool complete = exchange(EEPROM_READ, FIRST_BLOCK + i, read_prefills[0], origin, &read);
        values[i] = load_payload(8);
        uint32_t *const record = run->readback[offset + i];
        record[0] = read.flags | (unsigned)complete << 8;
        record[1] = read.wr.issue.lo;
        record[2] = read.rd.irq.hi;
        if (complete && read.flags == BLOCK_BYTES)
            run->valid |= 1u << (offset + i);
        else
            t->failed |= FAILED_IO;
    }
}

static void measure_busy_probe(struct eeprom_trace *t, struct busy_probe *run, unsigned opcode, bool control)
{
    const bool writing = opcode == EEPROM_WRITE;
    run->started = true;
    run->delay_ms = swap_config.delay_ms;
    run->target = writing != swap_config.alternate;
    run->payload[0] = swap_config.mode == EEPROM_CAPTURE_IDENTICAL ? t->original[0] :
                      t->original[0] == UINT64_C(0x67f4a8315b02cde0) ?
                      UINT64_C(0x67f4a8315b02cde1) : UINT64_C(0x67f4a8315b02cde0);
    run->payload[1] = UINT64_C(0xea0d1cd575fc574b);
    if (run->payload[1] == t->original[run->target])
        run->payload[1] ^= 1;
    const uint32_t origin = TICKS_READ();
    t->touched |= t->dirty |= 1;
    run->accepted = write_block(FIRST_BLOCK, run->payload[0], origin, &run->write);
    if (!run->accepted) {
        t->failed |= FAILED_WRITE;
        return;
    }
    const uint32_t delay = TICKS_FROM_MS(run->delay_ms);
    while (TICKS_READ() - origin - run->write.rd.irq.hi < delay) {}
    run->before_valid = status(origin, &run->before);
    if (!run->before_valid) {
        t->failed |= FAILED_IO;
        return;
    }
    run->busy = (run->before.transfer.response & EEPROM_BUSY) != 0;
    if (!control && (run->busy || delay)) {
        if (writing)
            t->touched |= t->dirty |= 1u << run->target;
        run->attempted = true;
        run->complete = exchange(opcode, FIRST_BLOCK + run->target,
                                 writing ? run->payload[1] : read_prefills[0], origin, &run->probe);
        run->response = writing ? run->probe.response : load_payload(8);
        if (!run->complete)
            t->failed |= FAILED_IO;
    }
    const bool ready = wait_ready(origin, &run->after);
    if (!ready)
        t->failed |= FAILED_IO;

    if (ready)
        read_probe_targets(t, run, run->immediate, 0, origin);
    if (ready) {
        const uint32_t start = TICKS_READ();
        while (TICKS_READ() - start < TICKS_FROM_US(PACE_US)) {}
        if (wait_ready(origin, NULL))
            read_probe_targets(t, run, run->late, 2, origin);
        else
            t->failed |= FAILED_IO;
    }
}

static void eeprom_busy_probe(struct accu_result *result, unsigned id, unsigned opcode)
{
    if (!begin_study(result, id))
        return;
    struct eeprom_trace *const t = trace;
    /* The paired control includes the same pre-probe status and delay. */
    measure_busy_probe(t, &t->control, opcode, true);
    if (!t->failed && restored(restore_block(FIRST_BLOCK, 0, t->original[0])))
        measure_busy_probe(t, &t->busy, opcode, false);
    else if (!t->failed)
        t->failed |= FAILED_RESTORE;
    if (finish_study(t))
        accu_observe(result, t->busy.attempted);
    else
        accu_exact(result, t->failed, 0);
}

static void eeprom_busy_read(struct accu_result *result)
{
    eeprom_busy_probe(result, EEPROM_BUSY_READ_ID, EEPROM_READ);
}

static void eeprom_busy_write(struct accu_result *result)
{
    eeprom_busy_probe(result, EEPROM_BUSY_WRITE_ID, EEPROM_WRITE);
}

static void emit_transfer(struct text_chunk *chunk, rdp_text_line emit, unsigned trial, unsigned phase,
                          const struct exchange *op)
{
    emit(chunk, "ACCU64/1 EEPRESP %u %u %02x %06x\n", trial, phase, op->flags, op->response);
    for (unsigned d = 0; d < 2; ++d) {
        const struct dma *const m = d ? &op->rd : &op->wr;
        emit(chunk, "ACCU64/1 EEPDMA %u %u %u %u %u %u %u %04x %02x %02x\n",
             trial, phase, d, m->issue.lo, m->issue.hi, m->irq.lo, m->irq.hi, m->status, m->mi, m->ack);
    }
}

static unsigned restoration_words(const struct eeprom_trace *, unsigned attempt,
                                  unsigned first, unsigned blocks, uint32_t *words);

static void emit_trace_page(struct text_chunk *chunk, rdp_text_line emit,
                            const uint32_t *words, unsigned count)
{
    emit(chunk, "ACCU64/1 EEPTRACE");
    for (unsigned i = 0; i < count; ++i)
        emit(chunk, " %08x", words[i]);
    emit(chunk, "\n");
}

__attribute__((cold)) void accu_eeprom_timing_emit(unsigned test_id, struct text_chunk *chunk, rdp_text_line emit)
{
    if ((!trace || trace->test_id != test_id) && capture.id != test_id)
        return;
    if (test_id != EEPROM_TIMING_ID) {
        for (unsigned page = 0; page < accu_eeprom_trace_pages(test_id); ++page) {
            uint32_t words[ACCU_TRACE_PAGE_WORDS];
            const unsigned count = accu_eeprom_trace_words(test_id, page, words);
            emit_trace_page(chunk, emit, words, count);
        }
        return;
    }
    const struct eeprom_trace *const t = trace;
    emit(chunk, "ACCU64/1 EEPENV %u %u %u %u %u %02x %02x %02x\n", EEPROM_TIMING_ID, t->cart, t->initial.device,
         FIRST_BLOCK, PACE_US, t->dirty, t->verified, t->restore_failed);
    emit_transfer(chunk, emit, 0, 0, &t->initial.transfer);
    for (unsigned i = 0; i < t->singles; ++i) {
        const struct single *const r = &t->single[i];
        emit(chunk, "ACCU64/1 EEPSINGLE %u %u %u %016llx %016llx %u %u\n", i, r->ready.polls, r->ready.busy_polls,
             (unsigned long long)r->expected, (unsigned long long)r->actual, r->write.padded, r->write.gap);
        emit_transfer(chunk, emit, i, 1, &r->write);

        for (unsigned phase = 0; phase < STATUS_SAMPLES; ++phase)
            if (r->ready.samples[phase].device)
                emit_transfer(chunk, emit, i, phase + 2, &r->ready.samples[phase].transfer);
        if (r->ready.samples[FIRST_READY].device) {
            const struct bracket accepted = r->write.rd.irq;
            /* The sample could be taken anywhere in its command aperture. */
            emit(chunk, "ACCU64/1 EEPREADY %u %u %+d %+d\n", i, !!r->ready.busy_polls,
                 r->ready.busy_polls ? (int32_t)(r->ready.samples[LAST_BUSY].transfer.wr.issue.lo - accepted.hi) : 0,
                 (int32_t)(r->ready.samples[FIRST_READY].transfer.rd.irq.hi - accepted.lo));
        }
    }
    for (unsigned step = 0; step < t->writes; ++step) {
        const unsigned i = swap_config.mode == EEPROM_CAPTURE_REVERSE ? BLOCKS - 1 - step : step;
        emit_transfer(chunk, emit, i, 5, &t->series.write[i]);
        emit(chunk, "ACCU64/1 EEPBLOCK %u %u %016llx %016llx\n", FIRST_BLOCK + i, t->series.wait_end[i],
             (unsigned long long)series_words[i % 4], (unsigned long long)t->series.actual[i]);
    }

    if (t->series.elapsed) {
        emit_transfer(chunk, emit, 0, 6, &t->series.ready.transfer);
        const bool reverse = swap_config.mode == EEPROM_CAPTURE_REVERSE;
        const struct bracket first = t->series.write[reverse ? BLOCKS - 1 : 0].wr.issue;
        const struct bracket last = t->series.write[reverse ? 0 : BLOCKS - 1].rd.irq;
        emit(chunk, "ACCU64/1 EEPSERIES %u %u %u %u %u\n", t->series.elapsed, first.lo,
             first.hi, last.lo, last.hi);
    }
    if (t->singles) {
        for (unsigned i = 0; i < BLOCKS; ++i)
            emit(chunk, "ACCU64/1 EEPRESTORE %u %016llx %016llx\n", FIRST_BLOCK + i,
                 (unsigned long long)t->original[i], (unsigned long long)t->restore.blocks[i]);
        for (unsigned i = 0; i < 2; ++i)
            emit(chunk, "ACCU64/1 EEPGUARD %u %016llx %016llx\n", i,
                 (unsigned long long)t->guard_before[i], (unsigned long long)t->restore.guards[i]);
    }
    for (unsigned attempt = 1; attempt <= t->restore_attempts; ++attempt) {
        for (unsigned page = 0; page < RESTORE_PAGES; ++page) {
            uint32_t words[ACCU_TRACE_PAGE_WORDS];
            const unsigned first = FIRST_BLOCK - 1 + page * RESTORE_PAGE_BLOCKS;
            const unsigned count = restoration_words(t, attempt, first, RESTORE_PAGE_BLOCKS, words);
            emit_trace_page(chunk, emit, words, count);
        }
    }
    const unsigned extra = (t->series.boundary_reply[0] != 0) + (capture.id == test_id && capture.failed);
    const unsigned pages = accu_eeprom_trace_pages(test_id);
    for (unsigned page = pages - extra; page < pages; ++page) {
        uint32_t words[ACCU_TRACE_PAGE_WORDS];
        const unsigned count = accu_eeprom_trace_words(test_id, page, words);
        emit_trace_page(chunk, emit, words, count);
    }
}

__attribute__((noinline, section(".text.accu64.after_scopes.final.1.eeprom_read"))) static
void eeprom_read_profile(struct accu_result *result)
{
    const uint32_t argument = accu_test_argument();
    if (argument == ACCU_SI_STARTUP_SCOPE)
        accu_si_eeprom_read_scope(result);
    else if (argument == ACCU_SI_EEPROM_IRQ_SCOPE)
        accu_si_eeprom_irq_scope(result);
    else
        eeprom_read_timing(result);
}

void accu_eeprom_timing_report(unsigned, const struct accu_result *, struct text_chunk *, accu_text_line);

static const struct accu_parameter_range ranges_589[] = {
    {0x4, 0x8, 4, "Scope"},
};

static const struct accu_parameters parameters_589 = {
    .ranges = ranges_589,
    .range_count = 1
};

static const struct accu_detail detail_588 = {"8-byte blocks", ACCU_DETAIL_DECIMAL};

static const struct accu_detail detail_589 = {"CP0 Count", ACCU_DETAIL_DECIMAL};

static const struct accu_detail detail_590 = {"CP0 Count", ACCU_DETAIL_DECIMAL};

const struct accu_test_meta accu_meta_588 = {
    .detail = &detail_588
};

const struct accu_test_meta accu_meta_589 = {
    .parameters = &parameters_589,
    .detail = &detail_589
};

const struct accu_test_meta accu_meta_590 = {
    .detail = &detail_590
};

const struct accu_test_meta accu_eeprom_bulk_meta = {.detail = &detail_589};

ACCU_TEST_TABLE(accu_eeprom_timing_tests) = {
    ACCU_ON_DEMAND(EEPROM_TIMING_ID, "si.eeprom.write-timing", eeprom_timing, .emit = accu_eeprom_timing_report, .flags = ACCU_TEST_QUIET),
    ACCU_OBSERVATION(EEPROM_IDENTITY_ID, "si.eeprom.identity", eeprom_identity, .emit = accu_eeprom_timing_report, .flags = ACCU_TEST_QUIET, .meta = &accu_meta_588),
    ACCU_OBSERVATION(EEPROM_READ_TIMING_ID, "si.eeprom.read-timing", eeprom_read_profile, .emit = accu_eeprom_timing_report, .flags = ACCU_TEST_QUIET, .meta = &accu_meta_589),
    ACCU_OBSERVATION(EEPROM_QUICK_WRITE_ID, "si.eeprom.quick-writeback", eeprom_quick_write, .emit = accu_eeprom_timing_report, .flags = ACCU_TEST_QUIET, .meta = &accu_meta_590),
    {EEPROM_FULL_READ_ID, "si.eeprom.read-512", eeprom_full_read, .observation = true, .on_demand = true, .emit = accu_eeprom_timing_report, .flags = ACCU_TEST_QUIET, .meta = &accu_eeprom_bulk_meta},
#define EEPROM_WRITE_ROW(bytes, id) \
    {id, "si.eeprom.writeback-" #bytes, eeprom_write_##bytes, .observation = true, .on_demand = true, .emit = accu_eeprom_timing_report, .flags = ACCU_TEST_QUIET, .meta = &accu_eeprom_bulk_meta},
    EEPROM_WRITE_SIZE_TESTS(EEPROM_WRITE_ROW)
#undef EEPROM_WRITE_ROW
    ACCU_ON_DEMAND(EEPROM_BUSY_READ_ID, "si.eeprom.read-while-busy", eeprom_busy_read, .emit = accu_eeprom_timing_report, .flags = ACCU_TEST_QUIET),
    ACCU_ON_DEMAND(EEPROM_BUSY_WRITE_ID, "si.eeprom.write-while-busy", eeprom_busy_write, .emit = accu_eeprom_timing_report, .flags = ACCU_TEST_QUIET),
    {0},
};

void accu_eeprom_timing_report(unsigned id, const struct accu_result *r, struct text_chunk *chunk, accu_text_line line)
{
    if (r->kind == ACCU_SKIPPED || r->kind == ACCU_PENDING)
        return;
    accu_eeprom_timing_emit(id, chunk, line);
}

uint32_t accu_eeprom_paced_count(void)
{
    return trace && trace->test_id == EEPROM_TIMING_ID ? trace->series.elapsed : 0;
}

static bool pack_restoration(const struct eeprom_trace *t)
{
    return t->singles >= RESTORE_INLINE_PAGES * t->restore_attempts;
}

static unsigned study_pages(unsigned test_id)
{
    if (!trace || trace->test_id != test_id)
        return 0;
    if (test_id != EEPROM_TIMING_ID)
        return trace->restore_attempts ? (trace->busy.started ? 4 : 2) : 0;
    return trace->singles + (pack_restoration(trace) ? 0 : RESTORE_PAGES * trace->restore_attempts) +
           (trace->series.boundary_reply[0] != 0);
}

static unsigned pages_for(unsigned count, unsigned per_page)
{
    return (count + per_page - 1) / per_page;
}

unsigned accu_eeprom_trace_pages(unsigned test_id)
{
    const unsigned pages = study_pages(test_id);
    if (capture.id != test_id)
        return pages;
    return pages + pages_for(capture.save_count, SAVE_PAGE_BLOCKS) +
           pages_for(capture.detail_count, DIAGNOSTICS_PER_PAGE) +
           pages_for(capture.boundary_count, DIAGNOSTICS_PER_PAGE) + capture.failed;
}

static unsigned restoration_words(const struct eeprom_trace *t, unsigned attempt,
                                  unsigned first, unsigned blocks, uint32_t *words)
{
    const struct restore_snapshot *const r = attempt == t->restore_attempts ? &t->restore : &t->first_restore;
    const uint32_t header[] = {
        3, t->test_id, t->initial.device, first, attempt, r->valid | r->idle << 10,
        r->steps, t->series.valid | r->dirty_before << 8 | r->dirty_after << 16,
    };
    _Static_assert(8 + RESTORE_PAGE_BLOCKS * 6 <= ACCU_TRACE_PAGE_WORDS, "Restoration trace page");
    memcpy(words, header, sizeof header);
    unsigned count = sizeof header / sizeof *header;
    for (unsigned block = first; block < first + blocks; ++block) {
        const bool guard = block < FIRST_BLOCK || block >= FIRST_BLOCK + BLOCKS;
        const unsigned i = guard ? block >= FIRST_BLOCK : block - FIRST_BLOCK;
        const uint64_t values[] = {
            guard ? t->guard_before[i] : t->original[i],
            guard ? r->guards[i] : r->blocks[i],
            guard ? 0 : t->series.actual[i],
        };
        for (unsigned j = 0; j < sizeof values / sizeof *values; ++j) {
            words[count++] = values[j] >> 32;
            words[count++] = values[j];
        }
    }
    return count;
}

static unsigned study_words(unsigned id, unsigned page, uint32_t *words)
{
    const struct eeprom_trace *const t = trace;
    if (page < t->singles) {
        const struct single *const r = &t->single[page];
        const struct readiness *const ready = &r->ready;
        const struct exchange *const last = &ready->samples[LAST_BUSY].transfer;
        const struct exchange *const first = &ready->samples[FIRST_READY].transfer;
        const struct bracket ack = r->write.rd.irq, issue = r->write.wr.issue;
        const bool seen_busy = ready->busy_polls != 0;
        const bool seen_ready = ready->samples[FIRST_READY].device != 0;
        const uint32_t data[] = {
            0, id, t->initial.device, page, r->write.gap,
            r->write.padded | r->accepted << 1 | seen_busy << 2 | seen_ready << 3,
            ready->polls, ready->busy_polls,
            seen_busy ? last->wr.issue.lo - ack.hi : 0,
            seen_ready ? first->rd.irq.hi - ack.lo : 0,
            raw_reply(&r->write), raw_reply(&ready->samples[FIRST_STATUS].transfer),
            raw_reply(last), raw_reply(first),
            issue.lo, issue.hi, ack.lo, ack.hi,
            last->wr.issue.lo, last->wr.issue.hi, first->rd.irq.lo, first->rd.irq.hi,
        };
        memcpy(words, data, sizeof data);
        unsigned count = sizeof data / sizeof *data;
        if (id == EEPROM_TIMING_ID && pack_restoration(t) &&
            page < RESTORE_INLINE_PAGES * t->restore_attempts) {
            uint32_t restore[8 + RESTORE_INLINE_BLOCKS * 6];
            const unsigned attempt = page / RESTORE_INLINE_PAGES + 1;
            const unsigned first_block = FIRST_BLOCK - 1 + page % RESTORE_INLINE_PAGES * RESTORE_INLINE_BLOCKS;
            restoration_words(t, attempt, first_block, RESTORE_INLINE_BLOCKS, restore);
            _Static_assert(sizeof data / sizeof *data + 4 + RESTORE_INLINE_BLOCKS * 6 <= ACCU_TRACE_PAGE_WORDS,
                           "Inline restoration trace page");
            /* The readiness header already carries the test ID and capacity. */
            words[count++] = first_block | attempt << 8;
            memcpy(words + count, restore + 5, sizeof restore - 5 * sizeof *restore);
            count += sizeof restore / sizeof *restore - 5;
        }
        return count;
    }

    if (id == EEPROM_TIMING_ID) {
        page -= t->singles;
        const unsigned restore_pages = pack_restoration(t) ? 0 : RESTORE_PAGES * t->restore_attempts;
        if (page == restore_pages) {
            const struct paced *const r = &t->series;
            const bool reverse = swap_config.mode == EEPROM_CAPTURE_REVERSE;
            const uint32_t header[] = {
                6, id, t->initial.device, reverse, r->checked_boundaries, r->busy_boundaries,
                r->elapsed, t->writes, PACE_US,
            };
            memcpy(words, header, sizeof header);
            unsigned count = sizeof header / sizeof *header;
            for (unsigned i = 0; i <= BLOCKS; ++i)
                words[count++] = r->boundary_reply[i];
            for (unsigned i = 0; i < t->writes; ++i) {
                const unsigned block = reverse ? BLOCKS - 1 - i : i;
                words[count++] = raw_reply(&r->write[block]);
                words[count++] = r->wait_end[block];
            }
            return count;
        }
        const unsigned first = FIRST_BLOCK - 1 + page % RESTORE_PAGES * RESTORE_PAGE_BLOCKS;
        return restoration_words(t, page / RESTORE_PAGES + 1, first, RESTORE_PAGE_BLOCKS, words);
    }

    const bool probe_started = t->busy.started;
    const unsigned transfers = probe_started ? 2 : 1;
    const bool control = page % transfers == 0;
    const struct busy_probe *const b = control ? &t->control : &t->busy;
    if (page < transfers) {
        const struct exchange *const after = &b->after.samples[FIRST_STATUS].transfer;
        const struct exchange *const last = &b->after.samples[LAST_BUSY].transfer;
        const struct exchange *const ready = &b->after.samples[FIRST_READY].transfer;
        const bool seen_ready = b->after.samples[FIRST_READY].device != 0;
        const uint32_t data[] = {
            1, id, t->initial.device, id == EEPROM_BUSY_READ_ID ? EEPROM_READ : EEPROM_WRITE,
            b->accepted | b->before_valid << 1 | b->busy << 2 |
            b->attempted << 3 | b->complete << 4 | seen_ready << 5,
            raw_reply(&b->write), raw_reply(&b->before.transfer), b->probe.flags,
            b->response >> 32, b->response, b->after.polls, b->after.busy_polls,
            raw_reply(after), raw_reply(last), raw_reply(ready),
            b->write.wr.issue.lo, b->write.wr.issue.hi, b->write.rd.irq.lo, b->write.rd.irq.hi,
            b->before.transfer.wr.issue.lo, b->before.transfer.wr.issue.hi,
            b->before.transfer.rd.irq.lo, b->before.transfer.rd.irq.hi,
            b->probe.wr.issue.lo, b->probe.wr.issue.hi, b->probe.rd.irq.lo, b->probe.rd.irq.hi,
            after->wr.issue.lo, after->wr.issue.hi, after->rd.irq.lo, after->rd.irq.hi,
            last->wr.issue.lo, last->wr.issue.hi, ready->rd.irq.lo, ready->rd.irq.hi,
            control, FIRST_BLOCK + b->target, b->delay_ms,
        };
        _Static_assert(sizeof data / sizeof *data <= ACCU_TRACE_PAGE_WORDS, "EEPROM trace page");
        memcpy(words, data, sizeof data);
        return sizeof data / sizeof *data;
    }

    const uint32_t header[] = {2, id, t->initial.device, FIRST_BLOCK, FIRST_BLOCK + 1, b->valid, PACE_US};
    memcpy(words, header, sizeof header);
    unsigned count = sizeof header / sizeof *header;
    const uint64_t *const pairs[] = {t->original, b->payload, b->immediate, b->late};
    for (unsigned p = 0; p < sizeof pairs / sizeof *pairs; ++p)
        for (unsigned i = 0; i < 2; ++i) {
            words[count++] = pairs[p][i] >> 32;
            words[count++] = pairs[p][i];
        }
    words[count++] = FIRST_BLOCK + b->target;
    memcpy(words + count, b->readback, sizeof b->readback);
    count += sizeof b->readback / sizeof *words;
    words[count++] = control;
    _Static_assert(25 + sizeof b->readback / sizeof *words <= ACCU_TRACE_PAGE_WORDS, "Probe readback trace");
    return count;
}

static unsigned diagnostic_words(unsigned id, unsigned type, const struct block_diagnostic *diag,
                                 unsigned count, uint32_t *words)
{
    unsigned out = 0;
    words[out++] = 4;
    words[out++] = id;
    words[out++] = capture.capacity;
    words[out++] = type;
    for (unsigned i = 0; i < count; ++i, ++diag) {
        words[out++] = diag->block | diag->order << 8 | diag->phase << 16 |
                       (unsigned)diag->wrote << 24 | (unsigned)diag->has_expected << 25;
        words[out++] = diag->read.flags;
        words[out++] = diag->ack;
        words[out++] = diag->sent >> 32;
        words[out++] = diag->sent;
        for (unsigned j = 0; j < 2; ++j) {
            words[out++] = diag->read.data[j] >> 32;
            words[out++] = diag->read.data[j];
        }
        words[out++] = diag->expected >> 32;
        words[out++] = diag->expected;
    }
    _Static_assert(4 + 11 * DIAGNOSTICS_PER_PAGE <= ACCU_TRACE_PAGE_WORDS, "EEPROM diagnostic page");
    return out;
}

unsigned accu_eeprom_trace_words(unsigned id, unsigned page, uint32_t *words)
{
    if (page >= accu_eeprom_trace_pages(id))
        return 0;
    const unsigned study = study_pages(id);
    if (page < study)
        return study_words(id, page, words);
    page -= study;
    const unsigned save = pages_for(capture.save_count, SAVE_PAGE_BLOCKS);
    if (page < save) {
        unsigned block = page * SAVE_PAGE_BLOCKS;
        const uint32_t header[] = {5, id, capture.capacity, block, capture.save_count};
        memcpy(words, header, sizeof header);
        unsigned count = sizeof header / sizeof *header;
        for (unsigned i = 0; i < SAVE_PAGE_BLOCKS && block < capture.save_count; ++i, ++block) {
            words[count++] = capture.save[block] >> 32;
            words[count++] = capture.save[block];
        }
        return count;
    }
    page -= save;
    const unsigned detail = pages_for(capture.detail_count, DIAGNOSTICS_PER_PAGE);
    const unsigned boundary = pages_for(capture.boundary_count, DIAGNOSTICS_PER_PAGE);
    if (page < detail + boundary) {
        const bool out_of_range = page >= detail;
        const unsigned offset = (out_of_range ? page - detail : page) * DIAGNOSTICS_PER_PAGE;
        const struct block_diagnostic *const records = out_of_range ? capture.boundary : swap_detail;
        const unsigned remaining = (out_of_range ? capture.boundary_count : capture.detail_count) - offset;
        return diagnostic_words(id, out_of_range ? 2 : 1, records + offset,
                                remaining < DIAGNOSTICS_PER_PAGE ? remaining : DIAGNOSTICS_PER_PAGE, words);
    }
    return diagnostic_words(id, 0, &capture.first, 1, words);
}
