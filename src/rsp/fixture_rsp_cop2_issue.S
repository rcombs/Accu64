#include "rsp_vector_issue.h"
#include "rsp_cop2_issue_layout.h"

    .set noreorder
    .set noat
    .section .text.accu64.after_scopes.final.118.rsp_cop2_issue_sp,"ax",@progbits
    .balign 8

    .macro cop2 sub, rt, rd
    .word 0x48000000 | (\sub << 21) | (\rt << 16) | (\rd << 11)
    .endm
    .macro qword base, reg, addr
    .word \base | (\reg << 16) | (4 << 11) | (((\addr) >> 4) & 127)
    .endm

    .globl accu_rci_save, accu_rci_save_end
accu_rci_save:
    sw      $5,RCI_EXTRA+0($zero)
    sw      $7,RCI_EXTRA+4($zero)
    sw      $8,RCI_EXTRA+8($zero)
    sw      $9,RCI_EXTRA+12($zero)
    .irp rd,0,1,2
    cop2    2,9,\rd                 /* CFC2 */
    nop
    nop
    sw      $9,RCI_CONTROL+4*\rd($zero)
    .endr
    break   0
    nop
accu_rci_save_end:

    .balign 8
    .globl accu_rci_restore, accu_rci_restore_end
accu_rci_restore:
    .irp rd,0,1,2
    lw      $9,RCI_CONTROL+4*\rd($zero)
    nop
    nop
    cop2    6,9,\rd                 /* CTC2 */
    .endr
    lw      $5,RCI_EXTRA+0($zero)
    lw      $7,RCI_EXTRA+4($zero)
    lw      $8,RCI_EXTRA+8($zero)
    lw      $9,RCI_EXTRA+12($zero)
    break   0
    nop
accu_rci_restore_end:

    .balign 8
    .globl accu_rci_worker, accu_rci_body, accu_rci_signal, accu_rci_break, accu_rci_worker_end
accu_rci_worker:
    ori     $1,$zero,RCI_ITERATIONS
    or      $2,$zero,$zero
    ori     $3,$zero,0x400          /* SET SIG0 */
    or      $4,$zero,$zero
    ori     $5,$zero,RCI_VALUE
    ori     $6,$zero,RCI_TRANSFER
    or      $7,$zero,$zero
    ori     $8,$zero,RVI_IMEM+(.Lbody-accu_rci_worker)+4*RCI_REDIRECT_TARGET
    ori     $9,$zero,RCI_VCC
    cop2    6,0,0
    cop2    6,9,1
    cop2    6,0,2
    qword   0xc8000000,1,RVI_INPUT
    qword   0xc8000000,2,RVI_INPUT+16
    qword   0xc8000000,3,RVI_INPUT+32
    qword   0xc8000000,5,RVI_INPUT+64
    qword   0xc8000000,6,RVI_INPUT+64
    nop
    .balign 8
accu_rci_body:
.Lbody:
    .space 4*RCI_WORDS
    addiu   $1,$1,-1
    bnez    $1,.Lbody
     addiu  $2,$2,1
accu_rci_signal:
    mtc0    $3,$4
    sw      $2,RVI_OUTPUT+0($zero)
    sw      $4,RVI_OUTPUT+4($zero)
    sw      $5,RVI_OUTPUT+8($zero)
    sw      $6,RVI_OUTPUT+16($zero)
    sw      $7,RVI_OUTPUT+20($zero)
    cop2    2,4,0
    cop2    2,5,1
    cop2    2,9,2
    qword   0xe8000000,5,RVI_OUTPUT+RCI_VECTOR5
    qword   0xe8000000,6,RVI_OUTPUT+RCI_VECTOR6
    sw      $4,RVI_OUTPUT+24($zero)
    sw      $5,RVI_OUTPUT+28($zero)
    sw      $9,RVI_OUTPUT+32($zero)
accu_rci_break:
    break   0
    nop
accu_rci_worker_end:
