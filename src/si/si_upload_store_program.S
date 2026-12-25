#include "si_upload_store_layout.h"
#include "si_posted_read.h"
#include "si_serial_phase.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata.accu64.after_scopes.final.3.si_upload_store,"a",@progbits
    .balign 32
    .globl puc_image, puc_end, puc_store, puc_read

    .macro puc_taps first,middle,last
    mfc0    \first,$9
    nop
    nop
    mfc0    \middle,$9
    nop
    nop
    mfc0    \last,$9
    .endm

    .macro puc_save offset,first,middle,last
    sw      \first,\offset($a0)
    sw      \middle,\offset+4($a0)
    sw      \last,\offset+8($a0)
    .endm

    .macro puc_sample
    mfc0    $t0,$9
    lw      $t7,24($s0)
    mfc0    $t1,$9
    lw      $t8,8($s1)
    mfc0    $t2,$9
    .endm

/* a0 is the fixed cached trace, a1 adds a dwell after the first possible
   store phase, a2 gives the phase in Count and enables SW in bit zero,
   and a3 gives the dependent read age (zero for write-only). */
puc_image:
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
    sd      $fp,72($sp)
    move    $s7,$a1
    move    $fp,$a2
    move    $s6,$a3
    li      $t0,PUC_CODE
    addiu   $t1,$t0,puc_end-puc_image
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    move    $t0,$a0
    addiu   $t1,$a0,PUC_TRACE_BYTES
1:  lw      $t2,0($t0)
    addiu   $t0,$t0,16
    bne     $t0,$t1,1b
     nop
    lui     $s0,0xa480
    lui     $s1,0xa430
    li      $s2,0xbfc007c0
    lw      $t0,24($s0)
    lw      $t1,8($s1)
    sw      $t0,PUC_PRE_STATUS($a0)
    sw      $t1,PUC_PRE_MI($a0)
    /* The owner test can leave SI's sticky DMA error set. C checks
       that it survives the visit, independently of busy and IRQ. */
    andi    $t0,$t0,0x1003
    andi    $t1,$t1,2
    or      $t0,$t0,$t1
    bnez    $t0,.Lbad
     mfc0   $t3,$9
1:  mfc0    $t0,$9
    subu    $t0,$t0,$t3
    sltiu   $t0,$t0,PWC_REST
    bnez    $t0,1b
     nop

    /* Give the settled SW and its retirement a quiet refresh phase.
       The early arms keep their existing predecessor schedule. Take
       the BANK bracket before the PIF guard supplies serial phase. */
    xori    $t0,$s7,PUC_SETTLED
    bnez    $t0,.Lguard
     nop
    lui     $t3,0xa470
    mfc0    $t4,$9
    mfc0    $t5,$9
    lw      $t6,16($t3)
.Lbank:
    mfc0    $t0,$9
    lw      $t1,16($t3)
    mfc0    $t2,$9
    xor     $t7,$t1,$t6
    srl     $t7,$t7,16
    andi    $t7,$t7,1
    bnez    $t7,.Lbank_found
     nop
    subu    $t7,$t2,$t4
    sltiu   $t7,$t7,16384
    bnez    $t7,.Lbank
     move   $t5,$t0
    b       .Lbad
     nop
.Lbank_found:
    sw      $t5,PUC_BANK_LO($a0)
    sw      $t2,PUC_BANK_HI($a0)
    sw      $t1,PUC_BANK_WORD($a0)
    addiu   $t2,$t2,650
.Lbank_delay:
    mfc0    $t0,$9
    subu    $t0,$t0,$t2
    bltz    $t0,.Lbank_delay
     nop
.Lguard:
    /* PWC1's quiet guard LW/use sets the serial origin and Count
       half (VR4300 UM §§6.3.3 and 12.5.4). */
    lw      $t3,8($s2)
    or      $t3,$t3,$zero
    puc_taps $s3,$t1,$t2
    puc_save PUC_REF,$s3,$t1,$t2
    sw      $t3,PUC_REF_VALUE($a0)
    subu    $s4,$t1,$s3
    addiu   $s4,$s4,-1
    addiu   $v0,$s3,PWC_UPLOAD_AT
    move    $v1,$s4
    li      $t3,0x1fc007c0
    bal     .Lgate
     nop
    puc_taps $s5,$t1,$t2
    sw      $t3,16($s0)
    puc_save PUC_UPLOAD,$s5,$t1,$t2
    move    $a1,$s5
    bal     .Ledges
     addiu  $a2,$a0,PUC_UPLOAD_EDGES

    mfc0    $t0,$9
    sw      $zero,24($s0)
    sync
    lw      $t1,24($s0)
    lw      $t2,8($s1)
    mfc0    $t3,$9
    sw      $t0,PUC_ACK($a0)
    sw      $t3,PUC_ACK+4($a0)
    sw      $t1,PUC_ACK+8($a0)
    sw      $t2,PUC_ACK+12($a0)
    andi    $t1,$t1,0x1003
    andi    $t2,$t2,2
    or      $t1,$t1,$t2
    bnez    $t1,.Lbad
     sync

    /* Round up to the first reachable serial phase after ACK and
       its trace stores. Then add a whole-period dwell. */
    mfc0    $t0,$9
    subu    $t0,$t0,$s3
    ori     $t1,$zero,PUC_EPOCH
    divu    $zero,$t0,$t1
    mfhi    $t1
    subu    $t0,$t0,$t1
    addu    $v0,$s3,$t0
    andi    $t1,$fp,0xfffe
    addu    $v0,$v0,$t1
    mfc0    $t1,$9
    addiu   $t1,$t1,24
1:  subu    $t2,$v0,$t1
    bgez    $t2,2f
     nop
    b       1b
     addiu  $v0,$v0,PUC_EPOCH
2:  addu    $v0,$v0,$s7
    move    $v1,$s4
    andi    $t3,$fp,1
    li      $s7,SI_POSTED_TAG
    bal     .Lgate
     nop
    puc_taps $t4,$t5,$t6
    bnel    $t3,$zero,1f
puc_store:
     sw     $s7,4($s2)
1:  puc_taps $t7,$t8,$t9
    beqz    $s6,.Lwrite_only
     nop

    /* The read arm issues no MMIO or trace stores after its SW and
       before the dependent-use close. The no-store arm annuls the SW. */
    addu    $v0,$t4,$s6
    subu    $v1,$t5,$t4
    bal     .Lgate
     addiu  $v1,$v1,-1
    puc_taps $a1,$a2,$a3
puc_read:
    lw      $s6,4($s2)
    or      $s6,$s6,$zero
    puc_taps $s3,$s4,$s5
    puc_save PUC_READ_OPEN,$a1,$a2,$a3
    puc_save PUC_READ_CLOSE,$s3,$s4,$s5
    sw      $s6,PUC_READ_VALUE($a0)
    puc_save PUC_OPEN,$t4,$t5,$t6
    puc_save PUC_CLOSE,$t7,$t8,$t9
    b       .Lpost
     nop
.Lwrite_only:
    puc_save PUC_OPEN,$t4,$t5,$t6
    puc_save PUC_CLOSE,$t7,$t8,$t9
    move    $a1,$t4
    bal     .Ledges
     addiu  $a2,$a0,PUC_STORE_EDGES
.Lpost:
    lw      $t0,24($s0)
    lw      $t1,8($s1)
    sw      $t0,PUC_POST_STATUS($a0)
    sw      $t1,PUC_POST_MI($a0)
    b       .Lreturn
     move   $v0,$zero

/* Independently bracket both endpoints. Stores to the report occur
   after the final observation. The caller provides the offer Count. */
.Ledges:
    move    $t3,$a1
    move    $t4,$a1
    move    $t5,$zero
    move    $t6,$zero
    puc_sample
    move    $k0,$t7
    b       .Lclass
     move   $k1,$t8
.Lpoll:
    puc_sample
.Lclass:
    bnez    $t5,2f
     andi   $t9,$t7,3
    beqz    $t9,1f
     nop
    b       2f
     move   $t3,$t0
1:  move    $t5,$t1
2:  bnez    $t6,4f
     andi   $t9,$t8,2
    bnez    $t9,3f
     nop
    b       4f
     move   $t4,$t1
3:  move    $t6,$t2
4:  beqz    $t5,5f
     nop
    bnez    $t6,6f
     nop
5:  subu    $t9,$t2,$a1
    sltiu   $t9,$t9,8192
    bnez    $t9,.Lpoll
     nop
    b       .Lbad
     nop
6:  sw      $t3,0($a2)
    sw      $t5,4($a2)
    sw      $t4,8($a2)
    sw      $t6,12($a2)
    sw      $k0,16($a2)
    sw      $k1,20($a2)
    sw      $t7,24($a2)
    jr      $ra
     sw     $t8,28($a2)

.Lgate:
    si_gate_count .Lbad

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
    ld      $fp,72($sp)
    jr      $ra
     addiu  $sp,$sp,80
    .balign 32
puc_end:
    .set pop
