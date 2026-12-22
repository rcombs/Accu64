#include "rdp_vi_transition_layout.h"
#include "../../tests/dcache_zero_phase/layout.h"
#include "dcache/dcache_zero_ring_step.inc"

    .set noreorder
    .set noat
    .set mips3
    .section .rodata.accu64.after_scopes.final.9.rdp_vi_transition,"a",@progbits
    .balign 32
    .globl accu_rdp_vi_transition_code, accu_rdp_vi_transition_end, accu_rdp_vi_transition_write
    .globl accu_rdp_vi_transition_poll, accu_rdp_vi_transition_load
accu_rdp_vi_transition_code:
    addiu   $sp,$sp,-96
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)
    sd      $s6,48($sp)
    sd      $s7,56($sp)
    sd      $gp,64($sp)
    sd      $fp,72($sp)
    sd      $ra,80($sp)
    bal     1f
     nop
1:  addiu   $t0,$ra,.Lwarm-1b
    addiu   $t1,$ra,accu_rdp_vi_transition_end-1b
2:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,2b
     nop
    sync
    b       .Lwarm
     nop

    .macro vdt_wait gate
1:  mfc0    $t0,$9
    subu    $t1,$t0,\gate
    bltz    $t1,1b
     nop
    .endm

    .balign 32
.Lwarm:
    move    $s0,$a0
    lui     $s1,0xa440
    lui     $s2,0xa410
    lw      $s4,VDT_REGISTER($s0)
    lw      $s5,VDT_VALUE($s0)
    lw      $s6,VDT_OBSERVER($s0)
    lw      $s7,VDT_END($s0)
    lw      $a0,VDT_RING($s0)
    .set vdt_warm,0
    .rept 10
    lw      $zero,vdt_warm($s0)
    .set vdt_warm,vdt_warm+16
    .endr
    mfc0    $t9,$9
    move    $t2,$t9
    lw      $t1,16($s1)
    li      $t8,VDT_LIMIT
.Lbeam:
    mfc0    $t3,$9
    lw      $t4,16($s1)
    andi    $t5,$t4,0x3fe
    xori    $t5,$t5,VDT_LINE
    andi    $t6,$t1,0x3fe
    xori    $t6,$t6,VDT_LINE-2
    or      $t5,$t5,$t6
    beqz    $t5,.Laligned
     subu   $t5,$t3,$t9
    move    $t1,$t4
    sltu    $t5,$t5,$t8
    bnez    $t5,.Lbeam
     move   $t2,$t3
    b       .Lreturn
     addiu  $v0,$zero,1
.Laligned:
    mfc0    $s3,$9
    sw      $t2,VDT_EDGE($s0)
    sw      $s3,VDT_EDGE+4($s0)
    sw      $t1,VDT_EDGE+8($s0)
    sw      $t4,VDT_EDGE+12($s0)
    addiu   $t9,$s3,VDT_OFFER_AGE
    lw      $t2,VDT_LIST($s0)
    vdt_wait $t9
    beqz    $s7,.Lpre
     nop
    sw      $t2,0($s2)
    sync
    mfc0    $t2,$9
    sw      $s7,4($s2)
    sync
    mfc0    $t3,$9
    sw      $t2,VDT_OFFER($s0)
    sw      $t3,VDT_OFFER+4($s0)
.Lpre:
    .globl accu_rdp_vi_transition_pre_gate
accu_rdp_vi_transition_pre_gate:
    addiu   $t9,$s3,VDT_PRE_AGE
    lui     $v1,0xa430
    vdt_wait $t9
    mfc0    $t0,$9
    lw      $t2,8($s2)
    lw      $t3,4($s2)
    lw      $t4,12($s2)
    lw      $t5,8($v1)
    lw      $t6,16($s1)
    mfc0    $t7,$9
    sw      $t0,VDT_PRE($s0)
    sw      $t2,VDT_PRE+4($s0)
    sw      $t3,VDT_PRE+8($s0)
    sw      $t4,VDT_PRE+12($s0)
    sw      $t5,VDT_PRE+16($s0)
    sw      $t6,VDT_PRE+20($s0)
    sw      $t7,VDT_PRE+24($s0)

    .globl accu_rdp_vi_transition_write_gate
accu_rdp_vi_transition_write_gate:
    addiu   $t9,$s3,VDT_WRITE_AGE
    vdt_wait $t9
    mfc0    $gp,$9
accu_rdp_vi_transition_write:
    sw      $s5,0($s4)
    mfc0    $fp,$9
    sync
    mfc0    $a3,$9

    addiu   $t0,$s6,-VDT_LOAD
    beqz    $t0,.Lring
     addiu  $t9,$s3,VDT_RING_AGE
    /* Same LW site for both terminal observers. The other register is
       sampled only before the write and after the measured edge. */
    addiu   $s5,$s2,8
    move    $a0,$s7
    beqz    $s6,.Lpoll_setup
     addiu  $s7,$zero,-1
    addiu   $s5,$v1,8
    addiu   $s7,$zero,0x20
    move    $a0,$s7
.Lpoll_setup:
    .globl accu_rdp_vi_transition_poll_gate
accu_rdp_vi_transition_poll_gate:
    addiu   $t9,$s3,VDT_POLL_AGE
    move    $t6,$zero
    move    $t4,$zero
    move    $t5,$zero
    move    $t7,$zero
    li      $v1,VDT_LIMIT
.Lpoll:
    vdt_wait $t9
    mfc0    $t0,$9
accu_rdp_vi_transition_poll:
    lw      $t2,0($s5)
    mfc0    $t3,$9
    bnez    $t6,.Lpredicate
     nop
    move    $t6,$t0
    move    $a1,$t2
    move    $a2,$t3
.Lpredicate:
    xor     $t1,$t2,$a0
    and     $t1,$t1,$s7
    beqz    $t1,.Lobserved
     nop
    move    $t4,$t0
    move    $t5,$t2
    move    $t7,$t3
    addiu   $t9,$t9,VDT_STEP
    subu    $t0,$t9,$a3
    sltu    $t0,$t0,$v1
    bnez    $t0,.Lpoll
     nop
    b       .Lrecord
     addiu  $v0,$zero,2
.Lobserved:
    sw      $t0,VDT_EVENT($s0)
    sw      $t2,VDT_EVENT+4($s0)
    sw      $t3,VDT_EVENT+8($s0)
    sw      $t4,VDT_LAST($s0)
    sw      $t5,VDT_LAST+4($s0)
    sw      $t7,VDT_LAST+8($s0)
    sw      $t6,VDT_FIRST($s0)
    sw      $a1,VDT_FIRST+4($s0)
    sw      $a2,VDT_FIRST+8($s0)
    b       .Lrecord
     move   $v0,$zero

.Lring:
    vdt_wait $t9
accu_rdp_vi_transition_load:
    ring_prefix 0
    .rept WINDOW_BYTES/LINE_BYTES-PREFIX_LINES
    ring_step 0
    .endr
    mfc0    $t2,$9
    sw      $t0,VDT_LOADS($s0)
    sw      $v1,VDT_LOADS+4($s0)
    sw      $t1,VDT_LOADS+8($s0)
    sw      $t2,VDT_LOADS+12($s0)
    sw      $t6,VDT_POINTERS($s0)
    sw      $t7,VDT_POINTERS+4($s0)
    sw      $a0,VDT_POINTERS+8($s0)
    move    $v0,$zero
.Lrecord:
    sw      $gp,VDT_WRITE($s0)
    sw      $fp,VDT_WRITE+4($s0)
    sw      $a3,VDT_WRITE+8($s0)
.Lreturn:
    ld      $s0,0($sp)
    ld      $s1,8($sp)
    ld      $s2,16($sp)
    ld      $s3,24($sp)
    ld      $s4,32($sp)
    ld      $s5,40($sp)
    ld      $s6,48($sp)
    ld      $s7,56($sp)
    ld      $gp,64($sp)
    ld      $fp,72($sp)
    ld      $ra,80($sp)
    jr      $ra
     addiu  $sp,$sp,96
    .org accu_rdp_vi_transition_code+VDT_CODE_BYTES
accu_rdp_vi_transition_end:
