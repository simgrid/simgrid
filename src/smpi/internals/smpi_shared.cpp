/* Copyright (c) 2007-2026. The SimGrid Team. All rights reserved.          */

/* This program is free software; you can redistribute it and/or modify it
 * under the terms of the license (GNU LGPL) which comes with this package. */

/* Shared allocations are handled through shared memory segments.
 * Associated data and metadata are used as follows:
 *
 *                                                                    mmap #1
 *    `allocs' map                                                      ---- -.
 *    ----------      shared_data_t               shared_metadata_t   / |  |  |
 * .->| <name> | ---> -------------------- <--.   -----------------   | |  |  |
 * |  ----------      | fd of <name>     |    |   | size of mmap  | --| |  |  |
 * |                  | count (2)        |    |-- | data          |   \ |  |  |
 * `----------------- | <name>           |    |   -----------------     ----  |
 *                    --------------------    |   ^                           |
 *                                            |   |                           |
 *                                            |   |   `allocs_metadata' map   |
 *                                            |   |   ----------------------  |
 *                                            |   `-- | <addr of mmap #1>  |<-'
 *                                            |   .-- | <addr of mmap #2>  |<-.
 *                                            |   |   ----------------------  |
 *                                            |   |                           |
 *                                            |   |                           |
 *                                            |   |                           |
 *                                            |   |                   mmap #2 |
 *                                            |   v                     ---- -'
 *                                            |   shared_metadata_t   / |  |
 *                                            |   -----------------   | |  |
 *                                            |   | size of mmap  | --| |  |
 *                                            `-- | data          |   | |  |
 *                                                -----------------   | |  |
 *                                                                    \ |  |
 *                                                                      ----
 */
#include <algorithm>
#include <array>
#include <cstring>
#include <format>
#include <map>
#include <memory>

#include "private.hpp"
#include "simgrid/modelchecker.h"
#include "xbt/config.hpp"
#include "xbt/file.hpp"

#include <cerrno>

#include "smpi_utils.hpp"
#include "src/kernel/actor/ActorImpl.hpp"
#include "src/mc/smemory/MemoryAccessTrace.hpp"
#include <stdlib.h>
#include <sys/mman.h>
#include <sys/types.h>
#include <unistd.h>
#if SIMGRID_HAVE_SMEMORY
#include <malloc.h>
#endif
#ifndef MAP_ANONYMOUS
#define MAP_ANONYMOUS MAP_ANON
#endif

#ifndef MAP_POPULATE
#define MAP_POPULATE 0
#endif

XBT_LOG_NEW_DEFAULT_SUBCATEGORY(smpi_shared, smpi, "Logging specific to SMPI (shared memory macros)");

namespace {
/** Some location in the source code
 *
 *  This information is used by SMPI_SHARED_MALLOC to allocate  some shared memory for all simulated processes.
 */

class smpi_source_location : public std::string {
public:
  smpi_source_location() = default;
  smpi_source_location(const char* filename, int line) : std::string(std::format("{}:{}", std::string(filename), line))
  {
  }
};

struct shared_data_t {
  int fd    = -1;
  int count = 0;
};

std::unordered_map<smpi_source_location, shared_data_t, std::hash<std::string>> allocs;
using shared_data_key_type = decltype(allocs)::value_type;

struct shared_metadata_t {
  size_t size;
  size_t allocated_size;
  void *allocated_ptr;
  std::vector<std::pair<size_t, size_t>> private_blocks;
  shared_data_key_type* data;
};

std::map<const void*, shared_metadata_t> allocs_metadata;
std::map<std::string, void*, std::less<>> calls;

#if !(defined(__APPLE__) && defined(__MACH__))
int smpi_shared_malloc_bogusfile           = -1;
int smpi_shared_malloc_bogusfile_huge_page = -1;
unsigned long smpi_shared_malloc_blocksize = 1UL << 20;
#endif
} // namespace

void smpi_shared_destroy()
{
  allocs.clear();
  allocs_metadata.clear();
  calls.clear();
}

static void* shm_map(int fd, size_t size, shared_data_key_type* data)
{
  void* mem = smpi_temp_shm_mmap(fd, size);
  shared_metadata_t meta;
  meta.size = size;
  meta.data = data;
  meta.allocated_ptr   = mem;
  meta.allocated_size  = size;
  allocs_metadata[mem] = meta;
  XBT_DEBUG("MMAP %zu to %p", size, mem);
  return mem;
}

static void *smpi_shared_malloc_local(size_t size, const char *file, int line)
{
  void* mem;
  smpi_source_location loc(file, line);
  auto [data, inserted] = allocs.try_emplace(loc);
  if (inserted) {
    // The new element was inserted.
    int fd             = smpi_temp_shm_get();
    data->second.fd    = fd;
    data->second.count = 1;
    mem                = shm_map(fd, size, std::to_address(data));
  } else {
    mem = shm_map(data->second.fd, size, std::to_address(data));
    data->second.count++;
  }
  XBT_DEBUG("Shared malloc %zu in %p through %d (metadata at %p)", size, mem, data->second.fd, &*data);
  return mem;
}

// Align functions, from http://stackoverflow.com/questions/4840410/how-to-align-a-pointer-in-c
#define ALIGN_UP(n, align) (((int64_t)(n) + (int64_t)(align) - 1) & -(int64_t)(align))
#define ALIGN_DOWN(n, align) ((int64_t)(n) & -(int64_t)(align))

#if !(defined(__APPLE__) && defined(__MACH__))
const unsigned SMPI_PAGE_SIZE          = static_cast<unsigned int>(sysconf(_SC_PAGESIZE));
constexpr unsigned SMPI_HUGE_PAGE_SIZE = 1U << 21;
#endif

/* Similar to smpi_shared_malloc, but only sharing the blocks described by shared_block_offsets.
 * This array contains the offsets (in bytes) of the block to share.
 * Even indices are the start offsets (included), odd indices are the stop offsets (excluded).
 * For instance, if shared_block_offsets == {27, 42}, then the elements mem[27], mem[28], ..., mem[41] are shared.
 * The others are not.
 */

void* smpi_shared_malloc_partial(size_t size, const size_t* shared_block_offsets, int nb_shared_blocks)
{
  void* mem = nullptr;

#if defined(__APPLE__) && defined(__MACH__)
  xbt_die("smpi_shared_malloc_partial() is not implemented on MacOSX, and will probably never be. You should be using "
          "Linux if you need such advanced features, or your patch is welcome if you need it on MacOSX.\n "
          "The current implementation uses the fact that Linux is more permissive and allows to remap a segment as "
          "SHARED even if that segment was previously mapped as PRIVATE. It should be possible to fix it to "
          "never remap something that was previously mapped to make this code work on MacOSX too, but this code is "
          "already very tricky. I would say that life is too short to port this code to MacOSX. It will probably "
          "remain unchanged unless you provide a well tested patch yourself. I love to integrate well tested patches.");

#else               /* Linux ? */
  std::string huge_page_mount_point = simgrid::config::get_value<std::string>("smpi/shared-malloc-hugepage");
  bool use_huge_page                = not huge_page_mount_point.empty();
#ifndef MAP_HUGETLB /* If the system header don't define that mmap flag */
  xbt_assert(not use_huge_page,
             "Huge pages are not available on your system, you cannot use the smpi/shared-malloc-hugepage option.");
#endif
  smpi_shared_malloc_blocksize =
      static_cast<unsigned long>(simgrid::config::get_value<double>("smpi/shared-malloc-blocksize"));
  size_t allocated_size;
  if(use_huge_page) {
    xbt_assert(smpi_shared_malloc_blocksize == SMPI_HUGE_PAGE_SIZE,
               "the block size of shared malloc should be equal to the size of a huge page.");
    allocated_size = size + 2*smpi_shared_malloc_blocksize;
  }
  else {
    xbt_assert(smpi_shared_malloc_blocksize % SMPI_PAGE_SIZE == 0,
               "the block size of shared malloc should be a multiple of the page size.");
    allocated_size = size;
  }


  /* First reserve memory area */
  void* allocated_ptr = mmap(nullptr, allocated_size, PROT_READ | PROT_WRITE, MAP_ANONYMOUS | MAP_PRIVATE, -1, 0);

  xbt_assert(allocated_ptr != MAP_FAILED, "Failed to allocate %zuMiB of memory. Run \"sysctl vm.overcommit_memory=1\" as root "
                                "to allow big allocations.\n",
             size >> 20);
  if(use_huge_page)
    mem = (void*)ALIGN_UP(allocated_ptr, SMPI_HUGE_PAGE_SIZE);
  else
    mem = allocated_ptr;

  XBT_DEBUG("global shared allocation. Blocksize %lu", smpi_shared_malloc_blocksize);
  /* Create a fd to a new file on disk, make it smpi_shared_malloc_blocksize big, and unlink it.
   * It still exists in memory but not in the file system (thus it cannot be leaked). */
  /* Create bogus file if not done already
   * We need two different bogusfiles:
   *    smpi_shared_malloc_bogusfile_huge_page is used for calls to mmap *with* MAP_HUGETLB,
   *    smpi_shared_malloc_bogusfile is used for calls to mmap *without* MAP_HUGETLB.
   * We cannot use a same file for the two type of calls, since the first one needs to be
   * opened in a hugetlbfs mount point whereas the second needs to be a "classical" file. */
  if(use_huge_page && smpi_shared_malloc_bogusfile_huge_page == -1) {
    std::string huge_page_filename         = huge_page_mount_point + "/simgrid-shmalloc-XXXXXX";
    smpi_shared_malloc_bogusfile_huge_page = mkstemp((char*)huge_page_filename.c_str());
    XBT_DEBUG("bogusfile_huge_page: %s\n", huge_page_filename.c_str());
    unlink(huge_page_filename.c_str());
  }
  if(smpi_shared_malloc_bogusfile == -1) {
    char name[]                  = "/tmp/simgrid-shmalloc-XXXXXX";
    smpi_shared_malloc_bogusfile = mkstemp(name);
    XBT_DEBUG("bogusfile         : %s\n", name);
    unlink(name);
    xbt_assert(ftruncate(smpi_shared_malloc_bogusfile, smpi_shared_malloc_blocksize) == 0,
               "Could not write bogus file for shared malloc");
  }

  int mmap_base_flag = MAP_FIXED | MAP_SHARED | MAP_POPULATE;
  int mmap_flag = mmap_base_flag;
  int huge_fd = use_huge_page ? smpi_shared_malloc_bogusfile_huge_page : smpi_shared_malloc_bogusfile;
#ifdef MAP_HUGETLB
  if(use_huge_page)
    mmap_flag |= MAP_HUGETLB;
#endif

  XBT_DEBUG("global shared allocation, begin mmap");

  /* Map the bogus file in place of the anonymous memory */
  for(int i_block = 0; i_block < nb_shared_blocks; i_block ++) {
    XBT_DEBUG("\tglobal shared allocation, mmap block %d/%d", i_block+1, nb_shared_blocks);
    size_t start_offset = shared_block_offsets[2*i_block];
    size_t stop_offset = shared_block_offsets[2*i_block+1];
    xbt_assert(start_offset < stop_offset, "start_offset (%zu) should be lower than stop offset (%zu)", start_offset, stop_offset);
    xbt_assert(stop_offset <= size,         "stop_offset (%zu) should be lower than size (%zu)", stop_offset, size);
    if(i_block < nb_shared_blocks-1)
      xbt_assert(stop_offset < shared_block_offsets[2*i_block+2],
              "stop_offset (%zu) should be lower than its successor start offset (%zu)", stop_offset, shared_block_offsets[2*i_block+2]);
    size_t start_block_offset = ALIGN_UP(start_offset, smpi_shared_malloc_blocksize);
    size_t stop_block_offset = ALIGN_DOWN(stop_offset, smpi_shared_malloc_blocksize);
    for (size_t offset = start_block_offset; offset < stop_block_offset; offset += smpi_shared_malloc_blocksize) {
      XBT_DEBUG("\t\tglobal shared allocation, mmap block offset %zx", offset);
      void* pos       = static_cast<char*>(mem) + offset;
      const void* res = mmap(pos, smpi_shared_malloc_blocksize, PROT_READ | PROT_WRITE, mmap_flag, huge_fd, 0);
      xbt_assert(res == pos, "Could not map folded virtual memory (%s). Do you perhaps need to increase the "
                             "size of the mapped file using --cfg=smpi/shared-malloc-blocksize:newvalue (default 1048576) ? "
                             "You can also try using  the sysctl vm.max_map_count. "
                             "If you are using huge pages, check that you have at least one huge page (/proc/sys/vm/nr_hugepages) "
                             "and that the directory you are passing is mounted correctly (mount /path/to/huge -t hugetlbfs -o rw,mode=0777).",
                 strerror(errno));
    }
    size_t low_page_start_offset = ALIGN_UP(start_offset, SMPI_PAGE_SIZE);
    size_t low_page_stop_offset  = (int64_t)start_block_offset < ALIGN_DOWN(stop_offset, SMPI_PAGE_SIZE)
                                       ? start_block_offset
                                       : ALIGN_DOWN(stop_offset, SMPI_PAGE_SIZE);
    if(low_page_start_offset < low_page_stop_offset) {
      XBT_DEBUG("\t\tglobal shared allocation, mmap block start");
      void* pos       = static_cast<char*>(mem) + low_page_start_offset;
      const void* res = mmap(pos, low_page_stop_offset - low_page_start_offset, PROT_READ | PROT_WRITE,
                             mmap_base_flag, // not a full huge page
                             smpi_shared_malloc_bogusfile, 0);
      xbt_assert(res == pos,
                 "Could not map folded virtual memory (%s). Do you perhaps need to increase the "
                 "size of the mapped file using --cfg=smpi/shared-malloc-blocksize:newvalue (default 1048576) ? "
                 "You can also try using the sysctl vm.max_map_count.\n"
                 "Failing params: add:%p, len:%zu, prot:%d(=PROT_READ | PROT_WRITE), flags:%d, fd:%d, offset:0.\n"
                 "Failing because res:%p != pos:%p. Error: %s",
                 strerror(errno), pos, low_page_stop_offset - low_page_start_offset, PROT_READ | PROT_WRITE,
                 mmap_base_flag, smpi_shared_malloc_bogusfile, res, pos, strerror(errno));
    }
    if(low_page_stop_offset <= stop_block_offset) {
      XBT_DEBUG("\t\tglobal shared allocation, mmap block stop");
      size_t high_page_stop_offset = stop_offset == size ? size : ALIGN_DOWN(stop_offset, SMPI_PAGE_SIZE);
      if(high_page_stop_offset > stop_block_offset) {
        void* pos       = static_cast<char*>(mem) + stop_block_offset;
        const void* res = mmap(pos, high_page_stop_offset - stop_block_offset, PROT_READ | PROT_WRITE,
                               mmap_base_flag, // not a full huge page
                               smpi_shared_malloc_bogusfile, 0);
        xbt_assert(res == pos, "Could not map folded virtual memory (%s). Do you perhaps need to increase the "
                               "size of the mapped file using --cfg=smpi/shared-malloc-blocksize:newvalue (default 1048576) ?"
                               "You can also try using  the sysctl vm.max_map_count",
                   strerror(errno));
      }
    }
  }

  shared_metadata_t newmeta;
  //register metadata for memcpy avoidance
  auto* data             = new shared_data_key_type;
  data->second.fd = -1;
  data->second.count = 1;
  newmeta.size = size;
  newmeta.data = data;
  newmeta.allocated_ptr = allocated_ptr;
  newmeta.allocated_size = allocated_size;
  if(shared_block_offsets[0] > 0) {
    newmeta.private_blocks.emplace_back(0, shared_block_offsets[0]);
  }
  int i_block;
  for(i_block = 0; i_block < nb_shared_blocks-1; i_block ++) {
    newmeta.private_blocks.emplace_back(shared_block_offsets[2 * i_block + 1], shared_block_offsets[2 * i_block + 2]);
  }
  if(shared_block_offsets[2*i_block+1] < size) {
    newmeta.private_blocks.emplace_back(shared_block_offsets[2 * i_block + 1], size);
  }
  allocs_metadata[mem] = newmeta;

  XBT_DEBUG("global shared allocation, allocated_ptr %p - %p", allocated_ptr, (void*)(((uint64_t)allocated_ptr)+allocated_size));
  XBT_DEBUG("global shared allocation, returned_ptr  %p - %p", mem, (void*)(((uint64_t)mem)+size));
#endif /* Linux only */

  return mem;
}

/* For the data race detection of the model checker, as the allocation functions that smemory intercepts outside of
 * SMPI: a new block resets the shadow memory of its range (nothing done there before can race with what is done after),
 * and freeing a block writes it whole. The shared blocks are not recorded, as all ranks access them by design. */
static void record_allocation([[maybe_unused]] const void* ptr, [[maybe_unused]] size_t size)
{
#if SIMGRID_HAVE_SMEMORY
  auto* issuer = simgrid::kernel::actor::ActorImpl::self();
  if (MC_is_active() && ptr != nullptr && issuer != nullptr)
    issuer->record_allocation(reinterpret_cast<uintptr_t>(ptr), size);
#endif
}

/* Returns the size of the block if its free was recorded, or 0 otherwise. A recorded block must not be released right
 * away: a racy access done after its free would corrupt the heap, and crash the application before the race is
 * reported. */
static size_t record_free([[maybe_unused]] void* ptr)
{
#if SIMGRID_HAVE_SMEMORY
  auto* issuer = simgrid::kernel::actor::ActorImpl::self();
  if (MC_is_active() && ptr != nullptr && issuer != nullptr && not allocs_metadata.contains(ptr)) {
    const size_t size = malloc_usable_size(ptr);
    issuer->get_memory_trace()->create_free(reinterpret_cast<uintptr_t>(ptr), size);
    simgrid::mc::smemory::LiveBlocks::remove(reinterpret_cast<uintptr_t>(ptr));
    return size;
  }
#endif
  return 0;
}

void* smpi_shared_malloc_intercept(size_t size, const char* file, int line)
{
  if (smpi_cfg_auto_shared_malloc_thresh() == 0 || static_cast<double>(size) < smpi_cfg_auto_shared_malloc_thresh()) {
    void* ptr = xbt_malloc(size);
    record_allocation(ptr, size);
    if(not smpi_cfg_trace_call_use_absolute_path())
      simgrid::smpi::utils::account_malloc_size(size, simgrid::xbt::Path(file).get_base_name(), line, ptr);
    else
      simgrid::smpi::utils::account_malloc_size(size, file, line, ptr);
    return ptr;
  } else {
    simgrid::smpi::utils::account_shared_size(size);
    return smpi_shared_malloc(size, file, line);
  }
}

void* smpi_shared_calloc_intercept(size_t num_elm, size_t elem_size, const char* file, int line)
{
  size_t size = elem_size * num_elm;
  if (smpi_cfg_auto_shared_malloc_thresh() == 0 || static_cast<double>(size) < smpi_cfg_auto_shared_malloc_thresh()) {
    void* ptr = xbt_malloc0(size);
    record_allocation(ptr, size);
    if(not smpi_cfg_trace_call_use_absolute_path())
      simgrid::smpi::utils::account_malloc_size(size, simgrid::xbt::Path(file).get_base_name(), line, ptr);
    else
      simgrid::smpi::utils::account_malloc_size(size, file, line, ptr);
    return ptr;
  } else {
    simgrid::smpi::utils::account_shared_size(size);
    return memset(smpi_shared_malloc(size, file, line), 0, size);
  }
}

void* smpi_shared_realloc_intercept(void* data, size_t size, const char* file, int line)
{
  if (size == 0) {
    smpi_shared_free(data);
    return nullptr;
  }
  if (data == nullptr)
    return smpi_shared_malloc_intercept(size, file, line);

  auto meta = allocs_metadata.find(data);
  if (meta == allocs_metadata.end()) {
    XBT_DEBUG("Classical realloc(%p, %zu)", data, size);
    record_free(data); // The block may be moved: consider it freed
    const auto old_addr = reinterpret_cast<uintptr_t>(data);
    void* ptr           = xbt_realloc(data, size);
    record_allocation(ptr, size);
    simgrid::smpi::utils::account_realloc(reinterpret_cast<const void*>(old_addr), ptr, size);
    return ptr;
  }

  XBT_DEBUG("Shared realloc(%p, %zu) (old size: %zu)", data, size, meta->second.size);
  void* ptr = smpi_shared_malloc_intercept(size, file, line);
  if (ptr != data) {
    memcpy(ptr, data, std::min(size, meta->second.size));
    smpi_shared_free(data);
  }
  return ptr;
}

void* smpi_shared_malloc(size_t size, const char* file, int line)
{
  if (size > 0 && smpi_cfg_shared_malloc() == SharedMallocType::LOCAL) {
    return smpi_shared_malloc_local(size, file, line);
  } else if (smpi_cfg_shared_malloc() == SharedMallocType::GLOBAL) {
    int nb_shared_blocks = 1;
    const std::array<size_t, 2> shared_block_offsets = {{0, size}};
    return smpi_shared_malloc_partial(size, shared_block_offsets.data(), nb_shared_blocks);
  }
  XBT_DEBUG("Classic allocation of %zu bytes", size);
  return xbt_malloc(size);
}

int smpi_is_shared(const void* ptr, std::vector<std::pair<size_t, size_t>> &private_blocks, size_t *offset){
  private_blocks.clear(); // being paranoid
  if (allocs_metadata.empty())
    return 0;
  if (smpi_cfg_shared_malloc() == SharedMallocType::LOCAL || smpi_cfg_shared_malloc() == SharedMallocType::GLOBAL) {
    auto low = allocs_metadata.lower_bound(ptr);
    if (low != allocs_metadata.end() && low->first == ptr) {
      private_blocks = low->second.private_blocks;
      *offset = 0;
      return 1;
    }
    if (low == allocs_metadata.begin())
      return 0;
    low --;
    if (ptr < (char*)low->first + low->second.size) {
      xbt_assert(ptr > (char*)low->first, "Oops, there seems to be a bug in the shared memory metadata.");
      *offset = ((uint8_t*)ptr) - ((uint8_t*) low->first);
      private_blocks = low->second.private_blocks;
      return 1;
    }
    return 0;
  } else {
    return 0;
  }
}

std::vector<std::pair<size_t, size_t>> shift_and_frame_private_blocks(const std::vector<std::pair<size_t, size_t>>& vec,
                                                                      size_t offset, size_t buff_size)
{
  std::vector<std::pair<size_t, size_t>> result;
  for (auto const& [block_begin, block_end] : vec) {
    auto new_block = std::make_pair(std::clamp(block_begin - offset, (size_t)0, buff_size),
                                    std::clamp(block_end - offset, (size_t)0, buff_size));
    if (new_block.second > 0 && new_block.first < buff_size)
      result.push_back(new_block);
  }
  return result;
}

std::vector<std::pair<size_t, size_t>> merge_private_blocks(const std::vector<std::pair<size_t, size_t>>& src,
                                                            const std::vector<std::pair<size_t, size_t>>& dst)
{
  std::vector<std::pair<size_t, size_t>> result;
  unsigned i_src = 0;
  unsigned i_dst = 0;
  while(i_src < src.size() && i_dst < dst.size()) {
    std::pair<size_t, size_t> block;
    if(src[i_src].second <= dst[i_dst].first) {
        i_src++;
    }
    else if(dst[i_dst].second <= src[i_src].first) {
        i_dst++;
    }
    else { // src.second > dst.first && dst.second > src.first → the blocks are overlapping
      block = std::make_pair(std::max(src[i_src].first, dst[i_dst].first),
                             std::min(src[i_src].second, dst[i_dst].second));
      result.push_back(block);
      if(src[i_src].second < dst[i_dst].second)
          i_src ++;
      else
          i_dst ++;
    }
  }
  return result;
}

void smpi_shared_free(void *ptr)
{
  const size_t recorded_size = record_free(ptr);
  if (simgrid::smpi::utils::account_free(ptr))
    return;
  if (recorded_size > 0) {
    simgrid::smpi::utils::keep_freed_buffer(ptr, recorded_size);
    return;
  }
  if (smpi_cfg_shared_malloc() == SharedMallocType::LOCAL) {
    auto meta = allocs_metadata.find(ptr);
    if (meta == allocs_metadata.end()) {
      xbt_free(ptr);
      return;
    }
    shared_data_t* data = &meta->second.data->second;
    if (munmap(meta->second.allocated_ptr, meta->second.allocated_size) < 0) {
      XBT_WARN("Unmapping of fd %d failed: %s", data->fd, strerror(errno));
    }
    data->count--;
    if (data->count <= 0) {
      close(data->fd);
      allocs.erase(allocs.find(meta->second.data->first));
      allocs_metadata.erase(meta);
      XBT_DEBUG("Shared free - Local - with removal - of %p", ptr);
    } else {
      XBT_DEBUG("Shared free - Local - no removal - of %p, count = %d", ptr, data->count);
    }

  } else if (smpi_cfg_shared_malloc() == SharedMallocType::GLOBAL) {
    auto meta = allocs_metadata.find(ptr);
    if (meta != allocs_metadata.end()){
      meta->second.data->second.count--;
      XBT_DEBUG("Shared free - Global - of %p", ptr);
      munmap(ptr, meta->second.size);
      if(meta->second.data->second.count==0){
        delete meta->second.data;
        allocs_metadata.erase(meta);
      }
    }else{
      xbt_free(ptr);
      return;
    }

  } else {
    XBT_DEBUG("Classic deallocation of %p", ptr);
    xbt_free(ptr);
  }
}

int smpi_shared_known_call(const char* func, const char* input)
{
  std::string loc = std::string(func) + ":" + input;
  return calls.contains(loc);
}

void* smpi_shared_get_call(const char* func, const char* input) {
  std::string loc = std::string(func) + ":" + input;

  return calls.at(loc);
}

void* smpi_shared_set_call(const char* func, const char* input, void* data) {
  std::string loc = std::string(func) + ":" + input;
  calls[loc]      = data;
  return data;
}
