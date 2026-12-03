#ifndef ACCU64_RSP_IRQ_H
#define ACCU64_RSP_IRQ_H

#include <stdint.h>

enum { RSP_IRQ_FAST = 292, RSP_IRQ_DELAYED, RSP_IRQ_SINGLE };
enum { RSP_IRQ_FIRST, RSP_IRQ_FIRST_ACK, RSP_IRQ_SECOND, RSP_IRQ_SECOND_ACK, RSP_IRQ_DRAINED, RSP_IRQ_SAMPLES };

struct rsp_irq_sample {
    uint32_t count_before, count_after, mi, status;
};

struct rsp_irq_trace {
    uint32_t first_seen, ack_delay;
    struct rsp_irq_sample samples[RSP_IRQ_SAMPLES];
};

const struct rsp_irq_trace *accu_rsp_irq_trace(unsigned id);

#endif
