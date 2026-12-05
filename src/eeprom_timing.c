#include "eeprom_timing.h"

#include "device_overlap.h"

#include <libdragon.h>
#include <stdlib.h>
#include <string.h>
#include <usb.h>

enum {
    SI_DRAM = 0, SI_RD64B = 1, SI_WR64B = 4, SI_STATUS = 6,
    SI_BUSY = 3, SI_INTERRUPT = 0x1000, MI_SI = 2,
    PIF_DMA = 0x1fc007c0, PIF_BYTES = 64, PIF_CART = 4,
    EEPROM_STATUS = 0, EEPROM_READ = 4, EEPROM_WRITE = 5, EEPROM_BUSY = 0x80,
    BLOCK_BYTES = 8, FIRST_BLOCK = 0x30, BLOCKS = 8, SINGLE = 3, PACE_US = 12000,
    TRANSACTION_MS = 8, READY_MS = 40,
    FAILED_IO = 1, FAILED_WRITE = 2, FAILED_DATA = 4, FAILED_RESTORE = 8,
};
static const uint64_t marker[] = {UINT64_C(0x4143435536342d45), UINT64_C(0x4550524f4d2d3031)};
static volatile uint32_t *const si = (void *)0xa4800000u;

struct bracket { uint32_t lo, hi; };
struct dma {
    struct bracket issue, irq;
    uint32_t status, mi, ack;
};
struct exchange {
    struct dma wr, rd;
    uint32_t response, flags;
};
struct status_poll {
    struct exchange transfer;
    uint32_t device;
};
struct single {
    struct exchange write;
    struct status_poll first, last_busy, ready;
    uint32_t polls, busy_polls;
    uint64_t expected, actual;
};
struct paced {
    struct exchange write[BLOCKS];
    uint32_t wait_end[BLOCKS], elapsed;
    struct status_poll ready;
    uint64_t actual[BLOCKS];
};
struct eeprom_trace {
    struct status_poll initial;
    struct single single[SINGLE];
    struct paced series;
    uint64_t original[BLOCKS], restored[BLOCKS], guard_before[2], guard_after[2];
    unsigned cart, singles, writes, dirty, restore_failed, verified;
    uint32_t failed;
};
static struct eeprom_trace *trace;
static volatile uint8_t *packet;

static uint64_t load_payload(unsigned index)
{
    volatile const uint8_t *const work = packet;
    uint64_t result = 0;
    for (unsigned i = 0; i < BLOCK_BYTES; ++i)
        result = (result << 8) | work[index + i];
    return result;
}

static void build_packet(unsigned opcode, unsigned block, uint64_t value)
{
    volatile uint8_t *const work = packet;
    for (unsigned i = 0; i < PIF_BYTES; ++i)
        work[i] = 0xff;
    for (unsigned i = 0; i < PIF_CART; ++i)
        work[i] = 0;
    const unsigned tx = opcode == EEPROM_STATUS ? 1 : opcode == EEPROM_READ ? 2 : 10;
    const unsigned rx = opcode == EEPROM_STATUS ? 3 : opcode == EEPROM_READ ? 8 : 1;
    work[PIF_CART] = tx;
    work[PIF_CART + 1] = rx;
    work[PIF_CART + 2] = opcode;
    if (tx >= 2)
        work[PIF_CART + 3] = block;
    if (opcode == EEPROM_WRITE)
        for (unsigned i = 0; i < BLOCK_BYTES; ++i)
            work[PIF_CART + 4 + i] = value >> (56 - 8 * i);
    work[PIF_CART + 2 + tx + rx] = 0xfe;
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
    build_packet(opcode, block, value);
    const bool complete = run_dma(&out->wr, SI_WR64B, origin) && run_dma(&out->rd, SI_RD64B, origin);
    volatile const uint8_t *const work = packet;
    out->flags = work[PIF_CART + 1];
    switch (opcode) {
        case EEPROM_STATUS:
            out->response = (uint32_t)work[7] << 16 | (uint32_t)work[8] << 8 | work[9];
            return complete && out->flags == 3;
        case EEPROM_READ:
            return complete && out->flags == BLOCK_BYTES;
        default:
            out->response = work[16];
            return complete && out->flags == 1;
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
    poll->device = device_type(poll->transfer.response);
    return complete && poll->device;
}

static bool wait_ready(uint32_t origin, struct single *run)
{
    const uint32_t start = TICKS_READ();
    do {
        struct status_poll poll = {0};
        if (!status(origin, &poll))
            return false;
        if (run && !run->polls++)
            run->first = poll;
        if (!(poll.transfer.response & EEPROM_BUSY)) {
            if (run)
                run->ready = poll;
            return true;
        }
        if (run) {
            ++run->busy_polls;
            run->last_busy = poll;
        }
    } while (TICKS_READ() - start < TICKS_FROM_MS(READY_MS));
    return false;
}

static bool read_block(unsigned block, uint64_t *value)
{
    struct exchange read = {0};
    if (!exchange(EEPROM_READ, block, 0, TICKS_READ(), &read))
        return false;
    *value = load_payload(8);
    return true;
}

static bool write_block(unsigned block, uint64_t value, uint32_t origin, struct exchange *out)
{
    return exchange(EEPROM_WRITE, block, value, origin, out) && out->response == 0;
}

static bool read_guards(uint64_t *guard)
{
    return read_block(FIRST_BLOCK - 1, &guard[0]) && read_block(FIRST_BLOCK + BLOCKS, &guard[1]);
}

static bool measure_single(struct eeprom_trace *t, unsigned trial)
{
    struct single *const run = &t->single[trial];
    run->expected = UINT64_C(0x67f4a8315b02cde0) ^ (UINT64_C(0x01132609043a1b77) * (trial + 1));
    if (run->expected == t->original[0])
        run->expected ^= 1;
    const uint32_t origin = TICKS_READ();
    t->dirty |= 1;
    if (!write_block(FIRST_BLOCK, run->expected, origin, &run->write)) {
        t->failed |= FAILED_WRITE;
        return false;
    }
    if (!wait_ready(origin, run) || !read_block(FIRST_BLOCK, &run->actual)) {
        t->failed |= FAILED_IO;
        return false;
    }
    if (run->actual != run->expected) {
        t->failed |= FAILED_DATA;
        return false;
    }
    return true;
}

static uint64_t series_word(unsigned index)
{
    return UINT64_C(0x2a10815cbe47d963) ^ (UINT64_C(0x0102070c0f211d3b) * (index % 4));
}

static void measure_series(struct eeprom_trace *t)
{
    struct paced *const run = &t->series;
    const uint32_t origin = TICKS_READ();
    for (unsigned i = 0; i < BLOCKS; ++i) {
        t->dirty |= 1u << i;
        ++t->writes;
        if (!write_block(FIRST_BLOCK + i, series_word(i), origin, &run->write[i])) {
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
    if (!status(origin, &run->ready) || (run->ready.transfer.response & EEPROM_BUSY)) {
        t->failed |= FAILED_IO;
        return;
    }
    for (unsigned i = 0; i < BLOCKS; ++i) {
        if (!read_block(FIRST_BLOCK + i, &run->actual[i])) {
            t->failed |= FAILED_IO;
            return;
        }
        if (run->actual[i] != series_word(i))
            t->failed |= FAILED_DATA;
    }
}

static void restore_blocks(struct eeprom_trace *t)
{
    t->restore_failed = 0;
    if (!wait_idle()) {
        t->restore_failed = t->dirty;
        return;
    }
    si[SI_STATUS] = 0;
    dma_barrier();
    for (unsigned i = 0; i < BLOCKS; ++i) {
        const unsigned bit = 1u << i;
        if (!(t->dirty & bit))
            continue;
        const unsigned block = FIRST_BLOCK + i;
        struct exchange wr = {0};
        const uint32_t origin = TICKS_READ();
        uint64_t restored;
        if (!wait_ready(origin, NULL) || !read_block(block, &restored)) {
            t->restore_failed |= bit;
            continue;
        }
        if (restored != t->original[i] &&
            (!write_block(block, t->original[i], origin, &wr) || !wait_ready(origin, NULL))) {
            t->restore_failed |= bit;
            continue;
        }
        if (read_block(block, &restored) && restored == t->original[i])
            t->dirty &= ~bit;
        else
            t->restore_failed |= bit;
    }
    t->verified = 0;
    for (unsigned i = 0; i < BLOCKS; ++i)
        if (read_block(FIRST_BLOCK + i, &t->restored[i]) && t->restored[i] == t->original[i])
            t->verified |= 1u << i;
    if (!read_guards(t->guard_after) || memcmp(t->guard_before, t->guard_after, sizeof t->guard_after))
        t->restore_failed |= 1u << BLOCKS;
}

static void release_eeprom(void)
{
    if (trace && trace->dirty)
        restore_blocks(trace);
    accu_overlap_si_restore();
}

__attribute__((cold)) static void eeprom_timing(struct accu_result *result)
{
    if (trace)
        memset(trace, 0, sizeof *trace);
    else
        trace = calloc(1, sizeof *trace);
    if (!trace) {
        accu_skip(result, 2);
        return;
    }
    packet = accu_si_claim_eeprom(result);
    if (!packet)
        return;
    accu_on_cleanup(release_eeprom);
    struct eeprom_trace *const t = trace;
    t->cart = (unsigned char)usb_getcart();
    if (!status(TICKS_READ(), &t->initial)) {
        if (t->initial.transfer.rd.irq.hi && (t->initial.transfer.flags & 0xc0u) == 0x80)
            accu_skip(result, 4);
        else
            accu_exact(result, FAILED_IO, 0);
        return;
    }
    if (!wait_ready(TICKS_READ(), NULL) || !read_guards(t->guard_before)) {
        accu_exact(result, FAILED_IO, 0);
        return;
    }
    if (memcmp(t->guard_before, marker, sizeof marker)) {
        accu_skip(result, 8);
        return;
    }
    for (unsigned i = 0; i < BLOCKS; ++i)
        if (!read_block(FIRST_BLOCK + i, &t->original[i])) {
            accu_exact(result, FAILED_IO, 0);
            return;
        }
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
    restore_blocks(t);
    if (t->restore_failed || t->verified != (1u << BLOCKS) - 1)
        t->failed |= FAILED_RESTORE;
    accu_exact(result, t->failed, 0);
}

static void emit_transfer(struct text_chunk *chunk, rdp_text_line emit, unsigned trial, unsigned phase,
                          const struct exchange *op)
{
    emit(chunk, "ACCU64/1 EEPRESP %u %u %02x %06x\n", trial, phase, op->flags, op->response);
    const struct dma *const directions[] = {&op->wr, &op->rd};
    for (unsigned d = 0; d < 2; ++d) {
        const struct dma *const m = directions[d];
        emit(chunk, "ACCU64/1 EEPDMA %u %u %u %u %u %u %u %04x %02x %02x\n",
             trial, phase, d, m->issue.lo, m->issue.hi, m->irq.lo, m->irq.hi, m->status, m->mi, m->ack);
    }
}

__attribute__((cold)) void accu_eeprom_timing_emit(struct text_chunk *chunk, rdp_text_line emit)
{
    if (!trace)
        return;
    const struct eeprom_trace *const t = trace;
    emit(chunk, "ACCU64/1 EEPENV %u %u %u %u %u %02x %02x %02x\n", EEPROM_TIMING_ID, t->cart, t->initial.device,
         FIRST_BLOCK, PACE_US, t->dirty, t->verified, t->restore_failed);
    emit_transfer(chunk, emit, 0, 0, &t->initial.transfer);
    for (unsigned i = 0; i < t->singles; ++i) {
        const struct single *const r = &t->single[i];
        emit(chunk, "ACCU64/1 EEPSINGLE %u %u %u %016llx %016llx\n", i, r->polls, r->busy_polls,
             (unsigned long long)r->expected, (unsigned long long)r->actual);
        emit_transfer(chunk, emit, i, 1, &r->write);
        if (r->polls)
            emit_transfer(chunk, emit, i, 2, &r->first.transfer);
        if (r->busy_polls)
            emit_transfer(chunk, emit, i, 3, &r->last_busy.transfer);
        if (r->ready.device) {
            emit_transfer(chunk, emit, i, 4, &r->ready.transfer);
            const struct bracket accepted = r->write.rd.irq;
            /* The sample could be taken anywhere in its command aperture. */
            emit(chunk, "ACCU64/1 EEPREADY %u %u %+d %+d\n", i, !!r->busy_polls,
                 r->busy_polls ? (int32_t)(r->last_busy.transfer.wr.issue.lo - accepted.hi) : 0,
                 (int32_t)(r->ready.transfer.rd.irq.hi - accepted.lo));
        }
    }
    for (unsigned i = 0; i < t->writes; ++i) {
        emit_transfer(chunk, emit, i, 5, &t->series.write[i]);
        emit(chunk, "ACCU64/1 EEPBLOCK %u %u %016llx %016llx\n", FIRST_BLOCK + i, t->series.wait_end[i],
             (unsigned long long)series_word(i), (unsigned long long)t->series.actual[i]);
    }
    if (t->series.elapsed) {
        emit_transfer(chunk, emit, 0, 6, &t->series.ready.transfer);
        const struct bracket first = t->series.write[0].wr.issue, last = t->series.write[BLOCKS - 1].rd.irq;
        emit(chunk, "ACCU64/1 EEPSERIES %u %u %u %u %u\n", t->series.elapsed, first.lo,
             first.hi, last.lo, last.hi);
    }
    if (t->singles) {
        for (unsigned i = 0; i < BLOCKS; ++i)
            emit(chunk, "ACCU64/1 EEPRESTORE %u %016llx %016llx\n", FIRST_BLOCK + i,
                 (unsigned long long)t->original[i], (unsigned long long)t->restored[i]);
        for (unsigned i = 0; i < 2; ++i)
            emit(chunk, "ACCU64/1 EEPGUARD %u %016llx %016llx\n", i,
                 (unsigned long long)t->guard_before[i], (unsigned long long)t->guard_after[i]);
    }
}

const struct accu_test accu_eeprom_timing_tests[] = {
    ACCU_ON_DEMAND(EEPROM_TIMING_ID, "si.eeprom.write-timing", eeprom_timing),
    {0},
};
