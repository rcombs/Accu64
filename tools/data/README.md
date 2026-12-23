# Descriptor policy export

`test_policy.json` is generated from the compiled `ACCU_TEST_TABLE`
descriptors by `tools/build_test_registry.py`, as part of the ROM build.
Do not edit it or register IDs here. Keep it checked in so portable host
checks do not require an N64 SDK installation. Changes to test flags and
result formats belong in the owning test table. Rebuilding refreshes this
derived index. The packet decoder uses `signed_observation` to interpret
the value and endpoints of observations with a signed detail format.

The complete per-build metadata is also written to
`build/test_manifest.json` for validation and archival alongside the ROM.
