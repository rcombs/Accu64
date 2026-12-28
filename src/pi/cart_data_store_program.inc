#include "cart_data_store_layout.h"
#include "rdram/sru_refresh_poll.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata.cart_data_store,"a",@progbits
    .balign 32
    .globl cds_runner,cds_runner_end
cds_runner:
    addiu   $sp,$sp,-48
    sd      $ra,0($sp)
    sd      $s0,8($sp)
    sd      $s1,16($sp)
    sd      $s2,24($sp)
    sd      $s3,32($sp)
    sd      $s4,40($sp)
    move    $s0,$a0
    lw      $a1,CDS_ENTRY($s0)
    lw      $s1,CDS_SOURCE($s0)
    lw      $a2,CDS_ORIGIN($s0)
    lw      $a3,CDS_PHASE($s0)
    li      $a0,CPW_IMEM
    li      $t0,CDS_CODE
    addiu   $t1,$t0,cds_runner_end-cds_runner
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    sync
    sru_refresh_poll
    beqz    $v1,.Lcds_unwind
     move   $s2,$v0
    move    $s3,$t7
    lw      $s4,16($t9)
    addiu   $t2,$s3,CDS_AGE
    li      $v1,CDS_WORD
    move    $v0,$zero
2:  mfc0    $t0,$9
    subu    $t0,$t0,$t2
    bltz    $t0,2b
     nop
    lui     $t9,CDS_CODE>>16
    ori     $t9,$t9,(CDS_CODE & 0xffff)+(.Lcds_gate-cds_runner)+20
    accu_count_phase_jump $a2
.Lcds_gate:
    .space 20,0
    b       .Lcds_open
     ori    $a3,$zero,2             /* Trip count for the taken-loop body. */
    .balign 32
.Lcds_open:
    mfc0    $t0,$9
    nop
    nop
    mfc0    $t1,$9
    nop
    nop
    nop
    nop
    mfc0    $t3,$9
    jalr    $a1
     nop
    mfc0    $t7,$9
    nop
    nop
    mfc0    $t8,$9
    nop
    nop
    mfc0    $t9,$9
    lui     $t2,0xa470
    lw      $t2,16($t2)
    or      $t2,$t2,$zero
    mfc0    $a2,$9
    sw      $t0,CDS_STAMPS+0($s0)
    sw      $t1,CDS_STAMPS+4($s0)
    sw      $t3,CDS_STAMPS+8($s0)
    sw      $t7,CDS_STAMPS+12($s0)
    sw      $t8,CDS_STAMPS+16($s0)
    sw      $t9,CDS_STAMPS+20($s0)
    sw      $t4,CDS_TAPS+0($s0)
    sw      $t5,CDS_TAPS+4($s0)
    sw      $t6,CDS_TAPS+8($s0)
    sw      $s2,CDS_EDGE+0($s0)
    sw      $s3,CDS_EDGE+4($s0)
    sw      $s4,CDS_RI+0($s0)
    sw      $t2,CDS_RI+4($s0)
    sw      $a2,CDS_AFTER($s0)
    sw      $v0,CDS_VALUE($s0)
    sw      $a3,CDS_TAG($s0)
.Lcds_unwind:
    ld      $ra,0($sp)
    ld      $s0,8($sp)
    ld      $s1,16($sp)
    ld      $s2,24($sp)
    ld      $s3,32($sp)
    ld      $s4,40($sp)
    jr      $ra
     addiu  $sp,$sp,48
    .balign 32
cds_runner_end:

    /* The ALU substitute writes the same destination with a distinctive
       zero value. The independent SW always stores the known ROM word.
       VR4300 UM §4.3 defines the load-to-consumer interlock. */
    .macro cds_pair gap,load,store,depend,offset
    .if \load
    lw      $t2,0($s1)
    .else
    or      $t2,$zero,$zero
    .endif
    .if \gap
    nop
    .endif
    .if \store && \depend
    sw      $t2,\offset($a0)
    .elseif \store
    sw      $v1,\offset($a0)
    .else
    nop
    .endif
    .if !\gap
    nop
    .endif
    .endm

    .macro cds_group gap,load,store,depend,offset
    cds_pair \gap,\load,\store,\depend,\offset
    addu    $v0,$v0,$t2
    .endm

    .macro cds_copy gap,load,store,depend,slot,loop
.Lcds_copy\@:
    mfc0    $t4,$9
    .if \loop
.Lcds_loop\@:
    mfc0    $t5,$9
    cds_pair 0,\load,\store,0,8
    addiu   $a3,$a3,-1
    bnez    $a3,.Lcds_loop\@
     addu   $v0,$v0,$t2
    .else
    cds_group \gap,\load,\store,\depend,0
    cds_group \gap,\load,\store,\depend,4
    .org .Lcds_copy\@+CDS_SHORT
    mfc0    $t5,$9
    cds_group \gap,\load,\store,\depend,8
    .endif
    mfc0    $t6,$9
    jr      $ra
     ori    $a3,$zero,CDS_MARKER+\slot
    .org .Lcds_copy\@+CDS_WARM
    jr      $ra
     nop
    .org .Lcds_copy\@+CDS_COPY
    .endm

    .macro cds_variant gap,load,store,depend,slot,loop=0
.Lcds_variant\@:
    /* As in FST1, copies separated by an odd multiple of sixteen
       supply a 512-byte entry for any overlay pack position. A 4 KiB
       stride keeps the selected IP and its virtual alias offsets fixed. */
    .rept CDS_COPIES
    cds_copy \gap,\load,\store,\depend,\slot,\loop
    .endr
    .org .Lcds_variant\@+CDS_MAP_PAGE
    .endm

    .globl cds_blocks,cds_blocks_end,cds_words,cds_words_end
    .balign 16
cds_blocks:
    cds_variant 0,0,0,0,0
    cds_variant 0,1,0,0,1
    cds_variant 0,0,1,0,2
    cds_variant 0,1,1,0,3
    cds_variant 0,1,1,1,4
    cds_variant 1,0,0,0,5
    cds_variant 1,1,0,0,6
    cds_variant 1,0,1,0,7
    cds_variant 1,1,1,0,8
    cds_variant 1,1,1,1,9
    cds_variant 0,0,0,0,10,1
    cds_variant 0,1,0,0,11,1
    cds_variant 0,0,1,0,12,1
    cds_variant 0,1,1,0,13,1
cds_blocks_end:
    .balign 16
cds_words:
    .rept (2 * CDS_PAGE) / 16
    .word 0x71a32db5,CDS_WORD,0x24c976fe,0xc549ab18
    .endr
cds_words_end:
    .set pop
