#include "probe_capture.h"
#include "boot_probe.h"

#include <usb.h>

struct raw_capture {
    unsigned id;
    const void *data;
    size_t bytes;
};
static struct raw_capture last, boot[ACCU_BOOT_PROBE_ROWS];

void accu_probe_clear(void)
{
    last.id = 0;
}

void accu_probe_capture(unsigned id, const void *data, size_t bytes)
{
    last = (struct raw_capture){id, data, bytes};
}

void accu_probe_capture_boot(unsigned id, const void *data, size_t bytes)
{
    boot[id - ACCU_BOOT_PROBE_FIRST] = (struct raw_capture){id, data, bytes};
}

bool accu_probe_write(unsigned id)
{
    const struct raw_capture *capture = &last;
    if (id >= ACCU_BOOT_PROBE_FIRST && id <= ACCU_BOOT_PROBE_LAST)
        capture = &boot[id - ACCU_BOOT_PROBE_FIRST];
    if (!id || id != capture->id)
        return false;
    usb_write(DATATYPE_RAWBINARY, capture->data, capture->bytes);
    return true;
}
