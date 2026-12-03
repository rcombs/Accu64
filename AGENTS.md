# Accu64 commit structure

Order commits in a group as follows, omitting categories with no changes.

1. Build-system changes.
2. General test harness changes.
3. Changes to existing tests, grouped by hardware subsystem.
4. New tests, grouped by hardware subsystem.
5. General documentation.
6. Validation records and console screenshots.

Each commit must build on top of the commits that precede it. Keep coupled
changes together when splitting them would leave a broken build or an
incomplete change. For example, include a required test modification with its
build-system change. Adjust the order when dependencies require it. Verify the
build at each commit boundary.
