/* Copyright (c) 2026. The SimGrid Team. All rights reserved.          */
/* This program is free software; you can redistribute it and/or modify it
 * under the terms of the license (GNU LGPL) which comes with this package. */

/* PythonContextHooks: Language-specific hooks for Python actors in SimGrid.
 *
 * When Python bindings are used, each actor has per-actor Python interpreter
 * state that must be saved/restored around context switches (for raw/boost
 * factories) or GIL-guarded (for thread factory).
 */

#ifndef SIMGRID_PYTHON_CONTEXT_HOOKS_HPP
#define SIMGRID_PYTHON_CONTEXT_HOOKS_HPP

#include <memory>
#include <pybind11/detail/type_caster_base.h>
#include <pybind11/pybind11.h>
#include <simgrid/python.hpp>

namespace simgrid::python {

// Shares a Python object with C++ callbacks. If they are destroyed after the end of the interpreter (the engine is
// cleaned up when the process exits), the object cannot be released anymore.
inline std::shared_ptr<pybind11::object> keep_alive(const pybind11::object& obj)
{
  return std::shared_ptr<pybind11::object>(new pybind11::object(obj), [](const pybind11::object* ptr) {
    if (Py_IsInitialized())
      delete ptr;
  });
}

// Per-actor Python interpreter state (mirrors what greenlet saves for Python 3.11+)
struct PythonActorState {
  void* lls                  = nullptr; // pybind11 loader_life_support TLS frame
  void* current_frame        = nullptr; // _PyInterpreterFrame* (from tstate or cframe, see below)
  void* cframe_p             = nullptr; // PyThreadState::cframe pointer (Python < 3.13 only)
  void* current_exception    = nullptr; // PyThreadState::current_exception (3.12+)
  void* exc_info             = nullptr; // PyThreadState::exc_info
  void* datastack_chunk      = nullptr; // PyThreadState::datastack_chunk (nullptr = first-run sentinel)
  void* datastack_top        = nullptr; // PyThreadState::datastack_top (PyObject**)
  void* datastack_limit      = nullptr; // PyThreadState::datastack_limit (PyObject**)
#if PY_VERSION_HEX >= 0x030F0000
  void* datastack_cached_chunk = nullptr; // PyThreadState::datastack_cached_chunk (3.15+)
#endif
  int py_recursion_remaining = 0;       // PyThreadState::py_recursion_remaining
  int c_recursion_remaining  = 0;       // PyThreadState::c_recursion_remaining
  bool tls_attached          = true;    // whether tstate is attached (GIL held) at suspension point

  // Handled-exception state (sys.exc_info()) of this actor. tstate->exc_state is shared by all the code running in the
  // thread, so an actor that entered an `except` block would see its exception replaced by the one of any actor that
  // left an `except` block in between. Each actor starts with its own empty stack item instead (as greenlet does).
  _PyErr_StackItem exc_state = {};

  // Python 3.11/3.12 only: stable "root" cframe anchored to this heap object.
  // Installed into tstate->cframe when a new actor starts its first run so that
  // Python's cframe chain is never allowed to link back into a *previous* actor's
  // (now potentially freed) C stack.  In 3.13+ tstate->cframe no longer exists.
#if PY_VERSION_HEX >= 0x030B0000 && PY_VERSION_HEX < 0x030D0000
  _PyCFrame root_cframe = {};
#endif
};

// Save/restore Python interpreter state around context switches (implemented in PythonContextHooks.cpp)
void py_switch_state(PythonActorState* from, PythonActorState* to);

// Initialize Python context state (call from module init, before anything else uses py_switch_state)
void simgrid_initialize_python_context_state();

// Re-export SimGridGilGuard into the simgrid::python namespace for convenience
using SimGridGilGuard = simgrid::SimGridGilGuard;

} // namespace simgrid::python

#endif // SIMGRID_PYTHON_CONTEXT_HOOKS_HPP
