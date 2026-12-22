#include "rsp_vector_issue.h"

    .set noreorder
    .set noat
    .section .text.accu64.after_scopes.final.3.rsp_vector_issue_sp,"ax",@progbits

    /* RSP COP2 instructions. The CPU assembler uses VR4300 opcodes. */
    .macro vec fn, vd, vs, vt, e=0
    .word 0x4a000000 | (\e << 21) | (\vt << 16) | (\vs << 11) | (\vd << 6) | \fn
    .endm
    .macro quad base, vt, off
    .word \base | (\vt << 16) | (4 << 11) | (((\off) >> 4) & 127)
    .endm
    .macro loadq vt, off
    quad 0xc8000000, \vt, \off
    .endm
    .macro storeq vt, off
    quad 0xe8000000, \vt, \off
    .endm

    .balign 16
    .globl accu_rvi_save, accu_rvi_save_end
accu_rvi_save:
    .irp v,0,1,2,3,4,5,6,7,8,9
    storeq \v,RVI_SAVED+16*\v
    .endr
    .irp a,8,9,10
    vec 0x1d,0,0,0,\a                 /* VSAR: high, middle, low */
    storeq 0,RVI_ACC_SAVE+16*(\a-8)
    .endr
    .irp r,1,2,3,4,6
    sw $\r,RVI_SCALAR_SAVE+4*\r($zero)
    .endr
    break 0
    nop
accu_rvi_save_end:

    .balign 8
    .globl accu_rvi_restore, accu_rvi_restore_end
accu_rvi_restore:
    loadq 0,RVI_ACC_INPUT               /* negated high, adjusted for signed mid */
    loadq 1,RVI_ACC_SAVE+16
    loadq 2,RVI_ACC_SAVE+32
    loadq 3,RVI_ACC_INPUT+16            /* -32768 */
    loadq 4,RVI_ACC_INPUT+32            /* +1 */
    vec 0x07,5,0,3                     /* VMUDH */
    vec 0x0f,5,0,3                     /* VMADH, completes high */
    vec 0x0f,5,1,4                     /* adds middle */
    vec 0x0e,5,2,4                     /* VMADN, adds unsigned low */
    .irp v,0,1,2,3,4,5,6,7,8,9
    loadq \v,RVI_SAVED+16*\v
    .endr
    .irp r,1,2,3,4,6
    lw $\r,RVI_SCALAR_SAVE+4*\r($zero)
    .endr
    break 0
    nop
accu_rvi_restore_end:

    .balign 8
    .globl accu_rvi_worker, accu_rvi_body, accu_rvi_signal, accu_rvi_break, accu_rvi_worker_end, accu_rvi_results
accu_rvi_worker:
    ori $1,$zero,RVI_ITERATIONS
    or $2,$zero,$zero
    ori $3,$zero,0x400                  /* SP set SIG0 */
    or $4,$zero,$zero
    or $6,$zero,$zero
    loadq 0,RVI_INPUT+64
    loadq 1,RVI_INPUT
    loadq 2,RVI_INPUT+16
    loadq 3,RVI_INPUT+32
    loadq 4,RVI_INPUT+48
    loadq 5,RVI_INPUT+64
    loadq 6,RVI_INPUT+64
    vec 0x04,0,0,0                     /* VMUDL clears all accumulator parts */
    .balign 8
accu_rvi_body:
.Lbody:
    .space RVI_SLOTS*4                  /* replaced while halted */
    addiu $1,$1,-1
    bnez $1,.Lbody
     addiu $2,$2,1
    beqz $3,.Lresults
     nop
accu_rvi_signal:
    mtc0 $3,$4
    or $3,$zero,$zero
    b .Lbody
     ori $1,$zero,RVI_ITERATIONS
.Lresults:
accu_rvi_results:
    sw $2,RVI_OUTPUT($zero)
    sw $4,RVI_OUTPUT+4($zero)
    sw $6,RVI_OUTPUT+8($zero)
    vec 0x1d,7,0,0,8
    vec 0x1d,8,0,0,9
    vec 0x1d,9,0,0,10
    storeq 5,RVI_OUTPUT+16
    storeq 6,RVI_OUTPUT+32
    storeq 7,RVI_OUTPUT+48
    storeq 8,RVI_OUTPUT+64
    storeq 9,RVI_OUTPUT+80
accu_rvi_break:
    break 0
    nop
accu_rvi_worker_end:

    .section .rodata.accu64.after_scopes.final.3.rsp_vector_issue_bodies,"a",@progbits
    .balign 8
    .globl accu_rvi_bodies, accu_rvi_bodies_end
accu_rvi_bodies:
    .rept 16                            /* scalar */
    addiu $4,$4,1
    .endr
    .rept 16                            /* vector */
    vec 0x2c,5,1,2
    .endr
    .rept 8                             /* scalar then vector */
    addiu $4,$4,1
    vec 0x2c,5,1,2
    .endr
    .rept 8                             /* vector then scalar */
    vec 0x2c,5,1,2
    addiu $4,$4,1
    .endr
    .rept 8                             /* independent vector destinations */
    vec 0x0e,5,1,2
    vec 0x0f,6,3,4
    .endr
    .rept 8                             /* VMADH consumes VMADN's destination */
    vec 0x0e,5,1,2
    vec 0x0f,6,5,4
    .endr
    .rept 4                             /* immediate LQV use */
    loadq 9,RVI_INPUT
    vec 0x2c,5,9,2
    vec 0x2c,6,3,4
    vec 0x2c,0,3,4
    .endr
    .rept 4                             /* separated LQV use */
    loadq 9,RVI_INPUT
    vec 0x2c,6,3,4
    vec 0x2c,5,9,2
    vec 0x2c,0,3,4
    .endr
    .rept 8                             /* scalar local read before vector */
    lw $6,RVI_INPUT($zero)
    vec 0x2c,5,1,2
    .endr
    .rept 8                             /* scalar local read after vector */
    vec 0x2c,5,1,2
    lw $6,RVI_INPUT($zero)
    .endr
    .rept 8                             /* scalar ALU before vector local write */
    addiu $4,$4,1
    storeq 1,RVI_STORE
    .endr
    .rept 8                             /* scalar ALU after vector local write */
    storeq 1,RVI_STORE
    addiu $4,$4,1
    .endr
accu_rvi_bodies_end:
