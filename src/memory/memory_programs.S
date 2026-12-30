#include "memory.h"
#include "contention/idle_ring_layout.h"
#include "rdram/sru_refresh_poll.inc"
    .set noreorder
    .set noat

    /* Leaf routines: no stack/data accesses in the timing bracket other than
     * the tested accesses. Preparation is in assembly so the C caller cannot
     * displace the carefully prepared lines before the first timed load.
     * t0=data, t1=last read/store value, t6/t7=Count, a0=sample. */
    .macro begin_sample name, fetch=0
    .section .text.\name,"ax",@progbits
    .p2align 5
    .globl \name
    .ent \name
\name:
    .if !\fetch
      /* Refresh setup between the dry and scored calls can evict runner
       * lines. Fill this leaf after that setup, before preparing data. */
      lui $t4,%hi(\name)
      addiu $t4,$t4,%lo(\name)
      lui $t5,%hi(18f)
      addiu $t5,$t5,%lo(18f)
17:
      cache 0x14,0($t4)
      addiu $t4,$t4,32
      sltu $t2,$t4,$t5
      bnez $t2,17b
       nop
    .endif
    lw $t0,MEM_DATA($a0)
    lw $t2,MEM_PREP($a0)
    lw $t3,MEM_VICTIM($a0)
    .if \fetch
      /* Warm the complete copied routine after the last C call. Its
       * head, body and tail have disjoint I-cache indices. */
      or $t4,$t0,$zero
      addiu $t5,$t0,MEM_FETCH_IMAGE_BYTES
17:
      cache 0x14,0($t4)
      addiu $t4,$t4,32
      bne $t4,$t5,17b
       nop
      beqz $t2,4f
       addiu $t4,$t0,MEM_FETCH_BODY
      ori $t5,$zero,32
1:
      cache 0x10,0($t4)
      addiu $t5,$t5,-1
      bnez $t5,1b
       addiu $t4,$t4,32
4:
    .else
      ori $t4,$zero,MEM_UNCACHED
      beq $t2,$t4,4f
       or $t4,$t0,$zero
      ori $t5,$zero,64
1:
      /* Use Index Write Back Invalidate (VR4300 manual ch. 16, CACHE).
       * A hit operation leaves unrelated dirty tags for the timed load to evict. */
      cache 0x01,0($t4)
      bnez $t2,2f
       nop
      lw $t1,0($t4)     /* HIT: target present and clean. */
2:
      sltiu $t8,$t2,MEM_CLEAN
      bnez $t8,3f
       nop
      cache 0x15,0($t3)
      lw $t1,0($t3)     /* CLEAN/DIRTY: same-index victim, target absent. */
      ori $t8,$zero,MEM_DIRTY
      bne $t2,$t8,3f
       nop
      sw $t1,0($t3)     /* Same value; only the dirty state differs. */
3:
      addiu $t3,$t3,16
      addiu $t5,$t5,-1
      bnez $t5,1b
       addiu $t4,$t4,16
4:
    .endif
    sync
    lw $t2,MEM_LOCK($a0)
    beqz $t2,14f
     nop
    /* Read-only refresh synchronization. Require a witnessed 0 -> 1 bank
     * transition; starting with bank 1 must first observe bank 0. No RI
     * writes, Count reset, or assumed refresh period. a1 holds the start
     * timestamp of the last read which could still have observed bank 0. */
    lui $t9,0xa470
    lui $t3,1
    ori $t2,$zero,65535
    or $a2,$zero,$zero
    mfc0 $a1,$9
    nop
    nop
9:
    mfc0 $t6,$9
    nop
    nop
    lw $t4,16($t9)
    and $t4,$t4,$t3
    mfc0 $t7,$9
    nop
    nop
    bnez $t4,10f
     nop
    ori $a2,$zero,1
    b 11f
     nop
10:
    bnez $a2,12f
     nop
11:
    or $a1,$t6,$zero
    addiu $t2,$t2,-1
    bnez $t2,9b
     nop
    ori $t2,$zero,1
    sw $t2,MEM_EDGE_FAIL($a0)
    jr $ra
     nop
12:
    sw $a1,MEM_EDGE_LO($a0)
    sw $t7,MEM_EDGE_HI($a0)
14:
    lui $t9,0xa404
    lw $t2,MEM_DMA($a0)
    beqz $t2,6f
     lui $t3,(MEM_DMA_LEN >> 16)
    ori $t3,$t3,(MEM_DMA_LEN & 0xffff)
    ori $t4,$zero,1
    bne $t2,$t4,5f
     nop
    b 6f
     sw $t3,8($t9)    /* SP read from RDRAM. */
5:
    sw $t3,12($t9)    /* SP write to disjoint RDRAM. */
6:
    lw $t2,MEM_TRIGGER($a0)
    beqz $t2,15f
     nop
    lw $t3,MEM_VALUE($a0)
    sw $t3,0($t2)
15:
    lw $t9,MEM_BUSY_ADDR($a0)
    lw $t8,0($t9)        /* Same MMIO witness in control and treatment. */
    /* Delay AFTER the MMIO read: bus synchronization must not erase the
     * intended CPU phase sweep immediately before the first Count stamp. */
    lw $t2,MEM_DELAY($a0)
    beqz $t2,8f
     nop
7:
    addiu $t2,$t2,-1
    nop
    nop
    bnez $t2,7b
     nop                 /* Five cycles: coprime with Count /2 and RCP /3. */
8:
    lui $t1,%hi(MEM_STORE)
    ori $t1,$t1,%lo(MEM_STORE)
    mfc0 $t6,$9
    nop
    nop
    .endm

    .macro end_sample name
    sync                 /* NOP on VR4300; does not prove buffer completion. */
    mfc0 $t7,$9
    nop
    nop
    lw $t2,0($t9)
    subu $v0,$t7,$t6
    sw $v0,MEM_ELAPSED($a0)
    sw $t1,MEM_FINAL($a0)
    sw $t8,MEM_BUSY_PRE($a0)
    sw $t2,MEM_BUSY_POST($a0)
    sw $t6,MEM_START($a0)
    jr $ra
     nop
18:
    .end \name
    .endm

    begin_sample accu_memory_load
    .rept 64
      lw $t0,0($t0)
    .endr
    or $t1,$t0,$zero
    end_sample accu_memory_load

    .macro dependent_ring unroll
16:
    .rept \unroll
      lw $t0,0($t0)
    .endr
    addiu $t2,$t2,-1
    bnez $t2,16b
     nop
    or $t1,$t0,$zero
    .endm

    /* SI's short RDRAM transfer need not remain busy at the end: this hot
     * loop brackets its complete transfer with 4096 dependent CPU loads. */
    begin_sample accu_memory_load_long
    ori $t2,$zero,256
    dependent_ring 16
    end_sample accu_memory_load_long

    /* Position-independent idle-ring image. a0=row, a1=KSEG1 ring,
     * a2=lead, a3=cached image. Keep the first Count and the first load
     * at the same offsets as accu_memory_load_long. */
    .macro idle_ring_image name, unroll
    .section .rodata.\name,"a",@progbits
    .p2align 5
    .global \name
\name:
    move $t0,$a1
    move $t4,$a3
    addiu $t5,$a3,IRR_IMAGE_BYTES
1:  cache 0x14,0($t4)
    addiu $t4,$t4,32
    bne $t4,$t5,1b
     nop
    sru_refresh_poll
    bnez $v1,2f
     move $a1,$v0
    sw $t7,IRR_EDGE_HI($a0)
    jr $ra
     sw $zero,IRR_RAN($a0)
2:  move $a3,$t7
    /* VR4300 User's Manual §6.3.3, Count advances every two CPU cycles. */
8:  mfc0 $t3,$9
    subu $t3,$t3,$a3
    sltu $t3,$t3,$a2
    bnez $t3,8b
     nop
    b .Lring_open\@
     nop
    .org 0x184
.Lring_open\@:
    mfc0 $t6,$9
    nop
    nop
    .org IRR_TRIP_WORD
    ori $t2,$zero,256        /* The installer replaces only this immediate. */
    dependent_ring \unroll
    sync
    mfc0 $t7,$9
    nop
    nop
    mfc0 $t3,$9
    lw $t4,16($t9)           /* Read BANK only after timing has closed. */
    mfc0 $t5,$9
    sw $a1,IRR_EDGE_LO($a0)
    sw $a3,IRR_EDGE_HI($a0)
    sw $t6,IRR_START($a0)
    sw $t7,IRR_END($a0)
    sw $t1,IRR_FINAL($a0)
    sw $t2,IRR_LEFT($a0)
    sw $t3,IRR_CLOSE_LO($a0)
    sw $t5,IRR_CLOSE_HI($a0)
    sw $t4,IRR_CLOSE_RI($a0)
    ori $v0,$zero,1
    jr $ra
     sw $v0,IRR_RAN($a0)
    .org IRR_IMAGE_BYTES
    .endm

    idle_ring_image accu_idle_ring_16,16
    idle_ring_image accu_idle_ring_32,32

    /* a0: cached edge records, a1: cached sampler image. */
    .section .rodata.accu_idle_ring_cadence,"a",@progbits
    .p2align 5
    .global accu_idle_ring_cadence
accu_idle_ring_cadence:
    move $t4,$a1
    addiu $t5,$a1,IRR_CADENCE_BYTES
1:  cache 0x14,0($t4)
    addiu $t4,$t4,32
    bne $t4,$t5,1b
     nop

    /* Warm every line of the result array, even when it straddles
       cache lines. The poll has no stack, result or caller accesses. */
    move $t4,$a0
    addiu $a1,$a0,IRR_EDGES * IRR_EDGE_BYTES
2:  lw $t6,0($t4)
    addiu $t4,$t4,16
    bne $t4,$a1,2b
     nop
    lw $t6,-4($a1)
    lui $a2,0xa470
    lui $a3,1
    li $v1,IRR_CADENCE_TIMEOUT
    move $v0,$zero
    mfc0 $t7,$9

    /* Start a new bracket after publishing each completed edge. */
3:  mfc0 $t0,$9
    lw $t1,16($a2)
4:  mfc0 $t4,$9
    lw $t5,16($a2)
    mfc0 $t3,$9
    xor $t6,$t1,$t5
    and $t6,$t6,$a3
    bnez $t6,5f
     subu $t6,$t3,$t7
    move $t0,$t4
    move $t1,$t5
    sltu $t6,$t6,$v1
    bnez $t6,4b
     nop
    jr $ra
     nop

5:  sw $t0,0($a0)
    sw $t3,4($a0)
    sw $t5,8($a0)
    addiu $a0,$a0,IRR_EDGE_BYTES
    addiu $v0,$v0,1
    beq $a0,$a1,6f
     sltu $t6,$t6,$v1
    bnez $t6,3b
     nop
6:  jr $ra
     nop
    .org IRR_CADENCE_BYTES

    begin_sample accu_memory_alu
    .rept 64
      or $t0,$t0,$zero
    .endr
    or $t1,$t0,$zero
    end_sample accu_memory_alu

    begin_sample accu_memory_read
    .set offset,0
    .rept 64
      lw $t1,offset($t0)
      .set offset,offset+4
    .endr
    end_sample accu_memory_read

    begin_sample accu_memory_store
    .set offset,0
    .rept 64
      sw $t1,offset($t0)
      .set offset,offset+4
    .endr
    end_sample accu_memory_store

    begin_sample accu_memory_fetch_image, 1
    b accu_memory_fetch_body
     nop
accu_memory_fetch_return:
    end_sample accu_memory_fetch_image

    /* Exactly 32 cache lines. Keep the return branch in the final line so
     * neither stamp shares a line with the deliberately cold body. */
    .org accu_memory_fetch_image + MEM_FETCH_BODY,0
accu_memory_fetch_body:
    .rept 254
      nop
    .endr
    b accu_memory_fetch_return
     nop
    .org accu_memory_fetch_image + MEM_FETCH_IMAGE_BYTES,0
    .globl accu_memory_fetch_image_end
accu_memory_fetch_image_end:
