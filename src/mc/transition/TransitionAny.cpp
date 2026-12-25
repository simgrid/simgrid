/* Copyright (c) 2015-2026. The SimGrid Team. All rights reserved.          */

/* This program is free software; you can redistribute it and/or modify it
 * under the terms of the license (GNU LGPL) which comes with this package. */

#include "src/mc/transition/TransitionAny.hpp"
#include "simgrid/config.h"
#include "src/mc/transition/TransitionComm.hpp"
#include "xbt/asserts.h"
#include "xbt/string.hpp"

#include <sstream>
#include <format>

XBT_LOG_NEW_DEFAULT_SUBCATEGORY(mc_trans_any, mc_transition, "Logging specific to MC WaitAny / TestAny transitions");

namespace simgrid::mc {

TestAnyTransition::TestAnyTransition(Aid issuer, int times_considered, mc::Channel& channel)
    : Transition(Type::TESTANY, issuer, times_considered)
{
  unsigned size = channel.unpack<unsigned>();
  for (unsigned i = 0; i < size; i++) {
    std::unique_ptr<Transition> t(deserialize_transition(issuer, 0, channel));
    XBT_DEBUG("TestAny received transition %u/%u %s", (i + 1), size, t->to_string(true).c_str());
    transitions_.push_back(std::move(t));
  }
  call_location_ = std::make_unique<std::string>(channel.unpack<std::string>());
}
std::string TestAnyTransition::to_string(bool verbose) const
{
  auto res = xbt::string_printf("TestAny(%s){ ", this->result() ? "TRUE" : "FALSE");
  for (auto const& t : transitions_) {
    res += t->to_string(verbose);
    res += "; ";
  }
  res += " }";
  return res;
}
bool TestAnyTransition::reversible_race(const Transition* other, const odpor::Execution* exec, EventHandle this_handle,
                                        EventHandle other_handle) const
{
  xbt_assert(type_ == Type::TESTANY, "Unexpected transition type %s", to_c_str(type_));

  return true; // TestAny is always enabled
}

WaitAnyTransition::WaitAnyTransition(Aid issuer, int times_considered, mc::Channel& channel)
    : Transition(Type::WAITANY, issuer, times_considered)
{
  unsigned size = channel.unpack<unsigned>();
  for (unsigned i = 0; i < size; i++) {
    std::unique_ptr<Transition> t(deserialize_transition(issuer, 0, channel));
    XBT_DEBUG("WaitAny received transition %u/%u %s", (i + 1), size, t->to_string(true).c_str());
    transitions_.push_back(std::move(t));
  }
  call_location_ = std::make_unique<std::string>(channel.unpack<std::string>());
}
std::string WaitAnyTransition::to_string(bool verbose) const
{
  auto res = xbt::string_printf("WaitAny{ ");
  for (auto const& t : transitions_)
    res += t->to_string(verbose);
  res += std::format(" }} (times considered = {})", times_considered_);
  return res;
}
Transition* WaitAnyTransition::get_current_transition() const
{
  int times_considered = times_considered_;
  for (auto const& t : transitions_) {
    auto const* wait = static_cast<const CommWaitTransition*>(t.get());

    if (not wait->is_enabled())
      continue;

    if (times_considered == 0)
      return t.get();
    else
      times_considered--;
  }

  xbt_die("There is no enabled corresponding transition. Fix me!");
}

bool WaitAnyTransition::reversible_race(const Transition* other, const odpor::Execution* exec, EventHandle this_handle,
                                        EventHandle other_handle) const
{
  xbt_assert(type_ == Type::WAITANY, "Unexpected transition type %s", to_c_str(type_));

  return this->get_current_transition()->reversible_race(other, exec, this_handle, other_handle);
}

} // namespace simgrid::mc
