#include "rdp_load_pipe_stream_program.h"

    .set noreorder
    .set nomacro
    .section .rodata.accu64.after_timing.rdp_load_pipe_stream,"a",@progbits
    .balign 32
    .globl accu_rdp_load_pipe_stream_program
    .type accu_rdp_load_pipe_stream_program,@object
accu_rdp_load_pipe_stream_program:
    /* a0: fixed work, a1: DPC START, a2: fine-poll offset, a3: refresh age */
    addiu   $sp,$sp,-80
    sd      $ra,72($sp)
    sd      $s8,64($sp)
    sd      $s7,56($sp)
    sd      $s6,48($sp)
    sd      $s5,40($sp)
    sd      $s4,32($sp)
    sd      $s3,24($sp)
    sd      $s2,16($sp)
    sd      $s1,8($sp)
    sd      $s0,0($sp)
    move    $s0,$a0
    lui     $s1,0xa410
    lui     $s2,0xa430
    addiu   $s8,$a2,LOAD_PIPE_STREAM_FINAL
    move    $s7,$a3

    bal     1f
     nop
1:  addiu   $t0,$ra,.Ltimed-1b
    addiu   $t1,$ra,.Lwarm_end-1b
2:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,2b
     nop

    /* The work block is the only cached data touched between START and ACK. */
    move    $t0,$s0
    addiu   $t1,$s0,(LOAD_PIPE_STREAM_WORK_BYTES + 15) & -16
3:  lw      $zero,0($t0)
    addiu   $t0,$t0,16
    bne     $t0,$t1,3b
     nop
    b       .Lphase
     sync

    .macro wait_count target
.Lwait\@:
    mfc0    $t7,$9
    subu    $t7,$t7,$s3
    sltu    $t7,$t7,\target
    bnez    $t7,.Lwait\@
     nop
    .endm

    /* Keep the cursor bracket around CURRENT alone for a fixed cut.
       Ordinary pre-offer and terminal brackets include the context reads. */
    .macro sample_context cursor=0
    .if \cursor
    .balign 32
    .endif
    mfc0    $t0,$9
    lw      $t2,8($s1)
    .if \cursor
    mfc0    $t1,$9
    .endif
    lw      $t3,4($s1)
    lw      $t4,12($s1)
    lw      $t5,8($s2)
    lw      $t6,28($s1)
    .if !\cursor
    mfc0    $t1,$9
    .endif
    subu    $t0,$t0,$s3
    subu    $t1,$t1,$s3
    .endm

    .macro save_sample base, offset=0
    sw      $t0,\offset+0(\base)
    sw      $t1,\offset+4(\base)
    sw      $t2,\offset+8(\base)
    sw      $t3,\offset+12(\base)
    sw      $t4,\offset+16(\base)
    sw      $t5,\offset+20(\base)
    sw      $t6,\offset+24(\base)
    .endm

    .macro offer_end end
    mfc0    $a2,$9
    sw      \end,4($s1)
    sync
    mfc0    $a3,$9
    subu    $a2,$a2,$s3
    subu    $a3,$a3,$s3
    .endm

    .macro edge offset, observed, expected
    lw      $t8,\offset+4($s0)
    bnez    $t8,.Ledge_done\@
     nop
    bne     \observed,\expected,.Ledge_pending\@
     nop
    b       .Ledge_done\@
     sw     $t1,\offset+4($s0)
.Ledge_pending\@:
    sw      $t0,\offset($s0)
.Ledge_done\@:
    .endm

    .macro cut offset, time
    addiu   $s4,$zero,LOAD_PIPE_STREAM_FINAL + \time
    wait_count $s4
    sample_context 1
    save_sample $s0,LOAD_PIPE_STREAM_CUTS + \offset
    edge LOAD_PIPE_STREAM_DATA_CURRENT,$t2,$s5
    .endm

    .balign 32
.Ltimed:
    lw      $t0,28($s1)
    sw      $t0,LOAD_PIPE_STREAM_START_TMEM($s0)
    sw      $a1,0($s1)
    sync
    mfc0    $s3,$9
    addiu   $s4,$zero,LOAD_PIPE_STREAM_STEP
    addiu   $s5,$a1,32
    addiu   $s6,$s0,LOAD_PIPE_STREAM_OFFERS
.Loffer:
    addiu   $a0,$s4,-LOAD_PIPE_STREAM_LEAD
    wait_count $a0
    sample_context
    wait_count $s4
    offer_end $s5
    save_sample $s6
    sw      $a2,28($s6)
    sw      $a3,32($s6)
    sw      $s5,36($s6)
    addiu   $s4,$s4,LOAD_PIPE_STREAM_STEP
    sltiu   $t7,$s4,LOAD_PIPE_STREAM_FINAL + 1
    addiu   $s6,$s6,LOAD_PIPE_STREAM_OFFER_BYTES
    bnez    $t7,.Loffer
     addiu  $s5,$s5,256

    addiu   $s5,$s5,-256
    sw      $a2,LOAD_PIPE_STREAM_DATA_CURRENT($s0)
    cut 0,128
    cut 28,384

    addiu   $a0,$zero,LOAD_PIPE_STREAM_FINAL + 384 + 96
    bal     .Lpoll
     addiu  $a1,$zero,LOAD_PIPE_STREAM_FINAL + 768 - 64
    cut 56,768

    addiu   $a0,$zero,LOAD_PIPE_STREAM_FINAL + 768 + 96
    bal     .Lpoll
     addiu  $a1,$zero,LOAD_PIPE_STREAM_FINAL + 1536 - 64
    cut 84,1536

    addiu   $a0,$zero,LOAD_PIPE_STREAM_FINAL + 1536 + 96
    bal     .Lpoll
     ori    $a1,$zero,LOAD_PIPE_STREAM_SYNC - LOAD_PIPE_STREAM_POLL

    ori     $s4,$zero,LOAD_PIPE_STREAM_SYNC - LOAD_PIPE_STREAM_LEAD
    wait_count $s4
    sample_context
    lw      $t7,LOAD_PIPE_STREAM_DATA_CURRENT+4($s0)
    beqz    $t7,.Lreturn
     move   $v0,$zero
    bne     $t2,$s5,.Lreturn
     andi   $t7,$t5,0x20
    bne     $t3,$s5,.Lreturn
     nop
    bnez    $t7,.Lreturn
     nop
    save_sample $s0,LOAD_PIPE_STREAM_BEFORE_SYNC

    addiu   $s5,$s5,8
    ori     $s4,$zero,LOAD_PIPE_STREAM_SYNC
    wait_count $s4
    offer_end $s5
    sw      $a2,LOAD_PIPE_STREAM_SYNC_OFFER($s0)
    sw      $a3,LOAD_PIPE_STREAM_SYNC_OFFER+4($s0)
    sw      $a2,LOAD_PIPE_STREAM_SYNC_CURRENT($s0)
    sw      $a2,LOAD_PIPE_STREAM_RAW_DP($s0)
    lui     $s7,LOAD_PIPE_STREAM_LIMIT >> 16
.Lsync_poll:
    addiu   $s4,$s4,LOAD_PIPE_STREAM_POLL
    beq     $s4,$s7,.Lreturn
     nop
    wait_count $s4
    sample_context
    edge LOAD_PIPE_STREAM_SYNC_CURRENT,$t2,$s5
    andi    $t7,$t5,0x20
    addiu   $t9,$zero,0x20
    edge LOAD_PIPE_STREAM_RAW_DP,$t7,$t9
    lw      $t8,LOAD_PIPE_STREAM_SYNC_CURRENT+4($s0)
    beqz    $t8,.Lsync_poll
     lw     $t8,LOAD_PIPE_STREAM_RAW_DP+4($s0)
    beqz    $t8,.Lsync_poll
     nop
    save_sample $s0,LOAD_PIPE_STREAM_TERMINAL
    addiu   $t8,$zero,0x800
    sw      $t8,0($s2)
    sync
    lw      $t8,8($s2)
    sw      $t8,LOAD_PIPE_STREAM_ACK($s0)
    bne     $t3,$s5,.Lreturn
     andi   $t4,$t4,0x742
    bnez    $t4,.Lreturn
     nop
    beqz    $t7,.Lreturn
     andi   $t8,$t8,0x20
    sltiu   $v0,$t8,1
.Lreturn:
    ld      $ra,72($sp)
    ld      $s8,64($sp)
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

    /* Poll CURRENT between cuts. Preserve the fine-poll schedule and
       leave the original guard interval before the next context sample. */
.Lpoll:
    lw      $t8,LOAD_PIPE_STREAM_DATA_CURRENT+4($s0)
    bnez    $t8,.Lpoll_return
     sltu   $t8,$a0,$a1
.Lpoll_next:
    beqz    $t8,.Lpoll_return
     nop
    wait_count $a0
    mfc0    $t0,$9
    subu    $t0,$t0,$s3
    sltu    $t8,$t0,$a1
    beqz    $t8,.Lpoll_return
     nop
    lw      $t2,8($s1)
    mfc0    $t1,$9
    subu    $t1,$t1,$s3
    beq     $t2,$s5,.Lpoll_done
     sltu   $t8,$a0,$s8
    sw      $t0,LOAD_PIPE_STREAM_DATA_CURRENT($s0)
    beqz    $t8,4f
     addiu  $a0,$a0,32
    addiu   $a0,$a0,LOAD_PIPE_STREAM_POLL - 32
4:  b       .Lpoll_next
     sltu   $t8,$a0,$a1
.Lpoll_done:
    sw      $t1,LOAD_PIPE_STREAM_DATA_CURRENT+4($s0)
.Lpoll_return:
    jr      $ra
     nop

    .balign 32
/* The refresh witness is outside the live DPC range. Leave the observer PCs
   fixed and do not issue any RI reads between the DPC START and ACK. */
.Lphase:
    lui     $t6,0xa470
    nop
    lw      $t5,16($t6)
    mfc0    $t4,$9
    lui     $t3,1
.Lphase_poll:
    lw      $t2,16($t6)
    xor     $t1,$t2,$t5
    /* Require BANK 1 -> 0. The opposite edge can put the third
       wide PipeSync cut on the next CURRENT step. */
    bne     $t1,$t3,.Lphase_next
     mfc0   $t0,$9
    and     $t1,$t2,$t3
    beqz    $t1,.Lphase_edge
     nop
.Lphase_next:
    move    $t5,$t2
    subu    $t1,$t0,$t4
    sltiu   $t1,$t1,32760
    bnez    $t1,.Lphase_poll
     nop
    b       .Ltimed
     nop
.Lphase_edge:
    sw      $t2,LOAD_PIPE_STREAM_REFRESH_VALUE($s0)
    sw      $t0,LOAD_PIPE_STREAM_REFRESH_EDGE($s0)
    addu    $t4,$t0,$s7
.Lphase_gap:
    mfc0    $t0,$9
    subu    $t1,$t0,$t4
    bltz    $t1,.Lphase_gap
     nop
    b       .Ltimed
     sw     $t0,LOAD_PIPE_STREAM_REFRESH_OPEN($s0)
    .balign 32
.Lwarm_end:
    .org accu_rdp_load_pipe_stream_program + LOAD_PIPE_STREAM_CODE_BYTES
    .size accu_rdp_load_pipe_stream_program,.-accu_rdp_load_pipe_stream_program
