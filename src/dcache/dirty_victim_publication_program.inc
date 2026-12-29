    .section .rodata.dirty_victim_publication,"a",@progbits
    .balign 32
    .globl dvr_pub_image,dvr_pub_gate,dvr_pub_head_end,dvr_pub_read,dvr_pub_end
    .globl dvr_pub_return,dvr_pub_audit
dvr_pub_image:
    /* Branch to the tail at its installed PC after the NOP runway. */
    .word   0x10000000 | (((DVR_DEMAND + .Lpub_prepare-dvr_pub_read-4) / 4) & 0xffff)
     nop
.Lpub_runway:
    .space  20,0
    b       .Lpub_stamp
     nop
    .balign 32
.Lpub_stamp:
    mfc0    $t5,$9
    nop
    nop
    mfc0    $t6,$9
    nop
    nop
    nop
    nop
dvr_pub_gate:
    mfc0    $t7,$9
dvr_pub_head_end:
    /* Installation fills the NOP runway through the fixed demand PC. */
    .balign 32
dvr_pub_read:
    lw      $v0,0($s1)
    or      $v0,$v0,$zero
    mfc0    $t8,$9
    nop
    nop
    mfc0    $t9,$9
    nop
    nop
    mfc0    $v1,$9
    sw      $a1,DVR_PUB_EDGE($s0)
    sw      $a2,DVR_PUB_EDGE+4($s0)
    sw      $a0,DVR_PUB_RI($s0)
    sw      $t5,DVR_PUB_GATE($s0)
    sw      $t6,DVR_PUB_GATE+4($s0)
    sw      $t7,DVR_PUB_GATE+8($s0)
    sw      $t0,DVR_PUB_OFFER($s0)
    sw      $t1,DVR_PUB_OFFER+4($s0)
    sw      $t8,DVR_PUB_CLOSE($s0)
    sw      $t9,DVR_PUB_CLOSE+4($s0)
    sw      $v1,DVR_PUB_CLOSE+8($s0)
    sw      $v0,DVR_PUB_VALUE($s0)
    sw      $k0,DVR_PUB_PRIME($s0)
.Lpub_return:
dvr_pub_return:
    ld      $s0,0($sp)
    ld      $s1,8($sp)
.Lpub_restore_tail:
    ld      $s2,16($sp)
    ld      $s3,24($sp)
    ld      $s4,32($sp)
    ld      $s5,40($sp)
    jr      $ra
     daddiu $sp,$sp,48

.Lpub_prepare:
    daddiu  $sp,$sp,-48
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)
    move    $s0,$a0
    lw      $s1,DVR_PUB_PLAN_TARGET($a1)
    lw      $s2,DVR_PUB_PLAN_ORIGIN($a1)
    lw      $a3,DVR_PUB_PLAN_PHASE($a1)
    lw      $s4,DVR_PUB_PLAN_LEN($a1)
    lw      $s3,DVR_PUB_PLAN_PRIME($a1)
    lui     $s5,0xa404
    li      $t0,HCM_CODE
    addiu   $t1,$t0,DVR_DEMAND+dvr_pub_end-dvr_pub_read
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop

    lui     $v0,0xa470
    lui     $t6,1
    mfc0    $t0,$9
    lw      $t1,16($v0)
    addiu   $v1,$t0,20000
2:  mfc0    $a1,$9
    lw      $a0,16($v0)
    mfc0    $a2,$9
    xor     $t5,$t1,$a0
    and     $t5,$t5,$a0
    and     $t5,$t5,$t6
    bnez    $t5,3f
     subu   $t5,$a2,$v1
    bltz    $t5,2b
     move   $t1,$a0
    b       .Lpub_return
     nop
3:  lw      $k0,0($s3)          /* Last data access before RD_LEN. */
    addiu   $t3,$a2,384
4:  mfc0    $t2,$9
    subu    $t2,$t2,$t3
    bltz    $t2,4b
     nop
    li      $t9,HCM_CODE+.Lpub_runway-dvr_pub_image+20
    accu_count_phase_jump $s2

/* Register scopes replace the first two restore instructions with a
   branch here. The address audit starts after the last Count tap. */
dvr_pub_audit:
    mfc0    $t6,$28
    mfc0    $t7,$29
    li      $t0,HCM_CODE
    addiu   $t0,$t0,.Lpub_stamp-dvr_pub_image
    li      $t1,HCM_CODE+DVR_DEMAND+32
    li      $t2,((HCM_CODE&0x1ffff000)>>4)|0x80
    li      $t3,0x0fffff80
    move    $t4,$zero
5:  cache   0x04,0($t0)
    addiu   $t0,$t0,32
    nop
    mfc0    $a0,$28
    and     $a0,$a0,$t3
    xor     $a0,$a0,$t2
    bne     $t0,$t1,5b
     or     $t4,$t4,$a0
    sw      $t4,DVR_PUB_PRIME+4($s0)
    mtc0    $t6,$28
    mtc0    $t7,$29
    ld      $s0,0($sp)
    b       .Lpub_restore_tail
     ld     $s1,8($sp)
    .balign 32
dvr_pub_end:
