#include "../../tests/rdp_dma_start/layout.h"
#include "rdp_dma_suffix_layout.h"

    .set noreorder
    .set noat
    .section .rodata.accu64.after_scopes.final.3.rdp_dma_suffix_program,"a",@progbits
    .balign 4
    .globl accu_rsp_suffix, accu_rsp_suffix_end
    .globl accu_rsp_suffix_imem, accu_rsp_suffix_dmem, accu_rsp_suffix_write, accu_rsp_suffix_after_imem
    .globl accu_rsp_suffix_empty, accu_rsp_suffix_first, accu_rsp_suffix_break

    .macro idle signal
1:  mfc0    $5,$6
    bnez    $5,1b
     nop
    mtc0    \signal,$4
    .endm

    /* Copied by the original startup bootstrap and entered at IMEM 080.
       SIG4..7 mark the incoming slots and their first idle reads.
       The outgoing transfer clears the retained SIG0 and SIG1 in turn. */
accu_rsp_suffix:
    ori     $6,$0,PRODUCER_MARK
    sw      $6,OUTPUT_MARK($0)
    lw      $1,INPUT_START($0)
    mtc0    $1,$8
accu_rsp_suffix_empty:
    mtc0    $1,$9
    ori     $5,$0,128
1:  addiu   $5,$5,-1
    bnez    $5,1b
     nop

    ori     $3,$0,SUFFIX_IMEM_LOCAL
    lw      $2,SUFFIX_IMEM_INPUT($0)
    ori     $4,$0,SUFFIX_IMEM_BYTES-1
    mtc0    $3,$0
    mtc0    $2,$1
accu_rsp_suffix_imem:
    mtc0    $4,$2
    lui     $6,4
    mtc0    $6,$4
    lui     $6,16
    idle    $6
accu_rsp_suffix_after_imem:
    ori     $3,$0,SUFFIX_DMEM_LOCAL
    lw      $2,SUFFIX_DMEM_INPUT($0)
    ori     $4,$0,SUFFIX_DMEM_BYTES-1
    mtc0    $3,$0
    mtc0    $2,$1
accu_rsp_suffix_dmem:
    mtc0    $4,$2
    lui     $6,64
    mtc0    $6,$4
    lui     $6,256
    idle    $6

    ori     $4,$0,7
    mtc0    $3,$0
    mtc0    $1,$1
accu_rsp_suffix_write:
    mtc0    $4,$3
    ori     $6,$0,0x200
    mtc0    $6,$4
    ori     $6,$0,0x800
    idle    $6
    lw      $4,INPUT_ENDS($0)
accu_rsp_suffix_first:
    mtc0    $4,$9
    ori     $5,$0,128
2:  addiu   $5,$5,-1
    bnez    $5,2b
     nop
    lw      $4,INPUT_ENDS+8($0)
    mtc0    $4,$9
accu_rsp_suffix_break:
    break   0
     nop
accu_rsp_suffix_end:

    .balign 32
    .globl accu_cpu_suffix, accu_cpu_suffix_end, accu_cpu_suffix_release, accu_cpu_suffix_read
    .globl accu_cpu_suffix_word_hook, accu_cpu_suffix_poll
    .globl accu_cpu_suffix_word, accu_cpu_suffix_word_resume, accu_cpu_suffix_word_end
    /* Install at a fixed cached address. Each visit reads just one selected
       register or uncached data word. Sample storage moves only at an edge. */
accu_cpu_suffix:
    move    $a3,$ra
    bal     1f
     nop
1:  addiu   $t0,$ra,accu_cpu_suffix-1b
    addiu   $t1,$t0,accu_cpu_suffix_end-accu_cpu_suffix
2:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,2b
     nop
    sync
    lw      $a1,SUFFIX_REGISTER($a0)
    lw      $a2,SUFFIX_DEADLINE($a0)
    lw      $t4,SUFFIX_MASK($a0)
    lw      $t5,SUFFIX_STOP($a0)
    addiu   $t6,$a0,SUFFIX_TRACE
    move    $t7,$zero
    lui     $t9,0xa404
    ori     $t8,$zero,1
    mfc0    $t0,$9
    lw      $t1,0($a1)
    mfc0    $t2,$9
3:  mfc0    $v0,$9
    subu    $v1,$v0,$a2
    bltz    $v1,3b
     nop
    mfc0    $v0,$9
accu_cpu_suffix_release:
    sw      $t8,16($t9)
    sync
    mfc0    $v1,$9
    sw      $t0,SUFFIX_INITIAL($a0)
    sw      $t0,SUFFIX_INITIAL+4($a0)
    sw      $t1,SUFFIX_INITIAL+8($a0)
    sw      $t2,SUFFIX_INITIAL+12($a0)
    sw      $v0,SUFFIX_RELEASE($a0)
    sw      $v1,SUFFIX_RELEASE+4($a0)
    move    $t8,$t1
    move    $t9,$t0
    li      $a2,SUFFIX_LIMIT
accu_cpu_suffix_word_hook:
    addu    $a2,$a2,$v0
    lw      $v0,SUFFIX_STEP($a0)
.Lpoll:
accu_cpu_suffix_poll:
    beqz    $v0,.Lpoll_read
     addu   $v1,$t2,$v0
.Lpoll_wait:
    mfc0    $t3,$9
    subu    $t3,$t3,$v1
    bltz    $t3,.Lpoll_wait
     nop
.Lpoll_read:
    mfc0    $t0,$9
accu_cpu_suffix_read:
    lw      $t1,0($a1)
    mfc0    $t2,$9
    beq     $t8,$t1,.Lcheck
     nop
    sw      $t9,0($t6)
    sw      $t0,4($t6)
    sw      $t1,8($t6)
    sw      $t2,12($t6)
    addiu   $t6,$t6,16
    addiu   $t7,$t7,1
    move    $t8,$t1
.Lcheck:
    and     $t3,$t1,$t4
    beq     $t3,$t5,.Lhit
     move   $t9,$t0
    subu    $t3,$t2,$a2
    bgez    $t3,.Lreturn
     nop
    sltiu   $t3,$t7,SUFFIX_TRACE_CAPACITY
    bnez    $t3,.Lpoll
     nop
    b       .Lreturn
     nop
.Lhit:
    ori     $t3,$zero,1
    sw      $t3,SUFFIX_HITS($a0)
.Lreturn:
    jr      $a3
     sw     $t7,SUFFIX_USED($a0)
    .balign 32
accu_cpu_suffix_end:

/* Only the video scope's one-word observer enters here. Establish a
   late first slot. Later iterations and the read itself keep their PCs. */
accu_cpu_suffix_word:
    addiu   $t2,$v0,SUFFIX_WORD_WAIT
accu_cpu_suffix_word_resume:
    nop                             /* Installed jump to the existing poll loop. */
     lw     $v0,SUFFIX_STEP($a0)
    .balign 32
accu_cpu_suffix_word_end:

    .balign 32
    .globl accu_suffix_vi_write
    .type accu_suffix_vi_write, @function
    /* a0: VI register, a1: value or negative sham sentinel, a2: Count
       deadline, a3: write stamps. The register echoes follow the stamps. */
accu_suffix_vi_write:
    move    $t9,$ra
    bal     1f
     nop
1:  addiu   $t0,$ra,accu_suffix_vi_write-1b
    addiu   $t1,$t0,.Lvi_write_end-accu_suffix_vi_write
2:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,2b
     nop
    sync
4:  mfc0    $t0,$9
    subu    $t1,$t0,$a2
    bltz    $t1,4b
     nop
    .balign 32
    bltz    $a1,2f
     mfc0   $t0,$9
    sw      $a1,0($a0)
    b       3f
     nop
2:  nop
    nop
    nop
3:
    mfc0    $t1,$9
    sync
    mfc0    $t2,$9
    sw      $t0,0($a3)
    sw      $t1,4($a3)
    jr      $t9
     sw     $t2,8($a3)
    .balign 32
.Lvi_write_end:
    .size accu_suffix_vi_write,.-accu_suffix_vi_write

    .balign 32
    .globl accu_suffix_vi_edge
    .type accu_suffix_vi_edge, @function
    /* Detect 398 -> 400 and issue the H_START write in this call.
       a0: VI base, a1: H_START, a2: age, a3: edge/write record. */
accu_suffix_vi_edge:
    move    $t9,$ra
    bal     1f
     nop
1:  addiu   $t0,$ra,accu_suffix_vi_edge-1b
    addiu   $t1,$t0,.Lvi_edge_end-accu_suffix_vi_edge
2:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,2b
     nop
    sync
    mfc0    $t0,$9
    lui     $t7,0x20
    addu    $t7,$t7,$t0
    ori     $t6,$zero,398
    move    $t5,$zero
3:  mfc0    $t1,$9
    lw      $t2,16($a0)
    andi    $t2,$t2,0x3fe
    beq     $t2,$t6,4f
     subu   $t3,$t1,$t7
    ori     $t4,$zero,400
    bne     $t2,$t4,5f
     nop
    bnez    $t5,6f
     nop
    b       5f
     nop
4:  ori     $t5,$zero,1
5:  bltz    $t3,3b
     move   $t0,$t1
    jr      $t9
     move   $v0,$zero
6:  mfc0    $t2,$9
    addu    $t7,$t2,$a2
7:  mfc0    $t3,$9
    subu    $t4,$t3,$t7
    bltz    $t4,7b
     nop
    mfc0    $t3,$9
    sw      $a1,36($a0)
    mfc0    $t4,$9
    sync
    mfc0    $t5,$9
    sw      $t0,0($a3)
    sw      $t2,4($a3)
    sw      $t3,8($a3)
    sw      $t4,12($a3)
    sw      $t5,16($a3)
    jr      $t9
     ori    $v0,$zero,1
    .balign 32
.Lvi_edge_end:
    .size accu_suffix_vi_edge,.-accu_suffix_vi_edge

    .macro suffix_transition reg, value, age, record
    addiu   $t7,$t6,\age
1:  mfc0    $t0,$9
    nop
    subu    $t1,$t0,$t7
    bltz    $t1,1b
     nop
    bltz    \value,2f
     mfc0   $t0,$9
    sw      \value,\reg($a0)
    b       3f
     nop
2:  nop
    nop
    nop
3:  mfc0    $t1,$9
    sync
    mfc0    $t2,$9
    lw      $t3,\reg($a0)
    lw      $t4,16($a0)
    lw      $t5,36($a0)
    sw      $t0,\record($a3)
    sw      $t1,\record+4($a3)
    sw      $t2,\record+8($a3)
    sw      $t3,\record+12($a3)
    sw      $t4,\record+16($a3)
    sw      $t5,\record+20($a3)
    .endm

    .balign 32
    .globl accu_suffix_vi_transitions
    .type accu_suffix_vi_transitions, @function
    /* a0: VI base, a1: H_START or negative sham, a2: disabled mode or
       negative sham, a3: fixed witness. t6 keeps the beam edge upper stamp. */
accu_suffix_vi_transitions:
    move    $t9,$ra
    /* Touch every fixed data line before entering the beam poll. */
    lw      $zero,0($a3)
    lw      $zero,16($a3)
    lw      $zero,32($a3)
    lw      $zero,48($a3)
    lw      $zero,64($a3)
    bal     1f
     nop
1:  addiu   $t0,$ra,accu_suffix_vi_transitions-1b
    addiu   $t1,$t0,.Ltransitions_end-accu_suffix_vi_transitions
2:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,2b
     nop
    sync
    mfc0    $t0,$9
    lui     $t7,0x20
    addu    $t7,$t7,$t0
    ori     $t5,$zero,SUFFIX_CLOSE_REWRITE_LINE-2
    ori     $t6,$zero,SUFFIX_CLOSE_REWRITE_LINE
    move    $t8,$zero
3:  mfc0    $t1,$9
    lw      $t2,16($a0)
    andi    $t2,$t2,0x3fe
    beq     $t2,$t5,4f
     subu   $t3,$t1,$t7
    bne     $t2,$t6,5f
     nop
    bnez    $t8,6f
     nop
    b       5f
     nop
4:  li      $t8,1
5:  bltz    $t3,3b
     move   $t0,$t1
    jr      $t9
     move   $v0,$zero
6:  mfc0    $t6,$9
    sw      $t0,0($a3)
    sw      $t6,4($a3)
    suffix_transition 36,$a1,SUFFIX_CLOSE_REWRITE_AGE,SUFFIX_REWRITE_WRITE
    suffix_transition 0,$a2,SUFFIX_TOGGLE_AGE,SUFFIX_DISABLE_WRITE
    xori    $a2,$a2,2
    suffix_transition 0,$a2,SUFFIX_TOGGLE_AGE+SUFFIX_TOGGLE_HOLD,SUFFIX_RESTORE_WRITE
    jr      $t9
     li     $v0,1
    .balign 32
.Ltransitions_end:
    .size accu_suffix_vi_transitions,.-accu_suffix_vi_transitions
