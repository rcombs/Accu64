#include "ri_strobe_admission_layout.h"

    .set noreorder
    .set noat
    .section .rodata.accu64.after_scopes.final.5.ri_strobe_admission,"a",@progbits
    .balign 32
    .globl rsa_image,rsa_end,rsa_op,rsa_sham

/* a0 = uncached trace, a1 = timed port, a2 = uncached prime,
   a3 = common displaced-row reset address. */
rsa_image:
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
    sd      $s8,72($sp)
    move    $s0,$a0
    move    $s1,$a1
    move    $s2,$a2
    move    $s8,$a3
    lw      $s3,RSA_GOAL($a0)
    lw      $s4,RSA_HALF($a0)
    bal     1f
     nop
1:  addiu   $t0,$ra,rsa_image-1b
    addiu   $t1,$ra,rsa_end-1b
2:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,2b
     nop

    b       .Lbefore
     nop
    nop
.Lreset:
    /* Give every arm the same target-chip history before the prime,
       including the arm whose prime goes to a different device. */
    lw      $s8,0($s8)
    or      $s8,$s8,$zero

    /* The prime is the last bus access before the single timed
       instruction. Both the prime and the opening have fixed gates.
       VR4300 UM §§4.6.7, 6.3.3 and 12.5.4. */
    addiu   $v0,$s3,-RSA_PRIME_LEAD
    bal     .Lgate
     move   $v1,$s4
    mfc0    $s5,$9
    lw      $s6,0($s2)
    or      $s6,$s6,$zero
    mfc0    $s7,$9
    move    $v0,$s3
    bal     .Lgate
     move   $v1,$s4

    mfc0    $t4,$9
    nop
    nop
    mfc0    $t5,$9
    nop
    nop
    nop
    nop
    mfc0    $t6,$9
rsa_op:
    lw      $t3,0($s1)
    or      $t3,$t3,$zero
    mfc0    $t7,$9
    nop
    nop
    mfc0    $t8,$9
    nop
    nop
    mfc0    $t9,$9

    /* The load bracket is complete. Observe BANK before the host-side
       validation and trace copies can consume the rest of the line. */
    addiu   $v0,$a3,RSA_WITNESS_LAG
    bal     .Lgate
     move   $v1,$zero
    mfc0    $t0,$9
    lw      $t1,0($a2)
    mfc0    $t2,$9
    sw      $t0,RSA_AFTER_LO($s0)
    sw      $t2,RSA_AFTER_HI($s0)
    sw      $t1,RSA_AFTER_RI($s0)

    sw      $t4,RSA_STAMPS+0($s0)
    sw      $t5,RSA_STAMPS+4($s0)
    sw      $t6,RSA_STAMPS+8($s0)
    sw      $t7,RSA_STAMPS+12($s0)
    sw      $t8,RSA_STAMPS+16($s0)
    sw      $t9,RSA_STAMPS+20($s0)
    sw      $t3,RSA_VALUE($s0)
    sw      $s6,RSA_PRIME($s0)
    sw      $s5,RSA_PRIME_LO($s0)
    sw      $s7,RSA_PRIME_HI($s0)
    lui     $v0,%hi(RSA_PRIME_WORD)
    addiu   $v0,$v0,%lo(RSA_PRIME_WORD)
    xor     $v0,$v0,$s8
    sltu    $v0,$zero,$v0
    b       .Lreturn
     sll    $v0,$v0,1

/* Schedule the next instruction after BAL at the requested Count
   half. The first tap to that instruction spans 21 CPU clocks. */
.Lgate:
    mfc0    $t0,$9
    nop
    nop
    mfc0    $t1,$9
    subu    $t1,$t1,$t0
    addiu   $t1,$t1,-1
    subu    $t0,$v0,$t0
    sll     $t0,$t0,1
    addu    $t0,$t0,$v1
    subu    $t0,$t0,$t1
    addiu   $t0,$t0,-21
    bltz    $t0,.Lbad
     andi   $t1,$t0,1
    srl     $t0,$t0,1
    beqz    $t1,1f
     nop
    nop
1:  bnez    $t0,1b
     addiu  $t0,$t0,-1
    jr      $ra
     nop
.Lbad:
    li      $v0,1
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
    ld      $s8,72($sp)
    jr      $ra
     addiu  $sp,$sp,80

.Lbefore:
    /* Warm the entire copied path before watching BANK. The earlier
       bracket is still before the common displaced-row reset. */
    lw      $s5,RSA_OFFSET($s0)
    addiu   $s5,$s5,-RSA_ISSUE_SLOT
    sra     $s5,$s5,1
    subu    $s5,$s3,$s5
    li      $a2,0xa4700010
    lw      $a3,RSA_BANK($s0)
    move    $a1,$zero
.Lbefore_wait:
    addiu   $v0,$s5,-RSA_WITNESS_LEAD
    mfc0    $t0,$9
    subu    $t0,$v0,$t0
    slti    $t0,$t0,48
    /* Commit to the timed visit only after the warmed worker can still
       reach its first gate. A busy return from the previous visit can
       move this setup to the next line without dropping a sample. */
    bnez    $t0,.Lshift_line
     nop
    bal     .Lgate
     move   $v1,$zero
    mfc0    $s6,$9
    lw      $t2,0($a2)
    mfc0    $s7,$9
    srl     $t3,$t2,16
    andi    $t3,$t3,1
    xori    $t3,$t3,1
    /* Allow one additional line to select the requested direction.
       Use the independently observed polarity at the scheduled line. */
    beq     $t3,$a3,.Lbefore_save
     nop
    bnez    $a1,.Lbefore_save
     nop
    li      $a1,1
.Lshift_line:
    addiu   $s3,$s3,RSA_LINE_PERIOD
    addiu   $s5,$s5,RSA_LINE_PERIOD
    lw      $t0,RSA_LINE($s0)
    addiu   $t0,$t0,1
    sw      $t0,RSA_LINE($s0)
    b       .Lbefore_wait
     sw     $s3,RSA_GOAL($s0)
.Lbefore_save:
    sw      $t3,RSA_BANK($s0)
    sw      $s6,RSA_BEFORE_LO($s0)
    sw      $s7,RSA_BEFORE_HI($s0)
    sw      $t2,RSA_BEFORE_RI($s0)
    move    $a3,$s5
    bal     .Lreset_link
     move   $v1,$s4
.Lreset_link:
    addiu   $ra,$ra,.Lreset-.Lreset_link
    b       .Lgate
     addiu  $v0,$s3,-RSA_RESET_LEAD
    .balign 32
rsa_end:
rsa_sham:
    or      $t3,$s6,$zero
