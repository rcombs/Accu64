#include "rdp_no_z_contention_layout.h"

    .set noreorder
    .set noat
    .set mips3
    .section .text.accu64.after_scopes.final.57.no_z_contention_poll,"ax",@progbits

    /* Copy every image to the same address. The three treatments have
       the same PCs and instruction slots, including the dependency. */
    .macro observer name, operation, empty=0
    .balign 32
    .globl \name
    .ent \name
\name:
    addiu   $sp,$sp,-80
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)
    sd      $s6,48($sp)
    sd      $s7,56($sp)
    sd      $fp,64($sp)
    sd      $gp,72($sp)
    move    $s0,$a0
    li      $t0,RASTER_CODE
    addiu   $t1,$t0,NZ_CODE_BYTES
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    sync

    lw      $s1,NZ_FROM($s0)
    lw      $s2,NZ_END($s0)
    lui     $s3,0xa440
    lui     $s4,0xa410
    lw      $s5,NZ_ENDPOINT($s0)
    lw      $s6,NZ_ARGUMENT($s0)
    lw      $s7,NZ_PERIOD($s0)
    lw      $a2,NZ_MATCH($s0)
    lw      $a3,NZ_MASK($s0)
    lw      $t6,NZ_PHASE($s0)
    addiu   $t7,$t6,-2
    li      $t8,2200000
    mfc0    $t9,$9
    move    $fp,$t9
    lw      $t0,16($s3)
2:  mfc0    $t1,$9
    lw      $t2,16($s3)
    mfc0    $t3,$9
    andi    $t4,$t0,0x3fe
    xor     $t4,$t4,$t7
    andi    $t5,$t2,0x3fe
    xor     $t5,$t5,$t6
    or      $t4,$t4,$t5
    beqz    $t4,3f
     subu   $t4,$t3,$fp
    move    $t0,$t2
    sltu    $t4,$t4,$t8
    bnez    $t4,2b
     move   $t9,$t1
    b       .Lreturn\@
     nop
3:  sw      $t0,NZ_PREVIOUS($s0)
    sw      $t2,NZ_BEAM($s0)
    sw      $t9,NZ_EDGE_LO($s0)
    sw      $t3,NZ_EDGE_HI($s0)
    addiu   $fp,$t3,NZ_OFFER_AGE
    sw      $s1,0($s4)
    sync
4:  mfc0    $t0,$9
    subu    $t0,$t0,$fp
    bltz    $t0,4b
     nop
    mfc0    $a0,$9
    sw      $s2,4($s4)
    sync
    mfc0    $a1,$9

    move    $s1,$a2
    move    $s2,$a3
    addiu   $fp,$a1,NZ_FIRST_AGE
    move    $v0,$zero                 /* Samples */
    move    $v1,$a0                   /* Last negative endpoint opening */
    move    $t4,$zero                 /* Last negative endpoint value */
    move    $t7,$zero                 /* OR of stimulus replies */
    li      $t8,-1                    /* AND of stimulus replies */
    move    $gp,$zero                 /* Worst slot lateness */
5:  mfc0    $t0,$9
    subu    $t9,$t0,$fp
    bltz    $t9,5b
     nop
    mfc0    $t0,$9
    .ifc \operation,or
    or      $t2,$s6,$zero
    .else
    \operation $t2,0($s6)
    .endif
    or      $t2,$t2,$zero             /* Same dependent use in each arm */
    mfc0    $t3,$9
    .if \empty
    addiu   $t5,$v0,1                /* End an empty visit after a fixed number of slots */
    .else
    lw      $t5,0($s5)               /* Only CURRENT or raw MI in a visit */
    .endif
    mfc0    $t6,$9
    subu    $t9,$t0,$fp
    sltu    $t1,$gp,$t9
    beqz    $t1,7f
     nop
    move    $gp,$t9
7:  bnez    $v0,8f
     nop
    move    $a2,$t0
    move    $a3,$t3
8:
    addiu   $v0,$v0,1
    or      $t7,$t7,$t2
    and     $t8,$t8,$t2
    and     $t9,$t5,$s2
    beq     $t9,$s1,6f
     addu   $fp,$fp,$s7
    move    $v1,$t3
    move    $t4,$t5
    li      $t9,NZ_LIMIT
    subu    $t1,$fp,$a1
    sltu    $t1,$t1,$t9
    bnez    $t1,5b
     nop
    move    $t6,$zero                /* No positive endpoint sample */
6:  lw      $t9,16($s3)
    sw      $a0,NZ_OFFER_LO($s0)
    sw      $a1,NZ_OFFER_HI($s0)
    sw      $v0,NZ_POLLS($s0)
    sw      $a2,NZ_FIRST_LO($s0)
    sw      $a3,NZ_FIRST_HI($s0)
    sw      $t0,NZ_LAST_LO($s0)
    sw      $t3,NZ_LAST_HI($s0)
    sw      $t7,NZ_DATA_OR($s0)
    sw      $t8,NZ_DATA_AND($s0)
    sw      $v1,NZ_EVENT_LO($s0)
    sw      $t6,NZ_EVENT_HI($s0)
    sw      $t5,NZ_EVENT_RAW($s0)
    sw      $t4,NZ_PREVIOUS_RAW($s0)
    sw      $t9,NZ_END_BEAM($s0)
    sw      $gp,NZ_LATE($s0)
    sw      $t2,NZ_LAST_VALUE($s0)
.Lreturn\@:
    ld      $gp,72($sp)
    ld      $fp,64($sp)
    ld      $s7,56($sp)
    ld      $s6,48($sp)
    ld      $s5,40($sp)
    ld      $s4,32($sp)
    ld      $s3,24($sp)
    ld      $s2,16($sp)
    ld      $s1,8($sp)
    ld      $s0,0($sp)
    jr      $ra
     addiu  $sp,$sp,80
    .org \name + NZ_CODE_BYTES
    .end \name
    .endm

    observer accu_no_z_sham,or
    observer accu_no_z_word,lw
    observer accu_no_z_half,lhu

    observer accu_no_z_empty_sham,or,1
    observer accu_no_z_empty_word,lw,1
    observer accu_no_z_empty_half,lhu,1
