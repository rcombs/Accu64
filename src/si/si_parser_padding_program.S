#include "si_parser_padding_layout.h"

    .set push
    .set noreorder
    .set noat
    .section .rodata.accu64.after_scopes.final.147.si_parser_padding,"a",@progbits
    .balign 32
    .globl ppc_image,ppc_wr,ppc_load,ppc_end
#include "si_serial_phase.inc"

    /* Publish timestamp pairs without relying on the upper bits of MFC0. */
    .macro ppc_pack dest,first,last,temp
    dsll32  \dest,\first,0
    dsll32  \temp,\last,0
    dsrl32  \temp,\temp,0
    or      \dest,\dest,\temp
    .endm

/* a0 = fixed trace, a1 = physical upload, a2 = probe age in CPU clocks.
   From the warmed phase reference to the dependent probe close, only
   the deliberate SI register accesses and PIF loads touch the bus. */
ppc_image:
    addiu   $sp,$sp,-96
    sd      $ra,0($sp)
    sd      $s0,8($sp)
    sd      $s1,16($sp)
    sd      $s2,24($sp)
    sd      $s3,32($sp)
    sd      $s4,40($sp)
    sd      $s5,48($sp)
    sd      $s6,56($sp)
    sd      $s7,64($sp)
    sd      $gp,72($sp)
    sd      $fp,80($sp)

    li      $t0,SIL_RUNNER
    addiu   $t1,$t0,ppc_end-ppc_image
.Lwarm:
    cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,.Lwarm
     nop
    lui     $s0,0xa480
    lui     $s1,0xa430
    li      $s2,0xbfc007c0
    li      $a3,0x1fc007c0
    sw      $a1,0($s0)
    sync

    lw      $a1,56($s2)
    or      $a1,$a1,$zero
    si_count_taps $s3,$s4,$s5
    /* CP0 Count advances on alternate CPU clocks (VR4300 UM §6.3.3). */
    subu    $v1,$s4,$s3
    addiu   $v1,$v1,-1
    bal     .Lgate
     addiu  $v0,$s3,PPC_START
    si_count_taps $t6,$t7,$t8
ppc_wr:
    sw      $a3,16($s0)
    sync
    move    $s6,$zero
    move    $s7,$zero
    move    $gp,$t8
    move    $fp,$t8
.Lpoll:
    mfc0    $t0,$9
    lw      $k0,24($s0)
    mfc0    $t1,$9
    lw      $k1,8($s1)
    mfc0    $t2,$9
    bnez    $s6,.Lirq
     andi   $t3,$k0,3
    bnez    $t3,.Lbusy
     nop
    ppc_pack $s6,$gp,$t1,$t3
    b       .Lirq
     nop
.Lbusy:
    move    $gp,$t0
.Lirq:
    bnez    $s7,.Ldone
     andi   $t3,$k1,2
    beqz    $t3,.Lclear
     nop
    ppc_pack $s7,$fp,$t2,$t3
    b       .Ldone
     nop
.Lclear:
    move    $fp,$t1
.Ldone:
    beqz    $s6,.Ldeadline
     nop
    bnez    $s7,.Lready
     nop
.Ldeadline:
    subu    $t3,$t2,$t6
    sltiu   $t3,$t3,16384
    bnez    $t3,.Lpoll
     nop
    b       .Lbad
     nop

.Lready:
    si_count_taps $t0,$t1,$fp
    ppc_pack $gp,$t0,$t1,$t2
    sw      $zero,24($s0)
    sync
    subu    $t1,$t1,$t0
    addiu   $t1,$t1,-1
    addu    $t1,$t1,$a2
    srl     $v0,$t1,1
    addu    $v0,$v0,$t0
    bal     .Lgate
     andi   $v1,$t1,1
    si_count_taps $t0,$t1,$t2
ppc_load:
    lw      $a3,56($s2)
    or      $a3,$a3,$zero
    si_count_taps $t3,$t4,$t5

    si_save_count PPC_REF,$s3,$s4,$s5
    si_save_count PPC_WR,$t6,$t7,$t8
    dsrl32  $s3,$s6,0
    dsrl32  $s4,$s7,0
    dsrl32  $s5,$gp,0
    sw      $s3,PPC_BUSY($a0)
    sw      $s6,PPC_BUSY+4($a0)
    sw      $s4,PPC_IRQ($a0)
    sw      $s7,PPC_IRQ+4($a0)
    si_save_count PPC_READY,$s5,$gp,$fp
    si_save_count PPC_OPEN,$t0,$t1,$t2
    si_save_count PPC_CLOSE,$t3,$t4,$t5
    sw      $a1,PPC_GUARD_VALUE($a0)
    sw      $a3,PPC_READ_VALUE($a0)
    sw      $k0,PPC_WR_STATUS($a0)
    sw      $k1,PPC_WR_MI($a0)
    b       .Lreturn
     move   $v0,$zero
.Lgate:
    si_gate_count .Lbad
.Lbad:
    li      $v0,1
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
    ld      $gp,72($sp)
    ld      $fp,80($sp)
    jr      $ra
     addiu  $sp,$sp,96
    .balign 32
ppc_end:
    .set pop
