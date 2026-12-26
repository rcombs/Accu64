#include "accu64.h"
#include "flashcart.h"
#include "report.h"
#include "test_policy.h"

#include <dma.h>
#include <n64sys.h>
#include <usb.h>

enum {
    DRIVE64_MAGIC = 0x55444556,
    DRIVE64_CI = 0x18000000,
    DRIVE64_IDENTIFIER = DRIVE64_CI + 0x02ec,
    ED_VERSION = 0x1f800014,
    ED_USB_STATUS = 0x1f800004,
    ED_KEY = 0x1f808004,
    ED_UNLOCK = 0xaa55,
    ED_V25 = 0xed640007,
    ED_V3 = 0xed640008,
    ED_X = 0xed640013,
    SC64_MAGIC = 0x53437632,
    SC64_COMMAND = 0x1fff0000,
    SC64_DATA0 = 0x1fff0004,
    SC64_DATA1 = 0x1fff0008,
    SC64_IDENTIFIER = 0x1fff000c,
    SC64_BUSY = 1u << 31,
    SC64_ERROR = 1u << 30,
    SC64_VERSION_GET = 'V',
    SC64_USB_READ_STATUS = 'u',
    SC64_USB_WRITE_STATUS = 'U',
    SC64_USB_READ_BUSY = 1u << 31,
    SC64_USB_WRITE_BUSY = 1u << 31,
};

static struct accu_cart_identity boot_cart = {
    .usb_status = UINT32_MAX,
    .hardware_revision = UINT32_MAX,
    .firmware_version = UINT32_MAX,
    .firmware_revision = UINT32_MAX,
};

const struct accu_cart_identity *accu_boot_cart_identity(void)
{
    return &boot_cart;
}

bool accu_flashcart_relock(void)
{
    const uint32_t signature = boot_cart.signature;
    if ((signature != ED_V3 && signature != ED_X) || io_read(ED_VERSION) != signature)
        return false;

    io_write(ED_KEY, 0);
    return true;
}

bool accu_flashcart_unlock(void)
{
    /* Restore the register window without touching a powered-off USB FIFO. */
    io_write(ED_KEY, ED_UNLOCK);
    return io_read(ED_VERSION) == boot_cart.signature;
}

static bool sc64_command(unsigned command, uint32_t start, uint32_t timeout)
{
    if (io_read(SC64_COMMAND) & SC64_BUSY)
        return false;
    io_write(SC64_COMMAND, command);
    uint32_t status;
    while ((status = io_read(SC64_COMMAND)) & SC64_BUSY) {
        if ((uint32_t)(TICKS_READ() - start) >= timeout)
            return false;
    }
    return !(status & SC64_ERROR);
}

bool accu_sc64_wait_usb_write(void)
{
    const uint32_t start = TICKS_READ();
    const uint32_t timeout = TICKS_FROM_MS(1500);
    do {
        if (!sc64_command(SC64_USB_WRITE_STATUS, start, timeout))
            return false;
        if (!(io_read(SC64_DATA0) & SC64_USB_WRITE_BUSY))
            return true;
    } while ((uint32_t)(TICKS_READ() - start) < timeout);
    return false;
}

bool accu_sc64_usb_read_pending(void)
{
    if (!sc64_command(SC64_USB_READ_STATUS, TICKS_READ(), TICKS_FROM_MS(10)))
        return false;

    const uint32_t status = io_read(SC64_DATA0);
    const unsigned type = status & 0xff;
    const uint32_t size = io_read(SC64_DATA1) & 0x00ffffffu;
    return !(status & SC64_USB_READ_BUSY) && type >= DATATYPE_TEXT && type <= DATATYPE_RDBPACKET && size;
}

static void capture_sc64_firmware(void)
{
    if (sc64_command(SC64_VERSION_GET, TICKS_READ(), TICKS_FROM_MS(100))) {
        boot_cart.firmware_version = io_read(SC64_DATA0);
        boot_cart.firmware_revision = io_read(SC64_DATA1);
    }
}

static void capture_boot_flashcart(void)
{
    if (accu_boot_flashcart == CART_64DRIVE) {
        if (io_read(DRIVE64_IDENTIFIER) == DRIVE64_MAGIC) {
            boot_cart.signature = DRIVE64_MAGIC;
            boot_cart.hardware_revision = io_read(DRIVE64_CI + 0x02f0) & 0xffff;
            boot_cart.firmware_version = io_read(DRIVE64_CI + 0x02fc) & 0xffff;
        }
        return;
    }

    if (accu_boot_flashcart == CART_SC64) {
        if (io_read(SC64_IDENTIFIER) == SC64_MAGIC) {
            boot_cart.signature = SC64_MAGIC;
            capture_sc64_firmware();
        }
        return;
    }

    /* The pinned USB detector leaves EverDrive registers unlocked even if
     * USB power was absent. Accept only documented version words. */
    uint32_t version = io_read(ED_VERSION);
    if (version == ED_V25 || version == ED_V3 || version == ED_X) {
        boot_cart.signature = version;
        boot_cart.hardware_revision = version & 0xffff;
    }
    if (version == ED_V3 || version == ED_X)
        boot_cart.usb_status = io_read(ED_USB_STATUS);
}

/* These rows describe the cartridge seen during startup. Report the saved
 * identification and version fields as observations so a different firmware
 * revision is not a test failure. */
static void observe_signature(struct accu_result *result)
{
    accu_observe(result, boot_cart.signature);
}

static void observe_usb_status(struct accu_result *result)
{
    accu_observe(result, boot_cart.usb_status);
}

static void observe_hardware_revision(struct accu_result *result)
{
    accu_observe(result, boot_cart.hardware_revision);
}

static void observe_firmware_version(struct accu_result *result)
{
    accu_observe(result, boot_cart.firmware_version);
}

static void observe_firmware_revision(struct accu_result *result)
{
    accu_observe(result, boot_cart.firmware_revision);
}

const struct accu_test_service accu_flashcart_service = {
    .order = 6, .after_usb_init = capture_boot_flashcart,
};

const struct accu_test_meta accu_flashcart_meta = {.service = &accu_flashcart_service};

ACCU_TEST_TABLE(accu_flashcart_tests) = {
    {195, "boot.flashcart.signature", observe_signature, .observation = true, .meta = &accu_flashcart_meta},
    {196, "boot.flashcart.usb-status", observe_usb_status, .observation = true},
    {197, "boot.flashcart.hardware-revision", observe_hardware_revision, .observation = true},
    {198, "boot.flashcart.firmware-version", observe_firmware_version, .observation = true},
    {199, "boot.flashcart.firmware-revision", observe_firmware_revision, .observation = true},
    {0},
};
