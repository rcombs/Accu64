#define DENSE_FIXED_TRAIN 1
#define DENSE_MID_AGE DF_CRP_MID_AGE
#define accu_rdp_dense_fill_image accu_crossed_pressure_image
#define accu_rdp_dense_fill_store accu_crossed_pressure_store
#define accu_rdp_dense_fill_trace accu_crossed_pressure_first_result
#include "rdp_dense_fill_program.S"

    .set push
    .set noreorder
    .balign 32
    .globl accu_crossed_pressure_target
accu_crossed_pressure_target:
    jr      $ra
     addiu  $v0,$v0,1
    .space 24
    .set pop
