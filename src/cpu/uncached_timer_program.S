#include "uncached_timer_redirect_layout.h"
#include "cpu/count_phase_gate.inc"
#include "rdram/sru_refresh_poll.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata.uncached_timer,"a",@progbits
    .balign 32
    .globl utr_image, utr_stream, utr_vector, utrd_image, utrf_image, utrg_image

/* a0 is the fixed live record, a1 masked Status, a2 the stream alias,
   and a3 the launch residue (and the masked-control bit). */
    .macro utr_worker image,redirect=0
    .balign 32
\image:
    sd      $s0,0($a0)
    sd      $s1,8($a0)
    sd      $s2,16($a0)
    sd      $s3,24($a0)
    sd      $s4,32($a0)
    sd      $s5,40($a0)
    li      $t0,UTR_CODE
    .if \redirect
    addiu   $t1,$t0,UTRD_CODE_BYTES
    .else
    addiu   $t1,$t0,UTR_CODE_BYTES
    .endif
    addiu   $s2,$t0,.Lexit\@-\image
    addiu   $t8,$t0,.Ltrap\@-\image
    .if \redirect >= 2
    addiu   $s3,$t0,UTR_STREAM_OFFSET + UTRD_BODY_WORDS * 4
    .elseif \redirect
    addiu   $s3,$a2,UTRD_BODY_WORDS * 4
    .else
    addiu   $s3,$a2,UTR_WORDS * 4
    .endif
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    li      $t0,UTR_VECTOR
    cache   0x14,0($t0)
    cache   0x14,32($t0)
    sync

    /* Read-only rising BANK bracket for automatic refresh, or the
       shared guard's saved bracket for the paused RDRAM holdout. */
    andi    $t0,$a3,UTR_PAUSED
    bnez    $t0,.Lpaused\@
     nop
    sru_refresh_poll
    sw      $v0,UTR_BANK($a0)
    sw      $t7,UTR_BANK+4($a0)
    beqz    $v1,.Lreturn\@
     nop
    b       .Lchoose\@
     nop
.Lpaused\@:
    /* The shared refresh guard acquired this bracket and settled the
       pause before entry. BANK no longer advances during this visit. */
    lui     $t9,0xa470
    lw      $t7,UTR_BANK+4($a0)
    nop
    addiu   $t7,$t7,UTR_PAUSE_LEAD
.Lchoose\@:
    andi    $s4,$a3,UTR_LATE_BANK
    sll     $s4,$s4,4        /* The reciprocal order adds 256 Count ticks. */
    addu    $s4,$s4,$t7
    addiu   $s4,$s4,UTR_BANK_AGE
    lw      $t0,16($t9)
    sw      $t0,UTR_RI_BEFORE($a0)

    /* Choose an absolute opening Count with the requested DPC-relative
       residue. Compare always asserts at half zero. The final phase
       gate runs after the Compare and Status writes and their hazards. */
    lw      $t2,UTR_ORIGIN($a0)
    andi    $v0,$a3,7
    srl     $v0,$v0,1
    subu    $t7,$s4,$t2
    fold    16,0xffff
    fold    8,0xff
    fold    4,0xf
    fold    2,3
    fold    2,3
    fold    2,3
    reduce  3
    subu    $t7,$v0,$t7
    addiu   $t7,$t7,3
    reduce  3
    addu    $s4,$s4,$t7
    mfc0    $t1,$9
    nop
    nop
    subu    $t1,$s4,$t1
    slti    $t1,$t1,UTR_GATE_LEAD+64
    bnez    $t1,.Lreturn\@
     nop
    .if \redirect
    /* Keep the register-held target live through the gate and vector.
       t7 has finished carrying the BANK and phase arithmetic. */
    lw      $t7,UTRD_TARGET($a0)
    .endif
    lw      $s5,UTR_TICKS($a0)
    andi    $t0,$a3,UTR_MASKED
    srl     $t0,$t0,3
    addiu   $t0,$t0,-1
    andi    $t0,$t0,UTR_IP7 | 1
    or      $t0,$t0,$a1
    addu    $s5,$s5,$s4
    mtc0    $s5,$11
    sw      $s4,UTR_GOAL($a0)
    sw      $s5,UTR_COMPARE($a0)
    nop
    mfc0    $t5,$11
    mfc0    $t6,$13
    mtc0    $t0,$12
    sw      $t5,UTR_READBACK($a0)
    sw      $t6,UTR_ARM_CAUSE($a0)
    sync
    /* Finish off-path stores before priming the stream's RDRAM row.
       The warmed path is register-only until the last entry stamp. */
    li      $t1,(UTR_CODE + UTR_STREAM_OFFSET) | 0x20000000
    lw      $t2,0($t1)

    /* After the bounded poll the Count pair steers the NOP slide to
       the exact opening, independent of the poll's natural phase. */
    addiu   $t3,$s4,-UTR_GATE_LEAD
    li      $v1,1024
1:  mfc0    $t0,$9
    nop
    nop
    subu    $t0,$t0,$t3
    bgez    $t0,2f
     addiu  $v1,$v1,-1
    bnez    $v1,1b
     nop
2:  mfc0    $t4,$9
    nop
    nop
.Lbase\@:
    mfc0    $t5,$9
    nop
    nop
    subu    $t0,$s4,$t5
    sll     $t0,$t0,1
    andi    $t3,$a3,1
    addu    $t0,$t0,$t3
    subu    $v1,$t5,$t4
    andi    $v1,$v1,1
    subu    $t0,$t0,$v1
    addiu   $t0,$t0,-.Lfixed_clocks\@
    sltiu   $v1,$t0,UTR_PAD_SLOTS+1
    subu    $v1,$zero,$v1
    and     $t0,$t0,$v1
    sll     $t0,$t0,2
    li      $v1,UTR_CODE
    addiu   $v1,$v1,.Lpad_end\@-\image
    subu    $v1,$v1,$t0
    move    $s0,$zero
    jr      $v1
     move   $s1,$zero
.Lpad_start\@:
    .space UTR_PAD_SLOTS * 4
.Lpad_end\@:
    .if \redirect == 3
    /* Give every target stamp an independent destination. The closing
       triplet and all tap values stay in registers until the hot exit. */
    xori    $t3,$s4,UTRG_POISON_BIT
    move    $t4,$t3
    move    $t5,$t3
    move    $t6,$t3
    .endif
    b       .Lopening\@
     nop
.Lpad_branch_end\@:

    .balign 32
.Lopening\@:
    mfc0    $t0,$9
    nop
    nop
    mfc0    $t1,$9
    nop
    nop
    nop
    nop
.Lopen\@:
    mfc0    $t2,$9
    .equ .Lfixed_clocks\@, ((.Lpad_start\@-.Lbase\@) + (.Lpad_branch_end\@-.Lpad_end\@) + (.Lopen\@-.Lopening\@))/4
    jr      $a2
     nop

.Ltrap\@:
    /* The hot vector has already stamped Count. Preserve the visible
       work before any change to EPC or the two runway registers. */
    sw      $k0,UTR_ENTRY($a0)
    sw      $k1,UTR_ENTRY+4($a0)
    sw      $v0,UTR_ENTRY+8($a0)
    sw      $s0,UTR_RETIRE($a0)
    sw      $s1,UTR_RETIRE+4($a0)
    mfc0    $t3,$13
    mfc0    $t4,$14
    mfc0    $t5,$12
    lui     $t6,0x4000
    addu    $t6,$t6,$s5
    sw      $t3,UTR_CAUSE($a0)
    sw      $t4,UTR_EPC($a0)
    sw      $t5,UTR_STATUS($a0)
    li      $v1,1
    sw      $v1,UTR_HIT($a0)
    mtc0    $t6,$11
    ori     $t5,$a1,2
    mtc0    $t5,$12
    andi    $t3,$t3,0x7c
    .if \redirect
    bnez    $t3,.Linvalid_epc\@
     andi   $v1,$t4,3
    bnez    $v1,.Linvalid_epc\@
     sltu   $t3,$t4,$a2
    bnez    $t3,.Ltarget_epc\@
     sltu   $t3,$s3,$t4
    beqz    $t3,.Lresume\@
     nop
.Ltarget_epc\@:
    sltu    $t3,$t4,$t7
    bnez    $t3,.Linvalid_epc\@
     addiu  $v1,$t7,UTRD_TARGET_WORDS * 4
    sltu    $t3,$v1,$t4
    beqz    $t3,.Lresume\@
     nop
    .else
    bnez    $t3,.Linvalid_epc\@
     sltu   $t3,$t4,$a2
    bnez    $t3,.Linvalid_epc\@
     sltu   $t3,$s3,$t4
    bnez    $t3,.Linvalid_epc\@
     andi   $t3,$t4,3
    beqz    $t3,.Lresume\@
     nop
    .endif
.Linvalid_epc\@:
    /* Keep a malformed trap from executing outside the installed
       stream. Its original EPC and Cause remain in the report. */
    mtc0    $s2,$14
    nop
    nop
    nop
.Lresume\@:
    eret

    .balign 32
.Lexit\@:
    mfc0    $k0,$9
    nop
    nop
    mfc0    $k1,$9
    nop
    nop
    mfc0    $v0,$9
    .if \redirect == 3
    sw      $t3,UTRG_TAPS+0($a0)
    sw      $t4,UTRG_TAPS+4($a0)
    sw      $t5,UTRG_TAPS+8($a0)
    sw      $t6,UTRG_TAPS+12($a0)
    .endif
    mfc0    $t3,$12
    mfc0    $t4,$13
    sw      $t0,UTR_OPEN($a0)
    sw      $t1,UTR_OPEN+4($a0)
    sw      $t2,UTR_OPEN+8($a0)
    sw      $k0,UTR_EXIT($a0)
    sw      $k1,UTR_EXIT+4($a0)
    sw      $v0,UTR_EXIT+8($a0)
    sw      $s0,UTR_FINAL_WORK($a0)
    sw      $s1,UTR_FINAL_WORK+4($a0)
    sw      $t3,UTR_FINAL_STATUS($a0)
    sw      $t4,UTR_FINAL_CAUSE($a0)
    lui     $v1,0x4000
    addu    $v1,$v1,$s5
    mtc0    $v1,$11
    mtc0    $a1,$12
    lui     $t9,0xa470
    lw      $t4,16($t9)
    mfc0    $t5,$9
    mfc0    $t6,$13
    sw      $t4,UTR_RI_AFTER($a0)
    sw      $t5,UTR_RI_END($a0)
    sw      $t6,UTR_ACK_CAUSE($a0)
    li      $t0,1
    sw      $t0,UTR_DONE($a0)
.Lreturn\@:
    ld      $s0,0($a0)
    ld      $s1,8($a0)
    ld      $s2,16($a0)
    ld      $s3,24($a0)
    ld      $s4,32($a0)
    jr      $ra
     ld     $s5,40($a0)

    .if \redirect
    .if \redirect >= 2
    /* Enter at either of these words to add one or two independent
       markers without moving the original body, JR or delay slot. */
    .org \image+UTR_STREAM_OFFSET-8
    xori    $s0,$s0,0x4000
    xori    $s1,$s1,0x8000
    .endif
    .org \image+UTR_STREAM_OFFSET
    .set mark,1
    .rept UTRD_BODY_WORDS / 2
    xori    $s0,$s0,mark
    xori    $s1,$s1,(mark << 1)
    .set mark,(mark << 2)
    .endr
    jr      $t7
     xori   $s0,$s0,(1 << UTRD_BODY_WORDS)
    .org \image+UTRD_TARGET_OFFSET
    .set mark,(1 << (UTRD_BODY_WORDS + 1))
    .rept UTRD_TARGET_WORDS / 2
    xori    $s1,$s1,mark
    xori    $s0,$s0,(mark << 1)
    .set mark,(mark << 2)
    .endr
    jr      $s2
     nop
    .org \image+UTRD_CODE_BYTES
    .else
    .org \image+UTR_STREAM_OFFSET
utr_stream:
    /* Each word changes its own bit. Alternating destinations keep
       adjacent writes independent and XOR exposes skips and repeats. */
    .set mark,1
    .rept UTR_WORDS / 2
    xori    $s0,$s0,mark
    xori    $s1,$s1,(mark << 1)
    .set mark,(mark << 2)
    .endr
    jr      $s2
     nop
    .org \image+UTR_CODE_BYTES

    .endif
    .endm

    utr_worker utr_image
utr_vector:
    mfc0    $k0,$9
    nop
    nop
    mfc0    $k1,$9
    nop
    nop
    mfc0    $v0,$9
    jr      $t8
     nop
    .org utr_vector+UTR_VECTOR_BYTES

    utr_worker utrd_image,1
    utr_worker utrf_image,2
    utr_worker utrg_image,3
    .set pop
