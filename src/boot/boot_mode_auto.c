#include "boot_ipl3.h"
#include "boot_probe.h"

#define ACCU_MODE_CAPTURE accu_boot_mode_auto_capture
#define ACCU_MODE_ID ACCU_BOOT_MODE_AUTO
#define mode_observer mode_observer_auto
#define mode_observer_end mode_observer_auto_end
#include "../../tests/rdram_mode_auto/guest.c"

uint32_t accu_boot_mode_restore(unsigned slot)
{
    if (!report.ready || slot >= SLOTS || slot >= report.tested ||
        !(report.installed & (1u << slot)))
        return 0;
    const uint32_t word = report.chips[slot].restore;
    return (word & ~((uint32_t)CURRENT)) == AUTO_MODE ? word : 0;
}
