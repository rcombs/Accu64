#include "probe_capture.h"
#include "boot_probe.h"

#include <usb.h>

struct raw_capture {
    unsigned id;
    const void *data;
    size_t bytes;
};
enum cache_short_profile accu_cache_short_profile;
bool accu_frozen_queue_latches;
bool accu_index_writeback_paired;
bool accu_index_writeback_rsp;
uint8_t accu_dcache_zero_profile;
enum pi_serial_profile accu_pi_serial_profile;
bool accu_rdp_textured_z_modes;

static struct raw_capture last, boot[ACCU_BOOT_PROBE_ROWS];
uint32_t accu_load_pipe_plan = 224;

bool accu_load_pipe_select_plan(uint32_t plan)
{
    const unsigned delay = plan & 0xffff;
    const unsigned limit = plan & 0x10000 ? 16384 : 384;
    const bool short_scope = plan == ACCU_RDP_SHORT_TMEM || plan == ACCU_RDP_SHORT_FULLSYNC ||
                             plan - ACCU_RDP_SHORT_FREEZE <= ACCU_RDP_SHORT_RESTART_OFFER - ACCU_RDP_SHORT_FREEZE ||
                             plan == ACCU_RDP_SHORT_PRODUCER;
    if (!short_scope && plan && (!delay || delay >= limit || (plan & 0x00fe0000) || plan >> 24 > 3))
        return false;
    accu_load_pipe_plan = plan ? plan : 224;
    return true;
}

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

const void *accu_probe_data(unsigned id, size_t *bytes)
{
    const struct raw_capture *capture = &last;
    if (id >= ACCU_BOOT_PROBE_FIRST && id <= ACCU_BOOT_PROBE_LAST)
        capture = &boot[id - ACCU_BOOT_PROBE_FIRST];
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
