#include "quiet_peer_return_layout.h"
#include "cpu/count_phase_gate.inc"
#include "visible_dirty_read_apertures.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata.accu64.after_scopes.final.366.quiet_peer_return,"a",@progbits
    .balign 32
    .globl qpr_image,qpr_end,qpr_load,qpr_pad,qpr_peer,qpr_close

qpr_image:
    b       .Lprepare
     nop
    vdr_apertures .Lrunway,.Lopen,qpr_load,qpr_pad,qpr_peer,qpr_close

    /* The second RI observation has a quiet margin after the closing
       triplet. Its registers and all report stores are outside the cut. */
    sync
    nop
    nop
    addiu   $t9,$t8,64
1:  mfc0    $k0,$9
    subu    $k1,$k0,$t9
    bltz    $k1,1b
     nop
    lui     $t9,0xa470
    mfc0    $k0,$9
    lw      $t9,16($t9)
    mfc0    $k1,$9
    sw      $k0,QPR_AFTER_LO($s0)
    sw      $k1,QPR_AFTER_HI($s0)
    sw      $t9,VDR_REFRESH_AFTER($s0)

    sync
    sw      $t0,VDR_OPEN($s0)
    sw      $t1,VDR_OPEN+4($s0)
    sw      $t2,VDR_OPEN+8($s0)
    sw      $t3,VDR_PEER_OPEN($s0)
    sw      $t4,VDR_PEER_OPEN+4($s0)
    sw      $t5,VDR_PEER_OPEN+8($s0)
    sw      $t6,VDR_CLOSE($s0)
    sw      $t7,VDR_CLOSE+4($s0)
    sw      $t8,VDR_CLOSE+8($s0)
    sw      $a2,VDR_WORD($s0)
    sw      $v0,VDR_PEER_WORD($s0)
    sw      $v1,VDR_PRIME_WORD($s0)
    sw      $a1,VDR_PRIME_OPEN($s0)
    sw      $a0,VDR_PRIME_CLOSE($s0)
    sw      $s6,VDR_EDGE_LO($s0)
    sw      $s7,VDR_EDGE_HI($s0)
    sw      $fp,VDR_BEAM($s0)
    .macro read_tag address,offset
    cache   0x05,0(\address)
    nop
    nop
    nop
    mfc0    $t9,$28
    sw      $t9,\offset($s0)
    .endm
    read_tag $s1,VDR_POST_TAG
    read_tag $s2,VDR_PEER_POST_TAG
    .irp word,1,2,3
    lw      $t9,4*\word($s1)
    sw      $t9,VDR_DEMAND_TAIL+4*(\word-1)($s0)
    .endr
    lui     $t9,0xa440
    lw      $t9,16($t9)
    sw      $t9,VDR_BEAM_AFTER($s0)
    b       .Lreturn
     ori    $v0,$zero,1

.Lprepare:
    daddiu  $sp,$sp,-80
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)
    sd      $s6,48($sp)
    sd      $s7,56($sp)
    sd      $fp,64($sp)
    mfc0    $t0,$28
    mfc0    $t1,$29
    sw      $t0,72($sp)
    sw      $t1,76($sp)

    move    $s0,$a0
    li      $s1,VDR_DEMAND
    lw      $s2,VDR_PLAN_PEER($a1)
    lw      $s3,VDR_PLAN_JUMP($a1)
    lw      $s4,VDR_PLAN_ORIGIN($a1)
    lw      $s5,VDR_PLAN_AGE($a1)
    lw      $t2,VDR_PLAN_RESIDENT($a1)
    lw      $t3,VDR_PLAN_DIRTY($a1)
    lw      $t0,QPR_PLAN_VICTIM($a1)
    li      $t1,VDR_WORD_DIRTY
    cache   0x01,0($s2)
    beqz    $t2,1f
     nop
    lw      $t2,0($s2)
1:  lw      $t2,0($t0)
    beqz    $t3,2f
     nop
    sw      $t1,0($t0)
2:  sync
    read_tag $s1,VDR_PRE_TAG
    read_tag $s2,VDR_PEER_PRE_TAG

    li      $t0,VDR_CODE
    addiu   $t1,$t0,qpr_end-qpr_image
3:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,3b
     nop

    lui     $a0,0xa440
    mfc0    $t0,$9
    li      $a1,2000000
    addu    $a1,$a1,$t0
    mfc0    $t1,$13
    andi    $t2,$t1,0x400
    bnez    $t2,.Lfailed
     sw     $t1,VDR_CLEAR_CAUSE($s0)
    mfc0    $s6,$9
4:  mfc0    $t1,$13
    mfc0    $s7,$9
    andi    $t2,$t1,0x400
    bnez    $t2,5f
     subu   $t2,$s7,$a1
    bltz    $t2,4b
     move   $s6,$s7
    b       .Lfailed
     nop
5:  lw      $fp,16($a0)
    sw      $t1,VDR_RISE_CAUSE($s0)
    addu    $s5,$s5,$s7
    .macro wait_count deadline
1:  mfc0    $t1,$9
    subu    $t2,$t1,\deadline
    bltz    $t2,1b
     nop
    .endm
    addiu   $t0,$s5,-155
    wait_count $t0
    lui     $t2,0xa470
    mfc0    $k0,$9
    lw      $t2,16($t2)
    mfc0    $k1,$9
    sw      $t2,VDR_REFRESH_BEFORE($s0)
    sw      $k0,QPR_BEFORE_LO($s0)
    sw      $k1,QPR_BEFORE_HI($s0)
    sync

    /* Same demand-page primer and opening gate as the legacy cut.
       The lead LW and its dependent OR come from the shared image
       macro. See VR4300 UM §§4.6.5, 4.9 and 11.3.2. */
    addiu   $t0,$s5,-100
    wait_count $t0
    li      $t2,VDR_PRIMER
    mfc0    $a1,$9
    lw      $v1,0($t2)
    or      $v1,$v1,$zero
    mfc0    $a0,$9
    addiu   $t0,$s5,-33
    wait_count $t0
    li      $t9,VDR_CODE
    addiu   $t9,$t9,.Lrunway-qpr_image+20
    accu_count_phase_jump $s4

.Lfailed:
    move    $v0,$zero
.Lreturn:
    li      $t2,VDR_DEMAND
    mtc0    $zero,$28
    mtc0    $zero,$29
    cache   0x09,0($t2)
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
    ld      $fp,64($sp)
    jr      $ra
     daddiu $sp,$sp,80

    .balign 32
qpr_end:
    .set pop
