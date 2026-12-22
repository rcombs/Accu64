#include "rdp_sparse_writer_layout.h"

    .set push
    .set noreorder
    .set noat
    .section .rodata.accu64.after_scopes.final.82.rdp_sparse_writer_image,"a",@progbits
    .balign 16
    .globl accu_sparse_writer_program, accu_sparse_writer_end
accu_sparse_writer_program:
    lw      $1,SPARSE_RSP_COUNT($zero)
    addiu   $2,$zero,SPARSE_RSP_DESC
    or      $3,$zero,$zero
.Ldescriptor:
    lw      $5,0($2)                  /* RDRAM address */
    lw      $6,4($2)                  /* One row, length minus one */
    lw      $7,8($2)                  /* Zero for write, one for read */
    lw      $8,12($2)                 /* Register-only pacing */
    addiu   $8,$8,-1
.Ldelay:
    .rept 8
    nop
    .endr
    bnez    $8,.Ldelay
     addiu  $8,$8,-1
    mtc0    $5,$1
    bnez    $7,.Lread
     addiu  $9,$zero,SPARSE_RSP_READ
    addiu   $9,$zero,SPARSE_RSP_WRITE
    mtc0    $9,$0
    b       .Lbusy
     mtc0   $6,$3
.Lread:
    mtc0    $9,$0
    mtc0    $6,$2
.Lbusy:
    mfc0    $10,$6
    bnez    $10,.Lbusy
     nop
    addiu   $3,$3,1
    sw      $3,SPARSE_RSP_DONE($zero)
    bne     $3,$1,.Ldescriptor
     addiu  $2,$2,16
    break   0
accu_sparse_writer_end:
    .set pop
