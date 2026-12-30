/* Copyright (c) 2008-2026. The SimGrid Team. All rights reserved.          */

/* This program is free software; you can redistribute it and/or modify it
 * under the terms of the license (GNU LGPL) which comes with this package. */

#ifndef SIMGRID_MC_SAFETY_CHECKER_HPP
#define SIMGRID_MC_SAFETY_CHECKER_HPP

#include "src/mc/api/states/State.hpp"
#include "src/mc/explo/Exploration.hpp"
#include "src/mc/explo/ReductedExplorer.hpp"
#include "src/mc/explo/odpor/Execution.hpp"
#include "src/mc/explo/odpor/RaceDetector.hpp"
#include "src/mc/explo/reduction/Reduction.hpp"
#include "src/mc/mc_config.hpp"

#include <deque>
#include <list>
#include <memory>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

namespace simgrid::mc {

class XBT_PRIVATE BeFSExplorer : public ReductedExplorer {
private:
  // For statistics
  unsigned long explored_traces_ = 0;

public:
  explicit BeFSExplorer(const std::vector<char*>& args, std::unique_ptr<Reduction> reduction);
  void run() override;
  RecordTrace get_record_trace() override;
  void log_state() override;
  stack_t get_stack() override;

private:
  void backtrack();

  /** Stack representing the position in the exploration graph. A macro-state appears once per position. */
  stack_t stack_;
  /** Position in stack_ of the state where the current branch starts: the states after it can be compacted */
  size_t compact_from_ = 0;

  /**
   * Provides additional metadata about the position in the exploration graph
   * which is used by SDPOR and ODPOR
   */
  odpor::Execution execution_seq_;
  odpor::RaceDetector race_detector_;

  /** Opened states are states that still contains todo actors.
   *  When backtracking, we pick a state from it*/
  std::vector<StatePtr> opened_states_;
  StatePtr best_opened_state();

  /** Change current stack_ value to correspond to the one we would have
   *  had if we executed transition to get to state. This is required when
   *  backtracking, and achieved thanks to the fact states save their parent.*/
  void restore_stack(StatePtr state);
};

} // namespace simgrid::mc

#endif
