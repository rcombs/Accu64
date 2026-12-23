#include "rdp_startup.h"
#include "si/si_sp_publication.h"

/* The two arms differ in the RD_LEN issue slot and its BUSY wait.
 * The checksum reads the same three operands after the START write. */
    .section .rodata
    .set push
    .set noreorder
    .set noat
    .balign 4
    .globl accu_rsp_startup_code
    .globl accu_rsp_startup_dma
    .globl accu_rsp_startup_end
accu_rsp_startup_code:
    lw      $1,RSP_STARTUP_INPUT($0)
    lw      $2,RSP_STARTUP_INPUT + 4($0)
    ori     $3,$0,RSP_STARTUP_DATA
    ori     $4,$0,RSP_STARTUP_BYTES - 1
    ori     $5,$0,RSP_STARTUP_INIT
1:  addiu   $5,$5,-1
    bne     $5,$0,1b
     nop
    mtc0    $3,$0
    mtc0    $2,$1
accu_rsp_startup_dma:
    mtc0    $4,$2
2:  mfc0    $5,$6
    bne     $5,$0,2b
     nop
    mtc0    $1,$8
    ori     $1,$0,RSP_STARTUP_INPUT + 8
    or      $6,$0,$0
    ori     $7,$0,RSP_STARTUP_OFFERS
3:  ori     $5,$0,RSP_STARTUP_WORK
    lw      $2,0($3)
4:  addiu   $5,$5,-1
    bne     $5,$0,4b
     addu   $6,$6,$2
    lw      $4,0($1)
    addiu   $1,$1,4
    mtc0    $4,$9
    addiu   $7,$7,-1
    bne     $7,$0,3b
     addiu  $3,$3,8
    sw      $6,RSP_STARTUP_SUM($0)
    break   0
    nop
accu_rsp_startup_end:
    .set pop

/* Read one local buffer, then read from or write to a second DRAM region.
 * Both versions issue identical single-row lengths and poll the same BUSY.
 * Progress is published after both transfers in each round have drained. */
    .set push
    .set noreorder
    .set noat
    .balign 4
    .globl accu_short_sp_begin
    .globl accu_short_sp_first
    .globl accu_short_sp_second
    .globl accu_short_sp_end
accu_short_sp_begin:
    lw      $1,RSP_STARTUP_INPUT($0)
    lw      $2,RSP_STARTUP_INPUT + 4($0)
    ori     $3,$0,RSP_STARTUP_DATA
    ori     $4,$0,RSP_STARTUP_BYTES - 1
    lw      $7,RSP_STARTUP_SUM($0)
1:  mtc0    $3,$0
    mtc0    $1,$1
accu_short_sp_first:
    mtc0    $4,$2
2:  mfc0    $5,$6
    bne     $5,$0,2b
     nop
    mtc0    $3,$0
    mtc0    $2,$1
accu_short_sp_second:
    mtc0    $4,$2
3:  mfc0    $5,$6
    bne     $5,$0,3b
     nop
    addiu   $7,$7,-1
    bne     $7,$0,1b
     sw     $7,RSP_STARTUP_SUM($0)
    break   0
accu_short_sp_end:
    .set pop

/* Single descriptor. The host patches one LEN slot and supplies the
 * delay count. Sample twice at known instruction offsets, then record
 * the number of asserted reads in the ordinary three-slot wait. */
    .set push
    .set noreorder
    .set noat
    .balign 4
    .globl accu_rsp_visibility_begin
    .globl accu_rsp_visibility_offer
    .globl accu_rsp_visibility_end
accu_rsp_visibility_begin:
    lw      $2,RSP_STARTUP_INPUT($0)
    lw      $7,RSP_STARTUP_INPUT + 4($0)
    ori     $1,$0,RSP_STARTUP_DATA
    ori     $4,$0,RSP_STARTUP_BYTES - 1
    mtc0    $1,$0
    mtc0    $2,$1
accu_rsp_visibility_offer:
    mtc0    $4,$2
1:  addiu   $7,$7,-1
    bne     $7,$0,1b
     nop
    mfc0    $3,$6
    nop
    nop
    mfc0    $7,$6
    or      $6,$0,$0
2:  mfc0    $5,$6
    bne     $5,$0,2b
     addu   $6,$6,$5
    mfc0    $1,$0
    mfc0    $2,$1
    sw      $3,RSP_VISIBILITY_OUTPUT($0)
    sw      $7,RSP_VISIBILITY_OUTPUT + 4($0)
    sw      $6,RSP_VISIBILITY_OUTPUT + 8($0)
    sw      $1,RSP_VISIBILITY_OUTPUT + 12($0)
    sw      $2,RSP_VISIBILITY_OUTPUT + 16($0)
    break   0
accu_rsp_visibility_end:
    .set pop

/* Repeat one single-row descriptor. LEN and DRAM address come from DMEM.
 * The host changes the direction by patching the one offer instruction. */
    .set push
    .set noreorder
    .set noat
    .balign 4
    .globl accu_short_row_begin
    .globl accu_short_row_offer
    .globl accu_short_row_end
accu_short_row_begin:
    lw      $1,RSP_STARTUP_INPUT($0)
    lw      $4,RSP_STARTUP_INPUT + 4($0)
    lw      $7,RSP_STARTUP_SUM($0)
    ori     $3,$0,RSP_STARTUP_DATA
1:  mtc0    $3,$0
    mtc0    $1,$1
accu_short_row_offer:
    mtc0    $4,$2
2:  mfc0    $5,$6
    bne     $5,$0,2b
     nop
    addiu   $7,$7,-1
    bne     $7,$0,1b
     sw     $7,RSP_STARTUP_SUM($0)
    break   0
accu_short_row_end:
    .set pop

/* Keep the first offer identical in both DMA arms. Queue each successor
 * as soon as the pending slot opens, then drain before the common tail. */
    .set push
    .set noreorder
    .set noat
    .balign 4
    .globl accu_dmem_read_begin
    .globl accu_dmem_read_offer
    .globl accu_dmem_read_end
accu_dmem_read_begin:
    lw      $1,RSP_STARTUP_INPUT($0)
    lw      $2,RSP_STARTUP_INPUT + 4($0)
    lw      $7,RSP_STARTUP_SUM($0)
    ori     $3,$0,RSP_STARTUP_DATA
    ori     $4,$0,2047
    mtc0    $3,$0
    mtc0    $1,$1
accu_dmem_read_offer:
    mtc0    $4,$2
    beq     $7,$0,2f
     ori    $4,$0,RSP_STARTUP_BYTES - 1
1:  mfc0    $5,$5
    bne     $5,$0,1b
     nop
    mtc0    $3,$0
    mtc0    $2,$1
    mtc0    $4,$2
    addiu   $7,$7,-1
    bne     $7,$0,1b
     sw     $7,RSP_STARTUP_SUM($0)
2:  mfc0    $5,$6
    bne     $5,$0,2b
     nop
    ori     $4,$0,2048
3:  addiu   $4,$4,-1
    bne     $4,$0,3b
     nop
    break   0
accu_dmem_read_end:
    .set pop

/* The same driver occupies the same slot in every IMEM row. The DMEM
 * arm substitutes LW for the two JALs and preserves the loaded words. */
    .set push
    .set noreorder
    .set noat
    .balign 4
    .globl accu_si_sp_code
    .globl accu_si_sp_early
    .globl accu_si_sp_late
    .globl accu_si_sp_code_end
accu_si_sp_code:
    lw      $1,SI_SP_CONFIG($0)
    lw      $3,SI_SP_CONFIG+4($0)
    lw      $4,SI_SP_CONFIG+8($0)
    lw      $6,SI_SP_CONFIG+12($0)
    mtc0    $6,$0
    mtc0    $1,$1
    mtc0    $3,$2
accu_si_sp_early:
    .word   0x0c000000 | (SI_SP_GATE / 4)
     nop
    or      $6,$2,$0
1:  mfc0    $5,$1
    sltu    $1,$5,$4
    bne     $1,$0,1b
     nop
accu_si_sp_late:
    .word   0x0c000000 | (SI_SP_GATE / 4)
     nop
    mfc0    $1,$1
    mfc0    $3,$6
    lw      $4,SI_SP_PACKET+4($0)
2:  mfc0    $31,$6
    bne     $31,$0,2b
     nop
    sw      $6,SI_SP_WITNESS($0)
    sw      $5,SI_SP_WITNESS+4($0)
    sw      $2,SI_SP_WITNESS+8($0)
    sw      $1,SI_SP_WITNESS+12($0)
    sw      $3,SI_SP_WITNESS+16($0)
    sw      $4,SI_SP_WITNESS+20($0)
    break   0
accu_si_sp_code_end:
    .set pop

/* The resident slot can BREAK immediately after RD_LEN. Every DMA row
 * carries the same unpatched program for both launch modes. */
    .set push
    .set noreorder
    .set noat
    .balign 4
    .globl accu_si_sp_drain_code
    .globl accu_si_sp_drain_slot
    .globl accu_si_sp_drain_end
accu_si_sp_drain_code:
    lw      $1,SI_SP_CONFIG($0)
    lw      $3,SI_SP_CONFIG+4($0)
    lw      $4,SI_SP_CONFIG+8($0)
    lw      $6,SI_SP_CONFIG+12($0)
    mtc0    $6,$0
    mtc0    $1,$1
    mtc0    $3,$2
accu_si_sp_drain_slot:
    nop
1:  mfc0    $3,$6
    bne     $3,$0,1b
     nop
    break   0
accu_si_sp_drain_end:
    .set pop

/* Single-descriptor CPU probe. a0 is the trace row and a1 the cached
 * scratch entry. Warm the entire path before release. Hold the samples
 * in registers until the aperture closes or the deadline expires. */
    .set push
    .set noreorder
    .set noat
    .balign 32
    .globl accu_dma512_busy_image
accu_dma512_busy_image:
    addiu   $t0,$a1,.Ldma512_release-accu_dma512_busy_image
    addiu   $t1,$a1,.Ldma512_finish-accu_dma512_busy_image
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    sltu    $t2,$t0,$t1
    bne     $t2,$0,1b
     nop
    lui     $t0,0xa404
    ori     $t1,$0,1
    or      $t3,$0,$0                /* Previous poll opening. */
    or      $t4,$0,$0                /* BUSY upper, zero until seen. */
    or      $t5,$0,$0                /* BUSY lower. */
    or      $t6,$0,$0                /* Clear lower. */
    or      $t7,$0,$0                /* Clear upper. */
    .balign 32
.Ldma512_release:
    mfc0    $v0,$9
    sw      $t1,16($t0)
    sync
    mfc0    $a2,$9
    nop
    subu    $a2,$a2,$v0
2:  mfc0    $t1,$9
    lw      $t2,24($t0)
    mfc0    $a3,$9
    subu    $t1,$t1,$v0
    beq     $t2,$0,3f
     subu   $a3,$a3,$v0
    bne     $t4,$0,5f
     nop
    or      $t4,$a3,$0
    b       5f
     or     $t5,$t3,$0
3:  beq     $t4,$0,4f
     nop
    or      $t6,$t3,$0
    b       6f
     or     $t7,$a3,$0
4:  mfc0    $t2,$13
    nop
    andi    $t2,$t2,0x400
    bne     $t2,$0,6f              /* No DMA control can BREAK without BUSY. */
     nop
5:  sltiu   $t2,$t1,8192
    bne     $t2,$0,2b
     or     $t3,$t1,$0
6:  sw      $0,0($a0)
    sw      $a2,4($a0)
    sw      $t5,16($a0)
    sw      $t4,20($a0)
    sw      $t6,24($a0)
    jr      $ra
     sw     $t7,28($a0)
.Ldma512_finish:
    .space RSP_DMA512_BUSY_IMAGE_BYTES - (. - accu_dma512_busy_image)
    .set pop
