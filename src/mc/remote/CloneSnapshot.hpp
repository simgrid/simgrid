/* Copyright (c) 2027. The SimGrid Team. All rights reserved.               */

/* This program is free software; you can redistribute it and/or modify it
 * under the terms of the license (GNU LGPL) which comes with this package. */

#ifndef SIMGRID_MC_CLONE_SNAPSHOT_HPP
#define SIMGRID_MC_CLONE_SNAPSHOT_HPP

#include <cstddef>
#include <cstdint>

namespace simgrid::mc {

/** The memory of a clone of the application, saved when it starts, to restore it in place instead of forking a new
 *  clone (model-check/restart-clones).
 *
 *  A clone of the root factory of the application explores a trace, then gets killed, and another clone is forked.
 *  When the checker restarts from the root, the clone can instead restore the memory that it had when it was forked,
 *  which saves the fork, its copy-on-write faults, and the teardown of the process at its exit. This only holds if the
 *  trace did nothing that the memory does not hold: no saved mapping may change, the new ones must be private anonymous
 *  memory (unmapped by the restore), and the file descriptors and the child processes must be the same. Otherwise, the
 *  clone refuses to restart, and finalizes as before.
 *
 *  When a trace grows the heap, the restore shrinks it back to its saved end, which the restored malloc() expects. The
 *  pages that a trace touches below that end stay mapped from one trace to the next, and are only written again. The
 * pages that were not present in the snapshot (zero) and became present are zeroed back, as the libc relies on it
 * (calloc() does not clear the memory that it takes from the end of the heap). The snapshot lives in a mapping of its
 * own, and neither takes nor restores the stack of maestro, on which the restore runs: it must be done at the same
 * point of the message loop as the snapshot. Nothing here allocates in the heap, which is being saved or restored.
 *
 *  Linux only (/proc/self/maps and /proc/self/pagemap). */
class CloneSnapshot {
public:
  /** Saves the memory of the current process. Returns false if it cannot (too large, or no /proc). */
  static bool take();
  /** Whether the process is still in a state that the snapshot can restore */
  static bool can_restore();
  /** Restores the memory saved by take(). can_restore() must be true. */
  static void restore();
};

} // namespace simgrid::mc

#endif
