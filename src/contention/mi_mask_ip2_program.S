#include "mi_mask_ip2_layout.h"
#include "cpu/count_phase_gate.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata.accu64.after_scopes.final.164.mi_mask_ip2,"a",@progbits
    .balign 32
    .globl mid_image, mid_end, mid_launch, mid_issue, mid_probe_op, mid_load_op, mid_use_op
mid_image:
    addiu   $sp,$sp,-88
    sd      $ra,0($sp)
    sd      $s0,8($sp)
    sd      $s1,16($sp)
    sd      $s2,24($sp)
    sd      $s3,32($sp)
    sd      $s4,40($sp)
    sd      $s5,48($sp)
    sd      $s6,56($sp)
    sd      $s7,64($sp)
    sd      $fp,72($sp)
    sd      $gp,80($sp)
    move    $s0,$a0
    lw      $s1,0($a1)             /* DMA length or device status. */
    lw      $s2,4($a1)             /* DMA offer or zero status command. */
    lw      $s3,8($a1)             /* Engine status. */
    lw      $s4,12($a1)            /* Engine RDRAM cursor. */
    lw      $s5,16($a1)            /* Requested age from the launch stamp. */
    lw      $s6,20($a1)            /* MI mask or uncached pressure word. */
    lw      $s7,24($a1)
    lw      $gp,28($a1)            /* Requested mask-issue phase. */
    lw      $fp,32($a1)            /* Common Count phase origin. */
    lw      $v0,36($a1)            /* Common uncached RDRAM primer. */
    bal     .Lpc
     nop
.Lpc:
    addiu   $t0,$ra,mid_image-.Lpc
    addiu   $t1,$t0,mid_end-mid_image
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    sync

    /* Bound a rising RI BANK edge while both DMA engines are idle.
       No RI access occurs between the DMA offer and its completion. */
    lui     $t2,0xa470
    lui     $t3,0x0001
    mfc0    $t0,$9
    lui     $t1,0x0004
    addu    $t1,$t1,$t0
    mfc0    $a2,$9
    lw      $a0,16($t2)
2:  mfc0    $t4,$9
    lw      $a1,16($t2)
    mfc0    $v1,$9
    and     $t5,$a0,$t3
    bnez    $t5,3f
     and    $t5,$a1,$t3
    bnez    $t5,4f
     nop
3:  subu    $t5,$v1,$t1
    move    $a0,$a1
    bltz    $t5,2b
     move   $a2,$t4
    b       .Lreturn
     move   $v0,$zero

    .macro mid_wait goal
1:  mfc0    $t0,$9
    nop
    subu    $t0,$t0,\goal
    bltz    $t0,1b
     nop
    .endm

4:  lw      $t0,0($v0)
    or      $t0,$t0,$zero
    addiu   $t1,$v1,MID_LAUNCH_AGE
    mid_wait $t1
    move    $a3,$zero
    addiu   $t9,$ra,.Llaunch_pad-.Lpc
    accu_count_phase_jump $fp
    .rept 5
    nop
    .endr
.Llaunch_pad:
    b       .Llaunch
     nop
.Llaunch:
    mfc0    $t2,$9
mid_launch:
    sw      $s2,0($s1)
    sync
    mfc0    $s2,$9
    move    $s1,$t2
    addu    $s5,$s5,$s1
    addiu   $t1,$s5,-MID_EARLY_LEAD
    mid_wait $t1
    lw      $v0,0($s3)
    move    $a3,$gp
    lw      $gp,0($s4)

    addiu   $t1,$s5,-MID_GATE_LEAD
    mid_wait $t1
    addiu   $t9,$ra,.Lissue_pad-.Lpc
    accu_count_phase_jump $fp
    .rept 5
    nop
    .endr
.Lissue_pad:
    b       .Lopen
     nop

    /* The Count triplets recover the enclosing time in CPU clocks.
       One Cause sample replaces a single NOP in the register-only sled.
       Retain its value until the closing triplet has finished. */
.Lopen:
    mfc0    $t6,$9
    nop
    nop
    mfc0    $t7,$9
    nop
    nop
    nop
    nop
    mfc0    $t8,$9
mid_issue:
    sw      $s7,0($s6)
    .rept MID_SLED_WORDS + 3
    nop
    .endr
    mfc0    $t0,$9
    nop
    nop
    mfc0    $t1,$9
    nop
    nop
    mfc0    $t2,$9

    lw      $s3,0($s3)
    lw      $s4,0($s4)
    sw      $a2,MID_EDGE($s0)
    sw      $v1,MID_EDGE+4($s0)
    sw      $a1,MID_RI($s0)
    sw      $s1,MID_LAUNCH($s0)
    sw      $s2,MID_LAUNCH+4($s0)
    sw      $v0,MID_EARLY($s0)
    sw      $gp,MID_EARLY+4($s0)
    sw      $t6,MID_STAMPS($s0)
    sw      $t7,MID_STAMPS+4($s0)
    sw      $t8,MID_STAMPS+8($s0)
    sw      $t0,MID_STAMPS+12($s0)
    sw      $t1,MID_STAMPS+16($s0)
    sw      $t2,MID_STAMPS+20($s0)
    sw      $t3,MID_VALUE($s0)
    sw      $s3,MID_LATE($s0)
    sw      $s4,MID_LATE+4($s0)
    ori     $v0,$zero,1
.Lreturn:
    ld      $ra,0($sp)
    ld      $s0,8($sp)
    ld      $s1,16($sp)
    ld      $s2,24($sp)
    ld      $s3,32($sp)
    ld      $s4,40($sp)
    ld      $s5,48($sp)
    ld      $s6,56($sp)
    ld      $s7,64($sp)
    ld      $fp,72($sp)
    ld      $gp,80($sp)
    jr      $ra
     addiu  $sp,$sp,88
    .balign 32
mid_end:
mid_probe_op:
    mfc0    $t3,$13
mid_load_op:
    lw      $t3,0($s6)
mid_use_op:
    or      $t3,$t3,$zero
    .set pop
