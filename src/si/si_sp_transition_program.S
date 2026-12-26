#include "si_sp_transition_layout.h"
#include "si_serial_phase.inc"
#include "rdram/sru_refresh_poll.inc"

    .set push
    .set noat
    .set noreorder
    .section .rodata.accu64.after_scopes.final.210.si_sp_transition,"a",@progbits
    .balign 32
    .globl srt_caller, srt_caller_end, srt_return, srt_read
    .globl srt_bodies, srt_landing, srt_count_landing, srt_count_write

    .macro srt_return_tag dest
    li      $t0,SRT_CALLER
    addiu   $t0,$t0,srt_return-srt_caller
    cache   0x04,0($t0)
    nop
    nop
    mfc0    \dest,$28
    .endm

/* a0: uncached record, a1: landing PC, a2: saved PIF word,
   a3: requested opening. Save all live registers before warming. */
srt_caller:
    daddiu  $sp,$sp,-96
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
    mfc0    $t0,$28
    mfc0    $t1,$29
    sw      $t0,80($sp)
    sw      $t1,84($sp)
    move    $s7,$a1
    lw      $a1,SRT_WORKER_PC($a0)
    lw      $s0,SRT_ORIGIN($a0)
    lw      $fp,SRT_STATUS($a0)
    li      $s1,SRT_PIF
    li      $t0,SRT_CALLER
    addiu   $t1,$t0,srt_caller_end-srt_caller
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    srt_return_tag $s2
    sync

    /* Same settled dependent reference and rising BANK aperture as
       PFR1. RI polling ends before the reference and the measured SP
       path. Keep every live observation in registers through return. */
    mfc0    $t3,$9
1:  mfc0    $t0,$9
    subu    $t0,$t0,$t3
    sltiu   $t0,$t0,8192
    bnez    $t0,1b
     nop
    sru_refresh_poll
    beqz    $v1,.Lbad
     move   $s5,$t7
    move    $s4,$v0
    lw      $s6,16($t9)
1:  mfc0    $t0,$9
    subu    $t0,$t0,$s5
    sltiu   $t0,$t0,SRT_BANK_SETTLE
    bnez    $t0,1b
     nop
    bal     .Lread
     nop
    move    $s3,$v0
    subu    $t0,$t4,$s0
    ori     $t1,$zero,3
    divu    $zero,$t0,$t1
    mfhi    $t0
    sll     $t0,$t0,1
    subu    $t1,$t5,$t4
    addiu   $t1,$t1,-1
    addu    $t0,$t0,$t1
    subu    $t0,$a3,$t0
    addiu   $t0,$t0,6
    ori     $v1,$zero,6
    divu    $zero,$t0,$v1
    mfhi    $t0
    addu    $t0,$t0,$t1
    andi    $v1,$t0,1
    srl     $v0,$t0,1
    addu    $v0,$v0,$t4
    addiu   $v0,$v0,SRT_IDLE_AGE
    .balign 32
    .space  24
    bal     .Lgate
     nop
    si_count_taps $t7,$t8,$t9
    .space  24
    lui     $a3,0xa480
    jalr    $a1
     or     $t0,$zero,$zero
srt_return:
    si_count_taps $k0,$k1,$v1
    si_save_count SRT_REF,$t4,$t5,$t6
    si_save_count SRT_OPEN,$t7,$t8,$t9
    si_save_count SRT_RETURNED,$k0,$k1,$v1
    sw      $t2,SRT_ENTRY($a0)
    sw      $a3,SRT_LANDING($a0)
    sw      $v0,SRT_VALUE($a0)
    sw      $t3,SRT_USED($a0)
    sw      $a1,SRT_DIRECT_STATUS($a0)
    sw      $t1,SRT_FILTERED($a0)
    sw      $t0,SRT_MARKER($a0)
    sw      $s3,SRT_FIRST_WORD($a0)
    sw      $s2,SRT_TAGS($a0)
    sw      $s4,SRT_EDGE($a0)
    sw      $s5,SRT_EDGE+4($a0)
    sw      $s6,SRT_BANK_WORD($a0)
    srt_return_tag $t1
    sw      $t1,SRT_TAGS+4($a0)

    /* Second use of the exact cached LW and dependency, after recovery. */
    addiu   $t1,$k0,8192
1:  mfc0    $t0,$9
    subu    $t0,$t0,$t1
    bltz    $t0,1b
     nop
    bal     .Lread
     nop
    si_save_count SRT_LATE_OPEN,$t7,$t8,$t9
    si_save_count SRT_LATE_CLOSE,$t4,$t5,$t6
    sw      $v0,SRT_LATE_WORD($a0)
    b       .Ldone
     move   $v0,$zero
.Lbad:
    ori     $v0,$zero,1
.Ldone:
    lw      $t0,80($sp)
    lw      $t1,84($sp)
    mtc0    $t0,$28
    mtc0    $t1,$29
    ld      $fp,72($sp)
    ld      $s7,64($sp)
    ld      $s6,56($sp)
    ld      $s5,48($sp)
    ld      $s4,40($sp)
    ld      $s3,32($sp)
    ld      $s2,24($sp)
    ld      $s1,16($sp)
    ld      $s0,8($sp)
    ld      $ra,0($sp)
    jr      $ra
     daddiu $sp,$sp,96
.Lgate:
    si_gate_count .Lbad

    .balign 32
.Lread:
    si_count_taps $t7,$t8,$t9
srt_read:
    lw      $v0,0($s1)
    or      $v0,$v0,$zero
    si_count_taps $t4,$t5,$t6
    jr      $ra
     nop
    .balign 32
srt_caller_end:

/* All bodies share the PIF LW, SI_STATUS, branch and final jump PCs.
   The sham uses the saved word. The two real reads have matched
   dependent ANDI and OR consumers. The no-status control copies the
   idle status before the same immediate ANDI. */
    .balign 64
srt_bodies:
    .irp mode,0,1,2
    .irp load,0,1,2
    or      $t0,$zero,$zero    /* Optional extra SP fetch before entry. */
    mfc0    $t2,$9
    .if \load
    lw      $v0,0($s1)
    .else
    or      $v0,$a2,$zero
    .endif
    .if \load == 1
    andi    $t3,$v0,0xffff
    .else
    or      $t3,$v0,$zero
    .endif
    .if \mode == 2
    lw      $a1,24($a3)
    .else
    or      $a1,$fp,$zero
    .endif
    andi    $t1,$a1,0x1003
    /* SAL1's not-taken BNEL with a one-word forward offset. The
       ALU control skips its sentinel with a filled taken branch.
       Each path retires three instructions before the common JR. */
    .if \mode == 0
    or      $t1,$t1,$zero
    b       9f
    .else
    bnel    $t1,$zero,8f
    addiu   $t0,$t0,0x100
    .endif
8:  addiu   $t0,$t0,1
    .if \mode == 0
    addiu   $t0,$t0,0x200
    .else
    or      $t1,$t1,$zero
    .endif
9:  jr      $s7
     addiu  $t0,$t0,2
    .balign 64
    .endr
    .endr
srt_landing:
    mfc0    $a3,$9
    addiu   $t0,$t0,4
    addiu   $t0,$t0,8
    jr      $ra
     addiu  $t0,$t0,16
    .balign 32
srt_count_landing:
    mfc0    $a3,$9
    addiu   $t0,$t0,4
    addiu   $t0,$t0,8
    nop                         /* NOP or MTC0 after the two ALUs. */
    jr      $ra
     addiu  $t0,$t0,16
    .balign 32
srt_count_write:
    mtc0    $zero,$9

/* SCW1 enters directly in the chosen SP bank. Word zero or one of the
   last six slots is replaced by MTC0. The optional early MFC0 is two
   slots from the first write and has two independent successors before
   the final six slots (VR4300 UM Ch. 19). The final JR and its filled
   delay slot are the same in every arm. */
    .balign 64
    .globl scw_body, scw_read, scw_branch
scw_body:
    nop
    ori     $t1,$zero,1
    ori     $t3,$zero,2
    or      $t2,$zero,$zero
    ori     $t1,$zero,3
    ori     $t3,$zero,4
    .rept SCW_JUMP_WORD-6
    nop
    .endr
    jr      $ra
     addiu  $t0,$t0,1
    .org scw_body + 4*SCW_WORDS
scw_read:
    mfc0    $t2,$9
/* The copied branch at word 8 skips the sentinel at word 10.
   Move the original tail one word so the same number of instructions
   retire between the warm observations. */
scw_branch:
    b       1f
     nop
    addiu   $t0,$t0,2
1:
    .balign 64
    .globl snc_bodies, snc_tail, snc_bad_tail, snc_no_status, snc_no_store, snc_early_tap
/* The straight path starts two words into the image so it retires the
   same number of instructions and keeps the SW and exit words fixed.
   The BNEL slots must be annulled (VR4300 UM §4.6.5 and BNEL). The
   first condition uses the dependent reply, the second the idle SI
   status. Only the SFE1 scratch data word, at PIF RAM + 0, is written. */
snc_bodies:
    .irp likely,0,1
    .if !\likely
    nop
    nop
    .endif
    lw      $v0,0($s1)
    or      $t3,$v0,$zero
    .if \likely
    bnel    $t3,$s3,1f
     addiu  $t0,$t0,0x100
1:
    .else
    or      $t3,$t3,$zero
    .endif
    addiu   $t0,$t0,1
    ori     $t2,$zero,2
    ori     $a1,$zero,3
    lw      $a1,24($a3)
    andi    $t1,$a1,0x1003
    .if \likely
    bnel    $t1,$zero,2f
     addiu  $t0,$t0,0x200
2:
    .else
    or      $t1,$t1,$zero
    .endif
    sw      $a2,-8($s1)
    addiu   $t0,$t0,2
    or      $t2,$a2,$zero
    jr      $s7
     addiu  $t0,$t0,4
    .endr
snc_tail:
    mfc0    $a3,$9
    nop                         /* Matched NOP or zero-seed Count write. */
    addiu   $t0,$t0,8
    jr      $ra
     addiu  $t0,$t0,16
snc_bad_tail:
    addiu   $t0,$t0,0x408
snc_no_status:
    or      $a1,$fp,$zero
snc_no_store:
    or      $t2,$a2,$zero
snc_early_tap:
    mfc0    $t2,$9

    .section .rodata.accu64.after_scopes.final.211.si_sp_predecessor,"a",@progbits
    .balign 64
    .globl spp_body, spp_copy, spp_status, spp_alu
/* A matched predecessor and dependency layout with no Count write.
   Count is half the CPU issue clock (VR4300 UM §6.3.3). The optional
   MFC0 result is independent of the read and consumer (Ch. 19). */
spp_body:
    .rept SPP_READ_WORD
    nop
    .endr
    lw      $v0,0($s1)
    or      $t3,$v0,$zero
    nop
    mfc0    $t2,$9              /* Post-consumer witness. */
    or      $a1,$fp,$zero
    or      $t1,$zero,$zero
    or      $a3,$t2,$zero
    ori     $t0,$zero,15
    jr      $ra
     addiu  $t0,$t0,16
    .org spp_body + 4*SPP_WORDS
spp_copy:
    or      $v0,$a2,$zero
spp_status:
    lw      $v0,24($a3)
spp_alu:
    ori     $t2,$zero,1
    .set pop
