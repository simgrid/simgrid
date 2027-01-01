/* Copyright (c) 2002-2026. The SimGrid Team. All rights reserved.          */

/* This program is free software; you can redistribute it and/or modify it
 * under the terms of the license (GNU LGPL) which comes with this package. */

/* SimGrid's pthread interposer. Intercepts most of the pthread and semaphore calls to model-check them.
 *
 * Intercepting on pthread is somewhat complicated by the fact that pthread is used everywhere in the system headers.
 * To reduce definition conflicts, our redefinitions of the pthread symbols (in sthread.c) load as little headers as
 * possible. Thus, the actual implementations are separated in another file (sthread_impl.cpp) and are used as black
 * boxes by our redefinitions.
 *
 * The sthread_* symbols are those actual implementations, used in the pthread_* redefinitions. */

#ifndef SIMGRID_STHREAD_H
#define SIMGRID_STHREAD_H

#include "xbt/base.h"
#include <stddef.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/uio.h> // iovect
#include <unistd.h>

#if defined(__cplusplus)
extern "C" {
#endif

// Launch the simulation. The old main function (passed as a parameter) is launched as an actor
int sthread_main(int argc, char** argv, char** envp, int (*raw_main)(int, char**, char**));
XBT_PUBLIC void sthread_enable(void);  // Start intercepting all pthread calls
XBT_PUBLIC void sthread_disable(void); // Stop intercepting all pthread calls
XBT_PUBLIC int sthread_is_enabled(void); // Returns whether sthread is currenctly active
XBT_PUBLIC void sthread_do_initialize(); // Specify that sthread is initialized in memory
XBT_PUBLIC int sthread_is_initialized(void); // Returns whether sthread was inithalized (probably through LD_PRELOADED)

long sthread_syscall(int number, long a1, long a2, long a3, long a4, long a5, long a6);

typedef unsigned long int sthread_t;
int sthread_create(sthread_t* thread, const /*pthread_attr_t*/ void* attr, void* (*start_routine)(void*), void* arg);
int sthread_detach(sthread_t thread);
int sthread_join(sthread_t thread, void** retval);
XBT_ATTRIB_NORETURN void sthread_exit(void* retval);

typedef struct {
  unsigned recursive : 1;
  unsigned errorcheck : 1;
  unsigned robust : 1;
} sthread_mutexattr_t;

int sthread_mutexattr_init(sthread_mutexattr_t* attr);
int sthread_mutexattr_settype(sthread_mutexattr_t* attr, int type);
int sthread_mutexattr_gettype(const sthread_mutexattr_t* attr, int* type);
int sthread_mutexattr_getrobust(const sthread_mutexattr_t* attr, int* robustness);
int sthread_mutexattr_setrobust(sthread_mutexattr_t* attr, int robustness);

typedef struct {
  void* mutex;
  unsigned errorcheck : 1;
} sthread_mutex_t;
int sthread_mutex_init(sthread_mutex_t* mutex, const sthread_mutexattr_t* attr);
int sthread_mutex_lock(sthread_mutex_t* mutex);
int sthread_mutex_trylock(sthread_mutex_t* mutex);
int sthread_mutex_unlock(sthread_mutex_t* mutex);
int sthread_mutex_destroy(sthread_mutex_t* mutex);

typedef struct {
  unsigned unused : 1;
} sthread_barrierattr_t;

typedef struct {
  void* barrier;
} sthread_barrier_t;
int sthread_barrier_init(sthread_barrier_t* barrier, const sthread_barrierattr_t* attr, unsigned count);
int sthread_barrier_wait(sthread_barrier_t* barrier);
int sthread_barrier_destroy(sthread_barrier_t* barrier);

typedef struct {
  unsigned unused : 1;
} sthread_condattr_t;

typedef struct {
  void* cond;
  void* mutex;
} sthread_cond_t;
int sthread_cond_init(sthread_cond_t* cond, sthread_condattr_t* attr);
int sthread_cond_signal(sthread_cond_t* cond);
int sthread_cond_broadcast(sthread_cond_t* cond);
int sthread_cond_wait(sthread_cond_t* cond, sthread_mutex_t* mutex);
int sthread_cond_timedwait(sthread_cond_t* cond, sthread_mutex_t* mutex, const struct timespec* abs_timeout);
int sthread_cond_destroy(sthread_cond_t* cond);

typedef struct {
  void* sem;
} sthread_sem_t;
int sthread_sem_init(sthread_sem_t* sem, int pshared, unsigned int value);
int sthread_sem_destroy(sthread_sem_t* sem);
int sthread_sem_post(sthread_sem_t* sem);
int sthread_sem_wait(sthread_sem_t* sem);
int sthread_sem_trywait(sthread_sem_t* sem);
int sthread_sem_timedwait(sthread_sem_t* sem, const struct timespec* abs_timeout);

int sthread_gettimeofday(struct timeval* tv);
time_t sthread_time(time_t* time);
unsigned int sthread_sleep(double seconds);
int sthread_usleep(double seconds);
int sthread_nanosleep(const struct timespec* req);

/* File descriptors below this value are native (opened by the OS) and never virtualized by sthread */
#define STHREAD_FIRST_VIRTUAL_FD 1000
int sthread_open(const char* pathname, int flags, mode_t mode);
int sthread_close(int fd);
ssize_t sthread_write(int fd, const void* buf, size_t count);
ssize_t sthread_pwrite(int fd, const void* buf, size_t count, off_t offset);
ssize_t sthread_read(int fd, void* buf, size_t count);
ssize_t sthread___read_chk(int fd, void* buf, size_t count, size_t buflen);
ssize_t sthread_pread(int fd, void* buf, size_t count, off_t offset);
ssize_t sthread_readv(int fd, const struct iovec* iov, int iovcnt);
ssize_t sthread_writev(int fd, const struct iovec* iov, int iovcnt);
ssize_t sthread_preadv(int fd, const struct iovec* iov, int iovcnt, off_t offset);
ssize_t sthread_pwritev(int fd, const struct iovec* iov, int iovcnt, off_t offset);
XBT_ATTRIB_NORETURN ssize_t sthread_preadv2(int fd, const struct iovec* iov, int iovcnt, off_t offset, int flags);
XBT_ATTRIB_NORETURN ssize_t sthread_pwritev2(int fd, const struct iovec* iov, int iovcnt, off_t offset, int flags);
off_t sthread_lseek(int fd, off_t offset, int whence);
int sthread_fstat(int fd, struct stat* buf);
int sthread_unlink(const char* pathname);

#if defined(__cplusplus)
}

/* Puts sthread on a pause as long as this object is alive, and then restores the previous state */
class sthread_pause_guard {
  int previous_state_;

public:
  sthread_pause_guard(const sthread_pause_guard&) = delete;
  sthread_pause_guard& operator=(const sthread_pause_guard&) = delete;

  sthread_pause_guard() : previous_state_(sthread_is_enabled()) { sthread_disable(); }
  ~sthread_pause_guard()
  {
    if (previous_state_)
      sthread_enable();
    else // It may have been enabled in between
      sthread_disable();
  }
};
#endif

#endif
