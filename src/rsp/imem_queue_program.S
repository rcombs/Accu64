/* Copied to IMEM at 0x520 and preserved at that address in every row. */
    .section .rodata
    .set push
    .set noreorder
    .balign 4
    .globl accu_imem_queue_begin
    .globl accu_imem_queue_end
    .macro queue_body offer, cursor, turn=0
    /* Let the CPU enter its polling loop before the first DMA. */
    ori     $10, $0, 2048
0:
    addiu   $10, $10, -1
    bne     $10, $0, 0b
    .if \turn
    .globl accu_imem_turn_signal_word
accu_imem_turn_signal_word:
     ori    $12, $0, 16          /* MI.SP; the halted control loads SET_HALT. */
    .else
     nop
    .endif
    lw      $8, 0x100($0)
    lw      $9, 0x104($0)
    ori     $10, $0, 0x1000
    mtc0    $10, $0               /* Active read into IMEM. */
    mtc0    $8, $1
    addiu   $10, $0, -2           /* 256 x 4096, aligned 4088-byte skip. */
    .if \turn
    .globl accu_imem_turn_read
accu_imem_turn_read:
    .endif
    mtc0    $10, $2
    .if \offer
    lw      $11, 0x110($0)       /* Address of the synthetic instruction slot. */
    addiu   $12, $8, 0x600
4:
    mfc0    $13, $1
    sltu    $10, $13, $12
    bne     $10, $0, 4b
     nop
    mfc0    $10, $6
    sw      $10, 0x114($0)
    sw      $13, 0x118($0)
    jalr    $14, $11
     nop
    mfc0    $13, $1
    mfc0    $10, $6
    sw      $13, 0x11c($0)
    sw      $10, 0x120($0)
    sw      $12, 0x124($0)       /* Operand actually fetched from the slot. */
    mtc0    $12, $8              /* DPC_START */
    addiu   $12, $12, 16
    mtc0    $12, $9              /* DPC_END */
    mfc0    $10, $9
    sw      $10, 0x128($0)       /* END before offering the successor. */
    mfc0    $10, $5
    sw      $10, 0x12c($0)       /* FULL must still be clear here. */
    .else
    .if \turn
    .globl accu_imem_turn_count
accu_imem_turn_count:
    .endif
    ori     $10, $0, 256
1:
    addiu   $10, $10, -1
    bne     $10, $0, 1b
     nop
    .endif
    .if \turn
    .globl accu_imem_turn_marker
accu_imem_turn_marker:
    mtc0    $12, $4              /* The loop endpoint, before the cursor and WR_LEN. */
    or      $7, $10, $0          /* Retain the counter until the queue drains. */
    .endif
    ori     $10, $0, 0x1800
    mtc0    $10, $0               /* Queue a write from the final IMEM row. */
    mtc0    $9, $1
    ori     $10, $0, 2047
    .if \cursor
    .if \cursor == 1
    .if \turn
    .globl accu_imem_turn_cursor
accu_imem_turn_cursor:
    .else
    .globl accu_imem_cursor_sample
accu_imem_cursor_sample:
    .endif
    mfc0    $11, $1              /* Active cursor immediately before WR_LEN. */
    .else
    nop                          /* Equal-PC uninstrumented companion. */
    .endif
    .endif
    .if \turn
    .globl accu_imem_turn_write
accu_imem_turn_write:
    .endif
    mtc0    $10, $3
    mfc0    $10, $5
    sw      $10, 0x108($0)        /* RSP-side DMA_FULL immediately after issue. */
    .if \cursor
    ori     $12, $0, 0x1000
    mtc0    $12, $4              /* SIG1 certifies the cursor was latched. */
    .endif
2:
    mfc0    $10, $6
    bne     $10, $0, 2b
     nop
    .if \cursor
    .if \cursor == 1
    .if \turn
    sw      $7, 0x114($0)
    .else
    .globl accu_imem_cursor_publish
accu_imem_cursor_publish:
    .endif
    sw      $11, 0x110($0)       /* Publish the scalar only after drain. */
    .else
    nop
    .endif
    .endif
    sw      $9, 0x10c($0)
3:
    mfc0    $10, $4
    andi    $10, $10, 0x80        /* CPU requests the only BREAK after drain. */
    beq     $10, $0, 3b
     nop
    break   0
    .endm
accu_imem_queue_begin:
    queue_body 0, 0
accu_imem_queue_end:
    .globl accu_imem_offer_begin
    .globl accu_imem_offer_end
accu_imem_offer_begin:
    queue_body 1, 0
accu_imem_offer_end:
    .globl accu_imem_cursor_begin
    .globl accu_imem_cursor_end
accu_imem_cursor_begin:
    queue_body 0, 1
accu_imem_cursor_end:
    .globl accu_imem_cursor_control_begin, accu_imem_cursor_control_end
accu_imem_cursor_control_begin:
    queue_body 0, 2
accu_imem_cursor_control_end:

    .section .rodata.accu64.after_scopes.final.52.imem_turn_worker,"a",@progbits
    .balign 4
    .globl accu_imem_turn_begin, accu_imem_turn_end
accu_imem_turn_begin:
    queue_body 0, 1, 1
accu_imem_turn_end:
    .set pop
