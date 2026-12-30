/* Copyright (c) 2005-2026. The SimGrid Team. All rights reserved.          */

/* This program is free software; you can redistribute it and/or modify it
 * under the terms of the license (GNU LGPL) which comes with this package. */

#include "src/internal_config.h"
#include "src/kernel/EngineImpl.hpp"
#include "src/sthread/sthread.h"
#include "xbt/config.hpp"
#include "xbt/log.h"
#include <format>

#include <boost/algorithm/string/classification.hpp>
#include <boost/algorithm/string/split.hpp>
#include <cstring>
#include <memory>
#include <simgrid/actor.h>
#include <simgrid/s4u/Actor.hpp>
#include <stdexcept>
#include <string.h>
#include <string>
#include <string_view>
#include <sys/wait.h>
#include <unistd.h>
#include <xbt/backtrace.hpp>
#include <xbt/string.hpp>
#include <xbt/sysdep.h>

#include <cstdio>
#include <cstdlib>
#include <sstream>

#if HAVE_STD_STACKTRACE
#include <stacktrace>
#endif

#if HAVE_BOOST_STACKTRACE_ADDR2LINE
#define BOOST_STACKTRACE_USE_ADDR2LINE
#include <boost/stacktrace.hpp>
#include <boost/stacktrace/detail/frame_decl.hpp>
#endif

#if HAVE_EXECINFO_H
#include <execinfo.h>
#endif

#if HAVE_DWELF_STACKTRACE
#include <elfutils/libdw.h>
#include <elfutils/libdwfl.h>

struct DwelfResolved {
  std::string module_name;
  std::string module_short;
  std::string func;
  std::string location;
};

static Dwfl* dwelf_handle = nullptr;
static std::unordered_map<Dwarf_Addr, DwelfResolved> dwelf_cache;

static const Dwfl_Callbacks callbacks = {.find_elf        = dwfl_linux_proc_find_elf,
                                         .find_debuginfo  = dwfl_standard_find_debuginfo,
                                         .section_address = dwfl_offline_section_address,
                                         .debuginfo_path  = nullptr};
static void dwelf_init()
{
  if (dwelf_handle)
    return;

  dwelf_handle = dwfl_begin(&callbacks);
  xbt_assert(dwelf_handle != nullptr, "Failed to init dwfl: %s", dwfl_errmsg(dwfl_errno()));

  if (int ret = dwfl_linux_proc_report(dwelf_handle, getpid()); ret != 0)
    xbt_die("Failed to feed process pid:%d into dwfl. ret: %d, Error: %s", getpid(), ret, dwfl_errmsg(dwfl_errno()));

  dwfl_report_end(dwelf_handle, nullptr, nullptr);
}

static const DwelfResolved& dwelf_resolve_addr(Dwarf_Addr addr)
{
  if (auto it = dwelf_cache.find(addr); it != dwelf_cache.end())
    return it->second;

  DwelfResolved r;
  r.func     = "??";
  r.location = "??:0";

  Dwfl_Module* mod = dwfl_addrmodule(dwelf_handle, addr);
  if (mod == nullptr) {
    // Try to reload the process, just in case there was a recent dlopen
    if (int ret = dwfl_linux_proc_report(dwelf_handle, getpid()); ret != 0)
      xbt_die("Failed to feed process pid:%d into dwfl. ret: %d, Error: %s", getpid(), ret, dwfl_errmsg(dwfl_errno()));
    dwfl_report_end(dwelf_handle, nullptr, nullptr);

    if (mod) // Found the module and reloaded it -- we need to invalidate all addresses
      dwelf_cache.clear();
  }
  if (mod) {
    if (const char* path = dwfl_module_info(mod, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr); path) {
      r.module_name  = path;
      const char* sep = strrchr(path, '/');
      r.module_short  = sep == nullptr ? path : sep + 1;
      if (strncmp(r.module_short.c_str(), "libsthread.so", strlen("libsthread.so")) == 0)
        r.module_short = "libsthread.so";
      if (strncmp(r.module_short.c_str(), "libsimgrid.so", strlen("libsimgrid.so")) == 0)
        r.module_short = "libsimgrid.so";
    }
    if (const char* func = dwfl_module_addrname(mod, addr); func) {
      r.func = boost::core::demangle(func);
      if (r.func.find('(') == std::string::npos)
        r.func += "()";
    }

    int column           = 0;
    Dwfl_Line* dwfl_line = dwfl_getsrc(dwelf_handle, addr);
    if (dwfl_line) {
      int line;
      const char* file = dwfl_lineinfo(dwfl_line, nullptr, &line, &column, nullptr, nullptr);
      if (file) {
        const char* sep = strrchr(file, '/');
        std::stringstream frame_loc;
        frame_loc << (sep ? sep + 1 : file) << ":" << line;
        r.location = frame_loc.str();
      }
    }
  }

  auto [it, inserted] = dwelf_cache.try_emplace(addr, std::move(r));
  return it->second;
}
#endif

/** @brief show the backtrace of the current point (lovely while debugging) */
void xbt_backtrace_display_current()
{
  simgrid::xbt::Backtrace().display();
}

simgrid::config::Flag<bool> cfg_fullstdstack{"debug/fullstack",
                                             "Whether the std::stacktrace should be displayed completely. The "
                                             "value 'no' requests the stack to be trimed for user comfort.",
                                             true};

simgrid::config::Flag<std::string> cfg_stacktrace_kind{
    "debug/stacktrace",
    "System to use to generate the stacktraces",
#if HAVE_DWELF_STACKTRACE
    "dwelf",
#elif HAVE_STD_STACKTRACE
    "c++23",
#elif HAVE_BOOST_STACKTRACE_ADDR2LINE
    "boost",
#else
    "none",
#endif
    {
#if HAVE_STD_STACKTRACE
        {"c++23", "Standard implementation from C++23 (fast but sometimes fails with sthread)."},
#endif
#if HAVE_DWELF_STACKTRACE
        {"dwelf", "Ad-hoc implementation with libdw and libelf (recommended when using sthread)."},
#endif
#if HAVE_BOOST_STACKTRACE_ADDR2LINE
        {"boost", "Boost implementation based on addr2line (slow but robust and portable)."},
#endif
#if HAVE_EXECINFO_H
        {"gcc", "Manual implementation using gcc (ultra roots, but unbreakable)."},
        {"addr2line", "Manual implementation using gcc and addr2line (very robust provided that addr2line works)."},
#endif
        {"none", "No backtrace."}}};

static std::vector<std::string> cfg_stacktrace_ignored_elements;
static simgrid::config::Flag<std::string> cfg_stacktrace_ignore{
    "debug/stacktrace/ignore",
    "Comma-separated list of object files to ignore while displaying the stacktraces (addr2line only)", "",
    [](std::string_view value) {
      std::vector<std::string> result;
      if (value.empty())
        return;
      try {
        boost::algorithm::split(result, value, boost::is_any_of(","));
        for (const auto& s : result) {
          cfg_stacktrace_ignored_elements.push_back(s);
        }
      } catch (const std::exception& e) {
        throw std::string("Invalid value for debug/stacktrace/ignore: ") + e.what();
      }
    }};

namespace simgrid::xbt {

class BacktraceImpl {
#if HAVE_STD_STACKTRACE
  std::stacktrace std_stacktrace;

#endif
#if HAVE_BOOST_STACKTRACE_ADDR2LINE
  std::unique_ptr<boost::stacktrace::stacktrace> stacktrace_boost = nullptr;
#endif
#if HAVE_EXECINFO_H || HAVE_DWELF_STACKTRACE
  static constexpr int BT_BUF_SIZE = 32;
  size_t nptrs;
  void* buffer[BT_BUF_SIZE];
#endif

public:
  BacktraceImpl()
  {
#if HAVE_STD_STACKTRACE
    if (cfg_stacktrace_kind == "c++23")
      std_stacktrace = std::stacktrace::current();
#endif
#if HAVE_EXECINFO_H
    if (cfg_stacktrace_kind == "gcc" || cfg_stacktrace_kind == "addr2line")
      nptrs = backtrace(buffer, BT_BUF_SIZE);
#endif
#if HAVE_DWELF_STACKTRACE
    if (cfg_stacktrace_kind == "dwelf")
      nptrs = backtrace(buffer, BT_BUF_SIZE);
#endif
#if HAVE_BOOST_STACKTRACE_ADDR2LINE
    if (cfg_stacktrace_kind == "boost")
      stacktrace_boost = std::make_unique<boost::stacktrace::stacktrace>();
#endif
  }

  // Returns whether we should stop printing this stack
  bool resolve_one(std::stringstream& ss, const std::string& frame_name, const std::string& frame_loc, bool& print,
                   int& frame_count) const
  {
    if (print) {
      if (not cfg_fullstdstack || // Do not trim the stack end if requested so
          frame_name.rfind("simgrid::xbt::MainFunction", 0) == 0 ||
          frame_name.rfind("simgrid::kernel::context::Context::operator()()", 0) == 0 ||
          frame_name.find("sthread_create::{lambda") != std::string::npos ||
          frame_name.find("sthread_create::$_") != std::string::npos)
        return true;
      ss << "  ->  #" << frame_count++ << " ";
      if (xbt_log_no_loc) // Don't display file source and line if so
        ss << (frame_name.empty() ? "(debug info not found and log:no_loc activated)" : frame_name) << "\n";
      else
        ss << frame_loc << "\n";
      if (not cfg_fullstdstack || // Do not trim the stack end if requested so
          frame_name == "main")
        return true;
    } else if (frame_name ==
                   "std::shared_ptr<simgrid::xbt::BacktraceImpl> std::make_shared<simgrid::xbt::BacktraceImpl>()" ||
               frame_name == "xbt_backtrace_display_current") {
      print = true;
    }
    return false;
  }
  std::string resolve() const
  {
    std::stringstream ss;

#if HAVE_STD_STACKTRACE || HAVE_BOOST_STACKTRACE_ADDR2LINE || HAVE_DWELF_STACKTRACE
    int frame_count = 0;
    bool print      = cfg_fullstdstack; // Start printing right away if we are requested not to trim
#endif

#if HAVE_STD_STACKTRACE
    if (cfg_stacktrace_kind == "c++23") {
      bool problem = false;
      for (const auto& frame : std_stacktrace) {
        std::stringstream frame_loc;
        frame_loc << frame.source_file() << ":" << frame.source_line();
        const std::string frame_name = frame.description();
        if (frame_name == "")
          problem = true;
        if (resolve_one(ss, frame_name, frame_loc.str(), print, frame_count))
          break;
      }
      if (problem)
        XBT_CERROR(root, "Some stack frames could not be symbolized. You may want to use --cfg=debug/stacktrace:dwelf "
                         "(install libdw to get it) or --cfg=debug/stacktrace:addr2line (robust but ultra slow)");
    }
#endif

#if HAVE_BOOST_STACKTRACE_ADDR2LINE
    if (cfg_stacktrace_kind == "boost") {
      bool problem = false;
      const sthread_pause_guard guard;
      for (boost::stacktrace::frame const& frame : *stacktrace_boost) {
        std::stringstream frame_loc;
        frame_loc << frame.source_file() << ":" << frame.source_line();
        std::string frame_name = frame.name();
        std::stringstream fn;
        if (frame_name == "")
          problem = true;
        if (resolve_one(ss, std::to_string((long)frame.address()), frame_loc.str(), print, frame_count))
          break;
      }
      if (problem)
        XBT_CERROR(root, "Some stack frames could not be symbolized. You may want to use the hardcore addr2line "
                         "stacktraces with --cfg=debug/stacktrace:addr2line");
    }
#endif

#if HAVE_DWELF_STACKTRACE
    if (cfg_stacktrace_kind == "dwelf") {
      const sthread_pause_guard guard;
      dwelf_init();

      std::size_t begin = 0;
      std::size_t end   = nptrs;
      for (std::size_t i = 0; i < nptrs; i++) {
        // The address points to the instruction after the current one, so use addr -1
        // https://stackoverflow.com/questions/11579509/wrong-line-numbers-from-addr2line

        Dwarf_Addr addr        = (Dwarf_Addr)((long)buffer[i] - 1);
        const DwelfResolved& r = dwelf_resolve_addr(addr);
        if (r.func == "__mcsimgrid_write()" || r.func == "__mcsimgrid_read()" ||
            r.func.starts_with("create_memory_access(")) { // Called by the above, maybe as a tail call
          // A memory access of the application: show the code doing it, even if it is called from within sthread
          begin = i + 1;
          break;
        }
        if (r.func == "simgrid::xbt::Backtrace::Backtrace(bool)" || r.func == "xbt_backtrace_display_current()" ||
            r.func.starts_with("sthread_"))
          begin = i + 1;
      }
      for (std::size_t i = nptrs; i-- > 1; ) {
        Dwarf_Addr addr        = (Dwarf_Addr)buffer[i];
        const DwelfResolved& r = dwelf_resolve_addr(addr);
        if (r.func == "main()")
          end = i + 1;

        if (r.func == "smx_ctx_wrapper()" || r.func == "std::function<void ()>::operator()() const" ||
            // The lambda of sthread_create have complex names, that depend on the compiler
            (r.func.find("sthread_create::{lambda") != std::string::npos) ||
            (r.func.find("sthread_create::$_") != std::string::npos) ||
            (r.func.find("std::_Binder") != std::string::npos && r.func.find("sthread_create") != std::string::npos && i > begin) ||
            (r.func.find("std::_Bind<sthread_create::") != std::string::npos && i > begin))
          end = i;
      }
      int dwelf_frame_count = 0;
      for (unsigned i = begin; i < end; ++i) {
        Dwarf_Addr addr        = (Dwarf_Addr)buffer[i];
        const DwelfResolved& r = dwelf_resolve_addr(addr);
        bool ignored_line      = false;
        for (auto const& ignored : cfg_stacktrace_ignored_elements) {
          if (strstr(r.module_name.c_str(), ignored.c_str()) != nullptr) {
            ignored_line = true;
            break;
          }
        }
        if (ignored_line)
          continue;

        ss << "  #" << dwelf_frame_count++ << " " << r.func;
        if (not xbt_log_no_loc)
          ss << " at " << r.location;
        ss << " in " << r.module_short << "\n";
      }
    }
#endif

#if HAVE_EXECINFO_H
    if (cfg_stacktrace_kind == "gcc") {
      char** strings = backtrace_symbols(buffer, static_cast<int>(nptrs));
      xbt_assert(strings != nullptr, "backtrace_symbols failed");

      bool problem = false;
      for (size_t j = 0; j < nptrs; j++) {
        char* pre  = strchr(strings[j], '(');
        char* post = strrchr(strings[j], ')');
        if (pre != nullptr && post != nullptr) { // We can pretty print
          *pre  = ' ';
          *post = '\0';
          ss << "  addr2line --basenames -Cfpe " << strings[j] << "\n";
        } else { // The output format changed, do not pretty print
          problem = true;
          ss << "  " << strings[j] << "\n";
        }
      }

      free(strings);
      if (problem)
        ss << "The format of some lines changed. Sorry, you need to figure by yourself how to run addr2line.\n";
      else
        ss << "Call addr2line as advised to display the info in a readable way.\n";
    }

    if (cfg_stacktrace_kind == "addr2line") {
      char** strings = backtrace_symbols(buffer, static_cast<int>(nptrs));
      xbt_assert(strings != nullptr, "backtrace_symbols failed");

#define ERRMSG                                                                                                         \
  "The 'addr2line' stacktrace backed is unusable. Try the raw gcc stacktraces with --cfg=debug/stacktrace:gcc"

      const sthread_pause_guard guard;
      bool problem = false;
      for (size_t j = 0; j < nptrs; j++) {
        bool ignored_line = false;
        for (auto const& ignored : cfg_stacktrace_ignored_elements) {
          if (std::string_view(strings[j]).find(ignored) != std::string_view::npos) {
            ignored_line = true;
            break;
          }
        }
        if (ignored_line)
          continue;

        // Elide the sthread actor-entry wrapper frame (std::_Bind_front::_M_invoke),
        // which only appears as an artifact of std::bind_front and is not informative.
        if (std::string_view(strings[j]).find("sthread_create::{lambda") != std::string_view::npos ||
            std::string_view(strings[j]).find("sthread_create::$_") != std::string_view::npos)
          continue;

        char* pre  = strchr(strings[j], '(');
        char* post = strrchr(strings[j], ')');
        xbt_assert(pre != nullptr && post != nullptr, "The output format changed. " ERRMSG);
        *pre  = '\0';
        *post = '\0';
        // The address points to the instruction after the current one
        // https://stackoverflow.com/questions/11579509/wrong-line-numbers-from-addr2line
        // Try to modify it if it's a pure address. TODO: also handle the cases where pre+1 contains something like
        // "pthread_mutex_lock+0x24"
        char addr_str[256] = {0};
        try {
          long addr = std::stol(pre + 1, nullptr, 16);
          if (addr > 0)
            addr--;
          snprintf(addr_str, 256, "%p", (void*)addr);
        } catch (const std::invalid_argument&) {
          strcpy(addr_str, pre + 1);
        }

        int pipes[2];
        int res = pipe(pipes);
        xbt_assert(res == 0, "pipe() failed (error: %s). " ERRMSG, strerror(errno));
        int pid = fork();
        xbt_assert(pid >= 0, "Fork failed (error: %s). " ERRMSG, strerror(errno));
        if (pid == 0) { // child
          setenv("LC_ALL", "C", 1);
          const char* argv[] = {"addr2line", "--basenames", "-Cfpe", strings[j], addr_str, nullptr};

          close(pipes[0]);
          close(1);
          res = dup2(pipes[1], 1);
          xbt_assert(res >= 0, "dup2() failed (error: %s). " ERRMSG, strerror(errno));
          close(pipes[1]);
          execvp("addr2line", (char* const*)argv);
          xbt_die("Failed to exec addr2line (error: %s). " ERRMSG, strerror(errno));
        } else { // parent
          close(pipes[1]);
          char line[2048];
          int nread;
          bool first = true;
          while ((nread = static_cast<int>(read(pipes[0], &line, 2047))) > 0) {
            line[nread] = '\0';
            if (strcmp(line, "?? ??:0\n") == 0) {
              problem = true;
              *pre    = ' ';
              *post   = '\0';
              *std::format_to_n(line, 2047, "addr2line --basenames -Cfpe {}\n", strings[j]).out = '\0';
            }
            if (strstr(line, " sthread_impl.cpp:") == nullptr &&
                strstr(line, "sthread_create::{lambda") == nullptr &&
                strstr(line, "sthread_create::$_") == nullptr) {
              if (first)
                ss << "  ";
              first = false;
              ss << line;
            }
          }
          close(pipes[0]);
          waitpid(pid, nullptr, 0);
        }
      }
      if (problem)
        ss << "Some frame symbols could not be converted. Compile with '-fno-omit-frame-pointer -rdynamic' "
              "and/or use --cfg=debug/stacktrace:gcc instead.\n";

#undef ERRMSG
      free(strings);
    }
#endif

    if (ss.str() == "" && cfg_stacktrace_kind != "none") {
      if (cfg_fullstdstack)
        return "The backtrace returned an empty string despite the fact that --cfg:debug/fullstack:yes was used. I'm "
               "out of clue.";
      else
        return "The backtrace returned an empty string. You may want to use --cfg:debug/fullstack:yes to get ride "
               "of the stack trimming logic. If it helps, please report this bug (including a full stack obtained with "
               "the additional config flag).";
    }

    return ss.str();
  }
};

Backtrace::Backtrace(bool capture) : impl_(capture ? std::make_shared<BacktraceImpl>() : nullptr) {}

void Backtrace::reset()
{
  impl_ = std::make_shared<BacktraceImpl>();
}

std::string Backtrace::resolve() const
{
  return impl_->resolve();
}
void Backtrace::display() const
{
  std::string backtrace = resolve();
  // Displaying a backtrace must not create an engine
  const char* actor_name = "(null simulation engine -- something's fishy)";
  if (s4u::Engine::has_instance())
    actor_name = simgrid::s4u::Actor::is_maestro() ? "maestro" : sg_actor_self_get_name();
  std::fprintf(stderr, "Backtrace (displayed in actor %s%s):\n%s\n", actor_name,
               (xbt_log_no_loc ? " -- short trace because of --log=no_loc" : ""),
               backtrace.empty() ? "(the backtrace is empty -- please use a C++23 compiler or install Boost.Stacktrace)"
                                 : backtrace.c_str());
}

} // namespace simgrid::xbt
