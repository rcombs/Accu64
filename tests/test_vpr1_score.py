"""Exercise the VPR1 bracket and shared-resident checks used by the ROM."""

import os
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory
import unittest

ROOT = Path(__file__).resolve().parents[1]
PROGRAM = r'''
#include "rdp/rdp_pressure_vertical_layout.h"
#include "rdp/rdp_pressure_vertical_score.h"
#include <assert.h>

int main(void) {
    const struct count_band reference = {-7950, -6900};
    struct count_band contact = intersect((struct count_band){-8078, -7950}, reference);
    assert(contact.lo == -7950 && contact.hi == -7950);
    contact = intersect((struct count_band){-9000, -7951}, reference);
    assert(contact.lo > contact.hi);

    assert(vpr_irq_width_valid((struct count_band){171000, 171000 + VP_IRQ_MAX_WIDTH}, VP_IRQ_MAX_WIDTH));
    assert(!vpr_irq_width_valid((struct count_band){171000, 171001 + VP_IRQ_MAX_WIDTH}, VP_IRQ_MAX_WIDTH));
    assert(!vpr_irq_width_valid((struct count_band){171100, 171000}, VP_IRQ_MAX_WIDTH));

    /* Compact arms can pass each independent overlap. The resident value
       needed by the interaction then falls outside its own reference. */
    const struct count_band resident = {-8100, -7940}, dirty = {-11540, -11350};
    const struct count_band interaction = {-3350, -2030};
    contact = intersect(difference(dirty, resident), interaction);
    assert(contact.lo <= contact.hi);
    contact = constrain_resident(intersect(resident, reference), dirty, interaction);
    assert(contact.lo == -7950 && contact.hi == -8000);

    /* Opposite pressure constraints must share one resident witness. */
    const struct count_band candidate = {-10, 10}, allowed = {-2, 2};
    const struct count_band clean = {1, 4}, dirty_other = {-5, -2};
    contact = constrain_resident(candidate, clean, allowed);
    contact = constrain_resident(contact, dirty_other, allowed);
    assert(contact.lo == -1 && contact.hi == 0);
    contact = constrain_resident(contact, (struct count_band){3, 5}, allowed);
    assert(contact.lo > contact.hi);
}
'''


class Vpr1ScoreTest(unittest.TestCase):
    def test_touch_disjoint_width_and_joint_constraints(self):
        with TemporaryDirectory() as temp:
            work = Path(temp)
            (work / "check.c").write_text(PROGRAM)
            subprocess.run([os.environ.get("CC", "cc"), "-std=c11", "-Wall", "-Wextra", "-Werror",
                            "-I", str(ROOT / "src"), str(work / "check.c"), "-o", str(work / "check")], check=True)
            subprocess.run([work / "check"], check=True)
