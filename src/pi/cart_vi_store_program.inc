#include "cart_vi_store_layout.h"

    .set push
    .set noreorder
    .set noat
    .section .rodata.cart_vi_store,"a",@progbits
    .balign 32
    .globl cvs_runner,cvs_runner_end
cvs_runner:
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
    move    $a0,$a1
    lw      $a2,CVS_ORIGIN($s0)
    lw      $a3,CVS_PHASE($s0)
    lw      $s1,CVS_ADDRS+0($s0)
    lw      $s2,CVS_ADDRS+4($s0)
    lw      $s3,CVS_ADDRS+8($s0)
    lw      $s4,CVS_ADDRS+12($s0)
    lw      $s8,CVS_VALUES+0($s0)
    lw      $gp,CVS_VALUES+4($s0)
    lw      $t5,CVS_VALUES+8($s0)
    lw      $t8,CVS_VALUES+12($s0)
    lw      $a1,CVS_ENTRY($s0)
    nop

    /* Warm the same code lines for both issuers. From BANK acquisition
       through the last exterior tap, only the planned MMIO can use data. */
    li      $t0,CPW_CODE
    cache   0x14,CPW_COPY_OFF($t0)
    cache   0x14,CPW_COPY_OFF+32($t0)
    addiu   $t1,$t0,cvs_runner_end-cvs_runner
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    sync
    sru_refresh_poll
    beqz    $v1,.Lcvs_unwind
     move   $s5,$v0
    move    $s6,$t7
    lw      $s7,16($t9)
    addiu   $t2,$s6,CDS_AGE
2:  mfc0    $t0,$9
    subu    $t0,$t0,$t2
    bltz    $t0,2b
     nop
    lui     $t9,CPW_CODE>>16
    ori     $t9,$t9,(CPW_CODE & 0xffff)+(.Lcvs_gate-cvs_runner)+20
    accu_count_phase_jump $a2
.Lcvs_gate:
    .space 20,0
    b       .Lcvs_open
     nop
    .balign 32
.Lcvs_open:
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
    mfc0    $t5,$9
    nop
    nop
    mfc0    $t6,$9
    nop
    nop
    mfc0    $t7,$9

    lui     $t9,0xa470
    lw      $t9,16($t9)
    or      $t9,$t9,$zero
    mfc0    $t8,$9
    sw      $t0,CVS_OPEN+0($s0)
    sw      $t1,CVS_OPEN+4($s0)
    sw      $t3,CVS_OPEN+8($s0)
    sw      $t5,CVS_CLOSE+0($s0)
    sw      $t6,CVS_CLOSE+4($s0)
    sw      $t7,CVS_CLOSE+8($s0)
    sw      $t2,CVS_TAPS+0($s0)
    sw      $t4,CVS_TAPS+4($s0)
    sw      $s5,CVS_EDGE+0($s0)
    sw      $s6,CVS_EDGE+4($s0)
    sw      $s7,CVS_RI+0($s0)
    sw      $t9,CVS_RI+4($s0)
    sw      $t8,CVS_AFTER($s0)
    sw      $v0,CVS_READS+0($s0)
    sw      $v1,CVS_READS+4($s0)
    sw      $a2,CVS_READS+8($s0)
    sw      $a3,CVS_READS+12($s0)
.Lcvs_unwind:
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
cvs_runner_end:

    /* VR4300 UM §4.3 describes the load-to-consumer interlock. Changing
       only the SW data register retains the same address, value and PC
       offset. No stamp or other opcode intrudes between LW and SW. */
    .macro cvs_pair arm,addr,expected,loaded,offset
    .if \arm == 0
    or      \loaded,\expected,$zero
    .else
    lw      \loaded,0(\addr)
    .endif
    .if \arm == 2
    sw      \expected,\offset($a0)
    .elseif \arm == 3
    sw      \loaded,\offset($a0)
    .else
    nop
    .endif
    .endm

    .macro cvs_variant arm,long
.Lcvs_variant\@:
    .rept CDS_COPIES
9:
    mfc0    $t2,$9
    cvs_pair \arm,$s1,$s8,$v0,0
    cvs_pair \long*\arm,$s2,$gp,$v1,4
    cvs_pair \long*\arm,$s3,$t5,$a2,8
    cvs_pair \long*\arm,$s4,$t8,$a3,12
    mfc0    $t4,$9
    jr      $ra
     nop
    .if .-9b != CVS_COPY
    .error "CVS body size differs from its fixed stride"
    .endif
    .endr
    .endm

    .globl cvs_blocks,cvs_blocks_end
    .balign 16
cvs_blocks:
    cvs_variant 0,0
    cvs_variant 1,0
    cvs_variant 2,0
    cvs_variant 3,0
    cvs_variant 0,1
    cvs_variant 1,1
    cvs_variant 2,1
    cvs_variant 3,1
cvs_blocks_end:

    /* Same twelve opcodes and registers as CVS1. Independent SW always
       takes its operand from the primed register. VR4300 UM §§4.3 and 4.9
       separate load use from write buffering. The next opcode is a cart
       fetch in every case, even when the next data LW is replaced. */
    .macro cvs_mask_pair loads,stores,slot,addr,expected,loaded
    .if (\loads >> \slot) & 1
    lw      \loaded,0(\addr)
    .else
    or      \loaded,\expected,$zero
    .endif
    .if (\stores >> \slot) & 1
    sw      \expected,4*\slot($a0)
    .else
    nop
    .endif
    .endm

    .macro cvs_mask_variant loads,stores
    .rept CDS_COPIES
9:
    mfc0    $t2,$9
    cvs_mask_pair \loads,\stores,0,$s1,$s8,$v0
    cvs_mask_pair \loads,\stores,1,$s2,$gp,$v1
    cvs_mask_pair \loads,\stores,2,$s3,$t5,$a2
    cvs_mask_pair \loads,\stores,3,$s4,$t8,$a3
    mfc0    $t4,$9
    jr      $ra
     nop
    .if .-9b != CVS_COPY
    .error "Store-mask body size differs from its fixed stride"
    .endif
    .endr
    .endm

    .globl cvs_mask_blocks,cvs_mask_blocks_end
    .balign 16
cvs_mask_blocks:
#define CVS_MASKS(loads, stores) cvs_mask_variant loads,stores
#include "cart_vi_store_masks.inc"
#undef CVS_MASKS
cvs_mask_blocks_end:
    .set pop
