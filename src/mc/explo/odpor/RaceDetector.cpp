/* Copyright (c) 2026. The SimGrid Team. All rights reserved.          */

/* This program is free software; you can redistribute it and/or modify it
 * under the terms of the license (GNU LGPL) which comes with this package. */

#include "src/mc/explo/odpor/RaceDetector.hpp"

#include "xbt/log.h"
#include "xbt/string.hpp"

#include <algorithm>
#include <unordered_map>

XBT_LOG_NEW_DEFAULT_SUBCATEGORY(mc_race_detector, mc, "Data race detection of the model-checker");

namespace simgrid::mc::odpor {

std::vector<std::string> describe_data_race(const McDataRace& race, const char* step_name)
{
  auto describe_access = [step_name](int access, smemory::MemOpType type, Epoch epoch, std::optional<unsigned> start) {
    std::string res = xbt::string_printf("  Access %d: %s by actor %d, done ", access,
                                         type == smemory::MemOpType::Read    ? "READ"
                                         : type == smemory::MemOpType::Write ? "WRITE"
                                                                             : "FREE",
                                         epoch.get_aid().c_val());
    if (start.has_value())
      res += xbt::string_printf("after %s #%u and ", step_name, *start);
    return res + xbt::string_printf("before %s #%u", step_name, epoch.get_clock().value());
  };

  std::vector<std::string> res = {
      xbt::string_printf("Found a data race on %u byte%s at location %p: two actors access this memory without "
                         "synchronization, and at least one of them writes it.",
                         race.sizes_[0], race.sizes_[0] > 1 ? "s" : "",
                         reinterpret_cast<void*>(xbt_log_no_loc ? 0xDEADBEAF : race.location_)),
      describe_access(1, race.first_mem_type_, race.first_mem_op_, race.first_segment_start_),
      describe_access(2, race.second_mem_type_, race.second_mem_op_, race.second_segment_start_),
      "  No synchronization (such as a join or a mutex) forces access 1 to happen before access 2, so they may happen "
      "in any order."};

  // The blocks that held the location, which designate it independently of the memory layout of the process. There
  // is none for a global variable, or for memory allocated before the execution and not freed during it.
  for (auto const& block : race.blocks_) {
    std::string line = "  The location is ";
    // The offset in a stack depends on the compiler and on the frames of SimGrid
    line += xbt_log_no_loc ? "in" : xbt::string_printf("at offset %zu of", block.offset);
    line += xbt::string_printf(" a %zu-byte block ", block.size);
    if (block.allocation_rank != 0)
      line += xbt::string_printf("allocated by actor %d (its allocation #%u) before %s #%u", block.allocator,
                                 block.allocation, step_name, block.allocation_rank);
    else
      line += "allocated before this execution or outside of the observed functions";
    if (block.free_rank != 0)
      line += xbt::string_printf(", freed by actor %d before %s #%u", block.freer, step_name, block.free_rank);
    res.push_back(line + '.');
  }
  return res;
}

void RaceDetector::check(const Execution& exec,
                         const std::vector<std::shared_ptr<const smemory::MemoryAccessTrace>>& replayed_traces)
{
  auto replayed = [&replayed_traces](size_t e) {
    return e < replayed_traces.size() ? replayed_traces[e] : std::shared_ptr<const smemory::MemoryAccessTrace>();
  };
  // Find the prefix of the execution that did not change since the previous call (see the top of RaceDetector.hpp)
  size_t common = std::min(known_.size(), exec.size());
  while (common > 0 &&
         (known_[common - 1].first.get() != exec.get_transition_for_handle(static_cast<unsigned int>(common - 1)) ||
          known_[common - 1].second != replayed(common - 1)))
    common--;
  known_.resize(common);

  // An event whose accesses are in the shadow was removed: rebuild the shadow from scratch
  auto first = static_cast<Execution::EventHandle>(common);
  if (last_applied_.has_value() && *last_applied_ >= common) {
    XBT_DEBUG("Rebuild the shadow memory: event %u was removed", *last_applied_);
    shadow_.reset();
    last_applied_.reset();
    rebuild_count_++;
    first = 0;
  }

  for (Execution::EventHandle e = first; e < exec.size(); e++) {
    if (e >= known_.size())
      known_.emplace_back(exec.get_event_with_handle(e).get_transition(), replayed(e));
    const auto* trace = trace_of(e);
    if (trace != nullptr && not trace->empty()) {
      last_applied_ = e; // Set before applying, so that the shadow gets rebuilt after a race
      try {
        apply(exec, e, *trace);
      } catch (McDataRace& race) {
        // Add the rank of the transition after which each racing segment started: the predecessor of its event
        auto segment_start = [&exec](Epoch epoch) -> std::optional<unsigned> {
          auto predecessor = exec.get_event_with_handle(epoch.get_clock().value() - 1).get_predecessor();
          return predecessor.has_value() ? std::optional<unsigned>(*predecessor + 1) : std::nullopt;
        };
        race.first_segment_start_  = segment_start(race.first_mem_op_);
        race.second_segment_start_ = segment_start(race.second_mem_op_);
        // A racing write is a free if its segment freed a block containing the location: the free writes the whole
        // block, so it races anyway, even if the segment also wrote that location before freeing it
        auto name_free = [this, &race](Epoch epoch, smemory::MemOpType& type) {
          const auto* segment = trace_of(epoch.get_clock().value() - 1);
          if (type == smemory::MemOpType::Write &&
              std::ranges::any_of(segment->get_frees(), [&race](auto const& block) {
                return block.first <= race.location_ && race.location_ < block.first + block.second;
              }))
            type = smemory::MemOpType::Free;
        };
        name_free(race.first_mem_op_, race.first_mem_type_);
        name_free(race.second_mem_op_, race.second_mem_type_);
        race.blocks_ = find_blocks(race.location_, e);
        throw;
      }
    }
  }
}

std::vector<McDataRace::Block> RaceDetector::find_blocks(uintptr_t location, size_t last) const
{
  std::vector<McDataRace::Block> blocks;
  std::unordered_map<int, unsigned> allocation_count; // Allocations done so far by each actor
  auto contains = [location](uintptr_t start, size_t size) { return start <= location && location < start + size; };

  // A segment does not keep the order of its allocations and frees. It cannot free a block that it allocated, as the
  // frees are delayed to the next transition of the actor (see ActorImpl::delay_free()), so its allocations come first.
  for (size_t e = 0; e <= last; e++) {
    const auto* trace = trace_of(e);
    if (trace == nullptr)
      continue;
    int actor = known_[e].first->aid_.c_val();
    auto rank = static_cast<unsigned>(e + 1);
    for (auto const& [start, size] : trace->get_allocations()) {
      unsigned number = ++allocation_count[actor];
      if (contains(start, size))
        blocks.push_back({.offset          = location - start,
                          .size            = size,
                          .allocator       = actor,
                          .allocation      = number,
                          .allocation_rank = rank});
    }
    for (auto const& [start, size] : trace->get_frees()) {
      if (not contains(start, size))
        continue;
      if (blocks.empty() || blocks.back().offset != location - start || blocks.back().free_rank != 0)
        blocks.push_back({.offset = location - start, .size = size}); // Allocated before the execution
      blocks.back().freer     = actor;
      blocks.back().free_rank = rank;
    }
  }
  return blocks;
}

void RaceDetector::apply(const Execution& exec, Execution::EventHandle e, const smemory::MemoryAccessTrace& trace)
{
  const Event& event = exec.get_event_with_handle(e);
  const Aid actor    = event.get_transition()->aid_;

  smemory::VectorClock thread_vc; // Every component is (u, 0) by default
  if (auto predecessor = event.get_predecessor(); predecessor.has_value()) {
    const ClockVector& cv = exec.get_event_with_handle(*predecessor).get_clock_vector();
    for (unsigned u = 0; u < static_config::max_threads - 1; u++)
      if (Clock c = cv.get(Aid(u)); c.has_value())
        thread_vc.clocks[u] = Epoch(Aid(u), Clock(c.value() + 1));
  }
  thread_vc.clocks[actor.value()] = Epoch(actor, Clock(e + 1));

  applied_count_++;
  shadow_.apply_transition(trace, actor, thread_vc);
}

} // namespace simgrid::mc::odpor
