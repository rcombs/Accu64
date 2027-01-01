#include "word_checks.h"
#include "probe_devices.h"

static volatile uint32_t *const addr = (void *)0xa4400038u;
static uint32_t saved;

static void restore(void)
{
    *addr = saved;
    accu_probe_restore_video();
}

/* N64brew Video Interface rev 5791, VI_TEST_ADDR. Existing staged
 * writes exercise valid slot numbers. Stop scanout and check which
 * high address bits survive independently of line-buffer contents. */
static void address_mask(struct accu_result *r)
{
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    struct word_report *p = word_begin(2918);
    accu_probe_save_video();
    accu_on_cleanup(accu_probe_restore_video);
    /* A cold scope can enter before display initialization. Supply
     * sync geometry for the empty field instead of inheriting it. */
    bool ready = accu_probe_quiet_ntsc_video();
    word_expect(p, 0xffff, 0, ready, 1);
    if (!ready) {
        word_finish(r, p);
        return;
    }
    saved = *addr;
    accu_on_cleanup(restore);
    for (unsigned i = 0; i < 160; i++) {
        unsigned x = i < 128 ? (0xffffff80 | i) : 1u << (i - 128);
        *addr = 0;
        word_expect(p, i, 32, *addr, 0);
        *addr = x;
        word_expect(p, i, 33, *addr, x & 127);
    }
    *addr = saved;
    word_expect(p, 0xffff, 34, *addr, saved);
    accu_on_cleanup(accu_probe_restore_video);
    word_finish(r, p);
}
ACCU_TEST_TABLE(accu_vi_port_mask_tests) = {
    {2918, "vi.test-addr.write-mask", address_mask, .flags = ACCU_TEST_QUIET, .emit = word_emit},
    {0}};
