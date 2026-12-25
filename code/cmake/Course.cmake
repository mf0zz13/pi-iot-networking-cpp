# Shared build rules. Every .cpp file is one small program; netkit is header-only.
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Debug)
endif()
option(SAN "Check with ASan + UBSan (lab fallback: UBSan + Valgrind on affected Pi kernels)" OFF)
set(LAB "starter" CACHE STRING "Which lab to build: starter or solution")
set(COURSE_CODE_DIR "${CMAKE_CURRENT_LIST_DIR}/..")
find_package(Threads REQUIRED)
find_package(OpenSSL QUIET)

set(course_sanitizers address,undefined)

function(course_probe sanitizer source binary)
  set(flag "-fsanitize=${sanitizer}")
  set(CMAKE_TRY_COMPILE_TARGET_TYPE EXECUTABLE)
  try_compile(built "${CMAKE_CURRENT_BINARY_DIR}" "${source}"
    COMPILE_DEFINITIONS "${flag}" LINK_OPTIONS "${flag}"
    COPY_FILE "${binary}" OUTPUT_VARIABLE build_output)
  if(NOT built)
    message(FATAL_ERROR "SAN=1: cannot build the ${sanitizer} smoke test:\n${build_output}")
  endif()
  unset(built CACHE)
endfunction()

function(course_select_memory_checkers)
  # Compile and start a harmless binary with this build's compiler, not a check
  # for the mere presence of libasan. Repeat on configure, even in a reused build.
  set(probe "${CMAKE_CURRENT_BINARY_DIR}/CMakeFiles/course-sanitizer.cpp")
  set(probe_bin "${CMAKE_CURRENT_BINARY_DIR}/CMakeFiles/course-sanitizer")
  file(WRITE "${probe}" "int main() { return 0; }\n")
  course_probe("${course_sanitizers}" "${probe}" "${probe_bin}")
  execute_process(COMMAND "${probe_bin}" TIMEOUT 15
    RESULT_VARIABLE probe_result ERROR_VARIABLE probe_error)
  if(probe_result STREQUAL "0")
    message(STATUS "Memory checkers: ASan + UBSan")
  elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND CMAKE_SYSTEM_PROCESSOR MATCHES "^(aarch64|arm64)$"
      AND probe_error MATCHES "AddressSanitizer: CHECK failed: sanitizer_allocator_primary64.h:[0-9]+ .*address_range.Init.*0x500000000000, 0xfffffffffffffff4")
    # GCC's ASan allocator cannot reserve this address on the 39-bit Pi kernel.
    # Do not treat an unrelated startup failure as permission to fall back.
    unset(course_valgrind CACHE)
    find_program(course_valgrind NAMES valgrind)
    set(valgrind_help "install valgrind and matching libc6-dbg, or provide a local unpacking (see check.sh)")
    if(NOT course_valgrind)
      message(FATAL_ERROR "SAN=1: ASan cannot start on this kernel; ${valgrind_help}.")
    endif()
    course_probe(undefined "${probe}" "${probe_bin}")
    set(course_memcheck "${course_valgrind}" --tool=memcheck --leak-check=full
      --error-exitcode=99 --exit-on-first-error=yes --quiet --trace-children=yes
      "--trace-children-skip=/bin/*,/usr/bin/*,*/python3,*/python3.[0-9]*")
    execute_process(COMMAND ${course_memcheck} "${probe_bin}" TIMEOUT 30
      RESULT_VARIABLE probe_result ERROR_VARIABLE probe_error)
    if(NOT probe_result STREQUAL "0")
      message(FATAL_ERROR "SAN=1: Valgrind smoke test failed (${probe_result}); ${valgrind_help}:\n${probe_error}")
    endif()
    set(course_sanitizers undefined PARENT_SCOPE)
    set(course_memcheck "${course_memcheck}" PARENT_SCOPE)
    message(STATUS "Memory checkers: UBSan + Valgrind Memcheck (ASan cannot start on this kernel)")
  else()
    message(FATAL_ERROR "SAN=1: ASan + UBSan smoke test failed (${probe_result}):\n${probe_error}")
  endif()
endfunction()

function(course_program target source)
  add_executable(${target} ${source})
  target_include_directories(${target} PRIVATE ${ARGN} "${COURSE_CODE_DIR}/netkit/include" "${COURSE_CODE_DIR}/testing")
  target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
  target_link_libraries(${target} PRIVATE Threads::Threads)
  if(OpenSSL_FOUND)
    target_link_libraries(${target} PRIVATE OpenSSL::SSL OpenSSL::Crypto)
  endif()
  if(SAN)
    target_compile_options(${target} PRIVATE "-fsanitize=${course_sanitizers}"
      -fno-sanitize-recover=undefined -fno-omit-frame-pointer)
    target_link_options(${target} PRIVATE "-fsanitize=${course_sanitizers}")
  endif()
endfunction()

enable_testing()   # must be at file level: inside a function CMake forgets it

# demos/*.cpp, tutorial/*.cpp, lab/<LAB>/*.cpp → programs; lab/tests/test_*.cpp → ctest tests
function(course_module)
  if(SAN)
    course_select_memory_checkers()
  endif()
  foreach(kind demos tutorial)
    file(GLOB sources CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/${kind}/*.cpp")
    foreach(source ${sources})
      get_filename_component(name ${source} NAME_WE)
      course_program(${name} ${source})
    endforeach()
  endforeach()
  set(lab_dir "${CMAKE_CURRENT_SOURCE_DIR}/lab/${LAB}")
  file(GLOB sources CONFIGURE_DEPENDS "${lab_dir}/*.cpp")
  foreach(source ${sources})
    get_filename_component(name ${source} NAME_WE)
    course_program(lab_${name} ${source} "${lab_dir}/include" "${lab_dir}")
  endforeach()
  file(GLOB tests CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/lab/tests/test_*.cpp")
  foreach(source ${tests})
    get_filename_component(name ${source} NAME_WE)
    course_program(${name} ${source} "${lab_dir}/include" "${lab_dir}")
    target_compile_definitions(${name} PRIVATE LAB_BIN_DIR="${CMAKE_CURRENT_BINARY_DIR}")
    if(course_memcheck)
      # Lab tests may exec a course program and discard its exit code or redirect
      # its stderr. Keep Memcheck diagnostics on CTest's stderr and collect UBSan logs.
      add_test(NAME ${name} COMMAND sh -c [[
        logs=$(mktemp -d "$PWD/course-ubsan.XXXXXX") || exit 1
        trap 'rm -rf -- "$logs"' EXIT
        export UBSAN_OPTIONS="${UBSAN_OPTIONS:+$UBSAN_OPTIONS:}log_path=$logs/ubsan"
        "$@" 3>&2
        status=$?
        for log in "$logs"/ubsan.*; do
          [ -f "$log" ] || continue
          cat "$log" >&2
          status=99
        done
        exit "$status"
      ]] course-memcheck ${course_memcheck} --log-fd=3 $<TARGET_FILE:${name}>)
      set_tests_properties(${name} PROPERTIES TIMEOUT 180 FAIL_REGULAR_EXPRESSION
        "Exit program on first error;ERROR SUMMARY: [1-9];valgrind: Fatal error at startup")
    else()
      add_test(NAME ${name} COMMAND ${name})
      set_tests_properties(${name} PROPERTIES TIMEOUT 60)
    endif()
    set_tests_properties(${name} PROPERTIES ENVIRONMENT "NK_SIM=1")
  endforeach()
endfunction()
