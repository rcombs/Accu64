#ifndef ACCU64_RSP_IRQ_H
#define ACCU64_RSP_IRQ_H

#include <stdint.h>

enum {
    RSP_IRQ_FAST = 292, RSP_IRQ_DELAYED, RSP_IRQ_SINGLE,
    RSP_IRQ_NO_DP, RSP_IRQ_DP_BEFORE, RSP_IRQ_DP_AFTER,
};
enum { RSP_IRQ_FIRST, RSP_IRQ_FIRST_ACK, RSP_IRQ_SECOND, RSP_IRQ_SECOND_ACK, RSP_IRQ_DRAINED, RSP_IRQ_SAMPLES };
enum { RSP_IRQ_DELIVERY_MAX = 3 };

struct rsp_irq_sample {
    uint32_t count_before, count_after, mi, status;
};

struct rsp_irq_delivery {
    uint32_t source;
    struct rsp_irq_sample post_ack;
};

struct rsp_irq_trace {
    uint32_t first_seen, ack_delay;
    struct rsp_irq_sample samples[RSP_IRQ_SAMPLES];
    struct rsp_irq_sample staged;
    volatile unsigned delivered;
    struct rsp_irq_delivery delivery[RSP_IRQ_DELIVERY_MAX];
};

const struct rsp_irq_trace *accu_rsp_irq_trace(unsigned id);

#endif
