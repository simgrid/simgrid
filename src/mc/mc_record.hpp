/* Copyright (c) 2014-2026. The SimGrid Team. All rights reserved.          */

/* This program is free software; you can redistribute it and/or modify it
 * under the terms of the license (GNU LGPL) which comes with this package. */

/** \file mc_record.hpp
 *
 *  This file contains the MC replay/record functionality.
 *  The recorded path is written in the log output and can be replayed with MC disabled
 *  (even with a non-MC build) using `--cfg=model-check/replay:$replayPath`.
 *
 *  The same version of SimGrid should be used and the same arguments should be
 *  passed to the application (without the MC specific arguments).
 */

#ifndef SIMGRID_MC_RECORD_HPP
#define SIMGRID_MC_RECORD_HPP

#include "src/mc/mc_forward.hpp"
#include "xbt/base.h"

#include <deque>
#include <string>

namespace simgrid::mc {

class RecordTrace {
  std::deque<Transition*> transitions_;

public:
  // Use rule-of-three, and implicitely disable the move constructor which cannot be 'noexcept' (as required by C++ Core
  // Guidelines), due to the std::deque member.
  RecordTrace()                   = default;
  RecordTrace(const RecordTrace&) = default;
  ~RecordTrace()                  = default;

  /** Build a trace that can be replayed from a string representation */
  explicit RecordTrace(const std::string& path_string);
  /** Make a string representation that can later be used to create a new trace.
   *
   *  Each step is `aid` or `aid/times_considered`, and the steps are separated by `;`. A step repeated n times in a row
   *  is written once, followed by `xn`: "1;1;1;3;2/1;2/1" is written "1x3;3;2/1x2". */
  std::string to_string() const;

  void push_front(Transition* t) { transitions_.push_front(t); }
  void push_back(Transition* t) { transitions_.push_back(t); }
  std::deque<Transition*>::const_iterator begin() const { return transitions_.begin(); }
  std::deque<Transition*>::const_iterator end() const { return transitions_.end(); }

  /** Replay all transitions of a trace */
  void replay() const;

  /** Parse and replay a string representation */
  static void replay(const std::string& trace);
};

} // namespace simgrid::mc

#endif
