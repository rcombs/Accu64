#include "si_store_clock_layout.h"
#include "si_posted_read.h"

    .set push
    .set noreorder
    .set noat
    .section .rodata.accu64.after_scopes.final.3.si_posted_return,"a",@progbits
    .balign 32
    .globl pwc_image, pwc_end, pwc_store, pwc_read

    .macro pwc_taps first,middle,last
    mfc0    \first,$9
    nop
    nop
    mfc0    \middle,$9
    nop
    nop
    mfc0    \last,$9
    .endm

    .macro pwc_save offset,first,middle,last
    sw      \first,\offset($a0)
    sw      \middle,\offset+4($a0)
    sw      \last,\offset+8($a0)
    .endm

/* a0 holds an uncached trace. a1 is history (quiet, read, upload);
   a2 selects a CPU clock in the 48-Count period, and a3 selects
   the read age in Count or zero for write-only. SI_DRAM is prepared. */
pwc_image:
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
    move    $s7,$a2
    move    $s6,$a3
    li      $t0,PWC_CODE
    addiu   $t1,$t0,pwc_end-pwc_image
.Lwarm:
    cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,.Lwarm
     nop
    lui     $s0,0xa480
    lui     $s1,0xa430
    li      $s2,0xbfc007c0
    lw      $t0,24($s0)
    lw      $t1,8($s1)
    sw      $t0,PWC_INITIAL_STATUS($a0)
    sw      $t1,PWC_INITIAL_MI($a0)
    andi    $t0,$t0,0x1003
    andi    $t1,$t1,2
    or      $t0,$t0,$t1
    bnez    $t0,.Lbad
     mfc0   $t3,$9
.Lrest:
    mfc0    $t0,$9
    subu    $t0,$t0,$t3
    sltiu   $t0,$t0,PWC_REST
    bnez    $t0,.Lrest
     nop

    /* The dependent-use close anchors the serial phase as in SIR1.
       VR4300 UM §§4.6.7, 6.3.3 and 12.5.4. */
    lw      $t3,8($s2)
    or      $t3,$t3,$zero
    pwc_taps $t0,$t1,$t2
    pwc_save PWC_REFERENCE,$t0,$t1,$t2
    sw      $t3,PWC_REFERENCE_VALUE($a0)
    move    $s3,$t0
    subu    $s4,$t1,$t0
    addiu   $s4,$s4,-1
    beqz    $a1,.Lstore_gate
     ori    $s5,$zero,PWC_QUIET_AGE
    addiu   $t0,$a1,-1
    beqz    $t0,.Lstore_gate
     ori    $s5,$zero,PWC_READ_AGE

    /* A command-free WR64B, timed from the same predecessor. Wait for
       this upload and clear its IRQ before scheduling the ordinary SW. */
    addiu   $v0,$s3,PWC_UPLOAD_AT
    move    $v1,$s4
    li      $t2,0x1fc007c0
    bal     .Lgate
     nop
    mfc0    $t3,$9
    sw      $t2,16($s0)
.Lupload:
    lw      $t0,24($s0)
    lw      $t1,8($s1)
    mfc0    $t2,$9
    andi    $t0,$t0,3
    bnez    $t0,1f
     andi   $t1,$t1,2
    bnez    $t1,2f
     nop
1:  subu    $t0,$t2,$t3
    sltiu   $t0,$t0,3150
    bnez    $t0,.Lupload
     nop
    b       .Lbad
     nop
2:  sw      $zero,24($s0)
    sw      $t3,PWC_UPLOAD_OFFER($a0)
    sw      $t2,PWC_UPLOAD_DONE($a0)
    ori     $s5,$zero,PWC_UPLOAD_AGE
.Lstore_gate:
    /* All three bases differ by whole periods. Include the reference
       half and the requested shift when converting back to Count. */
    addu    $t0,$s4,$s7
    srl     $v0,$t0,1
    addu    $v0,$v0,$s3
    addu    $v0,$v0,$s5
    andi    $v1,$t0,1
    li      $s7,SI_POSTED_TAG
    bal     .Lgate
     nop
    pwc_taps $t4,$t5,$t6
pwc_store:
    sw      $s7,4($s2)
    pwc_taps $t7,$t8,$t9
    beqz    $s6,.Lobserve
     nop

    /* No SI_STATUS, MI or PIF access between the store and target LW.
       These visits are separate from the write-only polls. */
    addu    $v0,$t4,$s6
    subu    $v1,$t5,$t4
    bal     .Lgate
     addiu  $v1,$v1,-1
    pwc_taps $a1,$a2,$a3
pwc_read:
    lw      $s6,4($s2)
    or      $s6,$s6,$zero
    pwc_taps $s3,$s4,$s5
    pwc_save PWC_READ_OPEN,$a1,$a2,$a3
    pwc_save PWC_READ_CLOSE,$s3,$s4,$s5
    sw      $s6,PWC_READ_VALUE($a0)
.Lobserve:
    move    $s3,$t4
    move    $s4,$zero
    move    $s5,$t4
    move    $s6,$zero
    lw      $t3,24($s0)
.Lpoll:
    mfc0    $t0,$9
    lw      $s7,24($s0)
    mfc0    $t1,$9
    lw      $t2,8($s1)
    mfc0    $v1,$9
    bnez    $s4,2f
     andi   $v0,$s7,3
    bnez    $v0,1f
     nop
    b       2f
     move   $s4,$t1
1:  move    $s3,$t0
2:  bnez    $s6,4f
     andi   $v0,$t2,2
    bnez    $v0,3f
     nop
    b       4f
     move   $s5,$t1
3:  move    $s6,$v1
4:  beqz    $s4,5f
     nop
    bnez    $s6,.Ldone
     nop
5:  subu    $v0,$v1,$t4
    sltiu   $v0,$v0,8192
    bnez    $v0,.Lpoll
     nop
.Ldone:
    pwc_save PWC_OFFER,$t4,$t5,$t6
    pwc_save PWC_STORE_CLOSE,$t7,$t8,$t9
    sw      $s3,PWC_IDLE_LO($a0)
    sw      $s4,PWC_IDLE_HI($a0)
    sw      $s5,PWC_IRQ_LO($a0)
    sw      $s6,PWC_IRQ_HI($a0)
    sw      $t3,PWC_FIRST_STATUS($a0)
    sw      $s7,PWC_DONE_STATUS($a0)
    sw      $t2,PWC_DONE_MI($a0)
    b       .Lreturn
     move   $v0,$zero

/* v0 holds the desired Count value, v1 its half. From the first MFC0
   the fixed path to the caller's first instruction is 21 CPU clocks.
   A two-clock loop and an optional single NOP cover both Count halves. */
.Lgate:
    mfc0    $t0,$9
    nop
    nop
    mfc0    $t1,$9
    subu    $t1,$t1,$t0
    addiu   $t1,$t1,-1
    subu    $t0,$v0,$t0
    sll     $t0,$t0,1
    addu    $t0,$t0,$v1
    subu    $t0,$t0,$t1
    addiu   $t0,$t0,-21
    bltz    $t0,.Lbad
     andi   $t1,$t0,1
    srl     $t0,$t0,1
    beqz    $t1,1f
     nop
    nop
1:  bnez    $t0,1b
     addiu  $t0,$t0,-1
    jr      $ra
     nop

.Lbad:
    addiu   $v0,$zero,1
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
    jr      $ra
     addiu  $sp,$sp,80
    .balign 32
pwc_end:
    .set pop
