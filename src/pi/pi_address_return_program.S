#include "pi_address_return_layout.h"
#include "cpu/count_phase_gate.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata.pi_address_return_image,"a",@progbits
    .macro par_worker image,end,body,offer,ack,extra=0
    .balign 32
    .globl \image, \end, \body, \offer, \ack

\image:
    addiu   $sp,$sp,-64
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)
    sd      $s6,48($sp)
    sd      $s7,56($sp)
    move    $s0,$a0
    li      $t0,PAR_CODE
    addiu   $t1,$t0,\end-\image
.Lwarm\@:
    cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,.Lwarm\@
     nop

    lui     $t0,0xa460
    lui     $t1,0xa430
    li      $t2,PAR_DMA
    lw      $t3,PAR_SOURCE($s0)
    lw      $a2,PAR_AGE($s0)
    lw      $a1,PAR_TARGET($s0)
    lw      $a3,PAR_PHASE($s0)
    sw      $t2,0($t0)
    sw      $t3,4($t0)
    ori     $t4,$zero,PAR_BYTES-1
    b       .Lrefresh\@
     sync
\offer:
    sw      $t4,12($t0)
    mfc0    $s2,$9
    ori     $t4,$zero,PAR_LIMIT
    addu    $t4,$t4,$s2
    move    $s3,$s2
.Lpoll\@:
    mfc0    $t5,$9
    lw      $s7,8($t1)
    mfc0    $s4,$9
    andi    $t6,$s7,0x10
    bnez    $t6,.Lraw\@
     subu   $t7,$s4,$t4
    bltz    $t7,.Lpoll\@
     move   $s3,$t5
    b       .Lexit\@
     ori    $v0,$zero,1
.Lraw\@:
    ori     $t1,$zero,2
    mfc0    $s5,$9
\ack:
    sw      $t1,16($t0)
    mfc0    $s6,$9
    sync
    addu    $a2,$a2,$s6
.Lage\@:
    mfc0    $t5,$9
    subu    $t5,$t5,$a2
    bltz    $t5,.Lage\@
     nop

    /* Setup stays in registers from ACK until after the closing triplet.
       The common phase gate positions the last opening Count read. */
    li      $t9,PAR_CODE
    addiu   $t9,$t9,.Lrunway\@-\image+20
    ori     $v0,$zero,PAR_SEED
    ori     $v1,$zero,PAR_SEED
    ori     $t2,$zero,PAR_SEED
    ori     $t1,$zero,PAR_XOR
    accu_count_phase_jump $a0

.Lrunway\@:
    .rept 5
    nop
    .endr
    b       .Lopen\@
     nop

    .org \image+PAR_OPEN
.Lopen\@:
    /* VR4300 User's Manual §§4.6.5, 6.3.3 and Ch. 12.
       Timestamp the immediate consumer and matched independent paths
       with 3/5 and 3/3 CPU clock spacing to recover both Count halves. */
    mfc0    $t3,$9
    nop
    nop
    mfc0    $t4,$9
    nop
    nop
    nop
    nop
    mfc0    $t5,$9
\body:
    nop                         /* PDT1 DRAM_ADDR, or empty. */
    nop                         /* PDT1 CART_ADDR, or empty. */
    nop                         /* PI register, MI_INTR, or empty. */
    .rept \extra
    nop
    .endr
    xor     $t6,$zero,$t1        /* Patched to consume t2 immediately in PAR1. */
    mfc0    $t7,$9
    nop
    nop
    mfc0    $t8,$9
    nop
    nop
    mfc0    $t9,$9
    sw      $t3,PAR_STAMPS($s0)
    sw      $t4,PAR_STAMPS+4($s0)
    sw      $t5,PAR_STAMPS+8($s0)
    sw      $t7,PAR_STAMPS+12($s0)
    sw      $t8,PAR_STAMPS+16($s0)
    sw      $t9,PAR_STAMPS+20($s0)
    sw      $s1,PAR_OFFER($s0)
    sw      $s2,PAR_OFFER+4($s0)
    sw      $s3,PAR_RAW($s0)
    sw      $s4,PAR_RAW+4($s0)
    sw      $s5,PAR_ACK($s0)
    sw      $s6,PAR_ACK+4($s0)
    sw      $v0,PAR_VALUE($s0)
    sw      $v1,PAR_VALUE+4($s0)
    sw      $t2,PAR_VALUE+8($s0)
    sw      $t6,PAR_USED($s0)
    sw      $s7,PAR_RAW_MI($s0)
    move    $v0,$zero
.Lexit\@:
    ld      $s0,0($sp)
    ld      $s1,8($sp)
    ld      $s2,16($sp)
    ld      $s3,24($sp)
    ld      $s4,32($sp)
    ld      $s5,40($sp)
    ld      $s6,48($sp)
    ld      $s7,56($sp)
    jr      $ra
     addiu  $sp,$sp,64

/* Anchor the offer before PI has any live traffic. The offer, ACK and
   read body keep their original PCs. No RI reads occur in the DMA or
   CPU response interval. */
.Lrefresh\@:
    lui     $t5,0xa470
    lw      $t6,16($t5)
    mfc0    $t9,$9
    lui     $a0,1
.Lrefresh_poll\@:
    lw      $t7,16($t5)
    xor     $t8,$t7,$t6
    beq     $t8,$a0,.Lrefresh_edge\@
     mfc0   $t8,$9
    subu    $t6,$t8,$t9
    sltiu   $t6,$t6,PAR_RI_LIMIT
    bnez    $t6,.Lrefresh_poll\@
     move   $t6,$t7
    b       .Lexit\@
     ori    $v0,$zero,1
.Lrefresh_edge\@:
    lw      $a0,PAR_STAMPS($s0)   /* Cohort origin, before the ACK gate. */
    sw      $t8,PAR_RI_EDGE($s0)
    sw      $t7,PAR_RI_PHASE($s0)
    addiu   $t9,$t8,PAR_RI_AGE
.Lrefresh_wait\@:
    mfc0    $t8,$9
    subu    $t8,$t8,$t9
    bltz    $t8,.Lrefresh_wait\@
     nop
    sync
    b       \offer
     mfc0   $s1,$9
    .balign 32,0
\end:
    .endm

    par_worker par_image,par_end,par_body,par_offer,par_ack
    par_worker prp_image,prp_end,prp_body,prp_offer,prp_ack,2
#include "pi_posted_store_program.inc"
#include "pi_posted_read_program.inc"
    .set pop
