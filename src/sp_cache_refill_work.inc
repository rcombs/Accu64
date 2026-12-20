    .set noreorder
    .text
    .macro sample_slot slot
    addiu   $s1,$a2,-\slot
    bnez    $s1,.Lskip\@
     nop
    bnez    $a3,.Lread\@
     mfc0  $v0,$9
    b       .Lchecked\@
     move  $v1,$zero
.Lread\@:
    lw      $v1,0($a3)
    nop
.Lchecked\@:
    or      $v1,$v1,$zero
    mfc0    $s7,$9
.Lskip\@:
    .endm

    .macro aperture_slot slot, deadline
    addiu   $s1,$a2,-\slot
    bnez    $s1,.Ldone\@
     nop
.Lwait\@:
    mfc0    $s1,$9
    subu    $s1,$s1,$t9
    sltiu   $s1,$s1,\deadline
    bnez    $s1,.Lwait\@
     nop
    sample_slot \slot
.Ldone\@:
    .endm

    .macro refill_body name, aperture, relative=0
    .balign 32
    .globl \name
    .ent \name
\name:
    /* a0 selects six adjacent cache indices, a1 is the output record. */
    addiu   $sp,$sp,-32
    sw      $s0,0($sp)
    sw      $s1,4($sp)
    sw      $s2,8($sp)
    sw      $s3,12($sp)
    sw      $s4,16($sp)
    sw      $s5,20($sp)
    sw      $s6,24($sp)
    sw      $s7,28($sp)
    lui     $s6,0xa404
    ori     $s7,$zero,0x12d
    move    $s0,$zero
    mfc0    $t8,$9
#ifdef ACCU64_REFILL_VICTIMS
    .globl accu_sp_victims_release
accu_sp_victims_release:
#endif
    sw      $s7,16($s6)
    sync
    mfc0    $t9,$9

    /* No data stores through the timed burst. The companion may add
       one relaxed peripheral read, or its register-only control. */
1:
    mfc0    $t0,$9
    subu    $t0,$t0,$t9
    .if \relative
    sltu    $t0,$t0,$a2
    .else
    sltiu   $t0,$t0,176
    .endif
    bnez    $t0,1b
     nop

    .if \aperture
    sample_slot 0
    .endif
    .macro staged_load offset, before, after, slot
    mfc0    \before,$9
#ifdef ACCU64_REFILL_VICTIMS
    .if \slot == 1
    .globl accu_sp_victims_first_load
accu_sp_victims_first_load:
    .endif
#endif
    lw      $s1,\offset($a0)
    xor     $s0,$s0,$s1
    mfc0    \after,$9
    .if \aperture
    sample_slot \slot
    .endif
    .endm
    staged_load 0, $t0, $t1, 1
    staged_load 16, $t2, $t3, 2
    staged_load 32, $t4, $t5, 3
    staged_load 48, $t6, $t7, 4
    staged_load 64, $s2, $s3, 5
    staged_load 80, $s4, $s5, 6
    .purgem staged_load

    .if \relative
    /* Keep trace stores and CPU SP polls outside the overlap. */
2:
    mfc0    $a3,$9
    subu    $s1,$a3,$t9
    sltiu   $s1,$s1,1024
    bnez    $s1,2b
     nop
    sw      $a3,60($a1)
    .endif

    .if \aperture
    aperture_slot 7, 464
    aperture_slot 8, 544
    sw      $v0,60($a1)
    sw      $s7,64($a1)
    sw      $v1,68($a1)
    .endif

    sw      $t8,0($a1)
    sw      $t9,4($a1)
    sw      $t0,8($a1)
    sw      $t1,12($a1)
    sw      $t2,16($a1)
    sw      $t3,20($a1)
    sw      $t4,24($a1)
    sw      $t5,28($a1)
    sw      $t6,32($a1)
    sw      $t7,36($a1)
    sw      $s2,40($a1)
    sw      $s3,44($a1)
    sw      $s4,48($a1)
    sw      $s5,52($a1)
    sw      $s0,56($a1)
    lw      $s0,0($sp)
    lw      $s1,4($sp)
    lw      $s2,8($sp)
    lw      $s3,12($sp)
    lw      $s4,16($sp)
    lw      $s5,20($sp)
    lw      $s6,24($sp)
    lw      $s7,28($sp)
    jr      $ra
     addiu  $sp,$sp,32
#ifdef ACCU64_REFILL_VICTIMS
    .globl accu_sp_victims_cpu_end
accu_sp_victims_cpu_end:
#endif
    .end \name
    .endm

#ifdef ACCU64_REFILL_VICTIMS
    refill_body stage_refill_evictions_relative, 0, 1
#else
    refill_body stage_refill_evictions, 0
#endif
#ifdef ACCU64_REFILL_APERTURE
    refill_body stage_refill_aperture, 1
#endif

    .section .rodata.rsp_refill,"a",@progbits
    .balign 8
    .globl refill_program, refill_program_end
refill_program:
    lw      $8,0($0)                 /* Physical RDRAM donor. */
    lw      $9,4($0)                 /* Delay iterations before the single RD_LEN. */
    ori     $10,$0,0x380
    mtc0    $10,$0
    mtc0    $8,$1
    ori     $11,$0,319
    ori     $12,$0,0x400             /* Set SIG0 following the RD_LEN write. */
    ori     $13,$0,0x1000            /* Set SIG1 following the first clear read. */
    beqz    $9,2f
     move   $14,$0
1:
    addiu   $9,$9,-1
    bnez    $9,1b
     nop
2:
#ifdef ACCU64_REFILL_VICTIMS
    .globl refill_program_offer
refill_program_offer:
#endif
    mtc0    $11,$2
    mtc0    $12,$4
    mfc0    $15,$6
    sw      $15,8($0)
3:
    beqz    $15,4f
     nop
    addiu   $14,$14,1
    mfc0    $15,$6
    b       3b
     nop
4:
    mtc0    $13,$4
    sw      $14,12($0)
    mfc0    $8,$0
    mfc0    $9,$1
    mfc0    $10,$2
    sw      $8,16($0)
    sw      $9,20($0)
    sw      $10,24($0)
    break   0
refill_program_end:
