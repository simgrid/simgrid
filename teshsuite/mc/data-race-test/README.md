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
- test103 uses 3 mutexes and 2 threads instead of 6 mutexes and 4 threads, and test142 exchanges 2 messages instead of
  1000, so that their exploration completes in less than 2 seconds. The intersections of locksets that test103
  checks with more mutexes only matter to the lockset-based detectors; for a happens-before detector, it still checks
  the synchronization through nested mutexes.
- `GetAddrInfoTest` is removed: it only checks `getaddrinfo()`, and its outcome depends on the network.
- `LockfTest` is removed: its authors marked it as broken, as they misunderstood the semantics of `lockf()`.
- All the tests are enabled, including the ones that upstream did not run by default (`EXCLUDE_FROM_ALL` or `RACE_DEMO`
  flags, `DISABLED_` prefix): the stress and performance tests, the demonstrations of false positives of the original
  detectors, the tests of its features and the tests that its authors disabled. A test that does not pass here is our
  problem, whatever its upstream status. The only `DISABLED_` and `EXCLUDE_FROM_ALL` markers left are the ones of the
  tests disabled here (see below), marked by a comment, and two variants of `PerThreadTest` and `SimpleDeathTest`
  that are only compiled on Windows.

## Running the tests

Configure SimGrid with `-Denable_testsuite_DRT=ON`, which needs sthread and smemory, then run
`ctest -R drt-`. Each test is a separate ctest case, named after the test: `drt-test01` for the tests registered with
`REGISTER_TEST`, and `drt-PositiveTests.LockThenNoLock` for the ones written with googletest's `TEST`. All the tests are
run, except the ones disabled here (see below): 247 tests.

### Disabled tests

The tests disabled here are marked `DISABLED_` or `EXCLUDE_FROM_ALL` in `upstream/`, with a comment.

Some tests make the program run forever without any transition: `simgrid-mc` stops them after
`model-check/transition-timeout` (10 seconds by default). They are disabled until sthread intercepts the functions
that they rely on:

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
- test58, whose two threads synchronize by spinning on two flags, without any synchronization primitive. Handling it
  needs to detect such spin loops (see the work to do on the model checker).

Some stress and performance tests do not complete in 20 seconds, as their exploration is too large: test72, test509,
test512, test513, and `ManySmallObjectsTwoThreadsTest`. `ManyAccessesNoRace2Test`, `ManyAccessesNoRace4Test`,
`ManyAccessesNoRace8Test` and `ManyAccessesNoRace16Test` are only larger variants of `ManyAccessesNoRace1Test` (2 to 16
threads instead of 1), which passes in about 9 seconds.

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

On November 2026, 146 tests give the outcome that they announce: 53 races and 93 correct programs. The 101 others are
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
- Some stress and performance tests that upstream did not run by default, like `ManyAccessesNoRace1Test`, test504,
  test505, test507, test508 and test511, and tests of `std::string` (`EmptyRepTest`, `StdStringDtorVsAssign`,
  test116).

### Tests that fail

- **True races found by the exhaustive exploration (9 tests).** test46, test47, test65, test137, test139, test148
  and `PositiveTests.test122` are labeled as true races, but only announced to the detectors that could find them on
  a single execution. test83 publishes an object without synchronization. `NegativeTests.test75` is labeled as
  correct, but only a sleep orders its `sem_trywait` after the write. Reporting these races is right: these tests
  could be fixed upstream-style, by announcing their race.
- **Dynamic annotations (7 tests).** The model checker ignores the annotations describing benign races, ignored
  accesses or user-defined synchronization (test56, test59, test125, `BenignRaceInDtor`, `AnnotateIgnoreReadsTest`,
  `AnnotateIgnoreWritesTest`, `EnableRaceDetectionTest`), so it reports the races that they hide.
- **StealthNotification (1 test).** This class of `test_utils.h` makes a thread wait for another one by polling a
  flag hidden from the detector by annotations, to order the threads without any synchronization. In
  `FlushVsJoin`, the model checker reports the race on that flag. The other tests using this class are disabled (see
  above).
- **Tool configuration (5 tests).** `IgnoreTests`, `SuppressionTests` and test128 need the ignore and suppression files
  of the original ThreadSanitizer: they are candidates for removal.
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
- **Polling loops (12 tests).** These tests poll a condition in a loop: test22 (with timed waits), test61, test68,
  test69, `HarmfulRaceInDtorA` and `BenignRaceTest`; test23 retries `TryLock` until it succeeds; test53 and test54
  read a flag under a mutex until it is set; test92, `PublisherReader` and `PublisherAccessor` read a pointer under a
  mutex until it is published. Their executions are unbounded: the exploration does not complete, or its depth-first
  search overflows the stack of `simgrid-mc` (`checker-crash`). Detecting such loops would fix them (see the work to
  do on the model checker).
- **Explorations too large (3 tests).** test38 and test40 have 4 threads synchronizing through mutexes and two
  producer-consumer queues, like test29, which passes but takes about 25 seconds: removing a thread or a queue would
  remove what they check, and their sleeps do not matter (test29 explores the same 11616 traces without them).
  `ThreadPoolFNTests.TwoProducersOneConsumer` has two producer pools and one consumer pool, the minimum to have two
  closures run on the same thread: this hides the race on `RACEY` to any detector (hence its FN label), and leaves no
  race for a happens-before detector either.
- **More than 31 threads (8 tests).** test33, test109, test112, test151, test506, `MmapTest`,
  `StartAndJoinManyThreads` and `ThreadTree7` exceed the limit of the model checker.
- **Accesses inside the libc (13 tests).** The libc is not instrumented, so the races in the string functions
  (`RaceInStrlen1` and the 8 following tests) and on the arguments of `fwrite`, `puts`, `printf` and `sprintf`
  (`PrintfTests`) are missed.
- **System calls and environment (6 tests).** Synchronization through `epoll` or files is not modeled (`epollTest`,
  `FileIOSynchronization`), and sthread refuses to `unlink` a file that it did not see created (test141). A mapping at a
  fixed address keeps the accesses of the previous one (`MmapRegressionTest`). `PthreadCreateFailureTest` expects
  `pthread_create` to fail. SimGrid refuses to unlock a mutex owned by another thread
  (`UnlockingALockHeldByAnotherThread`, and test55, which synchronizes with `TryLock`), and to destroy a locked mutex
  (test124).
- **Long executions (11 tests).** Stress tests (test35, test62, test82, test154, test400, test502, test503, test510,
  `ManyLockSetsTest`, `ManyLocksUnlocks` and `ManyLocksUnlocks2`) do so many operations that the depth-first
  exploration overflows the stack of `simgrid-mc`.
- **Atomics (3 tests).** smemory does not support atomic operations yet: test80 and test81, which count references
  with atomics, crash, and test401 reports a race.
- **Tests of features of the original detector (3 tests).** test89 (debug information of the reports), test100
  (initialization bit) and test107 (`ANNOTATE_EXPECT_RACE` itself) do not announce the outcome that they have here.
- **Not understood yet (3 tests).** test73 (a stress test whose program aborts), `DifferentSizeAccessStressTest` and
  `FlushStateTest`, which report a race.

### Work to do, by component

- **Model checker.**
  - The depth-first exploration recurses once per transition, so unbounded or long executions overflow the stack of
    `simgrid-mc` instead of reaching a timeout or a depth limit (17 tests).
  - The limit of 31 threads (8 tests).
  - The detection of spin loops, which make the program run forever with or without transitions (test58, and the
    tests using `StealthNotification` once sthread intercepts `sched_yield()`).
- **sthread.**
  - Barriers initialized before `main` (4 tests): sthread could remember the barriers that the libc initialized for
    it, and create its own ones on their first use within the simulation.
  - Spin locks, `pthread_once` and `__cxa_guard_*` (5 tests), which only need to be intercepted.
  - Thread-local variables and the destructors of `pthread_key_create` (2 tests), which need each simulated thread to
    have its own thread-local storage.
  - The synchronization through files (2 tests), and `unlink` of a file not created through sthread. The
    interceptions needed by the disabled tests are listed above.
- **smemory.**
  - The atomic operations (3 tests).
  - The accesses inside the libc (11 tests): the string functions and `fwrite` or `puts` could record the accesses to
    their arguments, as SMPI does for the buffers of its communications.
  - The annotations (7 tests): `ANNOTATE_BENIGN_RACE` and the ignored accesses could be supported, user-defined
    synchronization is harder.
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
