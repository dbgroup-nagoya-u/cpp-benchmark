cmake_minimum_required(VERSION "3.8")

# decline in-source build
if("${CMAKE_SOURCE_DIR}" STREQUAL "${CMAKE_BINARY_DIR}")
  message(FATAL_ERROR "In-source builds are not allowed.")
endif()

# project information
project(
  cpp_bench
  VERSION "2.5.0"
  DESCRIPTION "A benchmarker library for C++ language."
  LANGUAGES "CXX"
)

if(NOT TARGET dbgroup::${PROJECT_NAME})
  # enable features
  include(FetchContent)

  #----------------------------------------------------------------------------#
  # Configurations
  #----------------------------------------------------------------------------#

  # use multi threads
  find_package(Threads)

  # use our utility
  FetchContent_Declare(
    cpp-utility
    GIT_REPOSITORY "https://github.com/dbgroup-nagoya-u/cpp-utility"
    GIT_TAG "eabd37ef927ba76c158bea00911bb7f36a93458a" # v0.23.0
  )
  FetchContent_MakeAvailable(cpp-utility)

  # reserve thread IDs for the main and background threads
  set(
    CPP_BENCH_SPARE_THREAD_NUM
    "8" CACHE STRING
    "The number of thread IDs reserved in addition to worker threads."
  )

  #----------------------------------------------------------------------------#
  # Build target
  #----------------------------------------------------------------------------#

  add_library(${PROJECT_NAME} INTERFACE)
  add_library(dbgroup::${PROJECT_NAME} ALIAS ${PROJECT_NAME})
  target_compile_features(${PROJECT_NAME} INTERFACE
    "cxx_std_20"
  )
  target_include_directories(${PROJECT_NAME} INTERFACE
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
  )
  target_link_libraries(${PROJECT_NAME} INTERFACE
    Threads::Threads
    dbgroup::cpp_utility
  )
  target_compile_definitions(${PROJECT_NAME} INTERFACE
    CPP_BENCH_SPARE_THREAD_NUM=${CPP_BENCH_SPARE_THREAD_NUM}
  )

  #----------------------------------------------------------------------------#
  # Build command line options with Abseil Flags
  #----------------------------------------------------------------------------#

  # let parent projects enable this option by a normal variable
  if(POLICY CMP0077)
    cmake_policy(SET CMP0077 NEW)
  endif()
  option(
    CPP_BENCH_BUILD_ABSL_FLAGS
    "Build common command line options defined by Abseil Flags."
    OFF
  )
  if(${CPP_BENCH_BUILD_ABSL_FLAGS})
    # use Abseil given by a parent project, or fetch an LTS release
    if(NOT TARGET absl::flags)
      set(ABSL_PROPAGATE_CXX_STD ON CACHE BOOL "Use the C++ standard of targets.")
      if(CMAKE_VERSION VERSION_GREATER_EQUAL "3.28")
        set(CPP_BENCH_ABSL_EXCLUDE_FROM_ALL EXCLUDE_FROM_ALL)
      endif()
      FetchContent_Declare(
        absl
        GIT_REPOSITORY "https://github.com/abseil/abseil-cpp"
        GIT_TAG "2065f4ded0558c6f89fee67c8e5228feb4eb960e" # 20260817.0
        ${CPP_BENCH_ABSL_EXCLUDE_FROM_ALL}
      )
      FetchContent_MakeAvailable(absl)
    endif()

    add_library(${PROJECT_NAME}_absl STATIC
      "${CMAKE_CURRENT_SOURCE_DIR}/src/absl_flags.cpp"
    )
    add_library(dbgroup::${PROJECT_NAME}_absl ALIAS ${PROJECT_NAME}_absl)
    target_compile_features(${PROJECT_NAME}_absl PUBLIC
      "cxx_std_20"
    )
    target_compile_options(${PROJECT_NAME}_absl PRIVATE
      -Wall
      -Wextra
    )
    target_link_libraries(${PROJECT_NAME}_absl PUBLIC
      dbgroup::${PROJECT_NAME}
      absl::flags
      absl::flags_parse
      absl::flags_usage
    )
  endif()

  #----------------------------------------------------------------------------#
  # Build unit tests
  #----------------------------------------------------------------------------#

  option(CPP_BENCH_BUILD_TESTS "Build unit tests" OFF)
  if(${CPP_BENCH_BUILD_TESTS})
    enable_testing()
    add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/test")
  endif()
endif()
