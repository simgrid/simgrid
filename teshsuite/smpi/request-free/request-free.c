/* Copyright (c) 2026. The SimGrid Team. All rights reserved.               */

/* This program is free software; you can redistribute it and/or modify it
 * under the terms of the license (GNU LGPL) which comes with this package. */

/* Free the request of a receive that is matched but whose data is still in transit: the data must arrive anyway. */

#include <mpi.h>
#include <stdio.h>

#define COUNT 100000 /* Large enough to still be in transit when the notification arrives */

static int data[COUNT];

int main(int argc, char* argv[])
{
  int rank;
  int token = 0;
  MPI_Request req;

  MPI_Init(&argc, &argv);
  MPI_Comm_rank(MPI_COMM_WORLD, &rank);

  if (rank == 0) {
    for (int i = 0; i < COUNT; i++)
      data[i] = i + 1;
    MPI_Isend(data, COUNT, MPI_INT, 1, 0, MPI_COMM_WORLD, &req);
    MPI_Send(&token, 1, MPI_INT, 1, 1, MPI_COMM_WORLD); /* Notify that the large message is matched */
    MPI_Wait(&req, MPI_STATUS_IGNORE);
    MPI_Send(&token, 1, MPI_INT, 1, 2, MPI_COMM_WORLD); /* Notify that the large message is delivered */
  } else {
    MPI_Request other;
    MPI_Irecv(data, COUNT, MPI_INT, 0, 0, MPI_COMM_WORLD, &req);
    MPI_Recv(&token, 1, MPI_INT, 0, 1, MPI_COMM_WORLD, MPI_STATUS_IGNORE);
    printf("Before the free, the last element is %d\n", data[COUNT - 1]);
    MPI_Request_free(&req);
    /* If the first request was wrongly deleted, this one takes its place in memory */
    MPI_Recv_init(&token, 1, MPI_INT, 0, 3, MPI_COMM_WORLD, &other);
    MPI_Recv(&token, 1, MPI_INT, 0, 2, MPI_COMM_WORLD, MPI_STATUS_IGNORE);
    printf("After the delivery, the last element is %d\n", data[COUNT - 1]);
    MPI_Request_free(&other);
  }

  MPI_Finalize();
  return 0;
}
