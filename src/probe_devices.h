#ifndef ACCU64_PROBE_DEVICES_H
#define ACCU64_PROBE_DEVICES_H

#include "accu64.h"

void accu_probe_save_video(void);
void accu_probe_restore_video(void);
bool accu_probe_claim_ai_video(struct accu_result *);
bool accu_probe_claim_rdp_video(struct accu_result *);

#endif
