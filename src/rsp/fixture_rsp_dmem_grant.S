#include "rdp/rdp_startup.h"

    .section .text.accu64.after_scopes.final.50.dmem_grant_image,"ax",@progbits
    .set push
    .set noreorder
    .set noat
    .balign 32
    .globl accu_dmem_grant_sample, accu_dmem_grant_sample_end
    .globl accu_dmem_grant_release, accu_dmem_grant_read
/* a0 = observer address, a1 = wait from pre-release Count, a2 = result,
 * a3 = this image's cached address. Refill from inside the image so the
 * call and its return address cannot evict any of the sampled path. */
accu_dmem_grant_sample:
    .irp offset,0,32,64,96,128,160,192,224,256,288
    cache   0x14,\offset($a3)
    .endr
    lui     $t0,0xa404
    ori     $t0,$t0,0x0010
    ori     $t1,$zero,1
    .balign 32
    mfc0    $t2,$9
accu_dmem_grant_release:
    sw      $t1,0($t0)
    sync
    mfc0    $t1,$9
1:  mfc0    $t3,$9
    subu    $t3,$t3,$t2
    sltu    $t3,$t3,$a1
    bnez    $t3,1b
     nop
    .balign 32
    nop
    nop
    nop
    mfc0    $t3,$9
    lw      $t4,0($t0)
    mfc0    $t5,$9
    nop
    nop
    mfc0    $t6,$9
accu_dmem_grant_read:
    lw      $t7,0($a0)
    or      $t7,$t7,$zero
    mfc0    $t8,$9
    nop
    nop
    nop
    mfc0    $t9,$13
    .rept 11
    nop
    .endr
    mfc0    $v0,$9
    lw      $v1,0($t0)
    mfc0    $a1,$9
    sw      $t2,0($a2)
    sw      $t1,4($a2)
    sw      $t3,8($a2)
    sw      $t4,12($a2)
    sw      $t5,16($a2)
    sw      $t6,20($a2)
    sw      $t7,24($a2)
    sw      $t8,28($a2)
    sw      $t9,32($a2)
    sw      $v0,36($a2)
    sw      $v1,40($a2)
    jr      $ra
     sw     $a1,44($a2)
    .balign 32
accu_dmem_grant_sample_end:
    .set pop

    .section .rodata.accu64.after_scopes.final.50.dmem_grant_tagged,"a",@progbits
    .set push
    .set noreorder
    .set noat
    .balign 4
    .globl accu_dmem_grant_tagged, accu_dmem_grant_tagged_end
/* Publication control based on the original #1040 worker. The sole
 * additional instruction after each successor offer switches source
 * between 0x27a000 and 0x27a400. Both repeat the same geometry. */
accu_dmem_grant_tagged:
    lw      $1,RSP_STARTUP_INPUT($0)
    lw      $2,RSP_STARTUP_INPUT + 4($0)
    lw      $7,RSP_STARTUP_SUM($0)
    ori     $3,$0,RSP_STARTUP_DATA
    ori     $4,$0,2047
    mtc0    $3,$0
    mtc0    $1,$1
    mtc0    $4,$2
    beq     $7,$0,2f
     ori    $4,$0,RSP_STARTUP_BYTES - 1
1:  mfc0    $5,$5
    bne     $5,$0,1b
     nop
    mtc0    $3,$0
    mtc0    $2,$1
    mtc0    $4,$2
    xori    $2,$2,0x400
    addiu   $7,$7,-1
    bne     $7,$0,1b
     sw     $7,RSP_STARTUP_SUM($0)
2:  mfc0    $5,$6
    bne     $5,$0,2b
     nop
    ori     $4,$0,2048
3:  addiu   $4,$4,-1
    bne     $4,$0,3b
     nop
    break   0
accu_dmem_grant_tagged_end:
    .set pop
