#include "hit_writeback_fetch_layout.h"
#include "cpu/count_phase_gate.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata.hit_writeback_fetch,"a",@progbits
    .balign 32
    .globl hwf_image,hwf_end,hwf_write,hwf_prime,hwf_ops,hwf_early0,hwf_early1

    .macro trio first,middle,last,extra=0
    mfc0    \first,$9
    nop
    nop
    mfc0    \middle,$9
    nop
    nop
    .rept \extra
    nop
    .endr
    mfc0    \last,$9
    .endm

    .macro save offset,first,middle,last
    sw      \first,\offset($s0)
    sw      \middle,\offset+4($s0)
    sw      \last,\offset+8($s0)
    .endm

hwf_image:
    daddiu  $sp,$sp,-80
    sd      $ra,0($sp)
    sd      $s0,8($sp)
    sd      $s1,16($sp)
    sd      $s2,24($sp)
    sd      $s3,32($sp)
    sd      $s4,40($sp)
    sd      $s5,48($sp)
    sd      $s6,56($sp)
    sd      $s7,64($sp)
    mfc0    $t0,$28
    mfc0    $t1,$29
    sw      $t0,72($sp)
    sw      $t1,76($sp)
    move    $s0,$a0
    lw      $s1,HWF_PLAN_DATA($a1)
    lw      $s2,HWF_PLAN_PROBE($a1)
    lw      $s3,HWF_PLAN_AGE($a1)
    lw      $s4,HWF_PLAN_PHASE($a1)
    lw      $s5,HWF_PLAN_GAP($a1)
    lw      $s6,HWF_PLAN_COLD($a1)
    lw      $t2,HWF_PLAN_DIRTY($a1)
    lui     $s7,0x2000
    or      $s7,$s7,$s1
    addiu   $t0,$s1,-2*HWF_STEP
    li      $t4,HCM_DIRTY_WORD
1:  cache   0x01,0($t0)
    lw      $t5,0($t0)
    andi    $t3,$t2,1
    beqz    $t3,2f
     srl    $t2,$t2,1
    sw      $t4,0($t0)
2:  bne     $t0,$s1,1b
     addiu  $t0,$t0,HWF_STEP
    lw      $t0,0($s7)
    sw      $t0,HWF_BACKING($s0)
    lw      $a2,HWF_PLAN_ORIGIN($a1)
    li      $t0,HCM_CODE
    addiu   $t1,$t0,hwf_end-hwf_image
3:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,3b
     nop
    cache   0x00,0($s6)
    bal     .Ltags
     addiu  $a0,$s0,HWF_TAGS_PRE

    lui     $a1,0xa470
    lui     $t6,1
    mfc0    $t0,$9
    lw      $t1,16($a1)
    addiu   $t7,$t0,20000
.Ledge:
    mfc0    $t4,$9
    lw      $t3,16($a1)
    mfc0    $t2,$9
    xor     $t5,$t1,$t3
    and     $t5,$t5,$t3
    and     $t5,$t5,$t6
    bnez    $t5,.Lgot
     subu   $t5,$t2,$t7
.Lagain:
    move    $t0,$t4
    bltz    $t5,.Ledge
     move   $t1,$t3
    b       .Lrestore
     nop
.Lgot:
    addu    $t8,$t2,$s3
    addiu   $t9,$t8,128
    sltu    $t9,$t9,$t2
    bnez    $t9,.Lagain
     nop
    sw      $t0,HWF_EDGE($s0)
    sw      $t2,HWF_EDGE+4($s0)
    sw      $t3,HWF_RI_BEFORE($s0)
    sw      $t1,HWF_RI_PREV($s0)
4:  mfc0    $t5,$9
    subu    $t5,$t5,$t8
    bltz    $t5,4b
     nop
    /* The final prelaunch RDRAM read opens the follower's page.
       No sample or stack accesses run after it through the probe. */
    li      $t0,((HCM_CODE + HWF_FOLLOW) | 0x20000000)
    lw      $t1,0($t0)
    or      $t1,$t1,$zero
    move    $a3,$s4
    li      $t9,HCM_CODE
    addiu   $t9,$t9,.Lphase-hwf_image+20
    accu_count_phase_jump $a2
.Lphase:
    .space 20,0
    b       .Lopen
     nop

    .org hwf_image+HWF_LINE-0x58
.Lopen:
    trio $t0,$t1,$t2,2
    .org hwf_image+HWF_LINE-0x30
hwf_early0:
    nop
    .org hwf_image+HWF_LINE-0x10
hwf_early1:
    nop
    .org hwf_image+HWF_LINE+16
    mfc0    $t3,$9
hwf_write:
    /* One patched Hit Writeback D at +20, +24 or +28. The cold
       first follower stamp follows a sequential refill (UM §11.3.3). */
    nop
    nop
    nop
    trio $t4,$t5,$t6
    sync
hwf_prime:
    nop
    or      $a0,$a0,$zero
    beqz    $s5,.Lprobe
     mfc0   $t7,$9
    addu    $t7,$t7,$s5
5:  mfc0    $t8,$9
    subu    $t8,$t8,$t7
    bltz    $t8,5b
     nop
.Lprobe:
    trio $t7,$t8,$t9,2
    lw      $v0,0($s2)
    or      $v0,$v0,$zero
    trio $s4,$s5,$s6

    save HWF_OPEN,$t0,$t1,$t2
    sw      $t3,HWF_PRE($s0)
    save HWF_FIRST,$t4,$t5,$t6
    save HWF_READ,$t7,$t8,$t9
    save HWF_CLOSE,$s4,$s5,$s6
    sw      $v0,HWF_VALUE($s0)
    lw      $t0,16($a1)
    sw      $t0,HWF_RI_AFTER($s0)
    bal     .Ltags
     addiu  $a0,$s0,HWF_TAGS_POST

.Lrestore:
    /* Discard scratch-only dirty sham words without publishing them. */
    mtc0    $zero,$28
    mtc0    $zero,$29
    nop
    nop
    cache   0x09,-2*HWF_STEP($s1)
    cache   0x09,-HWF_STEP($s1)
    cache   0x09,0($s1)
    lw      $t0,72($sp)
    lw      $t1,76($sp)
    mtc0    $t0,$28
    mtc0    $t1,$29
    ld      $ra,0($sp)
    ld      $s0,8($sp)
    ld      $s1,16($sp)
    ld      $s2,24($sp)
    ld      $s3,32($sp)
    ld      $s4,40($sp)
    ld      $s5,48($sp)
    ld      $s6,56($sp)
    ld      $s7,64($sp)
    jr      $ra
     daddiu $sp,$sp,80

.Ltags:
    li      $t0,HCM_CODE+HWF_LINE
    .irp i,0,1,2
    cache   0x04,32*\i($t0)
    nop
    nop
    nop
    mfc0    $t1,$28
    sw      $t1,4*\i($a0)
    .endr
    .irp i,0,1,2
    cache   0x05,(\i-2)*HWF_STEP($s1)
    nop
    nop
    nop
    mfc0    $t1,$28
    sw      $t1,12+4*\i($a0)
    .endr
    jr      $ra
     nop
    .org hwf_image+HWF_DUMMY
    .space 32,0
hwf_end:
hwf_ops:
    cache   0x19,0($s1)
    cache   0x19,-2*HWF_STEP($s1)
    cache   0x19,-HWF_STEP($s1)
    lw      $a0,0($s7)
    .set pop
