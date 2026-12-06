#include <libdragon.h>
#include <usb.h>

#include "packet.h"

int main(void)
{
    const struct dpc_entry_packet *packet = UncachedAddr(&dpc_entry_report);
    if (packet->ready && usb_initialize())
        usb_write(DATATYPE_RAWBINARY, packet, sizeof *packet);
    for (;;) {}
}
