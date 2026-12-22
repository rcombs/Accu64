#include "cop1_cross_bank_layout.h"

    .set push
    .set noreorder
    .set nomacro
    .section .rodata.accu64.after_scopes.final.114.cop1_cross_bank,"a",@progbits

    .macro tag base,offset,output
    cache   0x05,\offset(\base)
    nop
    nop
    mfc0    $t0,$28
    sw      $t0,\output($a3)
    .endm

    .macro tags output
    tag     $a0,0,\output+0
    tag     $a1,0,\output+4
    tag     $a0,32,\output+8
    tag     $a0,48,\output+12
    .endm

    .balign 32
    .globl clx_image, clx_open, clx_body, clx_close, clx_end
clx_image:
    or      $v1,$ra,$zero
    bal     1f
     nop
1:  addiu   $t0,$ra,clx_image-1b
    addiu   $t1,$t0,CLX_CODE_BYTES
2:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,2b
     nop
    lw      $t0,0($a0)
    lw      $t0,0($a1)
    lw      $t0,32($a0)
    lw      $t0,48($a0)
    andi    $t0,$a2,CLX_COLD
    beqz    $t0,3f
     andi   $t1,$a2,CLX_COLD-1
    cache   0x11,0($a1)
3:  sync
    mfc0    $t0,$28
    mfc0    $t2,$29
    sw      $t0,CLX_SAVED_TAG($a3)
    sw      $t2,CLX_SAVED_TAG+4($a3)
    tags    CLX_PRE
    lui     $t0,0x3eaa
    or      $t2,$t0,$zero
    mtc1    $t0,$f8
    mtc1    $t0,$f10
    mtc1    $t0,$f12
    ctc1    $zero,$31
    or      $v0,$zero,$zero

    .org clx_image + CLX_BODY_OFFSET - 40
clx_open:
    mfc0    $t3,$9
    nop
    nop
    mfc0    $t4,$9
    nop
    nop
    nop
    nop
    mfc0    $t5,$9
    nop
clx_body:
    .rept CLX_SLOTS
    nop
    .endr
    addiu   $t1,$t1,-1
    bnez    $t1,clx_body
     nop
clx_close:
    mfc0    $t6,$9
    nop
    nop
    mfc0    $t7,$9
    nop
    nop
    mfc0    $t8,$9
    nop
    sync
    mfc0    $t9,$9
    sw      $t3,CLX_STAMP+0($a3)
    sw      $t4,CLX_STAMP+4($a3)
    sw      $t5,CLX_STAMP+8($a3)
    sw      $t6,CLX_STAMP+12($a3)
    sw      $t7,CLX_STAMP+16($a3)
    sw      $t8,CLX_STAMP+20($a3)
    sw      $t9,CLX_ORDERED($a3)
    sw      $t0,CLX_GPR+0($a3)
    sw      $t2,CLX_GPR+4($a3)
    swc1    $f8,CLX_FPR+0($a3)
    swc1    $f10,CLX_FPR+4($a3)
    swc1    $f12,CLX_FPR+8($a3)
    sw      $v0,CLX_ADDITIONS($a3)
    cfc1    $t0,$31
    nop
    nop
    sw      $t0,CLX_FCSR($a3)
    tags    CLX_POST
    lw      $t0,CLX_SAVED_TAG($a3)
    lw      $t2,CLX_SAVED_TAG+4($a3)
    mtc0    $t0,$28
    mtc0    $t2,$29
    jr      $v1
     nop
    .org clx_image + CLX_CODE_BYTES
clx_end:
    .set pop
