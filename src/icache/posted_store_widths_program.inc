#include "posted_store_widths_layout.h"
#include "cpu/count_phase_gate.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata,"a",@progbits
    .balign 32
    .globl psw_image, psw_end, psw_body, psw_issue, psw_sync, psw_read, psw_opcodes

    .macro psw_triplet first,middle,last
    mfc0    \first,$9
    nop
    nop
    mfc0    \middle,$9
    nop
    nop
    mfc0    \last,$9
    .endm

    .macro psw_tag at,offset
    li      $t0,PSW_CODE
    addiu   $t0,$t0,\at-psw_image
    cache   0x04,0($t0)
    nop
    nop
    nop
    mfc0    $t1,$28
    sw      $t1,PSW_TAGS+\offset($s0)
    .endm

psw_image:
    addiu   $sp,$sp,-24
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    mfc0    $t0,$28
    mfc0    $t1,$29
    sw      $t0,16($sp)
    sw      $t1,20($sp)
    move    $s0,$a0
    lw      $s1,PSW_ADDRESS($s0)
    lw      $a3,PSW_PHASE($s0)
    li      $t0,PSW_CODE
    addiu   $t1,$t0,psw_end-psw_image
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    li      $v1,PSW_HIGH
    dsll32  $v1,$v1,0
    li      $t0,PSW_LOW
    or      $v1,$v1,$t0

    lui     $a1,0xa440
    lw      $t0,16($a1)
    sw      $t0,PSW_BEAM($s0)
    lui     $a2,0xa470
    lw      $t5,16($a2)
    mfc0    $t8,$9
    ori     $t7,$zero,VWT_WAIT
    addu    $t8,$t8,$t7
    lui     $t9,1
2:  mfc0    $t2,$9
    lw      $t6,16($a2)
    mfc0    $t3,$9
    xor     $t7,$t5,$t6
    bne     $t7,$t9,3f
     and    $t7,$t6,$t9
    bnez    $t7,4f
     nop
3:  subu    $t7,$t3,$t8
    bltz    $t7,2b
     move   $t5,$t6
    b       5f
     sw     $t6,PSW_RI+8($s0)
4:  sw      $t2,PSW_RI($s0)
    sw      $t3,PSW_RI+4($s0)
    sw      $t6,PSW_RI+8($s0)
5:  addiu   $t3,$t3,VWT_AGE
6:  mfc0    $t8,$9
    subu    $t8,$t8,$t3
    bltz    $t8,6b
     nop
    li      $t9,PSW_CODE
    addiu   $t9,$t9,.Lpsw_phase-psw_image+20
    accu_count_phase_jump
.Lpsw_phase:
    .space 20,0
    b       .Lpsw_open
     nop

    .org psw_image+PSW_OPEN_OFF
.Lpsw_open:
    mfc0    $t0,$9
    nop
    nop
    mfc0    $t1,$9
    nop
    nop
    nop
    nop
    mfc0    $t2,$9
psw_body:
    /* Fixed address at each slot. VR4300 UM §4.9 describes four
       address entries. §12.6.3 gives the transfer forms by width. */
    .space  PSW_SLOTS*4,0
psw_issue:
    psw_triplet $t3,$t4,$t5
psw_sync:
    sync                        /* VR4300 UM §16 SYNC specifies a NOP. */
    psw_triplet $t6,$t7,$t8
psw_read:
    lw      $a0,(PSW_SLOTS-1)*PSW_STRIDE($s1)
    or      $a0,$a0,$zero
    psw_triplet $t9,$v0,$v1

    .irp k,0,1,2,3,4,5,6,7,8,9
    sw      $t\k,PSW_STAMPS+4*\k($s0)
    .endr
    sw      $v0,PSW_STAMPS+40($s0)
    sw      $v1,PSW_STAMPS+44($s0)
    sw      $a0,PSW_VALUE($s0)
    lw      $t0,16($a2)
    sw      $t0,PSW_RI+12($s0)
    lw      $t0,16($a1)
    sw      $t0,PSW_BEAM+4($s0)
    psw_tag .Lpsw_open,0
    psw_tag psw_issue-4,4
    psw_tag psw_read,8
    lw      $t0,16($sp)
    lw      $t1,20($sp)
    mtc0    $t0,$28
    mtc0    $t1,$29
    ld      $s0,0($sp)
    ld      $s1,8($sp)
    jr      $ra
     addiu  $sp,$sp,24

    .balign 32,0
psw_end:
psw_opcodes:
    sb      $v1,0($s1)
    sh      $v1,0($s1)
    sw      $v1,0($s1)
    sd      $v1,0($s1)
    .set pop
