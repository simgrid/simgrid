/* Copyright (c) 2026. The SimGrid Team. All rights reserved.          */

/* This program is free software; you can redistribute it and/or modify it
 * under the terms of the license (GNU LGPL) which comes with this package. */

#ifndef SIMGRID_MC_SMEMORY_MEMORYACCESSTRACKER_HPP
#define SIMGRID_MC_SMEMORY_MEMORYACCESSTRACKER_HPP

#include "src/mc/api/static_config.hpp"
#include "src/mc/remote/Channel.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <tuple>
#include <unordered_map>
#include <utility>
#include <vector>

/* This structure keeps track the read and write accesses to the memory during execution of a given transition, to
 * detect race conditions in SlabTrackState (see this file for an overview). We need to list all memory areas that were
 * written to during this transition, and the ones that were read from. If a memory address was both read and written,
 * only the write needs to be reported.
 *
 * It uses a `struct Page` per page of memory (actually, per chunk of 4kb regardless of the page size). That
 * substructure has two bitfields each with one bit per byte in the page. The first bitfield is used to mark whether the
 * byte was read during this transition while the other bitfield marks whether it was writen. The data structure is
 * optimized both in time and space, as a transition may touch megabytes or even gigabytes of data.
 *
 * To further optimize, one can change the constexpr `granularity` parameter in smemory_config. When its value is 4, we
 * use one bit per set of 4 bytes in memory (these 4 bytes are said to form a bucket), reducing the amount of memory by
 * a factor of 4, but possibly creating false shared accesses in memory. 1, 2, 4, 8, 16 are possible granularity values.
 *
 * This structure comes with a two-level online iterator. The outer iterator traverses the memory pages touched during
 * the transition. The inner iterator yields `PageInterval`s on the fly, merging contiguous bits together into a single
 * interval (unless static_config::coalescing is false) without heap allocations. This hierarchical design enables O(1)
 * FastPaths in the SlabTrackState.
 */

namespace simgrid::mc::smemory {

// Free only names the writes done by a free() in the race reports: the observation and the shadow see a write
XBT_DECLARE_ENUM_CLASS(MemOpType, Read, Write, Free);

class MemoryAccessTrace {
private:
  // __builtin_ctzll: long long log2 (number of trailing 0-bits in x) uintptr_t is a long long
  static constexpr uintptr_t page_shift_ = __builtin_ctzll(static_config::page_size);
  static constexpr uintptr_t page_mask_  = static_config::page_size - 1;

  constexpr static uintptr_t bucket_shift_     = __builtin_ctzll(static_config::granularity);
  constexpr static uintptr_t word_shift_       = bucket_shift_ + 6;
  constexpr static uintptr_t buckets_per_page_ = static_config::page_size >> bucket_shift_;
  constexpr static uintptr_t words_per_page_   = buckets_per_page_ / 64;

  static_assert(buckets_per_page_ % 64 == 0,
                "4096/granularity must be multiple of 64 (because words of the bitfield are uint64_t)");

  struct Page {
    std::array<uint64_t, words_per_page_> read_bits{};
    std::array<uint64_t, words_per_page_> write_bits{};
  };
  /* The touched pages, by page index, in the order of their first access. A vector keeps its capacity when cleared, so
   * the pages are not reallocated at each transition, and it is iterated and serialized contiguously. */
  std::vector<std::pair<uintptr_t, Page>> pages_;
  std::unordered_map<uintptr_t, unsigned> page_positions_; // Position of each page index in pages_
  /* A small cache of the positions of the pages touched by create_memory_access(), indexed by the low bits of the page
   * index: the successive accesses mostly hit a few pages (the stack, the objects at hand), and each hit saves a hash
   * lookup. An entry is valid if it designates a page of that index, so it survives copies, moves and growth, and an
   * entry left by a previous transition is simply missed. */
  static constexpr unsigned page_cache_size_ = 8;
  std::array<unsigned, page_cache_size_> page_cache_{};
  // The memory blocks allocated during the transition (start address and size). Nothing done to these addresses before
  // the allocation can race with what is done after.
  std::vector<std::pair<uintptr_t, size_t>> allocations_;
  // The memory blocks freed during the transition (start address and size). Freeing a block writes all of it.
  std::vector<std::pair<uintptr_t, size_t>> frees_;

  bool was_marked(uintptr_t where, MemOpType type) const;

public:
  /* Main input methods, used by the observation */
  void create_memory_access(MemOpType type, uintptr_t where, size_t size); // size in bytes
  void create_allocation(uintptr_t where, size_t size) { allocations_.emplace_back(where, size); }
  void create_free(uintptr_t where, size_t size)
  {
    create_memory_access(MemOpType::Write, where, size);
    frees_.emplace_back(where, size);
  }

  const std::vector<std::pair<uintptr_t, size_t>>& get_allocations() const { return allocations_; }
  const std::vector<std::pair<uintptr_t, size_t>>& get_frees() const { return frees_; }

  bool was_written(uintptr_t where) const { return was_marked(where, MemOpType::Write); }
  bool was_read(uintptr_t where) const
  {
    return (not was_marked(where, MemOpType::Write)) && was_marked(where, MemOpType::Read);
  }
  constexpr static size_t get_bucket_size() { return static_config::granularity; }
  constexpr static bool is_coalescing() { return static_config::coalescing; }

  // ============================================================
  //                    Serialization
  // ============================================================
  void serialize(Channel& chan) const;
  void deserialize(Channel& chan);

  // ============================================================
  //                 Two-level Online Iterator
  // ============================================================
  // Lightweight interval yielded by the inner iterator
  struct PageInterval {
    uint16_t start_offset;
    uint16_t end_offset;
    MemOpType type;
  };

  // Inner Iterator: parses bits of a page on the fly
  class AccessIterator {
  private:
    const Page* page_              = nullptr;
    uintptr_t bucket_pos_          = 0;
    PageInterval current_interval_ = {};
    bool is_end_                   = true;

    void advance();

  public:
    using value_type        = PageInterval;
    using reference         = const PageInterval&;
    using pointer           = const PageInterval*;
    using difference_type   = std::ptrdiff_t;
    using iterator_category = std::forward_iterator_tag;

    AccessIterator() = default;
    AccessIterator(const Page* page, bool is_end) : page_(page), is_end_(is_end)
    {
      if (not is_end)
        advance();
    }

    reference operator*() const { return current_interval_; }
    pointer operator->() const { return &current_interval_; }
    AccessIterator& operator++()
    {
      advance();
      return *this;
    }
    bool operator==(const AccessIterator& other) const
    {
      if (is_end_ && other.is_end_)
        return true;
      return is_end_ == other.is_end_ && page_ == other.page_ && bucket_pos_ == other.bucket_pos_;
    }
  };

  // View over a page, yielded by the outer iterator
  struct PageAccessView {
    uintptr_t page_base_addr;
    const Page* page_ptr;
    AccessIterator begin_it;
    AccessIterator end_it;

    AccessIterator begin() const { return begin_it; }
    AccessIterator end() const { return end_it; }
  };

  // Outer Iterator: iterates over touched pages
  class PageIterator {
  private:
    using OuterIt = typename std::vector<std::pair<uintptr_t, Page>>::const_iterator;
    OuterIt current_page_it_;
    OuterIt end_page_it_;
    mutable std::optional<PageAccessView> current_view_;

    void compute_current_view() const;

  public:
    using value_type        = PageAccessView;
    using reference         = const PageAccessView&;
    using pointer           = const PageAccessView*;
    using difference_type   = std::ptrdiff_t;
    using iterator_category = std::forward_iterator_tag;

    PageIterator(OuterIt it, OuterIt end_it) : current_page_it_(it), end_page_it_(end_it) {}

    reference operator*() const
    {
      compute_current_view();
      return *current_view_;
    }
    pointer operator->() const
    {
      compute_current_view();
      return &*current_view_;
    }

    PageIterator& operator++()
    {
      current_view_.reset();
      ++current_page_it_;
      return *this;
    }

    bool operator==(const PageIterator& other) const { return current_page_it_ == other.current_page_it_; }
  };

  PageIterator begin() const { return PageIterator(pages_.begin(), pages_.end()); }
  PageIterator end() const { return PageIterator(pages_.end(), pages_.end()); }
  bool empty() const { return pages_.empty() && allocations_.empty(); }
  void clear()
  {
    pages_.clear();
    page_positions_.clear();
    allocations_.clear();
    frees_.clear();
  }
};

/** Where an atomic operation of the application takes place, independently of the memory layout of the process.
 *
 * The layout differs between the processes of the application, as SimGrid does not do the same work in them (e.g., it
 * does not serialize the transitions that it replays), but the transitions of an execution may come from several
 * processes. So a location in a block allocated by the application (a heap block, or the stack of an actor) is given by
 * the actor that allocated the block, the rank of that allocation among those of the actor (starting from 1, stacks
 * included), and the offset in the block. It is the same in every process that replays the same transitions, as long as
 * the application is deterministic. Any other location (global variables, memory mapped by the application) is given by
 * its address, which is the same in every process as the address space is not randomized. */
struct Location {
  long actor          = 0;
  unsigned long block = 0; // 0 for a raw address in offset
  uintptr_t offset    = 0;

  bool operator==(const Location&) const = default;
  std::string to_string() const;
};

/** The number of simcalls issued so far by the actors: the thread-local storage of the application may have changed
 * since the previous one, if it loaded or unloaded a module */
XBT_PUBLIC extern unsigned long transition_count;

/** The blocks of the application that are alive in this process, to compute the Location of its atomic operations */
class LiveBlocks {
public:
  static void add(uintptr_t start, size_t size, long actor, unsigned long block);
  /** Returns whether start was the start of a live block */
  static bool remove(uintptr_t start);
  static bool contains(uintptr_t start);
  static Location locate(uintptr_t address);
};

} // namespace simgrid::mc::smemory
#endif