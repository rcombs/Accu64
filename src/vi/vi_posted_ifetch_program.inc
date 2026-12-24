#include "vi_posted_ifetch_layout.h"
#include "cpu/count_phase_gate.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata,"a",@progbits
    .globl vif_image, vif_end, vif_boundary, vif_read, vif_store
    .globl vir_image, vir_end, vir_boundary, vir_read, vir_gate_branch, vir_stores
    .globl vih_image, vih_end, vih_boundary, vih_read, vih_slots

    .macro vif_tags offset,first,slots:vararg
    li      $t0,VIF_CODE+\first
    .irp    k,\slots
    cache   0x04,0($t0)
    nop
    nop
    nop
    mfc0    $t1,$28
    sw      $t1,\offset+\k($s0)
    addiu   $t0,$t0,32
    .endr
    .endm

    .macro vif_triplet first,middle,last
    mfc0    \first,$9
    nop
    nop
    mfc0    \middle,$9
    nop
    nop
    mfc0    \last,$9
    .endm

    .macro vif_opening
    mfc0    $t0,$9
    nop
    nop
    mfc0    $t1,$9
    nop
    nop
    nop
    nop
    mfc0    $t2,$9
    .endm

    .macro vih_dtag offset
    cache   0x05,0($a0)
    nop
    nop
    nop
    mfc0    $t0,$28
    sw      $t0,\offset($s0)
    .endm

    .macro vif_worker image,end,boundary,read,redirect=0,interleave=0
    .balign 32
\image:
    addiu   $sp,$sp,-16
    sd      $s0,0($sp)
    mfc0    $t0,$28
    mfc0    $t1,$29
    sw      $t0,8($sp)
    sw      $t1,12($sp)
    move    $s0,$a0
    lw      $a3,VIF_PHASE($s0)
    lw      $t2,VIF_INVALIDATE($s0)
    .if \interleave
    /* Fill D before priming the code. The data index is disjoint from
       the worker's stamps and RI snapshot. */
    li      $a0,VIH_DATA
    lw      $t0,0($a0)
    .endif
    li      $t0,VIF_CODE
    addiu   $t1,$t0,\end-\image
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    /* The same operation always invalidates one line. A hot visit uses a
       warmed dummy line in the same page. See VR4300 UM §§11.3.3 and 16. */
    cache   0x00,0($t2)
    vif_tags VIF_PRE_TAGS,VIF_NEXT_OFF-32,0,4,8
    .if \interleave
    vih_dtag VIH_D_PRE
    .endif
    .if \redirect
    b       .Lvir_prep\@
     lui    $v0,(VWT_ORIGIN >> 16)
.Lvir_resume\@:
    .endif

    lui     $a1,0xa440
    ori     $v1,$zero,320
    lw      $t0,16($a1)
    sw      $t0,VIF_BEAM($s0)
    lui     $a2,0xa470
    lw      $t5,16($a2)
    mfc0    $t8,$9
    ori     $t7,$zero,VWT_WAIT
    addu    $t8,$t8,$t7
    lui     $t9,1
2:  mfc0    $t2,$9
    lw      $t6,16($a2)
    mfc0    $t3,$9
    xor     $t7,$t5,$t6
    bne     $t7,$t9,3f
     and    $t7,$t6,$t9
    bnez    $t7,4f
     nop
3:  subu    $t7,$t3,$t8
    bltz    $t7,2b
     move   $t5,$t6
    b       5f
     sw     $t6,VIF_RI+8($s0)
4:  sw      $t2,VIF_RI($s0)
    sw      $t3,VIF_RI+4($s0)
    sw      $t6,VIF_RI+8($s0)
5:  addiu   $t3,$t3,VWT_AGE
    sync
6:  mfc0    $t8,$9
    subu    $t8,$t8,$t3
    bltz    $t8,6b
     nop
    li      $t9,VIF_CODE
    addiu   $t9,$t9,.Lvif_phase\@-\image+20
    .if \interleave
    /* Prime the instruction row after the RI edge, before the anchored
       six-phase gate. This uncached read leaves the next I tag alone. */
    li      $t8,VIF_CODE | 0x20000000
    lw      $t8,0($t8)
    or      $t8,$t8,$zero
    lw      $v0,VIH_ORIGIN($s0)
    accu_count_phase_jump $v0
    .else
    accu_count_phase_jump
    .endif
.Lvif_phase\@:
    .space 20,0
    .if \redirect
vir_gate_branch:
    .endif
    b       .Lvif_open\@
     nop

    .org \image+VIF_OPEN_OFF
.Lvif_open\@:
    vif_opening
    /* Up to six right-aligned stores, optionally moved six slots earlier.
       Count before the line boundary and at its first instruction resolves
       the CPU-visible interlock (VR4300 UM §§4.6.3, 4.9, 6.3.3). */
    .if \redirect || \interleave
    .org \image+VIF_NEXT_OFF-24
    .else
    .org \image+VIF_NEXT_OFF-4
    .endif
\boundary:
    mfc0    $t3,$9
    .org \image+VIF_NEXT_OFF
.Lvif_successor\@:
    .if \interleave
    nop                         /* Slot zero is patched to the final SW. */
    ori     $a0,$zero,VIH_ALU_VALUE
    .endif
    vif_triplet $t4,$t5,$t6
\read:
    .if \interleave
    lw      $v1,0($a1)
    or      $v1,$v1,$zero
    .else
    lw      $v0,0($a1)
    or      $v0,$v0,$zero
    .endif
    vif_triplet $t7,$t8,$t9

    sync
    sw      $t0,VIF_STAMP+0($s0)
    sw      $t1,VIF_STAMP+4($s0)
    sw      $t2,VIF_STAMP+8($s0)
    sw      $t3,VIF_STAMP+12($s0)
    sw      $t4,VIF_STAMP+16($s0)
    sw      $t5,VIF_STAMP+20($s0)
    sw      $t6,VIF_STAMP+24($s0)
    sw      $t7,VIF_STAMP+28($s0)
    sw      $t8,VIF_STAMP+32($s0)
    sw      $t9,VIF_STAMP+36($s0)
    .if \interleave
    sw      $v1,VIF_CONTROL($s0)
    sw      $v0,VIH_LOADED($s0)
    sw      $a3,VIH_LOADED+4($s0)
    sw      $at,VIH_LOADED+8($s0)
    sw      $a0,VIH_ALU($s0)
    li      $a0,VIH_DATA
    vih_dtag VIH_D_POST
    .else
    sw      $v0,VIF_CONTROL($s0)
    .endif
    lw      $t0,16($a2)
    sw      $t0,VIF_RI+12($s0)
    lw      $t0,16($a1)
    sw      $t0,VIF_BEAM+4($s0)
    vif_tags VIF_POST_TAGS,VIF_NEXT_OFF-32,0,4,8
    .if \redirect
    vif_tags VIR_POST_TAGS,VIR_END_OFF-32,0,4
    .endif
    lw      $t0,8($sp)
    lw      $t1,12($sp)
    mtc0    $t0,$28
    mtc0    $t1,$29
    ld      $s0,0($sp)
    jr      $ra
     addiu  $sp,$sp,16

    .if \redirect
.Lvir_prep\@:
    vif_tags VIR_PRE_TAGS,VIR_END_OFF-32,0,4
    b       .Lvir_resume\@
     ori    $a0,$zero,VIR_WIDTH

    .org \image+VIR_OPEN_OFF
    vif_opening
    .org \image+VIR_END_OFF-24
    mfc0    $t3,$9
    .org \image+VIR_END_OFF-8
    /* VR4300 UM §§4.2 and 4.6.3. The target skips the resident
       fallthrough; the ordinary delay slot is part of the train. */
    b       .Lvif_successor\@
     nop
    break   0
    .org \image+VIR_DUMMY_OFF
    .else
    .org \image+VIF_DUMMY_OFF
    .endif
    .space 32,0
\end:
    .endm

    vif_worker vif_image,vif_end,vif_boundary,vif_read
vif_store:
    sw      $v1,8($a1)

    vif_worker vir_image,vir_end,vir_boundary,vir_read,1
vir_stores:
    sw      $v0,4($a1)
    sw      $v1,48($a1)
    sw      $v1,52($a1)
    sw      $a0,8($a1)

    vif_worker vih_image,vih_end,vih_boundary,vih_read,0,1
vih_slots:
    /* Instructions copied into slots -5, -3, -1 or -4, -2, 0.
       The ALU arm produces the same values as the cached loads. */
    or      $v0,$v1,$zero
    or      $a3,$v1,$zero
    or      $at,$v1,$zero
    lw      $v0,0($a0)
    lw      $a3,4($a0)
    lw      $at,8($a0)
    sw      $v1,48($a1)
    sw      $v1,52($a1)
    sw      $v1,8($a1)
    sw      $v0,48($a1)
    sw      $a3,52($a1)
    sw      $at,8($a1)
    .set pop
