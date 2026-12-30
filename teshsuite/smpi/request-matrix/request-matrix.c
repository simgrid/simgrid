/* Copyright (c) 2026. The SimGrid Team. All rights reserved.               */

/* This program is free software; you can redistribute it and/or modify it
 * under the terms of the license (GNU LGPL) which comes with this package. */

/* Systematic test of the MPI requests.
 *
 * Each scenario exchanges one message from rank 0 to rank 1, combining the ways to send, to receive and to complete the
 * requests, the message sizes, the datatypes and the relative dates of these steps. We check the received data and
 * status, the value of the request handles, and that the synchronous sends do not complete before their receive. Some
 * more scenarios test MPI_Cancel, MPI_PROC_NULL, the null or inactive requests, the matching order, and the
 * messages never received.
 *
 * The ranks never synchronize with messages, that would interfere with the tested ones. Instead, each scenario starts
 * at a known simulated date, and lasts long enough for every message to arrive.
 *
 * This program only prints the failures. A scenario is described by a label such as "Isend/Irecv 10 int, send late,
 * Wait/Free early": it exchanges 10 integers, the send is posted after the receive, and right after posting them, the
 * sender completes its request with MPI_Wait while the receiver frees its own.
 * To debug a scenario, give parts of its label as parameters: only the scenarios matching all of them are run. */

#include <mpi.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <time.h>

#define MAX_COUNT 300
#define DURATION 1.0 /* Of each scenario, in simulated seconds */
#define TAG 42

typedef int send_init_f(const void*, int, MPI_Datatype, int, int, MPI_Comm, MPI_Request*);
typedef int recv_init_f(void*, int, MPI_Datatype, int, int, MPI_Comm, MPI_Request*);

static const struct {
  const char* name;
  send_init_f* post;
  int persistent;
  int synchronous;
  int ready;
} sends[] = {{"Isend", MPI_Isend, 0, 0, 0},           {"Issend", MPI_Issend, 0, 1, 0},
             {"Ibsend", MPI_Ibsend, 0, 0, 0},         {"Irsend", MPI_Irsend, 0, 0, 1},
             {"Send_init", MPI_Send_init, 1, 0, 0},   {"Ssend_init", MPI_Ssend_init, 1, 1, 0},
             {"Bsend_init", MPI_Bsend_init, 1, 0, 0}, {"Rsend_init", MPI_Rsend_init, 1, 0, 1}};

static const struct {
  const char* name;
  recv_init_f* post;
  int persistent;
  int source;
  int tag;
} recvs[] = {{"Irecv", MPI_Irecv, 0, 0, TAG}, {"Recv_init(any)", MPI_Recv_init, 1, MPI_ANY_SOURCE, MPI_ANY_TAG}};

/* The tesh file sets the thresholds so that these messages are respectively empty, sent to the mailbox of the small
 * messages, detached but sent to the regular mailbox, and sent with a rendez-vous. */
static const int counts[] = {0, 10, 100, MAX_COUNT};

enum order { TOGETHER, SEND_LATE, RECV_LATE };
static const char* const orders[] = {"together", "send late", "recv late"};

enum completion { WAIT, WAITANY, WAITSOME, WAITALL, TEST, TESTANY, TESTSOME, TESTALL, FREE };
static const char* const completions[] = {"Wait",    "Waitany",  "Waitsome", "Waitall", "Test",
                                          "Testany", "Testsome", "Testall",  "Free"};

#define SIZEOF_ARRAY(a) (int)(sizeof(a) / sizeof((a)[0]))

static char** filters; /* NULL-terminated */
static char label[200];
static int rank;
static int scenarios = 0;
static int failures  = 0;
static double start;             /* Date at which the current round starts */
static MPI_Datatype vector_type; /* An integer followed by a gap of the same size */
static int buffer[2 * MAX_COUNT];
static MPI_Request inactive; /* Persistent request that is never started */
static char bsend_buffer[sizeof(buffer) + MPI_BSEND_OVERHEAD];

#define CHECK(cond, ...)                                                                                               \
  if (!(cond)) {                                                                                                       \
    printf("[%s] rank %d: ", label, rank);                                                                             \
    printf(__VA_ARGS__);                                                                                               \
    printf("\n");                                                                                                      \
    failures++;                                                                                                        \
  }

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

static void begin_round()
{
  start += DURATION;
  sleep_until(start);
}

/* The application only knows that the data of a freed request is delivered thanks to another communication */
static void wait_delivery()
{
  MPI_Request req;
  sleep_until(start + 0.8);
  MPI_Irecv(NULL, 0, MPI_INT, 0, 0, MPI_COMM_SELF, &req);
  MPI_Send(NULL, 0, MPI_INT, 0, 0, MPI_COMM_SELF);
  MPI_Wait(&req, MPI_STATUS_IGNORE);
}

/* Complete the request. If the function takes several requests, surround it with a null one and an inactive one. */
static void complete(MPI_Request* req, enum completion how, MPI_Status* status, int active)
{
  MPI_Request reqs[3] = {MPI_REQUEST_NULL, *req, inactive};
  MPI_Status statuses[3];
  int indices[3] = {-1, -1, -1};
  int outcount   = -1;
  int flag       = 0;

  switch (how) {
    case WAIT:
      MPI_Wait(&reqs[1], status);
      break;
    case WAITANY:
      MPI_Waitany(3, reqs, &indices[0], status);
      break;
    case WAITSOME:
      MPI_Waitsome(3, reqs, &outcount, indices, statuses);
      *status = statuses[0];
      break;
    case WAITALL:
      MPI_Waitall(3, reqs, statuses);
      *status = statuses[1];
      break;
    case TEST:
      while (!flag)
        MPI_Test(&reqs[1], &flag, status);
      break;
    case TESTANY:
      while (!flag)
        MPI_Testany(3, reqs, &indices[0], &flag, status);
      break;
    case TESTSOME:
      do {
        MPI_Testsome(3, reqs, &outcount, indices, statuses);
      } while (outcount == 0);
      *status = statuses[0];
      break;
    case TESTALL:
      while (!flag)
        MPI_Testall(3, reqs, &flag, statuses);
      *status = statuses[1];
      break;
    case FREE:
      MPI_Request_free(&reqs[1]);
      break;
  }
  if (how == WAITANY || how == TESTANY) {
    int expected = active ? 1 : MPI_UNDEFINED;
    CHECK(indices[0] == expected, "%s completed the request %d instead of %d", completions[how], indices[0], expected)
  } else if (how == WAITSOME || how == TESTSOME) {
    int expected = active ? 1 : MPI_UNDEFINED;
    CHECK(outcount == expected, "%s completed %d requests instead of %d", completions[how], outcount, expected)
    CHECK(!active || indices[0] == 1, "%s completed the request %d instead of 1", completions[how], indices[0])
  }
  *req = reqs[1];
}

/* A completed request becomes null, unless it is persistent. In that case, free it after its last use. */
static void check_handle(MPI_Request* req, int persistent, int last)
{
  CHECK((*req != MPI_REQUEST_NULL) == persistent, "the request is %s after its completion",
        *req == MPI_REQUEST_NULL ? "null" : "not null")
  if (last && *req != MPI_REQUEST_NULL) {
    MPI_Request_free(req);
    CHECK(*req == MPI_REQUEST_NULL, "the persistent request is not null after MPI_Request_free")
  }
}

static void check_status(const MPI_Status* status, int source, int tag, MPI_Datatype type, int count)
{
  int received = -1;
  MPI_Get_count(status, type, &received);
  CHECK(status->MPI_SOURCE == source && status->MPI_TAG == tag && received == count,
        "wrong status: source %d, tag %d, count %d", status->MPI_SOURCE, status->MPI_TAG, received)
}

static void fill_buffer(int count, int stride, int first_value)
{
  memset(buffer, 0xff, sizeof(buffer));
  for (int i = 0; i < count; i++)
    buffer[i * stride] = first_value + i;
}

static void check_buffer(int count, int stride, int first_value)
{
  for (int i = 0; i < 2 * MAX_COUNT; i++) {
    int expected = (i % stride == 0 && i / stride < count) ? first_value + i / stride : -1;
    if (buffer[i] != expected) {
      CHECK(0, "element %d of the receive buffer is %d instead of %d", i, buffer[i], expected)
      return;
    }
  }
}

static int selected()
{
  for (char** filter = filters; *filter != NULL; filter++)
    if (strstr(label, *filter) == NULL)
      return 0;
  scenarios++;
  return 1;
}

static void post(int s, int r, int count, MPI_Datatype type, MPI_Request* req)
{
  if (rank == 0)
    sends[s].post(buffer, count, type, 1, TAG, MPI_COMM_WORLD, req);
  else
    recvs[r].post(buffer, count, type, recvs[r].source, recvs[r].tag, MPI_COMM_WORLD, req);
}

static void test_exchange(int s, int r, int count, int stride, enum order order, enum completion send_how,
                          enum completion recv_how, int early)
{
  snprintf(label, sizeof(label), "%s/%s %d %s, %s, %s/%s %s", sends[s].name, recvs[r].name, count,
           stride == 1 ? "int" : "vector", orders[order], completions[send_how], completions[recv_how],
           early ? "early" : "late");
  if (!selected())
    return;

  MPI_Datatype type = stride == 1 ? MPI_INT : vector_type;
  MPI_Request req   = MPI_REQUEST_NULL;
  MPI_Status status;
  int persistent      = rank == 0 ? sends[s].persistent : recvs[r].persistent;
  enum completion how = rank == 0 ? send_how : recv_how;
  double recv_delay   = order == RECV_LATE ? 0.2 : 0;
  double delay        = rank == 1 ? recv_delay : order == SEND_LATE ? 0.2 : 0;

  /* Use the persistent requests twice */
  int rounds = (sends[s].persistent && send_how != FREE) || (recvs[r].persistent && recv_how != FREE) ? 2 : 1;
  for (int round = 0; round < rounds; round++) {
    int first_value = scenarios * 10 + round;
    begin_round();
    if (persistent && req == MPI_REQUEST_NULL) /* The buffer is only used once the request is started */
      post(s, r, count, type, &req);
    fill_buffer(rank == 0 ? count : 0, stride, first_value);
    sleep_until(start + delay);

    if (persistent)
      MPI_Start(&req);
    else
      post(s, r, count, type, &req);
    if (!early)
      sleep_until(start + 0.5);
    complete(&req, how, &status, 1);
    check_handle(&req, persistent && how != FREE, round == rounds - 1);

    if (rank == 0) {
      if (sends[s].synchronous && how != FREE)
        CHECK(MPI_Wtime() >= start + recv_delay - 1e-6, "synchronous send completed before the receive")
      if (how == FREE) /* The buffer can be reused only once the message is delivered */
        sleep_until(start + 0.8);
      fill_buffer(0, 1, 0);
    } else {
      if (how == FREE)
        wait_delivery();
      else
        check_status(&status, 0, TAG, type, count);
      check_buffer(count, stride, first_value);
    }
  }
}

/* Cancel a receive before its message is sent, while it is in transit, or once it arrived. In the first case, the
 * message must be available to the next receive. In the other ones, it is too late to cancel. */
static void test_cancel(int r, enum completion how, enum order order)
{
  static const char* const dates[] = {"in transit", "before the send", "after the arrival"};
  snprintf(label, sizeof(label), "Cancel %s, %s, %s", recvs[r].name, dates[order], completions[how]);
  if (!selected())
    return;

  begin_round();
  if (rank == 0) {
    sleep_until(start + (order == SEND_LATE ? 0.5 : 0));
    fill_buffer(MAX_COUNT, 1, scenarios);
    MPI_Send(buffer, MAX_COUNT, MPI_INT, 1, TAG, MPI_COMM_WORLD);
  } else {
    int persistent = recvs[r].persistent;
    int cancelled  = order == SEND_LATE;
    MPI_Request req;
    MPI_Status status;
    fill_buffer(0, 1, 0);
    recvs[r].post(buffer, MAX_COUNT, MPI_INT, recvs[r].source, recvs[r].tag, MPI_COMM_WORLD, &req);
    if (persistent)
      MPI_Start(&req);
    sleep_until(start + (order == RECV_LATE ? 0.2 : 0.0001));
    MPI_Cancel(&req);
    complete(&req, how, &status, 1);
    check_handle(&req, persistent && how != FREE, !cancelled);
    if (how != FREE) {
      int flag;
      MPI_Test_cancelled(&status, &flag);
      CHECK(flag == cancelled, "the receive is %s", flag ? "cancelled" : "not cancelled")
    }
    if (cancelled) {
      check_buffer(0, 1, 0);
      if (req == MPI_REQUEST_NULL)
        recvs[r].post(buffer, MAX_COUNT, MPI_INT, recvs[r].source, recvs[r].tag, MPI_COMM_WORLD, &req);
      if (persistent)
        MPI_Start(&req);
      complete(&req, WAIT, &status, 1);
      check_handle(&req, persistent, 1);
    }
    if (how == FREE)
      wait_delivery();
    else
      check_status(&status, 0, TAG, MPI_INT, MAX_COUNT);
    check_buffer(MAX_COUNT, 1, scenarios);
  }
}

/* Cancel a send before its receive is posted, while it is in transit, or once it is delivered. It is too late to cancel
 * in the last cases. Other messages are sent before and after it with the same tag, and must be received in any case.
 */
static void test_cancel_send(int s, int count, enum completion how, enum order order)
{
  static const char* const dates[] = {"in transit", "once delivered", "before the receive"};
  snprintf(label, sizeof(label), "Cancel %s %d, %s, %s", sends[s].name, count, dates[order], completions[how]);
  if (!selected())
    return;

  int first_value = scenarios * 1000;
  int cancelled   = 0;
  MPI_Status status;
  begin_round();
  if (rank == 0) {
    MPI_Request req;
    sleep_until(start + 0.1);
    fill_buffer(10, 1, first_value);
    MPI_Send(buffer, 10, MPI_INT, 1, TAG, MPI_COMM_WORLD);
    fill_buffer(count, 1, first_value + 1);
    sends[s].post(buffer, count, MPI_INT, 1, TAG, MPI_COMM_WORLD, &req);
    if (sends[s].persistent)
      MPI_Start(&req);
    sleep_until(start + (order == SEND_LATE ? 0.3 : 0.1001));
    MPI_Cancel(&req);
    complete(&req, how, &status, 1);
    MPI_Test_cancelled(&status, &cancelled);
    CHECK(cancelled == (order == RECV_LATE), "the send is %s", cancelled ? "cancelled" : "not cancelled")
    check_handle(&req, sends[s].persistent, 1);
    fill_buffer(10, 1, first_value + 2);
    MPI_Send(buffer, 10, MPI_INT, 1, TAG, MPI_COMM_WORLD);
    MPI_Send(&cancelled, 1, MPI_INT, 1, TAG + 1, MPI_COMM_WORLD);
  } else {
    int next[MAX_COUNT];
    MPI_Request reqs[2];
    sleep_until(start + (order == RECV_LATE ? 0.2 : 0));
    fill_buffer(0, 1, 0);
    MPI_Irecv(buffer, MAX_COUNT, MPI_INT, 0, TAG, MPI_COMM_WORLD, &reqs[0]);
    MPI_Irecv(next, MAX_COUNT, MPI_INT, 0, TAG, MPI_COMM_WORLD, &reqs[1]);
    MPI_Wait(&reqs[0], MPI_STATUS_IGNORE);
    check_buffer(10, 1, first_value);
    MPI_Wait(&reqs[1], &status);
    MPI_Recv(&cancelled, 1, MPI_INT, 0, TAG + 1, MPI_COMM_WORLD, MPI_STATUS_IGNORE);
    if (!cancelled) {
      check_status(&status, 0, TAG, MPI_INT, count);
      CHECK(count == 0 || next[count - 1] == first_value + count, "wrong data in the message that was not cancelled")
      MPI_Recv(next, MAX_COUNT, MPI_INT, 0, TAG, MPI_COMM_WORLD, &status);
    }
    check_status(&status, 0, TAG, MPI_INT, 10);
    CHECK(next[9] == first_value + 11, "wrong data in the message following the cancelled one")
  }
}

/* Send 3 messages of the given sizes with the same tag, cancel some of them (given as a bit mask) before any receive is
 * posted, and check that exactly the other ones are received, in order. */
static void test_cancel_sequence(const int sizes[3], int cancelled)
{
  snprintf(label, sizeof(label), "Cancel in a sequence %d %d %d, %c%c%c", sizes[0], sizes[1], sizes[2],
           cancelled & 1 ? 'x' : '-', cancelled & 2 ? 'x' : '-', cancelled & 4 ? 'x' : '-');
  if (!selected())
    return;

  int first_value = scenarios * 1000;
  begin_round();
  if (rank == 0) {
    int data[3][MAX_COUNT];
    MPI_Request reqs[3];
    for (int m = 0; m < 3; m++) {
      for (int i = 0; i < sizes[m]; i++)
        data[m][i] = first_value + 300 * m + i;
      MPI_Isend(data[m], sizes[m], MPI_INT, 1, TAG, MPI_COMM_WORLD, &reqs[m]);
    }
    for (int m = 0; m < 3; m++)
      if (cancelled & (1 << m))
        MPI_Cancel(&reqs[m]);
    for (int m = 0; m < 3; m++) {
      int flag;
      MPI_Status status;
      MPI_Wait(&reqs[m], &status);
      MPI_Test_cancelled(&status, &flag);
      CHECK(flag == ((cancelled >> m) & 1), "message %d is %s", m, flag ? "cancelled" : "not cancelled")
    }
  } else {
    sleep_until(start + 0.2);
    for (int m = 0; m < 3; m++) {
      if (cancelled & (1 << m))
        continue;
      MPI_Status status;
      fill_buffer(0, 1, 0);
      MPI_Recv(buffer, sizes[m], MPI_INT, 0, TAG, MPI_COMM_WORLD, &status);
      check_status(&status, 0, TAG, MPI_INT, sizes[m]);
      check_buffer(sizes[m], 1, first_value + 300 * m);
    }
  }
}

/* Start the same persistent send 3 times before any receive is posted, cancel some of these messages (given as a bit
 * mask), and check that exactly the other ones are received, in order. */
static void test_cancel_restarted(int s, int count, int stride, int cancelled)
{
  snprintf(label, sizeof(label), "Cancel restarted %s %d %s, %c%c%c", sends[s].name, count,
           stride == 1 ? "int" : "vector", cancelled & 1 ? 'x' : '-', cancelled & 2 ? 'x' : '-',
           cancelled & 4 ? 'x' : '-');
  if (!selected())
    return;

  MPI_Datatype type = stride == 1 ? MPI_INT : vector_type;
  int first_value   = scenarios * 1000;
  MPI_Status status;
  begin_round();
  if (rank == 0) {
    MPI_Request req;
    sends[s].post(buffer, count, type, 1, TAG, MPI_COMM_WORLD, &req);
    for (int m = 0; m < 3; m++) {
      int flag;
      fill_buffer(count, stride, first_value + 300 * m);
      MPI_Start(&req);
      if (cancelled & (1 << m))
        MPI_Cancel(&req);
      MPI_Wait(&req, &status);
      MPI_Test_cancelled(&status, &flag);
      CHECK(flag == ((cancelled >> m) & 1), "message %d is %s", m, flag ? "cancelled" : "not cancelled")
    }
    check_handle(&req, 1, 1);
  } else {
    sleep_until(start + 0.2);
    for (int m = 0; m < 3; m++) {
      if (cancelled & (1 << m))
        continue;
      fill_buffer(0, 1, 0);
      MPI_Recv(buffer, count, type, 0, TAG, MPI_COMM_WORLD, &status);
      check_status(&status, 0, TAG, type, count);
      check_buffer(count, stride, first_value + 300 * m);
    }
  }
}

/* Receive a short message and then a long one with the same persistent request */
static void test_growing(int count, int stride, enum order order)
{
  snprintf(label, sizeof(label), "Growing %d %d %s, %s", count, MAX_COUNT, stride == 1 ? "int" : "vector",
           orders[order]);
  if (!selected())
    return;

  MPI_Datatype type = stride == 1 ? MPI_INT : vector_type;
  MPI_Request req;
  if (rank == 1)
    MPI_Recv_init(buffer, MAX_COUNT, type, 0, TAG, MPI_COMM_WORLD, &req);
  for (int round = 0; round < 2; round++) {
    int current     = round == 0 ? count : MAX_COUNT;
    int first_value = scenarios * 10 + round;
    begin_round();
    fill_buffer(rank == 0 ? current : 0, stride, first_value);
    sleep_until(start + (order == (rank == 0 ? SEND_LATE : RECV_LATE) ? 0.2 : 0));
    if (rank == 0) {
      MPI_Send(buffer, current, type, 1, TAG, MPI_COMM_WORLD);
    } else {
      MPI_Status status;
      MPI_Start(&req);
      MPI_Wait(&req, &status);
      check_status(&status, 0, TAG, type, current);
      check_buffer(current, stride, first_value);
      check_handle(&req, 1, round == 1);
    }
  }
}

/* Exchange 2 messages with the same tag: they must be received in order, whatever the sizes of the messages and of the
 * receive buffers. When order is TOGETHER, only the second receive is posted after the messages are sent. */
static void test_ordering(int s, const int sent[2], const int expected[2], enum order order)
{
  static const char* const dates[] = {"recv around", "recv first", "send first"};
  snprintf(label, sizeof(label), "Ordering %s %d %d in buffers of %d %d, %s", sends[s].name, sent[0], sent[1],
           expected[0], expected[1], dates[order]);
  if (!selected())
    return;

  static int data[2][MAX_COUNT];
  int first_value = scenarios * 1000;
  MPI_Request reqs[2];
  begin_round();
  sleep_until(start + (rank == 0 ? 0.1 : order == RECV_LATE ? 0.2 : 0));
  for (int m = 0; m < 2; m++) {
    if (rank == 0) {
      for (int i = 0; i < sent[m]; i++)
        data[m][i] = first_value + 500 * m + i;
      sends[s].post(data[m], sent[m], MPI_INT, 1, TAG, MPI_COMM_WORLD, &reqs[m]);
    } else {
      MPI_Irecv(data[m], expected[m], MPI_INT, 0, TAG, MPI_COMM_WORLD, &reqs[m]);
      if (order == TOGETHER)
        sleep_until(start + 0.2);
    }
  }
  for (int m = 0; m < 2; m++) {
    MPI_Status status;
    MPI_Wait(&reqs[m], &status);
    if (rank == 1) {
      check_status(&status, 0, TAG, MPI_INT, sent[m]);
      CHECK(sent[m] == 0 || data[m][0] == first_value + 500 * m, "receive %d got the wrong message", m)
    }
  }
}

/* Send a message that is never received. Only the end of the simulation can go wrong, when the message is destroyed. */
static void test_never_received(int s, int count, int stride)
{
  snprintf(label, sizeof(label), "Never received %s %d %s", sends[s].name, count, stride == 1 ? "int" : "vector");
  if (!selected() || rank == 1)
    return;

  MPI_Request req;
  MPI_Status status;
  sends[s].post(buffer, count, stride == 1 ? MPI_INT : vector_type, 1, TAG, MPI_COMM_WORLD, &req);
  if (sends[s].persistent)
    MPI_Start(&req);
  complete(&req, WAIT, &status, 1);
  check_handle(&req, sends[s].persistent, 1);
}

/* The communications with MPI_PROC_NULL complete immediately */
static void test_proc_null(const char* name, int is_send, int kind, int persistent, enum completion how)
{
  snprintf(label, sizeof(label), "Proc null %s, %s", name, completions[how]);
  if (!selected() || rank == 0)
    return;

  MPI_Request req = MPI_REQUEST_NULL;
  MPI_Status status;
  fill_buffer(0, 1, 0);
  for (int round = 0; round < 2; round++) {
    if (req == MPI_REQUEST_NULL) {
      if (is_send)
        sends[kind].post(buffer, 10, MPI_INT, MPI_PROC_NULL, TAG, MPI_COMM_WORLD, &req);
      else
        recvs[kind].post(buffer, 10, MPI_INT, MPI_PROC_NULL, TAG, MPI_COMM_WORLD, &req);
    }
    if (persistent)
      MPI_Start(&req);
    complete(&req, how, &status, 1);
    if (!is_send && how != FREE)
      check_status(&status, MPI_PROC_NULL, MPI_ANY_TAG, MPI_INT, 0);
    check_handle(&req, persistent && how != FREE, round == 1);
  }
  check_buffer(0, 1, 0);
}

/* The null and inactive requests are ignored */
static void test_inactive(int null, enum completion how)
{
  snprintf(label, sizeof(label), "%s request, %s", null ? "Null" : "Inactive", completions[how]);
  if (!selected() || rank == 0)
    return;

  MPI_Request req = null ? MPI_REQUEST_NULL : inactive;
  MPI_Status status;
  complete(&req, how, &status, 0);
  CHECK(null || req != MPI_REQUEST_NULL, "the inactive request became null")
  if (how != WAITSOME && how != TESTSOME)
    check_status(&status, MPI_ANY_SOURCE, MPI_ANY_TAG, MPI_INT, 0);
}

int main(int argc, char* argv[])
{
  MPI_Init(&argc, &argv);
  MPI_Comm_rank(MPI_COMM_WORLD, &rank);
  filters = argv + 1;
  MPI_Type_create_resized(MPI_INT, 0, 2 * sizeof(int), &vector_type);
  MPI_Type_commit(&vector_type);
  MPI_Buffer_attach(bsend_buffer, sizeof(bsend_buffer));
  MPI_Recv_init(buffer, 1, MPI_INT, 0, TAG, MPI_COMM_WORLD, &inactive);

  for (int s = 0; s < SIZEOF_ARRAY(sends); s++)
    for (int r = 0; r < SIZEOF_ARRAY(recvs); r++)
      for (int c = 0; c < SIZEOF_ARRAY(counts); c++)
        for (int stride = 1; stride <= 2; stride++)
          for (enum order order = TOGETHER; order <= RECV_LATE; order++)
            for (int early = 0; early <= 1; early++) {
              if (sends[s].ready && order != SEND_LATE) /* These sends require that the receive is already posted */
                continue;
              /* The ranks complete their requests independently: do not test every pair of completion functions */
              for (enum completion how = WAIT; how <= FREE; how++)
                test_exchange(s, r, counts[c], stride, order, how, (how + s) % (FREE + 1), early);
            }
  for (enum completion how = WAIT; how <= FREE; how++) {
    for (int r = 0; r < SIZEOF_ARRAY(recvs); r++) {
      for (enum order order = TOGETHER; order <= RECV_LATE; order++)
        test_cancel(r, how, order);
      test_proc_null(recvs[r].name, 0, r, recvs[r].persistent, how);
    }
    for (int s = 0; s < SIZEOF_ARRAY(sends); s++) {
      if (how != FREE) /* We could not know whether the send was cancelled */
        for (enum order order = TOGETHER; order <= (sends[s].ready ? SEND_LATE : RECV_LATE); order++)
          test_cancel_send(s, counts[(how + s) % SIZEOF_ARRAY(counts)], how, order);
      test_proc_null(sends[s].name, 1, s, sends[s].persistent, how);
    }
    if (how != FREE) {
      test_inactive(1, how);
      test_inactive(0, how);
    }
  }

  for (int seq = 0; seq < 64; seq++) { /* Every sequence of 3 sizes among the 4 possible ones */
    const int sizes[] = {counts[seq % 4], counts[seq / 4 % 4], counts[seq / 16]};
    for (int cancelled = 0; cancelled < 8; cancelled++)
      test_cancel_sequence(sizes, cancelled);
  }

  for (int s = 0; s < SIZEOF_ARRAY(sends); s++) /* The other sends would block until they are received */
    for (int c = 0; c < SIZEOF_ARRAY(counts); c++)
      for (int stride = 1; stride <= 2; stride++)
        for (int cancelled = 0; cancelled < 8; cancelled++)
          if (sends[s].persistent && !sends[s].synchronous && !sends[s].ready && counts[c] < MAX_COUNT)
            test_cancel_restarted(s, counts[c], stride, cancelled);

  for (int c = 0; counts[c] < MAX_COUNT; c++)
    for (int stride = 1; stride <= 2; stride++)
      for (enum order order = TOGETHER; order <= RECV_LATE; order++)
        test_growing(counts[c], stride, order);

  for (int s = 0; s <= 1; s++) /* Isend and Issend do not use the same mailbox for the small messages */
    for (int m0 = 0; m0 < 4; m0++)
      for (int r0 = m0; r0 < 4; r0++) /* The receive buffers are at least as large as the messages */
        for (int m1 = 0; m1 < 4; m1++)
          for (int r1 = m1; r1 < 4; r1++)
            for (enum order order = TOGETHER; order <= RECV_LATE; order++) {
              const int sent[]     = {counts[m0], counts[m1]};
              const int expected[] = {counts[r0], counts[r1]};
              test_ordering(s, sent, expected, order);
            }

  /* To run last, as these messages could match the receives of the other scenarios. The synchronous and rendez-vous
   * sends would block, and the ready ones require a receive. */
  for (int s = 0; s < SIZEOF_ARRAY(sends); s++)
    for (int c = 0; c < SIZEOF_ARRAY(counts); c++)
      for (int stride = 1; stride <= 2; stride++)
        if (!sends[s].synchronous && !sends[s].ready && counts[c] < MAX_COUNT)
          test_never_received(s, counts[c], stride);
  begin_round(); /* The receiver must still be alive when these messages are sent */

  int total = 0;
  MPI_Reduce(&failures, &total, 1, MPI_INT, MPI_SUM, 0, MPI_COMM_WORLD);
  if (rank == 0)
    printf("%d scenarios, %d failures\n", scenarios, total);
  void* detached;
  int size;
  MPI_Buffer_detach(&detached, &size);
  MPI_Type_free(&vector_type);
  MPI_Request_free(&inactive);
  MPI_Finalize();
  return total > 0;
}
