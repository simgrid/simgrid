/* Various pieces of code which don't fit in any module                     */

/* Copyright (c) 2004-2025. The SimGrid Team. All rights reserved.          */

/* This program is free software; you can redistribute it and/or modify it
 * under the terms of the license (GNU LGPL) which comes with this package. */

#define XBT_LOG_LOCALLY_DEFINE_XBT_CHANNEL /* MSVC don't want it to be declared extern in headers and local here */

#include "src/internal_config.h"
#include "src/sthread/sthread.h" // sthread_inside_simgrid
#include "src/xbt/coverage.h"
#include "xbt/log.h"
#include "xbt/misc.h"
#include "xbt/sysdep.h"
#include "xbt/thread.hpp"

#include <cmath>
#include <sstream>
#include <string>
#include <thread>
#include <unistd.h>

XBT_LOG_NEW_CATEGORY(smpi, "All SMPI categories"); /* lives here even if that's a bit odd to solve linking issues: this
                                                      is used in xbt_log_file_appender to detect whether SMPI is used
                                                      (and thus whether we should unbench the writing to disk) */

const int xbt_pagesize = static_cast<int>(sysconf(_SC_PAGESIZE));
const int xbt_pagebits = static_cast<int>(log2(xbt_pagesize));

/* these two functions belong to xbt/sysdep.h, which have no corresponding .c file */
/** @brief like xbt_free, but you can be sure that it is a function  */
void xbt_free_f(void* p) noexcept(noexcept(::free))
{
  xbt_free(p);
}

/** @brief should be given a pointer to pointer, and frees the second one */
void xbt_free_ref(void* d) noexcept(noexcept(::free))
{
  xbt_free(*(void**)d);
}

/** @brief Kill the program in silence */
void xbt_abort()
{
  /* Call __gcov_flush on abort when compiling with coverage options. */
  coverage_checkpoint();
  abort();
}

#ifndef HAVE_SMPI
int SMPI_is_inited()
{
  return false;
}
#endif

namespace simgrid::xbt {
std::string& gettid()
{
  static thread_local std::ostringstream id;
  static thread_local std::string sid = id.str();

  if (sid.empty()) {
    id << std::this_thread::get_id();
    sid = id.str();
  }
  return sid;
}
}; // namespace simgrid::xbt

extern "C" {
// Allow to disable the interception when needed, e.g. when SimGrid wants to use the real operating system without being
// intercepted.
//
// When sthread is not loaded in memory, using these functions is useless and harmless.  Only sthread_is_initialized()
// is called anyway, here and there to detect that sthread is or is not loaded in memory, to adapt the library
// initialization code.
static thread_local int sthread_inside_simgrid XBT_ATTRIB_TLS_INITIAL_EXEC = 1;
void sthread_enable(void)
{ // Start intercepting all pthread calls
  sthread_inside_simgrid = 0;
}
void sthread_disable(void)
{ // Stop intercepting all pthread calls
  sthread_inside_simgrid = 1;
}
int sthread_is_enabled(void)
{ // Returns whether sthread is currenctly active
  return sthread_inside_simgrid == 0;
}

static int sthread_inited = 0;
void sthread_do_initialize()
{
  sthread_inited = 1;
}
int sthread_is_initialized()
{
  return sthread_inited;
}
}
