#include "sp_cpu_timing_layout.h"
#include "sp_word_consumers_layout.h"
#include "cpu/count_phase_gate.inc"
#include "rdram/sru_refresh_poll.inc"

    .set noreorder
    .set noat
    /* The ordinary sampler keeps its 32-bit packet exactly. The wide
       output uses the same placement and instructions through the close
       triplet, with a seed in the first opening triplet's existing slot. */
    .macro clock_runner name,wide=0
    .balign 32
    .globl \name
\name:
    addiu $sp,$sp,-80
    sd    $ra,0($sp)
    sd    $s0,8($sp)
    sd    $s1,16($sp)
    sd    $s2,24($sp)
    sd    $s3,32($sp)
    sd    $s4,40($sp)
    sd    $s5,48($sp)
    sd    $s6,56($sp)
    sd    $s7,64($sp)
    lw    $s0,SCT_TARGET($a0)
    lw    $s1,SCT_ORIGIN($a0)
    lw    $s2,SCT_PHASE($a0)
    lw    $s3,SCT_SAMPLE($a0)
    lw    $a1,SCT_DATA($a0)
    lw    $t3,SCT_SPAN($a0)
    lw    $a0,SCT_SEED($a0)
    .if \wide
    lui   $t0,(MWC_FPR_SEED >> 16)
    ori   $t0,$t0,(MWC_FPR_SEED & 0xffff)
    mtc1  $t0,$f12
    lui   $t0,(MWC_GPR_HIGH >> 16)
    ori   $t0,$t0,(MWC_GPR_HIGH & 0xffff)
    dsll32 $t0,$t0,0
    or    $a0,$a0,$t0
    .endif
    move  $s4,$a2
    addiu $t2,$a2,SCT_RUNNER_BYTES
1:  cache 0x14,0($a2)
    addiu $a2,$a2,32
    bne   $a2,$t2,1b
     nop
    /* The plan supplies a span only for cached targets. Fill before the
       bank poll and keep all stack and data traffic outside the stamps. */
    beqz  $t3,3f
     move $t2,$s0
    addu  $t3,$s0,$t3
2:  cache 0x14,0($t2)
    addiu $t2,$t2,32
    bne   $t2,$t3,2b
     nop
3:  addiu $t2,$s4,SCT_CHAIN_OFFSET-SCT_CODE_OFFSET
    addiu $t3,$t2,384
1:  lw    $zero,0($t2)
    addiu $t2,$t2,16
    bne   $t2,$t3,1b
     nop
    lui   $t2,0xa400
    lw    $zero,0xa00($t2)
    lw    $zero,0x1a00($t2)
    lw    $zero,0($a1)
    sru_refresh_poll 1024
    move  $s6,$v0
    move  $s7,$t7
    beqz  $v1,.Ldone\@
     addiu $s5,$t7,SCT_RI_AGE
1:  mfc0  $t0,$9
    subu  $t0,$t0,$s5
    bltz  $t0,1b
     nop
    move  $a3,$s2
    addiu $t9,$s4,.Lpad\@-\name+20
    accu_count_phase_jump $s1
.Lpad\@:
    .space 20,0
    b     .Lstamps\@
     nop
.Lstamps\@:
    /* 3/5 clocks before and 3/3 after. VR4300 UM §6.3.3 gives the
       half-rate Count. No SP MMIO or RDRAM access between the stamps
       apart from the selected body. */
    mfc0  $t0,$9
    .if \wide
    or    $v0,$a0,$zero
    .else
    nop
    .endif
    nop
    mfc0  $t1,$9
    nop
    nop
    nop
    nop
    mfc0  $a2,$9
    nop
    nop
    jalr  $s0
     nop
    mfc0  $t8,$9
    nop
    nop
    mfc0  $t9,$9
    nop
    nop
    mfc0  $a3,$9
    sw    $t0,0($s3)
    sw    $t1,4($s3)
    sw    $a2,8($s3)
    sw    $t8,12($s3)
    sw    $t9,16($s3)
    sw    $a3,20($s3)
    .if \wide
    /* Both result registers are observed after the complete close triplet. */
    mfc1  $t2,$f12
    sd    $v0,SCT_VALUE($s3)
    sw    $t6,MWC_WITNESS($s3)
    sw    $t2,MWC_FPR_RESULT($s3)
    .else
    sw    $v0,SCT_VALUE($s3)
    .endif
.Ldone\@:
    sw    $s6,SCT_EDGE($s3)
    sw    $s7,SCT_EDGE+4($s3)
    ld    $ra,0($sp)
    ld    $s0,8($sp)
    ld    $s1,16($sp)
    ld    $s2,24($sp)
    ld    $s3,32($sp)
    ld    $s4,40($sp)
    ld    $s5,48($sp)
    ld    $s6,56($sp)
    ld    $s7,64($sp)
    jr    $ra
     addiu $sp,$sp,80
    .org \name + SCT_RUNNER_BYTES
    .endm

    .section .rodata.sp_cpu_clock,"a",@progbits
    clock_runner sp_cpu_clock
    .section .rodata.sp_cpu_clock_wide,"a",@progbits
    clock_runner sp_cpu_clock_wide,1

    # Position independent guest CPU instructions. The driver copies each
    # complete span to every execution address. Both sizes start on a line.
    .macro fetch name, pairs
    .balign 32
    .globl \name,\name\()_end
\name:
    or    $v0,$a0,$zero
    .rept \pairs
    addiu $v0,$v0,73
    xori  $v0,$v0,0x16ef
    .endr
    jr    $ra
     xori $v0,$v0,0xb985
\name\()_end:
    .endm

    .section .rodata.sp_cpu_fetch,"a",@progbits
    fetch sp_cpu_fetch_short,32
    fetch sp_cpu_fetch_long,96

    # The data path always executes from the same warm cached RDRAM.
    # Each load consumes the previous offset. The control has the same
    # slots and offset dependency with the load replaced by arithmetic.
    .macro data name, steps, load
    .balign 32
    .globl \name,\name\()_end
\name:
    or    $v0,$a0,$zero
    .rept \steps
    addu  $t2,$a1,$v0
    .if \load
    lw    $v0,0($t2)
    .else
    addiu $v0,$v0,4
    .endif
    .endr
    jr    $ra
     xori $v0,$v0,0xd25c
\name\()_end:
    .endm

    .section .rodata.sp_cpu_data,"a",@progbits
    data sp_cpu_load_short,32,1
    data sp_cpu_load_long,96,1
    data sp_cpu_alu_short,32,0
    data sp_cpu_alu_long,96,0
