#include "rdp_vi_retrace.h"

/* Keep the trace ahead of the alignment gap for the D-cache scratch area. */
struct title_queue_trace accu_retrace_title_queues[RETRACE_REPEATS][TITLE_ARMS];
