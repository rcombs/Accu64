#include "si_pif_fetch_layout.h"

    .set push
    .set noreorder
    .set noat
    .section .rodata.accu64.after_scopes.final.200.si_pif_fetch,"a",@progbits
    .balign 32
    .globl pfr_caller, pfr_caller_end, pfr_return, pfr_workers

#include "si_serial_phase.inc"
#include "rdram/sru_refresh_poll.inc"

    .macro return_tag destination
    li      $t0,PFR_CALLER
    addiu   $t0,$t0,pfr_return-pfr_caller
    cache   0x04,0($t0)
    nop
    nop
    mfc0    \destination,$28
    .endm

/* a0: uncached sample, a1: worker PC, a2: original word, a3: opening
   CPU/RCP phase. All data and code setup happens before the serial reference.
   No sample stores, stack traffic or polling intervene before the close. */
pfr_caller:
    daddiu  $sp,$sp,-80
    sd      $ra,0($sp)
    sd      $s0,8($sp)
    sd      $s1,16($sp)
    sd      $s2,24($sp)
    sd      $s3,40($sp)
    sd      $s4,48($sp)
    sd      $s5,56($sp)
    sd      $s6,64($sp)
    mfc0    $t0,$28
    mfc0    $t1,$29
    sw      $t0,32($sp)
    sw      $t1,36($sp)
    lw      $s0,PFR_ORIGIN($a0)
    li      $s1,PFR_WORD
    li      $t0,PFR_CALLER
    addiu   $t1,$t0,pfr_caller_end-pfr_caller
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    /* Only the KSEG0 worker needs an I-cache fill. */
    li      $t0,PFR_CALLER + PFR_WORKER_OFF
    bne     $a1,$t0,1f
     nop
    cache   0x14,0($t0)
1:  return_tag $s2
    sync
    bal     .Lprepare
     nop
    .space 16

    /* PWC1-style dependent return. VR4300 UM §§4.6.5, 6.3.3, 12.5.4. */
    lw      $v0,0($s1)
    or      $v0,$v0,$zero
    si_count_taps $t4,$t5,$t6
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
    addiu   $v0,$v0,PFR_IDLE_AGE
    .balign 32
    .space  24
    bal     .Lgate
     nop

    si_count_taps $t7,$t8,$t9
    .space  28
    jalr    $a1
     nop
pfr_return:
    si_count_taps $k0,$k1,$a3
    si_save_count PFR_REFERENCE,$t4,$t5,$t6
    si_save_count PFR_OPEN,$t7,$t8,$t9
    si_save_count PFR_CLOSE,$k0,$k1,$a3
    sw      $t2,PFR_ENTRY($a0)
    sw      $v0,PFR_VALUE($a0)
    sw      $t3,PFR_USE($a0)
    sw      $s2,PFR_TAG_BEFORE($a0)
    sw      $s3,PFR_REF_VALUE($a0)
    sw      $s4,PFR_EDGE($a0)
    sw      $s5,PFR_EDGE+4($a0)
    sw      $s6,PFR_BANK($a0)
    return_tag $t1
    sw      $t1,PFR_TAG_AFTER($a0)
    b       .Ldone
     move   $v0,$zero
.Lgate:
    si_gate_count .Lbad
.Lprepare:
    mfc0    $t3,$9
1:  mfc0    $t0,$9
    subu    $t0,$t0,$t3
    sltiu   $t0,$t0,8192
    bnez    $t0,1b
     nop

    /* RI is sampled with all clients idle, before either PIF LW.
       Leave the initial refresh service before taking the reference. */
    sru_refresh_poll
    beqz    $v1,.Lbad
     move   $s5,$t7
    move    $s4,$v0
    lw      $s6,16($t9)
1:  mfc0    $t0,$9
    subu    $t0,$t0,$s5
    sltiu   $t0,$t0,PFR_BANK_SETTLE
    bnez    $t0,1b
     nop
    jr      $ra
     nop
.Lbad:
    ori     $v0,$zero,1
.Ldone:
    lw      $t0,32($sp)
    lw      $t1,36($sp)
    mtc0    $t0,$28
    mtc0    $t1,$29
    ld      $s6,64($sp)
    ld      $s5,56($sp)
    ld      $s4,48($sp)
    ld      $s3,40($sp)
    ld      $s2,24($sp)
    ld      $s1,16($sp)
    ld      $s0,8($sp)
    ld      $ra,0($sp)
    jr      $ra
     daddiu $sp,$sp,80
    .balign 32
pfr_caller_end:

/* One index-aligned line per variant. The cached and SP copies use these
   exact words. Each return is nonsequential to the warm caller; the delay
   slot consumes the word in both dependence arms. */
pfr_workers:
    .irp dependency,0,1
    .irp spacing,0,1,2,3
    .irp io,0,1
    mfc0    $t2,$9
    .if \io
    lw      $v0,0($s1)
    .else
    or      $v0,$a2,$zero
    .endif
    .if \dependency
    or      $t3,$v0,$zero
    .else
    or      $t3,$a2,$zero
    .endif
    .rept \spacing
    xor     $t1,$a2,$zero
    .endr
    jr      $ra
     or     $v0,$v0,$zero
    .balign 32
    .endr
    .endr
    .endr

    .set pop
