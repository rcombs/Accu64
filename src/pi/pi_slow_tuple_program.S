#include "pi_slow_tuple_layout.h"
#include "cpu/count_phase_gate.inc"

    .set noat
    .set noreorder
    .section .rodata.pi_slow_tuple,"a",@progbits
    .balign 32
    .globl pst_gate,pst_gate_end,pst_body,pst_post,pst_load

pst_gate:
    daddiu  $sp,$sp,-80
    sd      $ra,0($sp)
    sd      $s0,8($sp)
    sd      $s1,16($sp)
    sd      $s2,24($sp)
    sd      $s3,32($sp)
    sd      $s4,40($sp)
    sd      $s5,48($sp)
    sd      $s6,56($sp)
    move    $s0,$a0
    move    $s1,$a1
    move    $s2,$a2
    li      $t0,PST_CODE
    addiu   $t1,$t0,PST_BODY_OFFSET+PST_BODY_BYTES
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop

    /* The last RCP access before launch brackets a rising BANK edge.
       Nothing touches the stack or writes the packet after this gate. */
    lui     $a0,0xa470
    lui     $t6,1
    lw      $s5,16($a0)
    mfc0    $t7,$9
    addiu   $t7,$t7,20000
2:  mfc0    $s3,$9
    lw      $s6,16($a0)
    mfc0    $s4,$9
    xor     $t2,$s5,$s6
    and     $t2,$t2,$s6
    and     $t2,$t2,$t6
    bnez    $t2,3f
     subu   $t5,$s4,$t7
    bltz    $t5,2b
     move   $s5,$s6
    move    $s6,$zero
3:  addiu   $t2,$s4,PST_LEAD
4:  mfc0    $t0,$9
    subu    $t0,$t0,$t2
    bltz    $t0,4b
     nop

    lui     $a1,0xb000
    lui     $a2,0xa460
    ori     $v0,$zero,3
    ori     $t0,$zero,PST_SEED
    li      $t9,PST_CODE
    addiu   $t9,$t9,.Lrunway-pst_gate+20
    accu_count_phase_jump $s2
.Lrunway:
    .space  20
    b       .Lopen
     nop

.Lopen:
    /* Resolve CPU Count halves from the warm gate around either
       instruction source (VR4300 User's Manual §6.3.3). */
    mfc0    $t2,$9
    nop
    nop
    mfc0    $t3,$9
    nop
    nop
    nop
    nop
    mfc0    $t4,$9
    jalr    $s1
     nop
    mfc0    $t5,$9
    nop
    nop
    mfc0    $t6,$9
    nop
    nop
    mfc0    $t7,$9
    lw      $t9,16($a0)
    sw      $t2,PST_OPEN($s0)
    sw      $t3,PST_OPEN+4($s0)
    sw      $t4,PST_OPEN+8($s0)
    sw      $t5,PST_CLOSE($s0)
    sw      $t6,PST_CLOSE+4($s0)
    sw      $t7,PST_CLOSE+8($s0)
    sw      $s3,PST_EDGE($s0)
    sw      $s4,PST_EDGE+4($s0)
    sw      $s5,PST_BANK($s0)
    sw      $s6,PST_BANK+4($s0)
    sw      $t9,PST_BANK+8($s0)
    sw      $v1,PST_INNER($s0)
    sw      $t8,PST_INNER+4($s0)
    sw      $t0,PST_WORD($s0)
    sw      $t1,PST_USED($s0)

    ld      $ra,0($sp)
    ld      $s0,8($sp)
    ld      $s1,16($sp)
    ld      $s2,24($sp)
    ld      $s3,32($sp)
    ld      $s4,40($sp)
    ld      $s5,48($sp)
    ld      $s6,56($sp)
    jr      $ra
     daddiu $sp,$sp,80
    .org pst_gate+PST_BODY_OFFSET
pst_gate_end:
pst_body:
    /* CPU instructions, including when copied into halted SP IMEM.
       The load and the dependent successor stay at the same offsets. */
    mfc0    $v1,$9
    nop                         /* NOP or unchanged Domain 1 RLS store. */
    nop                         /* NOP or aligned uncached cartridge LW. */
    xori    $t1,$t0,PST_SALT
    mfc0    $t8,$9
    jr      $ra
     nop
    nop

pst_post:
    sw      $v0,32($a2)
pst_load:
    lw      $t0,0($a1)
