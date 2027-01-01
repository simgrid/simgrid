/* Copyright (c) 2002-2025. The SimGrid Team. All rights reserved.          */

/* This program is free software; you can redistribute it and/or modify it
 * under the terms of the license (GNU LGPL) which comes with this package. */

/* SimGrid's pthread interposer. Redefinition of the pthread symbols (see the comment in sthread.h) */

#define _GNU_SOURCE
#include "src/sthread/sthread.h"
#include "src/internal_config.h"
#include <dlfcn.h>
#include <fcntl.h>
#include <pthread.h>
#include <semaphore.h>
#include <stdarg.h>
#include <stdio.h>
#include <threads.h>
#include <unistd.h>

#if HAVE_VALGRIND_H
#include <stdlib.h>
#include <valgrind/valgrind.h>
#endif

/* ---- Helper macros ---- */
#define _STHREAD_CONCAT(a, b) a##b
#define intercepted_pthcall(name, raw_params, call_params, sim_params)                                                 \
  int _STHREAD_CONCAT(pthread_, name) raw_params                                                                       \
  {                                                                                                                    \
    if (_STHREAD_CONCAT(raw_pthread_, name) == NULL)                                                                   \
      intercepter_init();                                                                                              \
    if (!sthread_is_enabled())                                                                                         \
      return _STHREAD_CONCAT(raw_pthread_, name) call_params;                                                          \
                                                                                                                       \
    sthread_disable();                                                                                                 \
    int res = _STHREAD_CONCAT(sthread_, name) sim_params;                                                              \
    sthread_enable();                                                                                                  \
    return res;                                                                                                        \
  }
#define intercepted_call_unless(native, rettype, name, raw_params, call_params, sim_params)                            \
  rettype name raw_params                                                                                              \
  {                                                                                                                    \
    if (_STHREAD_CONCAT(raw_, name) == NULL)                                                                           \
      intercepter_init();                                                                                              \
    if ((native) || !sthread_is_enabled())                                                                             \
      return _STHREAD_CONCAT(raw_, name) call_params;                                                                  \
                                                                                                                       \
    sthread_disable();                                                                                                 \
    rettype res = _STHREAD_CONCAT(sthread_, name) sim_params;                                                          \
    sthread_enable();                                                                                                  \
    return res;                                                                                                        \
  }

#define intercepted_call(rettype, name, raw_params, call_params, sim_params)                                           \
  intercepted_call_unless(0, rettype, name, raw_params, call_params, sim_params)
/* Calls on native file descriptors are not intercepted */
#define intercepted_fdcall(rettype, name, raw_params, call_params, sim_params)                                         \
  intercepted_call_unless(fd < STHREAD_FIRST_VIRTUAL_FD, rettype, name, raw_params, call_params, sim_params)

/* ---- Retrieving the real implementation of all intercepted symbols (to allow SimGrid to use them instead of
 * intercepting itself) ---- */
static long (*raw_syscall)(long number, ...);

static int (*raw_pthread_create)(pthread_t*, const pthread_attr_t*, void* (*)(void*), void*);
static int (*raw_pthread_detach)(pthread_t);
static int (*raw_pthread_join)(pthread_t, void**);
static void (*raw_pthread_exit)(void*);
static int (*raw_pthread_mutex_init)(pthread_mutex_t*, const pthread_mutexattr_t*);
static int (*raw_pthread_mutex_lock)(pthread_mutex_t*);
static int (*raw_pthread_mutex_trylock)(pthread_mutex_t*);
static int (*raw_pthread_mutex_unlock)(pthread_mutex_t*);
static int (*raw_pthread_mutex_destroy)(pthread_mutex_t*);

static int (*raw_pthread_mutexattr_init)(pthread_mutexattr_t*);
static int (*raw_pthread_mutexattr_settype)(pthread_mutexattr_t*, int);
static int (*raw_pthread_mutexattr_gettype)(const pthread_mutexattr_t*, int*);
static int (*raw_pthread_mutexattr_getrobust)(const pthread_mutexattr_t*, int*);
static int (*raw_pthread_mutexattr_setrobust)(pthread_mutexattr_t*, int);

static int (*raw_pthread_barrier_init)(pthread_barrier_t*, const pthread_barrierattr_t*, unsigned int count);
static int (*raw_pthread_barrier_wait)(pthread_barrier_t*);
static int (*raw_pthread_barrier_destroy)(pthread_barrier_t*);

static int (*raw_pthread_cond_init)(pthread_cond_t*, const pthread_condattr_t*);
static int (*raw_pthread_cond_signal)(pthread_cond_t*);
static int (*raw_pthread_cond_broadcast)(pthread_cond_t*);
static int (*raw_pthread_cond_wait)(pthread_cond_t*, pthread_mutex_t*);
static int (*raw_pthread_cond_timedwait)(pthread_cond_t*, pthread_mutex_t*, const struct timespec* abstime);
static int (*raw_pthread_cond_destroy)(pthread_cond_t*);

static unsigned int (*raw_sleep)(unsigned int);
static int (*raw_usleep)(useconds_t);
static int (*raw_nanosleep)(const struct timespec*, struct timespec*);
static int (*raw_time)(time_t*);
static int (*raw_gettimeofday)(struct timeval*, void*);

static sem_t* (*raw_sem_open)(const char*, int);
static int (*raw_sem_init)(sem_t*, int, unsigned int);
static int (*raw_sem_wait)(sem_t*);
static int (*raw_sem_post)(sem_t*);
static int (*raw_sem_destroy)(sem_t*);
static int (*raw_sem_trywait)(sem_t*);
static int (*raw_sem_timedwait)(sem_t*, const struct timespec*);

static int (*raw_open)(const char*, int, ...);
static int (*raw_close)(int);
static ssize_t (*raw_read)(int, void*, size_t);
static ssize_t (*raw___read_chk)(int, void*, size_t, size_t);
extern ssize_t __read_chk(int, void*, size_t,
                          size_t); // just in case this does not exist on this architecture (as with MUSL libc)
static ssize_t (*raw_write)(int, const void*, size_t);
static ssize_t (*raw_pread)(int, void*, size_t, off_t);
static ssize_t (*raw_pwrite)(int, const void*, size_t, off_t);
static off_t (*raw_lseek)(int, off_t, int);
static int (*raw_fstat)(int, struct stat*);
static ssize_t (*raw_readv)(int, const struct iovec*, int);
static ssize_t (*raw_writev)(int, const struct iovec*, int);
static ssize_t (*raw_preadv)(int, const struct iovec*, int, off_t);
static ssize_t (*raw_pwritev)(int, const struct iovec*, int, off_t);
static ssize_t (*raw_preadv2)(int, const struct iovec*, int, off_t, int);
static ssize_t (*raw_pwritev2)(int, const struct iovec*, int, off_t, int);
static int (*raw_unlink)(const char* pathname);

static void intercepter_init()
{
  raw_syscall = dlsym(RTLD_NEXT, "syscall");

  raw_pthread_create = dlsym(RTLD_NEXT, "pthread_create");
  raw_pthread_detach        = dlsym(RTLD_NEXT, "pthread_detach");
  raw_pthread_join   = dlsym(RTLD_NEXT, "pthread_join");
  raw_pthread_exit          = dlsym(RTLD_NEXT, "pthread_exit");
  raw_pthread_mutex_init    = dlsym(RTLD_NEXT, "pthread_mutex_init");
  raw_pthread_mutex_lock    = dlsym(RTLD_NEXT, "pthread_mutex_lock");
  raw_pthread_mutex_trylock = dlsym(RTLD_NEXT, "pthread_mutex_trylock");
  raw_pthread_mutex_unlock  = dlsym(RTLD_NEXT, "pthread_mutex_unlock");
  raw_pthread_mutex_destroy = dlsym(RTLD_NEXT, "pthread_mutex_destroy");

  raw_pthread_mutexattr_init      = dlsym(RTLD_NEXT, "pthread_mutexattr_init");
  raw_pthread_mutexattr_settype   = dlsym(RTLD_NEXT, "pthread_mutexattr_settype");
  raw_pthread_mutexattr_gettype   = dlsym(RTLD_NEXT, "pthread_mutexattr_gettype");
  raw_pthread_mutexattr_getrobust = dlsym(RTLD_NEXT, "pthread_mutexattr_getrobust");
  raw_pthread_mutexattr_setrobust = dlsym(RTLD_NEXT, "pthread_mutexattr_setrobust");

  raw_pthread_barrier_init    = dlsym(RTLD_NEXT, "pthread_barrier_init");
  raw_pthread_barrier_wait    = dlsym(RTLD_NEXT, "pthread_barrier_wait");
  raw_pthread_barrier_destroy = dlsym(RTLD_NEXT, "pthread_barrier_destroy");

  raw_pthread_cond_init      = dlsym(RTLD_NEXT, "pthread_cond_init");
  raw_pthread_cond_signal    = dlsym(RTLD_NEXT, "pthread_cond_signal");
  raw_pthread_cond_broadcast = dlsym(RTLD_NEXT, "pthread_cond_broadcast");
  raw_pthread_cond_wait      = dlsym(RTLD_NEXT, "pthread_cond_wait");
  raw_pthread_cond_timedwait = dlsym(RTLD_NEXT, "pthread_cond_timedwait");
  raw_pthread_cond_destroy   = dlsym(RTLD_NEXT, "pthread_cond_destroy");

  raw_sleep        = dlsym(RTLD_NEXT, "sleep");
  raw_usleep       = dlsym(RTLD_NEXT, "usleep");
  raw_nanosleep    = dlsym(RTLD_NEXT, "nanosleep");
  raw_time         = dlsym(RTLD_NEXT, "time");
  raw_gettimeofday = dlsym(RTLD_NEXT, "gettimeofday");

  raw_sem_open = dlsym(RTLD_NEXT, "sem_open");
  raw_sem_init = dlsym(RTLD_NEXT, "sem_init");
  raw_sem_wait = dlsym(RTLD_NEXT, "sem_wait");
  raw_sem_post = dlsym(RTLD_NEXT, "sem_post");
  raw_sem_destroy   = dlsym(RTLD_NEXT, "sem_destroy");
  raw_sem_trywait   = dlsym(RTLD_NEXT, "sem_trywait");
  raw_sem_timedwait = dlsym(RTLD_NEXT, "sem_timedwait");

  raw_open     = dlsym(RTLD_NEXT, "open");
  raw_close    = dlsym(RTLD_NEXT, "close");
  raw_read     = dlsym(RTLD_NEXT, "read");
  raw___read_chk = dlsym(RTLD_NEXT, "__read_chk");
  raw_write    = dlsym(RTLD_NEXT, "write");
  raw_pread    = dlsym(RTLD_NEXT, "pread");
  raw_pwrite   = dlsym(RTLD_NEXT, "pwrite");
  raw_lseek    = dlsym(RTLD_NEXT, "lseek");
  raw_fstat    = dlsym(RTLD_NEXT, "fstat");
  raw_readv    = dlsym(RTLD_NEXT, "readv");
  raw_writev   = dlsym(RTLD_NEXT, "writev");
  raw_preadv   = dlsym(RTLD_NEXT, "preadv");
  raw_pwritev  = dlsym(RTLD_NEXT, "pwritev");
  raw_preadv2  = dlsym(RTLD_NEXT, "preadv2");
  raw_pwritev2 = dlsym(RTLD_NEXT, "pwritev2");
  raw_unlink   = dlsym(RTLD_NEXT, "unlink");
}

/* ---- direct syscall ---- */
long syscall(long number, ...)
{
  if (raw_pthread_exit == NULL)
    intercepter_init();

  va_list ap;
  va_start(ap, number);

  // x86_64 Linux ABI: up to 6 parameters
  long a1 = va_arg(ap, long);
  long a2 = va_arg(ap, long);
  long a3 = va_arg(ap, long);
  long a4 = va_arg(ap, long);
  long a5 = va_arg(ap, long);
  long a6 = va_arg(ap, long);
  va_end(ap);

  if (!sthread_is_enabled())
    return raw_syscall(number, a1, a2, a3, a4, a5, a6);

  sthread_disable();

  long res = sthread_syscall((int)number, a1, a2, a3, a4, a5, a6);
  sthread_enable();
  return res;
}

/* ---- pthread ---- */
intercepted_pthcall(create, (pthread_t * thread, const pthread_attr_t* attr, void* (*start_routine)(void*), void* arg),
                    (thread, attr, start_routine, arg), ((sthread_t*)thread, attr, start_routine, arg));
intercepted_pthcall(detach, (pthread_t thread), (thread), ((sthread_t)thread));
intercepted_pthcall(join, (pthread_t thread, void** retval), (thread, retval), ((sthread_t)thread, retval));
void pthread_exit(void* retval)
{ // our macros do not cope properly with void non-returning functions
  if (raw_pthread_exit == NULL)
    intercepter_init();
  if (!sthread_is_enabled())
    raw_pthread_exit(retval);
  sthread_disable();
  sthread_exit(retval);
}

/* ---- Mutex ---- */

intercepted_pthcall(mutexattr_init, (pthread_mutexattr_t * attr), (attr), ((sthread_mutexattr_t*)attr));
intercepted_pthcall(mutexattr_settype, (pthread_mutexattr_t * attr, int type), (attr, type),
                    ((sthread_mutexattr_t*)attr, type));
intercepted_pthcall(mutexattr_gettype, (const pthread_mutexattr_t* attr, int* type), (attr, type),
                    ((sthread_mutexattr_t*)attr, type));
intercepted_pthcall(mutexattr_setrobust, (pthread_mutexattr_t * attr, int robustness), (attr, robustness),
                    ((sthread_mutexattr_t*)attr, robustness));
intercepted_pthcall(mutexattr_getrobust, (const pthread_mutexattr_t* attr, int* robustness), (attr, robustness),
                    ((sthread_mutexattr_t*)attr, robustness));

intercepted_pthcall(mutex_init, (pthread_mutex_t * mutex, const pthread_mutexattr_t* attr), (mutex, attr),
                    ((sthread_mutex_t*)mutex, (sthread_mutexattr_t*)attr));
intercepted_pthcall(mutex_lock, (pthread_mutex_t * mutex), (mutex), ((sthread_mutex_t*)mutex));
intercepted_pthcall(mutex_trylock, (pthread_mutex_t * mutex), (mutex), ((sthread_mutex_t*)mutex));
intercepted_pthcall(mutex_unlock, (pthread_mutex_t * mutex), (mutex), ((sthread_mutex_t*)mutex));
intercepted_pthcall(mutex_destroy, (pthread_mutex_t * mutex), (mutex), ((sthread_mutex_t*)mutex));

/* ---- Barrier ---- */

intercepted_pthcall(barrier_init, (pthread_barrier_t * barrier, const pthread_barrierattr_t* attr, unsigned count),
                    (barrier, attr, count), ((sthread_barrier_t*)barrier, (const sthread_barrierattr_t*)attr, count));
intercepted_pthcall(barrier_wait, (pthread_barrier_t* barrier),( barrier),((sthread_barrier_t*) barrier));
intercepted_pthcall(barrier_destroy, (pthread_barrier_t* barrier),( barrier),((sthread_barrier_t*) barrier));

intercepted_pthcall(cond_init, (pthread_cond_t * cond, const pthread_condattr_t* attr), (cond, attr),
                    ((sthread_cond_t*)cond, (sthread_condattr_t*)attr));
intercepted_pthcall(cond_signal, (pthread_cond_t * cond), (cond), ((sthread_cond_t*)cond));
intercepted_pthcall(cond_broadcast, (pthread_cond_t * cond), (cond), ((sthread_cond_t*)cond));
intercepted_pthcall(cond_wait, (pthread_cond_t * cond, pthread_mutex_t* mutex), (cond, mutex),
                    ((sthread_cond_t*)cond, (sthread_mutex_t*)mutex));
intercepted_pthcall(cond_timedwait, (pthread_cond_t * cond, pthread_mutex_t* mutex, const struct timespec* abstime),
                    (cond, mutex, abstime), ((sthread_cond_t*)cond, (sthread_mutex_t*)mutex, abstime));
intercepted_pthcall(cond_destroy, (pthread_cond_t * cond), (cond), ((sthread_cond_t*)cond));

/* ---- Semaphore ---- */

intercepted_call(int, sem_init, (sem_t * sem, int pshared, unsigned int value), (sem, pshared, value),
                 ((sthread_sem_t*)sem, pshared, value));
intercepted_call(int, sem_destroy, (sem_t * sem), (sem), ((sthread_sem_t*)sem));
intercepted_call(int, sem_post, (sem_t * sem), (sem), ((sthread_sem_t*)sem));
intercepted_call(int, sem_wait, (sem_t * sem), (sem), ((sthread_sem_t*)sem));
intercepted_call(int, sem_trywait, (sem_t * sem), (sem), ((sthread_sem_t*)sem));
intercepted_call(int, sem_timedwait, (sem_t * sem, const struct timespec* abs_timeout), (sem, abs_timeout),
                 ((sthread_sem_t*)sem, abs_timeout));

/* ---- Disk ---- */

// We have no macro for variadic functions, so do this one manually
int open(const char* pathname, int flags, ...)
{
  if (raw_open == NULL)
    intercepter_init();

  va_list args;
  va_start(args, flags);
  mode_t mode = va_arg(args, mode_t);
  va_end(args);

  if (!sthread_is_enabled())
    return raw_open(pathname, flags, mode);

  sthread_disable();

  int res = sthread_open(pathname, flags, mode);
  sthread_enable();
  return res;
}
intercepted_fdcall(int, close, (int fd), (fd), (fd));
intercepted_fdcall(ssize_t, read, (int fd, void* buf, size_t count), (fd, buf, count), (fd, buf, count));
intercepted_fdcall(ssize_t, __read_chk, (int fd, void* buf, size_t count, size_t buflen), (fd, buf, count, buflen),
                   (fd, buf, count, buflen));
intercepted_fdcall(ssize_t, write, (int fd, const void* buf, size_t count), (fd, buf, count), (fd, buf, count));
intercepted_fdcall(ssize_t, pread, (int fd, void* buf, size_t count, off_t offset), (fd, buf, count, offset),
                   (fd, buf, count, offset));
intercepted_fdcall(ssize_t, pwrite, (int fd, const void* buf, size_t count, off_t offset), (fd, buf, count, offset),
                   (fd, buf, count, offset));
intercepted_fdcall(off_t, lseek, (int fd, off_t offset, int whence), (fd, offset, whence), (fd, offset, whence));
intercepted_fdcall(int, fstat, (int fd, struct stat* buf), (fd, buf), (fd, buf));
intercepted_fdcall(ssize_t, readv, (int fd, const struct iovec* iov, int iovcnt), (fd, iov, iovcnt), (fd, iov, iovcnt));
intercepted_fdcall(ssize_t, writev, (int fd, const struct iovec* iov, int iovcnt), (fd, iov, iovcnt),
                   (fd, iov, iovcnt));
intercepted_fdcall(ssize_t, preadv, (int fd, const struct iovec* iov, int iovcnt, off_t offset),
                   (fd, iov, iovcnt, offset), (fd, iov, iovcnt, offset));
intercepted_fdcall(ssize_t, pwritev, (int fd, const struct iovec* iov, int iovcnt, off_t offset),
                   (fd, iov, iovcnt, offset), (fd, iov, iovcnt, offset));
intercepted_fdcall(ssize_t, preadv2, (int fd, const struct iovec* iov, int iovcnt, off_t offset, int flags),
                   (fd, iov, iovcnt, offset, flags), (fd, iov, iovcnt, offset, flags));
intercepted_fdcall(ssize_t, pwritev2, (int fd, const struct iovec* iov, int iovcnt, off_t offset, int flags),
                   (fd, iov, iovcnt, offset, flags), (fd, iov, iovcnt, offset, flags));
intercepted_call(int, unlink, (const char* pathname), (pathname), (pathname));
/* ---- time-related ---- */

/* Glibc < 2.31 uses type "struct timezone *" for the second parameter of gettimeofday.
   Other implementations use "void *" instead. */
#ifdef __GLIBC__
#if !__GLIBC_PREREQ(2, 31)
#define TIMEZONE_TYPE struct timezone
#endif
#endif
#ifndef TIMEZONE_TYPE
#define TIMEZONE_TYPE void
#endif
intercepted_call(int, gettimeofday, (struct timeval * tv, XBT_ATTRIB_UNUSED TIMEZONE_TYPE* tz), (tv, tz), (tv));
intercepted_call(time_t, time, (time_t * t), (t), (t));
intercepted_call(unsigned int, sleep, (unsigned int seconds), (seconds), (seconds));
intercepted_call(int, usleep, (useconds_t usec), (usec), (((double)usec) / 1000000.));
intercepted_call(int, nanosleep, (const struct timespec* req, struct timespec* rem), (req, rem), (req));

/* ---- Intercept the main symbol ---- */

/* Trampoline for the real main() */
static int (*raw_main)(int, char**, char**);

/* Our fake main() that gets called by __libc_start_main() */
static int main_hook(int argc, char** argv, char** envp)
{
  return sthread_main(argc, argv, envp, raw_main);
}

/* Wrapper for __libc_start_main() that replaces the real main function with our hooked version. */
int __libc_start_main(int (*main)(int, char**, char**), int argc, char** argv, int (*init)(int, char**, char**),
                      void (*fini)(void), void (*rtld_fini)(void), void* stack_end);

int __libc_start_main(int (*main)(int, char**, char**), int argc, char** argv, int (*init)(int, char**, char**),
                      void (*fini)(void), void (*rtld_fini)(void), void* stack_end)
{
  sthread_do_initialize();

  /* Save the real main function address */
  raw_main = main;

  /* Find the real __libc_start_main(). It cannot fail since our wrapper was picked. */
  typeof(&__libc_start_main) orig = dlsym(RTLD_NEXT, "__libc_start_main");
  /* Call it with our custom main function */
#if HAVE_VALGRIND_H
  /* ... unless valgrind is used, and this instance is not the target program (but the valgrind launcher) */
  if (getenv("VALGRIND_LIB") && !RUNNING_ON_VALGRIND)
    return orig(raw_main, argc, argv, init, fini, rtld_fini, stack_end);
#endif
  return orig(main_hook, argc, argv, init, fini, rtld_fini, stack_end);
}
