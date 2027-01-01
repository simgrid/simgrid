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
- The tests that can only fail here, by design, are removed: the tests of the ignore and suppression files of the
  original detector (`IgnoreTests`, `SuppressionTests`, test128), of `ANNOTATE_EXPECT_RACE` itself (test107, which
  announces a race that does not exist), of a failing `pthread_create()` (`PthreadCreateFailureTest`), and of misuses
  of mutexes that SimGrid refuses (`UnlockingALockHeldByAnotherThread`, test124).
- The tests that can never be compiled here are removed: `SemaphoreSync`, `SemaphoreInverse` and test115 (in `#if
  0`), `SignalsAndMallocTestWithMutex` and `SignalsAndMallocTestWithSpinlock` (compiler-based ThreadSanitizer only),
  and `PthreadCondWaitRelativeNpTest` (macOS only).
- 12 tests announce their true race with `ANNOTATE_EXPECT_RACE`, marked as a local change: test46, test75, test83,
  test89, test100, test137, test139, test148 and `FlushStateTest` did not announce it, and test47, test65 and test122
  only announced it to the detectors that are not pure happens-before. An exhaustive exploration finds these races.
- test73 declares `ARR2` as `int64_t` instead of `int`: its accesses went beyond the array and read garbage. It also
  uses 3 threads instead of 16, which was too large to explore.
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
run, except the ones disabled here (see below): 157 tests.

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

### Disabled tests

The tests disabled here are marked `DISABLED_` or `EXCLUDE_FROM_ALL` in `upstream/`, with a comment. They need more
work on SimGrid (see the work to do below), except the stress tests that are too large to explore.

- **No transition (12 tests).** These tests make the program run forever without any transition: `simgrid-mc` stops
  them after `model-check/transition-timeout` (10 seconds by default).
  - test51, test52, test94, test102, test143, `FalseNegativeOfFastModeTest`, `RaceDetectedAfterJoin`,
    `LockThenNoLock`, `test146` and `MutexNotPhbTest` order their threads with `StealthNotification`, a class of
    `test_utils.h` that makes a thread wait for another one by spinning on `sched_yield()`, which sthread does not
    intercept. sthread should intercept it as a yield of the actor (`simgrid::s4u::this_actor::yield()`): the polling
    loop would then be an unbounded execution, which the model checker should detect (see the polling loops below).
  - `SocketIOSynchronization` synchronizes two threads through a socket: the reading thread blocks in a real
    `read()`, and with it all the threads of sthread, which share a single system thread. sthread should intercept
    the operations on sockets and pipes (`socket`, `socketpair`, `pipe`, `read`, `write`, `recv`, `send`, `accept`,
    `connect`, `poll`, `select`, `epoll_wait`) as simcalls that block the actor until its peer acts.
  - test58 synchronizes two threads by spinning on two flags, without any synchronization primitive.
- **Polling loops (11 tests).** These tests poll a condition in a loop: test22 (with timed waits), test61, test68,
  test69, `HarmfulRaceInDtorA` and `BenignRaceTest`; test53 and test54
  read a flag under a mutex until it is set; test92, `PublisherReader` and `PublisherAccessor` read a pointer under a
  mutex until it is published. Their executions are unbounded: the exploration does not complete, or its depth-first
  search overflows the stack of `simgrid-mc`.
- **Long executions (11 tests).** Stress tests (test35, test62, test82, test154, test400, test502, test503, test510,
  `ManyLockSetsTest`, `ManyLocksUnlocks` and `ManyLocksUnlocks2`) do so many operations that the depth-first
  exploration overflows the stack of `simgrid-mc`.
- **Explorations too large (13 tests).** test23 has 4 threads that each take a mutex 20 times, two of them by retrying
  `TryLock` with a `usleep` between attempts: `model-check/spin-trylock` turns these retries into waits, so the
  exploration is finite, but even with 2 iterations per thread it has more than 400,000 traces. test38 and test40 have 4
  threads synchronizing through mutexes and two producer-consumer queues, like test29, which passes but takes about 25
  seconds: removing a thread or a queue would remove what they check, and their sleeps do not matter (test29 explores
  the same 11616 traces without them). `ThreadPoolFNTests.TwoProducersOneConsumer` has two producer pools and one
  consumer pool, the minimum to have two closures run on the same thread: this hides the race on `RACEY` to any detector
  (hence its FN label), and leaves no race for a happens-before detector either. The stress and performance tests
  test72, test509, test512, test513 and `ManySmallObjectsTwoThreadsTest` do not complete in 20 seconds, and
  `ManyAccessesNoRace2Test`, `ManyAccessesNoRace4Test`, `ManyAccessesNoRace8Test` and `ManyAccessesNoRace16Test` are
  only larger variants of `ManyAccessesNoRace1Test` (2 to 16 threads instead of 1), which passes in about 9 seconds.
- **More than 31 threads (8 tests).** test33, test109, test112, test151, test506, `MmapTest`,
  `StartAndJoinManyThreads` and `ThreadTree7` exceed the limit of the model checker.
- **Timed waits (3 tests).** The exploration considers that any timed wait may expire, whatever its duration. test19
  and test25 assert that their wait (of `INT_MAX` milliseconds) does not expire, and test99 waits in a loop.
- **Dynamic annotations (9 tests).** The model checker ignores the annotations describing benign races, ignored
  accesses or user-defined synchronization (test56, test59, test125, `BenignRaceInDtor`, `AnnotateIgnoreReadsTest`,
  `AnnotateIgnoreWritesTest`, `EnableRaceDetectionTest`, `DifferentSizeAccessStressTest`), so it reports the races
  that they hide. `FlushVsJoin` orders its threads with `StealthNotification`, whose flag is only hidden from the
  detector by annotations.
- **Accesses not observed by smemory (17 tests).** The libc is not instrumented, so the races in the string functions
  (`RaceInStrlen1`, `RaceInStrlen2`, `RaceInStrcpy`, `RaceInStrchr`, `RaceInStrchrnul`, `RaceInMemchr`,
  `RaceInStrrchr`, `RaceInStrcmp`, `RaceInStrncmp`) and on the arguments of `fwrite`, `puts`, `printf` and `sprintf`
  (`PrintfTests`) are missed. The accesses written in assembly are not instrumented either, so
  `RepPositive1Test` to `RepPositive4Test`, which write with `rep stos` and `rep movs`, miss their race.
- **Atomics (3 tests).** smemory does not support atomic operations yet: test80 and test81, which count references
  with atomics, crash, and test401 reports a race.
- **Thread-local storage and static initialization (4 tests).** All the threads of sthread run on a single system
  thread, so they share their thread-local variables (`PerThreadTest`), the destructors of `pthread_key_create`
  never run (`TSDDestructorTest`), and the thread-safe initialization of static variables (`__cxa_guard_*`) is not
  intercepted (test114; in test117, libstdc++ even sees a recursive initialization).
- **System calls (5 tests).** Synchronization through `epoll` or files is not modeled (`epollTest`,
  `FileIOSynchronization`), sthread refuses to `unlink` a file that it did not see created (test141), a mapping at a
  fixed address keeps the accesses of the previous one (`MmapRegressionTest`), and SimGrid refuses to unlock a mutex
  owned by another thread, which test55 does to synchronize with `TryLock`.

## Status

On December 2026, 147 tests give the outcome that they announce: 64 races and 83 correct programs. The 10 others are
listed in `deviations.txt`: small fixes in sthread would make 8 of them pass, the 2 others need the model checker to
handle spin loops on atomics.

### Tests that pass

- Synchronization through mutexes, condition variables, `Mutex::Await` and `LockWhen` (implemented with condition
  variables), semaphores, thread creation and join, and the producer-consumer queues and thread pools of
  `thread_wrappers.h`, built on them.
- Races on global variables, on the heap, and on the stack of the main thread or of other threads (`MemoryTypes`), and
  the true races that only an exhaustive exploration finds (the 12 tests that announce them as a local change).
- Blocks freed by a thread and reallocated by another one (test79, test134): smemory frees the blocks of the
  application at the next transition of their actor, so that the race detector applies the free before any reuse.
- Accesses of various sizes and alignments (`WeirdSizesTests`), signals (`Signals`), and the tests that upstream
  labels FP: false positives of the hybrid detectors of the time, that a pure happens-before detector avoids.
- Some stress and performance tests that upstream did not run by default, like `ManyAccessesNoRace1Test`, test504,
  test505, test507, test508 and test511, and tests of `std::string` (`EmptyRepTest`, `StdStringDtorVsAssign`,
  test116).

### Tests that fail

- **Primitives that sthread does not intercept (4 tests).** Spin locks (test27, test153) and `pthread_once` (test108,
  `PthreadOnceTest`).
- **Barriers initialized before `main` (4 tests).** `NegativeTests.Barrier`, test76, test77 and test78 use a global
  `Barrier`, initialized in a static constructor. sthread is not started yet, so it lets the libc initialize it, and
  crashes when the barrier is then used within the simulation.
- **Spin loops on atomics (2 tests).** Each atomic operation of the application is a transition, so a thread that
  waits by polling an atomic makes a new transition at each iteration, and the exploration has a trace for each number
  of iterations: it never ends. In test57, two readers poll `AtomicLoad()` (with `usleep()`, also a transition) until
  two writers have incremented a counter 20 times; `simgrid-mc` runs out of memory after about 30 seconds. In test84,
  a thread polls `AtomicIncrement(&s_x, 0)` until another one increments `s_x`, and then reads `s_y`, which the other
  thread wrote before its increment; it reaches the timeout. Once the exploration ends, test84 should even report no
  race, although it announces one: its increments are sequentially consistent read-modify-writes (`__sync_*`), so the
  one that reads 1 synchronizes with the one that wrote it, and the write of `s_y` happens before its read in the C++
  memory model. The race that test84 announces comes from Helgrind, which did not consider that the bus lock of these
  instructions orders the threads. `model-check/spin-trylock` handles such loops on mutexes, not yet on atomics.

### Work to do, by component

- **Model checker.**
  - The depth-first exploration recurses once per transition, so unbounded or long executions overflow the stack of
    `simgrid-mc` instead of reaching a timeout or a depth limit (the polling loops and the long executions).
  - The detection of spin loops, which make the program run forever with or without transitions (the polling loops,
    test58, the tests using `StealthNotification` once sthread intercepts `sched_yield()`, and the spin loops on
    atomics of test57 and test84). `model-check/spin-trylock` only detects the loops on a failed trylock.
  - The limit of 31 threads (8 tests).
  - The timed waits that expire whatever their duration (3 tests).
- **sthread.**
  - Barriers initialized before `main` (4 tests): sthread could remember the barriers that the libc initialized for
    it, and create its own ones on their first use within the simulation.
  - Spin locks and `pthread_once` (4 tests), which only need to be intercepted, as well as `sched_yield()` (10 tests)
    and `__cxa_guard_*` (2 tests).
  - Thread-local variables and the destructors of `pthread_key_create` (2 tests), which need each simulated thread to
    have its own thread-local storage.
  - The operations on sockets, pipes and files, and `epoll` (4 tests).
- **smemory.**
  - The atomic operations (3 tests).
  - The accesses inside the libc (13 tests): the string functions and `fwrite`, `puts` or `printf` could record the
    accesses to their arguments, as SMPI does for the buffers of its communications.
  - The annotations (9 tests): `ANNOTATE_BENIGN_RACE` and the ignored accesses could be supported, user-defined
    synchronization is harder.

## License

The tests and their infrastructure are under the GPL (version 2 or later), as stated in their headers.
`dynamic_annotations.{h,c}` are under a BSD-style license. These programs are only used
for testing and are not linked with the SimGrid library.
