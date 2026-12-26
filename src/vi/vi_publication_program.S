#include "vi_publication_layout.h"
#include "cpu/count_phase_gate.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata
    .balign 32
    .globl vps_image, vps_end, vps_follow, vps_off, vps_first, vps_on

    /* Count triplets follow the 3/5 and 3/3 spacing of VCP1.
       Keep the sampled words in registers until the closing triplet. */
    .macro opening x,y,z
    mfc0    \x,$9
    nop
    nop
    mfc0    \y,$9
    nop
    nop
    nop
    nop
    mfc0    \z,$9
    .endm

    .macro wait_until target
1:  mfc0    $t3,$9
    subu    $t3,$t3,\target
    bltz    $t3,1b
     nop
    .endm

    .macro close_read base,offset
    or      $v0,$v0,$zero
    mfc0    $t0,$9
    nop
    nop
    mfc0    $t1,$9
    nop
    nop
    mfc0    $t2,$9
    sw      $t4,\offset(\base)
    sw      $t5,\offset+4(\base)
    sw      $t6,\offset+8(\base)
    sw      $t0,\offset+12(\base)
    sw      $t1,\offset+16(\base)
    sw      $t2,\offset+20(\base)
    sw      $v0,\offset+24(\base)
    .endm

vps_image:
    move    $t0,$sp
    addiu   $sp,$a0,VPS_STACK_TOP-80
    sd      $t0,0($sp)
    sd      $s0,8($sp)
    sd      $s1,16($sp)
    sd      $s2,24($sp)
    sd      $s3,32($sp)
    sd      $s4,40($sp)
    sd      $s5,48($sp)
    sd      $s6,56($sp)
    sd      $s7,64($sp)
    sd      $ra,72($sp)
    move    $s0,$a0
    move    $t0,$a1
    addiu   $t1,$a1,vps_end-vps_image
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    sync
    lui     $s1,0xa440
    lw      $s2,VPS_ORIGIN($s0)
    lw      $s3,VPS_AGE($s0)
    lw      $s4,VPS_READ_AT($s0)
    lw      $s5,VPS_PORTS($s0)
    lw      $s6,VPS_PORTS+4($s0)
    lw      $s7,VPS_SERIAL($s0)
    lw      $v1,VPS_MODE($s0)
    lw      $a3,VPS_PHASE($s0)
    addiu   $t9,$a1,.Lvps_pad-vps_image+20

    mfc0    $a0,$9
    lw      $t0,16($s1)
    mfc0    $a1,$9
    lui     $t1,0x0020
    addu    $a2,$a1,$t1
2:  mfc0    $t4,$9
    lw      $t5,16($s1)
    mfc0    $t6,$9
    andi    $t7,$t0,0x3fe
    xori    $t7,$t7,54
    andi    $t8,$t5,0x3fe
    xori    $t8,$t8,56
    or      $t7,$t7,$t8
    beqz    $t7,3f
     subu   $t1,$t6,$a2
    bgez    $t1,.Lvps_timeout
     move   $t0,$t5
    move    $a0,$t4
    b       2b
     move   $a1,$t6

3:  sw      $a0,VPS_EDGE($s0)
    sw      $a1,VPS_EDGE+4($s0)
    sw      $t0,VPS_EDGE+8($s0)
    sw      $t4,VPS_EDGE+12($s0)
    sw      $t6,VPS_EDGE+16($s0)
    sw      $t5,VPS_EDGE+20($s0)
    addu    $s3,$s3,$t6
    beqz    $s4,4f
     nop
    addu    $s4,$s4,$t6
4:  wait_until $s3
    accu_count_phase_jump $s2
.Lvps_pad:
    .rept 5
    nop
    .endr
    b       .Lvps_open
     nop
    .balign 32
.Lvps_open:
    /* Two clocks complete the DPC-relative gate path before the first
       Count stamp, so the opening lands on the selected residue. */
    nop
    nop
    opening $a0,$a1,$a2
vps_off:
    sw      $v1,0($s1)
    mfc0    $t8,$9
    beqz    $s7,5f
     nop
    sync
5:  beqz    $s4,6f
     nop
    wait_until $s4
6:  opening $t4,$t5,$t6
vps_first:
    lw      $v0,0($s5)
    close_read $s0,VPS_FIRST
    sw      $a0,VPS_WRITE($s0)
    sw      $a1,VPS_WRITE+4($s0)
    sw      $a2,VPS_WRITE+8($s0)
    sw      $t8,VPS_WRITE+12($s0)
    beqz    $s6,.Lvps_maybe_enable
     nop
    opening $t4,$t5,$t6
    lw      $v0,0($s6)
    close_read $s0,VPS_SECOND
.Lvps_maybe_enable:
    lw      $t8,VPS_RESUME_AT($s0)
    beqz    $t8,.Lvps_success
     lw     $t0,VPS_EDGE+16($s0)
    addu    $t8,$t8,$t0
    addiu   $a0,$s0,VPS_RESUME
    addiu   $t9,$zero,2
    move    $v1,$s1
    sw      $t8,0($a0)
    bal     .Lvps_follow_body
     sw     $t9,4($a0)
.Lvps_success:
    b       .Lvps_return
     move   $v0,$zero
.Lvps_timeout:
    addiu   $v0,$zero,1
.Lvps_return:
    ld      $t0,0($sp)
    ld      $s0,8($sp)
    ld      $s1,16($sp)
    ld      $s2,24($sp)
    ld      $s3,32($sp)
    ld      $s4,40($sp)
    ld      $s5,48($sp)
    ld      $s6,56($sp)
    ld      $s7,64($sp)
    ld      $ra,72($sp)
    jr      $ra
     move   $sp,$t0

    .balign 32
vps_follow:
    /* The follow-up has its own absolute deadline. It takes no VI
       samples during the wait, even when used near a boundary. */
    addiu   $t0,$a1,vps_follow-vps_image
    addiu   $t1,$a1,vps_end-vps_image
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    sync
    lw      $t8,0($a0)
    lw      $t9,4($a0)
    lui     $v1,0xa440
.Lvps_follow_body:
    beqz    $t9,4f
     addiu  $t0,$v1,16
    addiu   $a1,$t8,-VPS_FOLLOW_LEAD
    wait_until $a1
    opening $t4,$t5,$t6
    lw      $v0,16($v1)
    close_read $a0,VPS_FOLLOW_PRIOR
    /* The reciprocal rapid visit reads CONTROL at the identical first
       opcode slot. All other visitors point this slot at CURRENT. */
    lw      $t0,VPS_FOLLOW_RAPID($a0)
    andi    $t0,$t0,2
    sll     $t0,$t0,3
    subu    $t0,$v1,$t0
    addiu   $t0,$t0,16
    lw      $v0,VPS_FOLLOW_DELAY($a0)
    wait_until $t8
    opening $a1,$a2,$a3
vps_on:
    sw      $t9,0($v1)
    mfc0    $t7,$9
    beqz    $v0,2f
     addu   $t8,$t7,$v0
4:
    wait_until $t8
2:  opening $t4,$t5,$t6
    lw      $v0,0($t0)
    close_read $a0,VPS_FOLLOW_READ
    beqz    $t9,3f
     nop
    sw      $a1,VPS_FOLLOW_WRITE($a0)
    sw      $a2,VPS_FOLLOW_WRITE+4($a0)
    sw      $a3,VPS_FOLLOW_WRITE+8($a0)
    sw      $t7,VPS_FOLLOW_WRITE+12($a0)
    lw      $t9,VPS_FOLLOW_RAPID($a0)
    beqz    $t9,3f
     addiu  $t8,$t7,VPS_MIDDLE_AGE

    /* Cross the posted-write readback and CURRENT in the first two
       slots. The last in-worker sample always reads CURRENT.
       The warmed worker uses only the fixed cached workspace here. */
    andi    $t0,$t9,2
    sll     $t0,$t0,3
    addu    $t0,$v1,$t0
    wait_until $t8
    opening $t4,$t5,$t6
    lw      $v0,0($t0)
    close_read $a0,VPS_FOLLOW_MIDDLE
    addiu   $t8,$t7,VPS_SECOND_AGE
    wait_until $t8
    opening $t4,$t5,$t6
    lw      $v0,16($v1)
    close_read $a0,VPS_FOLLOW_SECOND
3:  jr      $ra
     nop
    .balign 32
vps_end:
    .set pop
