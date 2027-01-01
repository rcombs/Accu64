#include "dirty_ld_context_layout.h"
#include "cpu/count_phase_gate.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata,"a",@progbits
    .balign 32
    .globl dlr_image, dlr_end, dlr_body, dlr_close, dlr_report
    .macro dlr_tags offset
    addiu   $t0,$s0,\offset
    move    $t1,$s1
    move    $t2,$s3
1:  cache   0x05,0($t1)
    nop
    nop
    mfc0    $t3,$28
    sw      $t3,0($t0)
    addiu   $t1,$t1,16
    addiu   $t2,$t2,-1
    bnez    $t2,1b
     addiu  $t0,$t0,4
    cache   0x05,0($s2)
    nop
    nop
    mfc0    $t3,$28
    sw      $t3,\offset+4*DLR_SLOTS($s0)
    .endm

    .macro dlr_runner name,blank=0,save=0
\name\()_image:
    addiu   $sp,$sp,-(48+16*(\blank+\save))
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)
    .if \blank || \save
    sd      $s6,48($sp)
    sd      $s7,56($sp)
    .endif
    move    $s0,$a0
    li      $s1,DLR_FRAME
    li      $s2,DLR_TAIL
    lw      $s3,DLR_LINES($s0)
    lw      $s4,DLR_STATE($s0)
    lw      $s5,DLR_VICTIM($s0)
    .if \blank || \save
    lw      $s6,DLB_PRIMER($s0)
    lw      $s7,DLB_CONTROL($s0)
    .endif
    mfc0    $t0,$28
    mfc0    $t1,$29
    sw      $t0,DLR_TAG_SAVE($s0)
    sw      $t1,DLR_TAG_SAVE+4($s0)

    li      $t0,CLR_RUNNER
    addiu   $t1,$t0,\name\()_end-\name\()_image
2:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,2b
     nop

    /* Prepare demand indices after the caller has touched its stack.
       The original profiles keep slot 1 resident in a multi-line prefix. */
    cache   0x01,0($s2)       /* Start the trailing demand with an invalid index. */
    move    $t0,$zero
    li      $t5,DLR_DIRT
3:  sll     $t1,$t0,4
    .if \blank || \save
    addu    $t3,$s1,$t1
    .else
    ori     $t2,$zero,1
    beq     $t0,$t2,4f
     addu   $t3,$s1,$t1
    .endif
    beqz    $s4,4f
     nop
    addu    $t3,$s5,$t1
    xori    $t2,$s4,2
    bnez    $t2,4f
     nop
    sw      $t5,0($t3)
    b       5f
     nop
4:  lw      $t4,0($t3)
5:  addiu   $t0,$t0,1
    bne     $t0,$s3,3b
     nop
    dlr_tags DLR_PRE

    .if \blank
    /* Both arms arrive with the same enabled geometry after crossing
       an empty field. Bracket line 192 before selecting the VI type. */
    lui     $a1,0xa440
    ori     $t9,$zero,DLB_LINE
    mfc0    $t8,$9
    ori     $t7,$zero,DLR_RI_LIMIT
    sll     $t7,$t7,4
    addu    $t8,$t8,$t7
    mfc0    $t0,$9
.Lbeam\@:
    mfc0    $t6,$9
    lw      $t1,16($a1)
    mfc0    $t2,$9
    andi    $t7,$t1,0x3fe
    beq     $t7,$t9,.Lbeam_found\@
     subu   $t7,$t2,$t8
    bltz    $t7,.Lbeam\@
     move   $t0,$t6
    b       .Ldlr_restore\@
     nop
.Lbeam_found\@:
    sw      $t0,DLB_VI_EDGE($s0)
    sw      $t2,DLB_VI_EDGE+4($s0)
    sw      $t1,DLB_VI_LINE($s0)
    ori     $s5,$zero,2
    .endif

    lui     $a2,0xa470
    .if \blank
    mfc0    $k0,$9
    .endif
    lw      $t5,16($a2)
    mfc0    $t8,$9
    ori     $t7,$zero,DLR_RI_LIMIT
    addu    $t8,$t8,$t7
    lui     $t9,1
6:  mfc0    $t2,$9
    lw      $t6,16($a2)
    mfc0    $t3,$9
    xor     $t7,$t5,$t6
    bne     $t7,$t9,7f
     and    $t7,$t6,$t9
    bnez    $t7,8f
     nop
7:  subu    $t7,$t3,$t8
    .if \blank
    move    $k0,$t2
    .endif
    bltz    $t7,6b
     move   $t5,$t6
    /* Keep timings even if a reference does not expose the RI edge.
       Empty edge stamps keep this visit out of the physical grade. */
    b       9f
     sw     $t6,DLR_RI+8($s0)
8:
    .if \blank
    beqz    $s5,.Ldlb_open_edge\@
     addiu  $s5,$s5,-1
    bnez    $s5,.Ldlb_switch\@
     nop
    sw      $k0,DLB_SECOND_RI($s0)
    b       .Ldlb_next_edge\@
     sw     $t3,DLB_SECOND_RI+4($s0)
.Ldlb_switch\@:
    /* Switch at the first common RI edge. Keep both arms on the same
       following rising edges while the stopped beam settles. */
    sw      $k0,DLB_FIRST_RI($s0)
    sw      $t3,DLB_FIRST_RI+4($s0)
    lw      $t0,16($a1)
    sw      $t0,DLB_BEAM_RI($s0)
    sw      $s7,0($a1)
.Ldlb_next_edge\@:
    move    $k0,$t2
    b       6b
     move   $t5,$t6
.Ldlb_open_edge\@:
    sw      $k0,DLR_RI($s0)
    .else
    sw      $t2,DLR_RI($s0)
    .endif
    sw      $t3,DLR_RI+4($s0)
    sw      $t6,DLR_RI+8($s0)
9:
    lw      $t6,DLR_AGE($s0)
    lw      $a3,DLR_PHASE($s0)
    lw      $s4,DLR_ORIGIN($s0)
    addu    $t6,$t6,$t3
    sync
    .if \blank || \save
    ld      $v0,DLB_SOURCE($s0)
    ld      $v1,DLB_SOURCE+8($s0)
    /* This is the final external access before the timed path. */
    lw      $k1,0($s6)
    .else
    move    $v1,$zero
    .endif
10: mfc0    $t8,$9
    subu    $t8,$t8,$t6
    bltz    $t8,10b
     nop

    li      $t9,CLR_RUNNER
    addiu   $t9,$t9,.Ldlr_runway\@-\name\()_image+20
    accu_count_phase_jump $s4
.Ldlr_runway\@:
    .rept 5
    nop
    .endr
    b       .Ldlr_open\@
     nop
    .balign 32
.Ldlr_open\@:
    mfc0    $t5,$9
    nop
    nop
    mfc0    $t6,$9
    nop
    nop
    nop
    nop
    mfc0    $t7,$9
\name\()_body:
    /* Every installed prefix starts here. VR4300 UM §§4.9, 11.3.2
       allow continuation while a dirty victim is still buffered. */
    .space 4 * (DLR_SLOTS * 2 + 5)
\name\()_report:
    sync
    mfc0    $a3,$9
    mfc0    $t2,$9
    lw      $t3,16($a2)
    mfc0    $t4,$9
    lui     $t0,0xa440
    lw      $t0,16($t0)
    sw      $t0,DLR_BEAM($s0)
    sw      $t5,DLR_STAMPS($s0)
    sw      $t6,DLR_STAMPS+4($s0)
    sw      $t7,DLR_STAMPS+8($s0)
    sw      $t8,DLR_STAMPS+12($s0)
    sw      $t9,DLR_STAMPS+16($s0)
    sw      $a3,DLR_STAMPS+20($s0)
    sw      $t2,DLR_RI+12($s0)
    sw      $t4,DLR_RI+16($s0)
    sw      $t3,DLR_RI+20($s0)
    sd      $v0,DLR_VALUES($s0)
    sd      $v1,DLR_VALUES+8($s0)
    sd      $a1,DLR_VALUES+16($s0)
    .if \blank || \save
    sw      $k1,DLB_PRIMED($s0)
    .endif
    dlr_tags DLR_POST
.Ldlr_restore\@:
    lw      $t0,DLR_TAG_SAVE($s0)
    lw      $t1,DLR_TAG_SAVE+4($s0)
    mtc0    $t0,$28
    mtc0    $t1,$29
    ld      $s0,0($sp)
    ld      $s1,8($sp)
    ld      $s2,16($sp)
    ld      $s3,24($sp)
    ld      $s4,32($sp)
    ld      $s5,40($sp)
    .if \blank || \save
    ld      $s6,48($sp)
    ld      $s7,56($sp)
    .endif
    jr      $ra
     addiu  $sp,$sp,48+16*(\blank+\save)

\name\()_close:
    mfc0    $t8,$9
    ld      $a1,0($s2)
    mfc0    $t9,$9
    nop
    nop
    .balign 32
\name\()_end:
    .endm
    dlr_runner dlr

    .section .rodata.accu64.after_scopes.final.194.dlr_blank,"a",@progbits
    .balign 32
    .globl dlb_image, dlb_end, dlb_body, dlb_close, dlb_report
    dlr_runner dlb,1

    .section .rodata.accu64.after_scopes.final.194.dsa,"a",@progbits
    .balign 32
    .globl dsa_image, dsa_end, dsa_body, dsa_close, dsa_report
    dlr_runner dsa,0,1
    .set pop
