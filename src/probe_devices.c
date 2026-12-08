#include "probe_devices.h"
#include "device_overlap.h"
#include "fault.h"
#include "rdp_test.h"
#include "rdp_vi.h"

#include <libdragon.h>

static volatile uint32_t *const vi = (void *)0xa4400000u;
static uint32_t saved_vi[14];

void accu_probe_save_video(void)
{
    for (unsigned i = 0; i < sizeof saved_vi / sizeof *saved_vi; ++i)
        saved_vi[i] = vi[i];
}

void accu_probe_restore_video(void)
{
    accu_vi_stop_scanout();
    for (unsigned i = 1; i < sizeof saved_vi / sizeof *saved_vi; ++i)
        if (i != 4)
            vi[i] = saved_vi[i];
    vi[4] = 0;
    vi[0] = saved_vi[0];
    __asm__ volatile("sync" ::: "memory");
}

static void restore_ai_video(void)
{
    accu_overlap_ai_restore();
    accu_probe_restore_video();
}

bool accu_probe_claim_ai_video(struct accu_result *result)
{
    if (!accu_overlap_ai_claim(result))
        return false;
    accu_probe_save_video();
    accu_on_cleanup(restore_ai_video);
    return true;
}

static void restore_rdp_video(void)
{
    accu_rdp_restore();
    accu_probe_restore_video();
}

bool accu_probe_claim_rdp_video(struct accu_result *result)
{
    if (!accu_rdp_claim(result))
        return false;
    accu_probe_save_video();
    accu_on_cleanup(restore_rdp_video);
    return true;
}

void accu_probe_clear_buffers(void *buffer, size_t bytes)
{
    memset(buffer, 0, bytes);
    data_cache_hit_writeback_invalidate(buffer, bytes);
}
