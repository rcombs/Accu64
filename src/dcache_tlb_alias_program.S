#include "dcache_tlb_alias_layout.h"

    .set push
    .set noreorder
    .set noat
    .section .rodata.dcache_tlb_alias_image,"a",@progbits
    .balign 32

    .macro read_tag address, offset
    cache   0x05,0(\address)
    nop
    nop
    nop
    mfc0    $t3,$28
    nop
    sw      $t3,\offset($a0)
    .endm

    .macro tags offset
    read_tag $t0,\offset
    read_tag $t1,\offset+4
    .endm

    .macro sample address, offset
    mfc0    $t2,$9
    lbu     $t3,0(\address)
    xor     $t3,$t3,$zero
    mfc0    $t4,$9
    sw      $t2,\offset($a0)
    sw      $t4,\offset+4($a0)
    sw      $t3,\offset+8($a0)
    .endm

    .macro line address, offset
    lw      $t2,0(\address)
    lw      $t3,4(\address)
    lw      $t4,8(\address)
    lw      $t5,12(\address)
    sw      $t2,\offset($a0)
    sw      $t3,\offset+4($a0)
    sw      $t4,\offset+8($a0)
    sw      $t5,\offset+12($a0)
    .endm

    .globl accu_alias_image
accu_alias_image:
    /* a0 is the disjoint sampler record and a1 is the image's current PC.
       This leaf has no stack accesses and uses only caller-save registers. */
    addiu   $t2,$a1,ALIAS_CODE_BYTES
1:
    cache   0x14,0($a1)
    addiu   $a1,$a1,32
    bne     $a1,$t2,1b
     nop

    lw      $a1,ALIAS_FIRST($a0)
    lw      $a2,ALIAS_PEER($a0)
    lw      $a3,ALIAS_BACKING($a0)
    lw      $v1,ALIAS_GUARD($a0)
    lw      $t8,ALIAS_MODE($a0)
    sw      $sp,ALIAS_STACK($a0)
    lui     $t9,0x2000
    xor     $t0,$a3,$t9
    xor     $t1,$v1,$t9
    cache   0x01,0($t0)
    cache   0x01,0($t1)
    sync
    tags    ALIAS_EMPTY
    sample  $a1,ALIAS_COLD
    sample  $a1,ALIAS_WARM

    addiu   $t2,$zero,ALIAS_DIRTY_PRIMED
    bne     $t8,$t2,2f
     nop
    lbu     $t3,0($a2)
2:
    beqz    $t8,3f
     addiu  $t2,$zero,ALIAS_DIRTY_BYTE
    sb      $t2,0($a1)
3:
    tags    ALIAS_BEFORE_LOAD
    sample  $a2,ALIAS_DEMAND
    tags    ALIAS_AFTER_LOAD

    /* Keep the uncached observations after the final timed load. */
    line    $a3,ALIAS_RAM_BEFORE
    line    $v1,ALIAS_RAM_BEFORE+16
    cache   0x19,0($a1)
    sync
    tags    ALIAS_AFTER_WB
    line    $a3,ALIAS_RAM_AFTER
    line    $v1,ALIAS_RAM_AFTER+16
    lbu     $t3,0($a2)
    sw      $t3,ALIAS_PEER_AFTER($a0)

    /* Drop both experiment lines without issuing another writeback. */
    mtc0    $zero,$28
    mtc0    $zero,$29
    nop
    nop
    nop
    cache   0x09,0($t0)
    cache   0x09,0($t1)
    tags    ALIAS_CLEANUP_TAGS
    jr      $ra
     nop

    .org accu_alias_image + ALIAS_CODE_BYTES,0
    .set pop
