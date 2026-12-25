/* Copyright (c) 2026. The SimGrid Team. All rights reserved.          */

/* This program is free software; you can redistribute it and/or modify it
 * under the terms of the license (GNU LGPL) which comes with this package. */

/* Rank 0 puts into the window of rank 1 while rank 1 writes it, both under a lock. The argument gives the lock types:
 *  - shared:    this is a data race. Rank 1 does not block in MPI_Win_lock(), so its write directly follows a MPI call
 *               without any transition
 *  - mixed:     the lock of rank 0 is shared and the one of rank 1 is exclusive, so there is no race
 *  - exclusive: both locks are exclusive, so there is no race */

#include <mpi.h>
#include <string.h>

int main(int argc, char** argv)
{
  int buf = 0;
  int one = 1;
  int rank;
  MPI_Win win;

  MPI_Init(&argc, &argv);
  MPI_Comm_rank(MPI_COMM_WORLD, &rank);
  MPI_Win_create(&buf, sizeof(buf), sizeof(int), MPI_INFO_NULL, MPI_COMM_WORLD, &win);

  int exclusive = strcmp(argv[1], "exclusive") == 0 || (strcmp(argv[1], "mixed") == 0 && rank == 1);
  MPI_Win_lock(exclusive ? MPI_LOCK_EXCLUSIVE : MPI_LOCK_SHARED, 1, 0, win);
  if (rank == 0)
    MPI_Put(&one, 1, MPI_INT, 1, 0, 1, MPI_INT, win);
  else
    buf = 2;
  MPI_Win_unlock(1, win);

  MPI_Win_free(&win);
  MPI_Finalize();
  return 0;
}
