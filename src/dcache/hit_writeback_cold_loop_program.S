#include "hit_writeback_cold_loop_layout.h"
#include "cpu/count_phase_gate.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata.hit_writeback_cold_loop,"a",@progbits
    .balign 32
    .globl hcl_image,hcl_end

    .macro trio first,mid,last,extra=0
    mfc0    \first,$9
    nop
    nop
    mfc0    \mid,$9
    nop
    nop
    .rept   \extra
    nop
    .endr
    mfc0    \last,$9
    .endm

    .macro save offset,first,mid,last
    sw      \first,\offset($s0)
    sw      \mid,\offset+4($s0)
    sw      \last,\offset+8($s0)
    .endm

hcl_image:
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
    lw      $s1,HCL_PLAN_DATA($a1)
    lw      $s2,HCL_PLAN_PRIME($a1)
    lw      $s3,HCL_PLAN_AGE($a1)
    lw      $s4,HCL_PLAN_TRIPS($a1)
    lw      $s5,HCL_PLAN_PHASE($a1)
    lw      $s6,HCL_PLAN_COLD($a1)
    lw      $s7,HCL_PLAN_ORIGIN($a1)
    lw      $t2,HCL_PLAN_DIRTY($a1)

    move    $t0,$s1
    li      $t1,HCM_D_LINES
    li      $t4,HCM_DIRTY_WORD
.Lprepare:
    cache   0x01,0($t0)
    lw      $t5,0($t0)
    andi    $t3,$t2,1
    beqz    $t3,.Lnext
     srl    $t2,$t2,1
    sw      $t4,0($t0)
.Lnext:
    addiu   $t1,$t1,-1
    bnez    $t1,.Lprepare
     addiu  $t0,$t0,16

    lui     $t0,0x2000
    or      $t1,$s1,$t0
    lw      $t2,0($t1)
    sw      $t2,HCL_BACKING($s0)
    addiu   $s4,$s4,-1
    sll     $s4,$s4,4
    addu    $s4,$s1,$s4
    move    $a3,$s5
    or      $s5,$s4,$t0
    li      $t0,HCM_CODE
    addiu   $t1,$t0,hcl_end-hcl_image
.Lwarm:
    cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,.Lwarm
     nop
    cache   0x00,0($s6)
    bal     .Ltags
     addiu  $a0,$s0,HCL_TAGS_PRE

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
    bnez    $t5,.Lgate
     subu   $t5,$t2,$t7
    move    $t0,$t4
    bltz    $t5,.Ledge
     move   $t1,$t3
    b       .Lrestore
     nop
.Lgate:
    sw      $t0,HCL_EDGE($s0)
    sw      $t2,HCL_EDGE+4($s0)
    sw      $t3,HCL_RI_BEFORE($s0)
    sw      $t1,HCL_RI_PRIOR($s0)
    addu    $t8,$t2,$s3
.Lage:
    mfc0    $t5,$9
    subu    $t5,$t5,$t8
    bltz    $t5,.Lage
     nop

    /* The final pair of uncached primers sets the initial pages. From
       here until the close tap all live state is in registers. */
    li      $t0,((HCM_CODE + HCL_FOLLOW) | 0x20000000)
    lw      $t1,0($t0)
    or      $t1,$t1,$zero
    lw      $t2,0($s2)
    or      $t2,$t2,$zero
    move    $a0,$s1
    li      $t9,HCM_CODE
    addiu   $t9,$t9,.Lrunway-hcl_image+20
    accu_count_phase_jump $s7
.Lrunway:
    .space  20,0
    b       .Lopen
     nop

    .org hcl_image+HCL_LINE-16
.Lopen:
    trio    $t0,$t1,$t2,2
    nop
    .org hcl_image+HCL_SLOT
.Lprobe:
    cache   0x19,0($a0)          /* Hit Writeback D, VR4300 UM §13.2. */
    sltu    $t7,$a0,$s4
    .org hcl_image+HCL_FOLLOW
    bnez    $t7,.Lprobe
     addiu  $a0,$a0,16
    /* With one trip this tap follows the first branch. The 25-trip
       visit runs the same four instructions with no intermediate tap. */
    trio    $t3,$t4,$t5
    sync
    trio    $t6,$t7,$t8,2
    lw      $v0,0($s5)
    or      $v0,$v0,$zero
    trio    $s3,$s4,$s6

    save    HCL_OPEN,$t0,$t1,$t2
    save    HCL_LOOP,$t3,$t4,$t5
    save    HCL_READ,$t6,$t7,$t8
    save    HCL_CLOSE,$s3,$s4,$s6
    sw      $v0,HCL_VALUE($s0)
    lw      $t0,16($a1)
    sw      $t0,HCL_RI_AFTER($s0)
    bal     .Ltags
     addiu  $a0,$s0,HCL_TAGS_POST

.Lrestore:
    /* Scratch dirty entries beyond a one-trip cut must not publish. */
    mtc0    $zero,$28
    mtc0    $zero,$29
    move    $t0,$s1
    li      $t1,HCM_D_LINES
.Ldiscard:
    cache   0x09,0($t0)
    addiu   $t1,$t1,-1
    bnez    $t1,.Ldiscard
     addiu  $t0,$t0,16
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
    li      $t0,HCM_CODE+HCL_LINE
    .irp    offset,0,32
    cache   0x04,\offset($t0)
    nop
    nop
    nop
    mfc0    $t1,$28
    sw      $t1,(\offset/8)($a0)
    .endr
    addiu   $a0,$a0,8
    move    $t0,$s1
    li      $t2,HCM_D_LINES
.Ldata_tags:
    cache   0x05,0($t0)
    nop
    nop
    nop
    mfc0    $t1,$28
    sw      $t1,0($a0)
    addiu   $a0,$a0,4
    addiu   $t2,$t2,-1
    bnez    $t2,.Ldata_tags
     addiu  $t0,$t0,16
    jr      $ra
     nop

    .org hcl_image+HCL_DUMMY
    .space  32,0
hcl_end:
    .set pop
