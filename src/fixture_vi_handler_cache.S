#include "vi_handler_cache_layout.h"

    .set push
    .set noreorder
    .set noat
    .section .rodata,"a",@progbits
    .balign 32
    .globl accu_vhc_handler, accu_vhc_handler_end, accu_vhc_dispatch
    .globl accu_vhc_runner, accu_vhc_runner_end, accu_vhc_spin, accu_vhc_spin_end, accu_vhc_resume

    .macro context op
    .set line,0
    .irp reg,v0,v1,a0,a1,a2,a3,t0,t1,t2,t3,t4,t5,t6,t7,t8,t9
    .ifc \op,seed
    ori     $\reg,$zero,VHC_LINE_FIRST+line
    .else
    .ifc \op,check
    xori    $k1,$\reg,VHC_LINE_FIRST+line
    or      $k0,$k0,$k1
    .else
    \op     $\reg,16*line($sp)
    .endif
    .endif
    .set line,line+1
    .endr
    .endm

accu_vhc_handler:
    /* The fixed general vector stamps Count in its jump delay slot. */
    sw      $k1,VHC_ENTRY($s0)
    context sd
    mfc0    $k1,$9
    sw      $k1,VHC_SAVED($s0)
    b       accu_vhc_dispatch
     nop

    .balign 32
accu_vhc_dispatch:
    mfc0    $k1,$9
    sw      $k1,VHC_DISPATCH($s0)
    mfc0    $t0,$13
    mfc0    $t1,$14
    mfc0    $t2,$12
    sw      $t0,VHC_CAUSE($s0)
    sw      $t1,VHC_EPC($s0)
    sw      $t2,VHC_ENTRY_SR($s0)
    move    $t0,$zero
    .set line,VHC_REGS
    .rept VHC_DATA_LINES
    lw      $t1,16*line($sp)
    addu    $t0,$t0,$t1
    .set line,line+1
    .endr
    mfc0    $k1,$9
    sw      $k1,VHC_BODY_END($s0)
    sw      $t0,VHC_CHECKSUM($s0)

    lui     $t0,0xa430
    lui     $t1,0xa440
    lw      $t2,8($t0)
    lw      $t3,16($t1)
    sw      $t2,VHC_MI_BEFORE($s0)
    sw      $t3,VHC_IRQ_BEAM($s0)
    sw      $zero,16($t1)
    sync
    lw      $t2,8($t0)
    sw      $t2,VHC_MI_AFTER($s0)
    mtc0    $s2,$14
    ori     $t0,$s1,2
    mtc0    $t0,$12
    context ld
    mfc0    $k1,$9
    sw      $k1,VHC_ERET($s0)
    eret
     nop
    .balign 32,0
accu_vhc_handler_end:

accu_vhc_runner:
    addiu   $sp,$sp,-80
    sd      $ra,0($sp)
    sd      $s0,8($sp)
    sd      $s1,16($sp)
    sd      $s2,24($sp)
    sd      $s3,32($sp)
    sd      $s4,40($sp)
    sd      $s5,48($sp)
    sd      $s6,56($sp)
    sd      $s7,64($sp)
    move    $s5,$sp
    li      $sp,VHC_FRAME
    move    $s0,$a0
    move    $s1,$a1
    bal     .Lrunner_pc
     nop
.Lrunner_pc:
    addiu   $s2,$ra,accu_vhc_resume-.Lrunner_pc
    move    $s7,$zero

    /* Every cache-working address is fixed. The only choices are the
       tags filled at the primary indices and the target of the store. */
    li      $t0,VHC_RUNNER
    addiu   $t1,$t0,accu_vhc_runner_end-accu_vhc_runner
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    li      $t0,0x80000180
    cache   0x14,0($t0)
    li      $t0,VHC_HANDLER
    addiu   $t1,$t0,accu_vhc_handler_end-accu_vhc_handler
2:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,2b
     nop
    addiu   $t1,$a2,accu_vhc_handler_end-accu_vhc_handler
3:  cache   0x14,0($a2)
    addiu   $a2,$a2,32
    bne     $a2,$t1,3b
     nop
    move    $t0,$s0
    addiu   $t1,$s0,VHC_LIVE_BYTES
.Lwarm_live:
    lw      $t2,0($t0)
    addiu   $t0,$t0,16
    sltu    $t2,$t0,$t1
    bnez    $t2,.Lwarm_live
     nop
    li      $t0,VHC_D_SINK
    addiu   $t1,$t0,VHC_FRAME_BYTES
.Lwarm_sink:
    lw      $t2,0($t0)
    addiu   $t0,$t0,16
    bne     $t0,$t1,.Lwarm_sink
     nop
    move    $t0,$sp
    addiu   $t1,$sp,VHC_FRAME_BYTES
    lw      $t3,VHC_STORE($s0)
    li      $t4,VHC_DIRTY_WORD
4:  lw      $t2,0($t0)
    addiu   $t0,$t0,16
    bne     $t0,$t1,4b
     nop
    addiu   $t1,$a3,VHC_FRAME_BYTES
5:  lw      $t2,0($a3)
    sw      $t4,8($t3)
    addiu   $a3,$a3,16
    bne     $a3,$t1,5b
     addiu  $t3,$t3,16
    sync
    li      $t0,VHC_D_ALIAS+0x20000000
    lw      $t1,8($t0)
    lw      $t2,VHC_FRAME_BYTES-8($t0)
    sw      $t1,VHC_VICTIM_BEFORE($s0)
    sw      $t2,VHC_VICTIM_BEFORE+4($s0)
    addiu   $a0,$s0,VHC_I_BEFORE
    bal     .Ltags
     addiu  $a1,$s0,VHC_D_BEFORE

.Lalign:
    lui     $s3,0xa440
    li      $t6,VHC_EDGE_LIMIT
    mfc0    $t5,$9
    mfc0    $t0,$9
    lw      $t2,16($s3)
.Lfind:
    mfc0    $t1,$9
    lw      $t3,16($s3)
    mfc0    $t4,$9
    andi    $t8,$t2,0x3fe
    xori    $t8,$t8,VHC_ANCHOR-2
    bnez    $t8,.Lnext
     andi   $t8,$t3,0x3fe
    xori    $t8,$t8,VHC_ANCHOR
    beqz    $t8,.Larm
     nop
.Lnext:
    subu    $t8,$t4,$t5
    sltu    $t8,$t8,$t6
    move    $t2,$t3
    bnez    $t8,.Lfind
     move   $t0,$t1
    ori     $t0,$zero,1
    b       .Ltimeout
     nop

.Larm:
    sw      $t2,VHC_PRE_BEAM($s0)
    sw      $t3,VHC_BEAM($s0)
    sw      $t0,VHC_EDGE_LO($s0)
    sw      $t4,VHC_EDGE_HI($s0)
    sw      $sp,VHC_STACK($s0)
    sw      $zero,16($s3)
    sync
    lui     $t0,0xa430
    lw      $t1,8($t0)
    sw      $t1,VHC_ARM_MI($s0)
    context seed
    mfc0    $k1,$9
    sw      $k1,VHC_ENABLE($s0)
    addiu   $s6,$k1,VHC_WAIT_LIMIT
    ori     $k0,$s1,0x401
    mtc0    $k0,$12
    nop
    nop
    nop
    b       accu_vhc_spin
     nop

    .balign 32
accu_vhc_spin:
    mfc0    $k0,$9
    subu    $k1,$k0,$s6
    bltz    $k1,accu_vhc_spin
     nop
accu_vhc_spin_end:
    mtc0    $s1,$12
    nop
    nop
    ori     $t0,$zero,2
.Ltimeout:
    sw      $t0,VHC_TIMEOUT($s0)
    beqz    $s7,.Lcopy
     nop
    b       .Lexit
     nop

    .balign 32
accu_vhc_resume:
    mfc0    $k1,$9
    sw      $k1,VHC_RESUME($s0)
    mfc0    $k1,$12
    sw      $k1,VHC_EXIT_SR($s0)
    move    $k0,$zero
    context check
    dsrl32  $k1,$k0,0
    or      $k0,$k0,$k1
    sw      $k0,VHC_REG_ERRORS($s0)
    ori     $t0,$zero,1
    sw      $t0,VHC_DONE($s0)
    bnez    $s7,.Lexit
     nop

    /* Finish the cold-path witnesses before any C code or explicit
       writeback. The next interrupt uses the same live record and SP. */
    li      $t0,VHC_D_ALIAS+0x20000000
    lw      $t1,8($t0)
    lw      $t2,VHC_FRAME_BYTES-8($t0)
    sw      $t1,VHC_VICTIM_AFTER($s0)
    sw      $t2,VHC_VICTIM_AFTER+4($s0)
    addiu   $a0,$s0,VHC_I_AFTER
    bal     .Ltags
     addiu  $a1,$s0,VHC_D_AFTER
.Lcopy:
    move    $t0,$s0
    addiu   $t1,$s0,VHC_FIRST
    addiu   $t2,$s0,VHC_STAMP_BYTES
6:  lw      $t3,0($t0)
    sw      $zero,0($t0)
    sw      $t3,0($t1)
    addiu   $t0,$t0,4
    bne     $t0,$t2,6b
     addiu  $t1,$t1,4
    lw      $t0,VHC_FIRST+VHC_DONE($s0)
    beqz    $t0,.Lexit
     ori    $s7,$zero,1
    b       .Lalign
     nop

.Lexit:
    move    $sp,$s5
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
     addiu  $sp,$sp,80

.Ltags:
    li      $t0,VHC_HANDLER
    addiu   $t1,$t0,accu_vhc_handler_end-accu_vhc_handler
7:  cache   0x04,0($t0)
    nop
    nop
    nop
    mfc0    $t2,$28
    addiu   $t0,$t0,32
    sw      $t2,0($a0)
    bne     $t0,$t1,7b
     addiu  $a0,$a0,4
    move    $t0,$sp
    addiu   $t1,$sp,VHC_FRAME_BYTES
8:  cache   0x05,0($t0)
    nop
    nop
    nop
    mfc0    $t2,$28
    addiu   $t0,$t0,16
    sw      $t2,0($a1)
    bne     $t0,$t1,8b
     addiu  $a1,$a1,4
    jr      $ra
     nop
    .balign 32,0
accu_vhc_runner_end:
    .set pop
