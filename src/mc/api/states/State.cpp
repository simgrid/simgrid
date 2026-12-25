/* Copyright (c) 2008-2026. The SimGrid Team. All rights reserved.          */

/* This program is free software; you can redistribute it and/or modify it
 * under the terms of the license (GNU LGPL) which comes with this package. */

#include "src/mc/api/states/State.hpp"
#include "src/mc/api/ActorState.hpp"
#include "src/mc/api/RemoteApp.hpp"
#include "src/mc/explo/Exploration.hpp"
#include "src/mc/mc_config.hpp"
#include "xbt/asserts.h"
#include "xbt/log.h"
#include "xbt/thread.hpp"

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

namespace simgrid::mc {

std::atomic_ulong State::expended_states_  = 0;
std::atomic_ulong State::in_memory_states_ = 0;
size_t State::max_actor_encountered_       = 1;

State::~State()
{
  in_memory_states_--;
  if (_sg_mc_output_lts)
    XBT_CRITICAL("Closing state n°%lu! There are %ld remaining states", this->get_num(), get_in_memory_states());
}

State::State(const RemoteApp& remote_app, bool set_actor_status) : num_(++expended_states_)
{
  in_memory_states_++;
  if (set_actor_status) {
    remote_app.get_actors_status(actors_to_run_);
    actor_status_set_      = true;
    max_actor_encountered_ = std::max(max_actor_encountered_, actors_to_run_.size());
  } else {
    // If the actor_status is not to be set yet, then at least, allocate a overestimated vector
    actors_to_run_.resize(max_actor_encountered_);
  }

  opened_.reserve(max_actor_encountered_);
  if (_sg_mc_eta_steps != 0)
    expected_of_children_.resize(max_actor_encountered_, 0);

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

  parent_state_->update_opened(get_transition_in());
  parent_state_->record_child_state(this);

  traversal_ = std::make_shared<PostFixTraversal>(this);

  if (_sg_mc_output_lts)
    XBT_CRITICAL("State %lu ==> Actor %d: %.60s ==> State %lu", parent_state_->num_, incoming_transition_->aid_.c_val(),
                 incoming_transition_->to_string().c_str(), num_);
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
  Aid child_aid        = child->get_transition_in()->aid_;
  int times_considered = child->get_transition_in()->times_considered_;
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

// boost::intrusive_ptr<State> support:
void intrusive_ptr_add_ref(State* state)
{
  XBT_DEBUG("Adding a ref to state #%lu", state->get_num());
  state->refcount_.fetch_add(1, std::memory_order_acq_rel);
}

void intrusive_ptr_release(State* state)
{
  XBT_DEBUG("[tid : %s] Removing a ref to state #%lu, %d ref remaining", xbt::gettid().c_str(), state->get_num(),
            static_cast<int>(state->refcount_.load()));
  if (state->refcount_.fetch_sub(1, std::memory_order_acq_rel) == 1)
    delete state;
}

void State::initialize(const RemoteApp& remote_app)
{
  if (_sg_mc_explore_algo != "parallel")
    xbt_assert(not actor_status_set_, "State #%lu is already initialized!", get_num());
  remote_app.get_actors_status(actors_to_run_); // We tell the remote app to get the transitions this time
  actor_status_set_ = true;

  for (auto const& t : opened_) {
    xbt_assert(t != nullptr);
    actors_to_run_.at(t->aid_.value())->mark_todo();
  }

  // Tell the parent we are being done (and are not "todo" anymore)
  if (not parent_state_->actors_to_run_[incoming_transition_->aid_.value()]->has_more_to_consider())
    parent_state_->actors_to_run_[incoming_transition_->aid_.value()]->mark_done();
}

void State::update_incoming_transition_with_remote_app(const RemoteApp& remote_app, Aid aid, int times_considered)
{
  Aid previous_incoming_aid   = incoming_transition_->aid_;
  incoming_transition_        = TransitionPtr(remote_app.handle_simcall(aid, times_considered, true));
  xbt_assert(previous_incoming_aid == incoming_transition_->aid_,
             "Update should only update the type of the exact transition type, not the actor. FixMe!");
  if (_sg_mc_output_lts)
    XBT_CRITICAL("State %lu ==> Actor %d: %.60s ==> State %lu", parent_state_->num_, incoming_transition_->aid_.c_val(),
                 incoming_transition_->to_string().c_str(), num_);
}

void State::update_opened(TransitionPtr transition)
{
  xbt_assert(transition != nullptr);
  for (auto& opened_transition : opened_) {
    if (opened_transition->aid_ != transition->aid_)
      continue;
    if (opened_transition->times_considered_ != transition->times_considered_)
      continue;

    opened_transition = transition;
    return;
  }

  opened_.push_back(transition);
}
void State::consider_one(Aid aid)
{
  auto actor = get_actor_at(aid);
  xbt_assert(actor.is_enabled(), "Tried to mark as TODO actor %d in state #%lu but it is not enabled", aid.c_val(),
             get_num());
  xbt_assert(not actor.is_done(), "Tried to mark as TODO actor %d in state #%lu but it is already done", aid.c_val(),
             get_num());
  actors_to_run_[aid.value()]->mark_todo();
  opened_.emplace_back(TransitionPtr(new Transition(Transition::Type::UNKNOWN, aid, actor.get_times_considered())));
  XBT_DEBUG("Considered actor %d at state %lu", actor.get_aid().c_val(), get_num());
}

State::PostFixTraversal State::PostFixTraversal::HEAD_;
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
  parent_traversal->lock_.lock();
  parent_traversal->prev_->lock_.lock();

  next_                          = parent_traversal;
  prev_                          = parent_traversal->prev_;
  parent_traversal->prev_->next_ = this;
  parent_traversal->prev_        = this;

  unsigned long long next_leftness = next_->leftness_;
  unsigned long long prev_leftness = prev_->leftness_;

  leftness_ = prev_leftness + (next_leftness - prev_leftness) / 2;

  parent_traversal->lock_.unlock();
  this->prev_->lock_.unlock();
}

void State::remove_ref_in_parent()
{
  parent_state_->children_states_[get_transition_in()->aid_.value()][get_transition_in()->times_considered_] = nullptr;

  auto new_pair = std::make_pair(get_transition_in()->aid_, get_transition_in()->times_considered_);
  auto findme   = std::ranges::find(parent_state_->closed_, new_pair);
  xbt_assert(findme == parent_state_->closed_.end(), "I'm already in the closed_ of my parent");

  parent_state_->closed_.push_back(new_pair);
}

void State::PostFixTraversal::garbage_collect()
{
  HEAD_.lock_.lock();
  auto first_state = HEAD_.next_->self_;
  while (first_state != nullptr and first_state->to_be_deleted_) {

    HEAD_.lock_.unlock();
    PostFixTraversal::remove_first();

    if (first_state->parent_state_ != nullptr) {
      first_state->remove_ref_in_parent();
      if (not first_state->parent_state_->has_more_to_be_explored())
        first_state->parent_state_->to_be_deleted_ = true;
      first_state->reset_parent_state();
    }

    HEAD_.lock_.lock();
    first_state = HEAD_.next_->self_;
  }
  HEAD_.lock_.unlock();
}

void State::garbage_collect()
{

  PostFixTraversal::garbage_collect();
}

void State::PostFixTraversal::remove_first()
{

  while (true) {

    HEAD_.lock_.lock();
    auto first = HEAD_.next_;
    if (not first->lock_.try_lock()) {
      HEAD_.lock_.unlock();
      continue;
    }

    // There should always be something to pop
    assert(first != &TAIL_);
    assert(first->next_ != nullptr);

    auto second = first->next_;
    if (not second->lock_.try_lock()) {
      first->lock_.unlock();
      HEAD_.lock_.unlock();
      continue;
    }

    HEAD_.next_   = second;
    first->self_  = nullptr;
    second->prev_ = &HEAD_;

    second->lock_.unlock();
    first->lock_.unlock();
    HEAD_.lock_.unlock();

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
    for (auto t : opened_) {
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
    parent_state_->expected_of_children_[incoming_transition_->aid_.value()] = expected_total_children_;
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
