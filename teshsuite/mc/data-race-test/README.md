# data-race-test test suite

The `upstream/` directory holds the tests of data-race-test, the project of the first ThreadSanitizer (the one based on
Valgrind), by Google. They were written from 2008 to compare data race detectors (Helgrind, DRD, ThreadSanitizer) on
small programs, each describing a synchronization scenario and whether it has a data race. Valgrind ships a 2008 copy of
them (`drd/tests/tsan_unittest.cpp`), while `upstream/` comes from the last revision (4440) of the project, which has
about 100 more tests. We retrieved this code from https://code.google.com/archive/p/data-race-test/ in November 2026.

- `racecheck_unittest.cc` and `posix_tests.cc`: the tests.
- `old_test_suite.h` and `test_utils.h`: the test infrastructure.
- `thread_wrappers.h` and `thread_wrappers_pthread.h`: the thread, mutex, condition variable, barrier and queue classes
  used by the tests, written with pthread.
- `dynamic_annotations.{h,c}`: the annotations used by the tests to give their expected races, and by some tests to
  describe a synchronization that the tool cannot see.

The files of `upstream/` are only changed as follows, besides being formatted with clang-format:

- The tests include `testing_mock.h` instead of `<gtest/gtest.h>` and `gtest_fixture_injection.h`. The latter
  only flushed the expected races at the end of each test, which does nothing here, so it is not kept.
- `old_test_suite.cc` and `test_utils.cc` are not kept: `main.cpp` replaces the first one, and `annotations.c` the only
  function of the second one.
- `dynamic_annotations.c` does not include `valgrind.h`: it then detects Valgrind through the `RUNNING_ON_VALGRIND`
  environment variable.
- `posix_tests.cc` includes `<sys/wait.h>`, that newer versions of the libc no longer include indirectly.
- `dynamic_annotations.c` does not define `AnnotateExpectRace()`, which `annotations.c` defines.
- `EnableRaceDetectionTest` does 1 iteration instead of 1000, which only made it longer.
- `GetAddrInfoTest` is removed: it only checks `getaddrinfo()`, and its outcome depends on the network.

## Running the tests

Configure SimGrid with `-Denable_testsuite_DRT=ON`, which needs sthread and smemory, then run
`ctest -R drt-`. Each test is a separate ctest case, named after the test: `drt-test01` for the tests registered with
`REGISTER_TEST`, and `drt-PositiveTests.LockThenNoLock` for the ones written with googletest's `TEST`. The tests that
upstream does not run by default (`EXCLUDE_FROM_ALL`, `RACE_DEMO`, `DISABLED_`) are left out, as well as the stress and
performance tests, that no exhaustive exploration can complete, and the tests disabled here (see below): 194 tests
remain.

### Disabled tests

These tests make the program run forever without any transition, so `simgrid-mc` waits for it forever. They are
marked `DISABLED_` or `EXCLUDE_FROM_ALL` in `upstream/` until sthread intercepts the functions that they rely on:

- The tests using `StealthNotification` to order their threads: test51, test52, test94, test102, test143,
  `FalseNegativeOfFastModeTest`, `RaceDetectedAfterJoin`, `LockThenNoLock`, `test146` and `MutexNotPhbTest`. This
  class of `test_utils.h` makes a thread wait for another one by spinning on `sched_yield()`, which sthread does not
  intercept: the waiting thread never gives control back. sthread should intercept `sched_yield()` as a yield of the
  actor (`simgrid::s4u::this_actor::yield()`). The polling loop would then be an unbounded execution of the program,
  which the model checker should detect instead of exploring it forever.
- `SocketIOSynchronization`, which synchronizes two threads through a socket: the reading thread blocks in a real
  `read()`, and with it all the threads of sthread, which share a single system thread. sthread should intercept the
  operations on sockets and pipes (`socket`, `socketpair`, `pipe`, `read`, `write`, `recv`, `send`, `accept`,
  `connect`, `poll`, `select`, `epoll_wait`) as simcalls that block the actor until its peer acts.

- `main.cpp` runs the test given on the command line, and `testing_mock.h` replaces the part of googletest that the
  tests use.
- `annotations.c` answers the queries of the tests as ThreadSanitizer in pure happens-before mode, which is what the
  model checker is, and prints the races that the tests announce with `ANNOTATE_EXPECT_RACE`. The other annotations
  do nothing.
- `data-race-test.py` runs a test under `simgrid-mc` (ODPOR reduction, at most 60 seconds), and checks its outcome:
  a race is expected if the test announces one. `deviations.txt` lists the tests whose outcome differs, with the
  reason. The outcome is one of `race`, `no-race`, `deadlock`, `crash` (of the program), `checker-crash` (of
  `simgrid-mc`), `timeout` or `other`. The tests expected to time out only run for half a second, which checks that
  nothing happens meanwhile (a crash or a race) without spending a minute on each.

## Status

On November 2026, 124 tests give the outcome that they announce: 51 races and 73 correct programs. The 70 others are
listed in `deviations.txt`, with the outcome that they currently give.

### Tests that pass

- Synchronization through mutexes, condition variables, `Mutex::Await` and `LockWhen` (implemented with condition
  variables), semaphores, thread creation and join, and the producer-consumer queues and thread pools of
  `thread_wrappers.h`, built on them.
- Races on global variables, on the heap, and on the stack of the main thread or of other threads (`MemoryTypes`).
- Blocks freed by a thread and reallocated by another one (test79, test134): smemory frees the blocks of the
  application at the next transition of their actor, so that the race detector applies the free before any reuse.
- Accesses of various sizes and alignments (`WeirdSizesTests`), signals (`Signals`), and the tests that upstream
  labels FP: false positives of the hybrid detectors of the time, that a pure happens-before detector avoids.

### Tests that fail

- **True races found by the exhaustive exploration (7 tests).** test46, test47, test65, test139, test148 and
  `PositiveTests.test122` are labeled as true races, but only announced to the detectors that could find them on a
  single execution. `NegativeTests.test75` is labeled as
  correct, but only a sleep orders its `sem_trywait` after the write. Reporting these races is right: these tests
  could be fixed upstream-style, by announcing their race.
- **Dynamic annotations (7 tests).** The model checker ignores the annotations describing benign races, ignored
  accesses or user-defined synchronization (test56, test59, test125, `BenignRaceInDtor`, `AnnotateIgnoreReadsTest`,
  `AnnotateIgnoreWritesTest`, `EnableRaceDetectionTest`), so it reports the races that they hide.
- **StealthNotification (1 test).** This class of `test_utils.h` makes a thread wait for another one by polling a
  flag hidden from the detector by annotations, to order the threads without any synchronization. In
  `FlushVsJoin`, the model checker reports the race on that flag. The other tests using this class are disabled (see
  above).
- **Tool configuration (4 tests).** `IgnoreTests` and `SuppressionTests` need the ignore and suppression files of the
  original ThreadSanitizer: they are candidates for removal.
- **Primitives that sthread does not intercept (8 tests).** Spin locks (test27, test153), `pthread_once` (test108,
  `PthreadOnceTest`), and the thread-safe initialization of static variables (test114; in test117, libstdc++ even
  sees a recursive initialization). All the threads of sthread run on a single system thread, so they also share
  their thread-local variables (`PerThreadTest`), and the destructors of `pthread_key_create` never run
  (`TSDDestructorTest`).
- **Barriers initialized before `main` (4 tests).** `NegativeTests.Barrier`, test76, test77 and test78 use a global
  `Barrier`, initialized in a static constructor. sthread is not started yet, so it lets the libc initialize it, and
  crashes when the barrier is then used within the simulation. Mutexes escape this problem only because their lazy
  initialization tests a field that the libc leaves at zero.
- **Timed waits (3 tests).** The exploration considers that any timed wait may expire, whatever its duration. test19
  and test25 assert that their wait (of `INT_MAX` milliseconds) does not expire, and test99 waits in a loop.
- **Unbounded executions and long explorations (17 tests).** Six tests poll a condition in a loop (test22, test61,
  test68, test69, `HarmfulRaceInDtorA`, `BenignRaceTest`): their executions are unbounded, and the depth-first
  exploration overflows the stack of `simgrid-mc` (`checker-crash`), quickly except in test61, which is therefore
  expected to time out. Eleven others do not complete in 60 seconds, among which
  `ThreadPoolFNTests.TwoProducersOneConsumer`: its two closures run on the same thread, so it has no data race for a
  happens-before detector (hence its FN label), but its thread pools sleep in loops.
- **More than 31 threads (2 tests).** test109 and `MmapTest` exceed the limit of the model checker.
- **Accesses inside the libc (11 tests).** The libc is not instrumented, so the races in the string functions
  (`RaceInStrlen1` and the 8 following tests) and on the arguments of `fwrite` and `puts` (`PrintfTests`) are missed.
- **System calls and environment (6 tests).** Synchronization through `epoll` or files is not modeled (`epollTest`,
  `FileIOSynchronization`), and sthread refuses to `unlink` a file that it did not see created (test141). A mapping at a
  fixed address keeps the accesses of the previous one (`MmapRegressionTest`). `PthreadCreateFailureTest` expects
  `pthread_create` to fail, and SimGrid refuses to unlock a mutex owned by another thread
  (`UnlockingALockHeldByAnotherThread`).

### Work to do, by component

- **Model checker.**
  - The depth-first exploration recurses once per transition, so unbounded executions overflow the stack of
    `simgrid-mc` instead of reaching a timeout or a depth limit (6 tests).
  - The limit of 31 threads (2 tests).
- **sthread.**
  - Barriers initialized before `main` (4 tests): sthread could remember the barriers that the libc initialized for
    it, and create its own ones on their first use within the simulation.
  - Spin locks, `pthread_once` and `__cxa_guard_*` (5 tests), which only need to be intercepted.
  - Thread-local variables and the destructors of `pthread_key_create` (2 tests), which need each simulated thread to
    have its own thread-local storage.
  - The synchronization through files (2 tests), and `unlink` of a file not created through sthread. The
    interceptions needed by the disabled tests are listed above.
- **smemory.**
  - The accesses inside the libc (11 tests): the string functions and `fwrite` or `puts` could record the accesses to
    their arguments, as SMPI does for the buffers of its communications.
  - The annotations (7 tests): `ANNOTATE_BENIGN_RACE` and the ignored accesses could be supported, user-defined
    synchronization is harder.
  - In replay mode, SimGrid displays the backtrace of each transition with code that may call the instrumented template
    functions of the application (e.g. `std::char_traits<char>::copy`, to which the dynamic linker binds calls of the
    libstdc++). These accesses are recorded as accesses of the actor, and may report spurious races (seen when
    replaying an execution of test79): the observer should ignore the accesses done while sthread is disabled.
- **The tests.**
  - Remove the tests of the original tool's configuration (`IgnoreTests`, `SuppressionTests`) and of its error paths
    (`PthreadCreateFailureTest`, `UnlockingALockHeldByAnotherThread`).
  - Make the 7 tests with a true race announce it.
  - The timed waits that must not expire (test19, test25, test99), and the tests that are too long to explore (10
    tests), may be shortened or removed.

## License

The tests and their infrastructure are under the GPL (version 2 or later), as stated in their headers.
`dynamic_annotations.{h,c}` are under a BSD-style license. These programs are only used
for testing and are not linked with the SimGrid library.
