static volatile uint32_t *const vi = (void *)0xa4400000u, *const ai = (void *)0xa4500000u;
static volatile const uint32_t *const dp = (void *)0xa4100000u, *const sp = (void *)0xa4040010u;
static volatile const uint32_t *const mi = (void *)0xa4300008u, *const pi = (void *)0xa4600010u;
static volatile const uint32_t *const si = (void *)0xa4800018u, *const ri = (void *)0xa4700010u;

#define framebuffer ((uint16_t *)ACCU_SCRATCH(zero_bank_scan))
#define target_ptr ((uint32_t *)ACCU_SCRATCH(zero_bank_target) + GUARDS)
#define alias_ptr ((uint32_t *)ACCU_SCRATCH(zero_bank_alias))

struct devices {
    uint32_t sp, dpc, start, end, current, clock, cmd_busy, pipe_busy, ai_len, ai_status, pi, si, mi;
};
#include "../../tests/dcache_zero_vi/quiet-vi.inc"

struct video {
    uint32_t control, origin, width, v_sync, h_sync, leap, h_start, v_start, x_scale, y_scale, refresh, beam;
};

static ACCU_QUIET_VI_CODE struct video read_video(void)
{
    return (struct video){vi[0], vi[1], vi[2], vi[6], vi[7], vi[8], vi[9], vi[10], vi[12], vi[13], *ri, vi[4]};
}
