#include "probe_devices.h"
#include "contention/device_overlap.h"
#include "fault.h"
#include "rdp/rdp_test.h"
#include "rdp/rdp_vi.h"
#include "rdram_fixtures.h"

#include <rdk.h>

static volatile uint32_t *const vi = (void *)0xa4400000u;
static volatile uint32_t *const sp = (void *)0xa4040000u;
static volatile uint32_t *const sp_memory = (void *)0xa4000000u;
static volatile uint32_t *const mi_mask = (void *)0xa430000cu;
static uint32_t saved_vi[14];
/* Device restoration can run alongside a full-size scratch packet. */
static uint32_t saved_sp_memory[2048] __attribute__((section(".accu64_trace_saved_sp"), aligned(64)));
static __typeof__(saved_sp_memory) saved_sp_layout ACCU_TRACE_LAYOUT __attribute__((used));
static uint32_t saved_mem_addr, saved_dram_addr;
static uint32_t saved_mi_mask;

void accu_probe_save_video(void)
{
    for (unsigned i = 0; i < sizeof saved_vi / sizeof *saved_vi; ++i)
        saved_vi[i] = vi[i];
}

static void restore_video(bool acknowledge_vi)
{
    accu_vi_stop_scanout();
    for (unsigned i = 1; i < sizeof saved_vi / sizeof *saved_vi; ++i)
        if (i != 4)
            vi[i] = saved_vi[i];
    if (acknowledge_vi)
        vi[4] = 0;
    vi[0] = saved_vi[0];
    __asm__ volatile("sync" ::: "memory");
}

void accu_probe_restore_video(void)
{
    restore_video(true);
}

void accu_probe_restore_video_preserve_vi_irq(void)
{
    restore_video(false);
}

bool accu_probe_quiet_video(void)
{
    const uint32_t control = vi[0];
    if (!accu_vi_start_scanout((control & 3) ? control : 0x13016, 0, 0x03ff0000))
        return false;
    accu_vi_stop_scanout();
    return true;
}

static void set_ntsc_video_timing(void)
{
    /* The preceding test may have left VI stopped without usable sync geometry. */
    vi[0] = 0;
    vi[5] = 0x03e52239;
    vi[6] = 525;
    vi[7] = 3093;
    vi[8] = 0x0c150c15;
}

bool accu_probe_quiet_ntsc_video(void)
{
    set_ntsc_video_timing();
    __asm__ volatile("sync" ::: "memory");
    return accu_probe_quiet_video();
}

void accu_probe_park_ntsc_video(void)
{
    set_ntsc_video_timing();
    vi[9] = 0;
    vi[10] = 0x03ff0000u;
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

static void restore_rdp_ai_video(void)
{
    accu_rdp_restore();
    restore_ai_video();
}

bool accu_probe_claim_rdp_ai_video(struct accu_result *result)
{
    if (!accu_rdp_claim(result) || !accu_probe_claim_ai_video(result))
        return false;
    accu_on_cleanup(restore_rdp_ai_video);
    return true;
}

static void restore_sp_video(bool restore_dma_addresses, bool acknowledge_vi)
{
    sp[4] = SP_WSTATUS_SET_HALT;
    const uint32_t start = TICKS_READ();
    while ((sp[5] | sp[6]) && TICKS_READ() - start < TICKS_FROM_MS(20)) {}
    if (!(sp[5] | sp[6])) {
        for (unsigned i = 0; i < sizeof saved_sp_memory / sizeof *saved_sp_memory; ++i)
            sp_memory[i] = saved_sp_memory[i];
        if (restore_dma_addresses) {
            sp[0] = saved_mem_addr;
            sp[1] = saved_dram_addr;
        }
    }
    accu_overlap_sp_restore();
    restore_video(acknowledge_vi);
}

void accu_probe_restore_sp_video(void)
{
    restore_sp_video(true, true);
}

void accu_probe_restore_sp_video_preserve_vi_irq(void)
{
    restore_sp_video(true, false);
}

bool accu_probe_claim_sp_video(struct accu_result *result)
{
    if (!accu_overlap_sp_claim(result))
        return false;
    accu_probe_save_video();
    saved_mem_addr = sp[0];
    saved_dram_addr = sp[1];
    for (unsigned i = 0; i < sizeof saved_sp_memory / sizeof *saved_sp_memory; ++i)
        saved_sp_memory[i] = sp_memory[i];
    accu_on_cleanup(accu_probe_restore_sp_video);
    return true;
}

static void restore_rdp_sp_video(bool restore_dma_addresses)
{
    accu_rdp_restore();
    restore_sp_video(restore_dma_addresses, true);
    uint32_t mask = 0;
    for (unsigned i = 0; i < 6; ++i)
        mask |= (saved_mi_mask & (1u << i) ? 2u : 1u) << (2 * i);
    *mi_mask = mask;
}

void accu_probe_restore_rdp_sp_video(void)
{
    restore_rdp_sp_video(true);
}

bool accu_probe_claim_rdp_sp_video(struct accu_result *result)
{
    saved_mi_mask = *mi_mask;
    if (!accu_probe_claim_rdp_video(result) || !accu_probe_claim_sp_video(result))
        return false;
    accu_on_cleanup(accu_probe_restore_rdp_sp_video);
    return true;
}

static void restore_rdp_sp_ram_video(void)
{
    /* Address readback reports the completed cursor. Writing it back
       would change the pending address of a probe that only used RAM. */
    restore_rdp_sp_video(false);
}

bool accu_probe_claim_rdp_sp_ram_video(struct accu_result *result)
{
    if (!accu_probe_claim_rdp_sp_video(result))
        return false;
    accu_on_cleanup(restore_rdp_sp_ram_video);
    return true;
}

void accu_probe_clear_buffers(void *buffer, size_t bytes)
{
    memset(buffer, 0, bytes);
    data_cache_hit_writeback_invalidate(buffer, bytes);
}
