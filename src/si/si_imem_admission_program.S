#include "si_imem_admission_layout.h"
#include "si_serial_phase.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata.accu64.after_scopes.final.480.si_imem_admission,"a",@progbits
    .balign 32
    .macro ifa_run image,end,matched=0
    .balign 32
    .globl \image,\end

\image:
    daddiu  $sp,$sp,-96
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)
    sd      $s6,48($sp)
    sd      $s7,56($sp)
    sd      $ra,64($sp)
    sd      $fp,72($sp)
    mfc0    $t0,$28
    mfc0    $t1,$29
    sw      $t0,80($sp)
    sw      $t1,84($sp)

    li      $s0,DLH_PIF
    li      $s1,DLH_RI
    li      $t0,IFA_CODE
    addiu   $t1,$t0,\end-\image
.Lwarm_code\@:
    cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,.Lwarm_code\@
     nop
    move    $t0,$a0
    addiu   $t1,$t0,IFH_LIVE_BYTES
.Lwarm_data\@:
    lw      $t2,0($t0)
    addiu   $t0,$t0,16
    bne     $t0,$t1,.Lwarm_data\@
     nop
    lw      $s4,DLH_PAYLOAD($a0)
    move    $s3,$zero
    move    $s5,$zero
    move    $s6,$zero

    /* Cache the dispatch/return and the cached worker regardless of
       which worker will be selected. Keep all live stamps in the
       separate, warmed record while looking for a known history. */
    li      $t0,IFA_DISPATCH
    cache   0x14,0($t0)
    cache   0x14,32($t0)
    cache   0x14,64($t0)
    cache   0x14,96($t0)         /* The return jump delay slot starts this line. */
    li      $t0,IFA_CACHED
    cache   0x14,0($t0)
    li      $t0,IFA_RETURN_PC
    cache   0x04,0($t0)
    nop
    nop
    mfc0    $t1,$28
    sw      $t1,IFA_TAG_BEFORE($a0)
    mfc0    $s2,$9
    lw      $fp,0($s1)
.Lguard\@:
    bal     .Lread\@
     nop
    andi    $t0,$s6,DLH_GUARDS-1
    sll     $t0,$t0,4
    addu    $t0,$t0,$a0
    sw      $t4,DLH_GUARD_RING($t0)
    sw      $t5,DLH_GUARD_RING+4($t0)
    sw      $t6,DLH_GUARD_RING+8($t0)
    sw      $v0,DLH_GUARD_RING+12($t0)
    /* The guard reply is already in registers. A BANK read between
       guards bounds one transition when the bit differs. The long
       horizontal period exceeds a complete guard interval. */
    move    $t7,$s2
    move    $t8,$fp
    mfc0    $s2,$9
    lw      $fp,0($s1)
    mfc0    $t9,$9
    xor     $k0,$t8,$fp
    lui     $k1,DLH_RI_BANK>>16
    and     $k0,$k0,$k1
    bne     $v0,$s4,.Lpayload_error\@
     subu   $t0,$t4,$s3
    move    $s3,$t4
    beqz    $s6,.Lnext\@
     addiu  $t0,$t0,-(31*DLH_PERIOD/2-2)
    sltiu   $t1,$t0,5
    bnez    $t1,.Lmatch\@
     sll    $s5,$s5,1
    addiu   $t0,$t0,-DLH_PERIOD/2
    sltiu   $t1,$t0,5
    bnez    $t1,.Lblocked\@
     addiu  $t0,$t0,-DLH_PERIOD/2
    sltiu   $t1,$t0,5
    beqz    $t1,.Loff_grid\@
     nop
    sll     $s5,$s5,1
    ori     $s5,$s5,1
.Lblocked\@:
    sll     $s5,$s5,1
    ori     $s5,$s5,1
.Lmatch\@:
    sltiu   $t0,$s6,DLH_GUARDS-1
    bnez    $t0,.Lnext\@
     sll    $t1,$s5,4
    srl     $t1,$t1,4
    /* Select a guard using a recent tight bracket from an idle
       window. The guarded refresh store still uses the fresh BANK pair.
       The schedule depends on BANK, history and Count, never data
       returned by the measured IMEM worker. */
    beq     $t1,$a2,.Lproject\@
     lw     $v1,IFH_POSITION($a0)
    beq     $t1,$a3,.Lproject\@
     lw     $t0,IFH_HISTORY76($a0)
    beqz    $t0,.Lnext\@
     nop
    beq     $t1,$t0,.Lproject\@
     li     $v1,76
    lw      $t0,IFH_HISTORY76+4($a0)
    bne     $t1,$t0,.Lnext\@
     nop
.Lproject\@:
    move    $k1,$t1
    lw      $t2,IFH_SUFFIXES($a0)
    addiu   $t2,$t2,1
    sw      $t2,IFH_SUFFIXES($a0)
    .if \matched
    bnez    $k0,.Lbank_ready\@
     lw     $t0,IFH_EDGE_RI($a0)
    /* The final serial word can fall just after the preceding
       guard's BANK transition. Reuse the directly bracketed edge
       only while a fresh RI read confirms its polarity and age. */
    bne     $t0,$fp,.Lno_bank\@
     lw     $t0,IFH_EDGE_HI($a0)
    subu    $t0,$s3,$t0
    sltiu   $t0,$t0,IFA_BANK_DEADLINE
    beqz    $t0,.Lno_bank\@
     nop
.Lbank_ready\@:
    .else
    beqz    $k0,.Lno_bank\@
     nop
    .endif
    lw      $t0,IFH_FIXED_AGE($a0)
    beqz    $t0,.Lhave_age_mode\@
     sltiu  $t2,$s6,IFA_TARGET_LIMIT
    lw      $t1,IFH_SPARSE($a0)
    bnez    $t1,.Loriginal_fallback\@
     nop
    bnez    $t2,.Lhave_age_mode\@
     nop
    /* Allow the original guard aperture after a bounded quiet search.
       The guest labels timing from this visit using its independent
       BANK witness, while the original safety checks still apply. */
.Loriginal_fallback\@:
    move    $a1,$t0
    lw      $v1,IFH_POSITION($a0)
    b       .Lfound\@
     move   $t1,$k1
.Lhave_age_mode\@:
    lw      $v0,IFH_EDGE_RI($a0)
    beqz    $v0,.Lno_bracket\@
     nop
    bnez    $t0,.Lfixed_age\@
     nop
    lw      $t0,DLH_ORIGIN($a0)
    subu    $t0,$s3,$t0
    sll     $t0,$t0,1
    subu    $t1,$t5,$t4
    addiu   $t1,$t1,-1
    addu    $t0,$t0,$t1
    ori     $t2,$zero,3
    divu    $zero,$t0,$t2
    mfhi    $t0
    lw      $t2,IFH_SLOT_MASK($a0)
    beqz    $t2,.Lreference_ready\@
     ori    $t3,$zero,1
    sllv    $t3,$t3,$t0
    and     $t2,$t2,$t3
    beqz    $t2,.Lreference_bad\@
     nop
.Lreference_ready\@:
    lw      $t2,IFH_LATE($a0)
    addiu   $t2,$t2,916
    subu    $a1,$t2,$t0
    .if \matched
    /* Fix the opening half before selecting the arm. The cached
       launch later trades 87 dispatch clocks for guard-relative age. */
    addu    $t2,$a1,$t1
    andi    $t2,$t2,1
    lw      $t3,IFM_HALF($a0)
    bne     $t2,$t3,.Lreference_bad\@
     nop
    .endif
    b       .Lproject_age\@
     nop
.Lfixed_age\@:
    move    $a1,$t0
    lw      $v1,IFH_POSITION($a0)
    subu    $t1,$t5,$t4
    addiu   $t1,$t1,-1
.Lproject_age\@:
    /* The age was selected at opening phase 1 modulo 3. In the
       quiet fixture there are 103 clocks to the first entry tap. */
    addu    $t1,$t1,$a1
    addiu   $t1,$t1,103
    srl     $t1,$t1,1
    lw      $t2,IFH_EDGE_LO($a0)
    lw      $t3,IFH_EDGE_HI($a0)
    subu    $t3,$t3,$t2
    srl     $t3,$t3,1
    addu    $t3,$t3,$t2
    subu    $t3,$s3,$t3
    sltiu   $t0,$t3,IFH_EDGE_LINES*IFH_PERIOD
    beqz    $t0,.Lno_bracket\@
     ori    $t0,$zero,IFH_PERIOD
    divu    $zero,$t3,$t0
    mflo    $t2
    mfhi    $t3
    andi    $t2,$t2,1
    sll     $t2,$t2,16
    xor     $v0,$v0,$t2
    bne     $v0,$fp,.Lbank_parity\@
     subu   $t3,$zero,$t3
    subu    $t3,$t3,$t1
    addiu   $t3,$t3,IFH_PERIOD
    lw      $t0,IFH_GOAL_LO($a0)
    slt     $t1,$t3,$t0
    bnez    $t1,.Lphase_fallback\@
     lw     $t2,IFH_GOAL_HI($a0)
    slt     $t1,$t3,$t2
    bnez    $t1,.Lfound\@
     move   $t1,$k1
    /* Shift by a whole serial period only where both replies are
       adjacent eligible slots. C selects that offset for each history. */
    addiu   $t1,$v1,-75
    sll     $t1,$t1,2
    addu    $t1,$t1,$a0
    lw      $t1,IFH_SHIFT75($t1)
    beqz    $t1,.Lphase_fallback\@
     subu   $t3,$t3,$t1
    slt     $t0,$t3,$t0
    bnez    $t0,.Lphase_fallback\@
     sll    $t1,$t1,1
    slt     $t0,$t3,$t2
    beqz    $t0,.Lphase_fallback\@
     nop
    addu    $a1,$a1,$t1
    b       .Lfound\@
     move   $t1,$k1
.Lphase_fallback\@:
    /* The fallback still needs a usable independent BANK bracket. */
    lw      $t0,IFH_FALLBACK($a0)
    sltu    $t0,$s6,$t0
    beqz    $t0,.Lfound\@
     move   $t1,$k1
    b       .Lreject\@
     li     $t0,IFH_REJECT_PHASE
.Lno_bracket\@:
    b       .Lreject\@
     li     $t0,IFH_REJECT_NO_BRACKET
.Lbank_parity\@:
    b       .Lreject\@
     li     $t0,IFH_REJECT_PARITY
.Lreference_bad\@:
    b       .Lreject\@
     li     $t0,IFH_REJECT_REFERENCE
.Lno_bank\@:
    lw      $t2,IFH_NO_BANK($a0)
    addiu   $t2,$t2,1
    sw      $t2,IFH_NO_BANK($a0)
    li      $t0,IFH_REJECT_NO_BANK
.Lreject\@:
    sw      $t0,IFH_REJECTION($a0)
    sw      $s3,IFH_REJECTED_GUARD($a0)
.Lnext\@:
    addiu   $s6,$s6,1
    /* This is the idle part of the cached guard cadence. End the
       poll well before the earliest next eligible PIF offer. */
    lw      $t0,IFH_SPARSE($a0)
    .if \matched
    and     $t0,$t0,$s6
    .endif
    bnez    $t0,.Llimit\@
     nop
    move    $t1,$s2
1:  mfc0    $t0,$9
    lw      $t2,0($s1)
    mfc0    $t3,$9
    xor     $t7,$t2,$fp
    lui     $t8,DLH_RI_BANK>>16
    and     $t7,$t7,$t8
    bnez    $t7,2f
     subu   $t7,$t3,$s3
    .if \matched
    /* Leave over 160 CPU clocks before the earliest measured cached
       offer cutoff. This poll ends before the next PIF load issues. */
    sltiu   $t7,$t7,416
    .else
    sltiu   $t7,$t7,IFH_POLL_AGE
    .endif
    bnez    $t7,1b
     move   $t1,$t0
    b       .Llimit\@
     nop
2:  sw      $t1,IFH_EDGE_LO($a0)
    sw      $t3,IFH_EDGE_HI($a0)
    sw      $t2,IFH_EDGE_RI($a0)
.Llimit\@:
    lw      $t0,IFH_LIMIT($a0)
    sltu    $t0,$s6,$t0
    bnez    $t0,.Lguard\@
     nop
    li      $v0,DLH_NO_HISTORY
    b       .Lreturn\@
     addiu  $s6,$s6,-1

.Lfound\@:
    .if \matched
    bnez    $k0,1f
     nop
    lw      $t7,IFH_EDGE_LO($a0)
    lw      $t9,IFH_EDGE_HI($a0)
    lui     $t2,DLH_RI_BANK>>16
    xor     $t8,$fp,$t2
1:
    lw      $t0,IFA_WORKER($a0)
    li      $t2,IFA_CACHED
    bne     $t0,$t2,2f
     nop
    addiu   $a1,$a1,87
2:
    .endif
    sw      $a1,IFH_AGE($a0)
    sw      $v1,IFH_POSITION($a0)
    sw      $s6,DLH_STEPS($a0)
    sw      $t1,DLH_HISTORY($a0)
    sw      $t7,IFA_BANK($a0)
    sw      $t8,IFA_BANK+4($a0)
    sw      $s2,IFA_BANK_NOW($a0)
    sw      $t9,IFA_BANK_NOW+4($a0)
    sw      $fp,IFA_BANK_NOW+8($a0)
    sw      $fp,DLH_RI_BEFORE($a0)
    /* Settle after the upper BANK stamp. Test the latest safe store
       against the earlier read before committing it. All instructions
       from the deadline check through SYNC are in warmed code. */
1:  mfc0    $t0,$9
    subu    $t1,$t0,$t9
    sltiu   $t1,$t1,IFA_BANK_SETTLE
    bnez    $t1,1b
     subu   $t1,$t0,$t7
    sltiu   $t1,$t1,IFA_BANK_DEADLINE
    beqz    $t1,.Lbank_error\@
     lui    $t2,DLH_RI_ENABLE>>16
    and     $t1,$fp,$t2
    beqz    $t1,.Lbank_error\@
     xor    $s7,$fp,$t2
    mfc0    $t0,$9
    sw      $s7,0($s1)
    sync
    mfc0    $t1,$9
    sw      $t0,DLH_PAUSE_START($a0)
    sw      $t1,IFA_STORE_CLOSE($a0)
    lw      $t0,0($s1)
    sw      $t0,DLH_RI_PAUSED($a0)

    /* Count advances every two CPU clocks (VR4300 UM §6.3.3).
       Take one-clock dispatch steps and retain the worker entry
       separately. t5 still holds the guard's second Count tap. */
    subu    $t1,$t5,$t4
    addiu   $t1,$t1,-1
    addu    $v0,$a1,$t1
    andi    $v1,$v0,1
    srl     $v0,$v0,1
    addu    $v0,$v0,$s3
    addiu   $v0,$v0,-1
    lw      $a1,IFA_WORKER($a0)
    move    $a2,$s4
    move    $s1,$s0             /* Original PFR1 worker's word register. */
    li      $s7,IFA_DISPATCH
    lui     $s5,IFA_CODE>>16
    ori     $s5,$s5,(IFA_CODE&0xffff)+(.Lfirst_return\@-\image)
    bal     .Lgate\@
     nop
    jr      $s7
     nop
.Lfirst_return\@:
    sw      $t2,IFA_ENTRY($a0)
    sw      $t3,IFA_USE($a0)
    .if \matched
    sw      $t1,IFM_DEPENDENT($a0)
    .endif
    addiu   $a2,$a0,DLH_VISITS
    b       .Lsave_sample\@
     nop
.Ltrain\@:
    bal     .Lread\@
     nop
.Lsave_sample\@:
    sw      $t7,DLH_OPEN($a2)
    sw      $t8,DLH_OPEN+4($a2)
    sw      $t9,DLH_OPEN+8($a2)
    sw      $t4,DLH_CLOSE($a2)
    sw      $t5,DLH_CLOSE+4($a2)
    sw      $t6,DLH_CLOSE+8($a2)
    sw      $v0,DLH_DATA($a2)
    addiu   $a2,$a2,DLH_VISIT_BYTES
    addiu   $t0,$a0,DLH_LIVE_BYTES
    bne     $a2,$t0,.Ltrain\@
     nop
    b       .Lrestore\@
     move   $v0,$zero

    .balign 32
.Lread\@:
    /* SPP1 late-read opening, immediate payload dependency and close. */
    si_count_taps $t7,$t8,$t9
    lw      $v0,0($s0)
    or      $v0,$v0,$zero
    si_count_taps $t4,$t5,$t6
    jr      $ra
     nop

.Lgate\@:
    si_gate_count .Llate\@
.Llate\@:
    li      $v0,DLH_LATE_GATE
.Lrestore\@:
    mfc0    $t0,$9
    li      $s1,DLH_RI
    lw      $t1,0($s1)
    lui     $t2,DLH_RI_ENABLE>>16
    or      $t1,$t1,$t2
    sw      $t1,0($s1)
    sync
    sw      $t0,DLH_PAUSE_END($a0)
    li      $t0,IFA_RETURN_PC
    cache   0x04,0($t0)
    nop
    nop
    mfc0    $t1,$28
    sw      $t1,IFA_TAG_AFTER($a0)
    b       .Lreturn_registers\@
     nop
.Lbank_error\@:
    b       .Lreturn\@
     li     $v0,IFA_BANK_ERROR
.Lpayload_error\@:
    b       .Lreturn\@
     li     $v0,DLH_PAYLOAD_ERROR
.Loff_grid\@:
    li      $v0,DLH_OFF_GRID
.Lreturn\@:
    sw      $s6,DLH_STEPS($a0)
    sw      $s5,DLH_HISTORY($a0)
.Lreturn_registers\@:
    sw      $fp,IFH_LAST_BANK($a0)
    lw      $t0,80($sp)
    lw      $t1,84($sp)
    mtc0    $t0,$28
    mtc0    $t1,$29
    ld      $fp,72($sp)
    ld      $ra,64($sp)
    ld      $s7,56($sp)
    ld      $s6,48($sp)
    ld      $s5,40($sp)
    ld      $s4,32($sp)
    ld      $s3,24($sp)
    ld      $s2,16($sp)
    ld      $s1,8($sp)
    ld      $s0,0($sp)
    jr      $ra
     daddiu $sp,$sp,96
    .balign 32
\end:

    .endm

    ifa_run ifh_image,ifh_image_end
    ifa_run ifm_image,ifm_image_end,1

    /* Keep the PFR1 entry, offer, dependent copy and return at their
       original PCs. Stamp the JR delay slot so it stays in the same
       fetch block after the dependent copy. */
    .globl ifm_workers
    .balign 32
ifm_workers:
    .irp real,0,1
    mfc0    $t2,$9
    .if \real
    lw      $v0,0($s1)
    .else
    or      $v0,$a2,$zero
    .endif
    or      $t3,$v0,$zero
    jr      $ra
     mfc0   $t1,$9
    .balign 32
    .endr

    .globl ifa_dispatch
    .balign 32
ifa_dispatch:
    si_count_taps $t7,$t8,$t9
    .org ifa_dispatch + IFA_RETURN_PC - IFA_DISPATCH - 8
    jalr    $a1
     nop
.Lworker_return:
    si_count_taps $t4,$t5,$t6
    jr      $s5
     nop
    .org ifa_dispatch+0x80

    /* Standalone dry launch. The dispatcher and the SP worker are the
       exact IFA1 copies. BANK acquisition precedes this gate in C. */
    .balign 32
    .globl ifl_image, ifl_image_end
ifl_image:
    daddiu  $sp,$sp,-48
    sd      $s1,0($sp)
    sd      $s5,8($sp)
    sd      $s7,16($sp)
    sd      $ra,24($sp)
    mfc0    $t0,$28
    mfc0    $t1,$29
    sw      $t0,32($sp)
    sw      $t1,36($sp)
    li      $t0,IFL_CODE
    addiu   $t1,$t0,ifl_image_end-ifl_image
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    lw      $a2,IFL_DATA($a0)
    lw      $t0,16($a0)
    lw      $t0,32($a0)
    lw      $t0,48($a0)
    li      $s7,IFA_DISPATCH
    cache   0x14,0($s7)
    cache   0x14,32($s7)
    cache   0x14,64($s7)
    cache   0x14,96($s7)
    li      $t0,IFA_CACHED
    cache   0x14,0($t0)
    li      $t0,IFA_RETURN_PC
    cache   0x04,0($t0)
    nop
    nop
    mfc0    $t1,$28
    sw      $t1,IFL_TAG_BEFORE($a0)

    lw      $v0,IFL_TARGET($a0)
    lw      $v1,IFL_HALF($a0)
    addiu   $v0,$v0,-1
    li      $a1,PFR_IMEM
    li      $s1,DLH_PIF
    lui     $s5,IFL_CODE>>16
    ori     $s5,$s5,(IFL_CODE&0xffff)+(.Lifl_return-ifl_image)
    bal     .Lifl_gate
     nop
    jr      $s7
     nop
.Lifl_return:
    sw      $t2,IFL_ENTRY($a0)
    sw      $t3,IFL_USE($a0)
    sw      $v0,IFL_VALUE($a0)
    si_save_count IFL_OPEN,$t7,$t8,$t9
    si_save_count IFL_CLOSE,$t4,$t5,$t6
    li      $t0,IFA_RETURN_PC
    cache   0x04,0($t0)
    nop
    nop
    mfc0    $t1,$28
    sw      $t1,IFL_TAG_AFTER($a0)
    b       .Lifl_exit
     move   $v0,$zero
.Lifl_gate:
    si_gate_count .Lifl_late
.Lifl_late:
    li      $v0,DLH_LATE_GATE
.Lifl_exit:
    lw      $t0,32($sp)
    lw      $t1,36($sp)
    mtc0    $t0,$28
    mtc0    $t1,$29
    ld      $s1,0($sp)
    ld      $s5,8($sp)
    ld      $s7,16($sp)
    ld      $ra,24($sp)
    jr      $ra
     daddiu $sp,$sp,48
    .balign 32
ifl_image_end:

#include "rdram/sru_refresh_poll.inc"
#include "rdram/ri_horizontal_marker.inc"
    ri_horizontal_marker ifh_bank_image,ifh_bank_end,1,IFH_PERIOD,IFH_MARKERS,IFH_MARKER_BYTES,512,1,22
    ri_horizontal_marker ifl_bank_image,ifl_bank_end,IFL_GROUPS,IFH_PERIOD,IFL_MARKERS,IFH_MARKER_BYTES,IFL_SPAN,1,13
    ri_horizontal_marker ift_bank_image,ift_bank_end,IFL_TURN_GROUPS,IFH_PERIOD,IFL_MARKERS,IFH_MARKER_BYTES,IFL_SPAN,1,13,IFL_SHORT_SPAN
    .set pop
