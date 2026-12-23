/* Keep the CPU off RDRAM and VI throughout the short VLR1 scanouts.
 * Installed at vlr_wait. No stack, schedule, calls or data-cache accesses.
 * VR4300 User's Manual §6.3.3, CP0 Count increments every two clocks.
 * RCP VI_CURRENT reports two units per progressive line. */
.section .rodata.vlr_wait,"a",@progbits
.balign 32
.set noreorder
.globl vlr_wait_image
vlr_wait_image:
    lui     $8, 0xa440
    lui     $9, 16                 /* More than one NTSC field */
    mfc0    $10, $9
1:
    lw      $11, 16($8)
    andi    $11, $11, 1022
    addiu   $11, $11, -64
    beqz    $11, 2f
    mfc0    $12, $9
    subu    $12, $12, $10
    sltu    $12, $12, $9
    bnez    $12, 1b
    nop
    jr      $31
    move    $2, $0

    /* Enter at line 32. Even at +/-500 ppm this spans about 88
     * lines. The active lines are 80..86. The first iteration warms
     * both paths of the loop long before the first active line. */
2:
    lui     $9, 4
3:
    mfc0    $10, $9
    subu    $10, $10, $12
    sltu    $10, $10, $9
    bnez    $10, 3b
    nop

    /* Require a return to polling in the same field, after scanout. */
    lw      $11, 16($8)
    andi    $11, $11, 1022
    addiu   $11, $11, -200
    jr      $31
    sltiu   $2, $11, 100
    .space  128 - (. - vlr_wait_image)
