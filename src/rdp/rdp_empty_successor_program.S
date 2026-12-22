#include "rdp_empty_successor_layout.h"

    .set push
    .set noreorder
    .set noat
    .section .rodata.rdp_empty_successor_image,"a",@progbits
    .balign 32
    .globl accu_empty_successor_sampler
accu_empty_successor_sampler:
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
    bal     1f
     lui    $s0,0xa410
1:  addiu   $t0,$ra,.Lhot-1b
    addiu   $t1,$ra,.Lend-1b
2:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,2b
     nop
    lw      $s1,EPS_GATE_TARGET($a0)
    lw      $s2,EPS_NEXT_START($a0)
    lw      $s3,EPS_NEXT_END($a0)
    lw      $s4,EPS_SECOND_START($a0)
    lw      $s5,EPS_PROBE($a0)
    lw      $s6,EPS_AGE($a0)
    lw      $s7,EPS_OLD_START($a0)
    lw      $v1,EPS_OLD_END($a0)

    .macro offer start,end,begin,split,finish
    mfc0    \begin,$9
    sw      \start,0($s0)
    sync
    mfc0    \split,$9
    sw      \end,4($s0)
    sync
    mfc0    \finish,$9
    .endm

    /* Record last negative and first equal CURRENT. The sample brackets
       CPU response and leaves the internal latch point unresolved. */
    .macro accept target,offered,slot
    li      $t8,EPS_WAIT_LIMIT
    addu    $t8,$t8,\offered
    move    $t6,\offered
    move    $t7,$zero
1:  mfc0    $t0,$9
    lw      $t1,8($s0)
    mfc0    $t2,$9
    beq     $t1,\target,2f
     subu   $t3,$t2,$t8
    move    $t6,$t0
    bltz    $t3,1b
     move   $t7,$t1
    b       .Lreturn
     li     $v0,2
2:  sw      $t6,\slot($a0)
    sw      $t7,\slot+4($a0)
    sw      $t0,\slot+8($a0)
    sw      $t2,\slot+12($a0)
    .endm

    .balign 32
.Lhot:
    mfc0    $a1,$9
    beqz    $s7,.Lgate_setup
     move   $a2,$a1
    sw      $s7,0($s0)
    sync
    mfc0    $a1,$9
    sw      $v1,4($s0)
    sync
    mfc0    $a2,$9
.Lgate_setup:
    li      $t8,EPS_WAIT_LIMIT
    addu    $t8,$t8,$a2
.Lgate:
    mfc0    $t0,$9
    lw      $t1,8($s0)
    mfc0    $t2,$9
    sltu    $t3,$t1,$s1
    beqz    $t3,.Lready
     subu   $t3,$t2,$t8
    bltz    $t3,.Lgate
     nop
    b       .Lreturn
     li     $v0,1
.Lready:
    mfc0    $t3,$9
    lw      $t4,12($s0)
    mfc0    $t5,$9
    /* SGI RSP Programmer's Guide, Controlling the RDP, p. 100.
       START and END are separate writes to double-buffered pointers. */
    offer   $s2,$s3,$t6,$t7,$t8
    addu    $t9,$t8,$s6
1:  mfc0    $v0,$9
    subu    $v0,$v0,$t9
    bltz    $v0,1b
     nop
    mfc0    $v1,$9
    lw      $v0,0($s5)
    mfc0    $a3,$9
    sw      $a1,EPS_OLD_OFFER($a0)
    sw      $a2,EPS_OLD_OFFER+4($a0)
    sw      $t0,EPS_GATE($a0)
    sw      $t1,EPS_GATE+4($a0)
    sw      $t2,EPS_GATE+8($a0)
    sw      $t3,EPS_GATE_STATUS($a0)
    sw      $t4,EPS_GATE_STATUS+4($a0)
    sw      $t5,EPS_GATE_STATUS+8($a0)
    sw      $t6,EPS_OFFER($a0)
    sw      $t7,EPS_OFFER+4($a0)
    sw      $t8,EPS_OFFER+8($a0)
    sw      $v1,EPS_TAP($a0)
    sw      $v0,EPS_TAP+4($a0)
    sw      $a3,EPS_TAP+8($a0)
    move    $a1,$t8
    accept  $s3,$a1,EPS_ACCEPT
    /* Only the separate pixel visitor observes memory after acceptance.
       Its offer-age sample precedes the CURRENT acceptance poll as usual. */
    srl     $t0,$s5,24
    xori    $t0,$t0,0xa0
    bnez    $t0,.Lsecond
     nop
    mfc0    $t0,$9
    lw      $t1,0($s5)
    mfc0    $t2,$9
    sw      $t0,EPS_ACCEPT_PIXEL($a0)
    sw      $t1,EPS_ACCEPT_PIXEL+4($a0)
    sw      $t2,EPS_ACCEPT_PIXEL+8($a0)
.Lsecond:
    beqz    $s4,.Lreturn
     move   $v0,$zero
    offer   $s4,$s4,$t6,$t7,$t8
    sw      $t6,EPS_SECOND_OFFER($a0)
    sw      $t7,EPS_SECOND_OFFER+4($a0)
    sw      $t8,EPS_SECOND_OFFER+8($a0)
    move    $a1,$t8
    accept  $s4,$a1,EPS_SECOND_ACCEPT
    move    $v0,$zero
.Lreturn:
    ld      $ra,0($sp)
    ld      $s0,8($sp)
    ld      $s1,16($sp)
    ld      $s2,24($sp)
    ld      $s3,32($sp)
    ld      $s4,40($sp)
    ld      $s5,48($sp)
    ld      $s6,56($sp)
    ld      $s7,64($sp)
    jr      $ra
     addiu  $sp,$sp,80
    .balign 32
.Lend:
    .org accu_empty_successor_sampler + EPS_CODE_BYTES
    .set pop
