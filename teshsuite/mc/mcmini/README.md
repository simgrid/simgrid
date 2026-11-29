# Tests from McMini

These programs come from the tests of McMini (https://github.com/mcminickpt/mcmini), a model checker for multithreaded
programs, under the GPL (version 3 or later). They exercise the synchronization primitives that sthread intercepts:
threads, mutexes, condition variables, semaphores and barriers. They run under `simgrid-mc` when SimGrid is configured
with `-Denable_testsuite_McMini=ON` (sthread and the model checker are needed too).

McMini puts the correct programs in `test/program/` and the programs that deadlock in `test/deadlock_program/`. Here,
the name of each program gets the suffix `_ok` or `_deadlock` accordingly, if it does not have it already. The last
import was made in November 2026, from McMini's commit 5226d2a.

## Local changes

- The license header of McMini is added at the top of each file.
- The functions other than `main()` are `static`, as SimGrid compiles the tests with `-Wmissing-prototypes`, and the
  files are formatted with SimGrid's clang-format.
- `CustomSemaphore.h` is included from the same directory (it is in the parent directory in McMini).

## Arguments

McMini does not fix the arguments of its tests. The teshes use small values, so that each exploration takes less than
a second while covering the behavior of the program: the deadlock programs are given values for which the deadlock
exists. For `reader_two_writers_cond_ok`, the two kinds of writers are kept, without any reader: with a reader too, the
exploration takes more than a minute.

## Tests not imported

- `philosophers_spurious_deadlock` and `producer_consumer_spurious`: they loop forever without any synchronization, and
  the exploration of an unbounded execution does not complete. The same holds for `reader_writer_fifo_deadlock`,
  whose readers loop forever: with `model-check/max-depth`, SimGrid only explores the first execution up to the bound.
- The two tests of `test/producer-consumer-livelock/`: SimGrid does not detect livelocks.
- `reader_writer_rwlock` and its deadlock variant: sthread does not intercept `pthread_rwlock_*`.
- `reader_writer_rwwlock`: it uses a lock that only McMini emulates, whose implementation is empty.
- `simple_custom_cond_broadcast` (and its deadlock variant) and `reader_writer_lock_reader_preferred` (and its deadlock
  variant): they unlock a mutex that another thread locked, which POSIX leaves undefined and SimGrid refuses.
- `reader_writer_writer_preferred_deadlock`: it is the same program as `reader_writer_writer_preferred_ok`, except for
  names and formatting, so it cannot deadlock.
- `reader_writer_cond_deadlock`: it has no deadlock with one reader and one writer, and the exploration of larger
  configurations takes more than 30 seconds.
- The five tests of `test/data-races/`: they need the instrumentation of the memory accesses (smemory), unlike the
  other tests. They could join the tests of `teshsuite/mc/smemory`.
