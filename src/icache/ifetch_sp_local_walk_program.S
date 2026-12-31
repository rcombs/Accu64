#include "ifetch_count_reset_layout.h"
#include "ifetch_dmem_copy_layout.h"
#include "ifetch_sp_local_walk_layout.h"

    .set push
    .set noreorder
    .set noat
    .section .rodata.ifetch_sp_local_walk,"a",@progbits
    .globl slw_images, slw_shams
    .balign 32
slw_images:

    /* The delay-slot store and the independent ALU swap positions.
       The branch, target, operand addresses and count stay fixed.
       VR4300 UM §4.3 describes the load delay and §6.3.3 Count. */
    .macro slw_loop extra, early
.Limage\@:
    lui     $t2,0xa400
    lw      $t7,(SCR_DMEM & 0xffff)+DCC_CONFIG_OFF($t2)
    ori     $t2,$t2,DCC_SOURCE & 0xffff
    ori     $t0,$zero,SCR_TAG
    ori     $t1,$zero,0
    .org .Limage\@+SLW_LOAD_OFF-12
    mfc0    $v1,$9
    nop
    nop
1:
    lw      $t0,0($t2)
    addiu   $t2,$t2,4
    .if \extra
    addiu   $t1,$t1,1
    .endif
    .if \early
    sw      $t2,(DCC_DEST-DCC_SOURCE-4)($t2)
    .else
    or      $t1,$t1,$zero
    .endif
    bne     $t2,$t7,1b
    .if \early
     or     $t1,$t1,$zero
    .else
     sw     $t2,(DCC_DEST-DCC_SOURCE-4)($t2)
    .endif
    /* The five-slot exit passes one padding instruction on its final
       trip only, so both shapes close at the same PCs. */
    .org .Limage\@+SLW_CLOSE_OFF
    mfc0    $v0,$9
    sync
    mfc0    $t9,$9
    move    $a3,$t2
    jr      $ra
     move   $a2,$t0
    .org .Limage\@+SLW_IMAGE_BYTES
    .endm

    slw_loop 0, 0
    slw_loop 0, 1
    slw_loop 1, 0
    slw_loop 1, 1

slw_shams:
    or      $t0,$t0,$zero
    or      $t1,$t1,$zero
    .set pop
