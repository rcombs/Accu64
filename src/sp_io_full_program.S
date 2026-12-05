    .section .text.accu_sp_io_program,"ax",@progbits
    .set noreorder
    .set noat
    .balign 32
    .globl accu_sp_io_prefix, accu_sp_io_reads, accu_sp_io_end

/* Copied into one private cached instruction buffer. The C driver inserts
 * the four issue slots, optional SYNC/NOP and first-read spacing. There are
 * no RDRAM accesses between the initial Count and the final status sample. */
accu_sp_io_prefix:
    lui     $t0,0xa404            /* SP_STATUS at +0x10 */
    lui     $t1,0xa408            /* SP_PC at +0 */
    lui     $t2,0xa400            /* SP DMEM and IMEM */
    lui     $v1,0x00aa
    ori     $v1,$v1,0xaaaa        /* SET_HALT, clear signals and IRQ, preserve BROKE */
    or      $t8,$zero,$zero
    nop
    mfc0    $t3,$9

accu_sp_io_reads:
    lw      $a1,0x10($t0)
    mfc0    $a2,$9
    lw      $a3,0x10($t0)
    mfc0    $t4,$9
    lw      $t5,0x10($t0)
    mfc0    $t6,$9
    lw      $t7,0x10($t0)
    mfc0    $t9,$9
    sw      $t3,0($a0)
    sw      $a2,4($a0)
    sw      $t4,8($a0)
    sw      $t6,12($a0)
    sw      $t9,16($a0)
    sw      $a1,20($a0)
    sw      $a3,24($a0)
    sw      $t5,28($a0)
    sw      $t7,32($a0)
    jr      $ra
     sw     $t8,36($a0)
accu_sp_io_end:
