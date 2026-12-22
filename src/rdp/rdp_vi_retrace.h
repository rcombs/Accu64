#ifndef ACCU64_RDP_VI_RETRACE_H
#define ACCU64_RDP_VI_RETRACE_H

#include "accu64.h"
#include "rdp_vi.h"

enum { RETRACE_REPEATS = 3, TITLE_ARMS = 4 };

struct receive_vi_event {
    struct rdp_vi_bracket raw, handler;
    uint32_t mi, beam, before, after, posted, dropped;
};

struct receive_queue_trace {
    struct receive_vi_event vi[3];
    struct rdp_vi_bracket end, dp, receive, consume;
    uint32_t phase, launch_vi, offer_vi, entry, entry_vi, entry_mi, entry_status, receive_vi;
    uint32_t before, after, taken, next_token, dp_mi, dp_status, dp_current, dp_ack, dp_after_ack, post;
    uint32_t failed;
};

/* The prior RDP completion is ready before either CPU workload starts. */
enum { TITLE_START_PHASE = 490, TITLE_SHORT = 2, TITLE_LONG = 10 };
enum { TITLE_BEFORE, TITLE_AFTER, TITLE_PHASES };

struct title_queue_trace {
    struct receive_queue_trace queue;
    struct rdp_vi_bracket work[TITLE_PHASES], second_receive;
    uint32_t build_count[TITLE_PHASES], built[TITLE_PHASES], ready;
};

extern struct title_queue_trace accu_retrace_title_queues[RETRACE_REPEATS][TITLE_ARMS];

#endif
