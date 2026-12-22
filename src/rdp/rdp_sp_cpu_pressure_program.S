#include "rdp_sustained_rsp_layout.h"
#include "rdp_sp_cpu_pressure_layout.h"

    .set push
    .set noreorder
    .set noat
    .section .rodata.accu64.after_scopes.final.125.sp_cpu_pressure,"a",@progbits
    .balign 32
    .globl accu_sp_cpu_pressure, accu_sp_cpu_pressure_end
accu_sp_cpu_pressure:
    addiu   $sp,$sp,-112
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
    mfc0    $t0,$28
    mfc0    $t1,$29
    sw      $t0,88($sp)
    sw      $t1,92($sp)
    bgezal  $zero,.Lbase
     move   $s0,$a0
.Lbase:
    addiu   $t0,$ra,.Lhot-.Lbase
    addiu   $t1,$ra,.Lhot_end-.Lbase
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    b       .Lhot
     nop

    .macro gate deadline
1:  mfc0    $t0,$9
    subu    $t1,$t0,\deadline
    bltz    $t1,1b
     nop
    .endm

    .macro itags offset, count, fill
    addiu   $t0,$s0,SCP_TARGETS
    addiu   $t1,$s0,\offset
    addiu   $t2,$t0,4*\count
1:  lw      $t3,0($t0)
    .if \fill
    cache   0x14,0($t3)
    .endif
    cache   0x04,0($t3)
    nop
    nop
    mfc0    $t3,$28
    sw      $t3,0($t1)
    addiu   $t0,$t0,4
    bne     $t0,$t2,1b
     addiu  $t1,$t1,4
    .endm

    .macro dtag addr, offset
    cache   0x05,0(\addr)
    nop
    nop
    mfc0    $t0,$28
    sw      $t0,\offset($s0)
    .endm

    .balign 32
.Lhot:
    lw      $a3,SCP_MODE($s0)
    sltiu   $t0,$a3,SCP_D_WARM
    beqz    $t0,.Lseed_data
     nop
    itags   SCP_A_TAGS,4,1
    /* Load the second four targets, then check all indices again. */
    addiu   $t0,$s0,SCP_TARGETS+16
    addiu   $t1,$s0,SCP_TARGETS+32
1:  lw      $t2,0($t0)
    cache   0x14,0($t2)
    addiu   $t0,$t0,4
    bne     $t0,$t1,1b
     nop
    itags   SCP_OPEN_TAGS,8,0
    addiu   $a2,$ra,.Lrun_i-.Lbase
    b       .Lalign
     move   $s1,$zero

.Lseed_data:
    lw      $s1,SCP_D_FIRST($s0)
    lw      $t1,SCP_D_SECOND($s0)
    lw      $s2,SCP_D_MASK($s0)
    lw      $s3,SCP_D_STORE($s0)
    lw      $t0,0($s1)
    lw      $t0,0($t1)
    and     $t2,$t1,$s2
    or      $t2,$t2,$s3
    sw      $zero,4($t2)
    dtag    $s1,SCP_D_OPEN_TAGS
    dtag    $t1,SCP_D_OPEN_TAGS+4
    addiu   $a2,$ra,.Lrun_d-.Lbase

.Lalign:
    lui     $t7,0xa440
    li      $t8,SCA_EDGE_LIMIT
    mfc0    $t9,$9
    addu    $t8,$t8,$t9
    lw      $t6,16($t7)
.Lline:
    mfc0    $t0,$9
    lw      $t1,16($t7)
    mfc0    $t2,$9
    xori    $t3,$t6,SCA_LINE-2
    xori    $t4,$t1,SCA_LINE
    or      $t3,$t3,$t4
    andi    $t3,$t3,0x3ff
    beqz    $t3,.Lbeam
     subu   $t3,$t2,$t8
    bgez    $t3,.Lreturn
     nop
    move    $t9,$t0
    b       .Lline
     move   $t6,$t1
.Lbeam:
    sw      $t6,SCP_EDGE+0($s0)
    sw      $t1,SCP_EDGE+4($s0)
    sw      $t9,SCP_EDGE+8($s0)
    sw      $t2,SCP_EDGE+12($s0)
    ori     $t0,$zero,1
    sw      $t0,SCP_STAGE($s0)
    addiu   $a0,$t2,SCA_END_AGE
    addiu   $a1,$t2,SCA_SP_AGE
    lui     $t2,0xa410
    lui     $t3,0xa404
    lui     $t4,(SCA_COMMAND >> 16)
    gate    $a0
    mfc0    $t0,$9
    sw      $t4,4($t2)
    sync
    mfc0    $t1,$9
    sw      $t0,SCP_END+0($s0)
    sw      $t1,SCP_END+4($s0)

    lw      $t4,SCP_TARGETS+0($s0)
    lw      $t5,SCP_TARGETS+4($s0)
    lw      $t6,SCP_TARGETS+8($s0)
    lw      $t7,SCP_TARGETS+12($s0)
    lw      $s4,SCP_TARGETS+16($s0)
    lw      $s5,SCP_TARGETS+20($s0)
    lw      $s6,SCP_TARGETS+24($s0)
    lw      $s7,SCP_TARGETS+28($s0)
    addiu   $v1,$ra,.Lpoll-.Lbase
    lw      $a0,SCP_TAP_AGE_INPUT($s0)
    ori     $t2,$zero,1
    gate    $a1
    mfc0    $t0,$9
    sw      $t2,16($t3)
    sync
    mfc0    $t1,$9
    sw      $t0,SCP_RELEASE+0($s0)
    sw      $t1,SCP_RELEASE+4($s0)
    ori     $t2,$zero,2
    sw      $t2,SCP_STAGE($s0)
    move    $fp,$t0
    move    $gp,$t1
    li      $t8,SCA_LIMIT
    addu    $t8,$t8,$t1
    addu    $a1,$a0,$t1            /* Optional one-shot cursor deadline. */
    move    $v0,$zero
    move    $a3,$zero             /* Completed instruction target count. */
.Lrepeat:
    jr      $a2
     nop
.Lrun_i:
    jr      $t4
     nop
.Lrun_d:
    .rept SCP_STEPS
    and     $t0,$s1,$s2
    or      $t0,$t0,$s3
    lw      $s1,0($s1)
    sw      $v0,4($t0)
    .endr
.Lpoll:
    addiu   $v0,$v0,1
    mfc0    $t0,$9
    mfc0    $t2,$13
    mfc0    $t1,$9
    andi    $t3,$t2,0x400
    bnez    $t3,.Ldone
     subu   $t3,$t1,$t8
    move    $fp,$t0
    bgez    $t3,.Lsave
     move   $gp,$t1
    beqz    $a0,.Lrepeat
     subu   $t3,$t1,$a1
    bltz    $t3,.Lrepeat
     lui    $t9,0xa404
    mfc0    $t0,$9
    lw      $t2,4($t9)
    mfc0    $t1,$9
    sw      $t0,SCP_TAP+0($s0)
    sw      $t2,SCP_TAP+4($s0)
    sw      $t1,SCP_TAP+8($s0)
    sw      $v0,SCP_TAP+12($s0)
    b       .Lrepeat
     move   $a0,$zero
.Ldone:
    sw      $t0,SCP_SP+8($s0)
    sw      $t1,SCP_SP+12($s0)
    ori     $t3,$zero,3
    sw      $t3,SCP_STAGE($s0)
.Lsave:
    sw      $fp,SCP_SP+0($s0)
    sw      $gp,SCP_SP+4($s0)
    sw      $t2,SCP_SP+16($s0)
    sw      $v0,SCP_WORK+0($s0)
    sw      $a3,SCP_WORK+4($s0)
    sw      $s1,SCP_WORK+8($s0)
    lui     $t0,0xa440
    lw      $t1,16($t0)
    sw      $t1,SCP_BEAM_AFTER($s0)
    lw      $t0,SCP_MODE($s0)
    sltiu   $t0,$t0,SCP_D_WARM
    beqz    $t0,.Ldata_tags
     nop
    itags   SCP_CLOSE_TAGS,8,0
    b       .Lreturn
     nop
.Ldata_tags:
    lw      $t1,SCP_D_SECOND($s0)
    dtag    $s1,SCP_D_CLOSE_TAGS
    dtag    $t1,SCP_D_CLOSE_TAGS+4
.Lreturn:
    lw      $t0,88($sp)
    lw      $t1,92($sp)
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
    ld      $fp,72($sp)
    ld      $gp,80($sp)
    jr      $ra
     addiu  $sp,$sp,112
    .balign 32
.Lhot_end:
accu_sp_cpu_pressure_end:
    .set pop
