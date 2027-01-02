#include "reset_timing_layout.h"
#include "reset_retrap_layout.h"

    .set noreorder
    .set noat
    .section .rodata.reset_retrap,"a",@progbits
    .balign 32
    .globl rit_retrap_runner, rit_retrap_runner_end
    .globl rit_retrap_runway_end, rit_retrap_eret

    /* The copied image stays within the cached alias's 64 KiB region. */
    .macro rrt_pc target
    lui     $k1,(RIT_RESET_RUNNER-0x20000000)>>16
    ori     $k1,$k1,(RIT_RESET_RUNNER&0xffff)+(\target-rit_retrap_runner)
    .endm

rit_retrap_runner:
    /* rit_entry_vector has already made the first Count observation.
       Disarm before inspecting any metadata. Only a validated hit with
       a remaining stage may issue a new WatchLo. VR4300 UM §6.4.17. */
    mtc0    $zero,$18
    lui     $k0,RRT_SAVE>>16
    .irp reg,0,1,2,3,4,5,7,8
    sd      $t\reg,(RRT_SAVE&0xffff)+8*\reg($k0)
    .endr
    li      $t0,RRT_TRACE
    li      $t1,RIT_EARLY_RECORD
    lw      $t2,RRT_COUNT($t0)
    nop
    sltiu   $t3,$t2,RRT_HITS
    beqz    $t3,.Labort
     sll    $t3,$t2,6
    addiu   $t3,$t3,RRT_RECORDS
    addu    $t3,$t3,$t0
    addiu   $t7,$t2,1
    sw      $t7,RRT_COUNT($t0)

    lw      $t4,RIT_ENTRY_TAP($t1)
    mfc0    $t5,$13
    mfc0    $t7,$14
    mfc0    $t8,$12
    sw      $t4,RRT_ENTRY($t3)
    sw      $t5,RRT_CAUSE($t3)
    sw      $t7,RRT_EPC($t3)
    sw      $t8,RRT_STATUS($t3)
    mfc0    $t4,$30
    lw      $t5,(RRT_SAVE&0xffff)+8*2+4($k0)
    sw      $t6,RRT_COMMITTED($t3)
    sw      $t4,RRT_ERROR_EPC($t3)
    sw      $t5,RRT_LIVE($t3)
    bnez    $t2,.Lprevious
     nop

    /* Preserve the original first-latch provenance for the existing
       warm reader. The first leave still uses the original uncached
       Count store and the same four intervening slots before ERET. */
    .irp field,0,4,8,12
    lw      $t4,\field($t3)
    nop
    sw      $t4,\field($t1)
    .endr
    lw      $t4,RRT_ERROR_EPC($t3)
    mfc0    $t5,$16
    mfc0    $t7,$18
    sw      $t4,RIT_ENTRY_ERROR_EPC($t1)
    sw      $t5,RIT_EARLY_CONFIG($t1)
    sw      $t7,RIT_EARLY_DISARMED($t1)
    lw      $t4,RRT_LIVE($t3)
    nop
    sw      $t4,RIT_ENTRY_LIVE($t1)
    b       .Lvalidate
     sw     $t6,RIT_ENTRY_COMMITTED($t1)

.Lprevious:
    ori     $t4,$zero,1
    bne     $t2,$t4,.Lstaging
     nop
    lw      $t5,RIT_ENTRY_LEAVE($t1)
    b       .Lpublish
     move   $t4,$t5
.Lstaging:
    lw      $t4,RRT_CLOSE_ALIAS($t0)
    li      $t7,RRT_CLOSE_UNCACHED
    lw      $t5,0($t4)
    lw      $t4,0($t7)
    nop
.Lpublish:
    sw      $t5,RRT_LEAVE-RRT_RECORD_BYTES($t3)
    sw      $t4,RRT_BACKING-RRT_RECORD_BYTES($t3)

.Lvalidate:
    lw      $t4,RRT_CAUSE($t3)
    li      $t5,0x8000007c
    and     $t4,$t4,$t5
    ori     $t5,$zero,0x5c
    bne     $t4,$t5,.Labort
     lw     $t4,RRT_STATUS($t3)
    li      $t5,0x00400006
    and     $t4,$t4,$t5
    ori     $t5,$zero,2
    bne     $t4,$t5,.Labort
     lw     $t4,RRT_EPC($t3)
    ori     $t5,$zero,RRT_TERMINAL
    bne     $t2,$t5,.Lstock_read_epc
     nop
    lw      $t5,RRT_TERMINAL_EPC($t0)
    b       .Lread_epc
     nop
.Lstock_read_epc:
    li      $t5,RIT_SP_WATCH_EPC
.Lread_epc:
    bne     $t4,$t5,.Labort
     lw     $t4,RRT_ERROR_EPC($t3)
    lw      $t5,RIT_ENTRY_ERROR_EPC($t1)
    nop
    bne     $t4,$t5,.Labort
     sltiu  $t4,$t2,RRT_RELEASE
    li      $t5,RRT_SP_WATCH
    bnez    $t4,.Larm
     nop
    lw      $t5,RRT_TERMINAL_WATCH($t0)
    xori    $t4,$t2,RRT_TERMINAL
    bnez    $t4,.Larm
     nop
    move    $t5,$zero
.Larm:
    mtc0    $t5,$18
    nop
    nop
    nop
    mfc0    $t4,$18
    nop
    nop
    bne     $t4,$t5,.Labort
     sw     $t4,RRT_REARM($t3)
    bnez    $t2,.Lselect_close
     move   $t7,$zero
    lw      $t4,(RIT_RETAIN-RIT_EARLY_RECORD)+RIT_NONCE($t1)
    nop
    nor     $t4,$t4,$zero
    sw      $t4,RIT_EARLY_RECEIPT($t1)
    b       .Lphase
     addiu  $k0,$t1,RIT_ENTRY_LEAVE
.Lselect_close:
    xori    $t4,$t2,RRT_TERMINAL
    beqz    $t4,.Lphase
     addiu  $k0,$t3,RRT_LEAVE
    /* Prime the same cached line for both variants. All other data
       accesses are uncached in this handler. The next entry records
       both views of this isolated line before another closing store. */
    li      $t4,RRT_CLOSE_CACHED
    lw      $zero,0($t4)
    lw      $k0,RRT_CLOSE_ALIAS($t0)
    sltiu   $t4,$t2,RRT_RELEASE
    beqz    $t4,.Lphase
     lw     $t4,RRT_OPTIONS($t0)
    andi    $t4,$t4,RRT_REVERSE
    beqz    $t4,.Lphase
     addiu  $t7,$t2,-1
    ori     $t4,$zero,RRT_STEPS-1
    b       .Lphase
     subu   $t7,$t4,$t7
    .balign 32
.Lphase:
    /* A local Count triplet witnesses the CPU half before restoring
       registers. The leave stamp is the actual pre-publication epoch.
       Neither of these CP0 taps supplies an independent PIF grant phase. */
    mfc0    $t4,$9
    nop
    nop
    mfc0    $t5,$9
    nop
    nop
    mfc0    $t8,$9
    sw      $t4,RRT_PHASE($t3)
    sw      $t5,RRT_PHASE+4($t3)
    sw      $t8,RRT_PHASE+8($t3)
    sw      $t7,RRT_PAD($t3)
    rrt_pc  rit_retrap_runway_end
    sll     $t7,$t7,2
    subu    $k1,$k1,$t7
    b       .Lrestore
     sw     $k1,RRT_CLOSE_PC($t3)

.Labort:
    /* An unexpected Cause, EPC or excess hit leaves WatchLo disabled.
       Retain the failure and return at the original EPC. */
    mtc0    $zero,$18
    ori     $t4,$zero,1
    sw      $t4,RRT_ERROR($t0)
    rrt_pc  rit_retrap_eret
.Lrestore:
    lui     $t0,RRT_SAVE>>16
    .irp reg,1,2,3,4,5,7,8,0
    ld      $t\reg,(RRT_SAVE&0xffff)+8*\reg($t0)
    .endr
    sync
    jr      $k1
     nop

    .rept RRT_STEPS-1
    nop
    .endr
rit_retrap_runway_end:
    mfc0    $k1,$9
    nop
    nop
    sw      $k1,0($k0)
    sync
rit_retrap_eret:
    eret
     nop
rit_retrap_runner_end:
