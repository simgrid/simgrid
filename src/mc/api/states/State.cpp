/* Copyright (c) 2008-2026. The SimGrid Team. All rights reserved.          */

/* This program is free software; you can redistribute it and/or modify it
 * under the terms of the license (GNU LGPL) which comes with this package. */

#include "src/mc/api/states/State.hpp"
#include "src/mc/api/ActorState.hpp"
#include "src/mc/api/RemoteApp.hpp"
#include "src/mc/api/Strategy.hpp"
#include "src/mc/explo/Exploration.hpp"
#include "src/mc/mc_config.hpp"
#include "xbt/asserts.h"
#include "xbt/log.h"

#include <algorithm>
#include <format>
#include <atomic>
#include <boost/current_function.hpp>
#include <boost/range/algorithm.hpp>
#include <memory>
#include <mutex>
#include <numeric>
#include <optional>
#include <string>

XBT_LOG_NEW_DEFAULT_SUBCATEGORY(mc_state, mc, "Logging specific to MC states");

/* Plain states and macro-states
 * ==============================
 *
 * A State object is either a plain state, i.e. one node of the exploration tree, or a macro-state that stands for a
 * chain of nodes. Applications that use atomics (instrumented with smemory) create very long branches where an actor
 * executes atomic after atomic. Most of these states are not involved in any race, so the reduction never explores
 * anything else from them: storing each of them as a full State (statuses of all actors, sleep set, children, traversal
 * node, ...) wastes memory. Macro-states (option model-check/macro-states, used by BeFS with ODPOR only) store such a
 * chain as a list of transitions instead.
 *
 * Layout. A macro-state is the bottom of its chain, i.e. its last state, which keeps its identity, its fields and its
 * children. It also holds the internal transitions (internal_transitions_), executed in that order from its top, and
 * the numbers of the internal states (internal_nums_). Towards its parent, it stands for its top: its incoming
 * transition is that of the top, and it replaces the top in the children of the parent. For SleepSetState, it also
 * keeps the sleep set of its top (top_sleep_set_). With n internal transitions, a macro-state covers n + 1 positions:
 * position k < n is the internal state before internal_transitions_[k], and position n is the bottom itself.
 * The bottom keeps the identity rather than the top, so that its children and its traversal node do not move, and an
 * insertion point can be recorded by its distance to the bottom, which a split does not change (see Split).
 *
 * Creation. In BeFSExplorer::run, at the end of each explored trace and once its races are computed, ODPOR::compact
 * walks the states created since the stack was last restored, i.e. below the state from which this trace started. A
 * state can be fused when its outgoing transition is an atomic and nothing else is to be explored from it: one opened
 * transition and one child, no todo actor, no state factory, and none of the sequences that the current races will
 * insert starts there. Both atomics of a race remain transitions anyway, as all atomics are: only the states where the
 * reduction inserts must exist as objects. Each maximal chain of such states with the same actor is fused into the
 * state that follows it (WutState::fuse, State::absorb). The fused objects leave the tree and the postfix traversal,
 * and die when the stack forgets them.
 *
 * Why internal states can be computed again. An internal state has a single opened transition, which is its internal
 * transition, and a single child, which is the next position. Its other fields are computed from the macro-state:
 *  - the other actors did not run between that internal state and the bottom, and the atomics of the chain actor do not
 *    enable or disable anybody: their statuses are those of the bottom;
 *  - the chain actor is enabled, its pending transition is the internal transition, and it was explored (done);
 *  - with a single opened transition, the sleep set of a child is the one of its parent without the transitions that
 *    depend on the incoming transition of the child (see SleepSetState::child_sleep_set). The sleep set of position k
 *    is thus the sleep set of the top, filtered by the internal transitions before k (SleepSetState::sleep_set_at).
 *    The filtering can remove an actor even when no internal atomic is in a race. At a state p, let X be able to store
 *    to L (transition q), and A to make the atomics a1 (location M), a2 (load of L), a3 (location M) and a4 (store to
 *    L). The branch q.a1.a2.a3.a4 inserts a1.a2 at p, so q is asleep below p.a1. There, a2 removes q from the sleep
 *    set without being in a race with it (a4 lies between them and depends on q).
 * The sleep set of an internal state cannot be recomputed from the parent of the macro-state instead: update_opened()
 * later replaces the placeholders of the opened transitions of the parent, and a placeholder (of type UNKNOWN) is
 * independent of everything. These computations rely on two invariants: RemoteApp::get_actors_status() only depends
 * on the kernel, which neither an atomic nor the code of a segment changes, and a sleep set never changes once built
 * (the sleep sets are shared between states, see SleepSetState::child_sleep_set).
 * With model-check/debug, the fused objects are kept, and compared to the values computed from the macro-state. One
 * known difference is ignored there: a state created uninitialized by WutState::insert_into_tree gets its statuses in
 * State::initialize(), which does not mark its sleeping actors done, unlike the constructors of SleepSetState, whereas
 * the computed states mark them done. No reader uses that flag, as a sleeping actor is never explored from that state.
 *
 * Use in the races computation. The stack of BeFS holds a macro-state once per position, so that the stack and the
 * execution keep the same length. The position of an event in a macro-state is found by counting the copies of that
 * macro-state before it. The sleeping actors of an internal state are given by WutState::get_sleeping_actors_at. A
 * sequence to insert in the wakeup tree is recorded with the macro-state and the distance of its position to the bottom
 * (ODPOR::RaceUpdate::Insertion). That distance does not change when the macro-state is split, whereas its position
 * from the top does.
 *
 * Split. A later race may need to insert a sequence at an internal state, i.e. to give it a second child. Then
 * WutState::insert_into_tree follows the internal transitions as long as the sequence starts with them (as it does for
 * the children of plain states), and calls WutState::split_at(k) at the position k where it leaves them. That builds a
 * new full State for the positions 0..k, whose own state is position k, and that becomes the parent of the macro-state.
 * The macro-state keeps the positions after k (State::move_front_to). The new state takes the place of the macro-state
 * in the postfix traversal, just before it. The sequence is then inserted at the new state as usual. Macro-states are
 * never extended: the states that a trace compacts were all created by that trace.
 *
 * Elsewhere, the internal transitions are replayed in order wherever a path is rebuilt from the states: the record
 * trace (BeFSExplorer::get_record_trace), the restoration of the stack (BeFSExplorer::restore_stack), and the replays
 * (Exploration::debug_replay, Exploration::backtrack_remote_app_to_state). The search of the critical transition needs
 * a full state at each position, so BeFSExplorer::get_stack splits all the macro-states of the stack first.
 *
 * The explored executions and the numbers of states and traces do not depend on the option: macro-states only change
 * how the states are stored, not which ones are created.
 */

namespace simgrid::mc {

std::atomic_ulong State::expended_states_  = 0;
std::atomic_ulong State::in_memory_states_ = 0;
std::atomic<size_t> State::max_actor_encountered_ = 1;

State::~State()
{
  in_memory_states_--;
  if (_sg_mc_output_lts)
    XBT_CRITICAL("Closing state n°%lu! There are %ld remaining states", this->get_num(), get_in_memory_states());
}

State::State(const RemoteApp& remote_app, bool set_actor_status) : num_(++expended_states_)
{
  in_memory_states_++;
  // Relaxed: this size hint orders nothing. A single load keeps short the traces of McSim verifying itself.
  size_t max_actors = max_actor_encountered_.load(std::memory_order_relaxed);
  if (set_actor_status) {
    remote_app.get_actors_status(actors_to_run_);
    actor_status_set_ = true;

    while (max_actors < actors_to_run_.size() && not max_actor_encountered_.compare_exchange_weak(
                                                     max_actors, actors_to_run_.size(), std::memory_order_relaxed)) {
      // A failed exchange loads the current value into max_actors: retry while it is still smaller
    }
    max_actors = std::max(max_actors, actors_to_run_.size());
  } else {
    // If the actor_status is not to be set yet, then at least, allocate a overestimated vector
    actors_to_run_.resize(max_actors);
  }

  opened_.reserve(max_actors);
  if (_sg_mc_eta_steps != 0)
    expected_of_children_.resize(max_actors, 0);

  // UDPOR create state that have no parentship links at all and manage everything
  // its own way so let it cook
  if (get_num() == 1 and get_model_checking_reduction() != ReductionMode::udpor)
    traversal_ = std::make_shared<PostFixTraversal>(this);
}

State::State(const RemoteApp& remote_app, StatePtr parent_state, TransitionPtr incoming_transition,
             bool set_actor_status)
    : State(remote_app, set_actor_status)
{
  xbt_assert(incoming_transition != nullptr);
  parent_state_        = std::move(parent_state);
  incoming_transition_ = std::move(incoming_transition);
  depth_               = parent_state_->depth_ + 1;
  if (_sg_mc_strategy == "pct") {
    pct_lowered_ = parent_state_->pct_lowered_;
    pct::lower(pct_lowered_, depth_, incoming_transition_->aid_, pct::params_from_config());
  }

  parent_state_->update_opened(incoming_transition_);
  parent_state_->record_child_state(this);

  traversal_ = std::make_shared<PostFixTraversal>(this);

  if (_sg_mc_output_lts)
    XBT_CRITICAL("State %lu ==> Actor %d: %.60s ==> State %lu", parent_state_->num_, incoming_transition_->aid_.c_val(),
                 incoming_transition_->to_string().c_str(), num_);
}

State::State(SplitTag, const State& macro, size_t k)
    : incoming_transition_(macro.incoming_transition_)
    , outgoing_transition_(macro.internal_transitions_[k])
    , num_(macro.internal_nums_[k])
    , depth_(macro.depth_ - macro.internal_transitions_.size() + k)
    , parent_state_(macro.parent_state_)
    , has_correct_descendent_(macro.has_correct_descendent_)
    , incoming_races_computed_(true)
    , internal_transitions_(macro.internal_transitions_.begin(), macro.internal_transitions_.begin() + k)
    , internal_nums_(macro.internal_nums_.begin(), macro.internal_nums_.begin() + k)
{
  in_memory_states_++;
  if (_sg_mc_strategy == "pct") { // Follow the path from the parent: the incoming transition, then the internal ones
    pct_lowered_        = parent_state_->pct_lowered_;
    unsigned long depth = macro.depth_ - macro.internal_transitions_.size();
    auto params         = pct::params_from_config();
    pct::lower(pct_lowered_, depth, incoming_transition_->aid_, params);
    for (size_t j = 0; j < k; j++)
      pct::lower(pct_lowered_, ++depth, internal_transitions_[j]->aid_, params);
  }
  // The other actors do not run inside the macro-state, and the atomics do not change the kernel: they are as in its
  // bottom. The actor of the chain did execute its atomic from here. The sleeping actors are marked by SleepSetState.
  const Aid actor = outgoing_transition_->aid_;
  actors_to_run_.reserve(macro.actors_to_run_.size());
  for (auto const& status : macro.actors_to_run_) {
    if (not status.has_value())
      actors_to_run_.emplace_back();
    else if (status->get_aid() != actor)
      actors_to_run_.emplace_back(ActorState(status->get_aid(), status->is_enabled(), status->get_max_considered(),
                                             status->get_enabled_transitions()));
    else {
      std::vector<TransitionPtr> pending;
      if (Exploration::need_actor_status_transitions())
        pending.push_back(outgoing_transition_);
      actors_to_run_.emplace_back(ActorState(actor, true, 1, std::move(pending)));
      actors_to_run_.back()->do_consider();
    }
  }
  actor_status_set_ = true;
  is_a_leaf         = false;
  {
    std::lock_guard lock(opened_mutex_);
    opened_.push_back(outgoing_transition_);
  }
  if (_sg_mc_eta_steps != 0)
    expected_of_children_.resize(
        std::max(max_actor_encountered_.load(std::memory_order_relaxed), actors_to_run_.size()), 0);
}

void State::absorb(std::vector<State*> const& chain)
{
  xbt_assert(internal_transitions_.empty() and not chain.empty());
  for (const State* s : chain) {
    internal_transitions_.push_back(s->outgoing_transition_);
    internal_nums_.push_back(s->num_);
  }
  incoming_transition_ = chain.front()->incoming_transition_;
  StatePtr parent      = chain.front()->parent_state_;
  // Unlink the fused states, so that they die once the explorer forgets them
  for (State* s : chain) {
    s->traversal_->unlink();
    s->children_states_.clear();
    s->parent_state_ = nullptr;
  }
  parent_state_ = std::move(parent);
  parent_state_->record_child_state(this); // Replaces the top of the chain
}

void State::move_front_to(const StatePtr& parent, size_t k)
{
  parent_state_->record_child_state(parent); // Replaces this state, as they have the same incoming transition
  incoming_transition_ = internal_transitions_[k];
  internal_transitions_.erase(internal_transitions_.begin(), internal_transitions_.begin() + k + 1);
  internal_nums_.erase(internal_nums_.begin(), internal_nums_.begin() + k + 1);
  parent_state_ = parent;
  parent->record_child_state(this);
  parent->traversal_ = std::make_shared<PostFixTraversal>(parent, traversal_.get());
  if (_sg_mc_eta_steps != 0) {
    parent->expected_of_children_[incoming_transition_->aid_.value()] =
        expected_total_children_ + static_cast<double>(internal_transitions_.size());
    parent->update_expected_total_children(false);
  }
}

std::size_t State::count_todo() const
{
  return boost::range::count_if(actors_to_run_, [](auto& opt) { return opt.has_value() and opt->is_todo(); });
}

bool State::has_more_to_be_explored() const
{
  size_t count = 0;
  for (auto const& actor : actors_to_run_)
    if (actor.has_value() and actor.value().is_todo())
      count += actor.value().get_times_not_considered();

  return count > 0;
}

Aid State::next_transition() const
{
  XBT_DEBUG("Search for an actor to run. %zu actors to consider", actors_to_run_.size());
  for (auto const& actor : actors_to_run_) {
    if (not actor.has_value())
      continue;
    Aid aid = actor.value().get_aid();
    /* Only consider actors (1) marked as interleaving by the checker and (2) currently enabled in the application */
    if (not actor.value().is_todo() || not actor.value().is_enabled() || actor.value().is_done()) {
      if (not actor.value().is_todo())
        XBT_DEBUG("Can't run actor %d because it is not todo", aid.c_val());

      if (not actor.value().is_enabled())
        XBT_DEBUG("Can't run actor %d because it is not enabled", aid.c_val());

      if (actor.value().is_done())
        XBT_DEBUG("Can't run actor %d because it has already been done", aid.c_val());

      continue;
    }

    return aid;
  }

  return Aid::INVALID;
}

std::pair<Aid, int> State::next_transition_guided() const
{
  return Exploration::get_strategy()->next_transition_in(this);
}

// This should be done in GuidedState, or at least interact with it
TransitionPtr State::execute_next(Aid next, RemoteApp& app)
{
  //  This actor is ready to be executed. Execution involves three phases:

  // 1. Identify the appropriate ActorState to prepare for execution
  // when simcall_handle will be called on it
  const auto actor_state                         = get_actor_at(next);
  const unsigned times_considered                = actors_to_run_[next.value()]->do_consider();
  const Transition* expected_executed_transition = nullptr;
  if (_sg_mc_debug) {
    expected_executed_transition = actor_state.get_transition(static_cast<unsigned char>(times_considered)).get();
    xbt_assert(actor_state.is_enabled(), "Tried to execute a disabled actor");
    xbt_assert(expected_executed_transition != nullptr,
               "Expected a transition with %u times considered to be noted in actor %d", times_considered,
               next.c_val());
  }
  XBT_DEBUG("Let's run actor %d (times_considered = %u)", next.c_val(), times_considered);

  // 2. Execute the actor according to the preparation above
  Transition::executed_transitions_++;
  auto* just_executed = app.handle_simcall(next, times_considered, true);
  if (_sg_mc_debug) {
    xbt_assert(
        just_executed->type_ == expected_executed_transition->type_,
        "The transition that was just executed by actor %d, viz:\n"
        "%s\n"
        "is not what was purportedly scheduled to execute, which was:\n"
        "%s\n"
        "If adding the --cfg=model-check/cached-states-interval:1 parameter solves this problem, then your application "
        "is not purely data dependent (its outcome does not only depends on its input). McSimGrid may miss bugs in "
        "such "
        "applications, as they cannot be exhaustively explored with Mc SimGrid.\n\n"
        "If adding this parameter does not help, then it's probably a bug in Mc SimGrid itself. Please report it.\n",
        next.c_val(), just_executed->to_string().c_str(), expected_executed_transition->to_string().c_str());
  }
  // 3. Update the state with the newest information. This means recording
  // both
  //  1. what action was last taken from this state (viz. `executed_transition`)
  //  2. what action actor `next` was able to take given `times_considered`
  // The latter update is important as *more* information is potentially available
  // about a transition AFTER it has executed.
  outgoing_transition_ = TransitionPtr(just_executed);

  if (Exploration::need_actor_status_transitions())
    actors_to_run_[next.value()]->set_transition(outgoing_transition_, static_cast<unsigned char>(times_considered));
  app.wait_for_requests();

  return outgoing_transition_;
}

std::unordered_set<Aid> State::get_backtrack_set() const
{
  std::unordered_set<Aid> actors;
  for (const auto& state : get_actors_list()) {
    if (not state.has_value())
      continue;
    if (state.value().is_todo() || state.value().is_done()) {
      actors.insert(state.value().get_aid());
    }
  }
  return actors;
}

bool State::has_enabled_actors() const
{
  return std::ranges::any_of(get_actors_list(),
                             [](const auto& actor) { return actor.has_value() && actor.value().is_enabled(); });
}

bool State::has_todo_actors() const
{
  return std::ranges::any_of(get_actors_list(),
                             [](const auto& actor) { return actor.has_value() && actor.value().is_todo(); });
}

void State::register_as_correct()
{
  if (not _sg_mc_search_critical_transition)
    return;
  has_correct_descendent_ = true;
  if (parent_state_ != nullptr)
    parent_state_->register_as_correct();
}

void State::record_child_state(StatePtr child)
{
  Aid child_aid        = child->incoming_transition_->aid_;
  int times_considered = child->incoming_transition_->times_considered_;
  if (children_states_.size() < static_cast<std::size_t>(child_aid.value() + 1))
    children_states_.resize(child_aid.value() + 1);
  if (children_states_[child_aid.value()].size() < static_cast<long unsigned>(times_considered + 1))
    children_states_[child_aid.value()].resize(times_considered + 1);
  children_states_[child_aid.value()][times_considered] = std::move(child);
  is_a_leaf                                     = false;
}

void State::signal_on_backtrack()
{
  to_be_deleted_ = true;
  State::garbage_collect();
  return;
}

void State::reset_parent_state()
{
  XBT_DEBUG("Cleaning the parent state of state #%lu", get_num());
  parent_state_ = nullptr;
}

void State::initialize(const RemoteApp& remote_app)
{
  xbt_assert(not actor_status_set_, "State #%lu is already initialized!", get_num());
  remote_app.get_actors_status(actors_to_run_); // We tell the remote app to get the transitions this time
  actor_status_set_ = true;

  {
    std::lock_guard lock(opened_mutex_);
    for (auto const& t : opened_) {
      xbt_assert(t != nullptr);
      actors_to_run_.at(t->aid_.value())->mark_todo();
    }
  }

  // Tell the parent that its transition to this state was considered, and is done if it has no other variant. When the
  // explorer replays down to this state without executing the transition from the parent (as the uniform strategy does
  // when it restores the stack to the end of an inserted sequence), the parent did not count it, and would execute it
  // again later, creating a second child for the same transition.
  auto& parent_actor = parent_state_->actors_to_run_[incoming_transition_->aid_.value()];
  while (parent_actor->get_times_considered() <= incoming_transition_->times_considered_ &&
         parent_actor->has_more_to_consider())
    parent_actor->do_consider();
  if (not parent_actor->has_more_to_consider())
    parent_actor->mark_done();
}

void State::update_incoming_transition_with_remote_app(const RemoteApp& remote_app, Aid aid, int times_considered)
{
  Aid previous_incoming_aid = incoming_transition_->aid_;
  TransitionPtr transition(remote_app.handle_simcall(aid, times_considered, true));
  {
    // The thread inserting the races reads the incoming transitions of the children of the states it goes through
    std::lock_guard lock(opened_mutex_);
    incoming_transition_ = std::move(transition);
  }
  xbt_assert(previous_incoming_aid == incoming_transition_->aid_,
             "Update should only update the type of the exact transition type, not the actor. FixMe!");
  if (_sg_mc_output_lts)
    XBT_CRITICAL("State %lu ==> Actor %d: %.60s ==> State %lu", parent_state_->num_, incoming_transition_->aid_.c_val(),
                 incoming_transition_->to_string().c_str(), num_);
}

void State::update_opened(TransitionPtr transition)
{
  xbt_assert(transition != nullptr);
  std::lock_guard lock(opened_mutex_);
  for (auto& opened_transition : opened_) {
    if (opened_transition->aid_ != transition->aid_)
      continue;
    if (opened_transition->times_considered_ != transition->times_considered_)
      continue;

    opened_transition = std::move(transition);
    return;
  }

  opened_.push_back(std::move(transition));
}
void State::consider_one(Aid aid)
{
  auto actor = get_actor_at(aid);
  xbt_assert(actor.is_enabled(), "Tried to mark as TODO actor %d in state #%lu but it is not enabled", aid.c_val(),
             get_num());
  xbt_assert(not actor.is_done(), "Tried to mark as TODO actor %d in state #%lu but it is already done", aid.c_val(),
             get_num());
  actors_to_run_[aid.value()]->mark_todo();
  std::lock_guard lock(opened_mutex_);
  opened_.emplace_back(TransitionPtr(new Transition(Transition::Type::UNKNOWN, aid, actor.get_times_considered())));
  XBT_DEBUG("Considered actor %d at state %lu", actor.get_aid().c_val(), get_num());
}

State::PostFixTraversal State::PostFixTraversal::HEAD_;
std::mutex State::opened_mutex_;
State::PostFixTraversal State::PostFixTraversal::TAIL_;

State::PostFixTraversal::PostFixTraversal(StatePtr state)
{

  prev_ = nullptr;
  next_ = nullptr;
  self_ = state;

  if (state->parent_state_ == nullptr) {
    // Special case for the root node
    HEAD_.next_     = this;
    HEAD_.prev_     = nullptr;
    HEAD_.leftness_ = 0;
    HEAD_.self_     = nullptr;

    TAIL_.prev_     = this;
    TAIL_.next_     = nullptr;
    TAIL_.leftness_ = std::numeric_limits<unsigned long long>::max();
    TAIL_.self_     = nullptr;

    prev_ = &HEAD_;
    next_ = &TAIL_;

    return;
  }

  // Insert the new node just at the left of its parent
  PostFixTraversal* parent_traversal = state->parent_state_->traversal_.get();
  xbt_assert(parent_traversal != nullptr, "Why does this state parent have no traversal?");

  // Locking the node and then it's predecessor
  const std::lock_guard lock_parent(parent_traversal->lock_);
  const std::lock_guard lock_prev(parent_traversal->prev_->lock_);

  next_                          = parent_traversal;
  prev_                          = parent_traversal->prev_;
  parent_traversal->prev_->next_ = this;
  parent_traversal->prev_        = this;

  unsigned long long next_leftness = next_->leftness_;
  unsigned long long prev_leftness = prev_->leftness_;

  leftness_ = std::midpoint(prev_leftness, next_leftness);
}

State::PostFixTraversal::PostFixTraversal(StatePtr state, PostFixTraversal* left) : self_(std::move(state))
{
  const std::lock_guard lock_left(left->lock_);
  const std::lock_guard lock_next(left->next_->lock_);

  prev_              = left;
  next_              = left->next_;
  left->next_->prev_ = this;
  left->next_        = this;
  leftness_          = std::midpoint(prev_->leftness_, next_->leftness_);
}

void State::PostFixTraversal::unlink()
{
  const std::lock_guard lock_prev(prev_->lock_);
  const std::lock_guard lock(lock_);
  const std::lock_guard lock_next(next_->lock_);
  prev_->next_ = next_;
  next_->prev_ = prev_;
  self_        = nullptr; // The state is still held by the explorer that fuses it
}

void State::remove_ref_in_parent()
{
  const auto new_pair = std::make_pair(incoming_transition_->aid_, incoming_transition_->times_considered_);
  parent_state_->children_states_[new_pair.first.value()][new_pair.second] = nullptr;

  const auto findme = std::ranges::find(parent_state_->closed_, new_pair);
  xbt_assert(findme == parent_state_->closed_.end(), "I'm already in the closed_ of my parent");

  parent_state_->closed_.push_back(new_pair);
}

void State::PostFixTraversal::garbage_collect()
{
  while (true) {
    StatePtr first_state;
    {
      const std::lock_guard lock(HEAD_.lock_);
      first_state = HEAD_.next_->self_;
      if (first_state == nullptr or not first_state->to_be_deleted_)
        break;
    }

    PostFixTraversal::remove_first();

    if (first_state->parent_state_ != nullptr) {
      first_state->remove_ref_in_parent();
      if (not first_state->parent_state_->has_more_to_be_explored())
        first_state->parent_state_->to_be_deleted_ = true;
      first_state->reset_parent_state();
    }
  }
}

void State::garbage_collect()
{

  PostFixTraversal::garbage_collect();
}

void State::PostFixTraversal::remove_first()
{

  while (true) {
    const std::lock_guard head_lock(HEAD_.lock_);
    auto first = HEAD_.next_;
    // Both locks must be held until the end of the iteration, so they cannot be declared in the conditions
    std::unique_lock first_lock(first->lock_, std::try_to_lock);
    if (not first_lock.owns_lock())
      continue;

    // There should always be something to pop
    assert(first != &TAIL_);
    assert(first->next_ != nullptr);

    auto second = first->next_;
    std::unique_lock second_lock(second->lock_, std::try_to_lock);
    if (not second_lock.owns_lock())
      continue;

    HEAD_.next_   = second;
    first->self_  = nullptr;
    second->prev_ = &HEAD_;

    break;
  }
}

std::string State::PostFixTraversal::get_traversal_as_ids()
{
  std::string res = "";

  auto curr = &HEAD_;
  while (curr != nullptr) {
    res += std::format("{};", curr->self_->num_);
    curr = curr->next_;
  }

  return res;
};
unsigned long State::get_actor_count() const
{
  return std::ranges::count_if(actors_to_run_, [](auto actor) { return actor.has_value(); });
}
unsigned long State::consider_all()
{
  unsigned long count = 0;
  for (auto& actor : actors_to_run_) {
    if (not actor.has_value())
      continue;
    if (actor.value().is_enabled() && not actor.value().is_done()) {
      actor.value().mark_todo();
      count++;
      std::lock_guard lock(opened_mutex_);
      opened_.push_back(TransitionPtr(
          new Transition(Transition::Type::UNKNOWN, actor.value().get_aid(), actor.value().get_times_considered())));
      XBT_DEBUG("Marked actor %d at state %lu", actor->get_aid().c_val(), get_num());
    }
  }
  return count;
}

unsigned long State::get_leftest_state_num()
{
  return PostFixTraversal::get_first_num();
}

void State::on_branch_completion()
{
  if (_sg_mc_eta_steps != 0)
    update_expected_total_children(true);
}

void State::update_expected_total_children(bool is_leaf)
{

  if (is_leaf) {
    expected_total_children_ = 1;
  } else {
    // Self -- could be the time of exploring the branch
    float explored_children  = 0;
    float scheduled_children = 0;
    double estimate_sum      = 0;
    std::lock_guard lock(opened_mutex_);
    for (auto const& t : opened_) {
      Aid aid = t->aid_;

      if (expected_of_children_[aid.value()] == 0)
        scheduled_children += 1;
      else
        explored_children += 1;

      estimate_sum += expected_of_children_[aid.value()];
    }

    if (scheduled_children == 0)
      expected_total_children_ = 1 + estimate_sum;
    else
      expected_total_children_ =
          1 + (1 + ((_sg_mc_eta_steps < 0 ? scheduled_children : 1) / explored_children)) * estimate_sum;
  }

  if (parent_state_ != nullptr) {
    // The internal states of a macro-state each have a single child
    parent_state_->expected_of_children_[incoming_transition_->aid_.value()] =
        expected_total_children_ + static_cast<double>(internal_transitions_.size());
    parent_state_->update_expected_total_children(false);
  }
}
unsigned long State::PostFixTraversal::get_first_num()
{
  std::lock_guard g(HEAD_.lock_);
  if (HEAD_.next_->self_)
    return HEAD_.next_->self_->get_num();
  else
    return -1;
}
} // namespace simgrid::mc
