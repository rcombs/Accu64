#include "../../tests/cached_word_pair/byte-layout.h"

    .set noreorder
    .equ byte_dependent_offset, BYTE_DEPENDENT_OFFSET
    .text

    .macro pair spaced, first, second
    \first
    .if \spaced
    nop
    \second
    .else
    \second
    nop
    .endif
    nop
    .endm

    /* a0: data base, a1: store value, a2: result, a3: stack-word address. */
    .macro repeated name, spaced, first, second
    .balign 32
    .globl \name
    .ent \name
\name:
    la      $t3,.Lbody\@
    la      $t4,.Lend\@
1:
    cache   0x14,0($t3)
    addiu   $t3,$t3,32
    bne     $t3,$t4,1b
     nop
    .balign 32
.Lbody\@:
    move    $t2,$a1
    move    $v1,$a1
    mfc0    $t0,$9
    .rept 64
    pair    \spaced,"\first","\second"
    .endr
    mfc0    $t1,$9
    sw      $t0,0($a2)
    sw      $t1,4($a2)
    sw      $t2,8($a2)
    jr      $ra
     sw     $v1,12($a2)
    .balign 32
.Lend\@:
    .end \name
    .endm

    .macro warm name, first, second
    repeated \name\()_adjacent,0,"\first","\second"
    repeated \name\()_spaced,1,"\first","\second"
    .endm

    warm lb_same_byte,  "lb $t2,0($a0)", "lb $v1,0($a0)"
    warm lb_same_word,  "lb $t2,0($a0)", "lb $v1,1($a0)"
    warm lb_same_line,  "lb $t2,0($a0)", "lb $v1,5($a0)"
    warm lb_split,      "lb $t2,0($a0)", "lb $v1,33($a0)"
    warm lb_dependent,  "lb $t2,0($a0)", "lb $v1,byte_dependent_offset($t2)"
    warm warm_byte_store, "sb $a1,0($a0)", "lw $v1,0($a3)"

    /* Copied to a single warmed execution address in every arm.
       The first closing stamp precedes the dependent consumer. */
    .section .rodata.byte_code,"a",@progbits
    .macro single name, spaced
    .balign 32
    .globl \name, \name\()_end
\name:
    li      $t7,BYTE_CODE
    cache   0x14,32($t7)
    cache   0x14,64($t7)
    cache   0x14,96($t7)
    cache   0x14,128($t7)
    .balign 32
    mfc0    $t0,$9
    nop
    nop
    mfc0    $t1,$9
    nop
    nop
    nop
    nop
    mfc0    $t2,$9
    pair    \spaced,"sb $a1,0($a0)","lw $v1,0($a3)"
    mfc0    $t3,$9
    xor     $t6,$a1,$v1
    nop
    mfc0    $t4,$9
    nop
    nop
    mfc0    $t5,$9
    sw      $t0,0($a2)
    sw      $t1,4($a2)
    sw      $t2,8($a2)
    sw      $t3,12($a2)
    sw      $t4,16($a2)
    sw      $t5,20($a2)
    sw      $v1,24($a2)
    jr      $ra
     sw     $t6,28($a2)
\name\()_end:
    .endm

    single single_byte_adjacent, 0
    single single_byte_spaced, 1
