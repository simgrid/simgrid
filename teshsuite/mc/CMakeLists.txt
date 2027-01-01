###
### Our own tests

set(plusplus_directory smemory)
set(plusplus_ext c)
foreach(x free-race large-transition late-heap main-last-access read-then-write replayed-race reused-block same-offset
         shared-stack simgrid-templates struct-copy thread-local thread-local-dlopen write-before-create)
  set(${x}_directory smemory)
  set(${x}_ext c)
endforeach()
set(simgrid-templates_ext cpp)

# forked-child relies on Linux (prctl, /proc): the detection of the child processes of the application reads /proc
# restart-clones tests model-check/restart-clones, which is only implemented on Linux (/proc/self/pagemap)
# thread-local and thread-local-dlopen test the thread-local storage of sthread, which is only built on Linux
if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
  set(forked-child_disable 1)
  set(restart-clones_disable 1)
  set(thread-local_disable 1)
  set(thread-local-dlopen_disable 1)
endif()

foreach(x barrier-last forked-child max-depth random-bug mutex-handling restart-clones transition-timeout plusplus
         free-race large-transition late-heap main-last-access read-then-write replayed-race reused-block same-offset
         shared-stack simgrid-templates struct-copy thread-local thread-local-dlopen write-before-create)

  if(NOT DEFINED ${x}_directory)
    set(${x}_directory ${x})
  endif()
  if(NOT DEFINED ${x}_ext)
    set(${x}_ext cpp)
  endif()
  if(NOT DEFINED ${x}_sources)
    set(${x}_sources ${${x}_directory}/${x}.${${x}_ext})
  endif()

  if(NOT DEFINED ${x}_disable)
    add_executable       (${x}  EXCLUDE_FROM_ALL ${${x}_sources})
    target_link_libraries(${x}  simgrid)
    set_target_properties(${x}  PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/${x})
    set_property(TARGET ${x} APPEND PROPERTY INCLUDE_DIRECTORIES "${INTERNAL_INCLUDES}")
    target_compile_options(${x} PRIVATE ${CMAKE_C_DEBUG_FLAGS})
    add_dependencies(tests-mc ${x})
  endif()

  set(tesh_files    ${tesh_files}    ${CMAKE_CURRENT_SOURCE_DIR}/${${x}_directory}/${x}.tesh)

  foreach(file ${${x}_sources})
    set(teshsuite_src  ${teshsuite_src} ${CMAKE_CURRENT_SOURCE_DIR}/${file})
  endforeach()

  unset(${x}_sources)
  unset(${x}_directory)
  unset(${x}_ext)
  unset(${x}_disable)

endforeach()
if(TARGET thread-local-dlopen)
  target_link_libraries(thread-local-dlopen ${CMAKE_DL_LIBS}) # dlopen() is in libdl before glibc 2.34
endif()

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  add_executable       (forked-child-early EXCLUDE_FROM_ALL forked-child/forked-child.cpp)
  target_link_libraries(forked-child-early simgrid)
  set_target_properties(forked-child-early PROPERTIES COMPILE_FLAGS -DFORK_EARLY=1)
  set_target_properties(forked-child-early PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/forked-child)
  add_dependencies(tests-mc forked-child-early)
  # forked-child and forked-child-early need the internal includes to detect whether they are running on GLIBC or MUSL
  set_property(TARGET forked-child-early
             APPEND PROPERTY INCLUDE_DIRECTORIES "${INTERNAL_INCLUDES}")
  add_executable       (forked-child-exits EXCLUDE_FROM_ALL forked-child/forked-child.cpp)
  target_link_libraries(forked-child-exits simgrid)
  set_target_properties(forked-child-exits PROPERTIES COMPILE_FLAGS -DCHILD_EXITS=1)
  set_target_properties(forked-child-exits PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/forked-child)
  add_dependencies(tests-mc forked-child-exits)
  set_property(TARGET forked-child-exits
             APPEND PROPERTY INCLUDE_DIRECTORIES "${INTERNAL_INCLUDES}")
endif()

add_executable       (without-mutex-handling EXCLUDE_FROM_ALL mutex-handling/mutex-handling.cpp)
target_link_libraries(without-mutex-handling simgrid)
set_target_properties(without-mutex-handling PROPERTIES COMPILE_FLAGS -DDISABLE_THE_MUTEX=1)
set_target_properties(without-mutex-handling PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/mutex-handling)
add_dependencies(tests-mc without-mutex-handling)

ADD_TESH(mc-random-bug-replay                --setenv platfdir=${CMAKE_HOME_DIRECTORY}/examples/platforms --setenv bindir=${CMAKE_BINARY_DIR}/teshsuite/mc/random-bug --cd ${CMAKE_HOME_DIRECTORY}/teshsuite/mc/random-bug random-bug-replay.tesh)
IF(SIMGRID_HAVE_MC)
  ADD_TESH(tesh-mc-mutex-handling-dpor         --setenv bindir=${CMAKE_BINARY_DIR}/teshsuite/mc/mutex-handling --setenv srcdir=${CMAKE_HOME_DIRECTORY} --cd ${CMAKE_HOME_DIRECTORY}/teshsuite/mc/mutex-handling mutex-handling.tesh --cfg=model-check/reduction:dpor)
  ADD_TESH(tesh-mc-without-mutex-handling-dpor --setenv bindir=${CMAKE_BINARY_DIR}/teshsuite/mc/mutex-handling --setenv srcdir=${CMAKE_HOME_DIRECTORY} --cd ${CMAKE_HOME_DIRECTORY}/teshsuite/mc/mutex-handling without-mutex-handling.tesh --cfg=model-check/reduction:dpor)
  ADD_TESH(mc-transition-timeout               --setenv platfdir=${CMAKE_HOME_DIRECTORY}/examples/platforms --setenv bindir=${CMAKE_BINARY_DIR}/teshsuite/mc/transition-timeout --cd ${CMAKE_HOME_DIRECTORY}/teshsuite/mc/transition-timeout transition-timeout.tesh)
  ADD_TESH(mc-max-depth                        --setenv platfdir=${CMAKE_HOME_DIRECTORY}/examples/platforms --setenv bindir=${CMAKE_BINARY_DIR}/teshsuite/mc/max-depth --cd ${CMAKE_HOME_DIRECTORY}/teshsuite/mc/max-depth max-depth.tesh)
  ADD_TESH(mc-barrier-last                     --setenv platfdir=${CMAKE_HOME_DIRECTORY}/examples/platforms --setenv bindir=${CMAKE_BINARY_DIR}/teshsuite/mc/barrier-last --cd ${CMAKE_HOME_DIRECTORY}/teshsuite/mc/barrier-last barrier-last.tesh)
  if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    ADD_TESH(mc-forked-child                   --setenv platfdir=${CMAKE_HOME_DIRECTORY}/examples/platforms --setenv bindir=${CMAKE_BINARY_DIR}/teshsuite/mc/forked-child --cd ${CMAKE_HOME_DIRECTORY}/teshsuite/mc/forked-child forked-child.tesh)
    ADD_TESH(mc-restart-clones                 --setenv platfdir=${CMAKE_HOME_DIRECTORY}/examples/platforms --setenv bindir=${CMAKE_BINARY_DIR}/teshsuite/mc/restart-clones --cd ${CMAKE_HOME_DIRECTORY}/teshsuite/mc/restart-clones restart-clones.tesh)
  endif()
  ADD_TESH(mc-random-bug                       --setenv platfdir=${CMAKE_HOME_DIRECTORY}/examples/platforms --setenv bindir=${CMAKE_BINARY_DIR}/teshsuite/mc/random-bug --cd ${CMAKE_HOME_DIRECTORY}/teshsuite/mc/random-bug random-bug.tesh)
ENDIF()
if(SIMGRID_HAVE_MC AND SIMGRID_HAVE_SMEMORY)
  foreach(x plusplus free-race large-transition late-heap main-last-access read-then-write replayed-race reused-block
            same-offset shared-stack simgrid-templates struct-copy thread-local thread-local-dlopen write-before-create)
    ADD_TESH(mc-mem-${x} --setenv bindir=${CMAKE_BINARY_DIR} --setenv libdir=${CMAKE_BINARY_DIR}/lib --setenv "clang=${CMAKE_C_COMPILER}" --setenv "clangxx=${CMAKE_CXX_COMPILER}" --setenv "smemory_pass=$<TARGET_FILE:smemory_pass>" --setenv "libsthread=$<TARGET_FILE:sthread>" --cd ${CMAKE_HOME_DIRECTORY}/teshsuite/mc/smemory ${x}.tesh)
  endforeach()
  add_dependencies(tests-mc smemory_pass)
ENDIF()

### Atomics of the applications instrumented by smemory, as transitions of the model checker. The tesh files compile
### their program with the pass, into teshsuite/mc/atomics of the build tree.
set(atomics_tests chains dependencies long-replay lost-update message-passing moving refcount spin-trylock synchronizes-with)
foreach(x ${atomics_tests})
  set(teshsuite_src ${teshsuite_src} ${CMAKE_CURRENT_SOURCE_DIR}/smemory/atomics/${x}.c)
  set(tesh_files    ${tesh_files}    ${CMAKE_CURRENT_SOURCE_DIR}/smemory/atomics/${x}.tesh)
endforeach()
set(teshsuite_src ${teshsuite_src} ${CMAKE_CURRENT_SOURCE_DIR}/smemory/atomics/shared-ptr.cpp)
# Loaded by thread-local-dlopen
set(teshsuite_src ${teshsuite_src} ${CMAKE_CURRENT_SOURCE_DIR}/smemory/thread-local-lib.c)
set(tesh_files    ${tesh_files}    ${CMAKE_CURRENT_SOURCE_DIR}/smemory/atomics/shared-ptr.tesh)
list(APPEND atomics_tests shared-ptr)
if(SIMGRID_HAVE_MC AND SIMGRID_HAVE_SMEMORY)
  file(MAKE_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/atomics)
  foreach(x ${atomics_tests})
    ADD_TESH(mc-atomics-${x} --setenv bindir=${CMAKE_BINARY_DIR} --setenv "clang=${CMAKE_C_COMPILER}" --setenv "clangxx=${CMAKE_CXX_COMPILER}" --setenv "smemory_pass=$<TARGET_FILE:smemory_pass>" --setenv "libsthread=$<TARGET_FILE:sthread>" --cd ${CMAKE_HOME_DIRECTORY}/teshsuite/mc/smemory/atomics ${x}.tesh)
  endforeach()
endif()

if(enable_coverage)
  ADD_TEST(cover-mc-mutex-handling ${CMAKE_CURRENT_BINARY_DIR}/mutex-handling/mutex-handling ${CMAKE_HOME_DIRECTORY}/examples/platforms/small_platform.xml)
endif()

# These tests timeout when run within valgrind
if(enable_memcheck)
  foreach(x barber_shop_ok barber_shop_deadlock simple_cond_broadcast_ok)
    set(_${example}_disable 1)
  endforeach()
endif()

###
### McMini tests

# The helper sources of some tests (see mcmini/README.md for the tests that are not imported)
set(mcmini_philosophers_custom_semaphores_ok_helpers       mcmini/CustomSemaphore.c)
set(mcmini_philosophers_custom_semaphores_deadlock_helpers mcmini/CustomSemaphore.c)
set(teshsuite_src ${teshsuite_src} ${CMAKE_CURRENT_SOURCE_DIR}/mcmini/CustomSemaphore.c
                  ${CMAKE_CURRENT_SOURCE_DIR}/mcmini/CustomSemaphore.h ${CMAKE_CURRENT_SOURCE_DIR}/mcmini/README.md)

foreach(x
            simple_barrier_ok              simple_barrier_deadlock
            simple_barrier_with_threads_ok simple_barrier_with_threads_deadlock

            simple_cond_ok                 simple_cond_deadlock
            simple_cond_broadcast_ok       simple_cond_broadcast_deadlock

             simple_cond_broadcast_with_semaphore_ok
             simple_cond_broadcast_with_semaphore_deadlock1  simple_cond_broadcast_with_semaphore_deadlock2

             simple_mutex_ok simple_mutex_deadlock
             simple_mutex_with_threads_ok simple_mutex_with_threads_deadlock

             simple_semaphore_deadlock simple_semaphores_deadlock
             simple_semaphores_ok
             simple_semaphores_with_threads_ok simple_semaphores_with_threads_deadlock
	     
             simple_threads_ok

             barber_shop_ok             barber_shop_deadlock
             philosophers_semaphores_ok philosophers_semaphores_deadlock
             philosophers_mutex_ok      philosophers_mutex_deadlock
             philosophers_custom_semaphores_ok philosophers_custom_semaphores_deadlock
             producer_consumer_ok       producer_consumer_deadlock

             reader_two_writers_cond_ok
             reader_writer_cond_ok
             reader_writer_cond_reader_preferred_ok   reader_writer_cond_reader_preferred_deadlock
             reader_writer_fifo_ok
             reader_writer_mostly_writer_preferred_ok reader_writer_mostly_writer_preferred_deadlock
             reader_writer_writer_preferred_ok

             # philosophers_spurious_deadlock # infinite no-op loop
             # producer_consumer_spurious_nok # infinite no-op loop
             )

  set(teshsuite_src  ${teshsuite_src} ${CMAKE_CURRENT_SOURCE_DIR}/mcmini/${x}.c)
  set(tesh_files     ${tesh_files}    ${CMAKE_CURRENT_SOURCE_DIR}/mcmini/${x}.tesh)

  if(${enable_sthread} AND ${enable_testsuite_McMini} AND SIMGRID_HAVE_MC AND (NOT DEFINED _${example}_disable))
    add_executable       (mcmini-${x}  EXCLUDE_FROM_ALL mcmini/${x}.c ${mcmini_${x}_helpers})
    set_target_properties(mcmini-${x}  PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/mcmini)
    target_link_libraries(mcmini-${x}  PRIVATE Threads::Threads)
    add_dependencies(tests-mc mcmini-${x})

    ADD_TESH(mc-mini-${x} --setenv ASAN_OPTIONS=verify_asan_link_order=0:\$ASAN_OPTIONS --setenv libdir=${CMAKE_BINARY_DIR}/lib --setenv bindir=${CMAKE_CURRENT_BINARY_DIR} --setenv "libsthread=$<TARGET_FILE:sthread>" ${CMAKE_CURRENT_SOURCE_DIR}/mcmini/${x}.tesh)
  endif()
endforeach()

if(${enable_sthread} AND ${enable_testsuite_McMini} AND SIMGRID_HAVE_MC AND HAVE_DWELF_STACKTRACE)
  ADD_TESH(mc-mini-philosophers_semaphores_deadlock_dwelfstack --setenv ASAN_OPTIONS=verify_asan_link_order=0:\$ASAN_OPTIONS --setenv libdir=${CMAKE_BINARY_DIR}/lib --setenv bindir=${CMAKE_CURRENT_BINARY_DIR} --setenv "libsthread=$<TARGET_FILE:sthread>" ${CMAKE_CURRENT_SOURCE_DIR}/mcmini/philosophers_semaphores_deadlock_dwelfstack.tesh)
endif()
set(tesh_files     ${tesh_files}    ${CMAKE_CURRENT_SOURCE_DIR}/mcmini/philosophers_semaphores_deadlock_dwelfstack.tesh)

if(${enable_testsuite_McMini} AND (NOT ${enable_sthread}))
  message(STATUS "McMini tests cannot be executed when sthread is disabled.")
endif()
if(${enable_testsuite_McMini} AND (NOT SIMGRID_HAVE_MC))
  message(STATUS "McMini tests cannot be executed when MC is disabled.")
endif()

###
### DPU tests, from https://github.com/cesaro/dpu

foreach(x      dispatcher mpat multiprodcon pi poke)

  set(teshsuite_src  ${teshsuite_src} ${CMAKE_CURRENT_SOURCE_DIR}/dpu/${x}.c)
  set(tesh_files     ${tesh_files}    ${CMAKE_CURRENT_SOURCE_DIR}/dpu/${x}.tesh)

  if(${enable_sthread} AND ${enable_testsuite_dpu} AND SIMGRID_HAVE_MC AND (NOT DEFINED _${example}_disable))
    add_executable       (dpu-${x}  EXCLUDE_FROM_ALL dpu/${x}.c)         
    set_target_properties(dpu-${x}  PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR})
    target_link_libraries(dpu-${x}  PRIVATE Threads::Threads PUBLIC m)
    add_dependencies(tests-mc dpu-${x})

    ADD_TESH(dpu-${x} --setenv libdir=${CMAKE_BINARY_DIR}/lib --setenv bindir=${CMAKE_CURRENT_BINARY_DIR} --setenv "libsthread=$<TARGET_FILE:sthread>" ${CMAKE_CURRENT_SOURCE_DIR}/dpu/${x}.tesh)
  endif()
endforeach()
if(${enable_testsuite_dpu} AND (NOT ${enable_sthread}))
  message(STATUS "DPU tests cannot be executed when sthread is disabled.")
endif()
if(${enable_testsuite_dpu} AND (NOT SIMGRID_HAVE_MC))
  message(STATUS "DPU tests cannot be executed when MC is disabled.")
endif()

foreach(x iprobe_ok iprobe_nok probe_any_source probe_deadlock probe_initial_deadlock probe_ok probe_source
          scan_waitany)
  if(NOT DEFINED ${x}_disable)
    set(${x}_disable 0)
  endif()
  if(SIMGRID_HAVE_MC AND enable_smpi AND NOT ${${x}_disable})
    add_executable       (mpi_${x}  EXCLUDE_FROM_ALL mpi/${x}.c)
    smpi_c_target(mpi_${x})
    set_target_properties(mpi_${x}  PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR})
    add_dependencies(tests-mc mpi_${x})

    ADD_TESH(mc-mpi-${x} --setenv libdir=${CMAKE_BINARY_DIR}/lib --setenv srcdir=${CMAKE_CURRENT_SOURCE_DIR} --setenv bindir=${CMAKE_CURRENT_BINARY_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/mpi/${x}.tesh)
  endif()
  unset(${x}_disable)

  set(tesh_files    ${tesh_files}    ${CMAKE_CURRENT_SOURCE_DIR}/mpi/${x}.tesh)
  set(teshsuite_src ${teshsuite_src} ${CMAKE_CURRENT_SOURCE_DIR}/mpi/${x}.c)
endforeach()

# Compiled by their tesh, with the memory instrumentation
foreach(x free_race rma_lock_race rma_put_race)
  if(SIMGRID_HAVE_MC AND SIMGRID_HAVE_SMEMORY AND enable_smpi)
    ADD_TESH(mc-mpi-${x} --setenv srcdir=${CMAKE_CURRENT_SOURCE_DIR} --setenv bindir=${CMAKE_CURRENT_BINARY_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/mpi/${x}.tesh)
  endif()
  set(tesh_files    ${tesh_files}    ${CMAKE_CURRENT_SOURCE_DIR}/mpi/${x}.tesh)
  set(teshsuite_src ${teshsuite_src} ${CMAKE_CURRENT_SOURCE_DIR}/mpi/${x}.c)
endforeach()

set(teshsuite_src  ${teshsuite_src}                                                                        PARENT_SCOPE)
set(tesh_files     ${tesh_files}    ${CMAKE_CURRENT_SOURCE_DIR}/random-bug/random-bug-replay.tesh
                                    ${CMAKE_CURRENT_SOURCE_DIR}/mutex-handling/without-mutex-handling.tesh PARENT_SCOPE)

