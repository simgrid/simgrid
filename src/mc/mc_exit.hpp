/* Copyright (c) 2015-2026. The SimGrid Team. All rights reserved.          */

/* This program is free software; you can redistribute it and/or modify it
 * under the terms of the license (GNU LGPL) which comes with this package. */

#ifndef SIMGRID_MC_EXIT_HPP
#define SIMGRID_MC_EXIT_HPP

#include "src/mc/api/Epoch.hpp"
#include "src/mc/smemory/MemoryAccessTrace.hpp"

#include <exception>
#include <optional>

namespace simgrid::mc {

enum class ExitStatus {
  SUCCESS            = 0,
  SAFETY             = 1,
  DEADLOCK           = 2,
  NON_DETERMINISM    = 3,
  PROGRAM_CRASH      = 4,
  DATA_RACE          = 5,
  TRANSITION_TIMEOUT = 6,
  ERROR              = 63
};

struct McError : public std::exception {
  const ExitStatus value;
  explicit McError(ExitStatus v = ExitStatus::ERROR) : value(v) {}
};

/** A race between two memory accesses, located at location_. Each access has its epoch, type and size in bytes.
 *
 * The clock of each epoch is the rank (starting from 1) of the transition that ends the segment of the access, and the
 * segment starts are the ranks of the transitions after which the segments started, if any (see RaceDetector.hpp). */
struct McDataRace : public std::exception {
  const ExitStatus value;
  const Epoch first_mem_op_;
  const Epoch second_mem_op_;
  smemory::MemOpType first_mem_type_;
  smemory::MemOpType second_mem_type_;
  uintptr_t location_;
  unsigned sizes_[2];
  std::optional<unsigned> first_segment_start_;
  std::optional<unsigned> second_segment_start_;
  explicit McDataRace(Epoch first_mem_op, smemory::MemOpType first_mem_type, Epoch second_mem_op,
                      smemory::MemOpType second_mem_type, uintptr_t location, unsigned size1, unsigned size2)
      : value(ExitStatus::DATA_RACE)
      , first_mem_op_(first_mem_op)
      , second_mem_op_(second_mem_op)
      , first_mem_type_(first_mem_type)
      , second_mem_type_(second_mem_type)
      , location_(location)
  {
    sizes_[0] = size1;
    sizes_[1] = size2;
  }
};

struct McWarning : public std::exception {
  const ExitStatus value;
  explicit McWarning(ExitStatus v = ExitStatus::ERROR) : value(v) {}
};

} // namespace simgrid::mc

#endif
