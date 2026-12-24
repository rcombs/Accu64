#include "cop1_pack_scope.h"
#include "cop1_pack_words.inc"
#include "cpu/count_phase_gate.inc"
#include "rdram/sru_refresh_poll.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata.cop1_pack_scope_image,"a",@progbits

    .macro sample_tag base,offset,slot
    cache   0x05,\offset(\base)
    nop
    nop
    mfc0    $t0,$28
    sw      $t0,\slot($s1)
    .endm

    .macro sample_tags destination
    sll     $t4,$s5,4
    addu    $t4,$s0,$t4
    addiu   $t4,$t4,-16
    sample_tag $s0,0,\destination
    sample_tag $t4,0,\destination+4
    sample_tag $s0,CPD_PLANE_BYTES,\destination+8
    sample_tag $t4,CPD_PLANE_BYTES,\destination+12
    .endm

    .macro cpd_worker name,spaced,prestore=0,next=0,bytes=CPD_CODE_BYTES
    .balign 32
    .globl \name, \name\()_body, \name\()_end
\name:
    daddiu  $sp,$sp,-80
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)
    sd      $s6,48($sp)
    sd      $s7,56($sp)
    sd      $ra,64($sp)
    mfc0    $t0,$28
    mfc0    $t1,$29
    sw      $t0,72($sp)
    sw      $t1,76($sp)
    move    $s0,$a0
    move    $s1,$a2
    move    $s2,$a3
    lw      $s4,CPD_ORIGIN($s1)
    lw      $s5,CPD_ROWS($s1)
    lw      $s6,CPD_LEAD($s1)
    bal     .Lcpd_prepare\@
     nop

    /* Fill the complete copied worker after the preparation helper has
       returned. Tags are then sampled before the final uncached prime. */
    bal     .Lcpd_base\@
     nop
.Lcpd_base\@:
    addiu   $s3,$ra,\name-.Lcpd_base\@
    move    $t0,$s3
    addiu   $t1,$s3,\bytes
.Lcpd_fill\@:
    cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,.Lcpd_fill\@
     nop
    sample_tags CPD_TAG_BEFORE
    sync

    sru_refresh_poll
    beqz    $v1,.Lcpd_restore\@
     move   $s7,$t7
    sw      $v0,CPD_RI_LO($s1)
    sw      $s7,CPD_RI_HI($s1)
    lw      $t0,16($t9)
    sw      $t0,CPD_RI_BEFORE($s1)
    sync

    /* The final load opens the last donor page through KSEG1 without
       changing its prepared tags. Its last word is shared by both
       treatments. Keep the value in a register through the close. */
    lui     $t0,0x2000
    or      $t0,$s0,$t0
    lw      $k0,CPD_DONOR_PRIME($t0)
    addu    $s6,$s6,$s7
    addiu   $s6,$s6,-32
.Lcpd_approach\@:
    mfc0    $t0,$9
    subu    $t0,$t0,$s6
    bltz    $t0,.Lcpd_approach\@
     nop

    /* VR4300 UM §6.3.3. Gate the third opening stamp in CPU clocks
       against the fixture's guarded DPC origin. */
    move    $a0,$s0
    move    $a3,$s2
    lui     $t0,0x4780
    ctc1    $zero,$31
    mtc1    $t0,$f16
    addiu   $t9,$s3,.Lcpd_branch\@-\name
    accu_count_phase_jump $s4
    .balign 32
    .rept 5
    nop
    .endr
.Lcpd_branch\@:
    b       .Lcpd_open\@
     nop

    /* Pin the opening and body to the original CPD1 scratch offsets. */
    .org \name + CPD_OPEN
.Lcpd_open\@:
    mfc0    $at,$9
    addiu   $a3,$a0,CPD_PLANE_BYTES
    move    $t6,$s5
    mfc0    $a1,$9
    lui     $t7,0xffff
    nop
    nop
    nop
    mfc0    $t8,$9
    nop
    nop
    nop
\name\()_body:
    .if \next
    .globl \name\()_branch, \name\()_second, \name\()_collect
    pack_inputs \spaced
    pack_fixed_words \name\()_store
    addiu   $a0,$a0,16
    addiu   $t6,$t6,-1
\name\()_branch:
    bnez    $t6,\name\()_second
     addiu  $a3,$a3,16
    /* The row-one branch selects the number of integer issue slots.
       The stores and the second input opening keep their addresses. */
    .rept CPN_MAX_PAD
    addiu   $v0,$zero,1
    .endr
\name\()_second:
    pack_inputs \spaced
    pack_fixed_words
    addiu   $a0,$a0,16
    addiu   $t6,$t6,-1
    bnez    $t6,\name\()_body
     addiu  $a3,$a3,16
    .else
    pack_rows \spaced,\prestore
    .endif
    .if \prestore
    /* The opening and all instructions through the first packed word
       match the full worker. Stamp at the first SW's PC, then drain
       and save the converted operands outside the timed interval. */
    mfc0    $t4,$9
    nop
    nop
    mfc0    $t6,$9
    nop
    nop
    mfc0    $t7,$9
    sync
    sw      $t0,CPD_CONVERTED+0($s1)
    sw      $t1,CPD_CONVERTED+4($s1)
    sw      $t2,CPD_CONVERTED+8($s1)
    sw      $t3,CPD_CONVERTED+12($s1)
    move    $t0,$t6
    move    $t1,$t7
    .else
    sync
    mfc0    $t4,$9
    nop
    nop
    mfc0    $t0,$9
    nop
    nop
    mfc0    $t1,$9
    .endif
    .if \next
    ori     $v0,$zero,CPD_PACKED_DONE
\name\()_collect:
    .endif
    lui     $t9,0xa470
    lw      $t6,16($t9)
    cfc1    $v1,$31
    nop

    sw      $v1,CPD_FCSR($s1)
    sw      $at,CPD_STAMPS+0($s1)
    sw      $a1,CPD_STAMPS+4($s1)
    sw      $t8,CPD_STAMPS+8($s1)
    sw      $t4,CPD_STAMPS+12($s1)
    sw      $t0,CPD_STAMPS+16($s1)
    sw      $t1,CPD_STAMPS+20($s1)
    sw      $k0,CPD_PRIME($s1)
    sw      $t6,CPD_RI_AFTER($s1)
    sample_tags CPD_TAG_AFTER
    .if \next
    sw      $v0,CPD_DONE($s1)
    .else
    ori     $t0,$zero,CPD_PACKED_DONE+\prestore
    sw      $t0,CPD_DONE($s1)
    .endif
.Lcpd_restore\@:
    lw      $t0,72($sp)
    lw      $t1,76($sp)
    mtc0    $t0,$28
    mtc0    $t1,$29
    ld      $s0,0($sp)
    ld      $s1,8($sp)
    ld      $s2,16($sp)
    ld      $s3,24($sp)
    ld      $s4,32($sp)
    ld      $s5,40($sp)
    ld      $s6,48($sp)
    ld      $s7,56($sp)
    ld      $ra,64($sp)
    jr      $ra
     daddiu $sp,$sp,80

.Lcpd_prepare\@:
    sltiu   $t0,$a1,CPD_INPUT_DIRTY
    beqz    $t0,.Lcpd_mixed\@
     nop
    j       accu_cop1_prepare_access
     nop
.Lcpd_mixed\@:
    /* Use the original clean seed, then dirty only the selected plane
       (VR4300 UM §§4.9 and 11.3.2). The clean-seed routine leaves s7
       and v1 intact. The later refresh anchor excludes preparation. */
    move    $s7,$ra
    andi    $v1,$a1,1
    jal     accu_cop1_prepare_access
     ori    $a1,$zero,2
    sll     $t4,$v1,10
    addu    $t4,$t4,$s0
    addiu   $t4,$t4,0x2000
    addiu   $t5,$t4,CPD_PLANE_BYTES
.Lcpd_dirty\@:
    lw      $t0,0($t4)
    xori    $t0,$t0,0xffff
    sw      $t0,0($t4)
    addiu   $t4,$t4,16
    bne     $t4,$t5,.Lcpd_dirty\@
     nop
    sync
    jr      $s7
     nop
    .org \name + \bytes
\name\()_end:
    .endm

    cpd_worker cpd_tight,0
    cpd_worker cpd_spaced,1
    cpd_worker cpd_tight_prestore,0,1
    cpd_worker cpd_spaced_prestore,1,1
    cpd_worker cpn_worker,0,0,1,CPN_CODE_BYTES

    .globl cpn_spaced_inputs, cpn_spaced_inputs_end
cpn_spaced_inputs:
    pack_inputs 1
cpn_spaced_inputs_end:

    .macro cpn_cut name, done
    .globl \name, \name\()_end
\name:
    .if \done == CPN_LOAD_DONE
    lwc1    $f0,0($a0)
    mfc1    $v0,$f0
    or      $v0,$v0,$zero
    .endif
    /* Close before the drain. The dependent OR witnesses the load. */
    mfc0    $t4,$9
    nop
    nop
    mfc0    $t0,$9
    nop
    nop
    mfc0    $t1,$9
    sync
    .if \done == CPN_LOAD_DONE
    sw      $v0,CPD_CONVERTED($s1)
    .endif
    /* This branch executes after the stub is copied over row two. */
    .word   0x10000000 | ((cpn_worker_collect-cpn_worker_second-(.-\name)-4)/4 & 0xffff)
     ori    $v0,$zero,\done
\name\()_end:
    .endm

    cpn_cut cpn_before,CPN_BEFORE_DONE
    cpn_cut cpn_load,CPN_LOAD_DONE
    .set pop
