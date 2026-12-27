#include "mi_init_delay_layout.h"

    .set push
    .set noreorder
    .set noat
    .section .rodata.mi_init_delay_code,"a",@progbits
    .balign 32
    .globl accu_mi_delay_code, accu_mi_delay_code_end

    /* a0 points to the DMEM result. a1 selects the survey or a measured visit.
       This entire image executes in KSEG1 SP DMEM with no RDRAM stack. */
accu_mi_delay_code:
    lui   $t0,0xa430
    lui   $t1,0xa3f0
    ori   $t1,$t1,8
    lui   $t2,0xa3f8
    ori   $t2,$t2,8
    li    $t3,DELAY_MASK
    li    $t4,DELAY_STAGE_WORD
    li    $t5,DELAY_BASE_WORD
    li    $t6,DELAY_WIRE
    ori   $t7,$zero,0x108f         # Clear both gates, carry length 15.
    ori   $t8,$zero,0x208f         # Select RDRAM registers, clear INIT.
    ori   $t9,$zero,0x020f
    ori   $v1,$zero,DELAY_VALUE_CONTROL
    beq   $a1,$v1,.Lvalue          # Baseline LW under the same selector.
     nop
    sw    $t8,0($t0)
    sync
    lw    $v0,0($t0)
    bne   $v0,$t9,.Lclose
     nop
    beqz  $a1,.Lsurvey
     nop

    /* The loader's normal write delay is 1, so this word needs no rotation.
       Keep read delay, acknowledgement and window fields at their boot values.
       Read every unicast slot before arming INIT. */
    ori   $v0,$zero,DELAY_SHAM
    move  $k1,$t5
    beq   $a1,$v0,.Lstage_scan
     nop
    sw    $t4,0($t2)
    sync
    move  $k1,$t4
.Lstage_scan:
    move  $a2,$t1
    addiu $a3,$a0,DELAY_STAGED
    ori   $v0,$zero,DELAY_CHIPS
    move  $v1,$zero
.Lstage:
    lw    $k0,0($a2)
    sw    $k0,0($a3)
    and   $k0,$k0,$t3
    xor   $k0,$k0,$k1
    or    $v1,$v1,$k0
    addiu $a2,$a2,0x800
    addiu $v0,$v0,-1
    bnez  $v0,.Lstage
     addiu $a3,$a3,4
    bnez  $v1,.Lrestore
     nop

    /* Use the observed MI command readback as the opening reference.
       Count stamps use VR4300 User's Manual §6.3.3 (half CPU rate). */
    ori   $v1,$zero,0x010f
    sw    $t7,0($t0)
    sync
    lw    $v0,0($t0)
    ori   $k0,$zero,0x000f
    bne   $v0,$k0,.Lrestore
     nop
    sw    $v1,0($t0)
    sync
    lw    $v0,0($t0)
    ori   $v1,$zero,0x008f
    bne   $v0,$v1,.Lrestore
     sw   $v0,0($a0)

    /* Branch-likely annuls the single SW on the matched sham. The MI LW
       is the first bus operation following the slot on either path. */
    andi  $v1,$a1,1
    mfc0  $a2,$9
    beql  $v1,$zero,.Lafter_store
     sw   $t6,0($t2)
.Lafter_store:
    lw    $a3,0($t0)
    mfc0  $v0,$9
    sw    $a2,4($a0)
    sw    $a3,8($a0)
    sw    $v0,12($a0)

    sltiu $v1,$a1,DELAY_VALUE
    bnez  $v1,.Lrestore
     nop
    /* Independently recover a clear opening for the readback if the
       tested write left INIT set. The immediate observation is retained. */
    andi  $v1,$a3,0x280
    beqz  $v1,.Lvalue
     nop
    sw    $t7,0($t0)
    sync
.Lvalue:
    lw    $a2,0($t0)
    mfc0  $a3,$9
    sw    $t8,0($t0)
    sync
    lw    $v0,0($t0)
    mfc0  $v1,$9
    sw    $a2,16($a0)
    sw    $a3,20($a0)
    sw    $v0,24($a0)
    sw    $v1,28($a0)
    bne   $v0,$t9,.Lrestore
     nop
    mfc0  $v1,$9
    lw    $a2,0($t1)                # First chip, DELAY, selector held.
    mfc0  $a3,$9
    sw    $t7,0($t0)
    sync
    lw    $k0,0($t0)
    mfc0  $k1,$9
    sw    $v1,32($a0)
    sw    $a2,36($a0)
    sw    $a3,40($a0)
    sw    $k0,44($a0)
    sw    $k1,48($a0)

.Lrestore:
    sw    $t8,0($t0)
    sync
    lw    $v0,0($t0)
    bne   $v0,$t9,.Lpark
     nop
.Lsurvey:
    /* Inspect the entire bus before choosing a restore. When every chip
       is staged, put them all back with one repeated broadcast. The
       RDRAM data sheets require a common write delay on the channel. */
    move  $a2,$t1
    addiu $a3,$a0,DELAY_RESTORED
    ori   $v1,$zero,DELAY_CHIPS
    move  $k1,$zero
    move  $t7,$zero
.Lprofile:
    lw    $v0,0($a2)
    sw    $v0,0($a3)
    and   $k0,$v0,$t3
    xor   $v0,$k0,$t4
    or    $k1,$k1,$v0
    xor   $v0,$k0,$t5
    or    $t7,$t7,$v0
    addiu $a2,$a2,0x800
    addiu $v1,$v1,-1
    bnez  $v1,.Lprofile
     addiu $a3,$a3,4
    beqz  $a1,.Lclose
     nop
    ori   $v0,$zero,DELAY_VALUE_CONTROL
    beq   $a1,$v0,.Lclose
     nop
    beqz  $t7,.Lclose
     andi $v0,$a1,0x30
    andi  $k0,$a1,0x20
    bnez  $k0,.Lpark
     or   $v0,$v0,$k1
    bnez  $v0,.Lindividual
     nop

    ori   $a1,$a1,0x10
    ori   $k1,$zero,0x210f
    sw    $k1,0($t0)
    sync
    lw    $k0,0($t0)
    ori   $k1,$zero,0x028f
    bne   $k0,$k1,.Lpark
     nop
    sw    $t6,0($t2)
    b     .Lrestore
     nop

.Lindividual:
    /* A partial or failed transition still needs a safe way back.
       Keep the fallback visible and recheck all four words together. */
    ori   $a1,$a1,0x20
    move  $a2,$t1
    ori   $v1,$zero,DELAY_CHIPS
.Lchip:
    lw    $v0,0($a2)
    and   $k0,$v0,$t3
    beq   $k0,$t5,.Lnext_chip
     andi $k0,$k0,0x38

    /* The sham leaves the staged write delay behind. Recover each chip
       according to its observed delay. RI sends at delay 1, so a chip
       still using delay 4 needs the half-rotated word and 16-byte repeat. */
    ori   $k1,$zero,8
    move  $v0,$t5
    beq   $k0,$k1,.Lrecover
     nop
    move  $v0,$t6
    ori   $k1,$zero,0x210f
    sw    $k1,0($t0)
    sync
    lw    $k0,0($t0)
    ori   $k1,$zero,0x028f
    bne   $k0,$k1,.Lpark
     nop
.Lrecover:
    sw    $v0,0($a2)
    sync
    sw    $t8,0($t0)
    sync
    lw    $k0,0($t0)
    bne   $k0,$t9,.Lpark
     nop
    lw    $v0,0($a2)
    and   $k0,$v0,$t3
    bne   $k0,$t5,.Lpark
     nop
.Lnext_chip:
    addiu $a2,$a2,0x800
    addiu $v1,$v1,-1
    bnez  $v1,.Lchip
     nop
    b     .Lrestore
     nop

.Lclose:
    ori   $t7,$zero,0x108f
    sw    $t7,0($t0)
    sync
    lw    $v0,0($t0)
    andi  $v1,$v0,0x280
    bnez  $v1,.Lclose
     nop
    sw    $v0,84($a0)
    andi  $a2,$a1,0xf
    beqz  $a2,.Lreturn
     nop
    ori   $v1,$zero,DELAY_VALUE_CONTROL
    beq   $a2,$v1,.Lreturn
     nop

    /* Make the first ordinary data write after a live register visit into
       an isolated repeat-sized sink. The probe's report, stack and other
       clients are still out of reach of a stale write repeat. */
    lw    $a2,DELAY_DRAIN_INPUT($a0)
    li    $a3,DELAY_DRAIN_TAG
    sw    $a3,0($a2)
    sync
    ori   $t1,$zero,DELAY_DRAIN_WORDS-1
    move  $t2,$zero
.Ldrain_check:
    addiu $a2,$a2,4
    lw    $v0,0($a2)
    xor   $v0,$v0,$a3
    sltiu $v0,$v0,1
    addu  $t2,$t2,$v0
    addiu $t1,$t1,-1
    bnez  $t1,.Ldrain_check
     nop
    sw    $t2,DELAY_TRAILING_WORDS($a0)
.Lreturn:
    srl   $a1,$a1,4
    jr    $ra
     sw   $a1,DELAY_RECOVERY($a0)
.Lpark:
    /* A failed recovery must never resume normal RDRAM traffic. Leave the
       gates clear and wait in SP for the console runner's cold power-off. */
    ori   $t7,$zero,0x108f
    sw    $t7,0($t0)
    sync
    b     .Lpark
     nop
accu_mi_delay_code_end:
    .set pop
