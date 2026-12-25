/* Copyright (c) 2016-2025. The SimGrid Team. All rights reserved.          */

/* This program is free software; you can redistribute it and/or modify it
 * under the terms of the license (GNU LGPL) which comes with this package. */

#include "smpi_utils.hpp"

#include "private.hpp"
#include "smpi_config.hpp"
#include "smpi_datatype.hpp"
#include "src/kernel/xml/platf.hpp"
#include "xbt/ex.h"
#include "xbt/file.hpp"
#include "xbt/log.h"
#include "xbt/parse_units.hpp"
#include "xbt/str.h"
#include "xbt/sysdep.h"
#include <algorithm>
#include <boost/tokenizer.hpp>
#include <deque>
#include <format>
#include <map>
#include <memory>

XBT_LOG_NEW_DEFAULT_SUBCATEGORY(smpi_utils, smpi, "Logging specific to SMPI (utils)");

namespace {

double total_benched_time=0;
unsigned long total_malloc_size=0;
unsigned long total_shared_size=0;
unsigned int total_shared_calls=0;
struct alloc_metadata_t {
  size_t size          = 0;
  unsigned int numcall = 0;
  int line             = 0;
  std::string file;
};

struct current_buffer_metadata_t {
  alloc_metadata_t alloc;
  std::string name;
};

alloc_metadata_t max_malloc;
simgrid::smpi::F2C* current_handle = nullptr;
current_buffer_metadata_t current_buffer1;
current_buffer_metadata_t current_buffer2;

std::unordered_map<const void*, alloc_metadata_t> allocs;

// In pedantic mode, the blocks freed by the application are kept for a while, so that their address is not reused and
// giving them to MPI is detected. The model checker keeps them too, for the detection of the data races.
struct freed_buffer_t {
  std::unique_ptr<void, decltype(&xbt_free_f)> ptr;
  size_t size;
};
constexpr size_t max_freed_count = 1000;
constexpr size_t max_freed_size  = 10'000'000; // in bytes
std::deque<freed_buffer_t> freed_buffers;
size_t freed_size = 0;

struct collective_call_t {
  std::string name;
  int arrived = 0;
  std::vector<std::vector<size_t>> sends; // bytes sent by each rank to each rank, empty until known
  std::vector<std::vector<size_t>> recvs; // bytes received by each rank from each rank, empty until known
};
// Collective calls not yet entered by all ranks, per communicator id and call index
std::unordered_map<int, std::map<unsigned int, collective_call_t, std::less<>>> collective_calls;

} // namespace

namespace simgrid::smpi::utils {

void add_benched_time(double time){
  total_benched_time += time;
}

void account_malloc_size(size_t size, std::string_view file, int line, const void* ptr)
{
  if (smpi_cfg_display_alloc() || _smpi_cfg_pedantic) {
    alloc_metadata_t metadata;
    metadata.size = size;
    metadata.line = line;
    metadata.numcall = 1;
    metadata.file    = file;
    allocs.try_emplace(ptr, metadata);

    total_malloc_size += size;
    if(size > max_malloc.size){
      max_malloc.size = size;
      max_malloc.line = line;
      max_malloc.numcall = 1;
      max_malloc.file    = file;
    } else if (size == max_malloc.size && max_malloc.line == line && max_malloc.file == file) {
      max_malloc.numcall++;
    }
  }
}

void account_shared_size(size_t size){
  if (smpi_cfg_display_alloc()) {
    total_shared_size += size;
    total_shared_calls++;
  }
}

void print_time_analysis(double global_time){
  if (simgrid::config::get_value<bool>("smpi/display-timing")) {
    XBT_INFO("Simulated time: %g seconds. \n\n"
             "The simulation took %g seconds (after parsing and platform setup)\n"
             "%g seconds were actual computation of the application",
             simgrid_get_clock(), global_time, total_benched_time);
    if (total_benched_time/global_time>=0.75)
      XBT_INFO("More than 75%% of the time was spent inside the application code.\n"
    "You may want to use sampling functions or trace replay to reduce this.");
  }
}

static void print_leaked_handles()
{
  // Put the leaked non-default handles in a vector to sort them by id
  std::vector<std::pair<unsigned int, smpi::F2C*>> handles;
  if (simgrid::smpi::F2C::lookup() != nullptr)
    std::copy_if(simgrid::smpi::F2C::lookup()->begin(), simgrid::smpi::F2C::lookup()->end(),
                 std::back_inserter(handles),
                 [](auto const& entry) { return entry.first >= simgrid::smpi::F2C::get_num_default_handles(); });
  if (handles.empty())
    return;

  auto max            = static_cast<unsigned long>(simgrid::config::get_value<int>("smpi/list-leaks"));
  std::string message = "Probable memory leaks in your code: SMPI detected %zu unfreed MPI handles:";
  if (max == 0)
    message += "\nHINT: Display types and addresses (n max) with --cfg=smpi/list-leaks:n.\n"
               "Running smpirun with -wrapper \"valgrind --leak-check=full\" can provide more information";
  XBT_INFO(message.c_str(), handles.size());
  if (max == 0)
    return;

  // we cannot trust F2C::lookup()->size() > F2C::get_num_default_handles() because some default handles are already
  // freed at this point
  bool display_advice = false;
  std::map<std::string, int, std::less<>> count;
  for (const auto& [_, elem] : handles) {
    std::string key = elem->name();
    if ((not xbt_log_no_loc) && (not elem->call_location().empty()))
      key += " at " + elem->call_location();
    else
      display_advice = true;
    auto& result = count.try_emplace(key, 0).first->second;
    result++;
  }
  if (display_advice)
    XBT_WARN("To get more information (location of allocations), compile your code with -trace-call-location flag of "
             "smpicc/f90");
  unsigned int i = 0;
  for (const auto& [key, value] : count) {
    if (value == 1)
      XBT_INFO("leaked handle of type %s", key.c_str());
    else
      XBT_INFO("%d leaked handles of type %s", value, key.c_str());
    i++;
    if (i == max)
      break;
  }
  if (max < count.size())
    XBT_INFO("(%lu more handle leaks hidden as you wanted to see only %lu of them)", count.size() - max, max);
}

static void print_leaked_buffers()
{
  if (allocs.empty())
    return;

  auto max            = static_cast<unsigned long>(simgrid::config::get_value<int>("smpi/list-leaks"));
  std::string message = "Probable memory leaks in your code: SMPI detected %zu unfreed buffers:";
  if (max == 0)
    message += "display types and addresses (n max) with --cfg=smpi/list-leaks:n.\nRunning smpirun with -wrapper "
               "\"valgrind --leak-check=full\" can provide more information";
  XBT_INFO(message.c_str(), allocs.size());

  if (max == 0)
    return;

  // gather by allocation origin (only one group reported in case of no-loc or if trace-call-location is not used)
  struct buff_leak {
    int count;
    size_t total_size;
    size_t min_size;
    size_t max_size;
  };
  std::map<std::string, struct buff_leak, std::less<>> leaks_aggreg;
  for (const auto& [_, elem] : allocs) {
    std::string key = "leaked allocations";
    if (not xbt_log_no_loc)
      key = std::format("{}:{}: {}", elem.file, elem.line, key);
    auto& result = leaks_aggreg.try_emplace(key, buff_leak{0, 0, elem.size, elem.size}).first->second;
    result.count++;
    result.total_size += elem.size;
    if (elem.size > result.max_size)
      result.max_size = elem.size;
    else if (elem.size < result.min_size)
      result.min_size = elem.size;
  }
  // now we can order by total size.
  std::vector<std::pair<std::string, buff_leak>> leaks(leaks_aggreg.begin(), leaks_aggreg.end());
  std::ranges::sort(leaks,
            [](auto const& a, auto const& b) { return a.second.total_size > b.second.total_size; });

  unsigned int i = 0;
  for (const auto& [key, value] : leaks) {
    if (value.min_size == value.max_size)
      XBT_INFO("%s of total size %zu, called %d times, each with size %zu", key.c_str(), value.total_size, value.count,
               value.min_size);
    else
      XBT_INFO("%s of total size %zu, called %d times, with minimum size %zu and maximum size %zu", key.c_str(),
               value.total_size, value.count, value.min_size, value.max_size);
    i++;
    if (i == max)
      break;
  }
  if (max < leaks_aggreg.size())
    XBT_INFO("(more buffer leaks hidden as you wanted to see only %lu of them)", max);
}

void print_memory_analysis()
{
  if (smpi_cfg_display_alloc()) {
    print_leaked_handles();
    print_leaked_buffers();

    if(total_malloc_size != 0)
      XBT_INFO("Memory Usage: Simulated application allocated %lu bytes during its lifetime through malloc/calloc calls.\n"
             "Largest allocation at once from a single process was %zu bytes, at %s:%d. It was called %u times during the whole simulation.\n"
             "If this is too much, consider sharing allocations for computation buffers.\n"
             "This can be done automatically by setting --cfg=smpi/auto-shared-malloc-thresh to the minimum size wanted size (this can alter execution if data content is necessary)\n",
             total_malloc_size, max_malloc.size, simgrid::xbt::Path(max_malloc.file).get_base_name().c_str(), max_malloc.line, max_malloc.numcall
      );
    else
      XBT_INFO(
          "Allocations analysis asked, but 0 bytes were allocated through malloc/calloc calls intercepted by SMPI.\n"
          "The code may not use malloc() to allocate memory, or it was built with SMPI_NO_OVERRIDE_MALLOC");
    if(total_shared_size != 0)
      XBT_INFO("%lu bytes were automatically shared between processes, in %u calls\n", total_shared_size, total_shared_calls);
  }
}

void set_current_handle(F2C* handle){
  current_handle=handle;
}

void print_current_handle(){
  if(current_handle){
    if(current_handle->call_location().empty())
      XBT_INFO("To get handle location information, pass -trace-call-location flag to smpicc/f90 as well");
    else
      XBT_INFO("Handle %s was allocated by a call at %s", current_handle->name().c_str(),
               (char*)(current_handle->call_location().c_str()));
  }
}

void set_current_buffer(int i, const char* name, const void* buf){
  //clear previous one
  if(i==1){
    if(not current_buffer1.name.empty()){
      current_buffer1.name="";
    }
    if(not current_buffer2.name.empty()){
      current_buffer2.name="";
    }
  }
  auto meta = allocs.find(buf);
  if (meta == allocs.end()) {
    XBT_DEBUG("Buffer %p was not allocated with malloc/calloc", buf);
    return;
  }
  if(i==1){
    current_buffer1.alloc = meta->second;
    current_buffer1.name = name;
  }else{
    current_buffer2.alloc=meta->second;
    current_buffer2.name=name;
  }
}

void print_buffer_info()
{
  if (not current_buffer1.name.empty())
    XBT_INFO("Buffer %s was allocated from %s line %d, with size %zu", current_buffer1.name.c_str(),
             current_buffer1.alloc.file.c_str(), current_buffer1.alloc.line, current_buffer1.alloc.size);
  if (not current_buffer2.name.empty())
    XBT_INFO("Buffer %s was allocated from %s line %d, with size %zu", current_buffer2.name.c_str(),
             current_buffer2.alloc.file.c_str(), current_buffer2.alloc.line, current_buffer2.alloc.size);
}

size_t get_buffer_size(const void* buf){
  auto meta = allocs.find(buf);
  if (meta == allocs.end()) {
    //we don't know this buffer (on stack or feature disabled), assume it's fine.
    return  std::numeric_limits<std::size_t>::max();
  }
  return meta->second.size;
}

bool account_free(void* ptr)
{
  auto meta = allocs.find(ptr);
  if (meta == allocs.end()) {
    xbt_assert(not is_freed_buffer(ptr), "free(): %p was already freed.", ptr);
    return false;
  }
  const size_t size = meta->second.size;
  allocs.erase(meta);
  if (not _smpi_cfg_pedantic)
    return false;

  keep_freed_buffer(ptr, size);
  return true;
}

void keep_freed_buffer(void* ptr, size_t size)
{
  freed_buffers.push_back({{ptr, &xbt_free_f}, size});
  freed_size += size;
  while (freed_size > max_freed_size || freed_buffers.size() > max_freed_count) {
    freed_size -= freed_buffers.front().size;
    freed_buffers.pop_front();
  }
}

void account_realloc(const void* old_ptr, const void* new_ptr, size_t size)
{
  auto node = allocs.extract(old_ptr);
  if (node.empty())
    return;
  node.key()         = new_ptr;
  node.mapped().size = size;
  allocs.insert(std::move(node));
}

bool is_freed_buffer(const void* ptr)
{
  return std::ranges::any_of(freed_buffers, [addr = static_cast<const char*>(ptr)](auto const& buffer) {
    const auto* start = static_cast<const char*>(buffer.ptr.get());
    return start <= addr && addr < start + buffer.size;
  });
}

int check_collectives_ordering(MPI_Comm comm, const std::string& call, std::vector<size_t> sends,
                               std::vector<size_t> recvs)
{
  unsigned int count = comm->get_collectives_count();
  comm->increment_collectives_count();
  auto& calls             = collective_calls[comm->id()];
  auto [entry, inserted]  = calls.try_emplace(count);
  collective_call_t& coll = entry->second;
  if (inserted)
    coll.name = call;
  int size = comm->size();
  int rank = comm->rank();
  int ret  = MPI_SUCCESS;

  if (coll.name != call) {
    XBT_WARN(
        "%s: rank %d calls %s where other ranks called %s.\n"
        "  All ranks of a communicator must call the same collectives in the same order, with the same root and\n"
        "  operation. Otherwise, the application deadlocks or mixes the data of unrelated operations. If you want\n"
        "  to restrict a collective to some ranks, you need to create a communicator of those ranks.",
        call.c_str(), rank, call.c_str(), coll.name.c_str());
    ret = MPI_ERR_OTHER;
  } else if (not sends.empty()) {
    coll.sends.resize(size);
    coll.recvs.resize(size);
    const char* explanation =
        "  In a collective, the data that a rank sends to another must have the size of what the other receives.\n"
        "  Otherwise, the received data is truncated or incomplete. Check the counts and datatypes given on both\n"
        "  ranks (in v-collectives, the entry of the other rank in the counts array). ";
    // The block exchanged with oneself is checked locally, and peers that did not arrive yet will check against us
    for (int peer = 0; peer < size && ret == MPI_SUCCESS; peer++) {
      if (peer == rank || coll.sends[peer].empty())
        continue;
      if (sends[peer] != coll.recvs[peer][rank]) {
        XBT_WARN("%s: rank %d sends %zu bytes to rank %d, which expects %zu bytes.\n%s", call.c_str(), rank,
                 sends[peer], peer, coll.recvs[peer][rank], explanation);
        ret = MPI_ERR_OTHER;
      } else if (recvs[peer] != coll.sends[peer][rank]) {
        XBT_WARN("%s: rank %d expects %zu bytes from rank %d, which sends %zu bytes.\n%s", call.c_str(), rank,
                 recvs[peer], peer, coll.sends[peer][rank], explanation);
        ret = MPI_ERR_OTHER;
      }
    }
    coll.sends[rank] = std::move(sends);
    coll.recvs[rank] = std::move(recvs);
  }
  if (++coll.arrived == size)
    calls.erase(entry);
  return ret;
}

std::pair<int, int> overlapping_blocks(int n, const int* counts, const int* displs, MPI_Datatype datatype)
{
  if (datatype->size() != static_cast<size_t>(datatype->get_extent()))
    return {-1, -1};
  std::vector<int> order;
  for (int i = 0; i < n; i++)
    if (counts[i] > 0)
      order.push_back(i);
  std::ranges::sort(order, [displs](int a, int b) { return displs[a] < displs[b]; });
  int farthest = -1; // block reaching the farthest among the previous ones
  for (int i : order) {
    if (farthest != -1 && displs[i] < displs[farthest] + counts[farthest])
      return {farthest, i};
    if (farthest == -1 || displs[i] + counts[i] > displs[farthest] + counts[farthest])
      farthest = i;
  }
  return {-1, -1};
}

std::vector<size_t> bytes_with(int n, int peer, size_t bytes)
{
  std::vector<size_t> res(n);
  res[peer] = bytes;
  return res;
}

std::vector<size_t> bytes_with_each(int n, const int* counts, MPI_Datatype datatype)
{
  std::vector<size_t> res(n);
  for (int i = 0; i < n; i++)
    res[i] = static_cast<size_t>(counts[i]) * datatype->size();
  return res;
}
} // namespace simgrid::smpi::utils
