#include "rdp/rdp_vi_retrace.h"

/* The linker places this trace before the fixed D-cache scratch slot. */
struct title_queue_trace accu_retrace_title_queues[RETRACE_REPEATS][TITLE_ARMS];
