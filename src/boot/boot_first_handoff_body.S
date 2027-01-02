    .pushsection .rodata.boot_first_handoff,"a",@progbits
    .set push
    .set noreorder
    .set noat

    /* Synthetic copy envelope. The cartridge bytes are inert data. The
       terminal jump targets the preinstalled stub below the destination. */
    .globl bfh_start, bfh_start_end, bfh_worker, bfh_worker_end, bfh_limit
bfh_start:
    addiu   $t8,$a1,0x64
1:  lw      $t0,0x24($t7)
    sw      $t0,-0x40($t7)
    bne     $t7,$t8,1b
     addiu  $t7,$t7,4
    lui     $t1,0xa400
    lui     $t2,0xb000
    jr      $t1
bfh_limit:
     addiu  $t3,$t2,0xfc0
bfh_start_end:

bfh_worker:
1:  lw      $t0,0x1040($t2)
    sw      $t0,0x40($t1)
    addiu   $t2,$t2,4
    bne     $t2,$t3,1b
     addiu  $t1,$t1,4
    move    $t7,$zero
    addiu   $t7,$zero,0x40
    addiu   $t8,$a1,0x28
    jr      $t8
     nop
bfh_worker_end:

    .globl bfh_exit, bfh_exit_end, bfh_tap, bfh_run, bfh_run_end
bfh_exit:
    mfc0    $t5,$9
    sync
    mfc0    $t6,$9
    jr      $a2
     nop
bfh_exit_end:
bfh_tap:
    mfc0    $t4,$9

bfh_run:
    move    $a3,$ra
    bal     1f
     nop
1:  addiu   $a2,$ra,2f-1b
    addiu   $t7,$a1,0x40
    addiu   $t9,$a1,0x3c
    move    $t4,$zero
    mfc0    $v0,$9
    jr      $t9
     nop
2:  mfc0    $v1,$9
    sw      $v0,0($a0)
    sw      $t4,4($a0)
    sw      $t5,8($a0)
    sw      $t6,12($a0)
    sw      $v1,16($a0)
    sw      $t1,20($a0)
    jr      $a3
     sw    $t2,24($a0)
bfh_run_end:

    /* The write slot follows exactly three uncached SP instruction
       fetches. Count consumption follows VR4300 UM §§6.3.3–6.3.4. */
    .globl bfh_short, bfh_short_end, bfh_short_slot, bfh_short_ops
bfh_short:
    mfc0    $t0,$9
    nop
    nop
bfh_short_slot:
    mtc0    $zero,$9
    mfc0    $t1,$9
    mfc0    $t2,$9
    mfc0    $t3,$9
    sw      $t0,0($a0)
    sw      $t1,4($a0)
    sw      $t2,8($a0)
    jr      $ra
     sw    $t3,12($a0)
bfh_short_end:
bfh_short_ops:
    mtc0    $zero,$9
    mtc0    $a1,$11
    nop

    .set pop
    .popsection
