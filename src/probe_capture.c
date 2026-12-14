#include "probe_capture.h"
#include "test_policy.h"

#include <usb.h>

struct raw_capture {
    unsigned id;
    const void *data;
    size_t bytes;
};


static struct raw_capture last;
void accu_probe_clear(void)
{
    last.id = 0;
}

void accu_probe_capture(unsigned id, const void *data, size_t bytes)
{
    last = (struct raw_capture){id, data, bytes};
}

const void *accu_probe_data(unsigned id, size_t *bytes)
{
    const struct raw_capture *capture = &last;
    const struct accu_test *test = accu_test_find(id);
    if (test && test->meta && test->meta->capture)
        return test->meta->capture(id, bytes);
    if (!id || id != capture->id)
        return NULL;
    *bytes = capture->bytes;
    return capture->data;
}

bool accu_probe_write(unsigned id)
{
    size_t bytes;
    const void *data = accu_probe_data(id, &bytes);
    if (!data)
        return false;
    usb_write(DATATYPE_RAWBINARY, data, bytes);
    return true;
}
