    .set noreorder
    .section .rodata.rdp_title_launch_image,"a",@progbits
    .balign 32
    .globl rdp_title_launch_image,rdp_title_launch_end
rdp_title_launch_image:
    /* a0: Count gate, a1/a2: START/END, a3: four Count stamps.
       Keep the entire release and completion observation in this image. */
    move    $v1,$ra
    bal     1f
     nop
1:  addiu   $t0,$ra,rdp_title_launch_image-1b
    addiu   $t1,$t0,rdp_title_launch_end-rdp_title_launch_image
2:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,2b
     nop
    sync
    lui     $t0,0xa410
    lui     $t1,0xa430
    mfc0    $t2,$9
    subu    $t3,$t2,$a0
    bgez    $t3,.Llate
     nop
3:  mfc0    $t2,$9
    subu    $t3,$t2,$a0
    bltz    $t3,3b
     nop
    sw      $a1,0($t0)
    mfc0    $t4,$9
    sw      $a2,4($t0)
    sync
    mfc0    $t5,$9
    move    $t6,$t5
    lui     $t9,0xb                  /* About 15 ms in Count. */
4:  mfc0    $t2,$9
    lw      $t3,8($t1)
    mfc0    $t7,$9
    andi    $t8,$t3,0x20
    bnez    $t8,.Lcomplete
     subu   $t3,$t7,$t5
    sltu    $t3,$t3,$t9
    bnez    $t3,4b
     move   $t6,$t2
    jr      $v1
     ori    $v0,$zero,2
.Lcomplete:
    sw      $t4,0($a3)
    sw      $t5,4($a3)
    sw      $t6,8($a3)
    sw      $t7,12($a3)
    jr      $v1
     ori    $v0,$zero,1
.Llate:
    jr      $v1
     move   $v0,$zero
    .balign 32
rdp_title_launch_end:
