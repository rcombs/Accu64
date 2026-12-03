/* DPC status combinations, one line per physical CPU arm. */
PAIR_CASE(310, 0, 0x01) /* From 0, clear source (XBUS) must read as 0. */
PAIR_CASE(311, 0, 0x02) /* From 0, set source (XBUS) must read as 1. */
PAIR_CASE(312, 0, 0x03) /* From 0, conflicting source (XBUS) must read as 0. */
PAIR_CASE(313, 7, 0x01) /* From 7, clear source (XBUS) must read as 6. */
PAIR_CASE(314, 7, 0x02) /* From 7, set source (XBUS) must read as 7. */
PAIR_CASE(315, 7, 0x03) /* From 7, conflicting source (XBUS) must read as 7. */
PAIR_CASE(316, 0, 0x04) /* From 0, clear freeze must read as 0. */
PAIR_CASE(317, 0, 0x08) /* From 0, set freeze must read as 2. */
PAIR_CASE(318, 0, 0x0C) /* From 0, conflicting freeze must read as 0. */
PAIR_CASE(319, 7, 0x04) /* From 7, clear freeze must read as 5. */
PAIR_CASE(320, 7, 0x08) /* From 7, set freeze must read as 7. */
PAIR_CASE(321, 7, 0x0C) /* From 7, conflicting freeze must read as 7. */
PAIR_CASE(322, 0, 0x10) /* From 0, clear flush must read as 0. */
PAIR_CASE(323, 0, 0x20) /* From 0, set flush must read as 4. */
PAIR_CASE(324, 0, 0x30) /* From 0, conflicting flush must read as 0. */
PAIR_CASE(325, 7, 0x10) /* From 7, clear flush must read as 3. */
PAIR_CASE(326, 7, 0x20) /* From 7, set flush must read as 7. */
PAIR_CASE(327, 7, 0x30) /* From 7, conflicting flush must read as 7. */
PAIR_CASE(328, 0, 0x3F) /* From 0, conflicting source (XBUS), conflicting freeze, conflicting flush must read as 0. */
PAIR_CASE(329, 1, 0x3F) /* From 1, conflicting source (XBUS), conflicting freeze, conflicting flush must read as 1. */
PAIR_CASE(330, 2, 0x3F) /* From 2, conflicting source (XBUS), conflicting freeze, conflicting flush must read as 2. */
PAIR_CASE(331, 3, 0x3F) /* From 3, conflicting source (XBUS), conflicting freeze, conflicting flush must read as 3. */
PAIR_CASE(332, 4, 0x3F) /* From 4, conflicting source (XBUS), conflicting freeze, conflicting flush must read as 4. */
PAIR_CASE(333, 5, 0x3F) /* From 5, conflicting source (XBUS), conflicting freeze, conflicting flush must read as 5. */
PAIR_CASE(334, 6, 0x3F) /* From 6, conflicting source (XBUS), conflicting freeze, conflicting flush must read as 6. */
PAIR_CASE(335, 7, 0x3F) /* From 7, conflicting source (XBUS), conflicting freeze, conflicting flush must read as 7. */
PAIR_CASE(336, 0, 0x5B) /* From 0, conflicting source (XBUS), set freeze, clear flush must read as 2. */
PAIR_CASE(337, 1, 0x5B) /* From 1, conflicting source (XBUS), set freeze, clear flush must read as 3. */
PAIR_CASE(338, 2, 0x5B) /* From 2, conflicting source (XBUS), set freeze, clear flush must read as 2. */
PAIR_CASE(339, 3, 0x5B) /* From 3, conflicting source (XBUS), set freeze, clear flush must read as 3. */
PAIR_CASE(340, 4, 0x5B) /* From 4, conflicting source (XBUS), set freeze, clear flush must read as 2. */
PAIR_CASE(341, 5, 0x5B) /* From 5, conflicting source (XBUS), set freeze, clear flush must read as 3. */
PAIR_CASE(342, 6, 0x5B) /* From 6, conflicting source (XBUS), set freeze, clear flush must read as 2. */
PAIR_CASE(343, 7, 0x5B) /* From 7, conflicting source (XBUS), set freeze, clear flush must read as 3. */
