/* Copyright (c) 2026. The SimGrid Team. All rights reserved.          */

/* This program is free software; you can redistribute it and/or modify it
 * under the terms of the license (GNU LGPL) which comes with this package. */

/* Systematic test of MPI_Win_lock(): the ranks lock the window of rank 0 with every combination of lock types,
 * arrival orders and lock durations. In each scenario:
 *  - an exclusive lock never overlaps any other lock
 *  - no rank waits if all locks are shared, nor when it is the first one to arrive
 *  - the increments done under exclusive locks with a get and a put are not lost */

#include <mpi.h>
#include <stdio.h>
#include <unistd.h>
#include <time.h>

#define RANKS 4
#define UNIT 0.01    /* In simulated seconds, much more than the duration of the communications */
#define DURATION 0.2 /* Of each scenario, in simulated seconds */

static void sleep_until(double date)
{
  double delay = date - MPI_Wtime();
  if (delay > 0)
    {
      struct timespec ts;
      ts.tv_sec = (time_t)delay;
      ts.tv_nsec = (long)((delay - ts.tv_sec) * 1e9);
      nanosleep(&ts, NULL);
    }
}

int main(int argc, char** argv)
{
  int scenarios = 0;
  int failures  = 0;
  int counter   = 0;
  double start  = 0; /* Of the current scenario. It must be the same date on all ranks to compare their dates */
  int rank;
  int size;
  MPI_Win win;

  MPI_Init(&argc, &argv);
  MPI_Comm_rank(MPI_COMM_WORLD, &rank);
  MPI_Comm_size(MPI_COMM_WORLD, &size);
  if (size != RANKS) {
    fprintf(stderr, "This test needs %d ranks\n", RANKS);
    MPI_Abort(MPI_COMM_WORLD, 1);
  }
  MPI_Win_create(&counter, sizeof(int), sizeof(int), MPI_INFO_NULL, MPI_COMM_WORLD, &win);

  /* Bit r of types is set if the lock of rank r is exclusive, and bit r of lengths if it is a long one */
  for (int types = 0; types < 1 << RANKS; types++)
    for (int lengths = 0; lengths < 1 << RANKS; lengths++)
      for (int first = 0; first < RANKS; first++) {
        int exclusive = (types >> rank) & 1;
        int arrival   = (rank - first + RANKS) % RANKS;
        double hold   = ((lengths >> rank) & 1 ? 2.5 : 0.5) * UNIT;
        double times[2]; /* When this rank got the lock, and when it releases it */
        double all[RANKS][2];

        counter = 0;
        start += DURATION;
        sleep_until(start + arrival * UNIT);
        MPI_Win_lock(exclusive ? MPI_LOCK_EXCLUSIVE : MPI_LOCK_SHARED, 0, 0, win);
        times[0] = MPI_Wtime() - start;
        if (exclusive) {
          int value;
          MPI_Get(&value, 1, MPI_INT, 0, 0, 1, MPI_INT, win);
          MPI_Win_flush(0, win);
          value++;
          sleep_until(start + times[0] + hold);
          MPI_Put(&value, 1, MPI_INT, 0, 0, 1, MPI_INT, win);
          times[1] = MPI_Wtime() - start;
          MPI_Win_unlock(0, win);
        } else {
          sleep_until(start + times[0] + hold);
          times[1] = MPI_Wtime() - start;
          MPI_Win_unlock(0, win);
        }
        MPI_Gather(times, 2, MPI_DOUBLE, all, 2, MPI_DOUBLE, 0, MPI_COMM_WORLD);
        if (rank != 0)
          continue;

        const char* error = NULL;
        int increments    = 0;
        for (int i = 0; i < RANKS; i++) {
          int position = (i - first + RANKS) % RANKS;
          int waited   = all[i][0] > (0.5 + position) * UNIT;
          increments += (types >> i) & 1;
          if (waited && (types == 0 || position == 0))
            error = "a rank waited for nothing";
          for (int j = 0; j < i; j++)
            if (((types >> i) & 1 || (types >> j) & 1) && all[i][0] < all[j][1] && all[j][0] < all[i][1])
              error = "an exclusive lock overlaps another lock";
        }
        if (counter != increments)
          error = "an increment is lost";

        scenarios++;
        if (error != NULL) {
          failures++;
          printf("types=%d lengths=%d first=%d: %s\n", types, lengths, first, error);
        }
      }

  if (rank == 0)
    printf("%d scenarios, %d failures\n", scenarios, failures);
  MPI_Win_free(&win);
  MPI_Finalize();
  return 0;
}
