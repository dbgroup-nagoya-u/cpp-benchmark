#------------------------------------------------------------------------------#
# Configure Sanitizers
#------------------------------------------------------------------------------#

set(
  CPP_BENCH_TEST_SANITIZER
  "none" CACHE STRING
  "Sanitizers for unit tests and their dependencies (none, thread, or address)."
)
set_property(CACHE CPP_BENCH_TEST_SANITIZER PROPERTY STRINGS none thread address)

if(CPP_BENCH_TEST_SANITIZER STREQUAL "thread")
  set(DBGROUP_SANITIZER_FLAGS -fsanitize=thread)
  if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    message(WARNING
      "[cpp_bench] GCC's ThreadSanitizer may abort with \"unexpected memory mapping\" "
      "under address space layout randomization. Use Clang 18 or later, or run "
      "tests via \"setarch $(uname -m) -R\".")
  endif()
elseif(CPP_BENCH_TEST_SANITIZER STREQUAL "address")
  # make UBSan errors fail unit tests
  set(DBGROUP_SANITIZER_FLAGS
    -fsanitize=address,undefined
    -fno-sanitize-recover=undefined
    -fno-omit-frame-pointer
  )
elseif(NOT CPP_BENCH_TEST_SANITIZER STREQUAL "none")
  message(FATAL_ERROR
    "[cpp_bench] CPP_BENCH_TEST_SANITIZER must be none, thread, or address.")
endif()

if(DBGROUP_SANITIZER_FLAGS)
  # instrument test fixtures and libraries fetched/added below
  add_compile_options(${DBGROUP_SANITIZER_FLAGS})
  string(REPLACE ";" " " DBGROUP_SANITIZER_LINK_FLAGS "${DBGROUP_SANITIZER_FLAGS}")
  set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} ${DBGROUP_SANITIZER_LINK_FLAGS}")

  # instrument our dependencies built in the parent directory
  foreach(DBGROUP_DEP_TARGET cpp_utility cpp_bench_absl)
    if(TARGET ${DBGROUP_DEP_TARGET})
      target_compile_options(${DBGROUP_DEP_TARGET} PRIVATE ${DBGROUP_SANITIZER_FLAGS})
    endif()
  endforeach()
endif()

#------------------------------------------------------------------------------#
# Configure GoogleTest
#------------------------------------------------------------------------------#

find_package(GTest CONFIG QUIET)
if(GTest_FOUND)
  message(STATUS "[${PROJECT_NAME}] GTest found: ver. ${GTest_VERSION}")
else()
  message(STATUS "[${PROJECT_NAME}] GTest not found: fetching from GitHub")
  FetchContent_Declare(
    googletest
    GIT_REPOSITORY "https://github.com/google/googletest"
    GIT_TAG "063de7e9578f82b369302001269680b4b1553359" # v1.18.0
  )
  FetchContent_MakeAvailable(googletest)

  # googletest sets its version only in its own scope, so read it from its CMakeLists.txt
  file(STRINGS "${googletest_SOURCE_DIR}/CMakeLists.txt" DBGROUP_GTEST_VERSION
    REGEX "^set\\(GOOGLETEST_VERSION [0-9.]+\\)$"
  )
  string(REGEX MATCH "[0-9.]+" DBGROUP_GTEST_VERSION "${DBGROUP_GTEST_VERSION}")
  message(STATUS "[${PROJECT_NAME}] GTest fetched: ver. ${DBGROUP_GTEST_VERSION}")
endif()

#------------------------------------------------------------------------------#
# Configurations for unit tests
#------------------------------------------------------------------------------#

set(
  DBGROUP_TEST_THREAD_NUM
  "2" CACHE STRING
  "The number of worker threads for testing."
)

#------------------------------------------------------------------------------#
# Build Unit Tests
#------------------------------------------------------------------------------#

add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/example")

# define function to add unit tests in the same format
function(ADD_DBGROUP_TEST DBGROUP_TEST_TARGET)
  add_executable(${DBGROUP_TEST_TARGET}
    "${CMAKE_CURRENT_SOURCE_DIR}/${DBGROUP_TEST_TARGET}.cpp"
  )
  target_compile_features(${DBGROUP_TEST_TARGET} PRIVATE
    "cxx_std_20"
  )
  target_compile_options(${DBGROUP_TEST_TARGET} PRIVATE
    $<$<STREQUAL:"${CMAKE_BUILD_TYPE}","Release">:-march=native>
    $<$<STREQUAL:"${CMAKE_BUILD_TYPE}","Debug">:-g3>
    -Wall
    -Wextra
  )
  target_compile_definitions(${DBGROUP_TEST_TARGET} PRIVATE
    DBGROUP_TEST_THREAD_NUM=${DBGROUP_TEST_THREAD_NUM}
  )
  target_link_libraries(${DBGROUP_TEST_TARGET} PRIVATE
    dbgroup::${PROJECT_NAME}
    dbgroup::example_bench
    GTest::gtest_main
  )
  add_test(NAME ${DBGROUP_TEST_TARGET} COMMAND $<TARGET_FILE:${DBGROUP_TEST_TARGET}>)

  if(DEFINED DBGROUP_TEST_THREAD_NUM)
    target_compile_definitions(${DBGROUP_TEST_TARGET} PRIVATE
      DBGROUP_TEST_THREAD_NUM=${DBGROUP_TEST_THREAD_NUM}
    )
  endif()
endfunction()

# add unit tests to build targets
ADD_DBGROUP_TEST("worker_test")
ADD_DBGROUP_TEST("benchmarker_test")
ADD_DBGROUP_TEST("parallel_test")
ADD_DBGROUP_TEST("affinity_test")
ADD_DBGROUP_TEST("timeline_test")
ADD_DBGROUP_TEST("phase_test")
ADD_DBGROUP_TEST("numeric_locale_test")
ADD_DBGROUP_TEST("validator_test")

# let CTest schedule multi-threaded tests by the number of their worker threads
set_tests_properties(
  "benchmarker_test"
  "timeline_test"
  PROPERTIES PROCESSORS ${DBGROUP_TEST_THREAD_NUM}
)

if(${CPP_BENCH_BUILD_ABSL_FLAGS})
  ADD_DBGROUP_TEST("absl_flags_test")
  target_link_libraries(absl_flags_test PRIVATE
    dbgroup::cpp_bench_absl
  )
endif()
