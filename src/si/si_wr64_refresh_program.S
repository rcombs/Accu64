#include "si_wr64_refresh_layout.h"

    .set push
    .set noreorder
    .set noat
    .section .rodata.accu64.after_scopes.final.4.si_wr64_refresh,"a",@progbits
    .balign 32
    .globl wrf_image,wrf_runway,wrf_offer,wrf_end
    .globl wrm_lead,wrm_stub,wrm_stub_end,wrm_target,wrm_write,wrm_remote,wrm_clean
    .globl wrf_status,wrf_mark,wrf_probe_end,wrf_cursor,wrf_dense_template
    .globl wrf_return_status,wrf_return_cursor,wrf_return_clock,wrf_return_end
    .globl wrf_return_sync,wrf_return_sync_end
    .globl wrc_return_vi,wrc_post_address
    .globl wrh_status_prefix,wrh_cursor_prefix,wrh_sham_prefix,wrh_prefix_end
    .globl wrh_delay_end,wrh_record_slot,wrh_record_prefix
    .globl wrl_prefix,wrl_prefix_end,wrl_record_prefix,wrl_record_end
    .globl wrb_lead_slot,wrb_stub_slot,wrb_lead,wrb_enter,wrb_stub,wrb_stub_end
    .globl wrb_record,wrb_record_end,wrb_witness
#include "si_serial_phase.inc"

/* a0 addresses an uncached trace. Gating inputs and the tag value
   are loaded before any I-cache fill. The four register-only paths
   share the same guard, issue and retirement instructions. */
wrf_image:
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
    sd      $s8,72($sp)
    lw      $s1,WRF_MARK_ADDRESS($a0)
    lw      $s2,WRF_MARK_VALUE($a0)
    lw      $a3,WRF_AGE($a0)
    lw      $v0,WRF_GUARD_GOAL($a0)
    lw      $v1,WRF_GUARD_HALF($a0)
    lw      $a2,WRF_ACTIVE($a0)
    lui     $s0,0xa480
    li      $t9,0xbfc007c4
    li      $t3,0x1fc007c0
    bal     1f
     move   $s7,$zero
1:  addiu   $t0,$ra,wrf_image-1b
    addiu   $t1,$ra,wrf_end-1b
2:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,2b
     nop
    bal     .Lgate
     nop

    /* The dependent guard return defines the serial reference.
       Exact Count-half scheduling follows VR4300 UM §6.3.3. */
    si_count_taps $a1,$s8,$t2
    lw      $s3,0($t9)
    or      $s3,$s3,$zero
    si_count_taps $s4,$s5,$s6
wrb_lead_slot:
    addiu   $a3,$a3,-WRF_OFFER_SLOT
    subu    $t0,$s5,$s4
    addu    $t0,$t0,$a3
    addiu   $t0,$t0,-1
    srl     $v0,$t0,1
    addu    $v0,$v0,$s4
    bal     .Lgate
     andi   $v1,$t0,1

    /* The caller inserts one observation into the warmed padding.
       The timed slot and surrounding code match between refresh
       treatments at a given tap. No polling or trace stores occur
       between the issue and the independent early observation. */
wrf_runway:
    .rept WRF_OFFER_SLOT - WRF_DENSE_BEFORE
    nop
    .endr
wrf_dense_template:
    .rept WRF_DENSE_BEFORE - 7
    nop
    .endr
    si_count_taps $t4,$t5,$t6
wrf_offer:
    sw      $t3,16($s0)
    .rept WRF_POST
    nop
    .endr

    lui     $s0,0xa430
    addiu   $a3,$t4,8192
    move    $v0,$zero
    move    $v1,$zero
    move    $t3,$zero
    beqz    $a2,.Lrecord
     nop
.Lpoll:
    mfc0    $t0,$9
    lw      $t3,8($s0)
    andi    $t1,$t3,2
    mfc0    $a2,$9
    bnez    $t1,.Lrecord
     move   $v1,$a2
    subu    $t1,$a2,$a3
    bltz    $t1,.Lpoll
     move   $v0,$t0
    move    $v1,$zero
.Lrecord:
    si_save_count WRF_GUARD_OPEN,$a1,$s8,$t2
    si_save_count WRF_REFERENCE,$s4,$s5,$s6
    si_save_count WRF_OFFER,$t4,$t5,$t6
    sw      $t7,WRF_SAMPLE($a0)
    sw      $t8,WRF_SAMPLE+4($a0)
    sw      $t9,WRF_SAMPLE+8($a0)
    sw      $s7,WRF_VALUE($a0)
    sw      $s3,WRF_GUARD($a0)
    sw      $v0,WRF_IRQ_LO($a0)
    sw      $v1,WRF_IRQ_HI($a0)
    sw      $t3,WRF_MI($a0)
wrh_record_slot:
    .rept 4
    nop
    .endr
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
    ld      $s8,72($sp)
    jr      $ra
     addiu  $sp,$sp,80

    /* The register-only arm branches here and back to the same
       second-read PC. The caller selects the entry NOP and return. */
wrb_stub_slot:
    .rept 40
    nop
    .endr
wrh_delay_end:
    nop
    nop
    .balign 32
wrf_end:

    .macro wrf_probe instruction:vararg
    mfc0    $t7,$9
    nop
    nop
    mfc0    $t8,$9
    \instruction
    or      $s7,$s7,$zero
    mfc0    $t9,$9
    .endm

wrf_status:
    wrf_probe lw $s7,24($s0)
wrf_probe_end:
wrf_mark:
    wrf_probe sw $s2,0($s1)
wrf_cursor:
    wrf_probe lw $s7,0($s0)

    /* Keep the dependent use adjacent to the uncached load (VR4300
       UM §§4.6.5, 12.5.4). The next triplet timestamps its completion.
       A separate register-only visit timestamps the very same LW slot. */
    .macro wrf_return load:vararg
    \load
    or      $s7,$s7,$zero
    si_count_taps $t7,$t8,$t9
    .endm
wrf_return_status:
    wrf_return lw $s7,24($s0)
wrf_return_end:
wrf_return_cursor:
    wrf_return lw $s7,0($s0)
wrc_return_vi:
    wrf_return lw $s7,0($s1)
wrc_post_address:
    sw      $s2,0($s0)
wrf_return_clock:
    si_count_taps $t7,$t8,$t9
    nop
    nop

    /* The first SWS1 probe uses this suffix after the offer, including
       the fence and consecutive Count reads. */
wrf_return_sync:
    sync
    mfc0    $s1,$9
    mfc0    $s2,$9
wrf_return_sync_end:

    /* The first value stays live in s1 through the common IRQ poll.
       Record it only after all early observations have completed. */
wrh_status_prefix:
    lw      $s1,24($s0)
    or      $s1,$s1,$zero
wrh_cursor_prefix:
    lw      $s1,0($s0)
    or      $s1,$s1,$zero
wrh_sham_prefix:
    nop
    move    $s1,$zero
wrh_prefix_end:
wrh_record_prefix:
    sw      $s1,WRF_MARK_VALUE($a0)

    .section .rodata.accu64.after_scopes.final.301.si_wr64_latch,"a",@progbits
    .balign 4
    /* Exact SWS1 instruction order through the Count between the two
       dependent loads. Count advances once per two CPU clocks
       (VR4300 UM §6.3.3). Install the LW or clock at the next slot. */
wrl_prefix:
    sync
    mfc0    $at,$9
    mfc0    $ra,$9
    lw      $s1,24($s0)
    or      $s1,$s1,$zero
    mfc0    $s2,$9
wrl_prefix_end:
wrl_record_prefix:
    sw      $at,WRF_GUARD_GOAL($a0)
    sw      $ra,WRF_GUARD_HALF($a0)
    sw      $s2,WRF_MARK_ADDRESS($a0)
    sw      $s1,WRF_MARK_VALUE($a0)
wrl_record_end:

    .section .rodata.accu64.after_scopes.final.302.si_wr64_first_beat,"a",@progbits
    .balign 4
    /* Displacements are relative to the installation PCs in the
       original sampler's warmed padding. */
    .macro wrb_branch opcode,target,slot,delta=0
    .word   \opcode | (((\target - \slot - 4 - (\delta)) / 4) & 0xffff)
    .endm
wrb_lead:
    addiu   $a3,$a3,-WRB_PRIME_LEAD
wrb_enter:
    wrb_branch 0x10000000,wrb_stub_slot,wrf_runway
    /* Re-gate after the dependent uncached load (VR4300 UM §§4.6.5,
       6.3.3). Return nine clocks before offer, for the two branch
       slots and seven Count tap slots. */
wrb_stub:
    lw      $at,0($s1)
    or      $at,$at,$zero
    mfc0    $s1,$9
    addiu   $v0,$v0,(WRB_PRIME_LEAD-WRB_REGATE_LEAD)/2
1:  wrb_branch 0x04110000,.Lgate,wrb_stub_slot,1b-wrb_stub
     nop
2:  wrb_branch 0x10000000,wrf_offer-7*4,wrb_stub_slot,2b-wrb_stub
     nop
wrb_stub_end:

wrb_record:
    sw      $s1,WRF_MARK_ADDRESS($a0)
    sw      $at,WRF_MARK_VALUE($a0)
wrb_record_end:
wrb_witness:
    wrf_return lw $s7,0($s2)

wrm_lead:
    addiu   $a3,$a3,-WRM_HISTORY_LEAD
    /* Close the conflicting row with a source hit/miss and reopen it
       read-only. The optional write and readback finish before the
       matched WRB1 primer slot. VR4300 UM §§4.9 and 12.5.4. */
wrm_stub:
    lw      $t0,0($s2)
    or      $t0,$t0,$zero
    lw      $t0,0($s1)
    or      $t0,$t0,$zero
wrm_target:
    addiu   $s7,$s1,8
    nop
wrm_write:
    li      $t1,WRM_NEW_WORD
    sw      $t1,0($s7)
    sync
    lw      $t0,0($s7)
    or      $t0,$t0,$zero
3:  wrb_branch 0x15090000,.Lbad,wrb_stub_slot,3b-wrm_stub
     addiu  $v0,$v0,(WRM_HISTORY_LEAD-WRB_PRIME_LEAD)/2
4:  wrb_branch 0x04110000,.Lgate,wrb_stub_slot,4b-wrm_stub
     nop
    nop
    nop
    lw      $at,0($s1)
    or      $at,$at,$zero
    mfc0    $s1,$9
    addiu   $v0,$v0,(WRB_PRIME_LEAD-WRB_REGATE_LEAD)/2
5:  wrb_branch 0x04110000,.Lgate,wrb_stub_slot,5b-wrm_stub
     nop
6:  wrb_branch 0x10000000,wrf_offer-7*4,wrb_stub_slot,6b-wrm_stub
     nop
wrm_stub_end:
wrm_remote:
    lui     $s7,(WRM_OTHER >> 16)
    ori     $s7,$s7,(WRM_OTHER & 0xffff)
wrm_clean:
    li      $t1,WRM_OLD_WORD
    nop
    .set pop
