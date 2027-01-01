#include "word_checks.h"

/* A fault in the middle of a visit must also leave the trampoline's
 * disabled watch state in force. */
static void disarm(void)
{
    __asm__ volatile("mtc0 $zero,$18; mtc0 $zero,$19; nop; nop; nop" ::: "memory");
}

/* VR4300 User's Manual, WatchLo and WatchHi. Distinguish register
 * readback from the match logic in tests 3–9. Keep both registers
 * live only inside a single block with no data accesses. */
static void watch_masks(struct accu_result *r)
{
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    struct word_report *p = word_begin(2917);
    accu_on_cleanup(disarm);
    for (unsigned i = 0; i < 36; i++) {
        unsigned x = i == 0   ? 0
                     : i == 1 ? UINT32_MAX
                     : i == 2 ? 0x55555555
                     : i == 3 ? 0xaaaaaaaa
                              : 1u << (i - 4);
        unsigned hi, lo, saved_hi, saved_lo, after_hi, after_lo;
        __asm__ volatile(".set push\n.set noreorder\n"
                         "mfc0 %0,$18; mfc0 %1,$19; nop; nop; nop\n"
                         "mtc0 %6,$19; mtc0 %6,$18; nop; nop; nop\n"
                         "mfc0 %2,$18; mfc0 %3,$19; nop; nop; nop\n"
                         "mtc0 %0,$18; mtc0 %1,$19; nop; nop; nop\n"
                         "mfc0 %4,$18; mfc0 %5,$19; nop; nop; nop\n.set pop"
                         : "=&r"(saved_lo), "=&r"(saved_hi), "=&r"(lo), "=&r"(hi), "=&r"(after_lo),
                           "=&r"(after_hi)
                         : "r"(x)
                         : "memory");
        word_expect(p, i, 32, lo, x & 0xfffffffbu);
        word_expect(p, i, 33, hi, x & 15);
        word_expect(p, i, 34, after_lo, saved_lo);
        word_expect(p, i, 35, after_hi, saved_hi);
    }
    word_finish(r, p);
}
ACCU_TEST_TABLE(accu_watch_mask_tests) = {
    {2917, "cpu.watch.write-masks", watch_masks, .flags = ACCU_TEST_QUIET, .emit = word_emit}, {0}};
