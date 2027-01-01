/* Copyright (c) 2007-2026. The SimGrid Team. All rights reserved.          */

/* This program is free software; you can redistribute it and/or modify it
 * under the terms of the license (GNU LGPL) which comes with this package. */

#ifndef SIMGRID_MC_STATE_HPP
#define SIMGRID_MC_STATE_HPP

#include "simgrid/forward.h"
#include "src/mc/api/ActorState.hpp"
#include "src/mc/api/RemoteApp.hpp"
#include "src/mc/mc_forward.hpp"
#include "src/mc/xbt_intrusiveptr.hpp"
#include "xbt/asserts.h"

#include <atomic>
#include <boost/smart_ptr/intrusive_ref_counter.hpp>
#include <condition_variable>
#include <limits>
#include <memory>
#include <mutex>
#include <optional>
#include <vector>

namespace simgrid::mc {

/* A node in the exploration graph (kind-of) */
class XBT_PUBLIC State : public xbt::Extendable<State> {
  // Support for the StatePtr datatype, aka boost::intrusive_ptr<State>
  std::atomic_int_fast32_t refcount_{0};
  friend void intrusive_ptr_add_ref(State* state) { state->refcount_.fetch_add(1, std::memory_order_relaxed); }
  friend void intrusive_ptr_release(State* state)
  {
    if (state->refcount_.fetch_sub(1, std::memory_order_acq_rel) == 1)
      delete state;
  }

  // Helper class used to store every information to realize a postorder traversal
  // by saving one element of it per State
  class PostFixTraversal {

    // deque structure
    PostFixTraversal* prev_;
    PostFixTraversal* next_;

    StatePtr self_;
    std::mutex lock_; // This lock is used to synchronize remove_first() and the constructor which insert to the left

    // Sentinells corresponding to first and last
    // structure is empty iff first_.next == &last_
    static PostFixTraversal HEAD_;
    static PostFixTraversal TAIL_;

    PostFixTraversal() = default;

  public:
    // Construct a traversal information corresponding to the child of parameter state
    // in particular, the new traversal is just at the left of state traversal (in the list)
    explicit PostFixTraversal(StatePtr state);
    static unsigned long get_first_num();
    static void remove_first();
    static std::string get_traversal_as_ids();
    unsigned long long leftness_ = std::numeric_limits<unsigned long long>::max();
    static void garbage_collect();
    // Construct the traversal information of the parent of a state, just at the right of the traversal of that state
    PostFixTraversal(StatePtr state, PostFixTraversal* left);
    // Remove this element from the traversal, when its state is fused into a macro-state
    void unlink();
  };

  std::shared_ptr<PostFixTraversal> traversal_;
  // Is this state as deletable? i.e. someone has finished explored it and we can garbage collect it now
  bool to_be_deleted_ = false;
  void remove_ref_in_parent();

  static std::atomic_ulong expended_states_; /* Count total amount of states, for stats */

  static std::atomic_ulong in_memory_states_; // Count the number of states currently still in memory

  // Store the largest number of actors encountered at the same time
  // This is used to initialize the size of the actor_status_, which has to be >= than the reality in parallel mode
  // Atomic, as the threads of the parallel explorer create states concurrently
  static std::atomic<size_t> max_actor_encountered_;

  /** A forked application stationned in this state, to quickly recreate child states w/o replaying from the beginning
   */
  std::unique_ptr<CheckerSide> state_factory_ = nullptr;

  /** @brief The incoming transition is what led to this state, coming from its parent  */
  TransitionPtr incoming_transition_ = nullptr;

  /** @brief The outgoing transition is the last transition that we took to leave this state.  */
  TransitionPtr outgoing_transition_ = nullptr;

  /** Sequential state ID (used for debugging) */
  unsigned long num_ = 0;

  /** Depth of this state in the tree. Used for DFS-like strategy in BeFS algorithm */
  unsigned long depth_ = 0;

  /** leftness in the tree */
  unsigned long long leftness_ = std::numeric_limits<unsigned long long>::max();

  /** Unique parent of this state */
  StatePtr parent_state_ = nullptr;

  /** @brief Wether this state can lead to a correct execution.
   *  Used by the critical transition algorithm */
  bool has_correct_descendent_ = false;

  /** Whether an explorer already searched the races between the incoming transition and the previous ones */
  std::atomic_bool incoming_races_computed_ = false;

  /** @brief Add transition to the opened_ one in this state.
   *  If we find a placeholder for transition, replace it. Else simply add it. */
  void update_opened(TransitionPtr transition);

protected:
  /* Macro-states (see the head of State.cpp): a chain of states where the same actor executes
   * atomics, with nothing else to explore, is fused into its last state, its bottom. That object then stands for its
   * top towards its parent (incoming transition, parent, key in the children of the parent) and for its bottom
   * towards its children (statuses, sleep set, opened, children). The states in between only exist as the internal
   * transitions, executed in that order from the top, and their numbers. */
  std::vector<TransitionPtr> internal_transitions_;
  std::vector<unsigned long> internal_nums_;

  /** With the pct strategy, the actors whose priority dropped on the path from the root, with their new priority */
  std::vector<std::pair<Aid, unsigned>> pct_lowered_;

  struct SplitTag {};
  /** Builds the state at position k (from the top) of the macro-state `macro`, which becomes its child */
  State(SplitTag, const State& macro, size_t k);
  /** Fuses the given chain (from the top, without this state) into this state, which is its bottom */
  void absorb(std::vector<State*> const& chain);
  /** Makes `parent`, built at the position k of this macro-state, the parent of this state, which keeps the positions
   *  after k */
  void move_front_to(const StatePtr& parent, size_t k);

  /** State's exploration status by actor. All actors should be present, eventually disabled for now.
   *  Key is aid. */
  std::vector<std::optional<ActorState>> actors_to_run_;
  bool actor_status_set_ = false;
  bool is_a_leaf         = true;

  std::vector<std::vector<StatePtr>> children_states_; // first key is aid, second time considered

  /** Store the aid that have been visited at least once. This is usefull both to know what not to
   *  revisit, but also to remember the order in which the children were visited. The latter information
   *  being important for the correction. */
  std::vector<TransitionPtr> opened_;
  /** Protects the opened_ of all the states: the parallel explorer reads those of the ancestors of its explorers while
   *  it adds children to them (from its explorers and from the thread that applies the races). Hold it only while
   *  accessing opened_, without calling anything that may take it again. An explorer also holds it while replacing the
   *  incoming transition of a state, which the thread that applies the races reads in the children it goes through. */
  static std::mutex opened_mutex_;

  size_t get_opened_size()
  {
    std::lock_guard lock(opened_mutex_);
    return std::ranges::count_if(opened_, [](auto const& ptr_t) { return ptr_t != nullptr; });
  }

  /** Store the (aid,times considered) that have been closed. This is usefull to determine wether a given state is
   * leftmost. */
  std::vector<std::pair<Aid, unsigned short>> closed_;

public:
  explicit State(const RemoteApp& remote_app, bool set_actor_status = true);
  explicit State(const RemoteApp& remote_app, StatePtr parent_state, TransitionPtr incoming_transition,
                 bool set_actor_status = true);
  virtual ~State();

  bool has_been_initialized() const { return actor_status_set_; }
  void initialize(const RemoteApp& remote_app);
  void update_incoming_transition_with_remote_app(const RemoteApp& remote_app, Aid aid, int times_considered);
  void update_incoming_transition_explicitly(TransitionPtr incoming_transition)
  {
    incoming_transition_ = incoming_transition;
  }

  /* Returns a positive number if there is another transition to pick, or -1 if not */
  Aid next_transition() const; // this function should disapear as it is redundant with the next one

  /* Same as next_transition(), but choice is now guided, and an integer corresponding to the
   internal cost of the transition is returned */
  virtual std::pair<Aid, int> next_transition_guided() const;

  /**
   * Explore a new path on the remote app; the parameter 'next' must be the result of a previous call to
   * next_transition()
   */
  TransitionPtr execute_next(Aid next, RemoteApp& app);

  unsigned long get_num() const { return num_; }
  /** The transitions of the internal states of this macro-state, from its top; empty for a plain state */
  std::vector<TransitionPtr> const& get_internal_transitions() const { return internal_transitions_; }
  unsigned long get_depth() const { return depth_; }
  std::vector<std::pair<Aid, unsigned>> const& get_pct_lowered() const { return pct_lowered_; }
  std::size_t count_todo() const;

  virtual bool has_more_to_be_explored() const;

  bool actor_exists(Aid aid)
  {
    return aid.has_value() and actors_to_run_.size() >= aid.value() and actors_to_run_[aid.value()].has_value();
  }

  const ActorState& get_actor_at(Aid aid)
  {
    xbt_assert(actor_exists(aid), "Actor %d does not exist in state #%lu, yet one was asked", aid.c_val(), get_num());
    return *actors_to_run_[aid.value()];
  }

  /* Marking as TODO some actor in this state:
   *  + consider_one mark aid actor (and assert it is possible)
   *  + consider_best ensure one actor is marked by eventually marking the best regarding its guiding method
   *  + consider_all mark all enabled actor that are not done yet */
  void consider_one(Aid aid);

  unsigned long consider_all();

  bool is_actor_done(Aid actor) const { return actors_to_run_.at(actor.value()).value().is_done(); }
  TransitionPtr get_transition_out() const { return outgoing_transition_; }
  TransitionPtr get_transition_in() const { return incoming_transition_; }
  State* get_parent_state() const { return parent_state_.get(); }
  bool are_incoming_races_computed() const { return incoming_races_computed_; }
  void mark_incoming_races_computed() { incoming_races_computed_ = true; }
  void reset_parent_state();

  std::vector<std::optional<ActorState>> const& get_actors_list() const { return actors_to_run_; }

  unsigned long get_actor_count() const;
  bool is_actor_enabled(Aid actor) const { return actors_to_run_.at(actor.value()).value().is_enabled(); }

  /** Returns whether this state has a state factory.
   *
   *  The idea is to sometimes fork the application before taking a transition so that we can restore this state very
   *  quickly in the future.
   *
   *  Of course, that's very memory hungry but this is meant to be a rare event, and it's subject to future
   *  optimizations (to remove some forks when they become useless).
   */
  bool has_state_factory() const { return state_factory_ != nullptr; }
  void set_state_factory(std::unique_ptr<simgrid::mc::CheckerSide> checkerside)
  {
    state_factory_ = std::move(checkerside);
  }
  simgrid::mc::CheckerSide* get_state_factory() { return state_factory_.get(); }

  /**
   * @brief Computes the backtrack set for this state according to its definition in SimGrid.
   *
   * The backtrack set as it appears in DPOR, SDPOR, and ODPOR
   * in SimGrid consists of those actors marked as `todo`
   * (i.e. those that have yet to be explored) as well as those
   * marked `done` (i.e. those that have already been explored)
   * since the pseudocode in none of the above algorithms explicitly
   * removes elements from the backtrack set. DPOR makes use
   * explicitly of the `done` set, but we again note that the
   * backtrack set still contains processes added to the done set.
   */
  std::unordered_set<Aid> get_backtrack_set() const;
  virtual bool has_enabled_actors() const;
  /** Whether some actors remain in this state while none of them can run */
  bool is_deadlock() const { return get_actor_count() > 0 && not has_enabled_actors(); }
  bool has_todo_actors() const;

  /* Returns the total amount of states created so far (for statistics) */
  static long get_expanded_states() { return expended_states_; }

  /* Returns amount of states still in memory (for statistics) */
  static long get_in_memory_states() { return in_memory_states_; }

  /**
   * @brief Register this state as leading to a correct execution and
   * does the same for all its predecessors
   */
  void register_as_correct();

  bool has_correct_execution() const { return has_correct_descendent_; }
  /**
   * @brief To be called when this state is backtracked in the exploration.
   */
  void signal_on_backtrack();

  /**
   * @brief Garbage collect procedure over states. It consider the postfixtraversal
   * order and free states until the first one in the traversal is not marked as to_be_deleted_.
   *
   * Complexity is in O(number of node freed). In other words, the traversal is not recomputed
   * each time the procedure is called
   */
  static void garbage_collect();

  StatePtr get_children_state_of_aid(Aid next, int times_considered) const
  {
    if (next.has_value() && times_considered >= 0 && children_states_.size() > next.value() &&
        children_states_[next.value()].size() > static_cast<long unsigned>(times_considered))
      return children_states_[next.value()][times_considered];
    return nullptr;
  }

  void record_child_state(StatePtr child);

  std::vector<TransitionPtr> get_opened_transitions() const
  {
    std::lock_guard lock(opened_mutex_);
    return opened_;
  }

  xbt::reference_holder<State> reference_holder_;

  /**
   * @brief Called by a leaf of the tree when we finished exploring the corresponding branch
   */
  virtual void on_branch_completion();

  void mark_to_delete() { to_be_deleted_ = true; }

  static unsigned long get_leftest_state_num();

  unsigned long long get_leftness() const { return this->traversal_->leftness_; }

  /** Called by the exploration to excplicitly tells this state won't be explored further, eg.
      because the max depth limit was reached */
  void mark_as_leaf() { this->actors_to_run_ = std::vector<std::optional<ActorState>>(); }

  // Termination estimators, only maintained if model-check/eta-steps is set //

private:
  double expected_total_children_ = 1;
  // Save the value both to save computation time and to keep the data even if the child
  // is being remove from memory
  std::vector<double> expected_of_children_ = {};

public:
  void update_expected_total_children(bool is_leaf);
  double get_expected_total_children() const { return expected_total_children_; }
};

} // namespace simgrid::mc

// Used for sorting
template <> struct std::less<simgrid::mc::State> {
  bool operator()(const simgrid::mc::State& lhs, const simgrid::mc::State& rhs) const
  {
    return lhs.get_leftness() < rhs.get_leftness();
  }
};

#endif
