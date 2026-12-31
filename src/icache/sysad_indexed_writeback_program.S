#include "sysad_indexed_writeback_layout.h"
#include "cpu/count_phase_gate.inc"

    .set noreorder
    .set noat
    .section .rodata,"a",@progbits
    .balign 32
    .globl accu_ivw_image, accu_ivw_end, accu_ivw_issue, accu_ivw_post
    .globl accu_ivw_close, accu_ivw_record, accu_ivw_ops
    .globl accu_ivw_post_address, accu_ivw_post_value

    .macro ivw_triplet first,second,third
    mfc0    \first,$9
    nop
    nop
    mfc0    \second,$9
    nop
    nop
    mfc0    \third,$9
    .endm

    .macro ivw_tag offset
    mfc0    $t6,$28
    mfc0    $t7,$29
    cache   0x05,0($a2)
    nop
    nop
    mfc0    $t3,$28
    sw      $t3,\offset($a0)
    mtc0    $t6,$28
    mtc0    $t7,$29
    .endm

accu_ivw_image:
    /* Stage the sole cached victim before the BANK epoch. Leave a
       distinguishable backing word at each offset of the same line. */
    lw      $a3,IVW_PHASE($a0)
    li      $a2,SRV_VICTIM
    lw      $t1,IVW_DIRTY($a0)
    lw      $t0,0($a2)
    beqz    $t1,.Livw_backing
     nop
    li      $t0,IVW_DIRTY_WORD
    sw      $t0,0($a2)
    addiu   $t1,$t0,1
    sw      $t1,4($a2)
    addiu   $t1,$t0,2
    sw      $t1,8($a2)
    addiu   $t1,$t0,3
    sw      $t1,12($a2)
.Livw_backing:
    li      $t2,SRV_VICTIM_BUS
    li      $t0,IVW_MARKER
    sw      $t0,0($t2)
    addiu   $t1,$t0,1
    sw      $t1,4($t2)
    addiu   $t1,$t0,2
    sw      $t1,8($t2)
    addiu   $t1,$t0,3
    sw      $t1,12($t2)
    ivw_tag IVW_TAGS
accu_ivw_post_address:
    lui     $a1,0xa400
    ori     $a1,$a1,0x0a00
accu_ivw_post_value:
    lui     $v1,(SRW_PATTERN>>16)&0xffff
    ori     $v1,$v1,SRW_PATTERN&0xffff
    li      $v0,0xa4300004

    li      $t0,IVW_CODE
    addiu   $t1,$t0,accu_ivw_end-accu_ivw_image
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop

    /* The SRW1 rising BANK bracket and quiet age precede the one
       uncached row primer. There are no data accesses in the timed
       window except the selected store, CACHE and follower. */
    lui     $t1,0xa470
    lui     $t2,1
    move    $t5,$t2
    mfc0    $t8,$9
    addiu   $t8,$t8,24000
    addiu   $t8,$t8,SRW_BANK_WAIT-24000
    mfc0    $t6,$9
2:  mfc0    $t0,$9
    lw      $t7,16($t1)
    mfc0    $t3,$9
    xor     $t4,$t5,$t7
    bne     $t4,$t2,3f
     and    $t4,$t7,$t2
    bnez    $t4,4f
     nop
3:  subu    $t4,$t3,$t8
    move    $t5,$t7
    bgez    $t4,.Livw_exit
     move   $t6,$t0
    .rept 32
    nop
    .endr
    b       2b
     nop
4:  sw      $t6,IVW_BANK($a0)
    sw      $t3,IVW_BANK+4($a0)
    sw      $t7,IVW_BANK+8($a0)
    addiu   $t3,$t3,SRW_AGE
5:  mfc0    $t0,$9
    subu    $t0,$t0,$t3
    bltz    $t0,5b
     nop
    lw      $t0,IVW_PRIME($a0)
    lw      $t2,IVW_ORIGIN($a0)
    lw      $t5,0($t0)
    or      $t5,$t5,$zero
    sw      $t5,IVW_PRIMED($a0)

    li      $t9,IVW_CODE
    addiu   $t9,$t9,.Livw_phase-accu_ivw_image+20
    accu_count_phase_jump $t2
.Livw_phase:
    .space 20,0
    nop
    nop
    b       .Livw_open
     nop

    .org accu_ivw_image+IVW_OPEN_OFF
.Livw_open:
    ivw_triplet $t1,$t2,$t3
    .rept IVW_ISSUE_SLOT-8
    addiu   $t0,$t0,1
    .endr
accu_ivw_post:
    nop
accu_ivw_issue:
    nop
    .rept IVW_LAST_GAP+2
    nop
    .endr
accu_ivw_close:
    ivw_triplet $t4,$t5,$t6
accu_ivw_record:
    /* Only the register-only close contributes to the verdict. Check
       the final BANK and both caches before discarding the local
       victim. A sham that made it dirty must leave backing untouched. */
    lui     $t7,0xa470
    lw      $t0,16($t7)
    sw      $t0,IVW_BANK+12($a0)
    sw      $t1,IVW_STAMP($a0)
    sw      $t2,IVW_STAMP+4($a0)
    sw      $t3,IVW_STAMP+8($a0)
    sw      $t4,IVW_STAMP+12($a0)
    sw      $t5,IVW_STAMP+16($a0)
    sw      $t6,IVW_STAMP+20($a0)
    sw      $a1,IVW_RESULT($a0)
    ivw_tag IVW_TAGS+4
    mfc0    $t6,$28
    mfc0    $t7,$29
    li      $t0,IVW_CODE+IVW_OPEN_OFF
    addiu   $t1,$t0,((accu_ivw_record-.Livw_open+31)/32)*32
    sll     $t2,$t0,3
    srl     $t2,$t2,15
    sll     $t2,$t2,8
    lui     $t3,0x0fff
    ori     $t3,$t3,0xff80
    ori     $t2,$t2,0x80
    move    $t5,$zero
6:  cache   0x04,0($t0)
    addiu   $t0,$t0,32
    nop
    mfc0    $t4,$28
    and     $t4,$t4,$t3
    xor     $t4,$t4,$t2
    bne     $t0,$t1,6b
     or     $t5,$t5,$t4
    sw      $t5,IVW_I_ERRORS($a0)
    mtc0    $t6,$28
    mtc0    $t7,$29
.Livw_exit:
    cache   0x11,0($a2)
    jr      $ra
     nop
    .balign 32,0
accu_ivw_end:

accu_ivw_ops:
    nop
    cache   0x01,0($a2)
    cache   0x19,0($a2)
    sw      $v1,0($a1)
    lw      $a1,0($v0)
    or      $a1,$a1,$zero
    or      $a1,$zero,$zero
