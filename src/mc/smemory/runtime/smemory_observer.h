/* Copyright (c) 2025-2026. The SimGrid Team. All rights reserved.          */

/* This program is free software; you can redistribute it and/or modify it
 * under the terms of the license (GNU LGPL) which comes with this package. */

#ifndef SIMGRID_MC_SMEMORY_OBSERVER_H
#define SIMGRID_MC_SMEMORY_OBSERVER_H

#include <stdint.h>
#include <xbt/utility.hpp>

namespace simgrid::mc::smemory {
// The atomic operations reported by smemory_pass. A compare-and-swap is a read-modify-write, even when it fails.
XBT_DECLARE_ENUM_CLASS(AtomicKind, LOAD, STORE, RMW);
// The memory orders of the C++ memory model. A consume is compiled as an acquire, and the unordered atomics of LLVM
// (Java) are reported as relaxed.
XBT_DECLARE_ENUM_CLASS(AtomicOrder, RELAXED, ACQUIRE, RELEASE, ACQ_REL, SEQ_CST);
} // namespace simgrid::mc::smemory

extern "C" {
// Entry points of the code instrumented by smemory_pass. The size is in bytes.
void __mcsimgrid_write(uintptr_t where, uint64_t size);
void __mcsimgrid_read(uintptr_t where, uint64_t size);
// Called right before each atomic operation, which becomes a transition of the model checker
void __mcsimgrid_atomic(uintptr_t where, uint64_t size, simgrid::mc::smemory::AtomicKind kind,
                        simgrid::mc::smemory::AtomicOrder order);
};

#endif
