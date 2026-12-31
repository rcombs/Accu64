#ifndef ACCU_MI_LENGTH_SCORE_H
#define ACCU_MI_LENGTH_SCORE_H

#include <stdint.h>

enum {
    MI_LENGTH_MASK = 0x7f,
    MI_LENGTH_SELECTOR = 0x200,
    MI_LENGTH_BAD_INCOMING = 1,
    MI_LENGTH_BAD_PRIME = 2,
    MI_LENGTH_BAD_ARM = 4,
    MI_LENGTH_BAD_IMMEDIATE = 8,
    MI_LENGTH_BAD_STABLE = 16,
    MI_LENGTH_BAD_CLOSE = 32,
    MI_LENGTH_BAD_RESTORE = 64,
    MI_LENGTH_BAD_GUARD = 128,
    MI_LENGTH_BAD_IRQ = 256,
    MI_LENGTH_BAD_SETUP = 512,
};

struct mi_length_sample {
    uint32_t armed, immediate, stable, close_first, closed;
};

struct mi_length_row {
    uint32_t start, command, incoming, primed;
    struct mi_length_sample sample;
    uint32_t restored, settled, irq, guard_errors, failed;
};

static unsigned mi_length_grade(const struct mi_length_row *row, uint32_t original)
{
    const unsigned selected = row->command & 0x2000 ? MI_LENGTH_SELECTOR : 0;
    const unsigned armed = row->command & 0x1000 ? MI_LENGTH_SELECTOR : 0;
    /* Only the SDK's SET_INIT repeat loads a new length in these visits.
       Every INIT-clear command retains the established length. */
    const unsigned expected = row->start | selected;
    unsigned failed = 0;

    if (row->incoming != original)
        failed |= MI_LENGTH_BAD_INCOMING;
    if (row->primed != row->start)
        failed |= MI_LENGTH_BAD_PRIME;
    if (row->sample.armed != (row->start | armed))
        failed |= MI_LENGTH_BAD_ARM;
    if (row->sample.immediate != expected)
        failed |= MI_LENGTH_BAD_IMMEDIATE;
    if (row->sample.stable != expected)
        failed |= MI_LENGTH_BAD_STABLE;
    if (row->sample.close_first != row->start || row->sample.closed != row->start)
        failed |= MI_LENGTH_BAD_CLOSE;
    if (row->restored != original || row->settled != original)
        failed |= MI_LENGTH_BAD_RESTORE;
    if (row->guard_errors)
        failed |= MI_LENGTH_BAD_GUARD;
    if (row->irq & 0x21)
        failed |= MI_LENGTH_BAD_IRQ;
    return failed;
}

#endif
