#include "cart_sp_stack_reload_layout.h"
#include "cpu/count_phase_gate.inc"
#include "rdram/sru_refresh_poll.inc"

    .set noreorder
    .set noat
    .section .rodata,"a",@progbits
    .balign 32
    .globl csj_runner,csj_runner_end
csj_runner:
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
    sd      $s8,72($sp)
    sd      $gp,80($sp)
    move    $s0,$a0
    lw      $a1,CSJ_ENTRY($s0)
    lw      $a0,CSJ_TARGET($s0)
    lw      $s1,CSJ_SOURCE($s0)
    lw      $a2,CSJ_ORIGIN($s0)
    lw      $a3,CSJ_PHASE($s0)
    lw      $s3,CSJ_EXPECTED+0($s0)
    lw      $s4,CSJ_EXPECTED+4($s0)
    lw      $s8,CSJ_EXPECTED+8($s0)
    lw      $gp,CSJ_EXPECTED+12($s0)
    li      $s2,CSJ_IMEM_SINK

    /* All addresses and values are live before the BANK poll. The stack
       and packet are untouched through the return Count triplet. */
    li      $t0,CDS_CODE
    addiu   $t1,$t0,csj_runner_end-csj_runner
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    sync
    sru_refresh_poll
    beqz    $v1,.Lunwind
     move   $s5,$v0
    move    $s6,$t7
    lw      $s7,16($t9)
    addiu   $t2,$s6,CDS_AGE
2:  mfc0    $t0,$9
    subu    $t0,$t0,$t2
    bltz    $t0,2b
     nop
    lui     $t9,CDS_CODE>>16
    ori     $t9,$t9,(CDS_CODE & 0xffff)+(.Lgate-csj_runner)+20
    accu_count_phase_jump $a2
.Lgate:
    .space 20,0
    b       .Lopen
     move   $v1,$zero
    .balign 32
.Lopen:
    mfc0    $t0,$9
    nop
    nop
    mfc0    $t1,$9
    nop
    nop
    nop
    nop
    mfc0    $t3,$9
    jalr    $a1
     nop
    mfc0    $t6,$9
    nop
    nop
    mfc0    $t7,$9
    nop
    nop
    mfc0    $t9,$9
    lui     $a1,0xa470
    lw      $a1,16($a1)
    or      $a1,$a1,$zero
    mfc0    $ra,$9
    sw      $t0,CSJ_STAMPS+0($s0)
    sw      $t1,CSJ_STAMPS+4($s0)
    sw      $t3,CSJ_STAMPS+8($s0)
    sw      $t6,CSJ_STAMPS+12($s0)
    sw      $t7,CSJ_STAMPS+16($s0)
    sw      $t9,CSJ_STAMPS+20($s0)
    sw      $t2,CSJ_TAPS+0($s0)
    sw      $t4,CSJ_TAPS+4($s0)
    sw      $t5,CSJ_TAPS+8($s0)
    sw      $s5,CSJ_EDGE+0($s0)
    sw      $s6,CSJ_EDGE+4($s0)
    sw      $s7,CSJ_RI+0($s0)
    sw      $a1,CSJ_RI+4($s0)
    sw      $ra,CSJ_AFTER($s0)
    sw      $v0,CSJ_READS+0($s0)
    sw      $a3,CSJ_READS+4($s0)
    sw      $a2,CSJ_READS+8($s0)
    sw      $t8,CSJ_READS+12($s0)
    sw      $v1,CSJ_MARKER($s0)
.Lunwind:
    ld      $ra,0($sp)
    ld      $s0,8($sp)
    ld      $s1,16($sp)
    ld      $s2,24($sp)
    ld      $s3,32($sp)
    ld      $s4,40($sp)
    ld      $s5,48($sp)
    ld      $s6,56($sp)
    ld      $s7,64($sp)
    ld      $s8,72($sp)
    ld      $gp,80($sp)
    jr      $ra
     addiu  $sp,$sp,96
    .balign 32
csj_runner_end:

    .macro csj_stub
    mfc0    $t5,$9
    jr      $ra
     nop
    .endm

    .macro csj_read active,out,expect,offset
    .if \active
    lw      \out,\offset($s1)
    .else
    or      \out,\expect,$zero
    .endif
    .endm

    /* The normal tap separates the LW train from JR and its delay slot.
       The boot-shaped tail keeps its final LW adjacent to JR and taps
       before the four stores. The use pair isolates a single LW followed
       immediately by JR, changing only its jump operand (VR4300 UM §4.3). */
    .macro csj_variant stores,first,more=0,tail=0,use=0,dependent=0
.Lvariant\@:
    .rept CDS_COPIES
9:  mfc0    $t2,$9
    .if \tail
    mfc0    $t4,$9
    sw      $s4,-12($s2)
    sw      $s4,-8($s2)
    sw      $s4,-4($s2)
    .else
    nop
    nop
    nop
    .endif
    .if \stores
    sw      $s4,0($s2)
    .else
    nop
    .endif
    .if \use
    csj_read 0,$a3,$s4,-4
    csj_read 0,$a2,$s8,-8
    csj_read 0,$t8,$gp,-12
    mfc0    $t4,$9
    csj_read 1,$v0,$s3,0
    .else
    csj_read \first,$v0,$s3,0
    csj_read \more,$a3,$s4,-4
    csj_read \more,$a2,$s8,-8
    csj_read \more,$t8,$gp,-12
    .if !\tail
    mfc0    $t4,$9
    .endif
    .endif
    .if \dependent
    jr      $v0
    .else
    jr      $a0
    .endif
     addiu  $v1,$zero,CSJ_DELAY
    .org    9b+CSJ_STUB
    csj_stub
    .org    9b+CSJ_COPY
    .endr
    .org    .Lvariant\@+CSJ_STRIDE
    .endm

    .balign 16
    .globl csj_blocks,csj_blocks_end
csj_blocks:
    csj_variant 0,0
    csj_variant 0,1
    csj_variant 0,1,1
    csj_variant 1,0
    csj_variant 1,1
    csj_variant 1,1,1
    csj_variant 1,0,0,1,0,1
    csj_variant 1,1,1,1,0,1
    csj_variant 0,1,0,0,1,0
    csj_variant 0,1,0,0,1,1
csj_blocks_end:

    .globl csj_sp_stub,csj_sp_stub_end
csj_sp_stub:
    csj_stub
csj_sp_stub_end:
