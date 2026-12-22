#include "boot_ipl3.h"
#include "boot_probe.h"

#define ACCU64_AUTO_SETTLE
#define ACCU64_AUTO_ACCESS
#define ACCU_MODE_CAPTURE accu_boot_mode_access_capture
#define ACCU_MODE_ID ACCU_BOOT_MODE_ACCESS
#define mode_observer mode_observer_access
#define mode_observer_end mode_observer_access_end
#include "../../tests/rdram_mode_auto/guest.c"
