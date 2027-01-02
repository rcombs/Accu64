#ifndef ACCU64_PROBE_DEVICES_H
#define ACCU64_PROBE_DEVICES_H

#include "accu64.h"

void accu_probe_save_video(void);
void accu_probe_restore_video(void);
void accu_probe_restore_video_preserve_vi_irq(void);
bool accu_probe_quiet_video(void);
bool accu_probe_quiet_ntsc_video(void);
/* Use after the fixture has already crossed an empty field. */
void accu_probe_park_ntsc_video(void);
bool accu_probe_claim_ai_video(struct accu_result *);
bool accu_probe_claim_rdp_video(struct accu_result *);
bool accu_probe_claim_rdp_ai_video(struct accu_result *);
bool accu_probe_claim_sp_video(struct accu_result *);
void accu_probe_restore_sp_video(void);
void accu_probe_restore_sp_video_preserve_vi_irq(void);
bool accu_probe_claim_rdp_sp_video(struct accu_result *);
bool accu_probe_claim_rdp_sp_ram_video(struct accu_result *);
void accu_probe_restore_rdp_sp_video(void);
void accu_probe_clear_buffers(void *, size_t);

/* A probe's zero-initialized buffers can share the scratch arena with
 * other probes, up to the separately reserved RAW packet. */
#define ACCU_PROBE_BUFFER(name) __attribute__((section(".accu64_probe_" #name)))
#define ACCU_PROBE_CLEAR_BUFFERS(name) do { \
    extern uint8_t accu_probe_##name##_start[], accu_probe_##name##_end[]; \
    accu_probe_clear_buffers(accu_probe_##name##_start, \
        (uintptr_t)accu_probe_##name##_end - (uintptr_t)accu_probe_##name##_start); \
} while (0)

#endif
