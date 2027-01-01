/* Copyright (c) 2027. The SimGrid Team. All rights reserved.               */

/* This program is free software; you can redistribute it and/or modify it
 * under the terms of the license (GNU LGPL) which comes with this package. */

/* Restoring a clone of the application in place (model-check/restart-clones)
 *
 * Without this, each exploration from the initial state costs a process: the checker asks the application factory to
 * fork a clone, replays the trace in it, and kills it. The fork, the copy-on-write faults of the trace and the teardown
 * of the address space at exit cost more than the trace itself on small applications. The same clone can instead go
 * back to the state where it was forked, as the persistent mode of fuzzers (AFL++, Nyx) does.
 *
 * The snapshot. The clone saves its memory in the child branch of AppSide::handle_fork(), once it has sent FORK_REPLY:
 * its message loop waits for the next message, as in the factory. It records its mappings (/proc/self/maps), the end
 * of its heap, its file descriptors and its signal handlers, and copies the pages of its writable mappings that are
 * present (/proc/self/pagemap): about a hundred pages for a small application, the others being untouched since the
 * exec. Neither the stack of maestro (on which the restore runs, and which must not change under its feet) nor the
 * special mappings of the kernel are saved. Everything lives in an anonymous mapping of its own, reserved large and
 * backed as it fills, and the copies use neither the heap nor the stdio buffers: they are part of what is saved.
 *
 * The restart. When the exploration restarts from the root, the checker sends RESTART to the current clone instead of
 * killing it. The clone checks that nothing escaped the snapshot: the saved mappings are all there, unchanged, the
 * new ones are private anonymous memory (which the restored memory cannot refer to), the file descriptors are the
 * same, and there is no child process. If so, it copies the saved pages back, zeroes the pages that became present
 * since (the libc expects fresh memory to be zero, as do the variables in .bss), unmaps the new anonymous memory (such
 * as the stacks of the actors created by the trace), shrinks the heap back to its saved end (the restored malloc()
 * ignores what lies beyond), restores its signal handlers and rearms the transition watchdog. It then answers, back in
 * the message loop where it was forked, and the checker replays the next trace in it. Otherwise, it answers that it
 * refuses, and finalizes as asked by the checker (with the post-mortem analysis of SMPI if the clone ended a trace):
 * the checker forks a new clone, as without this option. The stdio buffers are flushed before the snapshot and before
 * the restore, so that no output is lost or printed twice. SMPI applications take no snapshot, as they need their
 * post-mortem analysis at the end of each trace, and the checker stops asking for snapshots when most restarts fail.
 *
 * Limits. What the memory does not hold cannot be restored: the state of the kernel (files, sockets, timers, child
 * processes) and of the other processes. The checks catch the common cases (a new descriptor or mapping), not all of
 * them (a descriptor closed and reopened on another file, a file written or removed): an application whose traces
 * change such state cannot use this option. Each restore copies all the saved pages back, not only the ones that the
 * trace wrote: for larger applications, the soft-dirty bits or userfaultfd in write-protect mode could restrict it
 * to the dirty pages. */

#include "src/mc/remote/CloneSnapshot.hpp"
#include "xbt/asserts.h"
#include "xbt/log.h"

#ifdef __linux__
#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <malloc.h>
#include <signal.h>
#include <sys/mman.h>
#include <sys/syscall.h>
#include <unistd.h>
#endif

XBT_LOG_NEW_DEFAULT_SUBCATEGORY(mc_snapshot, mc, "Restoring the clones of the application in place");

namespace simgrid::mc {

#ifdef __linux__
namespace {
constexpr size_t page_size     = 4096;
constexpr size_t arena_size    = 256UL << 20; // Reserved, only the pages used are backed
constexpr size_t maps_text_max = 1UL << 20;
constexpr size_t max_mappings  = 4096;
constexpr size_t max_regions   = 512;
constexpr size_t max_fds       = 1024;
constexpr size_t pagemap_chunk = 4096; // Entries of /proc/self/pagemap read at once

struct Mapping {
  uintptr_t start;
  uintptr_t end;
  char perms[4];
  bool anonymous; // Neither a file nor a special mapping: if new, the restored memory cannot refer to it
  bool special;   // Of the kernel ([vdso], [vvar], [vsyscall]) or the stack of the main thread: never saved
};
struct Range {
  uintptr_t start;
  uintptr_t end;
};
struct Region { // A writable mapping, saved and restored
  uintptr_t start;
  uintptr_t end;
  size_t first_page; // Index of its first saved page in the arrays of the arena
  size_t page_count; // Number of its saved (present) pages
};

/* Everything lives in one anonymous mapping, outside of the heap: the header, then the arrays, then the saved pages */
struct Arena {
  char maps_text[maps_text_max];       // The text of /proc/self/maps, read without the libc buffers
  char saved_maps_text[maps_text_max]; // That text at the snapshot: when unchanged, the mappings need no parsing
  long saved_maps_len;
  Mapping mappings[max_mappings];
  size_t mapping_count;
  Region regions[max_regions];
  size_t region_count;
  int fds[max_fds];
  size_t fd_count;
  uintptr_t brk;
  Range unmapped[max_mappings]; // The anonymous memory mapped since the snapshot, found by can_restore()
  size_t unmapped_count;
  struct sigaction actions[NSIG];
  size_t page_count;
  size_t page_capacity;
  uint64_t pagemap_buffer[pagemap_chunk];
  uintptr_t* page_addresses; // Address of each saved page
  char* page_data;           // Content of each saved page
};
Arena* arena = nullptr;

/* Reads /proc/self/maps into the arena. Returns its length, or -1. */
long read_maps_text()
{
  int fd = open("/proc/self/maps", O_RDONLY | O_CLOEXEC);
  if (fd < 0)
    return -1;
  size_t len = 0;
  ssize_t got;
  while (len < maps_text_max - 1 && (got = read(fd, arena->maps_text + len, maps_text_max - 1 - len)) > 0)
    len += got;
  close(fd);
  if (len >= maps_text_max - 1)
    return -1;
  arena->maps_text[len] = '\0';
  return static_cast<long>(len);
}

/* Parses the text read by read_maps_text() into `out` (and modifies it). Returns the number of mappings, or -1. */
long parse_mappings(Mapping* out, size_t capacity)
{
  size_t count = 0;
  for (char* line = arena->maps_text; *line != '\0';) {
    char* next = strchr(line, '\n');
    if (next != nullptr)
      *next = '\0';
    if (count == capacity)
      return -1;
    Mapping& m = out[count++];
    char* p    = line;
    m.start    = strtoul(p, &p, 16);
    m.end      = strtoul(p + 1, &p, 16);
    memcpy(m.perms, p + 1, 4);
    p += 5;
    for (int field = 0; field < 3; field++) { // Skip the offset, the device and the inode, to the path (if any)
      while (*p == ' ')
        p++;
      while (*p != ' ' && *p != '\0')
        p++;
    }
    while (*p == ' ')
      p++;
    m.special   = *p == '[' && strncmp(p, "[heap]", 6) != 0 && strncmp(p, "[anon", 5) != 0;
    m.anonymous = not m.special && (*p == '\0' || *p == '[');
    if (next == nullptr)
      break;
    line = next + 1;
  }
  return static_cast<long>(count);
}

/* Reads the pagemap entries of the n pages from start (at most pagemap_chunk) into the arena */
void read_pagemap(int pagemap, uintptr_t start, size_t n)
{
  auto bytes = static_cast<ssize_t>(n * sizeof(uint64_t));
  xbt_assert(pread(pagemap, arena->pagemap_buffer, bytes, static_cast<off_t>((start / page_size) * sizeof(uint64_t))) ==
                 bytes,
             "Cannot read /proc/self/pagemap: %s", strerror(errno));
}
bool is_present(uint64_t entry)
{
  return (entry >> 63) & 1;
}

/* Lists the open file descriptors, without opendir() (which allocates) */
long list_fds(int* out, size_t capacity)
{
  int dir = open("/proc/self/fd", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
  if (dir < 0)
    return -1;
  char buffer[4096];
  size_t count = 0;
  long got;
  while ((got = syscall(SYS_getdents64, dir, buffer, sizeof buffer)) > 0) {
    for (long pos = 0; pos < got;) {
      auto* entry = reinterpret_cast<struct dirent64*>(buffer + pos);
      pos += entry->d_reclen;
      if (entry->d_name[0] == '.')
        continue;
      int fd = atoi(entry->d_name);
      if (fd == dir)
        continue;
      if (count == capacity) {
        close(dir);
        return -1;
      }
      out[count++] = fd;
    }
  }
  close(dir);
  return static_cast<long>(count);
}

bool has_children()
{
  char path[64];
  snprintf(path, sizeof path, "/proc/self/task/%d/children", static_cast<int>(getpid()));
  int fd = open(path, O_RDONLY | O_CLOEXEC);
  if (fd < 0)
    return false;
  char c;
  bool res = read(fd, &c, 1) == 1;
  close(fd);
  return res;
}

/* Compares the mappings parsed from the text read by read_maps_text() to the saved ones, and lists in the arena the
 * memory to unmap at restore. Returns false if the clone cannot restart. */
bool compare_mappings(uintptr_t current_brk)
{
  // Each saved mapping must still be there, with the same permissions. The memory mapped since, which the restored
  // memory cannot refer to, is unmapped by restore(): the growth of the heap (the kernel extends the heap mapping, or
  // adds new ones after it in a forked process), and the new private anonymous memory (such as the stacks of the actors
  // created by the trace), possibly merged by the kernel with a saved mapping. Other new mappings (files, shared
  // memory) may have effects that the restore cannot undo. The stack of the main thread may have grown: it stays.
  static Mapping current[max_mappings]; // Not on the stack of maestro, which is small
  long count = parse_mappings(current, max_mappings);
  if (count < 0) {
    XBT_VERB("Cannot restart: cannot parse /proc/self/maps");
    return false;
  }
  const uintptr_t grown     = (arena->brk + page_size - 1) & ~(page_size - 1);
  const uintptr_t grown_end = (current_brk + page_size - 1) & ~(page_size - 1);
  auto unmap_later          = [](const Mapping& m, uintptr_t start, uintptr_t end) {
    if (not m.anonymous || m.perms[3] != 'p' || arena->unmapped_count == max_mappings) {
      XBT_VERB("Cannot restart: new mapping %lx-%lx %.4s", start, end, m.perms);
      return false;
    }
    arena->unmapped[arena->unmapped_count++] = {start, end};
    return true;
  };
  size_t next = 0; // The next saved mapping to find
  for (long i = 0; i < count; i++) {
    const Mapping& m = current[i];
    if (m.start >= grown && m.end <= grown_end) // Growth of the heap, undone with brk()
      continue;
    if (next == arena->mapping_count || arena->mappings[next].start >= m.end) { // Mapped since the snapshot
      if (not unmap_later(m, m.start, m.end))
        return false;
      continue;
    }
    const Mapping& saved = arena->mappings[next];
    if (m.start > saved.start || memcmp(m.perms, saved.perms, 4) != 0 ||
        (next + 1 < arena->mapping_count && arena->mappings[next + 1].start < m.end)) {
      XBT_VERB("Cannot restart: mapping %lx-%lx %.4s became %lx-%lx %.4s", saved.start, saved.end, saved.perms, m.start,
               m.end, m.perms);
      return false;
    }
    uintptr_t end = saved.end == grown ? std::max(saved.end, std::min(m.end, grown_end)) : saved.end;
    if ((m.start < saved.start && not saved.special && not unmap_later(m, m.start, saved.start)) ||
        (m.end > end && not unmap_later(m, end, m.end)))
      return false;
    next++;
  }
  if (next != arena->mapping_count) {
    XBT_VERB("Cannot restart: mapping %lx-%lx was unmapped", arena->mappings[next].start, arena->mappings[next].end);
    return false;
  }
  return true;
}
} // namespace

bool CloneSnapshot::take()
{
  std::fflush(nullptr); // Not to output again what the buffers hold, at each restore

  // Large allocations come from the heap, whose growth restore() undoes, instead of new mappings, which prevent the
  // restart. The heap is never trimmed, so a trace cannot shrink it below its saved end.
  mallopt(M_MMAP_THRESHOLD, 32 << 20); // The maximum that glibc accepts
  mallopt(M_TRIM_THRESHOLD, -1);

  void* mem = mmap(nullptr, arena_size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
  if (mem == MAP_FAILED)
    return false;
  // With transparent huge pages, the first write in each 2 MiB would get a huge page, zeroed whole
  madvise(mem, arena_size, MADV_NOHUGEPAGE);
  arena                 = static_cast<Arena*>(mem);
  auto* next            = reinterpret_cast<char*>(arena + 1);
  auto room             = static_cast<size_t>(static_cast<char*>(mem) + arena_size - next);
  arena->page_capacity  = room / (page_size + sizeof(uintptr_t) * 2);
  arena->page_addresses = reinterpret_cast<uintptr_t*>(next);
  next += arena->page_capacity * sizeof(uintptr_t);
  next             = reinterpret_cast<char*>((reinterpret_cast<uintptr_t>(next) + page_size - 1) & ~(page_size - 1));
  arena->page_data = next;

  arena->saved_maps_len = read_maps_text();
  if (arena->saved_maps_len >= 0)
    memcpy(arena->saved_maps_text, arena->maps_text, arena->saved_maps_len);
  long count             = arena->saved_maps_len < 0 ? -1 : parse_mappings(arena->mappings, max_mappings);
  long fds               = list_fds(arena->fds, max_fds); // Before opening the pagemap
  int pagemap            = open("/proc/self/pagemap", O_RDONLY | O_CLOEXEC);
  bool ok                = count > 0 && pagemap >= 0 && fds >= 0;
  arena->mapping_count   = ok ? static_cast<size_t>(count) : 0;
  arena->fd_count        = ok ? static_cast<size_t>(fds) : 0;
  arena->region_count    = 0;
  arena->page_count      = 0;
  const auto arena_start = reinterpret_cast<uintptr_t>(mem);

  for (size_t i = 0; ok && i < arena->mapping_count; i++) {
    const Mapping& m = arena->mappings[i];
    if (m.perms[1] != 'w' || m.special)
      continue;
    if (m.start <= arena_start && arena_start < m.end) { // The arena, possibly merged with a neighbor
      ok = m.start == arena_start && m.end == arena_start + arena_size;
      continue;
    }
    if (arena->region_count == max_regions) {
      ok = false;
      break;
    }
    Region& r    = arena->regions[arena->region_count++];
    r.start      = m.start;
    r.end        = m.end;
    r.first_page = arena->page_count;
    for (uintptr_t chunk = m.start; ok && chunk < m.end; chunk += pagemap_chunk * page_size) {
      size_t n = std::min(pagemap_chunk, (m.end - chunk) / page_size);
      read_pagemap(pagemap, chunk, n);
      for (size_t j = 0; j < n; j++) {
        if (not is_present(arena->pagemap_buffer[j]))
          continue;
        if (arena->page_count == arena->page_capacity) {
          ok = false;
          break;
        }
        uintptr_t page                           = chunk + j * page_size;
        arena->page_addresses[arena->page_count] = page;
        memcpy(arena->page_data + arena->page_count * page_size, reinterpret_cast<void*>(page), page_size);
        arena->page_count++;
      }
    }
    r.page_count = arena->page_count - r.first_page;
  }
  if (pagemap >= 0)
    close(pagemap);
  arena->brk = reinterpret_cast<uintptr_t>(sbrk(0));
  for (int sig = 1; sig < NSIG; sig++)
    sigaction(sig, nullptr, &arena->actions[sig]);

  if (not ok) {
    XBT_VERB("Cannot save the memory of this clone");
    munmap(mem, arena_size);
    arena = nullptr;
    return false;
  }
  XBT_VERB("Snapshot of %zu pages in %zu regions", arena->page_count, arena->region_count);
  return true;
}

bool CloneSnapshot::can_restore()
{
  if (arena == nullptr) {
    XBT_VERB("Cannot restart: no snapshot");
    return false;
  }
  const auto current_brk = reinterpret_cast<uintptr_t>(sbrk(0));
  if (current_brk < arena->brk) { // glibc does not trim the heap, see take()
    XBT_VERB("Cannot restart: the heap shrank");
    return false;
  }
  if (has_children()) {
    XBT_VERB("Cannot restart: the application has children");
    return false;
  }

  // The mappings, unless their text did not change since the snapshot
  arena->unmapped_count = 0;
  long len              = read_maps_text();
  if (len < 0) {
    XBT_VERB("Cannot restart: cannot read /proc/self/maps");
    return false;
  }
  if ((len != arena->saved_maps_len || memcmp(arena->maps_text, arena->saved_maps_text, len) != 0) &&
      not compare_mappings(current_brk))
    return false;

  // The same file descriptors
  static int fds[max_fds];
  long fd_count = list_fds(fds, max_fds);
  if (fd_count != static_cast<long>(arena->fd_count)) {
    XBT_VERB("Cannot restart: %ld file descriptors instead of %zu", fd_count, arena->fd_count);
    return false;
  }
  for (size_t i = 0; i < arena->fd_count; i++)
    if (fds[i] != arena->fds[i])
      return false;
  return true;
}

void CloneSnapshot::restore()
{
  int pagemap = open("/proc/self/pagemap", O_RDONLY | O_CLOEXEC);
  xbt_assert(pagemap >= 0, "Cannot open /proc/self/pagemap to restore the clone");
  for (size_t i = 0; i < arena->region_count; i++) {
    const Region& r = arena->regions[i];
    size_t saved    = r.first_page;
    size_t end      = r.first_page + r.page_count;
    for (uintptr_t chunk = r.start; chunk < r.end; chunk += pagemap_chunk * page_size) {
      // Zero the pages that became present since the snapshot (the pagemap of a chunk is read before writing it)
      size_t n = std::min(pagemap_chunk, (r.end - chunk) / page_size);
      read_pagemap(pagemap, chunk, n);
      for (size_t j = 0; j < n; j++) {
        uintptr_t page = chunk + j * page_size;
        if (saved < end && arena->page_addresses[saved] == page) {
          // Only the pages that changed are written: writing a page still shared with the factory copies it
          const char* data = arena->page_data + saved * page_size;
          if (memcmp(reinterpret_cast<void*>(page), data, page_size) != 0)
            memcpy(reinterpret_cast<void*>(page), data, page_size);
          saved++;
        } else if (is_present(arena->pagemap_buffer[j])) {
          memset(reinterpret_cast<void*>(page), 0, page_size);
        }
      }
    }
  }
  close(pagemap);
  for (size_t i = 0; i < arena->unmapped_count; i++)
    xbt_assert(munmap(reinterpret_cast<void*>(arena->unmapped[i].start),
                      arena->unmapped[i].end - arena->unmapped[i].start) == 0,
               "Cannot unmap the memory mapped since the snapshot: %s", strerror(errno));
  // The heap pages of the trace beyond the saved end are released: the restored malloc() ignores them
  if (reinterpret_cast<uintptr_t>(sbrk(0)) != arena->brk)
    xbt_assert(brk(reinterpret_cast<void*>(arena->brk)) == 0, "Cannot shrink the heap back: %s", strerror(errno));
  for (int sig = 1; sig < NSIG; sig++)
    if (sig != SIGKILL && sig != SIGSTOP)
      sigaction(sig, &arena->actions[sig], nullptr);
}

#else
bool CloneSnapshot::take()
{
  return false;
}
bool CloneSnapshot::can_restore()
{
  return false;
}
void CloneSnapshot::restore() {}
#endif

} // namespace simgrid::mc
