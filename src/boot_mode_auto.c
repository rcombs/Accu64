#include "boot_ipl3.h"
#include "boot_probe.h"

#define ACCU_MODE_CAPTURE accu_boot_mode_auto_capture
#define ACCU_MODE_ID ACCU_BOOT_MODE_AUTO
#define mode_observer mode_observer_auto
#define mode_observer_end mode_observer_auto_end
#include "../tests/rdram_mode_auto/suite_guest.inc"
