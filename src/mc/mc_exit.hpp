/* Copyright (c) 2015-2026. The SimGrid Team. All rights reserved.          */

/* This program is free software; you can redistribute it and/or modify it
 * under the terms of the license (GNU LGPL) which comes with this package. */

#ifndef SIMGRID_MC_EXIT_HPP
#define SIMGRID_MC_EXIT_HPP

#include "src/mc/api/Epoch.hpp"
#include "src/mc/smemory/MemoryAccessTrace.hpp"

#include <exception>
#include <optional>
#include <vector>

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
 * segment starts are the ranks of the transitions after which the segments started, if any (see RaceDetector.hpp).
 * blocks_ describes the heap blocks (and stacks) that held the location in the process that did the accesses, so that
 * the user can find it without relying on its address, which changes from one process to another. */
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
  /** A block that held the location: allocated, freed or both during the execution. The ranks are those of the
   *  transitions that end the segments of the allocation and of the free (0 if not done during the execution). */
  struct Block {
    size_t offset; // Of the location in the block
    size_t size;
    int allocator            = -1;
    unsigned allocation      = 0; // Number of the allocation among those of its actor, starting from 1
    unsigned allocation_rank = 0;
    int freer                = -1;
    unsigned free_rank       = 0;
  };
  std::vector<Block> blocks_; // In execution order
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
