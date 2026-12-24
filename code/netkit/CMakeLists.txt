# netkit is header-only, so there is no library to build: only its tests, one program per header.
#   cmake -S code/netkit -B build/netkit && cmake --build build/netkit -j2 && ctest --test-dir build/netkit
cmake_minimum_required(VERSION 3.20)
project(netkit_tests CXX)
include("${CMAKE_CURRENT_LIST_DIR}/../cmake/Course.cmake")
enable_testing()

file(GLOB tests CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_*.cpp")
foreach(source ${tests})
  get_filename_component(name ${source} NAME_WE)
  course_program(${name} ${source})
  # Lets a test find helpers such as COURSE_CODE_DIR "/tools/mini_broker.py".
  target_compile_definitions(${name} PRIVATE COURSE_CODE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/..")
  add_test(NAME ${name} COMMAND ${name})
  set_tests_properties(${name} PROPERTIES TIMEOUT 60 ENVIRONMENT "NK_SIM=1")
endforeach()
