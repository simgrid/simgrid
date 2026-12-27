/* Copyright (c) 2006-2026. The SimGrid Team. All rights reserved.          */

/* This program is free software; you can redistribute it and/or modify it
 * under the terms of the license (GNU LGPL) which comes with this package. */

#ifndef SIMGRID_S4U_TASK_H_
#define SIMGRID_S4U_TASK_H_

#include <simgrid/forward.h>
#include <simgrid/s4u/Activity.hpp>
#include <simgrid/s4u/Io.hpp>
#include <xbt/Extendable.hpp>

#include <atomic>
#include <deque>
#include <map>
#include <memory>
#include <set>
#include <xbt/asserts.h>

namespace simgrid::s4u {

/** A user-defined piece of data exchanged between Tasks upon completion.
 *
 * Every time a Task instance completes, it sends a Token to each of its successors. A Task instance needs to
 * receive a token from each of its predecessors before it can fire. Tokens can carry arbitrary user-defined data,
 * attached with @ref xbt::Extendable "the usual user-data mechanism". See Task::set_token(), Task::get_token_from()
 * and Task::get_tokens_from(). */
class XBT_PUBLIC Token : public xbt::Extendable<Token> {};

/** @brief Repeatable activities, used to simulate Dataflow applications.
 *
 * @beginrst
 * A Dataflow is a graph of Tasks, where each Task has a set of successors and predecessors. When a Task
 * completes, it sends a :cpp:class:`Token <simgrid::s4u::Token>` to each of its successors; a Task only fires once
 * it received a token from each of its predecessors. See :ref:`the relevant examples <s4u_ex_dag>` for more
 * details, and the concrete subclasses that you can actually create: :cpp:class:`CommTask <simgrid::s4u::CommTask>`,
 * :cpp:class:`ExecTask <simgrid::s4u::ExecTask>` and :cpp:class:`IoTask <simgrid::s4u::IoTask>`.
 *
 * Each Task is internally composed of several instances: a dispatcher, a collector, and ``instance_0`` to
 * ``instance_n``. The dispatcher relies on a user-provided load balancing function (see
 * set_load_balancing_function()) to select the instance that fires next; once that instance completes, it fires
 * the collector in turn. Every instance can be placed on a different host, and communications between instances
 * running on different hosts are automatically created for you. Each instance also has its own parallelism
 * degree, to scale horizontally over several cores (see set_parallelism_degree()).
 *
 * To start a Dataflow without waiting for any token, use enqueue_firings().
 * @endrst
 */
class XBT_PUBLIC Task {

  std::string name_;

  std::map<std::string, double> amount_              = {{"instance_0", 0}, {"dispatcher", 0}, {"collector", 0}};
  std::map<std::string, int> queued_firings_         = {{"instance_0", 0}, {"dispatcher", 0}, {"collector", 0}};
  std::map<std::string, int> running_instances_      = {{"instance_0", 0}, {"dispatcher", 0}, {"collector", 0}};
  std::map<std::string, int> count_                  = {{"instance_0", 0}, {"dispatcher", 0}, {"collector", 0}};
  std::map<std::string, int> parallelism_degree_     = {{"instance_0", 1}, {"dispatcher", 1}, {"collector", 1}};
  std::map<std::string, int> internal_bytes_to_send_ = {{"instance_0", 0}, {"dispatcher", 0}};

  std::function<std::string()> load_balancing_function_;

  std::set<Task*> successors_                 = {};
  std::map<Task*, unsigned int> predecessors_ = {};
  std::atomic_int_fast32_t refcount_{0};

  bool ready_to_run(const std::string& instance);
  void receive(Task* source);

  std::shared_ptr<Token> token_ = nullptr;
  std::map<TaskPtr, std::deque<std::shared_ptr<Token>>> tokens_received_;
  std::map<std::string, std::deque<ActivityPtr>> current_activities_ = {
      {"instance_0", {}}, {"dispatcher", {}}, {"collector", {}}};

  static xbt::signal<void(Task*)> on_start;
  xbt::signal<void(Task*)> on_this_start;
  static xbt::signal<void(Task*)> on_completion;
  xbt::signal<void(Task*)> on_this_completion;
  static xbt::signal<void(Task*, const std::string&)> on_instance_completion;
  xbt::signal<void(Task*, const std::string&)> on_this_instance_completion;

protected:
  explicit Task(const std::string& name);
  virtual ~Task() = default;

  virtual void fire(const std::string& instance);
  void complete(const std::string& instance);

  void store_activity(ActivityPtr a, const std::string& instance) { current_activities_[instance].push_back(a); }

  virtual void add_instances(int n);
  virtual void remove_instances(int n);

public:
  /** @param name The new name of this Task */
  void set_name(const std::string& name);
  /** Retrieves the name of that Task as a C++ string */
  const std::string& get_name() const { return name_; }
  /** Retrieves the name of that Task as a C string */
  const char* get_cname() const { return name_.c_str(); }
  /** @param amount The new amount of work this instance of this Task has to do
   *  @note In flops for ExecTasks instances and in bytes for CommTasks instances. In flops for dispatcher and collector
   * instances */
  void set_amount(double amount, const std::string& instance = "instance_0");
  /** @return Amout of work this instance of this Task has to process */
  double get_amount(const std::string& instance = "instance_0") const { return amount_.at(instance); }
  /** @return Amount of queued firings for this instance of this Task */
  int get_queued_firings(const std::string& instance = "instance_0") const { return queued_firings_.at(instance); }
  /** @return Amount currently running of this instance of this Task */
  int get_running_count(const std::string& instance = "instance_0") const { return running_instances_.at(instance); }
  /** @return Number of times this instance of this Task has been completed */
  int get_count(const std::string& instance = "collector") const { return count_.at(instance); }
  /** @brief The parallelism degree defines how many of this instance can run in parallel. */
  void set_parallelism_degree(int new_degree, const std::string& instance = "all");
  /** @return Parallelism degree of this instance of this Task */
  int get_parallelism_degree(const std::string& instance = "instance_0") const
  {
    return parallelism_degree_.at(instance);
  }
  /** @return Number of instances present in this task. */
  int get_instance_count() const { return static_cast<int>(this->running_instances_.size()); }
  /** @param bytes The amount of bytes this instance has to send to the next instance of this Task
   *  @note This amount is used when the host is different between the dispatcher and the instance doing the work of the
   * Task, or between the instance and the collector. */
  void set_internal_bytes(int bytes, const std::string& instance = "instance_0");
  /** @return Amount of bytes this instance of the Task has to send to the next instance */
  double get_internal_bytes(const std::string& instance = "instance_0") const
  {
    return internal_bytes_to_send_.at(instance);
  }
  /** @param func The new balancing function
   *  @note This function is used by the dispatcher to determine which instance will effectively do the work. This
   * function must return the name of the instance as a string. The default balancing function always returns
   * "instance_0" */
  void set_load_balancing_function(const std::function<std::string()>& func);
  /** @param token The new token */
  void set_token(std::shared_ptr<Token> token);
  /** @param t A Smart pointer to a Task
   *  @return Oldest token received by this Task that was sent by Task t */
  std::shared_ptr<Token> get_token_from(TaskPtr t) const { return tokens_received_.at(t).front(); }
  /** @param t A Smart pointer to a Task
   *  @return All tokens received by this Task that were sent by Task t */
  std::deque<std::shared_ptr<Token>> get_tokens_from(TaskPtr t) const { return tokens_received_.at(t); }
  /** @param t A Smart pointer to a Task
   *   @brief Pop the oldest token received by this Task that was sent by Task t */
  void deque_token_from(TaskPtr t);
  /** @param t A Smart pointer to a Task
   *  @brief Add t as a successor of this Task */
  void add_successor(TaskPtr t);
  /** @param t A Smart pointer to a Task
   *  @brief Remove t from the successors of this Task */
  void remove_successor(TaskPtr t);
  /** @brief Remove all successors from this Task */
  void remove_all_successors();
  /** @return All successors of this Task */
  const std::set<Task*>& get_successors() const { return successors_; }
  /** @param n The number of firings to enqueue */
  void enqueue_firings(int n);
  /** Add a callback fired before this task activity starts */
  void on_this_start_cb(const std::function<void(Task*)>& func) { on_this_start.connect(func); }
  /** Add a callback fired before a task activity starts.
   * Triggered after the on_this_start function**/
  static void on_start_cb(const std::function<void(Task*)>& cb) { on_start.connect(cb); }
  /** Add a callback fired before this task activity ends */
  void on_this_completion_cb(const std::function<void(Task*)>& func) { on_this_completion.connect(func); };
  /** Add a callback fired after a task activity ends.
   * Triggered after the on_this_end function, but before sending tokens to successors.**/
  static void on_completion_cb(const std::function<void(Task*)>& cb) { on_completion.connect(cb); }
  /** Add a callback fired before this task activity ends */
  void on_this_instance_completion_cb(const std::function<void(Task*, const std::string&)>& func)
  {
    on_this_instance_completion.connect(func);
  };
  /** Add a callback fired before a task instance activity ends (excluding the dispatcher and the receiver). **/
  static void on_instance_completion_cb(const std::function<void(Task*, const std::string&)>& cb)
  {
    on_instance_completion.connect(cb);
  }

#ifndef DOXYGEN
  friend void intrusive_ptr_release(Task* o)
  {
    if (o->refcount_.fetch_sub(1, std::memory_order_acq_rel) == 1)
      delete o;
  }
  friend void intrusive_ptr_add_ref(Task* o) { o->refcount_.fetch_add(1, std::memory_order_acq_rel); }
#endif
};

/** A repeatable communication, i.e. a Task representing a communication in a Dataflow. See simgrid::s4u::Task
 *  for the general Task concepts (dispatcher, collector, instances, tokens). */
class CommTask : public Task {
  Host* source_;
  Host* destination_;

  explicit CommTask(const std::string& name);
  void fire(const std::string& instance) override;

public:
  /*! \static Initiate the creation of a CommTask. Setters have to be called afterwards. */
  static CommTaskPtr init(const std::string& name);
  /*! \static Initiate the creation of a CommTask, setting its amount of bytes, source and destination hosts. */
  static CommTaskPtr init(const std::string& name, double bytes, Host* source, Host* destination);

  /** @param source The new source Host of this CommTask
   *  @return A Smart pointer to this CommTask */
  CommTaskPtr set_source(Host* source);
  /** @return A pointer to the source Host of this CommTask */
  Host* get_source() const { return source_; }
  /** @param destination The new destination of this CommTask
   *  @return A Smart pointer to the destination Host of this CommTask */
  CommTaskPtr set_destination(Host* destination);
  /** @return A pointer to the destination Host of this CommTask */
  Host* get_destination() const { return destination_; }
  /** @param bytes The amount of bytes this CommTask has to send */
  CommTaskPtr set_bytes(double bytes);
  /** @return The amout of bytes this CommTask has to send */
  double get_bytes() const { return get_amount("instance_0"); }
};

/** A repeatable execution, i.e. a Task representing a computation in a Dataflow. See simgrid::s4u::Task for the
 *  general Task concepts (dispatcher, collector, instances, tokens). */
class ExecTask : public Task {
  std::map<std::string, Host*> host_ = {{"instance_0", nullptr}, {"dispatcher", nullptr}, {"collector", nullptr}};

  explicit ExecTask(const std::string& name);
  void fire(const std::string& instance) override;

public:
  /*! \static Initiate the creation of an ExecTask. Setters have to be called afterwards. */
  static ExecTaskPtr init(const std::string& name);
  /*! \static Initiate the creation of an ExecTask, setting its amount of flops and host. */
  static ExecTaskPtr init(const std::string& name, double flops, Host* host);

  /** @param host The new host of this instance of this ExecTask
   *  @return a Smart pointer to this ExecTask */
  ExecTaskPtr set_host(Host* host, const std::string& instance = "all");
  /** @return A pointer to the host of this instance of this ExecTask */
  Host* get_host(const std::string& instance = "instance_0") const { return host_.at(instance); }
  /** @param flops The new amount of flops this instance of this Task has to execute
   *  @return A Smart pointer to this ExecTask */
  ExecTaskPtr set_flops(double flops, const std::string& instance = "instance_0");
  /** @return The amount of flops this instance of this ExecTask has to execute */
  double get_flops(const std::string& instance = "instance_0") const { return get_amount(instance); }
  /** @param n The number of instances to add to this ExecTask */
  void add_instances(int n) override;
  /** @param n The number of isntances to remove from this ExecTask */
  void remove_instances(int n) override;
};

/** A repeatable I/O, i.e. a Task representing a disk access in a Dataflow. See simgrid::s4u::Task for the
 *  general Task concepts (dispatcher, collector, instances, tokens). */
class IoTask : public Task {
  Disk* disk_;
  Io::OpType type_;
  explicit IoTask(const std::string& name);
  void fire(const std::string& instance) override;

public:
  /*! \static Initiate the creation of an IoTask. Setters have to be called afterwards. */
  static IoTaskPtr init(const std::string& name);
  /*! \static Initiate the creation of an IoTask, setting its amount of bytes, disk and operation type. */
  static IoTaskPtr init(const std::string& name, double bytes, Disk* disk, Io::OpType type);

  /** @param disk The new disk of this IoTask
   * @return A Smart pointer to this IoTask */
  IoTaskPtr set_disk(Disk* disk);
  /** @return A pointer to the disk of this IoTask */
  Disk* get_disk() const { return disk_; }
  /** @param bytes The new amount of bytes this IoTask has to write or read
   *  @return A Smart pointer to this IoTask */
  IoTaskPtr set_bytes(double bytes);
  /** @return The amount of bytes this IoTask has to write or read */
  double get_bytes() const { return get_amount("instance_0"); }
  /** @param type The type of operation this IoTask has to do
   *  @return A Smart pointer to this IoTask */
  IoTaskPtr set_op_type(Io::OpType type);
  /** @return The type of operation this IoTask has to to */
  Io::OpType get_op_type() const { return type_; }
};
} // namespace simgrid::s4u
#endif
