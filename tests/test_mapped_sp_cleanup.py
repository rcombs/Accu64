"""Mapped-SP profiles must retain video/device cleanup when adding mask hooks."""
from pathlib import Path
import unittest

from tests.test_run_options import definition, run_c

ROOT = Path(__file__).resolve().parents[1]


class MappedSpCleanupTests(unittest.TestCase):
    def test_profile_preparation_registers_complete_cleanup(self):
        source = (ROOT / 'src/rdp/rdp_mapped_sp_phase.c').read_text()
        program = r'''
#include "accu64.h"
#include <assert.h>
#define PARCEL_CODE
#define RELEASE_CODE
#define TV_NTSC 1
#define PROGRAM_WORDS 1
#define BAD_SETUP 1
#define CAUSE_IP2 0x400u
#define SP_STATUS_SIG0 0x80u
#define SP_STATUS_SIG1 0x100u
#define SP_STATUS_SIG2 0x200u
#define SP_WSTATUS_CLEAR_SIG0 0x200u
#define SP_WSTATUS_SET_SIG0 0x400u
#define SP_WSTATUS_CLEAR_SIG1 0x800u
#define SP_WSTATUS_SET_SIG1 0x1000u
#define SP_WSTATUS_CLEAR_SIG2 0x2000u
#define SP_WSTATUS_SET_SIG2 0x4000u
#define PARCEL_SIGNALS (SP_STATUS_SIG0 | SP_STATUS_SIG1)
#define RELEASE_SIGNALS (PARCEL_SIGNALS | SP_STATUS_SIG2)
#define C0_STATUS() 0x1001u
#define C0_WRITE_STATUS(value) ((void)(value))
static uint32_t mask, status, parcel_saved_mask;
static volatile uint32_t *const mi_mask = &mask, *const sp_status = &status;
static unsigned saved_video, restored;
static void (*cleanup)(void);
static const uint32_t accu_mapped_release_rsp[] = {0};
#define accu_mapped_release_rsp_end (accu_mapped_release_rsp + 1)
static unsigned get_tv_type(void) { return TV_NTSC; }
static bool accu_rdp_claim(struct accu_result *r) { (void)r; return true; }
static bool accu_overlap_sp_claim(struct accu_result *r) { (void)r; return true; }
static void accu_probe_save_video(void) { ++saved_video; }
void accu_on_cleanup(void (*fn)(void)) { cleanup = fn; }
static bool accu_rsp_dma_work_prepare(const uint32_t *code, unsigned words)
{ (void)code; (void)words; return true; }
void accu_exact(struct accu_result *r, uint32_t a, uint32_t b)
{ (void)r; (void)a; (void)b; assert(false); }
void accu_skip(struct accu_result *r, uint32_t why)
{ (void)r; (void)why; assert(false); }
static void dma_barrier(void) {}
static void restore(void) { assert(saved_video == 1); ++restored; }
'''
        for name, prefix in [('restore_parcel_mask', 'PARCEL_CODE'),
                             ('restore_parcel_signals', 'PARCEL_CODE'),
                             ('restore_parcels', 'PARCEL_CODE'),
                             ('restore_late_parcels', 'PARCEL_CODE'),
                             ('restore_release_signals', 'RELEASE_CODE'),
                             ('restore_release', 'RELEASE_CODE')]:
            program += definition(source, f'{prefix} static void {name}(')
        # Execute each real preparation path through its final cleanup
        # registration, stopping before the hardware measurement body.
        for name, prefix, boundary in [('test_parcels', 'PARCEL_CODE', '    struct parcel_report *const p'),
                                       ('test_release_phase', 'RELEASE_CODE', '    struct release_report *const report')]:
            body = definition(source, f'{prefix} static void {name}(')
            program += body[:body.index(boundary)] + '}\n'
        program += r'''
int main(void)
{
    for (unsigned profile = 0; profile < 3; ++profile) {
        mask = 0x2d; status = SP_STATUS_SIG0 | SP_STATUS_SIG2;
        saved_video = restored = 0; cleanup = NULL;
        struct accu_result result = {0};
        if (profile < 2) test_parcels(&result, profile == 1);
        else test_release_phase(&result);
        assert(cleanup && !restored && mask == 0x556);
        cleanup();
        assert(restored == 1);
        assert(mask & (2u << 6)); /* Restore the initially enabled VI mask. */
        if (profile == 1)
            assert(status == (SP_WSTATUS_SET_SIG0 | SP_WSTATUS_CLEAR_SIG1));
        if (profile == 2)
            assert(status == (SP_WSTATUS_SET_SIG0 | SP_WSTATUS_CLEAR_SIG1 | SP_WSTATUS_SET_SIG2));
    }
    return 0;
}
'''
        run_c(program, [])
