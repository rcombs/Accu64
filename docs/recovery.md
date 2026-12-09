# Exception recovery

[Original-console recovery and memory checks](qualification/landing.md#independent-recovery-and-reserved-test-memory)

ID 1 deliberately executes a CPU BREAK in normal kernel code. Accu64
records CP0 Cause, EPC and BadVAddr, returns through libdragon's exception
epilogue and ERET, then restores the runner stack and jumps back to the
test driver. ID 1 verifies that its cleanup ran before it can report the
expected fault. Continuing through subsequent tests confirms that the
interrupt return was usable. Older ROMs reported the cleanup check as ID 2.

Each test can register one cleanup function before touching shared state.
Cleanup runs on normal return and after recoverable test exceptions. It
must have bounded waits and use state stored beyond the test's stack.
The driver restores the saved CP0 Status after cleanup. A test can use
`accu_after_cleanup` to check the result at that point. Tests that
temporarily change other processor or device state also restore it when
hardware supports that operation.

Libdragon must reach the critical exception callback with a usable handler
stack to recover. A blocked bus, overwritten exception vector, or a fault
during cleanup can stop the whole run. Bounded device polling is the primary
defense against hangs. Emulator watchdogs should also set a host deadline.
