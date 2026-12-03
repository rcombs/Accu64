# Exception recovery

ID 1 deliberately executes a CPU BREAK in normal kernel code. Accu64
records CP0 Cause, EPC and BadVAddr, returns through libdragon's exception
epilogue and ERET, then restores the runner stack and jumps back to the
test driver. ID 2 checks that ID 1's cleanup actually ran. Continuing
through subsequent tests confirms that the interrupt return was usable.

Each test can register one cleanup function before touching shared state.
Cleanup runs on normal return and after recoverable test exceptions. It
must have bounded waits and use state stored beyond the test's stack.
The driver restores the saved CP0 Status after cleanup. Tests that
temporarily change other processor or device state also restore it when
hardware supports that operation.

Libdragon must reach the critical exception callback with a usable handler
stack to recover. A blocked bus, overwritten exception vector, or a fault
during cleanup can stop the whole run. Bounded device polling is the primary
defense against hangs. Emulator watchdogs should also set a host deadline.
