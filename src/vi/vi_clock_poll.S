/* Consecutive VI_CURRENT edges. The entire poll including the timeout
 * and return runs in a fixed scratch image. Only store completed brackets,
 * so even a cold store is between edges, outside both endpoint reads.
 * $4 = output, $5 = number of edges, $2 = completed. */
.section .rodata.vi_clock_poll,"a",@progbits
.balign 32
.set noreorder
.globl vi_clock_poll_image
vi_clock_poll_image:
    lui     $8, 0xa440
    lui     $9, 128                /* global limit, 2^23 Count */
    move    $2, $0
    mfc0    $10, $9
    lw      $11, 16($8)
    move    $12, $10
    andi    $11, $11, 1022
1:
    mfc0    $13, $9
    lw      $14, 16($8)
    mfc0    $15, $9
    andi    $14, $14, 1022
    subu    $24, $15, $10
    sltu    $24, $24, $9
    beqz    $24, 3f
     nop
    beq     $11, $14, 2f
     nop
    sw      $12, 0($4)             /* before final old-line read */
    sw      $15, 4($4)             /* after first new-line read */
    sw      $11, 8($4)
    sw      $14, 12($4)
    addiu   $4, $4, 16
    addiu   $2, $2, 1
    move    $11, $14
2:
    bne     $2, $5, 1b
     move   $12, $13
3:
    jr      $31
     nop
    .space  128 - (. - vi_clock_poll_image)
