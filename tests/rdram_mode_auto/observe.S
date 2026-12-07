    .set noreorder
    .set nomacro
    .section .rodata.mode_observer,"a",@progbits
    .balign 32

    # Executed through CPU KSEG1 IMEM. Every record and operand stays
    # in DMEM or a GPR until the final restoring MODE write completes.
    .macro count dest
    mfc0  \dest,$9
    nop
    nop
    .endm

    .macro after base, delay
.Lafter\@:
    count $t7
    subu  $t8,$t7,\base
    sltiu $t8,$t8,\delay
    bne   $t8,$zero,.Lafter\@
     nop
    .endm

    .macro sample lo,hi,value,read=1,address=$a0
    count $t5
    sw    $t1,0($t0)
    sync
    .if \read
    lw    $t7,0(\address)
    .else
    or    $t7,$zero,$zero
    .endif
    sw    $t2,0($t0)
    sync
    count $t6
    sw    $t5,\lo($a1)
    sw    $t6,\hi($a1)
    sw    $t7,\value($a1)
    .endm

    .globl mode_observer, mode_observer_end
mode_observer:
    lui   $t0,0xa430
    ori   $t1,$a3,0x2000
    ori   $t2,$a3,0x1000
2:
    lw    $t9,0($a1)
    lw    $t3,4($a1)
    count $t5
    beq   $t9,$zero,3f
     nop
    sw    $t9,0($a0)
    sync
3:
    count $t6
    sw    $t5,8($a1)
    sw    $t6,12($a1)
#ifdef ACCU64_AUTO_SETTLE
    sltiu $t8,$t3,2
    beq   $t8,$zero,.Lsettle
     or   $t4,$t6,$zero
#endif
    after $t6,512
    sample 16,20,24
    sample 28,32,36
    andi  $t3,$t3,1
    beq   $t3,$zero,4f
     nop
    after $t6,4096
    sample 40,44,48
4:
    addiu $a2,$a2,-1
    bne   $a2,$zero,2b
     addiu $a1,$a1,52
    jr    $ra
     nop
#ifdef ACCU64_AUTO_SETTLE
.Lsettle:
    # The late read uses one deadline measured from write completion.
    addiu $t8,$t3,-2
    beq   $t8,$zero,.Llate
     nop
#ifdef ACCU64_AUTO_ACCESS
    # Select the operand before waiting so the gated loads use the
    # same instruction and gate sequence. Selectors are 0x800 apart.
    or    $v0,$a0,$zero
    addiu $t8,$t3,-5
    beq   $t8,$zero,.Ldevtype
     nop
    addiu $t8,$t3,-6
    bne   $t8,$zero,.Learly
     nop
    andi  $v0,$a0,0x1800
    sll   $v0,$v0,10
    lui   $t8,0xa010
    ori   $t8,$t8,0x1000
    or    $v0,$v0,$t8
    b     .Learly
     nop
.Ldevtype:
    addiu $v0,$a0,-12
.Learly:
    after $t4,512
    addiu $t8,$t3,-4
    beq   $t8,$zero,.Lgate
     nop
    sample 16,20,24,1,$v0
#else
    after $t4,512
    addiu $t8,$t3,-3
    bne   $t8,$zero,.Lgate
     nop
    sample 16,20,24
#endif
    b     .Llate
     nop
.Lgate:
    sample 16,20,24,0
.Llate:
    after $t4,1024
    sample 28,32,36
    b     4b
     nop
#endif
mode_observer_end:
