#include "rdp_staggered_clock_layout.h"

    .set noreorder
    .set noat
    .set mips3
    .section .rodata.accu64.after_scopes.final.4.rdp_stagger_clock,"a",@progbits
    .balign 32
    .globl accu_rdp_stagger_cpu, accu_rdp_stagger_cpu_end
    .globl accu_rdp_stagger_current, accu_rdp_stagger_end_age, accu_rdp_stagger_first_cut
    .globl accu_rdp_stagger_prev_line, accu_rdp_stagger_line

    .macro wait_clock
1:  mfc0    $t0,$9
    subu    $t0,$t0,$t8
    bltz    $t0,1b
     nop
    .endm

    .macro read_word dest, base, offset, output
    mfc0    $t0,$9
    lw      $t1,\offset(\base)
    mfc0    $t2,$9
    sw      $t0,\dest(\output)
    sw      $t1,\dest+4(\output)
    sw      $t2,\dest+8(\output)
    .endm

    .macro write_word dest, base, offset, value, output
    mfc0    $t0,$9
    sw      \value,\offset(\base)
    sync
    mfc0    $t2,$9
    sw      $t0,\dest(\output)
    sw      \value,\dest+4(\output)
    sw      $t2,\dest+8(\output)
    .endm

/* Only the relative placement of the RSP signal differs between directions.
   The warm CPU reads use the same PCs and deadlines in every mode. */
accu_rdp_stagger_cpu:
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
    sd      $ra,72($sp)
    bal     1f
     move   $s0,$a0
1:  addiu   $t0,$ra,accu_rdp_stagger_cpu-1b
    addiu   $t1,$t0,accu_rdp_stagger_cpu_end-accu_rdp_stagger_cpu
2:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,2b
     nop
    move    $t0,$s0
    addiu   $t1,$s0,((STAGGER_PLAN_BYTES+15)&~15)
3:  lw      $t2,0($t0)
    addiu   $t0,$t0,16
    bne     $t0,$t1,3b
     nop
    lui     $s2,0xa410
    lui     $s3,0xa404
    lui     $s4,0xa430
    lui     $t9,0xa440
    lw      $s5,STAGGER_RSP_FIRST($s0)
    addiu   $v1,$s0,STAGGER_MASK_TABLE
    addiu   $s7,$s0,STAGGER_READS
    ori     $fp,$zero,STAGGER_SLOTS
    lw      $a1,STAGGER_RELEASE($s0)
    lw      $a2,STAGGER_END($s0)
    lw      $a3,STAGGER_SHIFT($s0)

    lw      $t4,16($t9)
    mfc0    $t5,$9
    li      $t6,2000000
    addu    $t6,$t6,$t5
4:
    mfc0    $t3,$9
    lw      $t7,16($t9)
    andi    $t0,$t4,0x3fe
accu_rdp_stagger_prev_line:
    xori    $t0,$t0,STAGGER_LINE-2
    andi    $t1,$t7,0x3fe
accu_rdp_stagger_line:
    xori    $t1,$t1,STAGGER_LINE
    or      $t0,$t0,$t1
    beqz    $t0,5f
     subu   $t0,$t3,$t6
    move    $t4,$t7
    bltz    $t0,4b
     move   $t5,$t3
    b       .Lreturn
     move   $v0,$zero
5:
    mfc0    $s1,$9
    sw      $s1,STAGGER_EPOCH($s0)
    sw      $t5,STAGGER_BEAM_LO($s0)
    sw      $t4,STAGGER_BEAM_BEFORE($s0)
    sw      $t7,STAGGER_BEAM_AFTER($s0)
    write_word STAGGER_RUN,$s3,16,$a1,$s0
accu_rdp_stagger_end_age:
    addiu   $s1,$s1,STAGGER_END_AGE
    move    $t8,$s1
    wait_clock
    write_word STAGGER_OFFER,$s2,4,$a2,$s0
    read_word STAGGER_ECHO,$s2,4,$s0
accu_rdp_stagger_first_cut:
    addiu   $s1,$s1,STAGGER_FIRST_CUT
    addu    $s1,$s1,$a3

.Lslot:
    lw      $s6,0($v1)
    addiu   $v1,$v1,4
    beqz    $s5,.Lpre
     addiu  $t8,$s1,-STAGGER_FIRST_LEAD
    wait_clock
    write_word STAGGER_REQUEST,$s3,16,$s6,$s7
.Lpre:
    addiu   $t8,$s1,-STAGGER_PRE_LEAD
    wait_clock
    read_word STAGGER_BEFORE,$s3,16,$s7
    move    $t8,$s1
    wait_clock
accu_rdp_stagger_current:
    read_word STAGGER_CURRENT,$s2,8,$s7
    read_word STAGGER_MI,$s4,8,$s7
    bnez    $s5,.Lpost
     addiu  $t8,$s1,STAGGER_SECOND_DELAY
    wait_clock
    write_word STAGGER_REQUEST,$s3,16,$s6,$s7
.Lpost:
    addiu   $t8,$s1,STAGGER_POST_DELAY
    wait_clock
    read_word STAGGER_AFTER,$s3,16,$s7
    addiu   $s7,$s7,STAGGER_SAMPLE_BYTES
    addiu   $fp,$fp,-1
    bnez    $fp,.Lslot
     addiu  $s1,$s1,STAGGER_STRIDE

    ori     $v0,$zero,1
.Lreturn:
    ld      $s0,0($sp)
    ld      $s1,8($sp)
    ld      $s2,16($sp)
    ld      $s3,24($sp)
    ld      $s4,32($sp)
    ld      $s5,40($sp)
    ld      $s6,48($sp)
    ld      $s7,56($sp)
    ld      $fp,64($sp)
    ld      $ra,72($sp)
    jr      $ra
     addiu  $sp,$sp,80
    .balign 32
accu_rdp_stagger_cpu_end:

    .globl accu_rdp_stagger_rsp, accu_rdp_stagger_rsp_end, accu_rdp_stagger_rsp_tap
accu_rdp_stagger_rsp:
    ori     $2,$zero,STAGGER_RSP_DATA
    ori     $3,$zero,STAGGER_SLOTS
    ori     $4,$zero,STAGGER_REPLY_BITS
1:  mfc0    $5,$4
    andi    $6,$5,STAGGER_REQUEST_SIG
    beqz    $6,1b
     nop
accu_rdp_stagger_rsp_tap:
    mfc0    $8,$10                    /* Patched to ORI in the running sham. */
    srl     $9,$5,STAGGER_INDEX_SHIFT
    andi    $9,$9,STAGGER_INDEX_MASK
    sll     $9,$9,2
    addu    $9,$9,$2
    sw      $8,0($9)
    mtc0    $4,$4
    addiu   $3,$3,-1
    bnez    $3,1b
     nop
    break   0
    nop
accu_rdp_stagger_rsp_end:
