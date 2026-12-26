#include "cop1_cache_triples_layout.h"

#ifndef DCT_IMAGE_BYTES
#define DCT_IMAGE_BYTES DCT_CODE_BYTES
#endif

    .set push
    .set noreorder
    .set noat
#if defined DCT_REPLACEMENT_PROFILE
    .section .rodata.accu64.after_scopes.final.131.triple_replacement,"a",@progbits
#elif defined DCT_BACKEDGE_PROFILE
    .section .rodata.accu64.after_scopes.final.113.integer_backedge,"a",@progbits
#elif defined DCT_RECURRENCE_PROFILE
    .section .rodata.accu64.after_scopes.final.106.refill_recurrence,"a",@progbits
#elif defined DCT_REFILL_PROFILE
    .section .rodata.accu64.after_scopes.final.103.refill_overlap,"a",@progbits
#elif defined DCT_ISSUE_PROFILE
    .section .rodata.accu64.after_scopes.final.100.triple_issue,"a",@progbits
#else
    .section .rodata.accu64.after_scopes.final.97.cache_triples,"a",@progbits
#endif
    .balign 32
    .globl accu_triples_image, accu_triples_loop, accu_triples_middle, accu_triples_last, accu_triples_end
accu_triples_image:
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
    sd      $fp,72($sp)
    sd      $gp,80($sp)
    move    $s7,$sp
    bal     1f
     move   $s0,$a3
1:  addiu   $t0,$ra,accu_triples_image-1b
#ifdef DCT_REPLACEMENT_PROFILE
    move    $k0,$t0
#endif
    addiu   $t1,$t0,DCT_IMAGE_BYTES
2:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,2b
     nop

    move    $s1,$a0
    addiu   $s2,$zero,DCT_LINE
    subu    $s2,$s2,$a2
    sll     $s3,$s2,1
    addu    $s4,$s1,$a2
    lui     $sp,%hi(DCT_SPILL)
    addiu   $sp,$sp,%lo(DCT_SPILL)
    sw      $zero,0($sp)
    lw      $t0,DCT_EDGE($s0)
    lw      $t0,DCT_BEFORE($s0)
    lw      $t0,DCT_OPEN+4($s0)
    lw      $t0,DCT_AFTER+8($s0)
    lw      $t0,DCT_CHECKSUMS+12($s0)
    mfc0    $fp,$28
    mfc0    $gp,$29

#ifdef DCT_ISSUE_PROFILE
    /* a1 has physical-line masks for aliases, dirty aliases and invalid
       lines at bits 0, 4 and 8. A demand or alias is warmed before any
       invalidation, so the finish of preparation is matched in setup. */
    move    $t4,$s1
    addiu   $t5,$s0,DCT_PRE_TAGS
#ifdef DCT_REPLACEMENT_PROFILE
    addiu   $t6,$zero,DTR_RECORDS
#else
    addiu   $t6,$zero,DCT_RECORDS
#endif
1:  move    $t0,$t4
    addiu   $t3,$zero,1
2:  and     $t1,$a1,$t3
    beqz    $t1,3f
     move   $t2,$t0
    addiu   $t2,$t2,DCT_ALIAS
3:  lw      $t1,0($t2)
    sll     $t7,$t3,4
    and     $t7,$a1,$t7
    beqz    $t7,4f
     xori   $t1,$t1,0xffff
    sw      $t1,0($t2)
4:  sll     $t7,$t3,8
    and     $t7,$a1,$t7
    beqz    $t7,5f
     nop
    cache   0x11,0($t2)
5:  cache   0x05,0($t0)
    nop
    nop
    mfc0    $t1,$28
    sw      $t1,0($t5)
    sll     $t3,$t3,1
    sltiu   $t1,$t3,8
    addiu   $t0,$t0,DCT_LINE
    bnez    $t1,2b
     addiu  $t5,$t5,4
#ifdef DCT_BACKEDGE_PROFILE
    /* The low mask starts with even records. Bits 12–14 carry its
       XOR with the odd mask, without touching the high record count. */
    srl     $t7,$a1,12
    andi    $t7,$t7,7
    xor     $a1,$a1,$t7
#endif
    addiu   $t6,$t6,-1
    bnez    $t6,1b
     addiu  $t4,$t4,DCT_STRIDE
#else
    move    $t4,$s1
    beqz    $a1,1f
     addiu  $t5,$s0,DCT_PRE_TAGS
    addiu   $t4,$t4,DCT_ALIAS
1:  addiu   $t6,$zero,DCT_RECORDS
    addiu   $t8,$zero,DCT_DIRTY
    addiu   $t9,$zero,DCT_MIXED
2:  move    $t0,$t4
    move    $t3,$zero
3:  lw      $t1,0($t0)
    beq     $a1,$t8,4f
     xori   $t1,$t1,0xffff
    bne     $a1,$t9,5f
     nop
    addiu   $t2,$zero,1
    bne     $t3,$t2,5f
     nop
4:  sw      $t1,0($t0)
5:  cache   0x05,0($t0)
    nop
    nop
    mfc0    $t1,$28
    sw      $t1,0($t5)
    addiu   $t3,$t3,1
    sltiu   $t2,$t3,DCT_ACTIVE_LINES
    addiu   $t0,$t0,DCT_LINE
    bnez    $t2,3b
     addiu  $t5,$t5,4
    addiu   $t6,$t6,-1
    bnez    $t6,2b
     addiu  $t4,$t4,DCT_STRIDE
#endif
#ifdef DCT_REFILL_PROFILE
    /* Install the intended tag before hit-invalidate, even if an unrelated
       valid line already occupies this index. */
    addiu   $t2,$t4,-DCT_LINE
    lw      $t1,0($t2)
    cache   0x11,0($t2)
    cache   0x05,0($t2)
    nop
    nop
    mfc0    $t1,$28
    sw      $t1,RSO_TAIL_PRE($s0)
    mtc1    $zero,$f4
#endif
    ctc1    $zero,$31
    sync

#if defined DCT_REFILL_PROFILE && !defined DCT_RECURRENCE_PROFILE
    .globl rso_beam_setup
rso_beam_setup:
#endif
    lui     $a3,0xa440
    mfc0    $t0,$9
    lui     $t8,0x0020
    addu    $t8,$t8,$t0
    lw      $t6,16($a3)
    move    $t9,$t0
.Lbeam:
    mfc0    $t0,$9
    lw      $t1,16($a3)
    mfc0    $t2,$9
    andi    $t3,$t6,0x3fe
    xori    $t3,$t3,DCT_BEAM-2
    andi    $t4,$t1,0x3fe
    xori    $t4,$t4,DCT_BEAM
    or      $t3,$t3,$t4
    beqz    $t3,.Ledge
     subu   $t3,$t2,$t8
#ifdef DCT_BACKEDGE_PROFILE
    .globl irb_timeout
irb_timeout:
#endif
    bgez    $t3,.Lreturn
     addiu  $v0,$zero,1
    move    $t9,$t0
    b       .Lbeam
     move   $t6,$t1
.Ledge:
    sw      $t6,DCT_EDGE+0($s0)
    sw      $t1,DCT_EDGE+4($s0)
    sw      $t9,DCT_EDGE+8($s0)
    sw      $t2,DCT_EDGE+12($s0)
#ifdef DCT_REPLACEMENT_PROFILE
    b       .Lrefresh
     nop
    .rept 5
    nop
    .endr
.Llaunch:
    /* The optional phase padding in the shared gate precedes this
       six-instruction landing. All measured instructions use DTI1's
       offsets and I-cache indices. */
    move    $t4,$zero
    move    $t5,$zero
    move    $t7,$zero
    move    $t8,$zero
    lui     $a3,0xa440
    addiu   $a1,$zero,DTR_RECORDS
    b       .Lopen
     nop
    .org accu_triples_image + DTR_LOOP - 48
.Lopen:
    mfc0    $v0,$9
    nop
    nop
    mfc0    $v1,$9
    .rept 4
    nop
    .endr
    mfc0    $s5,$9
    nop
    nop
    nop
#else
    addiu   $a0,$t2,DCT_LAUNCH
    addiu   $t4,$t2,DCT_LAUNCH-128
#ifdef DCT_RECURRENCE_PROFILE
    srl     $a1,$a1,16
#ifndef DCT_BACKEDGE_PROFILE
    nop
    nop
#endif
#elif defined DCT_REFILL_PROFILE
    srl     $t3,$a1,16
    addu    $a0,$a0,$t3
    addu    $t4,$t4,$t3
#endif
1:  mfc0    $t0,$9
    subu    $t1,$t0,$t4
    bltz    $t1,1b
     nop
    mfc0    $t0,$9
    lw      $t1,16($a3)
    mfc0    $t2,$9
    sw      $t0,DCT_BEFORE+0($s0)
    sw      $t1,DCT_BEFORE+4($s0)
    sw      $t2,DCT_BEFORE+8($s0)

#if defined DCT_BACKEDGE_PROFILE
    /* The three alternating-mask instructions occupy the removed NOP
       slots before the launch gate, preserving the copied body PCs. */
#elif defined DCT_RECURRENCE_PROFILE
    nop
#else
    addiu   $a1,$zero,DCT_RECORDS
#endif
    move    $t4,$zero
    move    $t5,$zero
    move    $t7,$zero
    move    $t8,$zero
    .balign 32
2:  mfc0    $t0,$9
    subu    $t1,$t0,$a0
    bltz    $t1,2b
     nop
    mfc0    $s5,$9
    nop
    nop
    nop
    .balign 32
#endif
#ifdef DCT_RECURRENCE_PROFILE
    /* A cold entry executes the whole runway. A taken backedge enters
       the last 0–5 slots without moving the load or consumer PCs. */
    .rept 8
    nop
    .endr
#endif
accu_triples_loop:
    lw      $t0,0($s4)
    sw      $s4,0($sp)
    lw      $t3,0($sp)
#ifdef DCT_ISSUE_PROFILE
    nop
    nop
#endif
    addu    $t1,$t0,$s2
    addu    $t2,$t0,$s3
accu_triples_middle:
    lwc1    $f0,4($t1)
    addu    $t4,$t4,$t0
    addu    $t7,$t7,$t3
    addiu   $s4,$s4,DCT_STRIDE
#ifdef DCT_RECURRENCE_PROFILE
    .globl  rrp_middle_transfer
rrp_middle_transfer:
#endif
    mfc1    $t6,$f0
    addu    $t5,$t5,$t6
    addiu   $a1,$a1,-1
#if defined DCT_REFILL_PROFILE
    .globl  rso_runway
rso_runway:
    .rept RSO_MAX_ADVANCE
    nop
    .endr
#elif defined DCT_ISSUE_PROFILE
    .globl  dti_late_gap
dti_late_gap:
    nop
#else
    nop
#endif
accu_triples_last:
    lwc1    $f2,4($t2)
#ifdef DCT_REFILL_PROFILE
    .globl  rso_consumer
rso_consumer:
#endif
    mfc1    $t6,$f2
#ifdef DCT_RECURRENCE_PROFILE
    .globl  rrp_backedge
rrp_backedge:
#endif
    bnez    $a1,accu_triples_loop
     addu   $t8,$t8,$t6
#ifdef DCT_BACKEDGE_PROFILE
    .globl irb_close
irb_close:
#endif
    mfc0    $s6,$9
#ifdef DCT_REPLACEMENT_PROFILE
    nop
    nop
    mfc0    $a0,$9
    nop
    nop
    mfc0    $a2,$9
#endif
#ifdef DCT_REFILL_PROFILE
    nop
    nop
#ifdef DCT_RECURRENCE_PROFILE
    lw      $t9,DCT_RECORDS*DCT_STRIDE-DCT_LINE($s1)
#else
    .globl rso_tail_load
rso_tail_load:
    lw      $t9,-DCT_LINE($s4)
#endif
    xori    $t9,$t9,0x1234
    mfc0    $a2,$9
    nop
    nop
#endif
    sync
    mfc0    $t0,$9
#ifdef DCT_REPLACEMENT_PROFILE
    sw      $v0,DTR_OPEN+0($s0)
    sw      $v1,DTR_OPEN+4($s0)
    sw      $a0,DTR_CLOSE+0($s0)
    sw      $a2,DTR_CLOSE+4($s0)
    lui     $t9,0xa470
    lw      $t3,16($t9)
    sw      $t3,DTR_RI+4($s0)
#endif
    mfc0    $t1,$9
    lw      $t2,16($a3)
    mfc0    $t3,$9
    cfc1    $t6,$31
#if defined DCT_REFILL_PROFILE && !defined DCT_RECURRENCE_PROFILE
    .globl rso_save_open
rso_save_open:
#endif
    sw      $s5,DCT_OPEN+0($s0)
    sw      $s6,DCT_OPEN+4($s0)
    sw      $t0,DCT_OPEN+8($s0)
    sw      $t1,DCT_AFTER+0($s0)
    sw      $t2,DCT_AFTER+4($s0)
    sw      $t3,DCT_AFTER+8($s0)
    sw      $t4,DCT_CHECKSUMS+0($s0)
    sw      $t5,DCT_CHECKSUMS+4($s0)
    sw      $t8,DCT_CHECKSUMS+8($s0)
    sw      $t7,DCT_CHECKSUMS+12($s0)
    sw      $s4,DCT_CHECKSUMS+16($s0)
    sw      $t6,DCT_CHECKSUMS+20($s0)
#ifdef DCT_REFILL_PROFILE
#ifdef DCT_RECURRENCE_PROFILE
    .globl  rrp_last_witness
rrp_last_witness:
#endif
    swc1    $f2,DCT_CHECKSUMS+24($s0)
    sw      $a2,RSO_TAIL_CLOSE($s0)
    sw      $t9,RSO_TAIL_VALUE($s0)
#ifdef DCT_RECURRENCE_PROFILE
    cache   0x05,DCT_RECORDS*DCT_STRIDE-DCT_LINE($s1)
#else
    .globl rso_tail_tag
rso_tail_tag:
    cache   0x05,-DCT_LINE($s4)
#endif
    nop
    nop
    mfc0    $t1,$28
    sw      $t1,RSO_TAIL_POST($s0)
#endif

    addiu   $t5,$s0,DCT_POST_TAGS
#ifdef DCT_REPLACEMENT_PROFILE
    addiu   $t6,$zero,DTR_RECORDS
#else
    addiu   $t6,$zero,DCT_RECORDS
#endif
1:  move    $t0,$s1
    addiu   $t3,$zero,DCT_ACTIVE_LINES
2:  cache   0x05,0($t0)
    nop
    nop
    mfc0    $t1,$28
    sw      $t1,0($t5)
    addiu   $t3,$t3,-1
    addiu   $t0,$t0,DCT_LINE
    bnez    $t3,2b
     addiu  $t5,$t5,4
    addiu   $t6,$t6,-1
    bnez    $t6,1b
     addiu  $s1,$s1,DCT_STRIDE
    move    $v0,$zero
#if defined DCT_REFILL_PROFILE && !defined DCT_RECURRENCE_PROFILE
    .globl rso_restore_registers
rso_restore_registers:
#endif
.Lreturn:
    mtc0    $fp,$28
    mtc0    $gp,$29
    move    $sp,$s7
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
     addiu  $sp,$sp,96
#ifdef DCT_REPLACEMENT_PROFILE
.Lrefresh:
    /* After warming and tag setup, observe a rising BANK edge. Prime
       the guard in the demand page through KSEG1 as the final DRAM
       request before the timed train. VR4300 UM §§4.6.5–4.6.7, 11.3.2. */
    sru_refresh_poll
    beqzl   $v1,.Lreturn
     addiu  $v0,$zero,1
    sw      $v0,DTR_RI_EDGE+0($s0)
    sw      $t7,DTR_RI_EDGE+4($s0)
    lw      $t0,16($t9)
    sw      $t0,DTR_RI+0($s0)
    lw      $t1,DTR_LEAD($s0)
    lw      $k1,DTR_ORIGIN($s0)
    lw      $a3,DTR_PHASE($s0)
    addu    $t1,$t1,$t7
    lui     $t0,0x2000
    or      $t0,$s1,$t0
    sync
    lw      $t0,-4($t0)
    sw      $t0,DTR_PRIME($s0)
1:  mfc0    $t0,$9
    subu    $t0,$t0,$t1
    bltz    $t0,1b
     nop
    addiu   $t9,$k0,.Llaunch-accu_triples_image
    accu_count_phase_jump $k1
#endif
#ifdef DCT_BACKEDGE_PROFILE
    .globl irb_code_end
irb_code_end:
#endif
    .org accu_triples_image + DCT_IMAGE_BYTES
accu_triples_end:
    .set pop
