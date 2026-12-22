.set noreorder
.set noat

#include "../../tests/sp_rdlen_reuse/layout.h"

.section .rodata
.balign 8
.global producer, producer_end
producer:
    lw      $8, IN_WRITES($zero)
    lw      $9, IN_MEM($zero)
    lw      $10, IN_DRAM($zero)
    lw      $11, IN_LEN($zero)

    andi    $12, $8, 1
    beqz    $12, 1f
     andi   $13, $8, 2
    mtc0    $9, $0
1:
    beqz    $13, 2f
     nop
    mtc0    $10, $1
2:
    bltz    $11, 4f
     nop
    mtc0    $11, $2
3:
    mfc0    $12, $6
    bnez    $12, 3b
     nop
4:
    break
producer_end:
