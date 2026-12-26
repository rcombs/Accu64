#include "contention/idle_ring_prefix_layout.h"
#include "cpu/count_phase_gate.inc"

    .set push
    .set noreorder
    .set noat

    .macro read_bank lo,hi,ri
    mfc0    \lo,$9
    lw      \ri,0($s1)
    mfc0    \hi,$9
    .endm

    .macro ring_loads count,pad
    .rept \count/2
    lw      $t0,0($t0)
    .endr
    .if \pad
    addiu   $t3,$t3,-1
    nop
    nop
    .endif
    .rept \count/2
    lw      $t0,0($t0)
    .endr
    .endm

    .macro prefix_image name,unroll,pad
    .section .rodata.\name,"a",@progbits
    .balign 32
    .globl \name,\name\()_loop,\name\()_tail,\name\()_return
\name:
    addiu   $sp,$sp,-72
    sd      $ra,0($sp)
    sd      $s0,8($sp)
    sd      $s1,16($sp)
    sd      $s2,24($sp)
    sd      $s3,32($sp)
    sd      $s4,40($sp)
    sd      $s5,48($sp)
    sd      $s6,56($sp)
    sd      $s7,64($sp)
    move    $s0,$a0
    li      $s1,0xa4700010
    move    $s2,$a2
    lw      $s3,IRP_ORIGIN($s0)
    lw      $s4,IRP_LEAD($s0)
    lw      $s7,IRP_TRIPS($s0)
    addiu   $t0,$s2,IRP_CODE_BYTES
1:  cache   0x14,0($a2)
    addiu   $a2,$a2,32
    bne     $a2,$t0,1b
     nop
    move    $t0,$s0
    addiu   $t1,$s0,IRP_LIVE_BYTES
2:  lw      $t2,0($t0)
    addiu   $t0,$t0,16
    bne     $t0,$t1,2b
     nop

    read_bank $k0,$k1,$t8
    addiu   $v0,$s0,IRP_PRE
    /* Start with a falling BANK, so the fourth recorded edge rises. */
3:  bal     .Ledge\@
     nop
    sll     $t5,$t8,15
    bltz    $t5,3b
     nop
    addiu   $a2,$zero,IRP_EDGES-1
4:  bal     .Ledge\@
     addiu  $v0,$v0,IRP_EDGE_BYTES
    addiu   $a2,$a2,-1
    bnez    $a2,4b
     nop

    /* Last transition midpoint plus the requested age, as in RCS1.
       Fourteen CPU clocks separate the last poll and opening stamp. */
    addu    $s6,$t2,$s4
    addiu   $s6,$s6,-7
    ori     $t1,$zero,1
    sw      $t1,IRP_STAGE($s0)
    move    $t0,$a1
    ori     $a3,$zero,IRP_PHASE
    addiu   $t9,$s2,.Lrunway\@-\name+20
    accu_count_phase_jump $s3
.Lrunway\@:
    .rept 5
    nop
    .endr
    b       .Lpoll\@
     nop
    .balign 32
.Lpoll\@:
    mfc0    $v0,$9
    nop
    subu    $v0,$v0,$s6
    nop
    bltz    $v0,.Lpoll\@
     nop
    /* VR4300 UM §6.3.3. These triplets retain both Count halves.
       The last opening stamp keeps the original three intervening
       instruction slots before the ring's first dependent LW. */
    mfc0    $a2,$9
    nop
    nop
    mfc0    $a3,$9
    nop
    nop
    nop
    nop
    mfc0    $t6,$9
    nop
    nop
    move    $t2,$s7
\name\()_loop:
    ring_loads \unroll,\pad
    addiu   $t2,$t2,-1
    bnez    $t2,\name\()_loop
     nop
\name\()_tail:
    ring_loads \unroll,\pad
    /* Room for an installed close after the very last tail load. */
    .space 48

    /* Keep the post-train reader and edge poll at the same I-cache
       locations in all three installed images. */
    .org \name+0x340
\name\()_return:
    read_bank $k0,$k1,$t8
    sw      $k0,IRP_INITIAL($s0)
    sw      $k1,IRP_INITIAL+4($s0)
    sw      $t8,IRP_INITIAL+8($s0)
    sw      $a2,IRP_OPEN($s0)
    sw      $a3,IRP_OPEN+4($s0)
    sw      $t6,IRP_OPEN+8($s0)
    sw      $t3,IRP_CLOSE($s0)
    sw      $t4,IRP_CLOSE+4($s0)
    sw      $t5,IRP_CLOSE+8($s0)
    sw      $t0,IRP_FINAL($s0)
    sw      $t2,IRP_LEFT($s0)
    addiu   $v0,$s0,IRP_POST
    addiu   $a2,$zero,IRP_EDGES
5:  bal     .Ledge\@
     nop
    addiu   $a2,$a2,-1
    bnez    $a2,5b
     addiu  $v0,$v0,IRP_EDGE_BYTES
    ori     $t1,$zero,2
    sw      $t1,IRP_STAGE($s0)
.Ldone\@:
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
     addiu  $sp,$sp,72

    /* Each successful edge keeps both raw RI reads. Between transitions
       all polling uses the same warmed instruction path. */
.Ledge\@:
    mfc0    $v1,$9
    addiu   $v1,$v1,24000
    .balign 32
6:  read_bank $t0,$t1,$t4
    xor     $t5,$t8,$t4
    sll     $t5,$t5,15
    bltz    $t5,7f
     subu   $t5,$t1,$v1
    move    $k0,$t0
    move    $k1,$t1
    bltz    $t5,6b
     move   $t8,$t4
    b       .Ldone\@
     nop
7:  sw      $k0,0($v0)
    sw      $k1,4($v0)
    sw      $t8,8($v0)
    sw      $t0,12($v0)
    sw      $t1,16($v0)
    sw      $t4,20($v0)
    subu    $t2,$t1,$k0
    srl     $t2,$t2,1
    addu    $t2,$t2,$k0
    move    $k0,$t0
    move    $k1,$t1
    jr      $ra
     move   $t8,$t4
    .org \name+IRP_CODE_BYTES
    .endm

    prefix_image irp_ring16,16,0
    prefix_image irp_ring32,32,0
    prefix_image irp_ring_padded,32,1

    .section .rodata.irp_close_image,"a",@progbits
    .balign 4
    .globl irp_close_image,irp_close_jump,irp_close_end
irp_close_image:
    or      $t0,$t0,$zero
    mfc0    $t3,$9
    nop
    nop
    mfc0    $t4,$9
    nop
    nop
    mfc0    $t5,$9
irp_close_jump:
    nop                             /* Installed J to the post-train reader. */
    nop
irp_close_end:
    .set pop
