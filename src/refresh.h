#ifndef ACCU64_REFRESH_H
#define ACCU64_REFRESH_H

#include "accu64.h"

/* Caller owns VI_CONTROL and CPU Status: blank scanout and mask interrupts
 * before beginning. Cache/data preparation and the probe must fit in 3 ms
 * between pause and resume. Keep C data verification outside that window.
 * Every caller must run under accu_run_guarded, which owns final restoration. */
bool accu_refresh_begin(struct accu_result *);
/* Keep a settled horizontal period across parked-VI probe windows.
 * Recovery sweeps use the fast period. Each probe acquires a fresh edge. */
bool accu_refresh_begin_horizontal(struct accu_result *, unsigned total);
/* CPU cache/refill cohorts additionally suppress the vertical fetch window.
 * The assembly must align after cache preparation and stop VI before scoring.
 * Quiet probes use a long line period; recovery sweeps retain the fast period. */
enum accu_refresh_timeout {
    ACCU_REFRESH_NO_TIMEOUT, ACCU_REFRESH_BANK_EDGE_TIMEOUT,
    ACCU_REFRESH_BANK_SWEEP_TIMEOUT, ACCU_REFRESH_VI_FIELD_TIMEOUT,
};
enum accu_refresh_timeout accu_refresh_timeout_reason(void);
bool accu_refresh_quiet_begin(struct accu_result *);
bool accu_refresh_quiet_pause(struct accu_result *);
struct accu_refresh_edge { uint32_t lower, upper; };
/* Observe the live cadence with refresh enabled and no window open. */
bool accu_refresh_bank_edge(struct accu_refresh_edge *);
/* Matched contention windows retain refresh in the treatment. Both modes
 * use the same edge witness and settling delay; ending restores refresh. */
bool accu_refresh_window(struct accu_result *, bool automatic, struct accu_refresh_edge *);
bool accu_refresh_rising_window(struct accu_result *, bool automatic, struct accu_refresh_edge *);
/* Bracket a rising edge with a preloaded poll while VI is parked.
 * A nonzero total selects a temporary period. Zero keeps the fast period.
 * Refresh recovery always reinstates the fast period. */
bool accu_refresh_rising_window_horizontal(struct accu_result *, struct accu_refresh_edge *, unsigned total);
bool accu_refresh_pause(struct accu_result *);
bool accu_refresh_resume(struct accu_result *);

uint32_t accu_refresh_devices_busy(void);
void accu_refresh_bank_fault(void);

enum { RI_BANK_WITNESS = 1230, RI_ROW_WITNESS = 1231, VI_SETUP_WITNESS = 1232, VI_RESTART_WITNESS = 1233, VI_PUBLICATION_WITNESS = 1234, VI_ROLLOVER_WITNESS = 1235 };
enum { RI_BANK_PROGRESS_PROFILE = 1, RI_BANK_OBSERVER_PROFILE = 4 };
void accu_refresh_progress(struct accu_result *, unsigned id, bool observer_controls);
void accu_vi_rollover(struct accu_result *);
extern const struct accu_test accu_refresh_bank_tests[];
extern const struct accu_test_meta accu_meta_ri_extended, accu_meta_ri_control;
struct text_chunk;
void accu_vi_rollover_emit(struct text_chunk *, void (*emit)(struct text_chunk *, const char *, ...));
void accu_vi_setup_before_park(void);
void accu_vi_setup_witness(struct accu_result *);
void accu_vi_setup_emit(struct text_chunk *, void (*emit)(struct text_chunk *, const char *, ...));
void accu_vi_restart_witness(struct accu_result *);
void accu_vi_restart_emit(struct text_chunk *, void (*emit)(struct text_chunk *, const char *, ...));
void accu_vi_publication_witness(struct accu_result *);
extern const struct accu_test_meta accu_meta_vi_publication;
void accu_vi_publication_emit(struct text_chunk *, void (*emit)(struct text_chunk *, const char *, ...));
void accu_refresh_bank_emit(unsigned id, struct text_chunk *,
                           void (*emit)(struct text_chunk *, const char *, ...));

/* Observe a diagnostic override after programming VI timing on the idle bus. */
extern unsigned accu_refresh_cadence_total;
void accu_refresh_cadence_select(unsigned total);
void accu_refresh_cadence_witness(void);
void accu_refresh_cadence_emit(unsigned id, unsigned visit, struct text_chunk *,
                               void (*emit)(struct text_chunk *, const char *, ...));

/* Fault guard hooks, independent of the test's device cleanup callback. */
void accu_refresh_fault(void);
void accu_refresh_cleanup(struct accu_result *);

#endif
