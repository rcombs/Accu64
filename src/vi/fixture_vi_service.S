#include "vi_service_layout.h"

    .set noreorder
    .set noat
    .set mips3
    .section .rodata.accu64.after_scopes.final.3.vi_service,"a",@progbits
    .balign 32
    .globl accu_vi_service_code, accu_vi_service_code_end, accu_vi_service_first_lw

    /* Only register operations run between the edge poll and the last
       Count tap. Each fixed deadline still gets an actual issue stamp. */
    .macro tap opening, closing, sham, first=0
.Lwait\@:
    mfc0    $v0,$9
    subu    $v0,$v0,$a3
    bltz    $v0,.Lwait\@
     nop
    mfc0    \opening,$9
    .if \sham
    or      $a0,$a0,$zero
    .else
    .if \first
accu_vi_service_first_lw:
    .endif
    lw      $a0,0($a0)
    .endif
    addu    $a0,$a0,$zero
    mfc0    \closing,$9
    addiu   $a3,$a3,VI_SERVICE_PERIOD
    .endm

    .macro train sham
    tap $8,$9,\sham,1
    beqz    $a2,.Lsave_first
     nop
    tap $10,$11,\sham
    tap $12,$13,\sham
    tap $14,$15,\sham
    tap $16,$17,\sham
    tap $18,$19,\sham
    tap $20,$21,\sham
    tap $22,$23,\sham
    b       .Lsave_train
     nop
    .endm

/* a0: self-pointing KSEG1 word. a1: fixed cached plan and result slot.
   a2: 0 for one load, 1 for a paced train, 2 for the register train. */
accu_vi_service_code:
    addiu   $sp,$sp,-72
    sd      $ra,64($sp)
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)
    sd      $s6,48($sp)
    sd      $s7,56($sp)

    bal     1f
     lw     $a3,VI_SERVICE_AGE($a1)
1:  move    $v1,$ra
    ld      $ra,64($sp)
    addiu   $t0,$v1,.Ledge-1b
    addiu   $t1,$v1,accu_vi_service_code_end-1b
2:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,2b
     nop
    sync
    b       .Ledge
     nop

    .balign 32
.Ledge:
    mfc0    $t0,$9
    move    $24,$t0
    li      $t1,250000
.Lpoll:
    mfc0    $t2,$9
    mfc0    $v0,$13
    andi    $v0,$v0,0x400
    bnez    $v0,.Lfound
     subu   $v1,$t2,$t0
    sltu    $v1,$v1,$t1
    bnez    $v1,.Lpoll
     move   $24,$t2
    b       .Lreturn
     li     $v0,1
.Lfound:
    mfc0    $25,$9
    addu    $a3,$a3,$25
    xori    $v0,$a2,2
    beqz    $v0,.Lsham
     nop

    .balign 32
.Lload:
    train   0

    .balign 32
.Lsham:
    train   1

.Lsave_train:
    sw      $10,VI_SERVICE_CUTS+8($a1)
    sw      $11,VI_SERVICE_CUTS+12($a1)
    sw      $12,VI_SERVICE_CUTS+16($a1)
    sw      $13,VI_SERVICE_CUTS+20($a1)
    sw      $14,VI_SERVICE_CUTS+24($a1)
    sw      $15,VI_SERVICE_CUTS+28($a1)
    sw      $16,VI_SERVICE_CUTS+32($a1)
    sw      $17,VI_SERVICE_CUTS+36($a1)
    sw      $18,VI_SERVICE_CUTS+40($a1)
    sw      $19,VI_SERVICE_CUTS+44($a1)
    sw      $20,VI_SERVICE_CUTS+48($a1)
    sw      $21,VI_SERVICE_CUTS+52($a1)
    sw      $22,VI_SERVICE_CUTS+56($a1)
    sw      $23,VI_SERVICE_CUTS+60($a1)
.Lsave_first:
    sw      $8,VI_SERVICE_CUTS($a1)
    sw      $9,VI_SERVICE_CUTS+4($a1)
    sw      $24,VI_SERVICE_EDGE_LO($a1)
    sw      $25,VI_SERVICE_EDGE_HI($a1)
    sw      $a0,VI_SERVICE_POINTER($a1)
    move    $v0,$zero
.Lreturn:
    ld      $s0,0($sp)
    ld      $s1,8($sp)
    ld      $s2,16($sp)
    ld      $s3,24($sp)
    ld      $s4,32($sp)
    ld      $s5,40($sp)
    ld      $s6,48($sp)
    ld      $s7,56($sp)
    jr      $ra
     addiu  $sp,$sp,72
    .balign 32
accu_vi_service_code_end:
