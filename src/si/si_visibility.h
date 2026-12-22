#ifndef ACCU64_SI_VISIBILITY_H
#define ACCU64_SI_VISIBILITY_H

#include <stdint.h>

enum { SI_VIS_NO_WIRE = 545, SI_VIS_P1, SI_COMPLETION_OWNER = 559, ACCU_SI_POSTED_READ_SCOPE = 4 };
enum {
    ACCU_SI_POSTED_PROBE_SCOPE = 8, ACCU_SI_POSTED_CONTROL_SCOPE = 12,
    ACCU_SI_POSTED_PHASE_SCOPE = 16, ACCU_SI_POSTED_RETURN_SCOPE = 20, ACCU_SI_IDLE_READ_SCOPE = 24,
};
enum { ACCU_SI_STARTUP_SCOPE = 4, ACCU_SI_RESET_ABSENT_SCOPE = 8, ACCU_SI_EEPROM_IRQ_SCOPE = 8 };
struct accu_result;
void accu_si_eeprom_read_scope(struct accu_result *);
void accu_si_eeprom_irq_scope(struct accu_result *);

enum {
    SI_RAPID_BATCH = 551,
    SI_BURST_NO_WIRE = 552, SI_BURST_P1, SI_BURST_READ_2, SI_BURST_READ_3,
    SI_BURST_READ_4, SI_BURST_RESET_1, SI_BURST_RESET_4, SI_BURST_END,
};
enum { SI_VIS_BEFORE, SI_VIS_IMMEDIATE, SI_VIS_CHANGED, SI_VIS_IRQ, SI_VIS_ACK, SI_VIS_SAMPLES };

struct si_visibility_sample {
    int32_t word_begin, word_end, mi_begin, mi_end;
    uint32_t word, status, mi;
};

struct si_visibility_trace {
    uint32_t connected, info, seen;
    uint32_t cached_before[2], cached_after[2], refilled[2];
    int32_t change_lower, irq_lower;
    struct si_visibility_sample samples[SI_VIS_SAMPLES];
    uint32_t write_cursor, write_status, write_mi;
    uint32_t irq_status, irq_mi;
};

volatile const struct si_visibility_trace *accu_si_visibility_trace(unsigned id);

struct text_chunk;
void accu_si_owner_emit(unsigned id, struct text_chunk *,
                        void (*emit)(struct text_chunk *, const char *, ...));
void accu_si_burst_emit(unsigned id, struct text_chunk *,
                        void (*emit)(struct text_chunk *, const char *, ...));

#endif
