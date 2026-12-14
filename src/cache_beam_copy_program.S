#include "cache_beam_copy.h"
#include "rdram_fixtures.h"

    .set noreorder
    .set noat
    .section .text.accu64.after_timing.cache_beam_copy_program,"ax",@progbits
    .balign 32
    .globl accu_cache_beam_copy_work, accu_cache_beam_copy_work_end
    .globl accu_cache_beam_copy_words, accu_cache_beam_copy_sham, accu_cache_beam_copy_paced

    .macro save_tag address, memory_offset, output
    cache   0x05,\memory_offset(\address)
    nop
    nop
    nop
    mfc0    $t2,$28
    nop
    sw      $t2,BEAM_COPY_TAGS+\output($s0)
    .endm

    /* The store observer owns preparation, both beam gates and its
       audio witnesses inside the same warmed image. */
    .macro beam_copy_body observe, start, end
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
    move    $s0,$a0
    lw      $s1,BEAM_COPY_SOURCE($s0)
    lw      $s2,BEAM_COPY_DEST($s0)
    lw      $s3,BEAM_COPY_KERNEL($s0)
    .if \observe
    move    $fp,$zero
    .else
    lw      $fp,BEAM_COPY_PCM($s0)
    .endif
    lw      $t5,BEAM_COPY_TIMEOUT($s0)

    /* Warm the caller, all local kernels and the return before the beam gate. */
    bal     .Lbeam_entry\@
     nop
.Lbeam_entry\@:
    addiu   $t0,$ra,\start-.Lbeam_entry\@
    addiu   $t1,$ra,((\end-\start+31)&-32)+\start-.Lbeam_entry\@
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop

    .if \observe
    li      $t4,-32
    and     $t2,$s1,$t4
    li      $t3,BEAM_STORE_OLD_WORD
    bal     .Lseed\@
     nop
    li      $t4,-32
    and     $t2,$s2,$t4
    lui     $t4,0x2000
    xor     $t2,$t2,$t4
    li      $t3,BEAM_STORE_GUARD
    bal     .Lseed\@
     nop
    beqz    $a1,.Lseeded\@
     li     $t4,-32
    and     $t2,$s1,$t4
    lw      $zero,0($t2)
    lw      $zero,16($t2)
.Lseeded\@:
    .endif

    li      $t7,0xdfffffff
    and     $t6,$s2,$t7
    mfc0    $t0,$28
    mfc0    $t1,$29
    save_tag $s1,0,0
    save_tag $s1,16,4
    save_tag $t6,0,8
    save_tag $t6,16,12
    mtc0    $t0,$28
    mtc0    $t1,$29

    .if \observe
    lw      $t9,BEAM_COPY_PCM($s0)
    lui     $a3,0xa440
    lui     $a2,0xa450
    bal     .Lpoll\@
     li     $t7,BEAM_STORE_AUDIO_LINE
    beqz    $v0,8f
     li     $t2,BEAM_COPY_PCM_BYTES
    mfc0    $t0,$9
    beqz    $t9,.Loffer_end\@
     nop
    sw      $t9,0($a2)
    sw      $t2,4($a2)
.Loffer_end\@:
    sync
    mfc0    $t3,$9
    sw      $s4,BEAM_STORE_AUDIO_EDGE($s0)
    sw      $s5,BEAM_STORE_AUDIO_EDGE+4($s0)
    sw      $v1,BEAM_STORE_AUDIO_EDGE+8($s0)
    sw      $t1,BEAM_STORE_AUDIO_EDGE+12($s0)
    sw      $t0,BEAM_STORE_OFFER($s0)
    sw      $t3,BEAM_STORE_OFFER+4($s0)
    bal     .Lsound\@
     addiu  $a0,$s0,BEAM_STORE_BEFORE
    bal     .Lpoll\@
     li     $t7,BEAM_COPY_AUDIO_LINE
    beqz    $v0,8f
     sll    $s7,$v1,16
    or      $s7,$s7,$t1

    /* Issue well beyond the near-edge cold allocation delay. Retain
       the actual beam bracket independently of the store timestamp. */
.Lstore_wait\@:
    mfc0    $t0,$9
    subu    $t0,$t0,$s5
    sltiu   $t0,$t0,BEAM_STORE_DELAY
    bnez    $t0,.Lstore_wait\@
     nop
    mfc0    $t8,$9
    .else
    lui     $a3,0xa440
    mfc0    $t6,$9
    lw      $v1,16($a3)
    move    $s4,$t6
    li      $t7,BEAM_COPY_AUDIO_LINE
2:  mfc0    $t0,$9
    lw      $t1,16($a3)
    andi    $t2,$t1,0x3fe
    bne     $t2,$t7,3f
     andi   $t2,$v1,0x3fe
    addiu   $t3,$t7,-2
    beq     $t2,$t3,4f
     nop
3:  subu    $t2,$t0,$t6
    sltu    $t2,$t2,$t5
    move    $s4,$t0
    bnez    $t2,2b
     move   $v1,$t1
    b       8f
     move   $v0,$zero

4:  sll     $s7,$v1,16
    or      $s7,$s7,$t1
    mfc0    $s5,$9
    .endif
    bal     7f
     nop
    mfc0    $t2,$9
    .if !\observe
    lui     $a2,0xa450
    li      $a3,BEAM_COPY_PCM_BYTES
    mfc0    $t3,$9
    sw      $fp,0($a2)
    sw      $a3,4($a2)
    sync
    mfc0    $t4,$9
    .endif

    /* Export the register observations after the measured operations. */
    srl     $t5,$s7,16
    andi    $t6,$s7,0xffff
    sw      $s4,BEAM_COPY_VALUES($s0)
    sw      $s5,BEAM_COPY_VALUES+4($s0)
    sw      $t5,BEAM_COPY_VALUES+8($s0)
    sw      $t6,BEAM_COPY_VALUES+12($s0)
    sw      $s6,BEAM_COPY_BEFORE($s0)
    sw      $t0,BEAM_COPY_AFTER($s0)
    sw      $t1,BEAM_COPY_LEAVE($s0)
    sw      $t2,BEAM_COPY_RESUME($s0)
    .if \observe
    sw      $t8,BEAM_STORE_OPENING($s0)
    sw      $fp,BEAM_COPY_STORE_STAMP($s0)
    lui     $a3,0xa440
    lui     $a2,0xa450
    bal     .Lsound\@
     addiu  $a0,$s0,BEAM_STORE_AFTER
    .else
    sw      $t3,BEAM_COPY_SUBMIT($s0)
    sw      $t4,BEAM_COPY_SUBMITTED($s0)
    .endif
    b       8f
     li     $v0,1

7:  sw      $s4,0($s1)
    .if \observe
    .globl accu_cache_beam_store_first
accu_cache_beam_store_first:
    nop
    .endif
    sw      $s5,4($s1)
    sw      $v1,8($s1)
    sw      $t1,12($s1)
    .if \observe
    .globl accu_cache_beam_store_group
accu_cache_beam_store_group:
    nop
    .endif
    move    $a0,$s2
    move    $a1,$s1
    move    $t9,$s3
    move    $s3,$ra
    mfc0    $s6,$9
    jalr    $t9
     nop
    mfc0    $t0,$9
    jr      $s3
     mfc0   $t1,$9

8:  ld      $ra,0($sp)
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

    .if \observe
    /* Seed both cache lines through their uncached alias. */
.Lseed\@:
    cache   0x01,0($t2)
    cache   0x01,16($t2)
    sync
    lui     $t4,0x2000
    or      $t2,$t2,$t4
    addiu   $t4,$t2,32
1:  sw      $t3,0($t2)
    addiu   $t2,$t2,4
    bne     $t2,$t4,1b
     addiu  $t3,$t3,1
    jr      $ra
     sync

.Lpoll\@:
    mfc0    $t6,$9
    lw      $v1,16($a3)
    move    $s4,$t6
    addiu   $t4,$t7,-2
2:  mfc0    $t0,$9
    lw      $t1,16($a3)
    andi    $t2,$t1,0x3fe
    bne     $t2,$t7,3f
     andi   $t2,$v1,0x3fe
    beq     $t2,$t4,4f
     nop
3:  subu    $t2,$t0,$t6
    sltu    $t2,$t2,$t5
    move    $s4,$t0
    bnez    $t2,2b
     move   $v1,$t1
    jr      $ra
     move   $v0,$zero
4:  li      $v0,1
    jr      $ra
     mfc0   $s5,$9

.Lsound\@:
    lui     $t6,0xa430
    mfc0    $t0,$9
    lw      $t1,16($a3)
    lw      $t2,12($a2)
    lw      $t3,4($a2)
    lw      $t4,12($a2)
    lw      $v0,8($t6)
    mfc0    $t6,$9
    sw      $t0,0($a0)
    sw      $t6,4($a0)
    sw      $t2,8($a0)
    sw      $t3,12($a0)
    sw      $t4,16($a0)
    sw      $t1,20($a0)
    jr      $ra
     sw     $v0,24($a0)
    .endif
    .endm

    .macro paced_copy16 name
    .balign 32
\name:
    /* Keep the qualified copy-to-AI cadence with twenty clocks before
       the first load and four after the four-iteration scalar loop. */
    addiu   $a3,$a0,16
    .rept 19
    nop
    .endr
1:  lw      $t3,0($a1)
    addiu   $a0,$a0,4
    addiu   $a1,$a1,4
    bne     $a0,$a3,1b
     sw     $t3,-4($a0)
    nop
    nop
    jr      $ra
     nop
    .endm

    .ent accu_cache_beam_copy_work
accu_cache_beam_copy_work:
    beam_copy_body 0, accu_cache_beam_copy_work, accu_cache_beam_copy_work_end
    .end accu_cache_beam_copy_work

    .balign 32
accu_cache_beam_copy_words:
    lw      $t0,0($a1)
    lw      $t1,4($a1)
    lw      $t2,8($a1)
    lw      $t3,12($a1)
    sw      $t0,0($a0)
    sw      $t1,4($a0)
    sw      $t2,8($a0)
    jr      $ra
     sw     $t3,12($a0)

    .balign 32
accu_cache_beam_copy_sham:
    jr      $ra
     nop
    paced_copy16 accu_cache_beam_copy_paced
accu_cache_beam_copy_work_end:

    .balign 32
    .globl accu_cache_beam_store_work, accu_cache_beam_store_work_end, accu_cache_beam_store_paced
    .ent accu_cache_beam_store_work
accu_cache_beam_store_work:
    beam_copy_body 1, accu_cache_beam_store_work, accu_cache_beam_store_work_end
    .end accu_cache_beam_store_work
    paced_copy16 accu_cache_beam_store_paced
accu_cache_beam_store_work_end:
    .org accu_cache_beam_store_work + ACCU_BEAM_COPY_CODE_BYTES
    /* This template word is copied into exactly one of the two slots. */
    .globl accu_cache_beam_store_count
accu_cache_beam_store_count:
    mfc0    $fp,$9
