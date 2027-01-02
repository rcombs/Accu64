#include "pif_return_stamp_layout.h"

    .section .rodata.accu64.after_scopes.final.187.pif_return_stamp,"a",@progbits
    .balign 32
    .globl pfst_image,pfst_end,pfst_gap1,pfst_gap2,pfst_close,pfst_tagged,pfst_slot,pfst_straight

    .macro pfst_body image,end,gap
    .balign 32
\image:

    /* a2 carries the poisoned tap across the anchor and JALR. Nothing
       between the two triplets reads a stack or sample line. */
    /* The caller grades the full SI status against its inherited value. */
    pzf_begin \end-\image,.Lpfst_restore\@,reject=0x1003
    beqz    $s6,.Lpfst_gap\@
     nop
    nop
.Lpfst_gap\@:
    bnez    $a3,.Lpfst_gap\@
     addiu  $a3,$a3,-1
    nop
    pzf_taps $t7,$t8,$t9
    jalr    $a1
     nop
    .if \gap == 0
pfst_close:
    .endif
    .rept \gap
    nop
    .endr
    /* Keep the first cached tap at the return PC. The delay-slot MFC0
       writes a separate GPR, saved after all three independent reads.
       See VR4300 UM sections 4.6.7, 6.3.3 and chapter 19. */
    pzf_taps $a1,$v1,$at

    pzf_save PZF_ANCHOR_OPEN,$t0,$t1,$t2
    pzf_save PZF_ANCHOR_CLOSE,$t4,$t5,$t6
    pzf_save PZF_OPEN,$t7,$t8,$t9
    pzf_save PZF_CLOSE,$a1,$v1,$at
    sw      $t3,PZF_ANCHOR_VALUE($a0)
    sw      $v0,PZF_WITNESS($a0)
    sw      $a2,PRS_INTERIOR($a0)
    sw      $ra,PRS_LINK($a0)
    mfc0    $t4,$12
    lw      $t0,24($s3)
    lw      $t1,8($s4)
    mfc0    $t2,$9
    sw      $t4,PRS_CPU_STATUS($a0)
    sw      $t0,PZF_POST_STATUS($a0)
    sw      $t1,PZF_POST_MI($a0)
    sw      $t2,PZF_POST_COUNT($a0)
.Lpfst_restore\@:
    sw      $s0,PZF_PRE_STATUS($a0)
    sw      $s1,PZF_PRE_MI($a0)
    sw      $s2,PZF_QUIET_START($a0)
    sw      $s7,PZF_BANK($a0)
    sw      $fp,PZF_BANK+4($a0)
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
    jr      $ra
     daddiu $sp,$sp,80

    /* Keep all cached stubs at identical PCs as the landing gap varies. */
    .org \image+PRS_CACHED_OFFSET
    .if \gap == 0
pfst_tagged:
    .endif
    jr      $ra
     ori    $v0,$zero,PZF_TAG
    nop
    nop
    .balign 16
    .if \gap == 0
pfst_slot:
    .endif
    jr      $ra
     mfc0   $a2,$9
    nop
    nop
    .balign 16
    .if \gap == 0
pfst_straight:
    .endif
    ori     $v0,$zero,PZF_TAG
    mfc0    $a2,$9
    jr      $ra
     nop
    .balign 32
\end:
    .endm

    pfst_body pfst_image,pfst_end,0
    pfst_body pfst_gap1,.Lpfst_gap1_end,1
    pfst_body pfst_gap2,.Lpfst_gap2_end,2
