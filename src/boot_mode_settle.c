#include "boot_ipl3.h"
#include "boot_probe.h"

#define ACCU64_AUTO_SETTLE
#define ACCU_MODE_CAPTURE accu_boot_mode_settle_capture
#define ACCU_MODE_ID ACCU_BOOT_MODE_SETTLE
#define mode_observer mode_observer_settle
#define mode_observer_end mode_observer_settle_end
#include "../tests/rdram_mode_auto/suite_guest.inc"
