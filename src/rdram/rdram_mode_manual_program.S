#include "rdram_mode_manual_layout.h"

    .set noreorder
    .set nomacro
    .section .rodata.rdram_manual_observer,"a",@progbits
    .balign 32
#include "rdram_mode_sp.inc"

    .macro program_mode field, aperture
    lw    $t9,\field($a1)
    count $t5
    sw    $t9,0($a0)
    sync
    count $t6
    sw    $t5,\aperture($a1)
    sw    $t6,\aperture+4($a1)
    .endm

    .macro read_pair source, aperture
    count $t5
    lw    $t3,\source($a2)
    lw    $t4,\source+4($a2)
    count $t6
    sw    $t5,\aperture($a1)
    sw    $t6,\aperture+4($a1)
    sw    $t3,\aperture+8($a1)
    sw    $t4,\aperture+12($a1)
    .endm

    .globl manual_observer, manual_recover, manual_observer_end
manual_observer:
    /* CPU on KSEG1 SP IMEM. No stack, instruction or trace access
       touches RDRAM while the selected device has weak current. */
    lui  $t0,0xa430
    ori  $t1,$a3,0x2000
    ori  $t2,$a3,0x1000
    lw   $v0,MANUAL_PATTERN($a1)
    lw   $v1,MANUAL_PATTERN+4($a1)
    lui  $t3,MANUAL_ANCHOR_ADDR >> 16
    ori  $t3,$t3,MANUAL_ANCHOR_ADDR & 0xffff
    program_mode MANUAL_COMMAND, MANUAL_MODE_WRITE
    after $t6,MANUAL_SETTLE

    count $t5
    lw   $t4,0($t3)
    count $t6
    sw   $t5,MANUAL_ANCHOR($a1)
    sw   $t6,MANUAL_ANCHOR+4($a1)
    sw   $t4,MANUAL_ANCHOR+8($a1)
    read_pair 8, MANUAL_WEAK_PRESEED

    count $t5
    sw   $v0,16($a2)
    sw   $v1,20($a2)
    sync
    count $t6
    sw   $t5,MANUAL_DATA_WRITE($a1)
    sw   $t6,MANUAL_DATA_WRITE+4($a1)
    read_pair 16, MANUAL_WEAK_WRITTEN
    sample MANUAL_MODE_READ,(MANUAL_MODE_READ+4),(MANUAL_MODE_READ+8)

    program_mode MANUAL_RESTORE, MANUAL_RESTORE_WRITE
    or   $t4,$t6,$zero
    after $t4,MANUAL_SETTLE
    sample MANUAL_RESTORE_FIRST,(MANUAL_RESTORE_FIRST+4),(MANUAL_RESTORE_FIRST+8)
    sample MANUAL_RESTORE_SECOND,(MANUAL_RESTORE_SECOND+4),(MANUAL_RESTORE_SECOND+8)
    after $t4,MANUAL_RECOVERY
    read_pair 8, MANUAL_RESTORED_PRESEED
    read_pair 16, MANUAL_RESTORED_WRITTEN
    sample MANUAL_RESTORE_LATE,(MANUAL_RESTORE_LATE+4),(MANUAL_RESTORE_LATE+8)
    jr   $ra
     nop

manual_recover:
    /* Fault cleanup uses the captured loader command without a data probe. */
    lui  $t0,0xa430
    ori  $t1,$a2,0x2000
    ori  $t2,$a2,0x1000
    sw   $a1,0($a0)
    sync
    count $t6
    after $t6,MANUAL_SETTLE
    .rept 2
    sw   $t1,0($t0)
    sync
    lw   $t5,0($a0)
    sw   $t2,0($t0)
    sync
    .endr
    jr   $ra
     nop
manual_observer_end:

    .balign 32
    .globl manual_route_observer,manual_route_end
manual_route_observer:
    /* All parameters, samples and instructions live in SP memory. */
    lui  $t0,0xa430
    ori  $t1,$a3,0x2000
    ori  $t2,$a3,0x1000
    program_mode MANUAL_COMMAND, ROUTE_OFFER
    after $t6,MANUAL_SETTLE

    .set route_slot,0
    .rept ROUTE_WINDOWS
    lw   $a2,ROUTE_ADDRESSES+4*route_slot($a1)
    read_pair 8, ROUTE_PAIRS+16*route_slot
    .set route_slot,route_slot+1
    .endr
    sample ROUTE_WEAK_MODE,(ROUTE_WEAK_MODE+4),(ROUTE_WEAK_MODE+8)

    program_mode MANUAL_RESTORE, ROUTE_RESTORE
    after $t6,MANUAL_RECOVERY
    sample ROUTE_LATE_MODE,(ROUTE_LATE_MODE+4),(ROUTE_LATE_MODE+8)
    jr   $ra
     nop
manual_route_end:

    .balign 32
    .globl manual_width_observer,manual_width_load,manual_width_end
manual_width_observer:
    /* The CPU runs from uncached SP IMEM. The only RDRAM accesses
       while weak are two fixed stores and the patched observer. */
    lui  $t0,0xa430
    ori  $t1,$a3,0x2000
    ori  $t2,$a3,0x1000
    lw   $v0,MANUAL_PATTERN($a1)
    lw   $v1,MANUAL_PATTERN+4($a1)
    program_mode MANUAL_COMMAND, MANUAL_WIDTH_MODE_WRITE
    after $t6,MANUAL_SETTLE

    count $t5
    sw   $v0,16($a2)
    sw   $v1,20($a2)
    sync
.Lwidth_write_close:
    count $t6
    or   $v0,$t5,$zero
    or   $v1,$t6,$zero

    /* A fixed IMEM instruction span comes before the load bracket. */
    .rept MANUAL_WIDTH_DELAY_SLOTS - 5
    nop
    .endr
    .if (. - .Lwidth_write_close) != MANUAL_WIDTH_DELAY_SLOTS * 4
    .error "Manual width Count spacing changed"
    .endif
    count $t5
manual_width_load:
    or   $t3,$zero,$zero
    or   $t4,$t3,$zero
    count $t6
    dsrl32 $t4,$t4,0
    sw   $t5,MANUAL_WIDTH_TAP($a1)
    sw   $t6,MANUAL_WIDTH_TAP+4($a1)
    sw   $t4,MANUAL_WIDTH_VALUE($a1)
    sw   $t3,MANUAL_WIDTH_VALUE+4($a1)
    sw   $v0,MANUAL_WIDTH_DATA_WRITE($a1)
    sw   $v1,MANUAL_WIDTH_DATA_WRITE+4($a1)
    sample MANUAL_WIDTH_MODE_READ,(MANUAL_WIDTH_MODE_READ+4),(MANUAL_WIDTH_MODE_READ+8)

    program_mode MANUAL_RESTORE, MANUAL_WIDTH_RESTORE
    after $t6,MANUAL_RECOVERY
    read_pair 8, MANUAL_WIDTH_PRESEED
    read_pair 16, MANUAL_WIDTH_WRITTEN
    sample MANUAL_WIDTH_LATE,(MANUAL_WIDTH_LATE+4),(MANUAL_WIDTH_LATE+8)

    after $t6,MANUAL_RECOVERY
    read_pair 8, MANUAL_WIDTH_PRESEED_REPEAT
    read_pair 16, MANUAL_WIDTH_WRITTEN_REPEAT
    jr   $ra
     nop
manual_width_end:

    .section .rodata.accu64.after_scopes.final.4.rdram_placement_sp,"a",@progbits
    .balign 32
    .globl manual_place_observer, manual_place_end, manual_place_load
    .globl manual_place_anchor, manual_place_seed_a, manual_place_seed_b
    .globl manual_place_store_a, manual_place_store_b
    .globl manual_place_setup_skip, manual_place_store_skip

    .macro place_gate field
    lw   $t9,\field($a1)
.Lplace_gate\@:
    count $t7
    subu $t8,$t7,$a3
    sltu $t8,$t8,$t9
    bne  $t8,$zero,.Lplace_gate\@
     nop
    .endm

manual_place_observer:
    /* All code, trace stores and plan loads are in SP memory. */
    lui  $t0,0xa430
    ori  $t1,$a3,0x2000
    ori  $t2,$a3,0x1000
    lw   $v0,MANUAL_PATTERN($a1)
    lw   $v1,MANUAL_PATTERN+4($a1)
    program_mode MANUAL_COMMAND, MANUAL_WIDTH_MODE_WRITE
    or   $a3,$t6,$zero
    lui  $t3,MANUAL_ANCHOR_ADDR >> 16
    ori  $t3,$t3,MANUAL_ANCHOR_ADDR & 0xffff
    place_gate MANUAL_PLACE_SETUP_GATE
    count $t5
manual_place_anchor:
    lw   $t3,0($t3)
manual_place_seed_a:
    lw   $t4,8($a2)
manual_place_seed_b:
    lw   $t9,12($a2)
    count $t6
    sw   $t5,MANUAL_PLACE_SETUP($a1)
    sw   $t6,MANUAL_PLACE_SETUP+4($a1)
    sw   $t3,MANUAL_PLACE_SETUP+8($a1)
    sw   $t4,MANUAL_PLACE_SETUP+12($a1)
    sw   $t9,MANUAL_PLACE_SETUP+16($a1)
manual_place_setup_skip:
    b    .Lplace_setup_padded
     nop
    /* Three register-only fetch slots match the three memory reads. */
    .rept 3
    nop
    .endr
.Lplace_setup_padded:

    place_gate MANUAL_PLACE_STORE_GATE
    count $t5
manual_place_store_a:
    sw   $v0,16($a2)
manual_place_store_b:
    sw   $v1,20($a2)
    sync
    count $t6
    sw   $t5,MANUAL_WIDTH_DATA_WRITE($a1)
    sw   $t6,MANUAL_WIDTH_DATA_WRITE+4($a1)
manual_place_store_skip:
    b    .Lplace_store_padded
     nop
    /* Compensate the sham after its actual store aperture closes. */
    nop
.Lplace_store_padded:

    place_gate MANUAL_PLACE_TAP_GATE
    count $t5
manual_place_load:
    lw   $t3,16($a2)
    or   $t4,$t3,$zero
    count $t6
    dsrl32 $t4,$t4,0
    sw   $t5,MANUAL_WIDTH_TAP($a1)
    sw   $t6,MANUAL_WIDTH_TAP+4($a1)
    sw   $t4,MANUAL_WIDTH_VALUE($a1)
    sw   $t3,MANUAL_WIDTH_VALUE+4($a1)
    sample MANUAL_WIDTH_MODE_READ,(MANUAL_WIDTH_MODE_READ+4),(MANUAL_WIDTH_MODE_READ+8)

    program_mode MANUAL_RESTORE, MANUAL_WIDTH_RESTORE
    after $t6,MANUAL_RECOVERY
    read_pair 8, MANUAL_WIDTH_PRESEED
    read_pair 16, MANUAL_WIDTH_WRITTEN
    sample MANUAL_WIDTH_LATE,(MANUAL_WIDTH_LATE+4),(MANUAL_WIDTH_LATE+8)

    after $t6,MANUAL_RECOVERY
    read_pair 8, MANUAL_WIDTH_PRESEED_REPEAT
    read_pair 16, MANUAL_WIDTH_WRITTEN_REPEAT
    jr   $ra
     nop
manual_place_end:
