#ifndef ACCU64_MANUAL_CAPTURE_H
#define ACCU64_MANUAL_CAPTURE_H

#include <stdbool.h>
#include <stdint.h>

enum accu_capture_stop {
    ACCU_CAPTURE_RUNNING,
    ACCU_CAPTURE_CAP,
    ACCU_CAPTURE_BUTTON,
    ACCU_CAPTURE_USB,
    ACCU_CAPTURE_FAULT,
};

enum accu_capture_stop accu_capture_poll(void);
void accu_capture_progress(unsigned id, unsigned elapsed, unsigned duration,
                           unsigned samples, int32_t ppb);

#endif
