# Copyright (c) 2026. The SimGrid Team. All rights reserved.

# Integrates the tests of data-race-test (see README.md) into the SimGrid build chain when asked to.

set(upstream_sources racecheck_unittest.cc posix_tests.cc dynamic_annotations.c)
list(TRANSFORM upstream_sources PREPEND ${CMAKE_CURRENT_SOURCE_DIR}/upstream/)

if(enable_testsuite_DRT)
  if(NOT (enable_sthread AND SIMGRID_HAVE_SMEMORY))
    message(FATAL_ERROR "The data-race-test test suite needs both sthread and smemory. Please change either setting.")
  endif()

  # A single program runs any test, given by its name
  add_executable(data-race-test EXCLUDE_FROM_ALL main.cpp annotations.c ${upstream_sources})
  target_include_directories(data-race-test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
  # As system headers, to silence their warnings in main.cpp too
  target_include_directories(data-race-test SYSTEM PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/upstream)
  target_compile_definitions(data-race-test PRIVATE OS_linux DYNAMIC_ANNOTATIONS_ENABLED=1)
  if(CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|AMD64")
    target_compile_definitions(data-race-test PRIVATE ARCH_amd64) # Enables the tests written in x86 assembly
  endif()
  # Instrument the memory accesses, without optimization, which removes the accesses whose result is not used
  target_compile_options(data-race-test PRIVATE -O0 -fpass-plugin=$<TARGET_FILE:smemory_pass>)
  target_link_libraries(data-race-test sthread)
  add_dependencies(data-race-test smemory_pass)
  add_dependencies(tests-mc data-race-test)
  # Silence the warnings of the upstream files, which are barely changed (see README.md)
  set_source_files_properties(${upstream_sources} PROPERTIES COMPILE_OPTIONS -w)

  # One test case per test, except the ones disabled here (DISABLED_ or EXCLUDE_FROM_ALL, see README.md)
  foreach(source racecheck_unittest.cc posix_tests.cc)
    file(STRINGS ${CMAKE_CURRENT_SOURCE_DIR}/upstream/${source} lines
         REGEX "^ *(REGISTER_TEST2?\\(Run, *[0-9]+|TEST\\([A-Za-z0-9_]+, *[A-Za-z0-9_]+\\))")
    foreach(line ${lines})
      if(line MATCHES "REGISTER_TEST2?\\(Run, *0*([0-9]+)(, *([A-Z_ |]+))?")
        set(name ${CMAKE_MATCH_1})
        if(name LESS 10)
          set(name 0${name})
        endif()
        set(name test${name})
        string(REGEX MATCH "EXCLUDE_FROM_ALL" skip "${CMAKE_MATCH_3}")
      elseif(line MATCHES "TEST\\(([A-Za-z0-9_]+), *([A-Za-z0-9_]+)\\)")
        set(name ${CMAKE_MATCH_1}.${CMAKE_MATCH_2})
        string(REGEX MATCH "DISABLED_" skip ${name})
      else()
        continue()
      endif()
      if(NOT skip)
        add_test(NAME drt-${name}
                 COMMAND ${PYTHON_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/data-race-test.py
                         ${CMAKE_BINARY_DIR}/bin/simgrid-mc $<TARGET_FILE:sthread> $<TARGET_FILE:data-race-test>
                         ${CMAKE_CURRENT_SOURCE_DIR}/deviations.txt ${name})
      endif()
    endforeach()
  endforeach()
endif()

# Add the needed files to the distribution
set(teshsuite_src ${teshsuite_src} ${upstream_sources}
                  ${CMAKE_CURRENT_SOURCE_DIR}/annotations.c
                  ${CMAKE_CURRENT_SOURCE_DIR}/data-race-test.py
                  ${CMAKE_CURRENT_SOURCE_DIR}/deviations.txt
                  ${CMAKE_CURRENT_SOURCE_DIR}/main.cpp
                  ${CMAKE_CURRENT_SOURCE_DIR}/README.md
                  ${CMAKE_CURRENT_SOURCE_DIR}/testing_mock.h
                  ${CMAKE_CURRENT_SOURCE_DIR}/upstream/dynamic_annotations.h
                  ${CMAKE_CURRENT_SOURCE_DIR}/upstream/old_test_suite.h
                  ${CMAKE_CURRENT_SOURCE_DIR}/upstream/test_utils.h
                  ${CMAKE_CURRENT_SOURCE_DIR}/upstream/thread_wrappers.h
                  ${CMAKE_CURRENT_SOURCE_DIR}/upstream/thread_wrappers_pthread.h
                  PARENT_SCOPE)
