/* Copyright (c) 2007-2026. The SimGrid Team. All rights reserved.          */

/* This program is free software; you can redistribute it and/or modify it
 * under the terms of the license (GNU LGPL) which comes with this package. */

#include "private.hpp"
#include "simgrid/host.h"
#include "simgrid/instr.h"
#include "simgrid/s4u/Engine.hpp"
#include "simgrid/s4u/Host.hpp"
#include "simgrid/s4u/Mailbox.hpp"
#include "simgrid/version.h"
#include "smpi_coll.hpp"
#include "smpi_comm.hpp"
#include "smpi_datatype_derived.hpp"
#include "smpi_request.hpp"
#include "smpi_status.hpp"
#include "src/kernel/EngineImpl.hpp"
#include "src/kernel/activity/CommImpl.hpp"
#include "src/kernel/actor/ActorImpl.hpp"
#include "src/smpi/include/smpi_actor.hpp"
#include <format>

XBT_LOG_NEW_DEFAULT_SUBCATEGORY(smpi_pmpi, smpi, "Logging specific to SMPI (pmpi)");

//this function need to be here because of the calls to smpi_bench
void TRACE_smpi_set_category(const char *category)
{
  //need to end bench otherwise categories for execution tasks are wrong
  const SmpiBenchGuard suspend_bench;

  if (category != nullptr) {
    // declare category
    simgrid::instr::declare_tracing_category(category);
    smpi_process()->set_tracing_category(category);
  }
}

/* PMPI User level calls */

int PMPI_Init(int*, char***)
{
  xbt_assert(simgrid::s4u::Engine::is_initialized(),
             "Your MPI program was not properly initialized. The easiest is to use smpirun to start it.");

  if(smpi_process()->initializing()){
    XBT_WARN("SMPI is already initializing - MPI_Init called twice ?");
    return MPI_ERR_OTHER;
  }
  if(smpi_process()->initialized()){
    XBT_WARN("SMPI already initialized once - MPI_Init called twice ?");
    return MPI_ERR_OTHER;
  }
  if(smpi_process()->finalized()){
    XBT_WARN("SMPI already finalized");
    return MPI_ERR_OTHER;
  }

  simgrid::smpi::ActorExt::init();
  TRACE_smpi_init(simgrid::s4u::this_actor::get_pid(), __func__);
  smpi_mpi_init();
  smpi_bench_begin();
  smpi_process()->mark_as_initialized();

  CHECK_COLLECTIVE(smpi_process()->comm_world(), "MPI_Init")

  return MPI_SUCCESS;
}

int PMPI_Finalize()
{
  smpi_bench_end();
  CHECK_COLLECTIVE(smpi_process()->comm_world(), "MPI_Finalize")
  // CHECK: communications left in our mailboxes: messages sent to us and never received, or receives never matched
  if (_smpi_cfg_pedantic)
    for (const simgrid::s4u::Mailbox* mbox : {smpi_process()->mailbox(), smpi_process()->mailbox_small()}) {
      if (mbox->empty())
        continue;
      const auto comm = mbox->front();
      if (comm->get_type() == simgrid::kernel::activity::CommImplType::SEND) {
        const auto* req = static_cast<simgrid::smpi::Request*>(comm->src_match_data_);
        XBT_WARN("%s: %zu message(s) sent to rank %d never received, the first from rank %d with tag %d (%zu bytes).\n"
                 "  Every message must be received before the application ends. This usually comes from a send to\n"
                 "  the wrong rank or with the wrong tag, or from a missing receive.",
                 __func__, mbox->size(), smpi_process()->comm_world()->rank(), req->comm()->group()->rank(req->src()),
                 req->tag(), req->size());
      } else {
        XBT_WARN("%s: %zu receive(s) posted by rank %d were never matched.\n"
                 "  No message arrived for them. This usually comes from a receive with the wrong source or tag, or\n"
                 "  from a missing send. Cancel the receives that are not needed with MPI_Cancel().",
                 __func__, mbox->size(), smpi_process()->comm_world()->rank());
      }
    }
  aid_t rank_traced = simgrid::s4u::this_actor::get_pid();
  smpi_process()->mark_as_finalizing();
  TRACE_smpi_comm_in(rank_traced, __func__, new simgrid::instr::NoOpTIData("finalize"));

  if (simgrid::config::get_value<bool>("smpi/barrier-finalization"))
    simgrid::smpi::colls::barrier(MPI_COMM_WORLD);

  // MPI requires that the communications of the freed requests complete too. This comes after the barrier, if any, as
  // all messages are sent by then: the receives that are still not matched never will.
  simgrid::smpi::Request::complete_released(true);

  smpi_process()->finalize();

  TRACE_smpi_comm_out(rank_traced);
  return MPI_SUCCESS;
}

int PMPI_Finalized(int* flag)
{
  *flag=smpi_process()!=nullptr ? smpi_process()->finalized() : 0;
  return MPI_SUCCESS;
}

int PMPI_Get_version (int *version,int *subversion){
  *version = MPI_VERSION;
  *subversion= MPI_SUBVERSION;
  return MPI_SUCCESS;
}

int PMPI_Get_library_version (char *version,int *len){
  if (version == nullptr || len == nullptr)
    return MPI_ERR_ARG;
  *std::format_to_n(version, MPI_MAX_LIBRARY_VERSION_STRING - 1,
                    "SMPI Version {}.{}. Copyright The SimGrid Team 2007-2025", SIMGRID_VERSION_MAJOR,
                    SIMGRID_VERSION_MINOR)
       .out = '\0';
  *len = std::min(static_cast<int>(strlen(version)), MPI_MAX_LIBRARY_VERSION_STRING);
  return MPI_SUCCESS;
}

int PMPI_Init_thread(int* argc, char*** argv, int /*required*/, int* provided)
{
  if (provided != nullptr) {
    *provided = MPI_THREAD_SINGLE;
  }
  return MPI_Init(argc, argv);
}

int PMPI_Query_thread(int *provided)
{
  if (provided == nullptr) {
    return MPI_ERR_ARG;
  } else {
    *provided = MPI_THREAD_SINGLE;
    return MPI_SUCCESS;
  }
}

int PMPI_Is_thread_main(int *flag)
{
  // FIXME: The MPI standard seems to say that fatal errors need to be triggered
  // if MPI has been finalized or not yet been initialized
  if (flag == nullptr) {
    return MPI_ERR_ARG;
  } else {
    *flag = simgrid::s4u::this_actor::get_pid() ==
            1; // FIXME: I don't think this is correct: This just returns true if the process ID is 1,
               // regardless of whether this process called MPI_Thread_Init() or not.
    return MPI_SUCCESS;
  }
}

int PMPI_Abort(MPI_Comm comm, int /*errorcode*/)
{
  smpi_bench_end();
  CHECK_COMM(1)
  XBT_WARN("MPI_Abort was called, something went probably wrong in this simulation ! Killing all processes sharing the same MPI_COMM_WORLD");
  auto* myself = simgrid::kernel::actor::ActorImpl::self();
  for (int i = 0; i < comm->size(); i++){
    auto* actor = simgrid::kernel::EngineImpl::get_instance()->get_actor_by_pid(comm->group()->actor(i));
    if (actor != nullptr && actor != myself)
      simgrid::kernel::actor::simcall_answered([actor] { actor->exit(); });
  }
  // now ourself
  simgrid::kernel::actor::simcall_answered([myself] { myself->exit(); });
  return MPI_SUCCESS;
}

double PMPI_Wtime()
{
  return smpi_mpi_wtime();
}

extern double sg_precision_timing;
double PMPI_Wtick()
{
  return sg_precision_timing;
}

int PMPI_Address(const void* location, MPI_Aint* address)
{
  if (address==nullptr) {
    return MPI_ERR_ARG;
  } else {
    *address = reinterpret_cast<MPI_Aint>(location);
    return MPI_SUCCESS;
  }
}

int PMPI_Get_address(const void *location, MPI_Aint * address)
{
  return PMPI_Address(location, address);
}

MPI_Aint PMPI_Aint_add(MPI_Aint address, MPI_Aint disp)
{
  xbt_assert(address <= PTRDIFF_MAX - disp, "overflow in MPI_Aint_add");
  return address + disp;
}

MPI_Aint PMPI_Aint_diff(MPI_Aint address, MPI_Aint disp)
{
  xbt_assert(address >= PTRDIFF_MIN + disp, "underflow in MPI_Aint_diff");
  return address - disp;
}

int PMPI_Get_processor_name(char *name, int *resultlen)
{
  if (name == nullptr || resultlen == nullptr)
    return MPI_ERR_ARG;
  int len = std::min(static_cast<int>(sg_host_self()->get_name().size()), MPI_MAX_PROCESSOR_NAME - 1);
  sg_host_self()->get_name().copy(name, len);
  name[len]  = '\0';
  *resultlen = len;

  return MPI_SUCCESS;
}

int PMPI_Get_count(const MPI_Status * status, MPI_Datatype datatype, int *count)
{
  if (status == nullptr || status == MPI_STATUS_IGNORE || status == MPI_STATUSES_IGNORE || count == nullptr) {
    return MPI_ERR_ARG;
  } else if ((const void*)status == (const void*)&mpi_status_ignore_ ||
             (const void*)status == (const void*)&mpi_statuses_ignore_) {
    // MPI_Get_count needs a real status: the Fortran MPI_STATUS_IGNORE and
    // MPI_STATUSES_IGNORE objects are not statuses.
    return MPI_ERR_ARG;
  } else if (not datatype->is_valid()) {
    return MPI_ERR_TYPE;
  } else {
    if (datatype->size() == 0) {
      *count = 0;
    } else if (status->count % datatype->size() != 0) {
      *count = MPI_UNDEFINED;
    } else {
      *count = simgrid::smpi::Status::get_count(status, datatype);
    }
    return MPI_SUCCESS;
  }
}

int PMPI_Initialized(int* flag) {
  CHECK_NULL(1, MPI_ERR_ARG, flag)
  *flag = (smpi_process() != nullptr && smpi_process()->initialized());
  return MPI_SUCCESS;
}

int PMPI_Alloc_mem(MPI_Aint size, MPI_Info /*info*/, void* baseptr)
{
  CHECK_NEGATIVE(1, MPI_ERR_COUNT, size)
  if (baseptr == nullptr)
    return MPI_ERR_ARG;
  void *ptr = xbt_malloc(size);
  *static_cast<void**>(baseptr) = ptr;
  return MPI_SUCCESS;
}

int PMPI_Free_mem(void *baseptr){
  xbt_free(baseptr);
  return MPI_SUCCESS;
}

int PMPI_Error_class(int errorcode, int* errorclass) {
  // assume smpi uses only standard mpi error codes
  *errorclass=errorcode;
  return MPI_SUCCESS;
}

int PMPI_Error_string(int errorcode, char* string, int* resultlen)
{
  static const std::vector<const char*> smpi_error_string = {FOREACH_ERROR(GENERATE_STRING)};
  if (errorcode < 0 || static_cast<size_t>(errorcode) >= smpi_error_string.size() || string == nullptr || resultlen == nullptr)
    return MPI_ERR_ARG;

  auto _res  = std::format_to_n(string, MPI_MAX_ERROR_STRING - 1, "{}", smpi_error_string[errorcode]);
  *_res.out  = '\0';
  int len    = static_cast<int>(_res.size);
  *resultlen = std::min(len, MPI_MAX_ERROR_STRING - 1);
  return MPI_SUCCESS;
}

int PMPI_Keyval_create(MPI_Copy_function* copy_fn, MPI_Delete_function* delete_fn, int* keyval, void* extra_state) {
  smpi_copy_fn _copy_fn={copy_fn,nullptr,nullptr,nullptr,nullptr,nullptr};
  smpi_delete_fn _delete_fn={delete_fn,nullptr,nullptr,nullptr,nullptr,nullptr};
  return simgrid::smpi::Keyval::keyval_create<simgrid::smpi::Comm>(_copy_fn, _delete_fn, keyval, extra_state);
}

int PMPI_Keyval_free(int* keyval) {
  CHECK_NULL(1, MPI_ERR_ARG, keyval)
  CHECK_VAL(1, MPI_KEYVAL_INVALID, MPI_ERR_KEYVAL, *keyval)
  return simgrid::smpi::Keyval::keyval_free<simgrid::smpi::Comm>(keyval);
}

int PMPI_Buffer_attach(void *buf, int size){
  if(buf==nullptr)
    return MPI_ERR_BUFFER;
  if(size<0)
    return MPI_ERR_ARG;
  return smpi_process()->set_bsend_buffer(buf, size);
}

int PMPI_Buffer_detach(void* buffer, int* size){
  if (buffer == nullptr || size == nullptr)
    return MPI_ERR_ARG;
  smpi_process()->bsend_buffer((void**)buffer, size);
  return smpi_process()->set_bsend_buffer(nullptr, 0);
}
